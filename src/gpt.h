/*
 * Gummy OS - GPT (GUID Partition Table) Baslik Dosyasi
 *
 * GPT spesifikasyonuna uygun veri yapilari ve fonksiyon prototipleri.
 * UEFI disklerdeki bolum tablosunu okumak ve VFS'ye kaydetmek icin kullanilir.
 */

#ifndef GPT_H
#define GPT_H

#include <stdint.h>
#include "vfs.h"

/* GPT Signature: "EFI PART" in little-endian */
#define GPT_SIGNATURE 0x5452415020494645ULL

/* Maksimum desteklenen bolum sayisi */
#define GPT_MAX_PARTITIONS 8

/* ============================================================ */
/*                  GPT VERI YAPILARI                           */
/* ============================================================ */

/*
 * gpt_header_t - GPT Header (LBA 1'de bulunur)
 *
 * Diskin bolum haritasini tanimlar.
 * Signature "EFI PART" (8 bayt) ile baslar.
 */
typedef struct {
  uint64_t signature;              /* "EFI PART" = 0x5452415020494645 */
  uint32_t revision;               /* GPT revision (genelde 0x00010000) */
  uint32_t header_size;            /* Header boyutu (genelde 92 bayt) */
  uint32_t header_crc32;           /* Header CRC32 (dogrulama icin) */
  uint32_t reserved;               /* Sifir olmali */
  uint64_t current_lba;            /* Bu header'in LBA'si (genelde 1) */
  uint64_t backup_lba;             /* Yedek header'in LBA'si */
  uint64_t first_usable_lba;       /* Kullanilabilir ilk LBA */
  uint64_t last_usable_lba;        /* Kullanilabilir son LBA */
  uint8_t  disk_guid[16];          /* Disk GUID */
  uint64_t partition_entry_lba;    /* Bolum tablosu baslangic LBA */
  uint32_t num_partition_entries;  /* Toplam bolum girdisi sayisi */
  uint32_t size_of_partition_entry;/* Her girdinin boyutu (genelde 128 bayt) */
  uint32_t partition_entry_crc32;  /* Bolum tablosu CRC32 */
} __attribute__((packed)) gpt_header_t;

/*
 * gpt_entry_t - GPT Partition Entry (Bolum Girdisi)
 *
 * Her bolumu tanimlar. PartitionTypeGUID tamamen sifir ise
 * bu girdi bos/kullanilmayan demektir.
 */
typedef struct {
  uint8_t  type_guid[16];          /* Bolum tipi GUID (sifir = bos) */
  uint8_t  unique_guid[16];        /* Bu bolumun benzersiz GUID'i */
  uint64_t starting_lba;           /* Baslangic LBA */
  uint64_t ending_lba;             /* Bitis LBA */
  uint64_t attributes;             /* Bayraklar */
  uint16_t name[36];               /* Bolum adi (UTF-16LE, 72 bayt) */
} __attribute__((packed)) gpt_entry_t;

/* ============================================================ */
/*                  FONKSIYON PROTOTIPLERI                      */
/* ============================================================ */

/*
 * gpt_parse - Verilen blok aygitindan GPT tablosunu okur ve ayristirir.
 * Bulunan bolumler icin VFS node'lari olusturur (sda1, sda2 vb.).
 */
void gpt_parse(vfs_node_t *disk_node);

/*
 * gpt_get_partition - Verilen indeksteki bolum node'unu dondurur.
 * Bolum yoksa NULL doner. (0-indexed: 0 = sda1, 1 = sda2, ...)
 */
vfs_node_t *gpt_get_partition(uint32_t index);

/* Bulunan aktif bolum sayisini dondurur. */
uint32_t gpt_get_partition_count(void);

#endif /* GPT_H */
