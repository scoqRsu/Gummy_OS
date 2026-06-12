/*
 * Gummy OS - Multiboot 1 Baslik Dosyasi
 *
 * Multiboot 1 spesifikasyonuna uygun veri yapilari.
 * Bootloader (GRUB/QEMU) kerneli yukledikten sonra EBX yazmacinda
 * bu yapinin bellekteki adresini verir.
 *
 * Referans: https://www.gnu.org/software/grub/manual/multiboot/multiboot.html
 */

#ifndef MULTIBOOT_H
#define MULTIBOOT_H

#include <stdint.h>

/* ============================================================ */
/*                  MULTIBOOT SABITLERI                          */
/* ============================================================ */

/*
 * Bootloader EAX yazmacina bu degeri yazar.
 * Kernelimiz bu degeri kontrol ederek Multiboot uyumlulugunu dogrular.
 * NOT: Boot header magic'i (0x1BADB002) ile KARISTIRILMAMALI!
 */
#define MULTIBOOT_BOOTLOADER_MAGIC 0x2BADB002

/* ============================================================ */
/*            MULTIBOOT FLAGS BIT MASKELERI                     */
/* ============================================================ */

/*
 * multiboot_info.flags alani, hangi bilgilerin gecerli oldugunu belirtir.
 * Her bit belirli bir alanin bootloader tarafindan doldurulup
 * doldurulmadigini gosterir.
 */
#define MULTIBOOT_FLAG_MEM (1 << 0)     /* mem_lower/mem_upper gecerli   */
#define MULTIBOOT_FLAG_DEVICE (1 << 1)  /* boot_device gecerli           */
#define MULTIBOOT_FLAG_CMDLINE (1 << 2) /* cmdline gecerli               */
#define MULTIBOOT_FLAG_MODS (1 << 3)    /* mods_count/mods_addr gecerli  */
#define MULTIBOOT_FLAG_MMAP (1 << 6)    /* mmap_length/mmap_addr gecerli */
#define MULTIBOOT_FLAG_VBE (1 << 11)    /* vbe_control_info/mode_info    */

/* ============================================================ */
/*                  MULTIBOOT MODULE YAPISI                     */
/* ============================================================ */

/*
 * Bootloader tarafindan yuklenen ek modulleri tanimlar.
 * Ornegin: initrd, disk imajlari, kullanici programlari vs.
 *
 * Her modul icin bellekteki baslangic ve bitis adresi verilir.
 */
typedef struct {
  uint32_t mod_start; /* Modulun bellekteki baslangic adresi         */
  uint32_t mod_end;   /* Modulun bellekteki bitis adresi             */
  uint32_t cmdline;   /* Module verilen komut satiri (string adresi) */
  uint32_t reserved;  /* Kullanilmaz, 0 olmali                       */
} __attribute__((packed)) multiboot_module_t;

/* ============================================================ */
/*          MULTIBOOT BELLEK HARITASI GIRISI                    */
/* ============================================================ */

/*
 * Bellek haritasi (memory map) girisi.
 * BIOS'tan alinan fiziksel bellek bolgelerini tanimlar.
 *
 * type degerleri:
 *   1 = Kullanilabilir RAM
 *   2 = Ayrilmis (reserved)
 *   3 = ACPI geri kazanilabilir
 *   4 = ACPI NVS
 *   5 = Bozuk (bad memory)
 */
typedef struct {
  uint32_t size;      /* Bu girisin boyutu (size alani haric)        */
  uint64_t base_addr; /* Bellek bolgesinin baslangic adresi          */
  uint64_t length;    /* Bellek bolgesinin uzunlugu (byte)           */
  uint32_t type;      /* Bolge tipi (1=RAM, 2=reserved, vs.)         */
} __attribute__((packed)) multiboot_mmap_entry_t;

/* ============================================================ */
/*                  MULTIBOOT INFO YAPISI                       */
/* ============================================================ */

/*
 * Ana Multiboot bilgi yapisi.
 * Bootloader bu yapiyi doldurur ve adresini EBX'e yazar.
 *
 * 'flags' alani, asagidaki alanlarin hangilerinin gecerli oldugunu
 * belirler. Bir alani okumadan once ilgili flags bitini kontrol etmek
 * ZORUNLUDUR.
 */
typedef struct {
  /* Hangi alanlarin gecerli oldugunu belirten bayraklar */
  uint32_t flags;

  /* [Bit 0] Bellek bilgisi (KB cinsinden) */
  uint32_t mem_lower; /* Alt bellek: 0-640KB arasi kullanilabilir KB */
  uint32_t mem_upper; /* Ust bellek: 1MB sonrasi kullanilabilir KB   */

  /* [Bit 1] Boot edilen disk/partition bilgisi */
  uint32_t boot_device;

  /* [Bit 2] Kernel komut satiri (string adresi) */
  uint32_t cmdline;

  /* [Bit 3] Yuklenen modul sayisi ve adresleri */
  uint32_t mods_count; /* Yuklenen modul sayisi                       */
  uint32_t mods_addr;  /* multiboot_module_t dizisinin adresi         */

  /* [Bit 4-5] ELF sembol tablosu bilgileri (su an kullanmiyoruz) */
  uint32_t syms[4];

  /* [Bit 6] Bellek haritasi */
  uint32_t mmap_length; /* Bellek haritasinin toplam boyutu (byte)     */
  uint32_t mmap_addr;   /* multiboot_mmap_entry_t dizisinin adresi     */

  /* [Bit 7] Surucu bilgisi */
  uint32_t drives_length;
  uint32_t drives_addr;

  /* [Bit 8] ROM konfigürasyon tablosu */
  uint32_t config_table;

  /* [Bit 9] Bootloader ismi (string adresi) */
  uint32_t boot_loader_name;

  /* [Bit 10] APM tablosu */
  uint32_t apm_table;

  /* [Bit 11-12] VBE bilgileri */
  uint32_t vbe_control_info;
  uint32_t vbe_mode_info;
  uint16_t vbe_mode;
  uint16_t vbe_interface_seg;
  uint16_t vbe_interface_off;
  uint16_t vbe_interface_len;

} __attribute__((packed)) multiboot_info_t;

#endif /* MULTIBOOT_H */
