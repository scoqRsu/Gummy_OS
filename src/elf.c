/*
 * Gummy OS - ELF Yükleyici Uygulaması
 *
 * initrd (Multiboot modülü) içindeki ELF binary'sini:
 *   1. Doğrular (magic, sınıf, mimari)
 *   2. Yeni sayfa dizini oluşturur (proses izolasyonu)
 *   3. PT_LOAD segment'lerini fiziksel belleğe yükler
 *   4. Giriş noktasını (e_entry) döndürür
 *
 * Güvenlik: Her modül kendi sayfa dizininde çalışır.
 * Kernel eşlemesi paylaşılır (identity map), modül sayfaları özeldir.
 */

#include "elf.h"
#include "paging.h"
#include "pmm.h"
#include "vga.h"

#define ELF_USER_EFLAGS 0x202u
#define ELF_USER_CODE_SELECTOR 0x1Bu
#define ELF_USER_DATA_SELECTOR 0x23u
#define ELF_USER_STACK_PAGES 4u

/* ============================================================ */
/*              DAHİLİ: BELLEK KOPYALAMA                        */
/* ============================================================ */

/*
 * Freestanding ortamda memcpy/memset yok.
 * Kendi basit uygulamalarımızı yazıyoruz.
 */
static void elf_memcpy(uint8_t *dst, const uint8_t *src, uint32_t count) {
  for (uint32_t i = 0; i < count; i++) {
    dst[i] = src[i];
  }
}

static void elf_memset(uint8_t *dst, uint8_t val, uint32_t count) {
  for (uint32_t i = 0; i < count; i++) {
    dst[i] = val;
  }
}

static int elf_fail_cleanup(uint32_t *page_dir, int error_code) {
  if (page_dir) {
    paging_free_directory(page_dir);
  }

  return error_code;
}

/* ============================================================ */
/*              ELF BAŞLIK DOĞRULAMA                            */
/* ============================================================ */

/*
 * elf_validate - ELF başlığının geçerliliğini kontrol eder.
 *
 * Kontroller:
 *   1. Sihirli sayılar: 0x7F 'E' 'L' 'F'
 *   2. Sınıf: 32-bit (ELFCLASS32)
 *   3. Endianness: Little-endian (ELFDATA2LSB)
 *   4. Dosya tipi: Çalıştırılabilir (ET_EXEC)
 *   5. Hedef mimari: i386 (EM_386)
 *   6. Program header tablosu mevcut (e_phnum > 0)
 *
 * Dönüş: 0 = geçerli, negatif = hata
 */
static int elf_validate(const Elf32_Ehdr *ehdr, uint32_t file_size) {
  uint8_t col_red = VGA_MAKE_COLOR(VGA_LIGHT_RED, VGA_BLACK);
  uint8_t col_white = VGA_MAKE_COLOR(VGA_WHITE, VGA_BLACK);

  /* Magic kontrolü */
  if (ehdr->e_ident[0] != ELF_MAGIC_0 ||
      ehdr->e_ident[1] != ELF_MAGIC_1 ||
      ehdr->e_ident[2] != ELF_MAGIC_2 ||
      ehdr->e_ident[3] != ELF_MAGIC_3) {
    vga_print("[ELF] HATA: Gecersiz magic! Bulunan: ", col_red);
    vga_print_hex(ehdr->e_ident[0], col_white);
    vga_print(" ", col_white);
    vga_print_hex(ehdr->e_ident[1], col_white);
    vga_print("\n", col_red);
    return -2;
  }

  /* 32-bit kontrolü */
  if (ehdr->e_ident[4] != ELFCLASS32) {
    vga_print("[ELF] HATA: 32-bit degil!\n", col_red);
    return -3;
  }

  /* Little-endian kontrolü */
  if (ehdr->e_ident[5] != ELFDATA2LSB) {
    vga_print("[ELF] HATA: Little-endian degil!\n", col_red);
    return -4;
  }

  /* Çalıştırılabilir dosya kontrolü */
  if (ehdr->e_type != ET_EXEC) {
    vga_print("[ELF] HATA: Calistirilabilir degil!\n", col_red);
    return -5;
  }

  /* i386 mimari kontrolü */
  if (ehdr->e_machine != EM_386) {
    vga_print("[ELF] HATA: i386 degil!\n", col_red);
    return -6;
  }

  /* Program header kontrolü */
  if (ehdr->e_phnum == 0) {
    vga_print("[ELF] HATA: Program header yok!\n", col_red);
    return -7;
  }

  /* Program header tablosu dosya sınırları içinde mi? */
  uint32_t ph_end = ehdr->e_phoff + (uint32_t)ehdr->e_phentsize * ehdr->e_phnum;
  if (file_size != 0u && ph_end > file_size) {
    vga_print("[ELF] HATA: Program header dosya disinda!\n", col_red);
    return -8;
  }

  return 0;
}

/* ============================================================ */
/*              ELF YÜKLE (Ana Fonksiyon)                      */
/* ============================================================ */

int elf_load(uint32_t file_addr, uint32_t file_size, uint32_t *out_entry,
             uint32_t **out_page_dir) {
  uint8_t col_cyan = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
  uint8_t col_green = VGA_MAKE_COLOR(VGA_LIGHT_GREEN, VGA_BLACK);
  uint8_t col_white = VGA_MAKE_COLOR(VGA_WHITE, VGA_BLACK);
  uint8_t col_red = VGA_MAKE_COLOR(VGA_LIGHT_RED, VGA_BLACK);
  uint8_t col_yellow = VGA_MAKE_COLOR(VGA_YELLOW, VGA_BLACK);

  /* Boyut kontrolü: En azından ELF header sığmalı */
  if (file_size != 0u && file_size < sizeof(Elf32_Ehdr)) {
    vga_print("[ELF] HATA: Dosya cok kucuk!\n", col_red);
    return -1;
  }

  if (!out_entry || !out_page_dir) {
    vga_print("[ELF] HATA: Cikis parametresi eksik!\n", col_red);
    return -13;
  }

  *out_entry = 0u;
  *out_page_dir = (uint32_t *)0;

  /* ELF başlığını oku */
  const Elf32_Ehdr *ehdr = (const Elf32_Ehdr *)file_addr;

  /* Doğrula */
  int result = elf_validate(ehdr, file_size);
  if (result != 0)
    return result;

  vga_print("[ELF] Magic: OK (", col_cyan);
  vga_print("7F 45 4C 46", col_green);
  vga_print(")\n", col_cyan);

  /* Entry point */
  vga_print("[ELF] Entry: ", col_cyan);
  vga_print_hex(ehdr->e_entry, col_white);
  vga_print("\n", col_cyan);

  /* Segment sayısı */
  vga_print("[ELF] Segment sayisi: ", col_cyan);
  vga_print_num(ehdr->e_phnum, col_white);
  vga_print("\n", col_cyan);

  /*
   * Adım 1: Yeni sayfa dizini oluştur (proses izolasyonu)
   *
   * Kernel eşlemesi (0-8MB identity map) korunur,
   * modül segment'leri ek olarak eşlenir.
   */
  uint32_t *new_pd = paging_clone_directory();
  if (!new_pd) {
    vga_print("[ELF] HATA: Sayfa dizini olusturulamadi!\n", col_red);
    return -10;
  }

  /*
   * Adım 2: PT_LOAD segment'lerini yükle
   *
   * Her segment için:
   *   - Gereken sayfa sayısını hesapla
   *   - PMM'den fiziksel sayfa tahsis et
   *   - Yeni PD'de vaddr → phys eşlemesi yap
   *   - Dosyadan veriyi kopyala
   *   - BSS alanını sıfırla
   */
  const Elf32_Phdr *phdr =
      (const Elf32_Phdr *)(file_addr + ehdr->e_phoff);

  for (uint16_t i = 0; i < ehdr->e_phnum; i++) {
    if (phdr[i].p_type != PT_LOAD)
      continue;

    if (phdr[i].p_memsz == 0)
      continue;

    uint32_t seg_vaddr = phdr[i].p_vaddr;
    uint32_t seg_memsz = phdr[i].p_memsz;
    uint32_t seg_filesz = phdr[i].p_filesz;
    uint32_t seg_offset = phdr[i].p_offset;

    /* Dosya sınır kontrolü */
    if (file_size != 0u && seg_offset + seg_filesz > file_size) {
      vga_print("[ELF] HATA: Segment dosya disinda!\n", col_red);
      return elf_fail_cleanup(new_pd, -11);
    }

    /* Sayfa hizalı başlangıç ve bitiş */
    uint32_t page_start = seg_vaddr & ~0xFFF;
    uint32_t page_end = (seg_vaddr + seg_memsz + 0xFFF) & ~0xFFF;
    uint32_t num_pages = (page_end - page_start) / 4096;

    vga_print("  [SEG] vaddr=", col_yellow);
    vga_print_hex(seg_vaddr, col_white);
    vga_print(" memsz=", col_yellow);
    vga_print_hex(seg_memsz, col_white);
    vga_print(" pages=", col_yellow);
    vga_print_num(num_pages, col_white);

    /*
     * Her sayfa için:
     *   1. PMM'den fiziksel sayfa al
     *   2. Yeni PD'de eşle (USER|RW)
     *   3. Veriyi kopyala / sıfırla
     *
     * Veri kopyalaması fiziksel sayfaya doğrudan yapılır
     * (identity mapping sayesinde fiziksel == sanal kernel tarafında).
     */
    for (uint32_t p = 0; p < num_pages; p++) {
      uint32_t vpage = page_start + p * 4096;

      /* Fiziksel sayfa tahsis */
      void *phys_page = pmm_alloc_block();
      if (!phys_page) {
        vga_print("\n[ELF] HATA: Bellek yetersiz!\n", col_red);
        return elf_fail_cleanup(new_pd, -12);
      }

      /* Sayfayı sıfırla (temiz başlangıç) */
      elf_memset((uint8_t *)phys_page, 0, 4096);

      /* Yeni PD'de USER+RW eşlemesi */
      paging_map_to(new_pd, vpage, (uint32_t)phys_page, PAGE_USER_RW);

      /*
       * Bu sayfaya düşen dosya verisi kopyalaması:
       *
       * seg_vaddr + seg_filesz aralığı dosya verisini kapsar.
       * Bu sayfa (vpage..vpage+4096) ile örtüşen kısım kopyalanır.
       * Kalan kısım sıfır olarak kalır (BSS).
       */
      uint32_t copy_start = 0; /* Sayfadaki kopyalama başlangıç ofseti */
      uint32_t copy_len = 0;   /* Bu sayfaya kopyalanacak byte sayısı  */

      if (seg_filesz > 0) {
        uint32_t data_start = seg_vaddr;
        uint32_t data_end = seg_vaddr + seg_filesz;

        /* Bu sayfa ile dosya verisi örtüşüyor mu? */
        if (vpage < data_end && (vpage + 4096) > data_start) {
          uint32_t overlap_start = (vpage > data_start) ? vpage : data_start;
          uint32_t overlap_end =
              ((vpage + 4096) < data_end) ? (vpage + 4096) : data_end;

          copy_start = overlap_start - vpage;
          copy_len = overlap_end - overlap_start;

          uint32_t file_copy_offset =
              seg_offset + (overlap_start - seg_vaddr);

          elf_memcpy((uint8_t *)phys_page + copy_start,
                     (const uint8_t *)(file_addr + file_copy_offset),
                     copy_len);
        }
      }
    }

    vga_print(" OK\n", col_green);
  }

  /* Giriş noktasını ve sayfa dizinini döndür */
  *out_entry = ehdr->e_entry;
  if (out_page_dir) {
    *out_page_dir = new_pd;
  }

  vga_print("[ELF] Sayfa dizini hazirlandi.\n", col_cyan);

  vga_print("[ELF] Yukleme tamamlandi.\n", col_green);
  return 0;
}

int elf_prepare_user_stack(uint32_t *page_dir, uint32_t user_stack_top,
                           uint32_t *out_stack_phys) {
  uint8_t col_red = VGA_MAKE_COLOR(VGA_LIGHT_RED, VGA_BLACK);
  uint8_t col_cyan = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
  uint8_t col_white = VGA_MAKE_COLOR(VGA_WHITE, VGA_BLACK);
  uint32_t stack_phys;
  uint32_t user_stack_base;
  uint32_t stack_size_bytes;
  uint32_t i;

  stack_size_bytes = 4096u * ELF_USER_STACK_PAGES;

  if (!page_dir || !out_stack_phys || user_stack_top < stack_size_bytes) {
    vga_print("[ELF] HATA: Gecersiz kullanici stack parametresi!\n", col_red);
    return -1;
  }

  user_stack_base = user_stack_top - stack_size_bytes;
  *out_stack_phys = 0u;

  for (i = 0u; i < ELF_USER_STACK_PAGES; i++) {
    uint32_t vaddr = user_stack_base + (i * 4096u);
    stack_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
    if (!stack_phys) {
      vga_print("[ELF] HATA: Kullanici stack sayfasi tahsis edilemedi!\n",
                col_red);
      return -2;
    }

    elf_memset((uint8_t *)(uintptr_t)stack_phys, 0, 4096u);
    paging_map_to(page_dir, vaddr, stack_phys, PAGE_USER_RW);
    if (i == (ELF_USER_STACK_PAGES - 1u)) {
      *out_stack_phys = stack_phys;
    }
  }

  vga_print("[ELF] Ring3 frame hazir: SS=", col_cyan);
  vga_print_hex(ELF_USER_DATA_SELECTOR, col_white);
  vga_print(" ESP=", col_cyan);
  vga_print_hex(user_stack_top, col_white);
  vga_print(" EFLAGS=", col_cyan);
  vga_print_hex(ELF_USER_EFLAGS, col_white);
  vga_print(" CS=", col_cyan);
  vga_print_hex(ELF_USER_CODE_SELECTOR, col_white);
  vga_print("\n", col_cyan);

  return 0;
}
