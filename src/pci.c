/*
 * Gummy OS - PCI Bus Tarama Uygulamasi
 *
 * PCI Configuration Space erisimi (Port I/O: 0xCF8, 0xCFC) ile
 * tum PCI veri yolunu tarar ve Intel E1000 ag kartini tespit eder.
 *
 * 3 dongulu tarama: Bus (0-255), Device (0-31), Function (0-7)
 * Multi-function cihazlari dogru sekilde tarar.
 *
 * Standart C kutuphanesi KULLANILMAZ.
 */

#include "pci.h"
#include "vga.h"

/* ============================================================ */
/*              INLINE PORT I/O (Kernel Tarafi)                  */
/* ============================================================ */

static inline void pci_outl(uint16_t port, uint32_t value) {
    __asm__ volatile("outl %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint32_t pci_inl(uint16_t port) {
    uint32_t value;
    __asm__ volatile("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

/* ============================================================ */
/*              GLOBAL E1000 BILGISI                             */
/* ============================================================ */

static pci_device_t g_e1000 = {
    .bus          = 0,
    .slot         = 0,
    .func         = 0,
    .header_type  = 0,
    .vendor_id    = 0,
    .device_id    = 0,
    .class_code   = 0,
    .subclass     = 0,
    .bar0         = 0,
    .bar0_raw     = 0,
    .bar1         = 0,
    .irq_line     = 0,
    .bar0_is_mmio = 0,
    .found        = 0,
    ._pad         = 0
};

/* ============================================================ */
/*         PCI CONFIGURATION SPACE OKUMA / YAZMA                */
/* ============================================================ */

/*
 * PCI Config adres formati (Port 0xCF8):
 *   Bit 31    : Enable bit (1)
 *   Bit 23-16 : Bus numarasi
 *   Bit 15-11 : Device (Slot) numarasi
 *   Bit 10-8  : Function numarasi
 *   Bit 7-2   : Register ofseti (4-byte hizali)
 *   Bit 1-0   : 0
 */
static inline uint32_t pci_make_address(uint8_t bus, uint8_t slot,
                                        uint8_t func, uint8_t offset) {
    return (uint32_t)((1u << 31)                  |
           ((uint32_t)bus  << 16)                  |
           ((uint32_t)(slot & 0x1Fu) << 11)        |
           ((uint32_t)(func & 0x07u) << 8)         |
           ((uint32_t)(offset & 0xFCu)));
}

uint32_t pci_read_config_32(uint8_t bus, uint8_t slot, uint8_t func,
                            uint8_t offset) {
    pci_outl(PCI_CONFIG_ADDR, pci_make_address(bus, slot, func, offset));
    return pci_inl(PCI_CONFIG_DATA);
}

void pci_write_config_32(uint8_t bus, uint8_t slot, uint8_t func,
                         uint8_t offset, uint32_t value) {
    pci_outl(PCI_CONFIG_ADDR, pci_make_address(bus, slot, func, offset));
    pci_outl(PCI_CONFIG_DATA, value);
}

/* Geriye uyumluluk: eski pci_read_config ismiyle de cagrilabilsin */
uint32_t pci_read_config(uint8_t bus, uint8_t slot, uint8_t func,
                         uint8_t offset) {
    return pci_read_config_32(bus, slot, func, offset);
}

/* ============================================================ */
/*              PCI SINIF ISMI YARDIMCISI                        */
/* ============================================================ */

static const char *pci_class_name(uint8_t class_code) {
    switch (class_code) {
    case 0x00: return "Eski";
    case 0x01: return "Depolama";
    case 0x02: return "Ag";
    case 0x03: return "Goruntu";
    case 0x04: return "Multimedia";
    case 0x05: return "Bellek";
    case 0x06: return "Kopru";
    case 0x07: return "Iletisim";
    case 0x08: return "Sistem";
    case 0x09: return "Giris";
    case 0x0A: return "Docking";
    case 0x0B: return "Islemci";
    case 0x0C: return "Seri Bus";
    default:   return "Diger";
    }
}

/* ============================================================ */
/*              PCI TEKIL FONKSIYON TARAMA                       */
/* ============================================================ */

/*
 * pci_check_function - Belirli bir Bus/Device/Function'i kontrol eder.
 *
 * Vendor ID gecerliyse bilgileri VGA'ya loglar.
 * Intel E1000 tespit edilirse g_e1000 yapisina kaydeder.
 *
 * Donus: 1 = gecerli aygit bulundu, 0 = bu function'da aygit yok
 */
static int pci_check_function(uint8_t bus, uint8_t slot, uint8_t func,
                               uint32_t *device_count) {
    uint8_t col_cyan   = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
    uint8_t col_white  = VGA_MAKE_COLOR(VGA_WHITE, VGA_BLACK);
    uint8_t col_green  = VGA_MAKE_COLOR(VGA_LIGHT_GREEN, VGA_BLACK);
    uint8_t col_yellow = VGA_MAKE_COLOR(VGA_YELLOW, VGA_BLACK);

    /* Register 0x00: Vendor ID (alt 16 bit) + Device ID (ust 16 bit) */
    uint32_t reg0 = pci_read_config_32(bus, slot, func, 0x00);
    uint16_t vendor = (uint16_t)(reg0 & 0xFFFF);
    uint16_t device = (uint16_t)(reg0 >> 16);

    if (vendor == 0xFFFF || vendor == 0x0000)
        return 0; /* Bu function'da aygit yok */

    /* Register 0x08: Class (byte 3), Subclass (byte 2) */
    uint32_t reg2 = pci_read_config_32(bus, slot, func, 0x08);
    uint8_t class_code = (uint8_t)(reg2 >> 24);
    uint8_t subclass   = (uint8_t)(reg2 >> 16);

    /* Register 0x0C: Header Type (byte 2) */
    uint32_t reg3 = pci_read_config_32(bus, slot, func, 0x0C);
    uint8_t header_type = (uint8_t)(reg3 >> 16);

    (*device_count)++;

    /* Log: [PCI] Bus:X Dev:Y Fn:Z V:XXXX D:XXXX [Sinif] */
    vga_print("[PCI] Bus:", col_cyan);
    vga_print_num((uint32_t)bus, col_white);
    vga_print(" Dev:", col_cyan);
    vga_print_num((uint32_t)slot, col_white);
    vga_print(" Fn:", col_cyan);
    vga_print_num((uint32_t)func, col_white);
    vga_print(" V:", col_cyan);
    vga_print_hex((uint32_t)vendor, col_white);
    vga_print(" D:", col_cyan);
    vga_print_hex((uint32_t)device, col_white);
    vga_print(" [", col_cyan);
    vga_print(pci_class_name(class_code), col_yellow);
    vga_print("]\n", col_cyan);

    /* Intel E1000 kontrolu */
    if (vendor == E1000_VENDOR_ID && device == E1000_DEVICE_ID) {
        /* BAR0: Register 0x10 (ham deger) */
        uint32_t bar0_raw = pci_read_config_32(bus, slot, func, PCI_BAR0);
        /* BAR1: Register 0x14 */
        uint32_t bar1_raw = pci_read_config_32(bus, slot, func, PCI_BAR1);
        /* IRQ Line: Register 0x3C, alt 8 bit */
        uint32_t irq_reg = pci_read_config_32(bus, slot, func, PCI_IRQ_LINE);
        uint8_t irq_line = (uint8_t)(irq_reg & 0xFF);

        /* BAR0 tip kontrolu: Bit 0 = 0 → MMIO, Bit 0 = 1 → I/O */
        uint8_t is_mmio = (bar0_raw & PCI_BAR_IO_MASK) ? 0u : 1u;
        uint32_t bar0_addr = is_mmio ? (bar0_raw & PCI_BAR_MMIO_MASK)
                                     : (bar0_raw & PCI_BAR_IO_BASE_MASK);

        g_e1000.bus          = bus;
        g_e1000.slot         = slot;
        g_e1000.func         = func;
        g_e1000.header_type  = header_type;
        g_e1000.vendor_id    = vendor;
        g_e1000.device_id    = device;
        g_e1000.class_code   = class_code;
        g_e1000.subclass     = subclass;
        g_e1000.bar0         = bar0_addr;
        g_e1000.bar0_raw     = bar0_raw;
        g_e1000.bar1         = bar1_raw & PCI_BAR_MMIO_MASK;
        g_e1000.irq_line     = irq_line;
        g_e1000.bar0_is_mmio = is_mmio;
        g_e1000.found        = 1;

        /* Ozel log: E1000 bulundu */
        vga_print("\n", col_cyan);
        vga_print("========================================\n", col_green);
        vga_print("  [PCI] Intel E1000 Bulundu!\n", col_green);
        vga_print("========================================\n", col_green);
        vga_print("[PCI] Bus: ", col_cyan);
        vga_print_num((uint32_t)bus, col_white);
        vga_print("  Dev: ", col_cyan);
        vga_print_num((uint32_t)slot, col_white);
        vga_print("  Fn: ", col_cyan);
        vga_print_num((uint32_t)func, col_white);
        vga_print("\n", col_cyan);
        vga_print("[PCI] BAR0 (", col_cyan);
        vga_print(is_mmio ? "MMIO" : "I/O ", col_yellow);
        vga_print("): ", col_cyan);
        vga_print_hex(bar0_addr, col_white);
        vga_print("\n", col_cyan);
        vga_print("[PCI] IRQ Line:    ", col_cyan);
        vga_print_num((uint32_t)irq_line, col_white);
        vga_print("\n", col_cyan);
        vga_print("========================================\n", col_green);
        vga_print("\n", col_cyan);
    }

    (void)subclass;
    return 1;
}

/* ============================================================ */
/*              PCI VERI YOLU TARAMA (3 Dongulu)                 */
/* ============================================================ */

/*
 * pci_scan_bus - Tum PCI veri yolunu tarar.
 *
 * 3 dongulu tarama: Bus 0-255, Device 0-31, Function 0-7.
 *
 * Function 0'da aygit bulunamazsa diger function'lar atlanir.
 * Header Type'in bit 7'si (0x80) set ise multi-function cihaz
 * olarak kabul edilir ve function 1-7 de taranir.
 */
static void pci_scan_all(void) {
    uint8_t col_cyan   = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
    uint8_t col_white  = VGA_MAKE_COLOR(VGA_WHITE, VGA_BLACK);

    uint32_t device_count = 0;

    for (uint16_t bus = 0; bus < 256; bus++) {
        for (uint8_t slot = 0; slot < 32; slot++) {
            /* Function 0'i kontrol et — yoksa bu device'i atla */
            uint32_t reg0 = pci_read_config_32((uint8_t)bus, slot, 0, 0x00);
            uint16_t vendor0 = (uint16_t)(reg0 & 0xFFFF);

            if (vendor0 == 0xFFFF)
                continue;

            /* Function 0'i isle */
            pci_check_function((uint8_t)bus, slot, 0, &device_count);

            /* Multi-function cihaz mi kontrol et */
            uint32_t reg_hdr = pci_read_config_32((uint8_t)bus, slot, 0, 0x0C);
            uint8_t hdr_type = (uint8_t)(reg_hdr >> 16);

            if (hdr_type & PCI_HEADER_MULTIFUNCTION) {
                /* Function 1-7'yi tara */
                for (uint8_t func = 1; func < 8; func++) {
                    pci_check_function((uint8_t)bus, slot, func,
                                       &device_count);
                }
            }
        }
    }

    /* Ozet */
    vga_print("[PCI] Toplam aygit: ", col_cyan);
    vga_print_num(device_count, col_white);
    vga_print("\n", col_cyan);

    if (!g_e1000.found) {
        uint8_t col_red    = VGA_MAKE_COLOR(VGA_LIGHT_RED, VGA_BLACK);
        uint8_t col_yellow = VGA_MAKE_COLOR(VGA_YELLOW, VGA_BLACK);
        vga_print("[PCI] UYARI: Intel E1000 ag karti bulunamadi!\n", col_red);
        vga_print("[PCI] QEMU: -netdev user,id=u1 -device e1000,netdev=u1\n",
                  col_yellow);
    }
}

/* ============================================================ */
/*              PCI BASLATMA                                     */
/* ============================================================ */

void pci_init(void) {
    uint8_t col_cyan  = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
    uint8_t col_green = VGA_MAKE_COLOR(VGA_LIGHT_GREEN, VGA_BLACK);
    uint8_t col_gray  = VGA_MAKE_COLOR(VGA_LIGHT_GRAY, VGA_BLACK);

    vga_print("\n", col_gray);
    vga_print("========================================\n", col_cyan);
    vga_print("  PCI VERI YOLU TARAMASI\n", col_cyan);
    vga_print("========================================\n", col_cyan);
    vga_print("[PCI] 3 dongulu tarama baslatiliyor...\n", col_green);
    vga_print("[PCI] Bus: 0-255, Dev: 0-31, Fn: 0-7\n", col_green);

    pci_scan_all();

    vga_print("[PCI] Tarama tamamlandi.\n", col_green);
}

/* ============================================================ */
/*              E1000 BILGI ERISIMI                              */
/* ============================================================ */

pci_device_t pci_get_e1000_info(void) {
    return g_e1000;
}
