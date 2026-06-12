/*
 * Gummy OS - Boot Assembly (GNU Assembler / AT&T sozdizimi)
 *
 * Bu dosya isletim sisteminin ilk calisacak kodudur.
 * Gorevi:
 *   1. Multiboot 1 basligini tanimlamak (bootloader kerneli tanir)
 *   2. Yigini (stack) ayarlamak
 *   3. C kodundaki kernel_main fonksiyonunu cagirmak
 */

/* ============================================================ */
/*                  MULTIBOOT 1 BASLIGI                         */
/* ============================================================ */

/* Multiboot 1 standart sabitleri */
.set MULTIBOOT_MAGIC,   0x1BADB002  /* Bootloader bu sihirli sayiyi arar       */
/*
 * Bayraklar (Multiboot Header Flags):
 *  bit 0: Modulleri 4KB hizalar
 *  bit 1: Bellek bilgisi iste (mem_lower/mem_upper)
 *  bit 2: Grafik modu iste (asagidaki mode_type/width/height/depth alanlari)
 */
.set MULTIBOOT_FLAGS,   0x00000007  /* Hizalama + bellek bilgisi + grafik modu */
/* Checksum: magic + flags + checksum = 0 olmali (bootloader dogrulama yapar) */
.set MULTIBOOT_CHECKSUM, -(MULTIBOOT_MAGIC + MULTIBOOT_FLAGS)

/* .multiboot bolumu: linker.ld'de en basa yerlestirilir */
.section .multiboot
.align 4                            /* 4-byte hizalama (Multiboot gereksinimi)  */
    .long MULTIBOOT_MAGIC            /* Sihirli sayi: 0x1BADB002               */
    .long MULTIBOOT_FLAGS            /* Bayraklar                              */
    .long MULTIBOOT_CHECKSUM         /* Dogrulama toplami                      */
    /* Offset 12-28: Adres alanlari (flags bit 16 kapali, sifir padding) */
    .long 0                          /* header_addr  (kullanilmiyor)           */
    .long 0                          /* load_addr    (kullanilmiyor)           */
    .long 0                          /* load_end_addr(kullanilmiyor)           */
    .long 0                          /* bss_end_addr (kullanilmiyor)           */
    .long 0                          /* entry_addr   (kullanilmiyor)           */
    /* Offset 32-44: Grafik mod istegi (flags bit 2 acik) */
    .long 0                          /* mode_type: 0 = Linear grafik (VBE)    */
    .long 1024                       /* width  */
    .long 768                        /* height */
    .long 32                         /* depth  */

/* ============================================================ */
/*                   YIGIN (STACK) ALANI                        */
/* ============================================================ */

/* .bss bolumunde 16KB'lik bir yigin ayiriyoruz */
.section .bss
.align 16                            /* 16-byte hizalama (x86 ABI gereksinimi)  */
stack_bottom:
    .skip 16384                      /* 16 KB = 16384 byte yigin alani          */
.global stack_top
stack_top:

/* ============================================================ */
/*                  GIRIS NOKTASI: _start                       */
/* ============================================================ */

.section .text
.global _start                       /* Linker'a: bu, programin baslangic noktasi */
.type _start, @function

_start:
    /* Kesmeleri kapat (GDT/IDT kurulmadan kesme olusmasin) */
    cli

    /* Yigin isaretcisini (ESP) ayarla - yigin yukari dogru buyur */
    mov $stack_top, %esp

    /*
     * Multiboot bilgilerini kernel_main'e arguman olarak gonder.
     * Bootloader (GRUB/QEMU) kerneli yukledikten sonra:
     *   EAX = Multiboot Magic Number (0x2BADB002 olmali)
     *   EBX = Multiboot Info yapisinin bellekteki adresi
     *
     * cdecl cagirma kurali: argumanlar sagdan sola itilir.
     * kernel_main(uint32_t magic, uint32_t multiboot_info_addr)
     */
    push %ebx               /* 2. arguman: Multiboot Info adresi     */
    push %eax               /* 1. arguman: Magic Number (0x2BADB002) */

    /* C kodundaki kernel_main fonksiyonunu cagir */
    call kernel_main

    /* kernel_main'den donerse (donmemeli), CPU'yu durdur */
    cli                              /* Kesmeleri (interrupts) kapat            */
.hang:
    hlt                              /* CPU'yu durdur (guc tasarrufu)           */
    jmp .hang                        /* Guvenlk icin sonsuz dongu              */
