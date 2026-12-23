#ifndef ZX_FUSION_AHCI_H
#define ZX_FUSION_AHCI_H

#include "../boot/bootinfo.h"

int ahci_init(void);
unsigned int ahci_disk_count(void);
unsigned int ahci_irq_line(void);
void ahci_irq(void);
int ahci_read_sector(zx_u64 lba, void *buffer);
int ahci_read_sector_on(unsigned int disk, zx_u64 lba, void *buffer);
int ahci_write_sector(zx_u64 lba, const void *buffer);
int ahci_write_sector_on(unsigned int disk, zx_u64 lba, const void *buffer);
int ahci_flush_cache(void);

#endif
