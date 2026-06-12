/*
 * Gummy OS - Intel E1000 Ag Karti Surucu Baslik Dosyasi
 *
 * PCI BAR0 uzerinden MMIO erisimi, MAC adresi okuma (RAL/RAH ve EEPROM),
 * RX Descriptor Ring kurulumu ve kart konfigurasyonu.
 *
 * Referans: Intel 82540EM (E1000) Software Developer's Manual
 *
 * Standart C kutuphanesi KULLANILMAZ.
 */

#ifndef E1000_H
#define E1000_H

#include <stdint.h>

/* ============================================================ */
/*                  E1000 REGISTER OFSETLERI                     */
/* ============================================================ */

/* Cihaz Kontrol */
#define E1000_REG_CTRL     0x0000u /* Device Control             */
#define E1000_REG_STATUS   0x0008u /* Device Status              */

/* Interrupt */
#define E1000_REG_ICR      0x00C0u /* Interrupt Cause Read       */
#define E1000_REG_IMS      0x00D0u /* Interrupt Mask Set         */
#define E1000_REG_IMC      0x00D8u /* Interrupt Mask Clear       */

#define E1000_ICR_RXT0     (1u << 7) /* Receiver Timer Interrupt */

/* Receive */
#define E1000_REG_RCTL     0x0100u /* Receive Control            */
#define E1000_REG_RDBAL    0x2800u /* RX Descriptor Base Low     */
#define E1000_REG_RDBAH    0x2804u /* RX Descriptor Base High    */
#define E1000_REG_RDLEN    0x2808u /* RX Descriptor Length       */
#define E1000_REG_RDH      0x2810u /* RX Descriptor Head         */
#define E1000_REG_RDT      0x2818u /* RX Descriptor Tail         */

/* Transmit */
#define E1000_REG_TCTL     0x0400u /* Transmit Control           */
#define E1000_REG_TDBAL    0x3800u /* TX Descriptor Base Low     */
#define E1000_REG_TDBAH    0x3804u /* TX Descriptor Base High    */
#define E1000_REG_TDLEN    0x3808u /* TX Descriptor Length        */
#define E1000_REG_TDH      0x3810u /* TX Descriptor Head         */
#define E1000_REG_TDT      0x3818u /* TX Descriptor Tail         */

/* MAC Adresi */
#define E1000_REG_RAL      0x5400u /* Receive Address Low        */
#define E1000_REG_RAH      0x5404u /* Receive Address High       */

/* EEPROM */
#define E1000_REG_EERD     0x0014u /* EEPROM Read                */

#define E1000_RAH_AV       (1u << 31) /* Address Valid           */

/* Multicast Tablosu */
#define E1000_REG_MTA      0x5200u /* Multicast Table Array      */

/* ============================================================ */
/*                  CTRL REGISTER BITLERI                        */
/* ============================================================ */

#define E1000_CTRL_SLU     (1u << 6)  /* Set Link Up             */
#define E1000_CTRL_RST     (1u << 26) /* Device Reset            */

/* ============================================================ */
/*                  STATUS REGISTER BITLERI                      */
/* ============================================================ */

#define E1000_STATUS_LU    (1u << 1)  /* Link Up                 */
#define E1000_STATUS_SPEED_MASK (3u << 6) /* Speed indication    */

/* ============================================================ */
/*                  RCTL REGISTER BITLERI                        */
/* ============================================================ */

#define E1000_RCTL_EN      (1u << 1)  /* Receiver Enable         */
#define E1000_RCTL_SBP     (1u << 2)  /* Store Bad Packets       */
#define E1000_RCTL_UPE     (1u << 3)  /* Unicast Promiscuous     */
#define E1000_RCTL_MPE     (1u << 4)  /* Multicast Promiscuous   */
#define E1000_RCTL_LBM     (3u << 6)  /* Loopback Mode (mask)    */
#define E1000_RCTL_BAM     (1u << 15) /* Broadcast Accept Mode   */
#define E1000_RCTL_BSIZE_2048 (0u << 16) /* Buffer Size 2048     */
#define E1000_RCTL_BSIZE_4096 (3u << 16) /* Buffer Size 4096     */
#define E1000_RCTL_BSEX    (1u << 25) /* Buffer Size Extension   */
#define E1000_RCTL_SECRC   (1u << 26) /* Strip Ethernet CRC      */

/* ============================================================ */
/*                  TCTL REGISTER BITLERI                        */
/* ============================================================ */

#define E1000_TCTL_EN      (1u << 1)  /* Transmit Enable         */
#define E1000_TCTL_PSP     (1u << 3)  /* Pad Short Packets       */

/* ============================================================ */
/*                  EEPROM BITLERI                               */
/* ============================================================ */

#define E1000_EERD_START   (1u << 0)  /* Start Read              */
#define E1000_EERD_DONE    (1u << 4)  /* Read Done               */

/* ============================================================ */
/*                  RX DESCRIPTOR YAPISI                         */
/* ============================================================ */

#define E1000_NUM_RX_DESC  16u        /* RX ring boyutu          */
#define E1000_RX_BUF_SIZE  2048u      /* Her RX buffer boyutu    */

/*
 * e1000_rx_desc - RX Descriptor (16 byte, packed)
 *
 * Donanim bu yapidaki adreslere DMA ile paket yazar.
 * Her descriptor donanima bir buffer adresi ve durum bilgisi saglar.
 */
typedef struct {
    volatile uint64_t addr;     /* Buffer fiziksel adresi      */
    volatile uint16_t length;   /* Alinan paket uzunlugu       */
    volatile uint16_t checksum; /* Paket checksum              */
    volatile uint8_t  status;   /* Durum bitleri (DD vb.)      */
    volatile uint8_t  errors;   /* Hata bitleri                */
    volatile uint16_t special;  /* VLAN tag vb.                */
} __attribute__((packed)) e1000_rx_desc_t;

/* RX Status bitleri */
#define E1000_RXD_STATUS_DD   (1u << 0) /* Descriptor Done       */
#define E1000_RXD_STATUS_EOP  (1u << 1) /* End of Packet         */

/* ============================================================ */
/*                  TX DESCRIPTOR YAPISI                         */
/* ============================================================ */

#define E1000_NUM_TX_DESC  16u        /* TX ring boyutu          */

/*
 * e1000_tx_desc - TX Descriptor (16 byte, packed)
 */
typedef struct {
    volatile uint64_t addr;     /* Buffer fiziksel adresi      */
    volatile uint16_t length;   /* Gonderilecek paket uzunlugu */
    volatile uint8_t  cso;      /* Checksum offset             */
    volatile uint8_t  cmd;      /* Command alanı (EOP, IFCS vb)*/
    volatile uint8_t  status;   /* Durum bitleri (DD)          */
    volatile uint8_t  css;      /* Checksum start              */
    volatile uint16_t special;  /* Special field               */
} __attribute__((packed)) e1000_tx_desc_t;

/* TX Command bitleri */
#define E1000_TXD_CMD_EOP     (1u << 0) /* End of Packet       */
#define E1000_TXD_CMD_IFCS    (1u << 1) /* Insert FCS (CRC)    */
#define E1000_TXD_CMD_RS      (1u << 3) /* Report Status       */

/* TX Status bitleri */
#define E1000_TXD_STAT_DD     (1u << 0) /* Descriptor Done     */

/* ============================================================ */
/*                  ETHERNET FRAME YAPISI                        */
/* ============================================================ */

typedef struct {
    uint8_t  dest_mac[6];
    uint8_t  src_mac[6];
    uint16_t eth_type; /* Big Endian */
    uint8_t  payload[];
} __attribute__((packed)) ethernet_frame_t;

/* ============================================================ */
/*                  ARP YAPISI                                   */
/* ============================================================ */

typedef struct {
    uint16_t htype;       /* Hardware Type (1=Ethernet)          */
    uint16_t ptype;       /* Protocol Type (0x0800=IPv4)         */
    uint8_t  hlen;        /* Hardware Mac Length (6)             */
    uint8_t  plen;        /* Protocol IP Length (4)              */
    uint16_t opcode;      /* Opcode (1=Request, 2=Reply)         */
    uint8_t  sender_mac[6];
    uint8_t  sender_ip[4];
    uint8_t  target_mac[6];
    uint8_t  target_ip[4];
} __attribute__((packed)) arp_packet_t;

/* ============================================================ */
/*                  NIC DURUM YAPISI (Shell icin)                */
/* ============================================================ */

typedef struct {
    uint8_t  mac[6];       /* MAC adresi                        */
    uint8_t  link_up;      /* Link durumu: 1=Up, 0=Down         */
    uint8_t  initialized;  /* Surucu baslatildi mi? (1/0)       */
    uint32_t speed;        /* Hiz (Mbps): 10, 100, 1000         */
    uint32_t rx_count;     /* Alinan paket sayisi               */
    uint32_t bar0;         /* BAR0 MMIO adresi                  */
    uint32_t irq;          /* IRQ numarasi                      */
    uint8_t  last_src_mac[6]; /* Son paketin kaynak MAC adresi  */
    uint16_t last_eth_type;   /* Son paketin tipi (Little Endian)*/
} e1000_nic_status_t;

/* ============================================================ */
/*                  ARP CACHE YAPISI                             */
/* ============================================================ */

#define ARP_CACHE_SIZE 8u

typedef struct {
    uint32_t ip;        /* IP adresi (network byte order)      */
    uint8_t  mac[6];    /* MAC adresi                          */
    uint8_t  valid;     /* Girdi gecerli mi? (1/0)             */
    uint8_t  _pad;
} arp_cache_entry_t;

/* ============================================================ */
/*                  RX PAKET KUYRUGU                             */
/* ============================================================ */

#define NET_RX_QUEUE_SIZE 8u
#define NET_RX_PKT_MAX    1518u

typedef struct {
    uint8_t  data[NET_RX_PKT_MAX]; /* Ham paket verisi         */
    uint16_t length;               /* Paketin gercek uzunlugu  */
    uint16_t _pad;
} net_rx_slot_t;

/* ============================================================ */
/*                  FONKSIYON PROTOTIPLERI                       */
/* ============================================================ */

/*
 * e1000_init - E1000 ag kartini baslatir.
 *
 * PCI tarama sonucunda bulunan E1000 bilgilerini kullanarak:
 *   1. BAR0 MMIO adresini sanal belleğe map eder
 *   2. Karti resetler
 *   3. MAC adresini RAL/RAH'dan okur
 *   4. RX Descriptor Ring'i kurar
 *   5. Receive Control (RCTL) ayarlarini yapar
 *   6. Link Up durumunu kontrol eder
 *
 * pci_init()'den sonra cagirilmalidir.
 * E1000 PCI'da bulunamadiysa hicbir sey yapmaz.
 */
void e1000_init(void);

/*
 * e1000_get_nic_status - Kartın mevcut durumunu dondurur.
 *
 * MAC adresi, link durumu, hiz ve RX istatistiklerini icerir.
 */
e1000_nic_status_t e1000_get_nic_status(void);

/*
 * e1000_send_packet - Ham bir paketi disari gonderir.
 */
void e1000_send_packet(const void *data, uint16_t length);

/*
 * e1000_recv_packet - Kuyruktan bir paketi okur (non-blocking).
 *
 * Donus: Alinan paketin byte uzunlugu, kuyruk bossa 0.
 */
uint16_t e1000_recv_packet(void *buf, uint16_t max_len);

/*
 * e1000_arp_lookup - ARP cache'de IP adresi icin MAC arar.
 *
 * Donus: 1 = bulundu (mac_out dolduruldu), 0 = bulunamadi.
 */
int e1000_arp_lookup(uint32_t ip, uint8_t *mac_out);

#endif /* E1000_H */

