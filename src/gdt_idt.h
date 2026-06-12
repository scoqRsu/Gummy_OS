/*
 * Gummy OS - GDT & IDT Baslik Dosyasi
 *
 * Global Descriptor Table (GDT): x86 islemcide bellek segmentasyonunu tanimlar.
 *   Hangi bellek bolgelerine hangi ayricalik seviyesinde (Ring)
 * erisilebilecegini belirler.
 *
 * Interrupt Descriptor Table (IDT): Kesme (interrupt) ve istisna (exception)
 *   olustiginda CPU'nun hangi fonksiyonu cagıracagini tanimlar.
 */

#ifndef GDT_IDT_H
#define GDT_IDT_H

#include <stdint.h>

/* ============================================================ */
/*                  SEGMENT SECICI SABITLERI                     */
/* ============================================================ */

/*
 * Segment seciciler (selectors), GDT'deki giris indeksini gosterir.
 * Her GDT girdisi 8 byte oldugu icin indeks * 8 ile hesaplanir.
 *
 * Alt 2 bit RPL (Requested Privilege Level) icin ayrilmistir.
 *   0x00 = Ring 0 (Kernel)
 *   0x03 = Ring 3 (User)
 */
#define GDT_KERNEL_CODE_SEG 0x08 /* GDT[1]: Kernel Code (Ring 0) */
#define GDT_KERNEL_DATA_SEG 0x10 /* GDT[2]: Kernel Data (Ring 0) */
#define GDT_USER_CODE_SEG 0x18   /* GDT[3]: User Code   (Ring 3) */
#define GDT_USER_DATA_SEG 0x20   /* GDT[4]: User Data   (Ring 3) */

/* ============================================================ */
/*                  GDT YAPILARI                                */
/* ============================================================ */

/*
 * GDT Girdisi (Entry) - 8 byte
 *
 * x86 segmentasyon miras yapisi nedeniyle alanlar dagilmistir:
 *   [limit_low:16] [base_low:16] [base_middle:8]
 *   [access:8] [granularity:8] [base_high:8]
 *
 * Access byte bitleri:
 *   Bit 7   : Present (1=gecerli segment)
 *   Bit 5-6 : DPL - Ayricalik seviyesi (0=Ring0, 3=Ring3)
 *   Bit 4   : Descriptor type (1=kod/veri segmenti)
 *   Bit 3   : Executable (1=kod, 0=veri)
 *   Bit 2   : Direction/Conforming
 *   Bit 1   : Read/Write (1=okunabilir kod / yazilabilir veri)
 *   Bit 0   : Accessed (CPU tarafindan ayarlanir)
 *
 * Granularity byte bitleri:
 *   Bit 7   : Granularity (1=4KB bloklari, 0=byte)
 *   Bit 6   : Size (1=32-bit, 0=16-bit)
 *   Bit 5-4 : 0 (ayrilmis)
 *   Bit 3-0 : Limit ust 4 biti
 */
typedef struct {
  uint16_t limit_low;  /* Segment limit alt 16 bit               */
  uint16_t base_low;   /* Segment base adresi alt 16 bit         */
  uint8_t base_middle; /* Segment base adresi orta 8 bit         */
  uint8_t access;      /* Erisim bayraklari (yukarida aciklanmis) */
  uint8_t granularity; /* Granularity + limit ust 4 bit          */
  uint8_t base_high;   /* Segment base adresi ust 8 bit          */
} __attribute__((packed)) gdt_entry_t;

/*
 * GDT Isaretcisi (Pointer) - lgdt komutu icin
 * CPU'ya GDT'nin bellekteki konumunu ve boyutunu bildirir.
 */
typedef struct {
  uint16_t limit; /* GDT toplam boyutu - 1 (byte cinsinden)  */
  uint32_t base;  /* GDT dizisinin bellekteki baslangic adresi */
} __attribute__((packed)) gdt_ptr_t;

/* ============================================================ */
/*                  IDT YAPILARI                                */
/* ============================================================ */

/*
 * IDT Girdisi (Entry) - 8 byte
 * Her kesme/istisna icin cagrilacak fonksiyonun adresini tutar.
 *
 * Fonksiyon adresi ikiye bolunmustur: alt 16 bit + ust 16 bit
 *
 * Type/Attr byte bitleri:
 *   Bit 7   : Present (1=bu girdi gecerli)
 *   Bit 5-6 : DPL - Hangi ring'den tetiklenebilir
 *   Bit 4   : Storage segment (0=kesme/trap gate icin)
 *   Bit 0-3 : Gate tipi (0xE=32-bit interrupt gate,
 *                         0xF=32-bit trap gate)
 */
typedef struct {
  uint16_t base_low;  /* ISR fonksiyon adresi alt 16 bit       */
  uint16_t selector;  /* Kod segmenti secicisi (genelde 0x08)  */
  uint8_t zero;       /* Her zaman 0                           */
  uint8_t type_attr;  /* Tip ve ozellik bayraklari             */
  uint16_t base_high; /* ISR fonksiyon adresi ust 16 bit       */
} __attribute__((packed)) idt_entry_t;

/*
 * IDT Isaretcisi (Pointer) - lidt komutu icin
 * CPU'ya IDT'nin bellekteki konumunu ve boyutunu bildirir.
 */
typedef struct {
  uint16_t limit; /* IDT toplam boyutu - 1 (byte cinsinden)  */
  uint32_t base;  /* IDT dizisinin bellekteki baslangic adresi */
} __attribute__((packed)) idt_ptr_t;

/* ============================================================ */
/*         ISR KAYIT YAPISI (Register State)                    */
/* ============================================================ */

/*
 * ISR cagrildiginda CPU ve Assembly stub'i tarafindan
 * yigina itilen tum yazmaclarin (register) anlık goruntusunu tutar.
 *
 * fault_handler bu yapiyi parametre olarak alir.
 */
typedef struct {
  /* Segment yazmaclari */
  uint32_t gs, fs, es, ds;

  /* pushad ile itilen genel amacli yazmaclar */
  uint32_t edi, esi, ebp, esp;
  uint32_t ebx, edx, ecx, eax;

  /* ISR stub tarafindan itilen bilgiler */
  uint32_t int_no;   /* Istisna/kesme numarasi (0-31)         */
  uint32_t err_code; /* Hata kodu (bazi istisnalar icin)       */

  /* CPU tarafindan otomatik itilen bilgiler */
  uint32_t eip;      /* Hatanin olustugu komut adresi          */
  uint32_t cs;       /* Kod segmenti                           */
  uint32_t eflags;   /* CPU bayraklari                         */
  uint32_t user_esp; /* Kullanici yigin isaretcisi (Ring 3'ten) */
  uint32_t user_ss;  /* Kullanici yigin segmenti  (Ring 3'ten) */
} __attribute__((packed)) isr_regs_t;

/* ============================================================ */
/*              IRQ HANDLER TIPI VE KAYIT                      */
/* ============================================================ */

/*
 * irq_handler_t - Bir IRQ için kayıtlı C callback fonksiyonunun tipi.
 * Timer, klavye gibi donanımların handler'ları bu tipte olmalıdır.
 */
typedef void (*irq_handler_t)(void *regs);

/* IRQ 0-15 için handler kaydet */
void irq_register(uint8_t irq_num, irq_handler_t handler);

/* IRQ stub'larından çağrılır: uygun handler'ı bulup dispatch eder,
 * ardından PIC'e EOI gönderir */
void irq_dispatch(isr_regs_t *regs);

/* ============================================================ */
/*                  FONKSIYON PROTOTIPLERI                      */
/* ============================================================ */

/* GDT'yi baslat: 6 segment (Null,KCode,KData,UCode,UData,TSS) + lgdt + ltr */
void init_gdt(void);

/* TSS'teki kernel yığın adresini güncelle (görev değişimi için) */
void tss_set_kernel_stack(uint32_t esp0);

/* assembly: iret ile Ring 3'e atla (task_asm.s) */
extern void switch_to_user_mode(uint32_t entry_point, uint32_t user_stack);

/* IDT'yi baslat: 256 girdi tanimla, ISR'leri kaydet, lidt ile yukle */
void init_idt(void);

/* Assembly fonksiyonlari (interrupts.s) */
extern void gdt_flush(uint32_t gdt_ptr_addr);
extern void idt_flush(uint32_t idt_ptr_addr);

/* ISR stub'lari (interrupts.s) - ilk 32 CPU istisnasi */
extern void isr0(void);
extern void isr1(void);
extern void isr2(void);
extern void isr3(void);
extern void isr4(void);
extern void isr5(void);
extern void isr6(void);
extern void isr7(void);
extern void isr8(void);
extern void isr9(void);
extern void isr10(void);
extern void isr11(void);
extern void isr12(void);
extern void isr13(void);
extern void isr14(void);
extern void isr15(void);
extern void isr16(void);
extern void isr17(void);
extern void isr18(void);
extern void isr19(void);
extern void isr20(void);
extern void isr21(void);
extern void isr22(void);
extern void isr23(void);
extern void isr24(void);
extern void isr25(void);
extern void isr26(void);
extern void isr27(void);
extern void isr28(void);
extern void isr29(void);
extern void isr30(void);
extern void isr31(void);

/* Syscall stub (interrupts.s) - int 0x80 */
extern void isr128(void);

/* IRQ stub'lari (interrupts.s) - donanim kesmeleri (IRQ 0-15) */
/* PIC remap sonrasi: IRQ 0-7 → INT 32-39, IRQ 8-15 → INT 40-47 */
extern void irq0(void);
extern void irq1(void);
extern void irq2(void);
extern void irq3(void);
extern void irq4(void);
extern void irq5(void);
extern void irq6(void);
extern void irq7(void);
extern void irq8(void);
extern void irq9(void);
extern void irq10(void);
extern void irq11(void);
extern void irq12(void);
extern void irq13(void);
extern void irq14(void);
extern void irq15(void);

#endif /* GDT_IDT_H */
