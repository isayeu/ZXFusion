#ifndef ZX_FUSION_MEMORY_H
#define ZX_FUSION_MEMORY_H

#include "../boot/bootinfo.h"

/* The 8-12 MiB user window reserves 10.75-11 MiB for shared mappings and
   11-12 MiB for the anonymous heap and a randomized stack window. */
#define ZX_USER_IMAGE_TOP    0x00ac0000ULL
#define ZX_USER_SHARED_BOTTOM 0x00ac0000ULL
#define ZX_USER_SHARED_TOP   0x00b00000ULL
#define ZX_USER_SHARED_PAGES 64u
#define ZX_USER_HEAP_BOTTOM 0x00b00000ULL
#define ZX_USER_HEAP_TOP    0x00bf0000ULL
#define ZX_USER_HEAP_PAGES  240u

typedef struct {
    zx_u64 *pml4;
    zx_u64 *pdpt;
    zx_u64 *directory;
    zx_u64 *user_table;
    zx_u64 *user_table_high;
} zx_address_space;

void paging_init(void);
void pmm_init(const zx_boot_info *boot);
void *pmm_alloc_page(void);
void *pmm_alloc_pages(unsigned int count);
void pmm_free_page(void *page);
zx_u64 pmm_total_pages(void);
zx_u64 pmm_free_pages(void);
int paging_map_user_page(zx_u64 virtual_address, zx_u64 physical_address,
                         int writable, int executable);
int paging_map_shared_user_page(zx_u64 virtual_address,
                                zx_u64 physical_address, int writable);
int paging_user_page_is_demandable(zx_u64 virtual_address);
int paging_user_range_mapped(zx_u64 address, zx_u64 length);
int paging_user_range_writable(zx_u64 address, zx_u64 length);
zx_u64 paging_unmap_user_page(zx_u64 virtual_address);
int paging_address_space_create(zx_address_space *space);
void paging_address_space_activate(zx_address_space *space);
void paging_address_space_deactivate(void);
void paging_address_space_destroy(zx_address_space *space);

#endif
