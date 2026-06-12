/*
 * Gummy OS - Intel E1000 Ag Karti Surucu Uygulamasi
 *
 * PCI BAR0 uzerinden MMIO erisimi ile E1000 kartini baslatir:
 *   1. BAR0 adresini sayfa tablolarina map eder (identity, write-through)
 *   2. Karti resetler ve Link Up durumuna getirir
 *   3. MAC adresini RAL/RAH kayitcilarindan okur
 *   4. RX Descriptor Ring'i kurar (16 descriptor, 2048 byte buffer)
 *   5. Receive Control (RCTL) yapilandirir
 *
 * Referans: Intel 82540EM Software Developer's Manual
 * Standart C kutuphanesi KULLANILMAZ.
 */

#include "e1000.h"
#include "pci.h"
#include "paging.h"
#include "pmm.h"
#include "vga.h"
#include "gdt_idt.h"
#include "timer.h"

/* ============================================================ */
/*              MMIO ERISIM FONKSIYONLARI                        */
/* ============================================================ */

/* E1000 MMIO base adresi (BAR0'dan alinir) */
static volatile uint32_t *e1000_mmio_base = (volatile uint32_t *)0;

/*
 * e1000_read_reg - MMIO uzerinden 32-bit kayitci oku.
 * Her kayitci 4-byte hizali, offset byte cinsindendir.
 */
static inline uint32_t e1000_read_reg(uint32_t offset) {
    return *((volatile uint32_t *)((uint8_t *)e1000_mmio_base + offset));
}

/*
 * e1000_write_reg - MMIO uzerinden 32-bit kayitci yaz.
 */
static inline void e1000_write_reg(uint32_t offset, uint32_t value) {
    *((volatile uint32_t *)((uint8_t *)e1000_mmio_base + offset)) = value;
}

/* ============================================================ */
/*              RX DESCRIPTOR RING                               */
/* ============================================================ */

/*
 * RX Descriptor Ring: 16 adet descriptor, her biri 16 byte.
 * Toplam = 16 * 16 = 256 byte.
 * 128-byte hizali olmali (E1000 gereksinimi: 16 byte'in kati).
 *
 * Her descriptor icin ayri 2048 byte'lik buffer tahsis edilir.
 */
static e1000_rx_desc_t rx_descs[E1000_NUM_RX_DESC]
    __attribute__((aligned(16)));

/* Her descriptor'un buffer fiziksel adresleri */
static uint32_t rx_buffers[E1000_NUM_RX_DESC];

/* Mevcut RX tail indeksi */
static uint32_t rx_cur = 0;

/* ============================================================ */
/*              TX DESCRIPTOR RING                               */
/* ============================================================ */

static e1000_tx_desc_t tx_descs[E1000_NUM_TX_DESC]
    __attribute__((aligned(16)));

static uint32_t tx_buffers[E1000_NUM_TX_DESC];
static uint32_t tx_cur = 0;

/* ============================================================ */
/*              GLOBAL NIC DURUMU                                */
/* ============================================================ */

static e1000_nic_status_t g_nic_status = {
    .mac         = {0, 0, 0, 0, 0, 0},
    .link_up     = 0,
    .initialized = 0,
    .speed       = 0,
    .rx_count      = 0,
    .bar0          = 0,
    .irq           = 0,
    .last_src_mac  = {0},
    .last_eth_type = 0
};

/* ============================================================ */
/*              ARP CACHE                                        */
/* ============================================================ */

static arp_cache_entry_t arp_cache[ARP_CACHE_SIZE];
static uint32_t arp_cache_next = 0; /* Sonraki yazilacak slot (round-robin) */

/* ============================================================ */
/*              RX PAKET KUYRUGU                                 */
/* ============================================================ */

static net_rx_slot_t rx_queue[NET_RX_QUEUE_SIZE];
static volatile uint32_t rxq_head = 0; /* IRQ handler yazar  */
static volatile uint32_t rxq_tail = 0; /* recv_packet okur   */

/* ============================================================ */
/*              MMIO ADRES MAP ETME                              */
/* ============================================================ */

/*
 * E1000'in MMIO adres alanini (128KB = 0x20000 byte) cekirdek
 * sayfa tablolarina identity-map eder.
 *
 * PAGE_KERNEL (Present + Writable) + PAGE_NOCACHE (onbellek devre disi)
 * bayraklariyla esler. MMIO icin cache devre disi birakmak zorunludur.
 */
static void e1000_map_mmio(uint32_t bar0_phys) {
    uint32_t mmio_size = 0x20000u; /* 128KB — E1000 register alani */
    uint32_t addr;

    for (addr = bar0_phys; addr < bar0_phys + mmio_size; addr += 4096u) {
        paging_map(addr, addr,
                   (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE |
                             PAGE_WRITETHRU));
    }
}

/* ============================================================ */
/*              EEPROM OKUMA                                      */
/* ============================================================ */

/*
 * e1000_eeprom_read - EEPROM'dan 16-bit deger okur.
 *
 * EERD register'i uzerinden:
 *   1. Adres + START bitini yaz
 *   2. DONE bitini bekle
 *   3. Veriyi oku (ust 16 bit)
 *
 * Donus: 16-bit EEPROM degeri
 */
static uint16_t e1000_eeprom_read(uint8_t addr) {
    uint32_t val;
    uint32_t timeout = 10000u;

    e1000_write_reg(E1000_REG_EERD,
                    ((uint32_t)addr << 8) | E1000_EERD_START);

    while (timeout > 0u) {
        val = e1000_read_reg(E1000_REG_EERD);
        if (val & E1000_EERD_DONE)
            return (uint16_t)(val >> 16);
        timeout--;
    }

    return 0u; /* Timeout — EEPROM okunamadi */
}

/* ============================================================ */
/*              MAC ADRESI OKUMA                                 */
/* ============================================================ */

/*
 * e1000_read_mac - MAC adresini RAL/RAH kayitcilarindan okur.
 *
 * RAL (0x5400): MAC[0..3] (alt 32 bit)
 * RAH (0x5404): MAC[4..5] (alt 16 bit)
 *
 * Eger RAL sifirse, EEPROM uzerinden okuma denenir.
 */
static void e1000_read_mac(void) {
    uint32_t ral = e1000_read_reg(E1000_REG_RAL);
    uint32_t rah = e1000_read_reg(E1000_REG_RAH);

    if (ral != 0u) {
        /* RAL/RAH'dan dogrudan oku */
        g_nic_status.mac[0] = (uint8_t)(ral & 0xFF);
        g_nic_status.mac[1] = (uint8_t)((ral >> 8) & 0xFF);
        g_nic_status.mac[2] = (uint8_t)((ral >> 16) & 0xFF);
        g_nic_status.mac[3] = (uint8_t)((ral >> 24) & 0xFF);
        g_nic_status.mac[4] = (uint8_t)(rah & 0xFF);
        g_nic_status.mac[5] = (uint8_t)((rah >> 8) & 0xFF);
    } else {
        /* EEPROM fallback */
        uint16_t word0 = e1000_eeprom_read(0x00);
        uint16_t word1 = e1000_eeprom_read(0x01);
        uint16_t word2 = e1000_eeprom_read(0x02);

        g_nic_status.mac[0] = (uint8_t)(word0 & 0xFF);
        g_nic_status.mac[1] = (uint8_t)(word0 >> 8);
        g_nic_status.mac[2] = (uint8_t)(word1 & 0xFF);
        g_nic_status.mac[3] = (uint8_t)(word1 >> 8);
        g_nic_status.mac[4] = (uint8_t)(word2 & 0xFF);
        g_nic_status.mac[5] = (uint8_t)(word2 >> 8);
    }

    /* Okunan MAC adresini karta yaz (Adres 0) ve Gecerli (Address Valid) kil */
    uint32_t ral_write = (uint32_t)g_nic_status.mac[0] |
                         ((uint32_t)g_nic_status.mac[1] << 8) |
                         ((uint32_t)g_nic_status.mac[2] << 16) |
                         ((uint32_t)g_nic_status.mac[3] << 24);

    uint32_t rah_write = (uint32_t)g_nic_status.mac[4] |
                         ((uint32_t)g_nic_status.mac[5] << 8) |
                         E1000_RAH_AV;

    e1000_write_reg(E1000_REG_RAL, ral_write);
    e1000_write_reg(E1000_REG_RAH, rah_write);
}

/* ============================================================ */
/*              RX DESCRIPTOR RING KURULUMU                      */
/* ============================================================ */

/*
 * e1000_init_rx - RX Descriptor Ring'i kurar.
 *
 * 1. Her descriptor icin PMM'den 2048 byte buffer tahsis eder
 * 2. Descriptor'lara buffer adreslerini yazar
 * 3. Ring'in fiziksel adresini RDBAL/RDBAH'a bildirir
 * 4. Ring uzunlugunu RDLEN'e yazar
 * 5. Head/Tail indekslerini ayarlar
 */
static void e1000_init_rx(void) {
    uint32_t i;

    /* Her descriptor icin buffer tahsis et */
    for (i = 0; i < E1000_NUM_RX_DESC; i++) {
        /* pmm_alloc_block() 4KB sayfa dondurur, 2048 byte yeterli */
        uint32_t buf = (uint32_t)(uintptr_t)pmm_alloc_block();

        if (!buf) {
            /* Bellek yetersiz — mevcut descriptorlarla devam */
            break;
        }

        /* Buffer'i sayfa tablosuna map et (identity) */
        paging_map(buf, buf,
                   (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE));

        rx_buffers[i] = buf;
        rx_descs[i].addr     = (uint64_t)buf;
        rx_descs[i].status   = 0;
        rx_descs[i].length   = 0;
        rx_descs[i].checksum = 0;
        rx_descs[i].errors   = 0;
        rx_descs[i].special  = 0;
    }

    /* Ring fiziksel adresi — identity map oldugu icin sanal == fiziksel */
    uint32_t ring_phys = (uint32_t)(uintptr_t)&rx_descs[0];

    /* Ring'in kendisini de map et (kernel .bss icinde olmali ama garanti) */
    paging_map(ring_phys & ~0xFFFu, ring_phys & ~0xFFFu,
               (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE));

    /* RDBAL: RX Descriptor Base Address Low (32-bit sistemde tum adres) */
    e1000_write_reg(E1000_REG_RDBAL, ring_phys);
    e1000_write_reg(E1000_REG_RDBAH, 0u); /* 32-bit sistem — ust 32 bit 0 */

    /* RDLEN: Ring uzunlugu (byte cinsinden, 128-byte hizali) */
    e1000_write_reg(E1000_REG_RDLEN,
                    (uint32_t)(E1000_NUM_RX_DESC * sizeof(e1000_rx_desc_t)));

    /* Head = 0, Tail = NUM_RX_DESC - 1 (tum descriptor'lar hazir) */
    e1000_write_reg(E1000_REG_RDH, 0u);
    e1000_write_reg(E1000_REG_RDT, E1000_NUM_RX_DESC - 1u);

    rx_cur = 0u;
}

/* ============================================================ */
/*              TX DESCRIPTOR RING KURULUMU                      */
/* ============================================================ */

/*
 * e1000_init_tx - TX Descriptor Ring'i kurar.
 */
static void e1000_init_tx(void) {
    uint32_t i;

    for (i = 0; i < E1000_NUM_TX_DESC; i++) {
        uint32_t buf = (uint32_t)(uintptr_t)pmm_alloc_block();
        if (!buf) {
            break;
        }

        paging_map(buf, buf,
                   (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE));

        tx_buffers[i] = buf;
        tx_descs[i].addr   = (uint64_t)buf;
        tx_descs[i].length = 0;
        tx_descs[i].cso    = 0;
        tx_descs[i].cmd    = 0;
        tx_descs[i].status = E1000_TXD_STAT_DD; /* Bastan DD set edelim ki gonderime hazir olsun */
        tx_descs[i].css    = 0;
        tx_descs[i].special= 0;
    }

    uint32_t ring_phys = (uint32_t)(uintptr_t)&tx_descs[0];

    paging_map(ring_phys & ~0xFFFu, ring_phys & ~0xFFFu,
               (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE));

    e1000_write_reg(E1000_REG_TDBAL, ring_phys);
    e1000_write_reg(E1000_REG_TDBAH, 0u);
    e1000_write_reg(E1000_REG_TDLEN,
                    (uint32_t)(E1000_NUM_TX_DESC * sizeof(e1000_tx_desc_t)));

    e1000_write_reg(E1000_REG_TDH, 0u);
    e1000_write_reg(E1000_REG_TDT, 0u);

    tx_cur = 0u;

    /* TCTL yapilandirmasi (Enable + Pad Short Packets) */
    e1000_write_reg(E1000_REG_TCTL, E1000_TCTL_EN | E1000_TCTL_PSP);
}

/* ============================================================ */
/*              MULTICAST TABLOSUNU TEMIZLE                      */
/* ============================================================ */

static void e1000_clear_multicast(void) {
    uint32_t i;
    /* MTA: 128 x 32-bit = 512 byte */
    for (i = 0; i < 128u; i++) {
        e1000_write_reg(E1000_REG_MTA + (i * 4u), 0u);
    }
}

/* ============================================================ */
/*              LINK DURUMU KONTROL                              */
/* ============================================================ */

static void e1000_check_link(void) {
    uint32_t status = e1000_read_reg(E1000_REG_STATUS);

    g_nic_status.link_up = (status & E1000_STATUS_LU) ? 1u : 0u;

    /* Hiz tespiti */
    uint32_t speed_bits = (status >> 6) & 3u;
    switch (speed_bits) {
    case 0u: g_nic_status.speed = 10u;   break;
    case 1u: g_nic_status.speed = 100u;  break;
    case 2u: /* fallthrough */
    case 3u: g_nic_status.speed = 1000u; break;
    }
}

/* ============================================================ */
/*              MAC ADRESI EKRANA BASMA (VGA)                    */
/* ============================================================ */

static void e1000_print_mac(void) {
    uint8_t col_white  = VGA_MAKE_COLOR(VGA_WHITE, VGA_BLACK);
    uint8_t col_yellow = VGA_MAKE_COLOR(VGA_YELLOW, VGA_BLACK);

    char hex_buf[3];
    const char hex_chars[] = "0123456789ABCDEF";

    for (int i = 0; i < 6; i++) {
        uint8_t byte = g_nic_status.mac[i];
        hex_buf[0] = hex_chars[(byte >> 4) & 0x0F];
        hex_buf[1] = hex_chars[byte & 0x0F];
        hex_buf[2] = '\0';
        vga_print(hex_buf, col_yellow);
        if (i < 5)
            vga_print(":", col_white);
    }
}

/* ============================================================ */
/*              INTERRUPT ISLEYICI (ISR)                         */
/* ============================================================ */

static uint16_t ntohs(uint16_t netshort) {
    return (uint16_t)(((netshort & 0xFFu) << 8) | ((netshort & 0xFF00u) >> 8));
}

/*
 * arp_cache_update - ARP cache'e yeni bir IP→MAC eslestirmesi ekler.
 * Ayni IP zaten varsa gunceller, yoksa round-robin ile yer acar.
 */
static void arp_cache_update(uint32_t ip, const uint8_t *mac) {
    uint32_t i;
    /* Mevcut girdi var mi? */
    for (i = 0; i < ARP_CACHE_SIZE; i++) {
        if (arp_cache[i].valid && arp_cache[i].ip == ip) {
            for (int j = 0; j < 6; j++) arp_cache[i].mac[j] = mac[j];
            return;
        }
    }
    /* Yeni girdi ekle (round-robin) */
    i = arp_cache_next;
    arp_cache[i].ip = ip;
    for (int j = 0; j < 6; j++) arp_cache[i].mac[j] = mac[j];
    arp_cache[i].valid = 1;
    arp_cache_next = (arp_cache_next + 1) % ARP_CACHE_SIZE;
}

/*
 * rxq_enqueue - Alinan ham paketi RX kuyruğuna kopyalar.
 * Kuyruk doluysa en eski paket üzerine yazılır.
 */
static void rxq_enqueue(const uint8_t *data, uint16_t len) {
    uint32_t next_head;
    if (len > NET_RX_PKT_MAX) len = NET_RX_PKT_MAX;

    next_head = (rxq_head + 1) % NET_RX_QUEUE_SIZE;

    /* Paketi kopyala */
    for (uint16_t i = 0; i < len; i++)
        rx_queue[rxq_head].data[i] = data[i];
    rx_queue[rxq_head].length = len;

    rxq_head = next_head;

    /* Kuyruk tastiysa tail'i de ilerlet (eski paketi at) */
    if (rxq_head == rxq_tail)
        rxq_tail = (rxq_tail + 1) % NET_RX_QUEUE_SIZE;
}

static void e1000_irq_handler(void *regs_ptr) {
    (void)regs_ptr;
    uint32_t icr = e1000_read_reg(E1000_REG_ICR);

    /* Paket mi alindi? */
    if (icr & E1000_ICR_RXT0) {
        /* Halka uzerinde hazir olan tum paketleri isler */
        while (rx_descs[rx_cur].status & E1000_RXD_STATUS_DD) {
            uint8_t *buf = (uint8_t *)(uintptr_t)rx_buffers[rx_cur];
            uint16_t pkt_len = rx_descs[rx_cur].length;
            ethernet_frame_t *frame = (ethernet_frame_t *)buf;

            g_nic_status.rx_count++;
            g_nic_status.last_eth_type = ntohs(frame->eth_type);

            for (int i = 0; i < 6; i++) {
                g_nic_status.last_src_mac[i] = frame->src_mac[i];
            }

            /* ARP Reply otomatik isleme (EthType 0x0806, Opcode 2) */
            if (g_nic_status.last_eth_type == 0x0806u && pkt_len >= 42u) {
                arp_packet_t *arp = (arp_packet_t *)(buf + 14);
                if (ntohs(arp->opcode) == 2u) {
                    uint32_t sender_ip;
                    /* Network byte order IP'yi olduğu gibi sakla */
                    sender_ip = (uint32_t)arp->sender_ip[0] |
                                ((uint32_t)arp->sender_ip[1] << 8) |
                                ((uint32_t)arp->sender_ip[2] << 16) |
                                ((uint32_t)arp->sender_ip[3] << 24);
                    arp_cache_update(sender_ip, arp->sender_mac);
                }
            }

            /* Paketi RX kuyruğuna ekle */
            rxq_enqueue(buf, pkt_len);

            /* Descriptor'u temizle ve siradakine gec */
            rx_descs[rx_cur].status = 0;
            uint32_t old_cur = rx_cur;
            rx_cur = (rx_cur + 1) % E1000_NUM_RX_DESC;

            /* Donanimi haberdar et */
            e1000_write_reg(E1000_REG_RDT, old_cur);
        }
    }
}

/* ============================================================ */
/*              E1000 BASLATMA                                   */
/* ============================================================ */

void e1000_init(void) {
    pci_device_t e1000_pci;
    uint32_t ctrl;

    uint8_t col_cyan   = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
    uint8_t col_green  = VGA_MAKE_COLOR(VGA_LIGHT_GREEN, VGA_BLACK);
    uint8_t col_white  = VGA_MAKE_COLOR(VGA_WHITE, VGA_BLACK);
    uint8_t col_yellow = VGA_MAKE_COLOR(VGA_YELLOW, VGA_BLACK);
    uint8_t col_red    = VGA_MAKE_COLOR(VGA_LIGHT_RED, VGA_BLACK);
    uint8_t col_gray   = VGA_MAKE_COLOR(VGA_LIGHT_GRAY, VGA_BLACK);

    /* PCI'dan E1000 bilgisini al */
    e1000_pci = pci_get_e1000_info();
    if (!e1000_pci.found) {
        vga_print("[E1000] Ag karti PCI'da bulunamadi, atlaniyor.\n", col_red);
        return;
    }

    vga_print("\n", col_gray);
    vga_print("========================================\n", col_cyan);
    vga_print("  E1000 AG KARTI BASLATMA\n", col_cyan);
    vga_print("========================================\n", col_cyan);

    /* BAR0 bilgilerini kaydet */
    g_nic_status.bar0 = e1000_pci.bar0;
    g_nic_status.irq  = (uint32_t)e1000_pci.irq_line;

    /* 1. MMIO adresini sayfa tablolarina map et */
    vga_print("[E1000] MMIO map: ", col_cyan);
    vga_print_hex(e1000_pci.bar0, col_white);
    vga_print(" (128KB)...", col_cyan);
    e1000_map_mmio(e1000_pci.bar0);
    e1000_mmio_base = (volatile uint32_t *)(uintptr_t)e1000_pci.bar0;
    vga_print(" OK\n", col_green);

    /* PCI Command Register: Bus Master + Memory Space Enable */
    {
        uint32_t cmd_reg = pci_read_config_32(e1000_pci.bus, e1000_pci.slot,
                                               e1000_pci.func, 0x04);
        cmd_reg |= (1u << 1) | (1u << 2); /* Memory Space + Bus Master */
        pci_write_config_32(e1000_pci.bus, e1000_pci.slot,
                            e1000_pci.func, 0x04, cmd_reg);
    }

    /* 2. Karti resetle */
    vga_print("[E1000] Reset...", col_cyan);
    ctrl = e1000_read_reg(E1000_REG_CTRL);
    e1000_write_reg(E1000_REG_CTRL, ctrl | E1000_CTRL_RST);

    /* RST bitinin temizlenmesini bekle (basit gecikme) */
    for (volatile uint32_t delay = 0; delay < 100000u; delay++) {
        __asm__ volatile("nop");
    }
    vga_print(" OK\n", col_green);

    /* 3. Kesmeleri devre disi birak (simdilik) */
    e1000_write_reg(E1000_REG_IMC, 0xFFFFFFFFu);
    /* Bekleyen kesmeleri temizle */
    (void)e1000_read_reg(E1000_REG_ICR);

    /* 4. Link Up — CTRL.SLU bitini set et */
    vga_print("[E1000] Link Up...", col_cyan);
    ctrl = e1000_read_reg(E1000_REG_CTRL);
    ctrl |= E1000_CTRL_SLU;
    e1000_write_reg(E1000_REG_CTRL, ctrl);
    vga_print(" OK\n", col_green);

    /* 5. MAC adresini oku */
    vga_print("[E1000] MAC: ", col_cyan);
    e1000_read_mac();
    e1000_print_mac();
    vga_print("\n", col_cyan);

    /* 6. Multicast tablosunu temizle */
    e1000_clear_multicast();

    /* 7. RX ve TX Descriptor Ring'leri kur */
    vga_print("[E1000] RX/TX Ring kuruluyor...", col_cyan);
    e1000_init_rx();
    e1000_init_tx();
    vga_print(" OK\n", col_green);

    /* 8. Receive Control (RCTL) yapilandir */
    vga_print("[E1000] RCTL yapilandiriliyor...", col_cyan);
    e1000_write_reg(E1000_REG_RCTL,
                    E1000_RCTL_EN          |  /* Receiver Enable        */
                    E1000_RCTL_UPE         |  /* Unicast Promiscuous    */
                    E1000_RCTL_MPE         |  /* Multicast Promiscuous  */
                    E1000_RCTL_BAM         |  /* Broadcast Accept       */
                    E1000_RCTL_BSIZE_2048  |  /* Buffer Size = 2048     */
                    E1000_RCTL_SECRC);        /* Strip CRC              */
    /* NOT: SBP (Store Bad Packets) kasitli olarak KAPALI */
    vga_print(" OK\n", col_green);

    /* 9. Link durumunu kontrol et */
    e1000_check_link();
    vga_print("[E1000] Link: ", col_cyan);
    if (g_nic_status.link_up) {
        vga_print("UP ", col_green);
        vga_print_num(g_nic_status.speed, col_white);
        vga_print(" Mbps\n", col_green);
    } else {
        vga_print("DOWN\n", col_yellow);
    }

    /* 10. Paket Alim Kesmesini (RXT0) Etkinlestir */
    irq_register((uint8_t)g_nic_status.irq, e1000_irq_handler);
    e1000_write_reg(E1000_REG_IMS, E1000_ICR_RXT0);

    /* PIC'teki IRQ maskesini kaldir — bu olmadan kesme CPU'ya ulasamaz */
    pic_unmask_irq((uint8_t)g_nic_status.irq);

    vga_print("[E1000] RXT0 Kesmesi (IRQ ", col_cyan);
    vga_print_num(g_nic_status.irq, col_white);
    vga_print(") aktif.\n", col_cyan);

    g_nic_status.initialized = 1;

    vga_print("========================================\n", col_cyan);
    vga_print("[E1000] Surucu baslatildi.\n", col_green);

    (void)col_red;
}

/* ============================================================ */
/*              NIC DURUM SORGULAMA                              */
/* ============================================================ */

e1000_nic_status_t e1000_get_nic_status(void) {
    /* Link durumunu guncelle (canli sorgu) */
    if (g_nic_status.initialized && e1000_mmio_base) {
        e1000_check_link();
    }

    return g_nic_status;
}

/* ============================================================ */
/*              PAKET GONDERME (TX)                              */
/* ============================================================ */

void e1000_send_packet(const void *data, uint16_t length) {
    if (!g_nic_status.initialized || !data || length == 0) return;
    if (length > 2048) length = 2048; /* Buf maxSize */

    uint32_t old_cur = tx_cur;
    
    /* Gonderilecek veriyi DMA buffer'ina kopyala */
    uint8_t *dest = (uint8_t *)(uintptr_t)tx_buffers[old_cur];
    const uint8_t *src = (const uint8_t *)data;
    for (uint16_t i = 0; i < length; i++) {
        dest[i] = src[i];
    }

    /* Descriptor'u guncelle */
    tx_descs[old_cur].length = length;
    tx_descs[old_cur].status = 0; /* Gonderiliyor asamasinda sifirlanir */
    tx_descs[old_cur].cmd = E1000_TXD_CMD_EOP | E1000_TXD_CMD_IFCS | E1000_TXD_CMD_RS;

    /* Tail isaretcisini ilerlet ve donanima paket oldugunu bildir */
    tx_cur = (tx_cur + 1) % E1000_NUM_TX_DESC;
    e1000_write_reg(E1000_REG_TDT, tx_cur);

    /* Paketin donanim tarafindan basariyla islenmesini (DD=1) bekle */
    while (!(tx_descs[old_cur].status & E1000_TXD_STAT_DD)) {
        __asm__ volatile("pause");
    }
}

/* ============================================================ */
/*              PAKET ALMA (RX Queue)                            */
/* ============================================================ */

uint16_t e1000_recv_packet(void *buf, uint16_t max_len) {
    uint16_t len;
    uint16_t copy_len;
    uint16_t i;

    if (rxq_tail == rxq_head)
        return 0; /* Kuyruk bos */

    len = rx_queue[rxq_tail].length;
    copy_len = (len < max_len) ? len : max_len;

    for (i = 0; i < copy_len; i++)
        ((uint8_t *)buf)[i] = rx_queue[rxq_tail].data[i];

    rxq_tail = (rxq_tail + 1) % NET_RX_QUEUE_SIZE;
    return copy_len;
}

/* ============================================================ */
/*              ARP CACHE SORGULAMA                              */
/* ============================================================ */

int e1000_arp_lookup(uint32_t ip, uint8_t *mac_out) {
    for (uint32_t i = 0; i < ARP_CACHE_SIZE; i++) {
        if (arp_cache[i].valid && arp_cache[i].ip == ip) {
            for (int j = 0; j < 6; j++)
                mac_out[j] = arp_cache[i].mac[j];
            return 1;
        }
    }
    return 0;
}
