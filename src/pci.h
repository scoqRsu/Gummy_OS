/*
 * Gummy OS - PCI Bus Tarama Baslik Dosyasi
 *
 * PCI Configuration Space erisimi (Port 0xCF8 / 0xCFC) ve
 * Intel E1000 ag karti tespiti icin sabitler ve fonksiyonlar.
 *
 * 3 dongulu tarama: Bus (0-255), Device (0-31), Function (0-7)
 *
 * Standart C kutuphanesi KULLANILMAZ.
 */

#ifndef PCI_H
#define PCI_H

#include <stdint.h>

/* ============================================================ */
/*                  PCI I/O PORT SABITLERI                       */
/* ============================================================ */

#define PCI_CONFIG_ADDR  0xCF8u  /* Configuration Address Register */
#define PCI_CONFIG_DATA  0xCFCu  /* Configuration Data Register    */

/* ============================================================ */
/*                  PCI CONFIGURATION OFFSETS                    */
/* ============================================================ */

#define PCI_VENDOR_ID      0x00u  /* 16-bit Vendor ID              */
#define PCI_DEVICE_ID      0x02u  /* 16-bit Device ID              */
#define PCI_COMMAND        0x04u  /* 16-bit Command Register       */
#define PCI_STATUS         0x06u  /* 16-bit Status Register        */
#define PCI_REVISION       0x08u  /* 8-bit  Revision ID            */
#define PCI_PROG_IF        0x09u  /* 8-bit  Programming Interface  */
#define PCI_SUBCLASS       0x0Au  /* 8-bit  Subclass               */
#define PCI_CLASS          0x0Bu  /* 8-bit  Class Code             */
#define PCI_HEADER_TYPE    0x0Eu  /* 8-bit  Header Type            */
#define PCI_BAR0           0x10u  /* 32-bit Base Address Register 0 */
#define PCI_BAR1           0x14u  /* 32-bit Base Address Register 1 */
#define PCI_BAR2           0x18u  /* 32-bit Base Address Register 2 */
#define PCI_BAR3           0x1Cu  /* 32-bit Base Address Register 3 */
#define PCI_BAR4           0x20u  /* 32-bit Base Address Register 4 */
#define PCI_BAR5           0x24u  /* 32-bit Base Address Register 5 */
#define PCI_IRQ_LINE       0x3Cu  /* 8-bit  Interrupt Line (IRQ)   */
#define PCI_IRQ_PIN        0x3Du  /* 8-bit  Interrupt Pin          */

/* BAR tipi bitleri */
#define PCI_BAR_IO_MASK    0x01u  /* Bit 0: 1=I/O, 0=MMIO         */
#define PCI_BAR_MMIO_MASK  0xFFFFFFF0u /* MMIO adres maskesi       */
#define PCI_BAR_IO_BASE_MASK 0xFFFFFFFCu /* I/O adres maskesi      */

/* Header Type bayraklari */
#define PCI_HEADER_MULTIFUNCTION 0x80u /* Multi-function cihaz     */

/* ============================================================ */
/*                  INTEL E1000 SABITLERI                        */
/* ============================================================ */

#define E1000_VENDOR_ID  0x8086u  /* Intel Corporation             */
#define E1000_DEVICE_ID  0x100Eu  /* 82540EM (QEMU varsayilani)    */

/* ============================================================ */
/*                  PCI AYGIT YAPISI                             */
/* ============================================================ */

typedef struct {
    uint8_t  bus;          /* PCI bus numarasi (0-255)     */
    uint8_t  slot;         /* PCI device numarasi (0-31)   */
    uint8_t  func;         /* PCI function numarasi (0-7)  */
    uint8_t  header_type;  /* Header tipi                  */
    uint16_t vendor_id;    /* Vendor ID                    */
    uint16_t device_id;    /* Device ID                    */
    uint8_t  class_code;   /* Class kodu                   */
    uint8_t  subclass;     /* Alt sinif kodu               */
    uint32_t bar0;         /* BAR0 (maskelenmis adres)     */
    uint32_t bar0_raw;     /* BAR0 (ham deger, tip bilgisi)*/
    uint32_t bar1;         /* BAR1                         */
    uint8_t  irq_line;     /* Interrupt Line (IRQ)         */
    uint8_t  bar0_is_mmio; /* BAR0 tipi: 1=MMIO, 0=I/O    */
    uint8_t  found;        /* Aygit bulundu mu? (1/0)      */
    uint8_t  _pad;         /* Hizalama                     */
} pci_device_t;

/* ============================================================ */
/*                  FONKSIYON PROTOTIPLERI                       */
/* ============================================================ */

/*
 * pci_read_config_32 - PCI Configuration Space'ten 32-bit deger okur.
 *
 * Port 0xCF8'e adres yazilir, 0xCFC'den veri okunur.
 * Offset 4-byte hizali olmalidir (alt 2 bit maskelenir).
 */
uint32_t pci_read_config_32(uint8_t bus, uint8_t slot, uint8_t func,
                            uint8_t offset);

/*
 * pci_write_config_32 - PCI Configuration Space'e 32-bit deger yazar.
 *
 * Port 0xCF8'e adres yazilir, 0xCFC'ye veri yazilir.
 */
void pci_write_config_32(uint8_t bus, uint8_t slot, uint8_t func,
                         uint8_t offset, uint32_t value);

/*
 * pci_init - PCI veri yolunu tarar ve bilinen aygitlari tespit eder.
 *
 * 3 dongulu tarama: Bus 0-255, Device 0-31, Function 0-7
 * Intel E1000 ag karti bulunursa BAR0 ve IRQ bilgisini cekirdek
 * loguna basar ve dahili yapiya kaydeder.
 */
void pci_init(void);

/*
 * pci_get_e1000_info - Tespit edilen E1000 bilgisini dondurur.
 *
 * E1000 bulunmussa found=1 olan dolu yapiyi dondurur.
 * Bulunamadiysa found=0 olan bos yapiyi dondurur.
 */
pci_device_t pci_get_e1000_info(void);

#endif /* PCI_H */
