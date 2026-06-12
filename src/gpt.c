/*
 * Gummy OS - GPT (GUID Partition Table) Ayristirici
 *
 * Blok aygitindan (sda) GPT header ve bolum tablosunu okur,
 * aktif bolumleri tespit eder ve her birini VFS'ye /dev/sdaN
 * olarak offset-wrapper ile kaydeder.
 */

#include "gpt.h"
#include "ahci.h"
#include "vfs.h"
#include "vga.h"
#include "pmm.h"
#include "paging.h"
#include "ext2.h"

/* ============================================================ */
/*              DAHILI DURUM                                    */
/* ============================================================ */

/* Bolum node'lari ve meta verileri */
static vfs_node_t *partition_nodes[GPT_MAX_PARTITIONS];
static uint64_t partition_start_lba[GPT_MAX_PARTITIONS];
static uint64_t partition_end_lba[GPT_MAX_PARTITIONS];

uint32_t gpt_dma_phys = 0;
static uint32_t    partition_count = 0;

/* Ana disk port'u (ahci.c'den) */
extern hba_port_t *sda_port;

/* ============================================================ */
/*              YARDIMCI FONKSIYONLAR                           */
/* ============================================================ */

/* 16 baytlik GUID tamamen sifir mi kontrol et */
static int guid_is_zero(const uint8_t *guid) {
  for (int i = 0; i < 16; i++) {
    if (guid[i] != 0) return 0;
  }
  return 1;
}

/* Sayi yazdirma yardimcisi (MB cinsinden) */
static void gpt_print_mb(uint64_t sectors, uint8_t color) {
  uint32_t mb = (uint32_t)(sectors / 2048u); /* 512 * 2048 = 1MB */
  vga_print_num(mb, color);
  vga_print(" MB", color);
}

/* ============================================================ */
/*    BOLUM OFFSET WRAPPER FONKSIYONLARI                       */
/* ============================================================ */

/*
 * Partition read wrapper:
 * VFS'den gelen offset degerini partition'in fiziksel LBA'sina kaydirarak
 * ahci_rw_sata ile diskten okur.
 *
 * node->inode: partition_nodes[] icindeki indeks (0-indexed)
 * Bu indeks uzerinden partition_start_lba[] tablosuna bakilir.
 */
static uint32_t partition_vfs_read(struct vfs_node *node, uint32_t offset,
                                   uint32_t size, uint8_t *buffer) {
  if (!sda_port || size == 0) return 0;

  uint32_t part_idx = node->inode;
  if (part_idx >= partition_count) return 0;

  uint64_t part_start = partition_start_lba[part_idx];
  uint64_t relative_lba = (uint64_t)(offset / 512u);
  uint64_t real_lba = part_start + relative_lba;

  uint32_t sector_count = (size + 511u) / 512u;
  if (sector_count > 8u) sector_count = 8u;

  extern uint32_t gpt_dma_phys;
  if (!gpt_dma_phys) return 0;

  if (ahci_rw_sata(sda_port, real_lba, sector_count,
                    (uint8_t *)(uintptr_t)gpt_dma_phys, 0)) {
    uint8_t *temp_ptr = (uint8_t *)(uintptr_t)gpt_dma_phys;
    uint32_t byte_offset = offset % 512u;
    for (uint32_t i = 0; i < size; i++) {
      buffer[i] = temp_ptr[byte_offset + i];
    }
    return size;
  }

  return 0;
}

/*
 * Partition write wrapper:
 * Ayni offset kaydirma mantigi ile yazma islemi yapar.
 * Sektör hizali olmayan yazmalarda once oku-degistir-yaz (RMW) uygulanir.
 */
static uint32_t partition_vfs_write(struct vfs_node *node, uint32_t offset,
                                    uint32_t size, uint8_t *buffer) {
  if (!sda_port || size == 0) return 0;

  uint32_t part_idx = node->inode;
  if (part_idx >= partition_count) return 0;

  uint64_t part_start = partition_start_lba[part_idx];
  uint64_t relative_lba = (uint64_t)(offset / 512u);
  uint64_t real_lba = part_start + relative_lba;

  uint32_t sector_count = (size + 511u) / 512u;
  if (sector_count > 8u) sector_count = 8u;

  if (!gpt_dma_phys) return 0;

  uint8_t *temp_ptr = (uint8_t *)(uintptr_t)gpt_dma_phys;
  uint32_t byte_offset = offset % 512u;

  /* Sektör hizali degilse once mevcut veriyi oku (RMW) */
  if (byte_offset != 0 || (size % 512u) != 0) {
    if (!ahci_rw_sata(sda_port, real_lba, sector_count, temp_ptr, 0))
      return 0;
  }

  /* Kullanici verisini tampona kopyala */
  for (uint32_t i = 0; i < size; i++) {
    temp_ptr[byte_offset + i] = buffer[i];
  }

  /* Tamponu diske yaz */
  if (ahci_rw_sata(sda_port, real_lba, sector_count, temp_ptr, 1)) {
    return size;
  }

  return 0;
}

/* ============================================================ */
/*              ANA GPT AYRISTIRMA FONKSIYONU                  */
/* ============================================================ */

void gpt_parse(vfs_node_t *disk_node) {
  uint8_t col_cyan  = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
  uint8_t col_green = VGA_MAKE_COLOR(VGA_LIGHT_GREEN, VGA_BLACK);
  uint8_t col_yellow = VGA_MAKE_COLOR(VGA_YELLOW, VGA_BLACK);
  uint8_t col_red   = VGA_MAKE_COLOR(VGA_LIGHT_RED, VGA_BLACK);

  if (!disk_node || !sda_port) {
    vga_print("[GPT] Disk node veya port gecersiz!\n", col_red);
    return;
  }

  extern uint32_t gpt_dma_phys;
  if (!gpt_dma_phys) {
    gpt_dma_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
    paging_map(gpt_dma_phys, gpt_dma_phys,
               (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
  }

  vga_print("\n[GPT] Disk bolum tablosu araniyor...\n", col_cyan);

  /* ---- LBA 1'i oku (GPT Header) ---- */
  uint32_t hdr_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
  paging_map(hdr_phys, hdr_phys,
             (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));

  if (!ahci_rw_sata(sda_port, 1, 1, (uint8_t *)(uintptr_t)hdr_phys, 0)) {
    vga_print("[GPT] LBA 1 okunamadi!\n", col_red);
    return;
  }

  gpt_header_t *hdr = (gpt_header_t *)(uintptr_t)hdr_phys;

  /* Signature kontrol: "EFI PART" */
  if (hdr->signature != GPT_SIGNATURE) {
    vga_print("[GPT] GPT imzasi bulunamadi (EFI PART degil).\n", col_yellow);
    return;
  }

  vga_print("[GPT] GPT imzasi dogrulandi: EFI PART\n", col_green);

  uint64_t entry_lba = hdr->partition_entry_lba;
  uint32_t num_entries = hdr->num_partition_entries;
  uint32_t entry_size = hdr->size_of_partition_entry;

  vga_print("[GPT] Bolum girdisi baslangic LBA: ", col_cyan);
  vga_print_num((uint32_t)entry_lba, col_green);
  vga_print(", Girdi sayisi: ", col_cyan);
  vga_print_num(num_entries, col_green);
  vga_print(", Girdi boyutu: ", col_cyan);
  vga_print_num(entry_size, col_green);
  vga_print("\n", col_cyan);

  /* Girdi boyutu kontrolu */
  if (entry_size < 128u) entry_size = 128u;
  if (num_entries > 128u) num_entries = 128u;

  /* ---- Bolum girdilerini oku ---- */
  /* Her sektorde kac girdi var */
  uint32_t entries_per_sector = 512u / entry_size;
  if (entries_per_sector == 0) entries_per_sector = 1;

  uint32_t ent_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
  paging_map(ent_phys, ent_phys,
             (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));

  partition_count = 0;

  for (uint32_t idx = 0; idx < num_entries && partition_count < GPT_MAX_PARTITIONS; idx++) {
    /* Bu girdinin hangi sektorde oldugunu hesapla */
    uint32_t sector_offset = (idx * entry_size) / 512u;
    uint32_t byte_in_sector = (idx * entry_size) % 512u;

    /* Gerekli sektoru oku */
    if (!ahci_rw_sata(sda_port, entry_lba + sector_offset, 1,
                      (uint8_t *)(uintptr_t)ent_phys, 0)) {
      continue;
    }

    gpt_entry_t *entry = (gpt_entry_t *)(uintptr_t)(ent_phys + byte_in_sector);

    /* Bos girdi mi? (TypeGUID tamamen sifir) */
    if (guid_is_zero(entry->type_guid)) {
      continue;
    }

    /* Aktif bolum bulundu! */
    uint64_t start = entry->starting_lba;
    uint64_t end   = entry->ending_lba;
    uint64_t sectors = end - start + 1u;

    partition_start_lba[partition_count] = start;
    partition_end_lba[partition_count]   = end;

    /* VFS node olustur */
    uint32_t node_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
    paging_map(node_phys, node_phys, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE));

    vfs_node_t *pnode = (vfs_node_t *)(uintptr_t)node_phys;

    /* Adi temizle ve "sdaN" yaz */
    for (int c = 0; c < 128; c++) pnode->name[c] = 0;
    pnode->name[0] = 's';
    pnode->name[1] = 'd';
    pnode->name[2] = 'a';
    pnode->name[3] = (char)('1' + partition_count); /* sda1, sda2, ... */
    pnode->name[4] = '\0';

    pnode->flags = FS_BLOCKDEVICE;
    pnode->inode = partition_count; /* Indeks: partition_start_lba[] tablosuna referans */
    pnode->size  = (uint32_t)(sectors * 512u); /* 32-bit sinirinda kalir */

    pnode->read    = partition_vfs_read;
    pnode->write   = partition_vfs_write;
    pnode->open    = 0;
    pnode->close   = 0;
    pnode->readdir = 0;
    pnode->finddir = 0;

    partition_nodes[partition_count] = pnode;

    /* Log: Bolum bilgisi */
    vga_print("[GPT] Bolum Bulundu: ", col_green);
    vga_print(pnode->name, col_green);
    vga_print(" (Baslangic LBA: ", col_cyan);
    vga_print_num((uint32_t)start, col_green);
    vga_print(", Boyut: ", col_cyan);
    gpt_print_mb(sectors, col_green);

    /* UTF-16LE partition ismini ASCII'ye cevir ve bas (ilk 16 karakter) */
    vga_print(", Ad: \"", col_cyan);
    for (int n = 0; n < 16; n++) {
      uint16_t ch = entry->name[n];
      if (ch == 0) break;
      char ascii[2] = { (char)(ch & 0x7Fu), 0 };
      vga_print(ascii, col_yellow);
    }
    vga_print("\"", col_cyan);
    vga_print(")\n", col_cyan);

    partition_count++;

    vga_print("[GPT] ", col_cyan);
    vga_print(pnode->name, col_green);
    vga_print(" node'u olusturuldu, Ext2 mount deneniyor...\n", col_cyan);

    /* Ext2 dosya sistemi olarak mount etmeyi dene */
    vfs_node_t *ext2_root = ext2_mount(pnode);
    if (ext2_root) {
      vga_print("[GPT] ", col_green);
      vga_print(pnode->name, col_green);
      vga_print(" uzerinde Ext2 dosya sistemi mount edildi.\n", col_green);

      vfs_mount("hdd", ext2_root);
      vga_print("[VFS] BASARILI: ", col_green);
      vga_print(pnode->name, col_green);
      vga_print(" '/hdd' olarak sisteme baglandi!\n", col_green);
    } else {
      vga_print("[VFS] HATA: ", col_red);
      vga_print(pnode->name, col_red);
      vga_print(" Ext2 olarak mount edilemedi.\n", col_red);
    }
  }

  if (partition_count == 0) {
    vga_print("[GPT] Aktif bolum bulunamadi.\n", col_yellow);
  } else {
    vga_print("[GPT] Toplam ", col_cyan);
    vga_print_num(partition_count, col_green);
    vga_print(" bolum VFS'ye kaydedildi.\n", col_cyan);
  }
}

/* ============================================================ */
/*              SORGU FONKSIYONLARI                            */
/* ============================================================ */

vfs_node_t *gpt_get_partition(uint32_t index) {
  if (index >= partition_count) return 0;
  return partition_nodes[index];
}

uint32_t gpt_get_partition_count(void) {
  return partition_count;
}
