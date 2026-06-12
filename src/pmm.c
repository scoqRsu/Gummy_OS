/*
 * Gummy OS - Physical Memory Manager (PMM) Uygulamasi
 *
 * Bitmap tabanlı fiziksel bellek yöneticisi.
 *
 * Nasil Calisir:
 *   1. pmm_init() çağrıldığında, bitmap kernelin hemen arkasına yazılır.
 *   2. Başlangıçta tüm sayfalar "dolu" (bit=1) işaretlenir.
 *   3. Kullanılabilir bölgeler "boş" (bit=0) olarak açılır.
 *   4. pmm_alloc_block() bitmap'te 0 bit arar, 1 yapar, adresi döner.
 *   5. pmm_free_block() ilgili biti 0 yapar.
 *
 * Bitmap Adresleme:
 *   Sayfa N → bitmap[N / 32] yazmacının (N % 32). biti
 *   Sayfa adresi = N * 4096
 */

#include "pmm.h"

/* ============================================================ */
/*                  PMM GLOBAL DURUM                            */
/* ============================================================ */

/*
 * bitmap: Her bit bir 4KB sayfayı temsil eder.
 * Kernelin hemen arkasındaki belleğe yerleştirilir.
 * Başlangıç adresi pmm_init() ile belirlenir.
 */
static uint32_t *bitmap = 0;     /* Bitmap'in bellekteki adresi         */
static uint32_t total_pages = 0; /* Toplam yönetilen sayfa sayısı       */
static uint32_t used_pages = 0;  /* Kullanımda olan sayfa sayısı        */
static uint32_t mem_start = 0;   /* Yönetilen belleğin başlangıç adresi */

/* ============================================================ */
/*              DAHILI BITMAP İŞLEM FONKSIYONLARI               */
/* ============================================================ */

/* Belirtilen sayfayı dolu (1) yap */
static inline void bitmap_set(uint32_t page) {
  bitmap[page / PMM_BITS_PER_WORD] |= (1u << (page % PMM_BITS_PER_WORD));
}

/* Belirtilen sayfayı boş (0) yap */
static inline void bitmap_clear(uint32_t page) {
  bitmap[page / PMM_BITS_PER_WORD] &= ~(1u << (page % PMM_BITS_PER_WORD));
}

/* Belirtilen sayfanın dolu mu (1) olduğunu kontrol et */
static inline int bitmap_test(uint32_t page) {
  return (bitmap[page / PMM_BITS_PER_WORD] >> (page % PMM_BITS_PER_WORD)) & 1u;
}

/* ============================================================ */
/*              BÖLGE İŞARETLEME                                */
/* ============================================================ */

/*
 * pmm_mark_region - Belirtilen bellek bölgesini tek tek sayfaları
 * işaretleyerek rezerve (used=1) veya serbest (used=0) yapar.
 *
 * base : Bölgenin başlangıç fiziksel adresi (4KB hizalı olmak zorunda değil)
 * size : Bölgenin byte cinsinden boyutu
 * used : 1=dolu, 0=boş
 */
void pmm_mark_region(uint32_t base, uint32_t size, int used) {
  /* Eğer bölgenin tamamı yönettiğimiz alanın altındaysa hiçbir şey yapma */
  if (base + size <= mem_start)
    return;

  /* Eğer başlangıç mem_start'ın altındaysa, bölgeyi kırp */
  if (base < mem_start) {
    uint32_t diff = mem_start - base;
    base = mem_start;
    size -= diff;
  }

  /* Adresi mem_start'a göre offsetle ve sayfa sınırına hizala */
  uint32_t offset = base - mem_start;
  uint32_t page_start = offset / PMM_PAGE_SIZE;

  /* Kaç sayfa kapsanıyor? (yukarı yuvarlama) */
  uint32_t page_count = (size + PMM_PAGE_SIZE - 1) / PMM_PAGE_SIZE;

  for (uint32_t p = page_start; p < page_start + page_count; p++) {
    /* Bitmap sınırları dışına çıkma */
    if (p >= total_pages)
      break;

    if (used) {
      if (!bitmap_test(p)) {
        bitmap_set(p);
        used_pages++;
      }
    } else {
      if (bitmap_test(p)) {
        bitmap_clear(p);
        used_pages--;
      }
    }
  }
}

/* ============================================================ */
/*                  PMM BAŞLATMA                                */
/* ============================================================ */

/*
 * pmm_init - PMM bitmap'ini başlatır.
 *
 * start_addr: Bitmap'in yerleştirileceği adres (kernelin bitmesinden sonra)
 * size      : Yönetilecek toplam RAM miktarı (byte, start_addr'dan başlar)
 *
 * Başlangıçta TÜM sayfalar "dolu" işaretlenir.
 * Sonra çağrıcı pmm_mark_region() ile kullanılabilir bölgeleri açar.
 */
void pmm_init(uint32_t start_addr, uint32_t size) {
  /* Kaç 4KB sayfa var? */
  total_pages = size / PMM_PAGE_SIZE;
  used_pages = total_pages; /* Başlangıçta hepsi dolu say */
  mem_start = start_addr;

  /*
   * Bitmap, start_addr'daki belleğe yazılır.
   * Gerekli alan: ceil(total_pages / 8) byte
   * (Her sayfa için 1 bit, 8 sayfa = 1 byte)
   */
  bitmap = (uint32_t *)start_addr;

  /*
   * Bitmap boyutu (byte cinsinden).
   * 32 sayfa = 1 uint32_t word = 4 byte
   * Yukarı yuvarla: (total_pages + 31) / 32 * 4 byte
   */
  uint32_t bitmap_bytes =
      ((total_pages + PMM_BITS_PER_WORD - 1) / PMM_BITS_PER_WORD) * 4;

  /*
   * Tüm bitmap'i 0xFF ile doldur → tüm sayfalar dolu.
   * memset yerine elle döngü (standart kütüphane yok).
   */
  uint8_t *bmap_byte = (uint8_t *)bitmap;
  for (uint32_t i = 0; i < bitmap_bytes; i++) {
    bmap_byte[i] = 0xFF;
  }

  /*
   * Bitmap kendisini de rezerve say.
   * (Bitmap'in kapladığı sayfaları kullanımda işaretle)
   * Bu zaten 0xFF ile dolu olduğu için ayrıca işaretlemeye gerek yok,
   * sadece used_pages zaten total_pages olarak ayarlandı.
   */
}

/* ============================================================ */
/*                  SAYFA TAHSIS (Allocate)                     */
/* ============================================================ */

/*
 * pmm_alloc_block - İlk boş (bit=0) sayfayı bulur, dolu işaretler,
 * sayfanın fiziksel adresini döner.
 *
 * Dönen değer: Sayfanın başlangıç fiziksel adresi
 *              Boş sayfa yoksa: NULL
 *
 * Zaman karmaşıklığı: O(n) — en kötü durumda tüm bitmap taranır.
 * İyileştirme: İleride "next fit" veya hazır word taraması eklenebilir.
 */
void *pmm_alloc_block(void) {
  /* Her 32 sayfalık word'ü kontrol et */
  for (uint32_t word = 0; word < (total_pages / PMM_BITS_PER_WORD); word++) {

    /* Bu word tamamen dolu mu? (0xFFFFFFFF) → atla */
    if (bitmap[word] == 0xFFFFFFFF)
      continue;

    /* Bu word'de en az bir 0 bit var → hangi bit? */
    for (uint32_t bit = 0; bit < PMM_BITS_PER_WORD; bit++) {
      uint32_t page = word * PMM_BITS_PER_WORD + bit;

      if (page >= total_pages)
        return (void *)0;

      if (!bitmap_test(page)) {
        /* Boş sayfa bulundu → dolu işaretle */
        bitmap_set(page);
        used_pages++;

        /* Sayfa fiziksel adresi = bitmap_start + page * 4096 */
        return (void *)(mem_start + page * PMM_PAGE_SIZE);
      }
    }
  }

  /* Boş sayfa yok */
  return (void *)0;
}

/* ============================================================ */
/*                  SAYFA SERBEST BIRAKMA (Free)                */
/* ============================================================ */

void pmm_free_page(uint32_t phys_addr) {
  uint32_t page;

  if (phys_addr < mem_start)
    return;

  page = (phys_addr - mem_start) / PMM_PAGE_SIZE;
  if (page >= total_pages)
    return;

  if (!bitmap_test(page))
    return;

  bitmap_clear(page);
  used_pages--;
}

/*
 * pmm_free_block - Verilen fiziksel adresteki sayfayı serbest bırakır.
 *
 * addr: pmm_alloc_block() ile alınmış sayfa adresi.
 *       4KB hizalı olması beklenir.
 */
void pmm_free_block(void *addr) {
  pmm_free_page((uint32_t)addr);
}

/* ============================================================ */
/*                  İSTATİSTIK                                  */
/* ============================================================ */

void pmm_get_stats(pmm_stats_t *stats) {
  uint32_t bitmap_bytes =
      ((total_pages + PMM_BITS_PER_WORD - 1) / PMM_BITS_PER_WORD) * 4;

  stats->total_pages = total_pages;
  stats->used_pages = used_pages;
  stats->free_pages = total_pages - used_pages;
  stats->bitmap_size = bitmap_bytes;
}
