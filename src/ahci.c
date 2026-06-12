#include "ahci.h"

#include "pci.h"
#include "vga.h"
#include "paging.h"
#include "pmm.h"
#include "vfs.h"
#include "iso9660.h"
#include "gpt.h"

#define PCI_CLASS_MASS_STORAGE 0x01u
#define PCI_SUBCLASS_SATA 0x06u

static void ahci_log_port(uint32_t port_idx, uint32_t sig) {
  uint8_t col_cyan = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
  uint8_t col_green = VGA_MAKE_COLOR(VGA_LIGHT_GREEN, VGA_BLACK);
  uint8_t col_yellow = VGA_MAKE_COLOR(VGA_YELLOW, VGA_BLACK);

  vga_print("[AHCI] Port ", col_cyan);
  vga_print_num(port_idx, col_green);
  vga_print(": ", col_cyan);

  if (sig == AHCI_SIG_ATA) {
    vga_print("SATA (HDD)", col_green);
  } else if (sig == AHCI_SIG_ATAPI) {
    vga_print("SATAPI (CD-ROM)", col_yellow);
  } else {
    vga_print("Bilinmeyen cihaz", col_yellow);
  }

  vga_print(" bulundu.\n", col_cyan);
}

static void ahci_port_init(hba_port_t *port) {
  port->cmd &= ~(1u << 0);
  port->cmd &= ~(1u << 4);

  while(1) {
    if ((port->cmd & (1u << 14)) == 0 && (port->cmd & (1u << 15)) == 0)
      break;
  }

  uint32_t mem_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
  paging_map(mem_phys, mem_phys, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));

  uint8_t *mem_ptr = (uint8_t *)(uintptr_t)mem_phys;
  for(uint32_t i=0; i<4096u; i++) mem_ptr[i] = 0;

  port->clb = mem_phys;
  port->clbu = 0;

  port->fb = mem_phys + 1024u;
  port->fbu = 0;

  ahci_cmd_header_t *cmd_header = (ahci_cmd_header_t *)(uintptr_t)port->clb;
  for (int i=0; i<32; i++) {
    cmd_header[i].prdtl = 0;
    cmd_header[i].ctba = 0;
    cmd_header[i].ctbau = 0;
  }

  cmd_header[0].ctba = mem_phys + 1280u;
  cmd_header[0].ctbau = 0;

  while (port->cmd & (1u << 15));
  port->cmd |= (1u << 4);
  port->cmd |= (1u << 0);
}

int ahci_read_satapi(hba_port_t *port, uint32_t startl, uint32_t count, uint8_t *buf) {
  port->is = (uint32_t)-1;

  int slot = 0;
  ahci_cmd_header_t *cmd_header = (ahci_cmd_header_t *)(uintptr_t)port->clb;
  cmd_header += slot;

  cmd_header->cfl = sizeof(fis_reg_h2d_t)/sizeof(uint32_t);
  cmd_header->a = 1;
  cmd_header->w = 0;
  cmd_header->prdtl = 1;

  ahci_cmd_tbl_t *cmd_tbl = (ahci_cmd_tbl_t *)(uintptr_t)cmd_header->ctba;
  uint8_t *tbl_ptr = (uint8_t *)cmd_tbl;
  for (uint32_t i=0; i<sizeof(ahci_cmd_tbl_t); i++) tbl_ptr[i] = 0;

  cmd_tbl->prdt_entry[0].dba = (uint32_t)(uintptr_t)buf;
  cmd_tbl->prdt_entry[0].dbau = 0;
  cmd_tbl->prdt_entry[0].dbc = (count * 2048u) - 1u;
  cmd_tbl->prdt_entry[0].i = 1;

  fis_reg_h2d_t *cmdfis = (fis_reg_h2d_t *)(&cmd_tbl->cfis);
  cmdfis->fis_type = 0x27;
  cmdfis->c = 1;
  cmdfis->command = 0xA0;

  cmd_tbl->acmd[0] = 0xA8;

  cmd_tbl->acmd[2] = (uint8_t)(startl >> 24);
  cmd_tbl->acmd[3] = (uint8_t)(startl >> 16);
  cmd_tbl->acmd[4] = (uint8_t)(startl >> 8);
  cmd_tbl->acmd[5] = (uint8_t)(startl);

  cmd_tbl->acmd[6] = (uint8_t)(count >> 24);
  cmd_tbl->acmd[7] = (uint8_t)(count >> 16);
  cmd_tbl->acmd[8] = (uint8_t)(count >> 8);
  cmd_tbl->acmd[9] = (uint8_t)(count);

  while ((port->tfd & (0x80 | 0x08)) != 0);

  port->ci = 1u << slot;

  while (1) {
    if ((port->ci & (1u << slot)) == 0)
      break;
    if (port->is & (1u << 30)) {
      return 0;
    }
  }

  if (port->tfd & 0x01) {
    return 0;
  }

  return 1;
}

int ahci_rw_sata(hba_port_t *port, uint64_t startl, uint32_t count, uint8_t *buf, int is_write) {
  port->is = (uint32_t)-1;

  int slot = 0;
  ahci_cmd_header_t *cmd_header = (ahci_cmd_header_t *)(uintptr_t)port->clb;
  cmd_header += slot;

  cmd_header->cfl = sizeof(fis_reg_h2d_t)/sizeof(uint32_t);
  cmd_header->a = 0;
  cmd_header->w = is_write ? 1 : 0;
  cmd_header->prdtl = 1;

  ahci_cmd_tbl_t *cmd_tbl = (ahci_cmd_tbl_t *)(uintptr_t)cmd_header->ctba;
  uint8_t *tbl_ptr = (uint8_t *)cmd_tbl;
  for (uint32_t i=0; i<sizeof(ahci_cmd_tbl_t); i++) tbl_ptr[i] = 0;

  cmd_tbl->prdt_entry[0].dba = (uint32_t)(uintptr_t)buf;
  cmd_tbl->prdt_entry[0].dbau = 0;
  cmd_tbl->prdt_entry[0].dbc = (count * 512u) - 1u;
  cmd_tbl->prdt_entry[0].i = 1;

  fis_reg_h2d_t *cmdfis = (fis_reg_h2d_t *)(&cmd_tbl->cfis);
  cmdfis->fis_type = 0x27;
  cmdfis->c = 1;
  cmdfis->command = is_write ? 0x35 : 0x25; // 0x35 WRITE DMA EXT, 0x25 READ DMA EXT

  cmdfis->lba0 = (uint8_t)(startl);
  cmdfis->lba1 = (uint8_t)(startl >> 8);
  cmdfis->lba2 = (uint8_t)(startl >> 16);
  cmdfis->device = 1 << 6; // LBA mode

  cmdfis->lba3 = (uint8_t)(startl >> 24);
  cmdfis->lba4 = (uint8_t)(startl >> 32);
  cmdfis->lba5 = (uint8_t)(startl >> 40);

  cmdfis->countl = (uint8_t)(count);
  cmdfis->counth = (uint8_t)(count >> 8);

  while ((port->tfd & (0x80 | 0x08)) != 0);

  port->ci = 1u << slot;

  while (1) {
    if ((port->ci & (1u << slot)) == 0)
      break;
    if (port->is & (1u << 30)) {
      return 0;
    }
  }

  if (port->tfd & 0x01) {
    return 0;
  }

  return 1;
}

vfs_node_t *sda_node = 0;
hba_port_t *sda_port = 0;

static uint32_t sata_vfs_read(struct vfs_node *node, uint32_t offset, uint32_t size, uint8_t *buffer) {
    if (!sda_port || size == 0) return 0;
    uint64_t start_lba = offset / 512;
    uint32_t count = (size + 511) / 512;
    
    uint32_t temp_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
    paging_map(temp_phys, temp_phys, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
    
    if (count > 8) count = 8;
    
    if (ahci_rw_sata(sda_port, start_lba, count, (uint8_t *)(uintptr_t)temp_phys, 0)) {
        uint8_t *temp_ptr = (uint8_t *)(uintptr_t)temp_phys;
        uint32_t byte_offset = offset % 512;
        for(uint32_t i=0; i<size; i++) {
            buffer[i] = temp_ptr[byte_offset + i];
        }
        return size;
    }
    return 0;
}

static uint32_t sata_vfs_write(struct vfs_node *node, uint32_t offset, uint32_t size, uint8_t *buffer) {
    if (!sda_port || size == 0) return 0;
    uint64_t start_lba = offset / 512;
    uint32_t count = (size + 511) / 512;
    
    uint32_t temp_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
    paging_map(temp_phys, temp_phys, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
    
    if (count > 8) count = 8;
    uint8_t *temp_ptr = (uint8_t *)(uintptr_t)temp_phys;
    
    uint32_t byte_offset = offset % 512;
    
    if (byte_offset != 0 || (size % 512) != 0) {
        if (!ahci_rw_sata(sda_port, start_lba, count, temp_ptr, 0)) return 0;
    }
    
    for(uint32_t i=0; i<size; i++) {
        temp_ptr[byte_offset + i] = buffer[i];
    }
    
    if (ahci_rw_sata(sda_port, start_lba, count, temp_ptr, 1)) {
        return size;
    }
    return 0;
}

static void ahci_probe_ports(hba_mem_t *abar) {
  uint32_t pi = abar->pi;

  for (uint32_t i = 0; i < 32u; i++) {
    if ((pi & (1u << i)) == 0u)
      continue;

    hba_port_t *port = &abar->ports[i];
    uint32_t ssts = port->ssts;
    uint32_t det = ssts & AHCI_SSTS_DET_MASK;

    if (det != AHCI_SSTS_DET_PRESENT)
      continue;

    ahci_log_port(i, port->sig);

    if (port->sig == AHCI_SIG_ATA) {
      ahci_port_init(port);
      sda_port = port;

      uint32_t sda_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
      paging_map(sda_phys, sda_phys, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE));
      sda_node = (vfs_node_t *)(uintptr_t)sda_phys;

      for(int c=0; c<128; c++) sda_node->name[c] = 0;
      sda_node->name[0] = 's';
      sda_node->name[1] = 'd';
      sda_node->name[2] = 'a';
      sda_node->flags = FS_BLOCKDEVICE;
      sda_node->size = 0xFFFFFFFFu;
      sda_node->read = sata_vfs_read;
      sda_node->write = sata_vfs_write;

      uint8_t col_cyan = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
      uint8_t col_green = VGA_MAKE_COLOR(VGA_LIGHT_GREEN, VGA_BLACK);
      vga_print("[AHCI] SATA HDD Bulundu ve VFS'ye eklendi: /dev/sda\n", col_green);
      
      uint32_t test_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
      paging_map(test_phys, test_phys, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
      if (sata_vfs_read(sda_node, 512, 512, (uint8_t *)(uintptr_t)test_phys)) {
          vga_print("[AHCI] /dev/sda test okumasi (LBA 1) basarili!\n", col_cyan);
      }

      /* GPT bolum tablosunu tara */
      gpt_parse(sda_node);
    }

    if (port->sig == AHCI_SIG_ATAPI) {
      ahci_port_init(port);
      
      uint32_t buf_phys = (uint32_t)(uintptr_t)pmm_alloc_block();
      paging_map(buf_phys, buf_phys, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
      
      uint8_t col_cyan = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
      uint8_t col_green = VGA_MAKE_COLOR(VGA_LIGHT_GREEN, VGA_BLACK);
      uint8_t col_red = VGA_MAKE_COLOR(VGA_LIGHT_RED, VGA_BLACK);
      
      if (ahci_read_satapi(port, 16u, 1u, (uint8_t *)(uintptr_t)buf_phys)) {
        uint8_t *data = (uint8_t *)(uintptr_t)buf_phys;
        vga_print("[AHCI] SATAPI Oku Basarili! LBA16 Imza: ", col_cyan);
        for (int c = 1; c <= 5; c++) {
          char str[2] = {(char)data[c], 0};
          vga_print(str, col_green);
        }
        vga_print("\n", col_cyan);

        vga_print("[ISO] VFS Root baglaniyor...\n", col_cyan);
        fs_root = iso9660_init(port);
        if (fs_root) {
          vga_print("[ISO] VFS baglandi. Test ediliyor: KERNEL.BIN\n", col_green);
          vfs_node_t *test_file = vfs_finddir(fs_root, "KERNEL.BIN");
          if (test_file) {
            vga_print("[ISO] KERNEL.BIN bulundu! Boyut: ", col_green);
            vga_print_num(test_file->size, col_cyan);
            vga_print(" byte\n", col_cyan);
          } else {
            vga_print("[ISO] KERNEL.BIN bulunamadi.\n", col_red);
          }
        } else {
          vga_print("[ISO] VFS baglanamadi!\n", col_red);
        }

      } else {
        vga_print("[AHCI] SATAPI Oku Basarisiz!\n", col_red);
      }
    }
  }
}

void ahci_init(void) {
  uint8_t col_cyan = VGA_MAKE_COLOR(VGA_LIGHT_CYAN, VGA_BLACK);
  uint8_t col_green = VGA_MAKE_COLOR(VGA_LIGHT_GREEN, VGA_BLACK);
  uint8_t col_yellow = VGA_MAKE_COLOR(VGA_YELLOW, VGA_BLACK);
  uint8_t col_red = VGA_MAKE_COLOR(VGA_LIGHT_RED, VGA_BLACK);

  vga_print("\n", col_cyan);
  vga_print("========================================\n", col_cyan);
  vga_print("  AHCI KONTROLCU ARAMA\n", col_cyan);
  vga_print("========================================\n", col_cyan);

  for (uint16_t bus = 0; bus < 256; bus++) {
    for (uint8_t slot = 0; slot < 32; slot++) {
      for (uint8_t func = 0; func < 8; func++) {
        uint32_t reg0 = pci_read_config_32((uint8_t)bus, slot, func, 0x00);
        uint16_t vendor = (uint16_t)(reg0 & 0xFFFFu);

        if (vendor == 0xFFFFu || vendor == 0x0000u)
          continue;

        uint32_t reg2 = pci_read_config_32((uint8_t)bus, slot, func, 0x08);
        uint8_t class_code = (uint8_t)(reg2 >> 24);
        uint8_t subclass = (uint8_t)(reg2 >> 16);

        if (class_code != PCI_CLASS_MASS_STORAGE || subclass != PCI_SUBCLASS_SATA)
          continue;

        uint32_t bar5_raw = pci_read_config_32((uint8_t)bus, slot, func, PCI_BAR5);
        if ((bar5_raw & PCI_BAR_IO_MASK) != 0u) {
          vga_print("[AHCI] UYARI: BAR5 I/O olarak raporlandi.\n", col_yellow);
          continue;
        }

        uint32_t abar_addr = bar5_raw & PCI_BAR_MMIO_MASK;
        vga_print("[AHCI] Kontrolcu bulundu, ABAR: ", col_cyan);
        vga_print_hex(abar_addr, col_green);
        vga_print("\n", col_cyan);

        uint32_t map_addr = abar_addr & ~4095u;
        paging_map(map_addr, map_addr, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));
        paging_map(map_addr + 4096u, map_addr + 4096u, (uint8_t)(PAGE_PRESENT | PAGE_WRITABLE | PAGE_NOCACHE | PAGE_WRITETHRU));

        hba_mem_t *abar = (hba_mem_t *)(uintptr_t)abar_addr;
        ahci_probe_ports(abar);
        return;
      }
    }
  }

  vga_print("[AHCI] SATA kontrolcusu bulunamadi.\n", col_red);
}
