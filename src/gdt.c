/*
 * Gummy OS - Global Descriptor Table (GDT) Uygulaması
 *
 * 6 GDT Girdisi + TSS:
 *   [0] Null Descriptor
 *   [1] Kernel Code (0x08) - Ring 0
 *   [2] Kernel Data (0x10) - Ring 0
 *   [3] User Code   (0x18) - Ring 3
 *   [4] User Data   (0x20) - Ring 3
 *   [5] TSS         (0x28) - Task State Segment
 *
 * TSS, Ring 3 → Ring 0 geçişlerinde (interrupt/exception sırasında)
 * CPU'nun kullanması gereken kernel yığın adresini tutar.
 * TSS olmadan, kullanıcı modundayken bir kesme geldiğinde
 * CPU nereye yığın kurması gerektiğini bilemez → Triple Fault.
 */

#include "gdt_idt.h"

/* ============================================================ */
/*                  TSS YAPISI                                  */
/* ============================================================ */

/*
 * Task State Segment (TSS) - 104 byte minimum.
 * Sadece ss0 ve esp0 alanlarını kullanıyoruz.
 *
 * esp0: Kesme geldiğinde CPU'nun kullanacağı Ring 0 yığın işaretçisi
 * ss0 : Ring 0 yığın segmenti (GDT_KERNEL_DATA_SEG = 0x10)
 */
typedef struct {
  uint32_t prev_tss; /* Önceki TSS bağlantısı (kullanılmıyor)    */
  uint32_t esp0;     /* Ring 0 yığın işaretçisi ← ÖNEMLİ         */
  uint32_t ss0;      /* Ring 0 yığın segmenti   ← ÖNEMLİ         */
  uint32_t esp1;     /* Ring 1 (kullanılmıyor)                    */
  uint32_t ss1;
  uint32_t esp2; /* Ring 2 (kullanılmıyor)                    */
  uint32_t ss2;
  uint32_t cr3;
  uint32_t eip;
  uint32_t eflags;
  uint32_t eax, ecx, edx, ebx;
  uint32_t esp, ebp, esi, edi;
  uint32_t es, cs, ss, ds, fs, gs;
  uint32_t ldt;
  uint16_t trap;
  uint16_t iomap_base;
} __attribute__((packed)) tss_entry_t;

/* TSS static instance */
static tss_entry_t tss;

/* ============================================================ */
/*                  GDT TABLOSU                                 */
/* ============================================================ */

/* 6 adet GDT girdisi: Null + KCode + KData + UCode + UData + TSS */
static gdt_entry_t gdt_entries[6];
static gdt_ptr_t gdt_pointer;

/* ============================================================ */
/*              DAHILI: GDT GIRDISI AYARLA                      */
/* ============================================================ */

static void gdt_set_entry(int index, uint32_t base, uint32_t limit,
                          uint8_t access, uint8_t gran) {
  gdt_entries[index].base_low = (uint16_t)(base & 0xFFFF);
  gdt_entries[index].base_middle = (uint8_t)((base >> 16) & 0xFF);
  gdt_entries[index].base_high = (uint8_t)((base >> 24) & 0xFF);
  gdt_entries[index].limit_low = (uint16_t)(limit & 0xFFFF);
  gdt_entries[index].granularity =
      (uint8_t)((gran & 0xF0) | ((limit >> 16) & 0x0F));
  gdt_entries[index].access = access;
}

/* ============================================================ */
/*                  TSS BAŞLATMA                                */
/* ============================================================ */

/*
 * tss_write - TSS descriptor'ını GDT[5]'e yazar.
 *
 * TSS farklı bir descriptor tipidir:
 *   Access byte 0x89 = Present, Ring 0, 32-bit TSS (Available)
 *   Granularity 0x00 = byte granularity, TSS boyutu küçük
 */
static void tss_write(int gdt_index, uint32_t ss0, uint32_t esp0) {
  uint32_t base = (uint32_t)&tss;
  uint32_t limit = sizeof(tss_entry_t) - 1;

  /* TSS'i sıfırla */
  uint8_t *tss_bytes = (uint8_t *)&tss;
  for (uint32_t i = 0; i < sizeof(tss_entry_t); i++) {
    tss_bytes[i] = 0;
  }

  /* Kernel yığın bilgilerini ayarla */
  tss.ss0 = ss0;   /* Ring 0 yığın segmenti = Kernel Data (0x10) */
  tss.esp0 = esp0; /* Ring 0 yığın işaretçisi                    */

  /* I/O izin haritası TSS boyutunun dışında → tüm portlar yasak */
  tss.iomap_base = (uint16_t)sizeof(tss_entry_t);

  /* CS ve SS ileride context switch için (şimdilik 0) */
  tss.cs = 0x08 | 0x03; /* Kernel Code + RPL3 (iret dönüşü için) */
  tss.ss = 0x10;
  tss.ds = 0x10;
  tss.es = 0x10;
  tss.fs = 0x10;
  tss.gs = 0x10;

  /*
   * GDT'ye TSS descriptor yaz.
   * Access: 0x89 = Present(1), DPL=0, Type=0x9 (32-bit TSS Available)
   * Granularity: 0x00 (byte granularity)
   */
  gdt_set_entry(gdt_index, base, limit, 0x89, 0x00);
}

/* ============================================================ */
/*                  GDT BAŞLATMA                                */
/* ============================================================ */

void init_gdt(void) {
  gdt_pointer.limit = (sizeof(gdt_entry_t) * 6) - 1;
  gdt_pointer.base = (uint32_t)&gdt_entries;

  /* [0] Null Descriptor */
  gdt_set_entry(0, 0, 0, 0, 0);

  /* [1] Kernel Code Segment (0x08) - Ring 0 */
  gdt_set_entry(1, 0x00000000, 0xFFFFF, 0x9A, 0xCF);

  /* [2] Kernel Data Segment (0x10) - Ring 0 */
  gdt_set_entry(2, 0x00000000, 0xFFFFF, 0x92, 0xCF);

  /* [3] User Code Segment (0x18) - Ring 3 */
  gdt_set_entry(3, 0x00000000, 0xFFFFF, 0xFA, 0xCF);

  /* [4] User Data Segment (0x20) - Ring 3 */
  gdt_set_entry(4, 0x00000000, 0xFFFFF, 0xF2, 0xCF);

  /* [5] TSS (0x28) - Ring 0 yığın bilgilerini tutar */
  /* esp0 geçici değer, kernel_main'de güncellenir */
  tss_write(5, GDT_KERNEL_DATA_SEG, 0);

  gdt_flush((uint32_t)&gdt_pointer);

  /*
   * TSS'i ltr (Load Task Register) ile işlemciye yükle.
   * 0x28 = GDT[5] indeksi (5 × 8 = 40 = 0x28)
   * Alt 2 bit RPL'dir, ancak TSS için 0 olmalıdır.
   * ltr sadece bir kez çağrılır.
   */
  __asm__ volatile("mov $0x2B, %%ax; ltr %%ax" : : : "ax");
}

/*
 * tss_set_kernel_stack - Ring 3'teki kesmelerde kullanılacak
 * kernel yığınını günceller. Görev değiştiğinde çağrılır.
 */
void tss_set_kernel_stack(uint32_t esp0) { tss.esp0 = esp0; }
