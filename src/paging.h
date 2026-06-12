/*
 * Gummy OS - x86 Sayfalama (Paging) Baslik Dosyasi
 *
 * x86 32-bit sayfalama mimarisi:
 *
 *  Sanal Adres (32-bit):
 *  [31..22] Page Directory Index (10 bit) → 1024 PDE
 *  [21..12] Page Table Index    (10 bit) → 1024 PTE
 *  [11..0 ] Page Offset         (12 bit) → 4096 byte sayfa icinde konum
 *
 *  Page Directory: 1024 × 4 byte = 4KB (1 sayfa)
 *  Page Table    : 1024 × 4 byte = 4KB (1 sayfa)
 *  Her Page Table: 1024 sayfa × 4KB = 4MB alanı kapsar
 *  Tüm Page Directory: 1024 × 4MB = 4GB alanını kapsar
 */

#ifndef PAGING_H
#define PAGING_H

#include <stdint.h>

/* ============================================================ */
/*                  SAYFA BAYRAKLARI (Page Flags)               */
/* ============================================================ */

#define PAGE_PRESENT (1u << 0)   /* Sayfa bellekte mevcut          */
#define PAGE_WRITABLE (1u << 1)  /* Sayfaya yazılabilir            */
#define PAGE_USER (1u << 2)      /* Kullanıcı modu erişimi (Ring 3) */
#define PAGE_WRITETHRU (1u << 3) /* Write-through önbellek         */
#define PAGE_NOCACHE (1u << 4)   /* Önbelleklemeyi devre dışı bırak */
#define PAGE_ACCESSED (1u << 5)  /* CPU tarafından erişildi        */
#define PAGE_DIRTY (1u << 6)     /* Sayfaya yazıldı (PTE'de)       */
#define PAGE_4MB (1u << 7)       /* 4MB büyük sayfa (PDE'de)       */

/* Kernel sayfaları için standart bayrak kombinasyonu */
#define PAGE_KERNEL (PAGE_PRESENT | PAGE_WRITABLE)
/* Kullanıcı sayfaları için */
#define PAGE_USER_RW (PAGE_PRESENT | PAGE_WRITABLE | PAGE_USER)

/* ============================================================ */
/*                  ADRES HESAPLAMA MACROları                   */
/* ============================================================ */

/* Page Directory Index: sanal adresin üst 10 biti */
#define PD_INDEX(virt) (((virt) >> 22) & 0x3FF)

/* Page Table Index: sanal adresin orta 10 biti */
#define PT_INDEX(virt) (((virt) >> 12) & 0x3FF)

/* Bir PDE/PTE'nin işaret ettiği fiziksel adresi al (alt 12 bit = bayraklar) */
#define PAGE_FRAME(entry) ((entry) & ~0xFFF)

/* ============================================================ */
/*                  FONKSIYON PROTOTIPLERI                      */
/* ============================================================ */

/*
 * paging_init - Sayfalama tablolarını hazırlar ve CR0'ın PG bitini açar.
 *
 * İlk 8MB fiziksel alan, aynı sanal adreslere (identity mapping) eşlenir:
 *   Fiziksel 0x000000 → Sanal 0x000000 (VGA, BIOS alanı dahil)
 *   Fiziksel 0x100000 → Sanal 0x100000 (kernel, PMM bitmap dahil)
 *   ...
 *   Fiziksel 0x800000 → Sanal 0x800000 (8MB sınırı)
 *
 * PMM üzerinden sayfa tahsis edilir, bu yüzden pmm_init() önce çağrılmalı.
 */
void paging_init(void);

/*
 * paging_map - Belirli bir sanal adresi fiziksel adrese bağlar.
 *
 * virt : Sanal adres (4KB hizalı olmalı)
 * phys : Fiziksel adres (4KB hizalı olmalı)
 * flags: PAGE_* bayraklarının OR kombinasyonu
 *
 * Page Table yoksa PMM'den otomatik tahsis edilir.
 */
void paging_map(uint32_t virt, uint32_t phys, uint8_t flags);

/*
 * paging_get_physical - Sanal adresi fiziksel adrese çevirir.
 * Eşleme yoksa 0 döner.
 */
uint32_t paging_get_physical(uint32_t virt);

/*
 * paging_set_user_pages - Belirtilen adres aralığına PAGE_USER ekler.
 * Ring 3 kodunun bu sayfalara erişebilmesi için gerekli.
 */
void paging_set_user_pages(uint32_t base, uint32_t size);

/*
 * paging_get_current_directory - Aktif sayfa dizininin adresini döndürür.
 */
uint32_t *paging_get_current_directory(void);

/*
 * paging_clone_directory - Mevcut PD'nin sığ kopyasını oluşturur.
 * Kernel eşlemeleri paylaşılır, modül sayfaları eklenebilir.
 * NULL döner başarısız ise.
 */
uint32_t *paging_clone_directory(void);

/*
 * paging_map_to - Belirtilen sayfa dizinine eşleme yapar.
 * Global page_directory yerine verilen pd'ye yazar.
 */
void paging_map_to(uint32_t *pd, uint32_t virt, uint32_t phys, uint8_t flags);

/*
 * paging_map_lfb_to - Framebuffer (LFB) fiziksel adres aralığını belirtilen
 * sayfa dizinine USER | RW | PRESENT bayraklarıyla identity-map eder.
 * Kullanıcı modüllerinin ekran kartı belleğine erişebilmesi için gereklidir.
 *
 * pd       : Hedef Page Directory
 * fb_addr  : LFB fiziksel başlangıç adresi
 * fb_size  : LFB boyutu (byte)
 */
void paging_map_lfb_to(uint32_t *pd, uint32_t fb_addr, uint32_t fb_size);

/*
 * paging_free_directory - Bir gorevin sayfa dizinindeki kullanici sayfalarini,
 * ilgili page table'lari ve sayfa dizinini PMM'e iade eder.
 */
void paging_free_directory(uint32_t *pd);

/* Assembly fonksiyonları (paging_asm.s) */
extern void paging_load_cr3(uint32_t page_dir_phys);
extern void paging_enable(void);
extern uint32_t paging_get_cr0(void);

#endif /* PAGING_H */
