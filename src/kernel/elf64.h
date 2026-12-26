#ifndef ZX_FUSION_ELF64_H
#define ZX_FUSION_ELF64_H

#include "../boot/bootinfo.h"

#define ELF64_LAZY_RANGE_LIMIT 16u
typedef struct {
    zx_u64 start;
    zx_u64 end;
    unsigned char writable;
    unsigned char executable;
} elf64_lazy_range;

int elf64_validate(const void *image, zx_u64 image_size);
int elf64_image_extent(const void *image, zx_u64 image_size,
                       zx_u64 *highest_address);
int elf64_load(const void *image, zx_u64 image_size, zx_u64 load_bias,
               zx_u64 *entry,
               elf64_lazy_range *lazy_ranges, unsigned int lazy_capacity,
               unsigned int *lazy_count);
void elf64_unload(void);

#endif
