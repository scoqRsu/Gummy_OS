/*
 * Gummy OS - Kullanıcı Modülü Linker Scripti
 *
 * Modül 0x00800000 (8MB) adresinden başlar.
 * Bu adres kernel'in identity map alanının (0-8MB) hemen dışında.
 *
 * 8MB sınırı önemli:
 *   0x000000 - 0x7FFFFF : Kernel alanı (identity mapped, Ring 0)
 *   0x800000 - ...       : Kullanıcı alanı (modül sayfaları, Ring 3)
 *
 * Bu izolasyon sayesinde modül kernel belleğine erişmez.
 */

ENTRY(_start)

SECTIONS
{
    . = 0x00800000;

    .text ALIGN(16) :
    {
        *(.text)
    }

    .rodata ALIGN(4096) :
    {
        *(.rodata)
        *(.rodata.*)
    }

    .data ALIGN(4096) :
    {
        *(.data)
    }

    .bss ALIGN(4096) :
    {
        *(.bss)
        *(COMMON)
    }
}
