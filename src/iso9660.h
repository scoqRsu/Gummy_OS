#ifndef ISO9660_H
#define ISO9660_H

#include <stdint.h>
#include "vfs.h"
#include "ahci.h"

typedef struct {
  uint8_t length;
  uint8_t ext_attr_length;
  uint32_t extent_lba_lsb;
  uint32_t extent_lba_msb;
  uint32_t data_length_lsb;
  uint32_t data_length_msb;
  uint8_t recording_date[7];
  uint8_t flags;
  uint8_t file_unit_size;
  uint8_t interleave_gap_size;
  uint16_t vol_seq_number_lsb;
  uint16_t vol_seq_number_msb;
  uint8_t name_len;
  char name[1]; // VLA for name, actually dynamic
} __attribute__((packed)) iso9660_dir_record_t;

typedef struct {
  uint8_t type;
  char id[5]; // "CD001"
  uint8_t version;
  uint8_t rsv0;
  char sys_id[32];
  char vol_id[32];
  uint8_t rsv1[8];
  uint32_t vol_space_size_lsb;
  uint32_t vol_space_size_msb;
  uint8_t rsv2[32];
  uint16_t vol_set_size_lsb;
  uint16_t vol_set_size_msb;
  uint16_t vol_seq_number_lsb;
  uint16_t vol_seq_number_msb;
  uint16_t logical_block_size_lsb;
  uint16_t logical_block_size_msb;
  uint32_t path_table_size_lsb;
  uint32_t path_table_size_msb;
  uint32_t type_l_path_table;
  uint32_t opt_type_l_path_table;
  uint32_t type_m_path_table;
  uint32_t opt_type_m_path_table;
  iso9660_dir_record_t root_dir_record; // 34 bytes
  uint8_t padding[1858]; // remaining of 2048
} __attribute__((packed)) iso9660_pvd_t;

vfs_node_t* iso9660_init(hba_port_t *port);

#endif
