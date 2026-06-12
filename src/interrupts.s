/*
 * Gummy OS - Interrupt Assembly Rutinleri (GNU Assembler)
 *
 * Bu dosya uc ana bolum icerir:
 *   1. gdt_flush  : GDT'yi lgdt ile yukleyip segment yazmaclarini gunceller
 *   2. idt_flush  : IDT'yi lidt ile yukler
 *   3. ISR Stub'lari: CPU istisnalari (0-31) icin ortak cagri yapisi
 *
 * ISR Cagri Akisi:
 *   CPU istisnasi olusur -> isrN cagirilir -> yazmaclar yigina itilir
 *   -> isr_common_stub cagirilir -> fault_handler(regs) cagirilir
 */

.code32

/* ============================================================ */
/*                  GDT FLUSH (lgdt + segment guncelle)         */
/* ============================================================ */

.section .text
.global gdt_flush
.type gdt_flush, @function

/*
 * gdt_flush - GDT'yi islemciye yukler ve segment yazmaclarini gunceller.
 *
 * Parametre: yigindaki 4(%esp) = GDT pointer yapisinin adresi
 *
 * lgdt komutu GDT'yi yukler, ancak segment yazmaclarini
 * otomatik guncellemez. Bu nedenle:
 *   - CS icin far return (lret) teknigi kullanilir
 *   - DS, ES, FS, GS, SS dogrudan mov ile ayarlanir
 */
gdt_flush:
    mov 4(%esp), %eax       /* Parametre: gdt_ptr adresi              */
    lgdt (%eax)              /* GDT'yi islemciye yukle                 */

    /* Veri segment yazmaclarini Kernel Data Segment (0x10) yap */
    mov $0x10, %ax
    mov %ax, %ds             /* Data Segment                           */
    mov %ax, %es             /* Extra Segment                          */
    mov %ax, %fs             /* FS Segment                             */
    mov %ax, %gs             /* GS Segment                             */
    mov %ax, %ss             /* Stack Segment                          */

    /*
     * CS (Code Segment) dogrudan mov ile degistirilemez!
     * Far return (lret) teknigi ile yeni CS secicisini yukleriz.
     *
     * Yigina sirasyla: segment secicisi + donus adresi iteriz,
     * lret bunlari pop ederek CS:EIP'yi gunceller.
     *
     * Bu teknik ljmp'den daha guvenilirdir cunku
     * tum assembler'lar (GNU AS, Clang) ile uyumludur.
     */
    /*
     * CS'yi guncelle: numeric local label (1f) ile lret teknigi.
     * 1f = "ilerdeki 1 etiketi" (forward reference)
     * Bu form tum assembler'larda (GNU AS, Clang, NASM benzeri) calisir.
     */
    pushl $0x08              /* Yeni CS secicisi (Kernel Code Segment)  */
    pushl $1f                /* Donus adresi: asagidaki 1: etiketi      */
    lret                     /* Far return: pop EIP, pop CS             */
1:
    ret                      /* init_gdt'ye geri don                   */

/* ============================================================ */
/*                  IDT FLUSH (lidt)                            */
/* ============================================================ */

.global idt_flush
.type idt_flush, @function

/*
 * idt_flush - IDT'yi islemciye yukler.
 *
 * Parametre: yigindaki 4(%esp) = IDT pointer yapisinin adresi
 * lidt komutu IDT'yi yukler, boylece kesmeler yakalanabilir.
 */
idt_flush:
    mov 4(%esp), %eax       /* Parametre: idt_ptr adresi              */
    lidt (%eax)              /* IDT'yi islemciye yukle                 */
    ret

/* ============================================================ */
/*                  ISR STUB MAKROLARI                          */
/* ============================================================ */

/*
 * Bazi CPU istisnalari otomatik hata kodu (error code) iter,
 * bazilari itmez. Tutarlilik icin iki farkli makro kullaniriz.
 *
 * ISR_NO_ERR: Hata kodu itmeyen istisnalar icin (sahte 0 iter)
 * ISR_ERR   : Hata kodu iten istisnalar icin (CPU zaten itmistir)
 *
 * Yigin yapisi (isr_regs_t ile eslesir):
 *   [yigin ust] int_no -> err_code -> EIP -> CS -> EFLAGS
 *
 * NOT: CPU exception olusturdiginda yigina su sirada iter:
 *   EFLAGS, CS, EIP, [err_code]
 * Biz uzerine ekliyoruz:
 *   err_code (sahte veya CPU'dan), int_no
 */

/* Hata kodu ITMEYEN istisnalar icin makro */
.macro ISR_NO_ERR num
    .global isr\num
    .type isr\num, @function
    isr\num:
        push $0              /* Sahte hata kodu (tutarlilik icin)      */
        push $\num           /* Istisna numarasi                       */
        jmp isr_common_stub  /* Ortak isleyiciye git                   */
.endm

/* Hata kodu ITEN istisnalar icin makro */
.macro ISR_ERR num
    .global isr\num
    .type isr\num, @function
    isr\num:
        /* CPU zaten hata kodunu itmis, tekrar itmiyoruz */
        push $\num           /* Istisna numarasi                       */
        jmp isr_common_stub  /* Ortak isleyiciye git                   */
.endm

/* ============================================================ */
/*        ISR TANIMLARI (Exception 0-31)                        */
/* ============================================================ */

/*
 * Hangi istisna hata kodu iter? (Intel SDM, Vol. 3, Table 6-1)
 *   8  - Double Fault         (her zaman hata kodu = 0)
 *   10 - Invalid TSS          (hata kodu = secici)
 *   11 - Segment Not Present  (hata kodu = secici)
 *   12 - Stack-Segment Fault  (hata kodu = secici)
 *   13 - General Protection   (hata kodu = secici)
 *   14 - Page Fault           (hata kodu = hata bitleri)
 *   17 - Alignment Check      (hata kodu = 0)
 *   21 - Control Protection   (hata kodu)
 *   29 - VMM Communication    (hata kodu)
 *   30 - Security Exception   (hata kodu)
 */
ISR_NO_ERR 0               /*  0 - Division By Zero                   */
ISR_NO_ERR 1               /*  1 - Debug                              */
ISR_NO_ERR 2               /*  2 - Non-Maskable Interrupt             */
ISR_NO_ERR 3               /*  3 - Breakpoint                         */
ISR_NO_ERR 4               /*  4 - Overflow                           */
ISR_NO_ERR 5               /*  5 - Bound Range Exceeded               */
ISR_NO_ERR 6               /*  6 - Invalid Opcode                     */
ISR_NO_ERR 7               /*  7 - Device Not Available               */
ISR_ERR    8               /*  8 - Double Fault                       */
ISR_NO_ERR 9               /*  9 - Coprocessor Segment Overrun        */
ISR_ERR    10              /* 10 - Invalid TSS                        */
ISR_ERR    11              /* 11 - Segment Not Present                */
ISR_ERR    12              /* 12 - Stack-Segment Fault                */
ISR_ERR    13              /* 13 - General Protection Fault           */
ISR_ERR    14              /* 14 - Page Fault                         */
ISR_NO_ERR 15              /* 15 - Reserved                           */
ISR_NO_ERR 16              /* 16 - x87 FPU Error                      */
ISR_ERR    17              /* 17 - Alignment Check                    */
ISR_NO_ERR 18              /* 18 - Machine Check                      */
ISR_NO_ERR 19              /* 19 - SIMD Floating-Point                */
ISR_NO_ERR 20              /* 20 - Virtualization Exception            */
ISR_ERR    21              /* 21 - Control Protection                 */
ISR_NO_ERR 22              /* 22 - Reserved                           */
ISR_NO_ERR 23              /* 23 - Reserved                           */
ISR_NO_ERR 24              /* 24 - Reserved                           */
ISR_NO_ERR 25              /* 25 - Reserved                           */
ISR_NO_ERR 26              /* 26 - Reserved                           */
ISR_NO_ERR 27              /* 27 - Reserved                           */
ISR_NO_ERR 28              /* 28 - Hypervisor Injection                */
ISR_ERR    29              /* 29 - VMM Communication                   */
ISR_ERR    30              /* 30 - Security Exception                  */
ISR_NO_ERR 31              /* 31 - Reserved                           */

/* ============================================================ */
/*          DONANIM KESMESİ (IRQ) STUB MAKROSU                 */
/* ============================================================ */

/*
 * IRQ_HANDLER - Donanım kesmesi (IRQ) giriş noktası oluşturan makro.
 *
 * ISR stub'larından farkı:
 *   - CPU bir hata kodu ITMEZ (donanım kesmeleri için error code yok)
 *   - Her zaman sahte 0 error code itilir (isr_regs_t uyumluluğu için)
 *   - irq_common_stub'a atlar (isr_common_stub'dan ayrı çünkü
 *     PIC EOI burada gönderilir, fault_handler değil irq_dispatch çağrılır)
 *
 * irq_num : IRQ numarası (0-15)
 * int_num : IDT girdi numarası (32-47, PIC remapping sonrası)
 */
.macro IRQ_HANDLER irq_num, int_num
    .global irq\irq_num
    .type irq\irq_num, @function
    irq\irq_num:
        push $0           /* Sahte hata kodu (donanım IRQ'larında yok) */
        push $\int_num    /* IDT kesme numarası (IRQ 0 → 32, IRQ 1 → 33...) */
        jmp irq_common_stub
.endm

/* ============================================================ */
/*          IRQ STUB TANIMLARI (IRQ 0-15)                      */
/* ============================================================ */

/*
 * PIC remapping sonrası kesme vektörleri:
 *   IRQ 0  (Timer)       → INT 32  (0x20)
 *   IRQ 1  (Keyboard)    → INT 33  (0x21)
 *   IRQ 2  (Cascade)     → INT 34
 *   IRQ 3  (COM2)        → INT 35
 *   IRQ 4  (COM1)        → INT 36
 *   IRQ 5  (LPT2)        → INT 37
 *   IRQ 6  (Floppy)      → INT 38
 *   IRQ 7  (LPT1/Spurious)→ INT 39
 *   IRQ 8  (RTC)         → INT 40
 *   IRQ 9  (Free)        → INT 41
 *   IRQ 10 (Free)        → INT 42
 *   IRQ 11 (Free)        → INT 43
 *   IRQ 12 (PS/2 Mouse)  → INT 44
 *   IRQ 13 (FPU)         → INT 45
 *   IRQ 14 (ATA Primary) → INT 46
 *   IRQ 15 (ATA Sec.)    → INT 47
 */
IRQ_HANDLER 0,  32
IRQ_HANDLER 1,  33
IRQ_HANDLER 2,  34
IRQ_HANDLER 3,  35
IRQ_HANDLER 4,  36
IRQ_HANDLER 5,  37
IRQ_HANDLER 6,  38
IRQ_HANDLER 7,  39
IRQ_HANDLER 8,  40
IRQ_HANDLER 9,  41
IRQ_HANDLER 10, 42
IRQ_HANDLER 11, 43
IRQ_HANDLER 12, 44
IRQ_HANDLER 13, 45
IRQ_HANDLER 14, 46
IRQ_HANDLER 15, 47

/* ============================================================ */
/*           ORTAK IRQ İŞLEYİCİ (irq_common_stub)              */
/* ============================================================ */

/*
 * irq_common_stub - Tüm IRQ stub'ları buraya atlar.
 *
 * Yığın durumu buraya geldiğinde (aşağıdan yukarıya):
 *   [CPU'nun ittiği]  EFLAGS, CS, EIP
 *   [stub'ın ittiği] hata kodu (0), int_no (32-47)
 *
 * isr_regs_t yapısıyla tam uyumlu — fault_handler'daki gibi.
 *
 * irq_dispatch(regs) çağrısının ardından PIC'e EOI gönderilir.
 * (EOI, irq_dispatch içinde IRQ numarasına göre gönderilir.)
 */
irq_common_stub:
    /* Genel amaçlı yazmaçları kaydet */
    pusha

    /* Segment yazmaçlarını kaydet */
    push %ds
    push %es
    push %fs
    push %gs

    /* Segment yazmaçlarını kernel veri segmentine ayarla */
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs

    /* irq_dispatch(isr_regs_t* regs) çağır */
    /* ESP şu an isr_regs_t yapısının başını gösteriyor */
    push %esp               /* Parametre: isr_regs_t*               */
    call irq_dispatch
    add $4, %esp

    /* Segment yazmaçlarını geri yükle */
    pop %gs
    pop %fs
    pop %es
    pop %ds

    /* Yazmaçları geri yükle */
    popa

    /* int_no ve err_code yığından çıkar */
    add $8, %esp

    /* Kesmeden dön: EIP, CS, EFLAGS geri yüklenir */
    iret


/* ============================================================ */
/*              ORTAK ISR ISLEYICI (Common Stub)                */
/* ============================================================ */

/*
 * isr_common_stub - Tum ISR'ler buraya atlar.
 *
 * Bu noktada yigin durumu (ustten alta):
 *   [ESP+0]  = istisna numarasi  (push $num ile)
 *   [ESP+4]  = hata kodu         (CPU veya push $0 ile)
 *   [ESP+8]  = EIP               (CPU tarafindan itilmis)
 *   [ESP+12] = CS
 *   [ESP+16] = EFLAGS
 *
 * pusha sonrasi isr_regs_t yapisini tamamlar ve
 * C fonksiyonu fault_handler'a pointer gonderir.
 */
isr_common_stub:
    /* Genel amacli yazmacları kaydet (EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI) */
    pusha

    /* Segment yazmaclarini kaydet */
    push %ds
    push %es
    push %fs
    push %gs

    /* Veri segment yazmaclarini kernel data segment yap */
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs

    /*
     * C fonksiyonunu cagir: fault_handler(isr_regs_t* regs)
     * ESP, isr_regs_t yapisinin baslangicini gosteriyor
     */
    push %esp               /* Parametre: isr_regs_t* (yigin adresi)  */
    call fault_handler
    add $4, %esp            /* Parametreyi yigindan cikar              */

    /* Segment yazmaclarini geri yukle */
    pop %gs
    pop %fs
    pop %es
    pop %ds

    /* Yazmacları geri yukle */
    popa                     /* Genel amacli yazmaclar                  */
    add $8, %esp            /* int_no ve err_code'u yigindan cikar     */

    /* Kesme'den don: EIP, CS, EFLAGS'i geri yukle */
    iret

/* ============================================================ */
/*        SYSCALL STUB (int 0x80 = ISR 128)                     */
/* ============================================================ */

/*
 * isr128 - int 0x80 syscall giris noktasi.
 *
 * Ring 3'ten "int $0x80" komutu ile cagirilir.
 * ISR_NO_ERR makrosu gibi sahte error code (0) ve int_no (128) iter,
 * ancak isr_common_stub yerine syscall_common_stub'a atlar.
 *
 * Bu ayrim sayesinde syscall'lar fault_handler'a degil,
 * syscall_handler'a yonlendirilir.
 */
.global isr128
.type isr128, @function
isr128:
    push $0              /* Sahte hata kodu (tutarlilik icin)      */
    push $128            /* Kesme numarasi: 0x80 = 128             */
    jmp syscall_common_stub

/* ============================================================ */
/*        ORTAK SYSCALL ISLEYICI (syscall_common_stub)          */
/* ============================================================ */

/*
 * syscall_common_stub - int 0x80 icin ortak giris rutini.
 *
 * isr_common_stub ile ayni yazmac kaydetme/geri yukleme yapisini
 * kullanir, ancak fault_handler yerine syscall_handler cagrilir.
 *
 * Yigin durumu (isr_regs_t ile uyumlu):
 *   [pusha]  EDI ESI EBP ESP EBX EDX ECX EAX
 *   [stub]   int_no(128) err_code(0)
 *   [CPU]    EIP CS EFLAGS [user_ESP user_SS] (Ring gecisi varsa)
 */
syscall_common_stub:
    /* Genel amacli yazmacları kaydet */
    pusha

    /* Segment yazmaclarini kaydet */
    push %ds
    push %es
    push %fs
    push %gs

    /* Segment yazmaclarini kernel data segment yap */
    mov $0x10, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %fs
    mov %ax, %gs

    /* C fonksiyonunu cagir: syscall_handler(isr_regs_t* regs) */
    push %esp               /* Parametre: isr_regs_t* (yigin adresi) */
    call syscall_handler
    add $4, %esp            /* Parametreyi yigindan cikar              */

    /* Segment yazmaclarini geri yukle */
    pop %gs
    pop %fs
    pop %es
    pop %ds

    /* Yazmacları geri yukle */
    popa
    add $8, %esp            /* int_no ve err_code'u yigindan cikar     */

    /* Kesmeden don: EIP, CS, EFLAGS geri yuklenir */
    iret
