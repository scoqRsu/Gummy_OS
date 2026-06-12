/*
 * Gummy OS - Linker Script
 * 
 * Bu dosya, kernelin bellekte nasil yerlestirilecegini belirler.
 * QEMU/GRUB kerneli 1MB (0x100000) adresinden yukler.
 */

/* Programin baslangic noktasi: boot.s icindeki _start etiketi */
ENTRY(_start)

SECTIONS
{
    /* Kernel 1MB adresinden baslar (x86 standardi) */
    /* Ilk 1MB BIOS, VGA ve diger donanim icin ayrilmistir */
    . = 0x100000;

    /* .text bolumu: Multiboot basligi + calistirilabilir kod */
    /* Multiboot basligi .text icinde olmali ki LLD onu */
    /* yuklenebilir (loadable) bir ELF segmentine yerleştirsin */
    .text ALIGN(16) :
    {
        *(.multiboot)
        *(.text)
    }

    /* .rodata bolumu: Salt okunur veriler (sabitler, string'ler) */
    .rodata ALIGN(4096) :
    {
        *(.rodata)
    }

    /* .data bolumu: Ilk degeri atanmis global degiskenler */
    .data ALIGN(4096) :
    {
        *(.data)
    }

    /* .bss bolumu: Ilk degeri atanmamis global degiskenler (sifirlanir) */
    .bss ALIGN(4096) :
    {
        *(.bss)
        *(COMMON)
    }

    /*
     * end sembolü: Kernelin bellekte bittigi adres.
     * PMM, Bitmap'i bu adresin hemen ardindan baslatir.
     * extern uint32_t end; ile C kodundan erisilebilir.
     */
    end = ALIGN(4096);
}
