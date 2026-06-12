/*
 * Gummy OS - Ext2 Dosya Sistemi Baslik Dosyasi (Sadece Okuma)
 *
 * Ext2 spesifikasyonuna uygun veri yapilari ve fonksiyon prototipleri.
 * Bir GPT bolumundeki Ext2 dosya sistemini VFS'ye baglamak icin kullanilir.
 */

#ifndef EXT2_H
#define EXT2_H

#include <stdint.h>
#include "vfs.h"

/* Ext2 Magic Number */
#define EXT2_SUPER_MAGIC 0xEF53u

/* Superblock disk uzerindeki sabit offset (bayt) */
#define EXT2_SUPERBLOCK_OFFSET 1024u

/* Inode sabitleri */
#define EXT2_ROOT_INO 2u /* Root dizin her zaman Inode 2 */

/* Dosya tipi bayraklari (i_mode ust 4 bit) */
#define EXT2_S_IFREG  0x8000u /* Normal dosya */
#define EXT2_S_IFDIR  0x4000u /* Dizin */
#define EXT2_S_IFLNK  0xA000u /* Symbolic link */

/* Dizin girdisi dosya tipi (ext2_dir_entry_t.file_type) */
#define EXT2_FT_UNKNOWN  0
#define EXT2_FT_REG_FILE 1
#define EXT2_FT_DIR      2
#define EXT2_FT_SYMLINK  7

/* ============================================================ */
/*                  EXT2 VERI YAPILARI                          */
/* ============================================================ */

/*
 * ext2_superblock_t - Superblock (1024 bayt, offset 1024'te bulunur)
 *
 * Dosya sisteminin genel bilgilerini icerir.
 * Sadece kullanilan alanlarin offset'leri tanimlanmistir.
 */
typedef struct {
  uint32_t s_inodes_count;         /* Toplam inode sayisi */
  uint32_t s_blocks_count;         /* Toplam blok sayisi */
  uint32_t s_r_blocks_count;       /* Ayrilmis blok sayisi */
  uint32_t s_free_blocks_count;    /* Bos blok sayisi */
  uint32_t s_free_inodes_count;    /* Bos inode sayisi */
  uint32_t s_first_data_block;     /* Ilk veri blogu (genelde 0 veya 1) */
  uint32_t s_log_block_size;       /* Blok boyutu = 1024 << bu deger */
  uint32_t s_log_frag_size;        /* Fragment boyutu */
  uint32_t s_blocks_per_group;     /* Blok grubu basina blok sayisi */
  uint32_t s_frags_per_group;      /* Blok grubu basina fragment sayisi */
  uint32_t s_inodes_per_group;     /* Blok grubu basina inode sayisi */
  uint32_t s_mtime;                /* Son mount zamani */
  uint32_t s_wtime;                /* Son yazma zamani */
  uint16_t s_mnt_count;            /* Mount sayisi */
  uint16_t s_max_mnt_count;        /* Max mount sayisi */
  uint16_t s_magic;                /* Magic: 0xEF53 */
  uint16_t s_state;                /* Dosya sistemi durumu */
  uint16_t s_errors;               /* Hata davranisi */
  uint16_t s_minor_rev_level;      /* Minor revision */
  uint32_t s_lastcheck;            /* Son kontrol zamani */
  uint32_t s_checkinterval;        /* Kontrol araligi */
  uint32_t s_creator_os;           /* Yaratici OS */
  uint32_t s_rev_level;            /* Revision level */
  uint16_t s_def_resuid;           /* Varsayilan ayrilmis UID */
  uint16_t s_def_resgid;           /* Varsayilan ayrilmis GID */

  /* --- Rev 1 alanlari --- */
  uint32_t s_first_ino;            /* Ilk kullanilabilir inode */
  uint16_t s_inode_size;           /* Inode yapisi boyutu (bayt) */
  uint16_t s_block_group_nr;       /* Bu superblock'un blok grubu */
  uint32_t s_feature_compat;       /* Uyumlu ozellikler */
  uint32_t s_feature_incompat;     /* Uyumsuz ozellikler */
  uint32_t s_feature_ro_compat;    /* Salt okunur uyumlu ozellikler */
  uint8_t  s_uuid[16];             /* Volume UUID */
  char     s_volume_name[16];      /* Volume adi */
  char     s_last_mounted[64];     /* Son mount noktasi */
  uint32_t s_algo_bitmap;          /* Bitmap algoritma */

  /* Padding: superblock toplam 1024 bayt */
  uint8_t  s_padding[820];
} __attribute__((packed)) ext2_superblock_t;

/*
 * ext2_bg_descriptor_t - Block Group Descriptor (32 bayt)
 *
 * Her blok grubunun bitmap ve inode tablosu konumlarini belirtir.
 */
typedef struct {
  uint32_t bg_block_bitmap;        /* Blok bitmap blogu */
  uint32_t bg_inode_bitmap;        /* Inode bitmap blogu */
  uint32_t bg_inode_table;         /* Inode tablosu baslangic blogu */
  uint16_t bg_free_blocks_count;   /* Gruptaki bos blok sayisi */
  uint16_t bg_free_inodes_count;   /* Gruptaki bos inode sayisi */
  uint16_t bg_used_dirs_count;     /* Gruptaki dizin sayisi */
  uint16_t bg_pad;                 /* Padding */
  uint8_t  bg_reserved[12];       /* Ayrilmis */
} __attribute__((packed)) ext2_bg_descriptor_t;

/*
 * ext2_inode_t - Inode (128 veya 256 bayt, s_inode_size'a bagli)
 *
 * Bir dosya veya dizinin meta verisi ve veri blok isaretcileri.
 * i_block[0..11]  : Direct bloklar
 * i_block[12]     : Singly Indirect
 * i_block[13]     : Doubly Indirect
 * i_block[14]     : Triply Indirect
 */
typedef struct {
  uint16_t i_mode;                 /* Dosya modu ve tipi */
  uint16_t i_uid;                  /* Sahip UID */
  uint32_t i_size;                 /* Dosya boyutu (bayt, alt 32 bit) */
  uint32_t i_atime;                /* Son erisim zamani */
  uint32_t i_ctime;                /* Olusturma zamani */
  uint32_t i_mtime;                /* Son degisiklik zamani */
  uint32_t i_dtime;                /* Silme zamani */
  uint16_t i_gid;                  /* Grup ID */
  uint16_t i_links_count;          /* Hard link sayisi */
  uint32_t i_blocks;               /* 512 baytlik sektor sayisi */
  uint32_t i_flags;                /* Dosya bayraklari */
  uint32_t i_osd1;                 /* OS'e ozel deger 1 */
  uint32_t i_block[15];            /* Blok isaretcileri */
  uint32_t i_generation;           /* Dosya surumu (NFS) */
  uint32_t i_file_acl;             /* ACL blogu */
  uint32_t i_dir_acl;              /* Dizin ACL / boyut ust 32 bit */
  uint32_t i_faddr;                /* Fragment adresi */
  uint8_t  i_osd2[12];            /* OS'e ozel deger 2 */
} __attribute__((packed)) ext2_inode_t;

/*
 * ext2_dir_entry_t - Dizin Girdisi (degisken uzunluk)
 *
 * Bir dizindeki dosya/alt dizin kaydi.
 * name alani null-terminated OLMAYABILIR, name_len kullanilmalidir.
 */
typedef struct {
  uint32_t inode;                  /* Bu girdinin Inode numarasi */
  uint16_t rec_len;                /* Toplam girdi uzunlugu (bayt) */
  uint8_t  name_len;               /* Dosya adi uzunlugu */
  uint8_t  file_type;              /* Dosya tipi (EXT2_FT_*) */
  char     name[256];              /* Dosya adi (null-terminated olmayabilir) */
} __attribute__((packed)) ext2_dir_entry_t;

/* ============================================================ */
/*                  FONKSIYON PROTOTIPLERI                      */
/* ============================================================ */

/*
 * ext2_mount - Verilen partition node'unu Ext2 olarak mount eder.
 * Basarili olursa root dizin VFS node'unu dondurur, aksi halde NULL.
 */
vfs_node_t *ext2_mount(vfs_node_t *partition_node);

#endif /* EXT2_H */
