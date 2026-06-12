/*
 * Gummy OS - Ortak API Veri Yapilari (Kernel & Modul Paylasimlı)
 *
 * Bu dosya hem cekirdek (kernel) tarafinda hem de Ring 3 modul tarafinda
 * include edilir. Icerisindeki yapilar sys_get_mem_info (EAX=8) ve
 * sys_get_task_info (EAX=9) sistem cagrilari icin ortak kontratti tanimlar.
 *
 * Standart C kutuphanesi kullanilmaz; yalnizca <stdint.h> gereklidir.
 */

#ifndef GUMMY_API_H
#define GUMMY_API_H

#include <stdint.h>

/* ============================================================ */
/*   SYS_GET_MEM_INFO (EAX = 8)                                */
/*   EBX: mem_info_t yapısının yazılacağı adres                 */
/* ============================================================ */

typedef struct {
    uint32_t total_pages; /* Toplam 4KB sayfa sayisi  */
    uint32_t used_pages;  /* Kullanilan sayfa sayisi  */
} mem_info_t;

/* ============================================================ */
/*   SYS_GET_VBE_INFO (EAX = 17)                               */
/*   EBX: vbe_info_t yapisinin yazilacagi adres                */
/* ============================================================ */

typedef struct {
    uint32_t phys_base;  /* Framebuffer fiziksel baslangic adresi */
    uint32_t pitch;      /* Her satirin byte cinsinden uzunlugu   */
    uint32_t width;      /* Pixel genisligi                       */
    uint32_t height;     /* Pixel yuksekligi                      */
    uint32_t bpp;        /* Bits-per-pixel (ornek: 32)            */
    uint32_t type;       /* VBE memory_model ya da 0              */
    uint32_t reserved[2];
} vbe_info_t;

/* ============================================================ */
/*   SYS_GET_TASK_INFO (EAX = 9)                               */
/*   EBX: gorev indeksi (0, 1, 2...)                            */
/*   ECX: task_info_t yapısının yazılacağı adres                */
/*   Donus: EAX = 1 bulundu / 0 indeks sinir disi              */
/* ============================================================ */

typedef struct {
    uint32_t id;     /* Gorev ID                                   */
    uint32_t state;  /* Gorev durumu (asagidaki TSTATE_* sabitleri) */
    char     name[16]; /* Gorev adi (null-terminated)              */
} task_info_t;

/* Gorev durumu sabitleri (task.h'daki task_state_t ile eslesir) */
#define TSTATE_RUNNING  0u /* Su an calisiyor   */
#define TSTATE_READY    1u /* Calismayi bekliyor */
#define TSTATE_SLEEPING 2u /* Uyku modunda       */
#define TSTATE_DEAD     3u /* Sonlandirilmis     */
#define TSTATE_BLOCKED  4u /* IPC bekliyorlasa  */

/* ============================================================ */
/*   SYSCALL NUMARALARI (modul tarafi icin kolaylik saglayan    */
/*   tanimlar — cekirdek tarafı syscall.h'dan okur)             */
/* ============================================================ */

#define GAPI_SYS_GET_MEM_INFO  8u
#define GAPI_SYS_GET_TASK_INFO 9u
#define GAPI_SYS_CLEAR_SCREEN  10u
#define GAPI_SYS_KILL_TASK     11u
#define GAPI_SYS_GET_INITRD_ADDR 12u
#define GAPI_SYS_EXEC          13u
#define GAPI_SYS_WAIT          14u
#define GAPI_SYS_INW           15u
#define GAPI_SYS_OUTW          16u
#define GAPI_SYS_GET_VBE_INFO  17u
#define GAPI_SYS_NET_INFO      18u
#define GAPI_SYS_NIC_STATUS    19u
#define GAPI_SYS_NET_SEND      20u
#define GAPI_SYS_YIELD         27u

/* ============================================================ */
/*   SYS_NET_INFO (EAX = 18)                                   */
/*   EBX: net_info_t yapisinin yazilacagi adres                 */
/* ============================================================ */

typedef struct {
    uint32_t found;        /* E1000 bulundu mu? (1=evet, 0=hayir) */
    uint32_t vendor_id;    /* PCI Vendor ID (0x8086)               */
    uint32_t device_id;    /* PCI Device ID (0x100E)               */
    uint32_t bar0;         /* BAR0 maskelenmis adres               */
    uint32_t irq_line;     /* Interrupt Line (IRQ numarasi)        */
    uint32_t bus;          /* PCI Bus numarasi                     */
    uint32_t slot;         /* PCI Device (slot) numarasi           */
    uint32_t func;         /* PCI Function numarasi                */
    uint32_t bar0_is_mmio; /* BAR0 tipi: 1=MMIO, 0=I/O            */
} net_info_t;

/* ============================================================ */
/*   SYS_NIC_STATUS (EAX = 19)                                 */
/*   EBX: nic_status_t yapisinin yazilacagi adres               */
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
} nic_status_t;

/* ============================================================ */
/*   SYS_NET_RECV (EAX = 21)                                   */
/*   EBX: buffer adresi, ECX: max uzunluk                       */
/*   Donus: EAX = okunan byte (0 = kuyruk bos)                  */
/* ============================================================ */

/* ============================================================ */
/*   SYS_ARP_QUERY (EAX = 22)                                  */
/*   EBX: IP adresi (little-endian uint32_t)                    */
/*   ECX: mac_out[6] adresi                                     */
/*   Donus: EAX = 1 bulundu / 0 bulunamadi                     */
/* ============================================================ */

/* ============================================================ */
/*   SYS_GET_TICKS (EAX = 23)                                  */
/*   Donus: EAX = mevcut sistem tick sayaci (100Hz)             */
/* ============================================================ */

#endif /* GUMMY_API_H */
