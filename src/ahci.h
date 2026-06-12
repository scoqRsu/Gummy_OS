#ifndef AHCI_H
#define AHCI_H

#include <stdint.h>

/* AHCI port signature values */
#define AHCI_SIG_ATA 0x00000101u
#define AHCI_SIG_ATAPI 0xEB140101u

/* SATA status bits */
#define AHCI_SSTS_DET_MASK 0x0Fu
#define AHCI_SSTS_DET_PRESENT 0x03u

typedef struct {
  uint8_t fis_type;
  uint8_t pmport:4;
  uint8_t rsv0:3;
  uint8_t c:1;
  uint8_t command;
  uint8_t featurel;

  uint8_t lba0;
  uint8_t lba1;
  uint8_t lba2;
  uint8_t device;

  uint8_t lba3;
  uint8_t lba4;
  uint8_t lba5;
  uint8_t featureh;

  uint8_t countl;
  uint8_t counth;
  uint8_t icc;
  uint8_t control;

  uint8_t rsv1[4];
} __attribute__((packed)) fis_reg_h2d_t;

typedef struct {
  uint8_t cfl:5;
  uint8_t a:1;
  uint8_t w:1;
  uint8_t p:1;

  uint8_t r:1;
  uint8_t b:1;
  uint8_t c:1;
  uint8_t rsv0:1;
  uint8_t pmp:4;

  uint16_t prdtl;

  volatile uint32_t prdbc;

  uint32_t ctba;
  uint32_t ctbau;

  uint32_t rsv1[4];
} __attribute__((packed)) ahci_cmd_header_t;

typedef struct {
  uint32_t dba;
  uint32_t dbau;
  uint32_t rsv0;

  uint32_t dbc:22;
  uint32_t rsv1:9;
  uint32_t i:1;
} __attribute__((packed)) ahci_prdt_entry_t;

typedef struct {
  uint8_t cfis[64];
  uint8_t acmd[16];
  uint8_t rsv[48];
  ahci_prdt_entry_t prdt_entry[1];
} __attribute__((packed)) ahci_cmd_tbl_t;

typedef volatile struct {
  uint32_t clb;
  uint32_t clbu;
  uint32_t fb;
  uint32_t fbu;
  uint32_t is;
  uint32_t ie;
  uint32_t cmd;
  uint32_t rsv0;
  uint32_t tfd;
  uint32_t sig;
  uint32_t ssts;
  uint32_t sctl;
  uint32_t serr;
  uint32_t sact;
  uint32_t ci;
  uint32_t sntf;
  uint32_t fbs;
  uint32_t rsv1[11];
  uint32_t vendor[4];
} hba_port_t;

typedef volatile struct {
  uint32_t cap;
  uint32_t ghc;
  uint32_t is;
  uint32_t pi;
  uint32_t vs;
  uint32_t ccc_ctl;
  uint32_t ccc_pts;
  uint32_t em_loc;
  uint32_t em_ctl;
  uint32_t cap2;
  uint32_t bohc;
  uint8_t rsv[0xA0u - 0x2Cu];
  uint8_t vendor[0x100u - 0xA0u];
  hba_port_t ports[32];
} hba_mem_t;

void ahci_init(void);
int ahci_read_satapi(hba_port_t *port, uint32_t startl, uint32_t count, uint8_t *buf);
int ahci_rw_sata(hba_port_t *port, uint64_t startl, uint32_t count, uint8_t *buf, int is_write);

#endif
