/*
 * Gummy OS - Physical Memory Manager (PMM) Baslik Dosyasi
 *
 * PMM, RAM'deki 4KB'lik fiziksel sayfalari (pages) bir Bitmap ile takip eder.
 *
 * Bitmap Yapisi:
 *   Her bit = 1 fiziksel 4KB sayfa
 *   Bit = 0 → sayfa BOSH (kullanilabilir)
 *   Bit = 1 → sayfa DOLU (rezerve/kullanim)
 *
 * Bellek Duzeni:
 *   0x000000 - 0x0FFFFF : BIOS, VGA, donanim (asla dokunma)
 *   0x100000 - end      : Kernel kodu/verisi (rezerve)
 *   end      - end+bitmap_size : PMM Bitmap kendisi (rezerve)
 *   end+bitmap_size - ...      : Kullanılabilir RAM
 */

#ifndef PMM_H
#define PMM_H

#include <stdint.h>

/* ============================================================ */
/*                  SABITLER                                    */
/* ============================================================ */

/* Bir sayfa boyutu: 4 KB */
#define PMM_PAGE_SIZE 4096

/* Bir uint32_t'ye sigar sayfa sayisi (32 bit) */
#define PMM_BITS_PER_WORD 32

/* ============================================================ */
/*                  ISTATISTIK YAPISI                           */
/* ============================================================ */

typedef struct {
  uint32_t total_pages; /* Toplam 4KB sayfa sayisi           */
  uint32_t used_pages;  /* Rezerve + kullanilan sayfa sayisi */
  uint32_t free_pages;  /* Kullanilabilir sayfa sayisi       */
  uint32_t bitmap_size; /* Bitmap'in kapladigi byte sayisi   */
} pmm_stats_t;

/* ============================================================ */
/*                  FONKSIYON PROTOTIPLERI                      */
/* ============================================================ */

/*
 * pmm_init - PMM'i baslatir.
 *
 * start_addr: Yonetilebilir bellegin baslangic adresi (genelde 'end' sembolü)
 * size      : Yonetilebilir toplam bellek boyutu (byte cinsinden)
 *
 * Bitmap, start_addr'dan itibaren bellege yazilir.
 * Bitmap'in kendisi de rezerve olarak isaretlenir.
 */
void pmm_init(uint32_t start_addr, uint32_t size);

/*
 * pmm_alloc_block - Bos bir 4KB sayfayi bulur, dolu isaretler ve adresini
 * doner.
 *
 * Donen deger: Sayfanin fiziksel adresi (void*)
 *              Bos sayfa yoksa: NULL (0)
 */
void *pmm_alloc_block(void);

/*
 * pmm_free_page - Verilen fiziksel sayfayi bitmap'te serbest birakir.
 *
 * phys_addr: Serbest birakilacak 4KB hizali fiziksel sayfa adresi
 */
void pmm_free_page(uint32_t phys_addr);

/*
 * pmm_free_block - Verilen adresi bosh olarak isaretler.
 *
 * addr: Daha once pmm_alloc_block() ile alinmis sayfa adresi
 */
void pmm_free_block(void *addr);

/*
 * pmm_get_stats - Mevcut bellek istatistiklerini doldurur.
 */
void pmm_get_stats(pmm_stats_t *stats);

/*
 * pmm_mark_region - Belirtilen bellek araligini rezerve/bosh yap.
 *
 * base  : Bolgenin baslangic adresi
 * size  : Bolgenin boyutu (byte cinsinden)
 * used  : 1 = dolu (rezerve), 0 = bosh
 */
void pmm_mark_region(uint32_t base, uint32_t size, int used);

#endif /* PMM_H */
