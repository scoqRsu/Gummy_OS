#include "iso9660.h"
#include "pmm.h"
#include "vga.h"
#include "paging.h"

static hba_port_t *iso_port = 0;

static int kstrcmp_iso(const char *s1, const char *s2) {
  while (*s1 && *s1 != ';' && *s2) {
    if (*s1 != *s2) return *s1 - *s2;
    s1++; s2++;
  }
  if (*s1 == ';' && *s2 == '\0') return 0;
  if (*s1 == '\0' && *s2 == '\0') return 0;
  return *s1 - *s2;
}

static void strcpy_iso(char *dest, const char *src, uint32_t len) {
  for (uint32_t i = 0; i < len; i++) {
    if (src[i] == ';') {
      dest[i] = '\0';
      return;
    }
    dest[i] = src[i];
  }
  dest[len] = '\0';
}

uint32_t iso_read(vfs_node_t *node, uint32_t offset, uint32_t size, uint8_t *buffer) {
  if (offset >= node->size) return 0;
  if (offset + size > node->size) {
    size = node->size - offset;
  }

  uint32_t start_lba = node->inode + (offset / 2048);
  uint32_t end_lba = node->inode + ((offset + size - 1) / 2048);
  uint32_t lba_count = end_lba - start_lba + 1;

  uint32_t buf_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
  paging_map(buf_phys, buf_phys, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
  uint8_t *sector_buf = (uint8_t *)(uintptr_t)buf_phys;

  uint32_t bytes_read = 0;
  uint32_t current_lba = start_lba;
  uint32_t current_offset = offset % 2048;

  while (bytes_read < size) {
    if (!ahci_read_satapi(iso_port, current_lba, 1, sector_buf)) {
      break;
    }

    uint32_t bytes_to_copy = 2048 - current_offset;
    if (bytes_read + bytes_to_copy > size) {
      bytes_to_copy = size - bytes_read;
    }

    for (uint32_t i = 0; i < bytes_to_copy; i++) {
      buffer[bytes_read + i] = sector_buf[current_offset + i];
    }

    bytes_read += bytes_to_copy;
    current_offset = 0;
    current_lba++;
  }

  return bytes_read;
}

struct dirent *iso_readdir(vfs_node_t *node, uint32_t index) {
  if ((node->flags & FS_DIRECTORY) == 0) return 0;

  uint32_t buf_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
  paging_map(buf_phys, buf_phys, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
  uint8_t *sector_buf = (uint8_t *)(uintptr_t)buf_phys;

  uint32_t current_lba = node->inode;
  uint32_t dir_size = node->size;
  uint32_t offset = 0;
  uint32_t current_index = 0;

  while (offset < dir_size) {
    uint32_t lba = current_lba + (offset / 2048);
    uint32_t sec_offset = offset % 2048;

    if (sec_offset == 0) {
      if (!ahci_read_satapi(iso_port, lba, 1, sector_buf)) {
        return 0;
      }
    }

    iso9660_dir_record_t *record = (iso9660_dir_record_t *)(sector_buf + sec_offset);
    if (record->length == 0) {
      offset = (offset / 2048 + 1) * 2048;
      continue;
    }

    if (current_index == index) {
      uint32_t dirent_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
      dirent_t *dir = (dirent_t *)(uintptr_t)dirent_phys;
      
      if (record->name_len == 1 && record->name[0] == 0) {
        dir->name[0] = '.'; dir->name[1] = '\0';
      } else if (record->name_len == 1 && record->name[0] == 1) {
        dir->name[0] = '.'; dir->name[1] = '.'; dir->name[2] = '\0';
      } else {
        strcpy_iso(dir->name, record->name, record->name_len);
      }
      dir->inode = record->extent_lba_lsb;
      return dir;
    }

    current_index++;
    offset += record->length;
  }

  return 0;
}

vfs_node_t *iso_finddir(vfs_node_t *node, char *name) {
  if ((node->flags & FS_DIRECTORY) == 0) return 0;

  uint32_t buf_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
  paging_map(buf_phys, buf_phys, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
  uint8_t *sector_buf = (uint8_t *)(uintptr_t)buf_phys;

  uint32_t current_lba = node->inode;
  uint32_t dir_size = node->size;
  uint32_t offset = 0;

  while (offset < dir_size) {
    uint32_t lba = current_lba + (offset / 2048);
    uint32_t sec_offset = offset % 2048;

    if (sec_offset == 0) {
      if (!ahci_read_satapi(iso_port, lba, 1, sector_buf)) {
        return 0;
      }
    }

    iso9660_dir_record_t *record = (iso9660_dir_record_t *)(sector_buf + sec_offset);
    if (record->length == 0) {
      offset = (offset / 2048 + 1) * 2048;
      continue;
    }

    char rname[128];
    if (record->name_len == 1 && record->name[0] == 0) {
      rname[0] = '.'; rname[1] = '\0';
    } else if (record->name_len == 1 && record->name[0] == 1) {
      rname[0] = '.'; rname[1] = '.'; rname[2] = '\0';
    } else {
      strcpy_iso(rname, record->name, record->name_len);
    }

    if (kstrcmp_iso(rname, name) == 0) {
      uint32_t node_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
      vfs_node_t *out_node = (vfs_node_t *)(uintptr_t)node_phys;
      
      char *d = out_node->name;
      char *s = rname;
      while (*s) *d++ = *s++;
      *d = '\0';

      out_node->inode = record->extent_lba_lsb;
      out_node->size = record->data_length_lsb;
      out_node->flags = (record->flags & 2) ? FS_DIRECTORY : FS_FILE;
      out_node->read = iso_read;
      out_node->write = 0;
      out_node->open = 0;
      out_node->close = 0;
      out_node->readdir = iso_readdir;
      out_node->finddir = iso_finddir;

      return out_node;
    }

    offset += record->length;
  }

  return 0;
}

vfs_node_t* iso9660_init(hba_port_t *port) {
  iso_port = port;

  uint32_t buf_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
  paging_map(buf_phys, buf_phys, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
  uint8_t *sector_buf = (uint8_t *)(uintptr_t)buf_phys;

  if (!ahci_read_satapi(port, 16, 1, sector_buf)) {
    return 0;
  }

  iso9660_pvd_t *pvd = (iso9660_pvd_t *)sector_buf;
  if (pvd->id[0] != 'C' || pvd->id[1] != 'D' || pvd->id[2] != '0' || pvd->id[3] != '0' || pvd->id[4] != '1') {
    return 0;
  }

  uint32_t node_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
  vfs_node_t *root_node = (vfs_node_t *)(uintptr_t)node_phys;

  root_node->name[0] = '/';
  root_node->name[1] = '\0';
  root_node->inode = pvd->root_dir_record.extent_lba_lsb;
  root_node->size = pvd->root_dir_record.data_length_lsb;
  root_node->flags = FS_DIRECTORY;
  root_node->read = iso_read;
  root_node->write = 0;
  root_node->open = 0;
  root_node->close = 0;
  root_node->readdir = iso_readdir;
  root_node->finddir = iso_finddir;

  return root_node;
}
