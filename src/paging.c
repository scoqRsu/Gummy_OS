/*
 * Gummy OS - x86 Sayfalama (Paging) Uygulaması
 *
 * İki seviyeli sayfa tablosu yapısı:
 *
 *   Page Directory (CR3) → 1024 × PDE
 *     └─ Page Table       → 1024 × PTE
 *          └─ Fiziksel Sayfa (4KB)
 *
 * İlk 8MB Identity Mapping:
 *   Sanal 0x000000 = Fiziksel 0x000000  (VGA, BIOS, kernel)
 *   ...
 *   Sanal 0x7FFFFF = Fiziksel 0x7FFFFF
 *
 * 8MB = 2048 sayfa = 2 adet Page Table (her biri 1024 sayfa × 4KB = 4MB)
 * Page Directory + 2 Page Table = 3 sayfa = 12KB PMM tahsisi
 */

#include "paging.h"
#include "pmm.h"

/* ============================================================ */
/*                  GLOBAL PAGE DIRECTORY İŞARETÇİSİ           */
/* ============================================================ */

/* Page Directory'nin fiziksel/sanal adresi (identity map olduğundan eşit) */
static uint32_t *page_directory = 0;

/* ============================================================ */
/*              DAHILI: SAYFA TABLOSU ERIŞIM                    */
/* ============================================================ */

/*
 * Belirtilen Page Directory Entry'nin işaret ettiği
 * Page Table'ın adresini döndürür.
 * PDE mevcut değilse (Present=0) yeni bir Page Table tahsis eder.
 */
static uint32_t *get_or_create_page_table(uint32_t pd_index, uint8_t flags) {
  uint32_t pde = page_directory[pd_index];

  if (pde & PAGE_PRESENT) {
    /*
     * PDE zaten var → mevcut Page Table adresini döndür.
     *
     * DÜZELTME: Yeni flags'teki USER ve WRITE bitlerini PDE'ye de
     * OR'la. x86'da Ring 3 erişimi için hem PDE hem PTE'de USER
     * biti bulunmalıdır. Sadece PTE'yi güncellemek yeterli değildir;
     * işlemci PDE'ye bakarak erişimi reddedebilir.
     */
    page_directory[pd_index] |= (flags & 0xFF);
    return (uint32_t *)PAGE_FRAME(pde);
  }

  /*
   * Page Table yok → PMM'den yeni bir sayfa tahsis et.
   * pmm_alloc_block() → 4KB hizalı adres
   */
  uint32_t *new_pt = (uint32_t *)pmm_alloc_block();
  if (!new_pt)
    return (uint32_t *)0; /* Bellek doldu */

  /* Yeni Page Table'ı sıfırla (tüm girişler "mevcut değil") */
  for (int i = 0; i < 1024; i++) {
    new_pt[i] = 0;
  }

  /* Page Directory Entry'yi güncelle: PT adresi + bayraklar */
  page_directory[pd_index] = (uint32_t)new_pt | (flags & 0xFF) | PAGE_PRESENT;

  return new_pt;
}

/* ============================================================ */
/*                  SAYFA EŞLEMESİ (Map)                       */
/* ============================================================ */

/*
 * paging_map - Tek bir sanal sayfayı fiziksel sayfaya eşler.
 *
 * virt : 4KB hizalı sanal adres
 * phys : 4KB hizalı fiziksel adres
 * flags: PAGE_* bayrakları (PAGE_PRESENT otomatik eklenir)
 */
void paging_map(uint32_t virt, uint32_t phys, uint8_t flags) {
  uint32_t pd_idx = PD_INDEX(virt); /* Page Directory indeksi */
  uint32_t pt_idx = PT_INDEX(virt); /* Page Table indeksi     */

  /* Page Table'ı al veya oluştur */
  uint32_t *pt = get_or_create_page_table(pd_idx, (uint8_t)flags);
  if (!pt)
    return; /* PMM doluysa hiçbir şey yapma */

  /* Fiziksel adres + bayrakları Page Table Entry'ye yaz */
  pt[pt_idx] = (phys & ~0xFFF) | (flags & 0xFF) | PAGE_PRESENT;
}

/* ============================================================ */
/*                  FİZİKSEL ADRES SORGUSU                      */
/* ============================================================ */

/*
 * paging_get_physical - Sanal adresi fiziksel adrese çevirir.
 * Sayfa tablosuna elle bakarak (Software Walk) fiziksel adresi bulur.
 */
uint32_t paging_get_physical(uint32_t virt) {
  uint32_t pd_idx = PD_INDEX(virt);
  uint32_t pt_idx = PT_INDEX(virt);

  if (!page_directory)
    return 0;

  uint32_t pde = page_directory[pd_idx];
  if (!(pde & PAGE_PRESENT))
    return 0;

  uint32_t *pt = (uint32_t *)PAGE_FRAME(pde);
  uint32_t pte = pt[pt_idx];
  if (!(pte & PAGE_PRESENT))
    return 0;

  return PAGE_FRAME(pte) | (virt & 0xFFF);
}

/* ============================================================ */
/*                  SAYFALAMA BAŞLATMA                          */
/* ============================================================ */

/*
 * paging_init - Sayfalama tablolarını kurar ve Page Fault korumasını açar.
 *
 * Adım adım:
 *   1. PMM'den Page Directory için 4KB tahsis et
 *   2. Page Directory'yi sıfırla (tüm girişler boş)
 *   3. İlk 8MB'ı identity map yap (4KB'lık sayfa sayfa)
 *   4. CR3 = Page Directory adresi
 *   5. CR0.PG = 1 → sayfalama aktif
 */
void paging_init(void) {
  /*
   * Adım 1: Page Directory = 1024 × uint32_t = 4096 byte
   * PMM üzerinden 4KB hizalı alan tahsis et.
   */
  page_directory = (uint32_t *)pmm_alloc_block();

  /* Adım 2: Tüm PDE'leri sıfırla (Present=0) */
  for (int i = 0; i < 1024; i++) {
    page_directory[i] = 0;
  }

  /*
   * Adım 3: İlk 8MB Identity Mapping
   * 8MB = 8 × 1024 × 1024 = 8388608 byte
   * Sayfa boyutu = 4096 byte
   * Gereken sayfa sayısı = 8388608 / 4096 = 2048 sayfa
   *
   * Her sayfayı tek tek eşle: virt == phys (identity mapping)
   *
   * Bu aralık şunları kapsar:
   *   0x000000 - 0x0FFFFF : Alt bellek (BIOS, VGA 0xB8000 dahil)
   *   0x100000 - 0x7FFFFF : Kernel, PMM bitmap, stack, heap
   */
  uint32_t mapping_size = 8 * 1024 * 1024; /* 8MB */

  for (uint32_t addr = 0; addr < mapping_size; addr += 4096) {
    paging_map(addr, addr, PAGE_KERNEL);
  }

  /*
   * Adım 3.5: Eger VBE LFB mevcutsa, kernel'in cizebilmesi icin identity map yap
   */
  extern uint32_t g_fb_addr;
  extern uint32_t g_fb_pitch;
  extern uint32_t g_fb_height;
  if (g_fb_addr != 0 && g_fb_pitch != 0 && g_fb_height != 0) {
    uint32_t fb_size = g_fb_pitch * g_fb_height;
    uint32_t fb_start = g_fb_addr & ~4095u;
    uint32_t fb_end_aligned = (g_fb_addr + fb_size + 4095u) & ~4095u;
    for (uint32_t addr = fb_start; addr < fb_end_aligned; addr += 4096u) {
      paging_map(addr, addr, PAGE_KERNEL);
    }
  }

  /*
   * Adım 4: CR3 = Page Directory'nin fiziksel adresi
   * Identity mapping kullandığımız için sanal == fiziksel adres.
   */
  paging_load_cr3((uint32_t)page_directory);

  /*
   * Adım 5: CR0.PG bitini aç → sayfalama başlar.
   * Bu satırdan itibaren TÜM bellek erişimleri sayfa tablosundan geçer.
   * Eşlenmemiş adreslere erişim → #PF (Page Fault, istisna 14).
   */
  paging_enable();
}

/* ============================================================ */
/*  KULLANICI MODU ERİŞİM — PAGE_USER bitini aç                */
/* ============================================================ */

/*
 * paging_set_user_pages - Verilen fiziksel adres aralığının hem
 * PDE hem PTE'sine PAGE_USER bayrağını ekler.
 *
 * Ring 3 kodu bir sayfaya erişebilmek için hem PDE'de hem PTE'de
 * USER bit set olmalıdır. Aksi hâlde #PF (Page Fault) oluşur.
 *
 * base: Başlangıç fiziksel adresi (4KB hizalı)
 * size: Bölgenin boyutu (byte)
 */
void paging_set_user_pages(uint32_t base, uint32_t size) {
  if (!page_directory)
    return;

  uint32_t end = base + size;
  for (uint32_t addr = base; addr < end; addr += 4096) {
    uint32_t pd_idx = PD_INDEX(addr);
    uint32_t pt_idx = PT_INDEX(addr);

    /* PDE'ye USER ekle */
    if (!(page_directory[pd_idx] & PAGE_PRESENT))
      continue;
    page_directory[pd_idx] |= PAGE_USER;

    /* PTE'ye USER ekle */
    uint32_t *pt = (uint32_t *)PAGE_FRAME(page_directory[pd_idx]);
    if (pt[pt_idx] & PAGE_PRESENT) {
      pt[pt_idx] |= PAGE_USER;
    }
  }
}

/* ============================================================ */
/*  SAYFA DİZİNİ KOPYALAMA — Proses İzolasyonu                 */
/* ============================================================ */

/*
 * paging_get_current_directory - Aktif sayfa dizininin adresini döndürür.
 */
uint32_t *paging_get_current_directory(void) {
  return page_directory;
}

/*
 * paging_clone_directory - Mevcut sayfa dizininin sığ bir kopyasını oluşturur.
 *
 * Bu fonksiyon:
 *   1. PMM'den yeni bir 4KB sayfa tahsis eder (yeni PD)
 *   2. Mevcut PD'deki tüm PDE girdilerini kopyalar
 *
 * Kernel page table'ları PAYLAŞILIR (aynı fiziksel adres):
 *   Yeni PD, kernel eşlemelerini (0-8MB identity map) aynı PT'lerden okur.
 *   Bu sayede kernel kodu + VGA + PMM tüm proseslerden erişilebilir kalır.
 *
 * Modül segment'leri sonradan paging_map_to() ile yeni PD'ye eklenir.
 * Bu girdiler sadece yeni PD'de olacağı için izolasyon sağlanır.
 *
 * Dönüş: Yeni PD'nin adresi (başarısız ise NULL)
 */
uint32_t *paging_clone_directory(void) {
  if (!page_directory)
    return (uint32_t *)0;

  /* Yeni Page Directory tahsis et */
  uint32_t *new_pd = (uint32_t *)pmm_alloc_block();
  if (!new_pd)
    return (uint32_t *)0;

  /* Tüm PDE'leri kopyala (sığ kopya = PT adresleri paylaşılır) */
  for (int i = 0; i < 1024; i++) {
    new_pd[i] = page_directory[i];
  }

  return new_pd;
}

/*
 * paging_map_to - Belirtilen sayfa dizinine eşleme yapar.
 *
 * paging_map() global page_directory'ye yazar.
 * Bu fonksiyon ise verilen pd'ye yazar — yeni proses için.
 *
 * pd   : Hedef Page Directory (4KB hizalı)
 * virt : Sanal adres (4KB hizalı)
 * phys : Fiziksel adres (4KB hizalı)
 * flags: PAGE_* bayrakları
 */
void paging_map_to(uint32_t *pd, uint32_t virt, uint32_t phys, uint8_t flags) {
  uint32_t pd_idx = PD_INDEX(virt);
  uint32_t pt_idx = PT_INDEX(virt);

  uint32_t pde = pd[pd_idx];
  uint32_t *pt;

  if (pde & PAGE_PRESENT) {
    pt = (uint32_t *)PAGE_FRAME(pde);
    /*
     * Eğer PDE zaten varsa ama kernel PD ile paylaşılıyorsa,
     * USER sayfaları kernel PT'yi kirletir. Ancak biz USER
     * segment'lerini genelde 0x800000+ adres alanına koyduğumuz
     * için bu kernel PT'lerini etkilemez.
     *
     * Eğer PDE kernel PT'si ise ve USER bayrağı eklenecekse,
     * yeni bir PT tahsis edip önceki girişleri kopyalalım.
     */
    if ((flags & PAGE_USER) && !(pde & PAGE_USER)) {
      /* Yeni PT tahsis et ve eski içeriği kopyala */
      uint32_t *new_pt = (uint32_t *)pmm_alloc_block();
      if (!new_pt)
        return;
      for (int i = 0; i < 1024; i++) {
        new_pt[i] = pt[i];
      }
      pt = new_pt;
      pd[pd_idx] = (uint32_t)pt | (flags & 0xFF) | PAGE_PRESENT;
    } else {
      /*
       * DÜZELTME: PDE zaten USER bitine sahip olsa bile,
       * yeni flags'teki bitleri (WRITE dahil) PDE'ye OR'la.
       * Bu sayede PDE daima en geniş izin kümesini taşır.
       */
      pd[pd_idx] |= (flags & 0xFF);
    }
  } else {
    /* Yeni Page Table tahsis */
    pt = (uint32_t *)pmm_alloc_block();
    if (!pt)
      return;
    for (int i = 0; i < 1024; i++) {
      pt[i] = 0;
    }
    pd[pd_idx] = (uint32_t)pt | (flags & 0xFF) | PAGE_PRESENT;
  }

  /* PTE'yi ayarla: fiziksel adres + tüm bayraklar */
  pt[pt_idx] = (phys & ~0xFFF) | (flags & 0xFF) | PAGE_PRESENT;
}

void paging_map_lfb_to(uint32_t *pd, uint32_t fb_addr, uint32_t fb_size) {
  uint32_t fb_start;
  uint32_t fb_end_aligned;
  uint32_t addr;

  if (!pd || fb_addr == 0u || fb_size == 0u)
    return;

  fb_start = fb_addr & ~4095u;
  fb_end_aligned = (fb_addr + fb_size + 4095u) & ~4095u;

  for (addr = fb_start; addr < fb_end_aligned; addr += 4096u) {
    paging_map_to(pd, addr, addr, PAGE_USER_RW);
  }
}

void paging_free_directory(uint32_t *pd) {
  uint32_t pd_index;

  if (!pd || pd == page_directory)
    return;

  for (pd_index = 0; pd_index < 1024u; pd_index++) {
    uint32_t pde = pd[pd_index];
    uint32_t *pt;
    uint32_t pt_index;

    if (!(pde & PAGE_PRESENT) || !(pde & PAGE_USER))
      continue;

    if (pde & PAGE_4MB) {
      pmm_free_page(PAGE_FRAME(pde));
      pd[pd_index] = 0u;
      continue;
    }

    pt = (uint32_t *)PAGE_FRAME(pde);
    for (pt_index = 0; pt_index < 1024u; pt_index++) {
      uint32_t pte = pt[pt_index];

      if (!(pte & PAGE_PRESENT) || !(pte & PAGE_USER))
        continue;

      pmm_free_page(PAGE_FRAME(pte));
      pt[pt_index] = 0u;
    }

    pmm_free_page(PAGE_FRAME(pde));
    pd[pd_index] = 0u;
  }

  pmm_free_page((uint32_t)pd);
}

