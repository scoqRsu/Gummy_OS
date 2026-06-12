/*
 * Gummy OS - Ext2 Dosya Sistemi Surucusu (Sadece Okuma)
 *
 * Bir GPT bolumu uzerindeki Ext2 dosya sistemini mount eder,
 * Superblock ve Block Group Descriptor tablosunu okur,
 * Inode okuma motoru ile dosya/dizin erisimi saglar.
 */

#include "ext2.h"
#include "vfs.h"
#include "vga.h"
#include "pmm.h"
#include "paging.h"

/* ============================================================ */
/*              DAHILI DURUM                                    */
/* ============================================================ */

/* Mount edilen partition node'u (okuma icin) */
static vfs_node_t *ext2_part = 0;

uint32_t ext2_ind_phys = 0;
uint32_t ext2_dind_phys = 0;
uint32_t ext2_readdir_phys = 0;
/* Onbelleklenmis superblock ve BGD */
static ext2_superblock_t    ext2_sb;
static ext2_bg_descriptor_t *ext2_bgd_table = 0;

/* Hesaplanmis degerler */
static uint32_t ext2_block_size   = 0;
static uint32_t ext2_groups_count = 0;
static uint32_t ext2_inode_size   = 0;

/* ============================================================ */
/*              YARDIMCI: PARTITION OKUMA                       */
/* ============================================================ */

/*
 * Partition'dan belirli bir offset ve boyutta veri oku.
 * vfs_read wrapper'ini kullanir.
 */
static uint32_t ext2_disk_read(uint32_t offset, uint32_t size, uint8_t *buffer) {
  if (!ext2_part) return 0;
  return vfs_read(ext2_part, offset, size, buffer);
}

/*
 * Ext2 blok numarasindan partition offset'ini hesapla ve oku.
 * block_num: Ext2 blok numarasi
 * buffer: Hedef bellek
 */
static uint32_t ext2_read_block(uint32_t block_num, uint8_t *buffer) {
  uint32_t offset = block_num * ext2_block_size;
  return ext2_disk_read(offset, ext2_block_size, buffer);
}

/* ============================================================ */
/*              INODE OKUMA MOTORU                              */
/* ============================================================ */

/*
 * ext2_read_inode - Verilen inode numarasini diskten okur.
 *
 * Hesaplama:
 *   group = (inode_num - 1) / s_inodes_per_group
 *   index = (inode_num - 1) % s_inodes_per_group
 *   inode_table_block = bgd_table[group].bg_inode_table
 *   byte_offset = inode_table_block * block_size + index * inode_size
 */
static int ext2_read_inode(ext2_inode_t *inode_out, uint32_t inode_num) {
  if (inode_num == 0 || !inode_out) return 0;

  uint32_t group = (inode_num - 1u) / ext2_sb.s_inodes_per_group;
  uint32_t index = (inode_num - 1u) % ext2_sb.s_inodes_per_group;

  if (group >= ext2_groups_count) return 0;

  uint32_t inode_table_block = ext2_bgd_table[group].bg_inode_table;
  uint32_t byte_offset = inode_table_block * ext2_block_size + index * ext2_inode_size;

  /* Inode verisini oku */
  uint8_t inode_buf[256]; /* max inode boyutu */
  if (ext2_disk_read(byte_offset, ext2_inode_size, inode_buf) != ext2_inode_size)
    return 0;

  /* inode_out'a kopyala (sadece temel yapiyi) */
  uint8_t *dst = (uint8_t *)inode_out;
  uint32_t copy_size = ext2_inode_size;
  if (copy_size > sizeof(ext2_inode_t)) copy_size = sizeof(ext2_inode_t);
  for (uint32_t i = 0; i < copy_size; i++)
    dst[i] = inode_buf[i];

  return 1;
}

/* ============================================================ */
/*              BLOK OKUMA (INDIRECT DESTEGI)                   */
/* ============================================================ */

/*
 * Inode'un i_block[] dizisinden belirli bir dosya-blogu numarasini
 * fiziksel blok numarasina cevir.
 *
 * file_block 0..11  : Direct blocks (i_block[0..11])
 * file_block 12..X  : Singly Indirect (i_block[12] isaretcisi)
 *
 * Doubly/Triply indirect su an desteklenmiyor.
 */
static uint32_t ext2_get_block_num(ext2_inode_t *inode, uint32_t file_block) {
  uint32_t ptrs_per_block = ext2_block_size / 4u;

  /* Direct blocks (0-11) */
  if (file_block < 12u) {
    return inode->i_block[file_block];
  }

  /* Singly indirect (12 .. 12 + ptrs_per_block - 1) */
  file_block -= 12u;
  if (file_block < ptrs_per_block) {
    if (inode->i_block[12] == 0) return 0;

    extern uint32_t ext2_ind_phys;
    if (!ext2_ind_phys) return 0;
    ext2_read_block(inode->i_block[12], (uint8_t *)(uintptr_t)ext2_ind_phys);

    uint32_t *ptrs = (uint32_t *)(uintptr_t)ext2_ind_phys;
    uint32_t result = ptrs[file_block];
    return result;
  }

  /* Doubly indirect */
  file_block -= ptrs_per_block;
  if (file_block < ptrs_per_block * ptrs_per_block) {
    if (inode->i_block[13] == 0) return 0;

    extern uint32_t ext2_dind_phys;
    if (!ext2_dind_phys) return 0;
    ext2_read_block(inode->i_block[13], (uint8_t *)(uintptr_t)ext2_dind_phys);

    uint32_t *l1 = (uint32_t *)(uintptr_t)ext2_dind_phys;
    uint32_t l1_idx = file_block / ptrs_per_block;
    uint32_t l2_idx = file_block % ptrs_per_block;

    if (l1[l1_idx] == 0) return 0;

    extern uint32_t ext2_ind_phys;
    ext2_read_block(l1[l1_idx], (uint8_t *)(uintptr_t)ext2_ind_phys);
    uint32_t *l2 = (uint32_t *)(uintptr_t)ext2_ind_phys;
    return l2[l2_idx];
  }

  return 0; /* Triply indirect desteklenmiyor */
}

/* ============================================================ */
/*              VFS FONKSIYONLARI                              */
/* ============================================================ */

/*
 * ext2_read - VFS uyumlu dosya okuma fonksiyonu.
 *
 * node->inode: Ext2 inode numarasi
 * Dosyanin i_block[] dizisinden direct bloklar kullanarak okur.
 */
static uint32_t ext2_read(struct vfs_node *node, uint32_t offset,
                           uint32_t size, uint8_t *buffer) {
  ext2_inode_t inode;
  if (!ext2_read_inode(&inode, node->inode)) return 0;

  uint32_t file_size = inode.i_size;
  if (offset >= file_size) return 0;
  if (offset + size > file_size) size = file_size - offset;

  /* Blok okuma tamponu */
  uint32_t blk_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
  paging_map(blk_phys, blk_phys,
             (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));

  uint32_t bytes_read = 0;

  while (bytes_read < size) {
    uint32_t current_offset = offset + bytes_read;
    uint32_t file_block = current_offset / ext2_block_size;
    uint32_t block_offset = current_offset % ext2_block_size;

    uint32_t block_num = ext2_get_block_num(&inode, file_block);
    if (block_num == 0) break;

    ext2_read_block(block_num, (uint8_t *)(uintptr_t)blk_phys);

    uint32_t bytes_in_block = ext2_block_size - block_offset;
    uint32_t remaining = size - bytes_read;
    uint32_t to_copy = (bytes_in_block < remaining) ? bytes_in_block : remaining;

    uint8_t *src = (uint8_t *)(uintptr_t)(blk_phys + block_offset);
    for (uint32_t i = 0; i < to_copy; i++) {
      buffer[bytes_read + i] = src[i];
    }

    bytes_read += to_copy;
  }

  return bytes_read;
}

/*
 * ext2_readdir - VFS uyumlu dizin okuma fonksiyonu.
 *
 * Dizin Inode'unun veri bloklarini ext2_dir_entry_t olarak tarar.
 * index: N. girdiyi dondurur (0-indexed).
 */
static struct dirent ext2_dirent; /* statik dirent tamponu */

static struct dirent *ext2_readdir_fn(struct vfs_node *node, uint32_t index) {
  ext2_inode_t inode;
  if (!ext2_read_inode(&inode, node->inode)) return 0;

  uint32_t dir_size = inode.i_size;

  extern uint32_t ext2_readdir_phys;
  if (!ext2_readdir_phys) return 0;
  uint32_t blk_phys = ext2_readdir_phys;

  uint32_t offset = 0;
  uint32_t current_index = 0;

  while (offset < dir_size) {
    uint32_t file_block = offset / ext2_block_size;
    uint32_t block_offset = offset % ext2_block_size;

    uint32_t block_num = ext2_get_block_num(&inode, file_block);
    if (block_num == 0) break;

    ext2_read_block(block_num, (uint8_t *)(uintptr_t)blk_phys);

    uint8_t *block_data = (uint8_t *)(uintptr_t)blk_phys;
    uint32_t pos = block_offset;

    while (pos < ext2_block_size && (offset - block_offset + pos) < dir_size) {
      ext2_dir_entry_t *de = (ext2_dir_entry_t *)(block_data + pos);
      uint32_t entry_header_size = 8u;

      if (de->rec_len == 0) break;
      if (de->rec_len < entry_header_size) break;
      if (pos + de->rec_len > ext2_block_size) break;
      if ((uint32_t)de->name_len > (uint32_t)de->rec_len - entry_header_size) break;

      if (de->inode != 0) {
        if (current_index == index) {
          /* dirent doldur */
          ext2_dirent.inode = de->inode;
          uint32_t name_len = de->name_len;
          if (name_len > 127u) name_len = 127u;
          for (uint32_t i = 0; i < name_len; i++)
            ext2_dirent.name[i] = de->name[i];
          ext2_dirent.name[name_len] = '\0';
          return &ext2_dirent;
        }
        current_index++;
      }

      pos += de->rec_len;
      offset = (offset - block_offset) + pos;
    }

    if (pos >= ext2_block_size) {
      offset = (offset - block_offset) + ext2_block_size;
    }
  }

  return 0;
}

/*
 * ext2_finddir_fn - VFS uyumlu dizin arama fonksiyonu.
 *
 * Dizin icinde isim eslestirir, bulunan dosya/alt dizin icin
 * yeni bir VFS node olusturur.
 */
static struct vfs_node *ext2_finddir_fn(struct vfs_node *node, char *name) {
  ext2_inode_t inode;
  if (!ext2_read_inode(&inode, node->inode)) return 0;

  uint32_t dir_size = inode.i_size;

  uint32_t blk_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
  paging_map(blk_phys, blk_phys,
             (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));

  uint32_t offset = 0;

  while (offset < dir_size) {
    uint32_t file_block = offset / ext2_block_size;
    uint32_t block_offset = offset % ext2_block_size;

    uint32_t block_num = ext2_get_block_num(&inode, file_block);
    if (block_num == 0) break;

    ext2_read_block(block_num, (uint8_t *)(uintptr_t)blk_phys);

    uint8_t *block_data = (uint8_t *)(uintptr_t)blk_phys;
    uint32_t pos = block_offset;

    while (pos < ext2_block_size && (offset - block_offset + pos) < dir_size) {
      ext2_dir_entry_t *de = (ext2_dir_entry_t *)(block_data + pos);
      uint32_t entry_header_size = 8u;

      if (de->rec_len == 0) break;
      if (de->rec_len < entry_header_size) break;
      if (pos + de->rec_len > ext2_block_size) break;
      if ((uint32_t)de->name_len > (uint32_t)de->rec_len - entry_header_size) break;

      if (de->inode != 0) {
        /* Isim karsilastirmasi */
        uint32_t name_len = de->name_len;
        int match = 1;

        /* Aranan ismin uzunlugunu hesapla */
        uint32_t search_len = 0;
        while (name[search_len] != '\0') search_len++;

        if (search_len != name_len) {
          match = 0;
        } else {
          for (uint32_t i = 0; i < name_len; i++) {
            if (de->name[i] != name[i]) {
              match = 0;
              break;
            }
          }
        }

        if (match) {
          /* Bulunan dosya/dizin icin yeni VFS node olustur */
          ext2_inode_t found_inode;
          if (!ext2_read_inode(&found_inode, de->inode)) return 0;

          uint32_t np = (uint32_t)(uintptr_t)pmm_alloc_block();
          paging_map(np, np, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE));

          vfs_node_t *new_node = (vfs_node_t *)(uintptr_t)np;

          for (int c = 0; c < 128; c++) new_node->name[c] = 0;
          uint32_t copy_len = name_len;
          if (copy_len > 127u) copy_len = 127u;
          for (uint32_t i = 0; i < copy_len; i++)
            new_node->name[i] = de->name[i];
          new_node->name[copy_len] = '\0';

          new_node->inode = de->inode;
          new_node->size  = found_inode.i_size;

          if ((found_inode.i_mode & 0xF000u) == EXT2_S_IFDIR) {
            new_node->flags   = FS_DIRECTORY;
            new_node->read    = 0;
            new_node->write   = 0;
            new_node->readdir = ext2_readdir_fn;
            new_node->finddir = ext2_finddir_fn;
          } else {
            new_node->flags   = FS_FILE;
            new_node->read    = ext2_read;
            new_node->write   = 0;
            new_node->readdir = 0;
            new_node->finddir = 0;
          }

          new_node->open  = 0;
          new_node->close = 0;

          return new_node;
        }
      }

      pos += de->rec_len;
      offset = (offset - block_offset) + pos;
    }

    if (pos >= ext2_block_size) {
      offset = (offset - block_offset) + ext2_block_size;
    }
  }

  return 0;
}

/* ============================================================ */
/*              MOUNT FONKSIYONU                               */
/* ============================================================ */

vfs_node_t *ext2_mount(vfs_node_t *partition_node) {
  uint8_t col_cyan  = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
  uint8_t col_green = VGA_MAKE_COLOR(VGA_LIGHT_GREEN, VGA_BLACK);
  uint8_t col_yellow = VGA_MAKE_COLOR(VGA_YELLOW, VGA_BLACK);
  uint8_t col_red   = VGA_MAKE_COLOR(VGA_LIGHT_RED, VGA_BLACK);

  if (!partition_node) {
    vga_print("[EXT2] Partition node gecersiz!\n", col_red);
    return 0;
  }

  ext2_part = partition_node;

  extern uint32_t ext2_ind_phys;
  extern uint32_t ext2_dind_phys;
  extern uint32_t ext2_readdir_phys;

  if (!ext2_ind_phys) {
    ext2_ind_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
    paging_map(ext2_ind_phys, ext2_ind_phys,
               (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
  }
  if (!ext2_dind_phys) {
    ext2_dind_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
    paging_map(ext2_dind_phys, ext2_dind_phys,
               (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
  }
  if (!ext2_readdir_phys) {
    ext2_readdir_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
    paging_map(ext2_readdir_phys, ext2_readdir_phys,
               (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
  }

  vga_print("[EXT2 Debug] Superblok okunuyor (Offset 1024)...\n", col_cyan);

  /* ---- Superblock oku (offset 1024, boyut 1024) ---- */
  uint8_t sb_buf[1024];
  if (ext2_disk_read(EXT2_SUPERBLOCK_OFFSET, 1024u, sb_buf) != 1024u) {
    vga_print("[EXT2] Superblock okunamadi!\n", col_red);
    ext2_part = 0;
    return 0;
  }

  /* sb_buf'dan ext2_sb'ye kopyala */
  uint8_t *dst = (uint8_t *)&ext2_sb;
  for (uint32_t i = 0; i < sizeof(ext2_superblock_t) && i < 1024u; i++)
    dst[i] = sb_buf[i];

  /* Magic kontrol */
  if (ext2_sb.s_magic != EXT2_SUPER_MAGIC) {
    vga_print("[EXT2] HATA: Gecersiz Superblok!\n", col_red);
    vga_print("[EXT2 Debug] Beklenen Magic: 0xEF53, Okunan: 0x", col_yellow);
    vga_print_hex((uint32_t)ext2_sb.s_magic, col_yellow);
    vga_print("\n", col_yellow);
    vga_print("[EXT2] Ext2 imzasi bulunamadi (magic: 0x", col_yellow);
    vga_print_hex((uint32_t)ext2_sb.s_magic, col_yellow);
    vga_print(").\n", col_yellow);
    ext2_part = 0;
    return 0;
  }

  /* Blok boyutunu hesapla */
  ext2_block_size = 1024u << ext2_sb.s_log_block_size;

  /* Inode boyutu */
  ext2_inode_size = (ext2_sb.s_rev_level >= 1u) ? ext2_sb.s_inode_size : 128u;

  /* Blok grubu sayisi */
  ext2_groups_count = (ext2_sb.s_blocks_count + ext2_sb.s_blocks_per_group - 1u)
                      / ext2_sb.s_blocks_per_group;

  vga_print("[EXT2] Ext2 dosya sistemi mount edildi!\n", col_green);
  vga_print("[EXT2]   Magic: 0xEF53, Blok Boyutu: ", col_cyan);
  vga_print_num(ext2_block_size, col_green);
  vga_print(" B\n", col_cyan);
  vga_print("[EXT2]   Toplam Inode: ", col_cyan);
  vga_print_num(ext2_sb.s_inodes_count, col_green);
  vga_print(", Toplam Blok: ", col_cyan);
  vga_print_num(ext2_sb.s_blocks_count, col_green);
  vga_print("\n", col_cyan);
  vga_print("[EXT2]   Blok Grubu Sayisi: ", col_cyan);
  vga_print_num(ext2_groups_count, col_green);
  vga_print(", Inode Boyutu: ", col_cyan);
  vga_print_num(ext2_inode_size, col_green);
  vga_print(" B\n", col_cyan);

  /* Volume adi */
  if (ext2_sb.s_volume_name[0] != '\0') {
    vga_print("[EXT2]   Volume: \"", col_cyan);
    char vol_name[17];
    for (int i = 0; i < 16; i++) vol_name[i] = ext2_sb.s_volume_name[i];
    vol_name[16] = '\0';
    vga_print(vol_name, col_yellow);
    vga_print("\"\n", col_cyan);
  }

  /* ---- Block Group Descriptor Table (BGDT) oku ---- */
  /* BGDT, superblock'tan sonraki blokta baslar.
   * Eger block_size == 1024 ise, BGDT blok 2'de.
   * Eger block_size >= 2048 ise, BGDT blok 1'de. */
  uint32_t bgd_block;
  if (ext2_block_size == 1024u) {
    bgd_block = 2u;
  } else {
    bgd_block = 1u;
  }

  uint32_t bgd_total_size = ext2_groups_count * sizeof(ext2_bg_descriptor_t);
  uint32_t bgd_blocks_needed = (bgd_total_size + ext2_block_size - 1u) / ext2_block_size;

  /* BGD tamponu tahsis et */
  uint32_t bgd_pages = (bgd_total_size + 4095u) / 4096u;
  if (bgd_pages == 0) bgd_pages = 1;

  uint32_t bgd_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
  paging_map(bgd_phys, bgd_phys,
             (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));

  /* Ek sayfalar gerekiyorsa (buyuk disk) */
  for (uint32_t p = 1; p < bgd_pages && p < 4u; p++) {
    uint32_t extra = (uint32_t)(uintptr_t)pmm_alloc_block();
    paging_map(extra, extra,
               (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
  }

  /* BGDT'yi oku (blok blok) */
  for (uint32_t b = 0; b < bgd_blocks_needed && b < 4u; b++) {
    uint32_t read_offset = (bgd_block + b) * ext2_block_size;
    uint32_t dst_offset = b * ext2_block_size;
    ext2_disk_read(read_offset, ext2_block_size,
                   (uint8_t *)(uintptr_t)(bgd_phys + dst_offset));
  }

  ext2_bgd_table = (ext2_bg_descriptor_t *)(uintptr_t)bgd_phys;

  /* ---- Root Inode (Inode 2) oku ve VFS node olustur ---- */
  ext2_inode_t root_inode;
  if (!ext2_read_inode(&root_inode, EXT2_ROOT_INO)) {
    vga_print("[EXT2] Root inode (2) okunamadi!\n", col_red);
    ext2_part = 0;
    return 0;
  }

  vga_print("[EXT2]   Root Inode boyutu: ", col_cyan);
  vga_print_num(root_inode.i_size, col_green);
  vga_print(" B, Bloklar: ", col_cyan);
  vga_print_num(root_inode.i_blocks, col_green);
  vga_print("\n", col_cyan);

  /* Root VFS node olustur */
  uint32_t root_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
  paging_map(root_phys, root_phys, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE));

  vfs_node_t *root_node = (vfs_node_t *)(uintptr_t)root_phys;

  for (int c = 0; c < 128; c++) root_node->name[c] = 0;
  root_node->name[0] = '/';

  root_node->flags   = FS_DIRECTORY;
  root_node->inode   = EXT2_ROOT_INO;
  root_node->size    = root_inode.i_size;
  root_node->read    = ext2_read;
  root_node->write   = 0;
  root_node->open    = 0;
  root_node->close   = 0;
  root_node->readdir = ext2_readdir_fn;
  root_node->finddir = ext2_finddir_fn;

  /* Root dizinin icerigini listele */
  vga_print("[EXT2]   Root dizin icerigi:\n", col_cyan);
  for (uint32_t i = 0; i < 32u; i++) {
    struct dirent *de = ext2_readdir_fn(root_node, i);
    if (!de) break;
    vga_print("    ", col_cyan);
    vga_print(de->name, col_green);
    vga_print("\n", col_cyan);
  }

  return root_node;
}
