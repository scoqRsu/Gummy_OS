/*
 * Gummy OS - ELF (Executable and Linkable Format) Başlık Dosyası
 *
 * 32-bit ELF binary formatı veri yapıları.
 * ELF, Unix/Linux sistemlerinde standart çalıştırılabilir dosya formatıdır.
 *
 * Referans: Tool Interface Standard (TIS) - ELF Specification v1.2
 *
 * Dosya Yapısı:
 *   [ELF Header]          → Dosya hakkında genel bilgiler
 *   [Program Headers]     → Belleğe yükleme talimatları (segment'ler)
 *   [Section Headers]     → Bölüm bilgileri (link/debug için, biz kullanmıyoruz)
 *   [Segment/Section Data]→ Gerçek kod ve veri
 */

#ifndef ELF_H
#define ELF_H

#include <stdint.h>

/* ============================================================ */
/*                  ELF SABİTLERİ                               */
/* ============================================================ */

/* e_ident[0..3]: ELF sihirli sayıları */
#define ELF_MAGIC_0 0x7F
#define ELF_MAGIC_1 'E'
#define ELF_MAGIC_2 'L'
#define ELF_MAGIC_3 'F'

/* e_ident[4]: Sınıf (32-bit vs 64-bit) */
#define ELFCLASS32 1 /* 32-bit nesneler */

/* e_ident[5]: Veri kodlaması (endianness) */
#define ELFDATA2LSB 1 /* Little-endian (x86) */

/* e_type: Dosya tipi */
#define ET_EXEC 2 /* Çalıştırılabilir dosya */

/* e_machine: Hedef mimari */
#define EM_386 3 /* Intel 80386 */

/* p_type: Program header segment tipi */
#define PT_NULL 0 /* Kullanılmayan giriş */
#define PT_LOAD 1 /* Belleğe yüklenecek segment */

/* p_flags: Segment erişim izinleri */
#define PF_X 0x1 /* Execute (Çalıştırılabilir) */
#define PF_W 0x2 /* Write (Yazılabilir)        */
#define PF_R 0x4 /* Read (Okunabilir)          */

/* ============================================================ */
/*                  ELF DOSYA BAŞLIĞI (Elf32_Ehdr)             */
/* ============================================================ */

/*
 * ELF dosyasının ilk 52 byte'ı.
 * Dosyanın geçerli bir ELF olup olmadığını, hedef mimarisini,
 * giriş noktasını ve program header bilgilerini içerir.
 */
typedef struct {
  uint8_t  e_ident[16]; /* Sihirli sayı + sınıf + endianness        */
  uint16_t e_type;      /* Dosya tipi (ET_EXEC = çalıştırılabilir)   */
  uint16_t e_machine;   /* Hedef mimari (EM_386 = x86)               */
  uint32_t e_version;   /* ELF sürümü (1 = geçerli)                  */
  uint32_t e_entry;     /* Giriş noktası sanal adresi                */
  uint32_t e_phoff;     /* Program header tablosu dosya ofseti       */
  uint32_t e_shoff;     /* Section header tablosu dosya ofseti       */
  uint32_t e_flags;     /* İşlemciye özel bayraklar                  */
  uint16_t e_ehsize;    /* ELF header boyutu (byte)                  */
  uint16_t e_phentsize; /* Tek program header girdisi boyutu (byte)  */
  uint16_t e_phnum;     /* Program header girdisi sayısı             */
  uint16_t e_shentsize; /* Tek section header girdisi boyutu         */
  uint16_t e_shnum;     /* Section header girdisi sayısı             */
  uint16_t e_shstrndx;  /* Section name string tablosu indeksi       */
} __attribute__((packed)) Elf32_Ehdr;

/* ============================================================ */
/*              PROGRAM BAŞLIĞI (Elf32_Phdr)                    */
/* ============================================================ */

/*
 * Her program header, bir segment'in nasıl belleğe yükleneceğini tanımlar.
 * PT_LOAD tipindeki segment'ler dosyadan belleğe kopyalanır.
 *
 * Dosya (p_offset, p_filesz) → Bellek (p_vaddr, p_memsz)
 *
 * p_memsz > p_filesz ise fark sıfırla doldurulur (BSS alanı).
 */
typedef struct {
  uint32_t p_type;   /* Segment tipi (PT_LOAD = belleğe yükle)      */
  uint32_t p_offset; /* Dosya içindeki ofset (byte)                  */
  uint32_t p_vaddr;  /* Segment'in yükleneceği sanal adres           */
  uint32_t p_paddr;  /* Fiziksel adres (genelde p_vaddr ile aynı)    */
  uint32_t p_filesz; /* Dosyadaki segment boyutu (byte)              */
  uint32_t p_memsz;  /* Bellekteki segment boyutu (byte, ≥ p_filesz) */
  uint32_t p_flags;  /* Erişim izinleri (PF_R | PF_W | PF_X)        */
  uint32_t p_align;  /* Hizalama gereksinimi                         */
} __attribute__((packed)) Elf32_Phdr;

/* ============================================================ */
/*                  FONKSİYON PROTOTİPLERİ                     */
/* ============================================================ */

/*
 * elf_load - ELF dosyasını bellekten yükler ve çalıştırmaya hazırlar.
 *
 * file_addr  : ELF dosyasının bellekteki başlangıç adresi (initrd)
 * file_size  : ELF dosyasının boyutu (byte). 0 verilirse boyut bilinmiyor
 *              kabul edilir ve sınır kontrolleri mevcut header bilgileriyle
 *              sınırlı tutulur.
 * out_entry  : Giriş noktası adresi buraya yazılır
 * out_page_dir : Modüle ait sayfa dizini buraya yazılır
 *
 * Dönüş: 0 = başarılı, negatif = hata kodu
 *
 * Bu fonksiyon:
 *   1. ELF başlığını doğrular (magic, sınıf, mimari)
 *   2. Yeni sayfa dizini oluşturur (kernel eşlemesinin kopyası)
 *   3. PT_LOAD segment'lerini fiziksel bellekte tahsis eder
 *   4. Her segment'i sanal adresine eşler (USER | RW)
 *   5. Dosya verisini kopyalar, BSS'i sıfırlar
 *   6. Yeni sayfa dizinini CR3'e yükler
 */
int elf_load(uint32_t file_addr, uint32_t file_size, uint32_t *out_entry,
             uint32_t **out_page_dir);

int elf_prepare_user_stack(uint32_t *page_dir, uint32_t user_stack_top,
                           uint32_t *out_stack_phys);

#endif /* ELF_H */
