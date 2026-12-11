#ifndef ZX_FUSION_ELF64_H
#define ZX_FUSION_ELF64_H

#include "../boot/bootinfo.h"

int elf64_validate(const void *image, zx_u64 image_size);
int elf64_load(const void *image, zx_u64 image_size, zx_u64 *entry);
void elf64_unload(void);

#endif
