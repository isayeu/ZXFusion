#include "memory.h"

typedef unsigned short zx_u16;

#define PAGE_SIZE 4096ULL
#define MIN_ALLOC_ADDRESS (16ULL * 1024 * 1024)
#define MAX_MAPPED_ADDRESS (512ULL * 1024 * 1024 * 1024)
#define MAX_MEMORY_RANGES 512
#define MAX_RECYCLED_PAGES 1024
#define UEFI_MEMORY_BOOT_SERVICES_CODE 3
#define UEFI_MEMORY_BOOT_SERVICES_DATA 4
#define UEFI_MEMORY_CONVENTIONAL 7
#define UEFI_MEMORY_RUNTIME 0x8000000000000000ULL
#define LOW_MAPPED_BYTES (16ULL * 1024 * 1024)
#define NX_BIT (1ULL << 63)
#define PAGE_PRESENT 0x001ULL
#define PAGE_WRITABLE 0x002ULL
#define PAGE_LARGE 0x080ULL
#define PAGE_SHARED 0x200ULL

typedef unsigned char zx_u8;
typedef struct {
    unsigned int type;
    unsigned int padding;
    zx_u64 physical_start;
    zx_u64 virtual_start;
    zx_u64 number_of_pages;
    zx_u64 attributes;
} uefi_memory_descriptor;

typedef struct {
    zx_u64 start;
    zx_u64 next;
    zx_u64 end;
} memory_range;

static zx_u64 pml4[512] __attribute__((aligned(4096)));
static zx_u64 pdpt[512] __attribute__((aligned(4096)));
static zx_u64 page_directories[512][512] __attribute__((aligned(4096)));
static zx_u64 low_page_tables[8][512] __attribute__((aligned(4096)));
static memory_range ranges[MAX_MEMORY_RANGES];
static zx_u64 recycled_pages[MAX_RECYCLED_PAGES];
static unsigned int range_count;
static unsigned int recycled_count;
static zx_u64 available_pages;
static zx_u64 kernel_cr3;
static zx_u64 *active_user_tables[2];
static int paging_nx_enabled;
extern char _text_start[], _text_end[];
extern char _rodata_start[], _rodata_end[];
extern char _data_start[], _data_end[];
extern char _bss_start[], _bss_end[];

static void debug_write(const char *text) {
    while (*text) {
        unsigned char c = (unsigned char)*text++;
        __asm__ __volatile__("outb %0, $0xe9" : : "a"(c));
    }
}

static void debug_decimal(zx_u64 value) {
    char digits[21];
    unsigned int count = 0;
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value && count < sizeof(digits));
    while (count) {
        char one[2] = {digits[--count], 0};
        debug_write(one);
    }
}

void paging_init(void) {
    /* Build an identity map; the first 16 MiB use 4 KiB pages for W^X. */
    for (unsigned int pml4_index = 0; pml4_index < 512; ++pml4_index)
        pml4[pml4_index] = 0;
    pml4[0] = (zx_u64)pdpt | 0x003;

    unsigned int max_extended_leaf;
    unsigned int eax, ebx, ecx, edx;
    __asm__ __volatile__("cpuid" : "=a"(max_extended_leaf), "=b"(ebx), "=c"(ecx), "=d"(edx)
                         : "a"(0x80000000u));
    int nx_supported = 0;
    if (max_extended_leaf >= 0x80000001u) {
        eax = 0x80000001u;
        __asm__ __volatile__("cpuid" : "+a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx));
        nx_supported = (edx & (1u << 20)) != 0;
    }
    if (nx_supported) {
        unsigned int msr_low, msr_high;
        unsigned int msr = 0xc0000080u;
        __asm__ __volatile__("rdmsr" : "=a"(msr_low), "=d"(msr_high) : "c"(msr));
        msr_low |= 1u << 11; /* EFER.NXE */
        __asm__ __volatile__("wrmsr" : : "a"(msr_low), "d"(msr_high), "c"(msr) : "memory");
    }
    zx_u64 nx_flags = nx_supported ? NX_BIT : 0;
    paging_nx_enabled = nx_supported;

    for (unsigned int pdpt_index = 0; pdpt_index < 512; ++pdpt_index) {
        pdpt[pdpt_index] = (zx_u64)&page_directories[pdpt_index][0] | 0x003;
        zx_u64 gigabyte_base = (zx_u64)pdpt_index << 30;
        for (unsigned int page_index = 0; page_index < 512; ++page_index) {
            zx_u64 physical = gigabyte_base | ((zx_u64)page_index << 21);
            if (pdpt_index == 0 && physical < LOW_MAPPED_BYTES) {
                page_directories[pdpt_index][page_index] =
                    (zx_u64)&low_page_tables[page_index][0] | 0x003;
                for (unsigned int pte_index = 0; pte_index < 512; ++pte_index) {
                    zx_u64 address = physical + (zx_u64)pte_index * PAGE_SIZE;
                    zx_u64 flags = PAGE_PRESENT | PAGE_WRITABLE | nx_flags;
                    if (address >= (zx_u64)_text_start && address < (zx_u64)_text_end)
                        flags = PAGE_PRESENT;
                    else if ((address >= (zx_u64)_rodata_start && address < (zx_u64)_rodata_end))
                        flags = PAGE_PRESENT | nx_flags;
                    low_page_tables[page_index][pte_index] = address | flags;
                }
            } else {
                page_directories[pdpt_index][page_index] =
                    physical | PAGE_PRESENT | PAGE_WRITABLE | PAGE_LARGE | nx_flags;
            }
        }
    }

    zx_u64 cr4;
    __asm__ __volatile__("mov %%cr4, %0" : "=r"(cr4));
    if ((cr4 & (1ULL << 12)) != 0) {
        debug_write("ZX Fusion: 5-level paging detected; refusing unsafe CR3 switch\r\n");
        for (;;) __asm__ __volatile__("cli; hlt");
    }
    zx_u64 new_cr3 = (zx_u64)pml4;
    kernel_cr3 = new_cr3;
    active_user_tables[0] = 0;
    active_user_tables[1] = 0;
    __asm__ __volatile__("mov %0, %%cr3" : : "r"(new_cr3) : "memory");
    zx_u64 cr0;
    __asm__ __volatile__("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= 1ULL << 16; /* CR0.WP enforces read-only kernel text and rodata. */
    __asm__ __volatile__("mov %0, %%cr0" : : "r"(cr0) : "memory");
    debug_write("ZX Fusion: own identity page tables active; kernel text is read-only\r\n");
    if (nx_supported)
        debug_write("ZX Fusion: NX enabled for data, stack and page tables\r\n");
    else
        debug_write("ZX Fusion: CPU has no NX support; writable pages remain executable\r\n");
}

void pmm_init(const zx_boot_info *boot) {
    range_count = 0;
    recycled_count = 0;
    available_pages = 0;
    if (boot == 0 || boot->memory_map == 0 || boot->descriptor_size < sizeof(uefi_memory_descriptor)) {
        debug_write("ZX Fusion: invalid UEFI memory map\r\n");
        return;
    }

    const zx_u8 *cursor = (const zx_u8 *)(zx_u64)boot->memory_map;
    const zx_u8 *limit = cursor + boot->memory_map_size;
    while (cursor + boot->descriptor_size <= limit) {
        const uefi_memory_descriptor *desc = (const uefi_memory_descriptor *)cursor;
        cursor += boot->descriptor_size;
        if ((desc->type != UEFI_MEMORY_CONVENTIONAL &&
             desc->type != UEFI_MEMORY_BOOT_SERVICES_CODE &&
             desc->type != UEFI_MEMORY_BOOT_SERVICES_DATA) ||
            (desc->attributes & UEFI_MEMORY_RUNTIME) != 0 || desc->number_of_pages == 0)
            continue;

        zx_u64 start = desc->physical_start;
        zx_u64 end = start + desc->number_of_pages * PAGE_SIZE;
        if (end < start) continue;
        if (start < MIN_ALLOC_ADDRESS) start = MIN_ALLOC_ADDRESS;
        if (end > MAX_MAPPED_ADDRESS) end = MAX_MAPPED_ADDRESS;
        start = (start + PAGE_SIZE - 1) & ~(PAGE_SIZE - 1);
        end &= ~(PAGE_SIZE - 1);
        if (start >= end || range_count >= MAX_MEMORY_RANGES) continue;

        ranges[range_count].next = start;
        ranges[range_count].start = start;
        ranges[range_count].end = end;
        available_pages += (end - start) / PAGE_SIZE;
        ++range_count;
    }

    debug_write("ZX Fusion: physical memory ranges=");
    debug_decimal(range_count);
    debug_write(" available MiB=");
    debug_decimal((available_pages * PAGE_SIZE) / (1024 * 1024));
    debug_write("\r\n");
}

void *pmm_alloc_page(void) {
    zx_u64 page_address = 0;
    if (recycled_count != 0) {
        page_address = recycled_pages[--recycled_count];
    } else {
    for (unsigned int i = 0; i < range_count; ++i) {
        if (ranges[i].next < ranges[i].end) {
            page_address = ranges[i].next;
            ranges[i].next += PAGE_SIZE;
            break;
        }
    }
    }
    if (page_address == 0) return 0;
    volatile zx_u64 *words = (volatile zx_u64 *)page_address;
    for (unsigned int i = 0; i < PAGE_SIZE / sizeof(zx_u64); ++i) words[i] = 0;
    return (void *)page_address;
}

void *pmm_alloc_pages(unsigned int count) {
    if (count == 0) return 0;
    zx_u64 bytes = (zx_u64)count * PAGE_SIZE;
    for (unsigned int i = 0; i < range_count; ++i) {
        if (ranges[i].end - ranges[i].next < bytes) continue;
        zx_u64 page_address = ranges[i].next;
        ranges[i].next += bytes;
        volatile zx_u64 *words = (volatile zx_u64 *)page_address;
        for (zx_u64 j = 0; j < bytes / sizeof(zx_u64); ++j) words[j] = 0;
        return (void *)page_address;
    }
    return 0;
}

static void copy_page_table(zx_u64 *destination, const zx_u64 *source) {
    for (unsigned int i = 0; i < 512; ++i) destination[i] = source[i];
}

int paging_address_space_create(zx_address_space *space) {
    if (space == 0 || kernel_cr3 == 0) return 0;
    space->pml4 = 0;
    space->pdpt = 0;
    space->directory = 0;
    space->user_table = 0;
    space->user_table_high = 0;
    space->pml4 = (zx_u64 *)pmm_alloc_page();
    space->pdpt = (zx_u64 *)pmm_alloc_page();
    space->directory = (zx_u64 *)pmm_alloc_page();
    space->user_table = (zx_u64 *)pmm_alloc_page();
    space->user_table_high = (zx_u64 *)pmm_alloc_page();
    if (space->pml4 == 0 || space->pdpt == 0 ||
        space->directory == 0 || space->user_table == 0 ||
        space->user_table_high == 0) {
        paging_address_space_destroy(space);
        return 0;
    }
    copy_page_table(space->pml4, pml4);
    copy_page_table(space->pdpt, pdpt);
    copy_page_table(space->directory, page_directories[0]);
    copy_page_table(space->user_table, low_page_tables[4]);
    copy_page_table(space->user_table_high, low_page_tables[5]);

    /* Only the 8–12 MiB application window has a user-accessible path.
       All other copied kernel mappings remain supervisor-only. */
    space->pml4[0] = (zx_u64)space->pdpt | PAGE_PRESENT | PAGE_WRITABLE | 0x004ULL;
    space->pdpt[0] = (zx_u64)space->directory | PAGE_PRESENT | PAGE_WRITABLE | 0x004ULL;
    space->directory[4] = (zx_u64)space->user_table |
                          PAGE_PRESENT | PAGE_WRITABLE | 0x004ULL;
    space->directory[5] = (zx_u64)space->user_table_high |
                          PAGE_PRESENT | PAGE_WRITABLE | 0x004ULL;
    return 1;
}

void paging_address_space_activate(zx_address_space *space) {
    if (space == 0 || space->pml4 == 0) return;
    active_user_tables[0] = space->user_table;
    active_user_tables[1] = space->user_table_high;
    zx_u64 cr3 = (zx_u64)space->pml4;
    __asm__ __volatile__("mov %0, %%cr3" : : "r"(cr3) : "memory");
}

void paging_address_space_deactivate(void) {
    active_user_tables[0] = 0;
    active_user_tables[1] = 0;
    __asm__ __volatile__("mov %0, %%cr3" : : "r"(kernel_cr3) : "memory");
}

void paging_address_space_destroy(zx_address_space *space) {
    if (space == 0) return;
    zx_u64 cr3;
    __asm__ __volatile__("mov %%cr3, %0" : "=r"(cr3));
    if (space->pml4 != 0 && (zx_u64)space->pml4 == cr3)
        paging_address_space_deactivate();
    /* A process owns every user leaf in this address space, including its
       image and stack. Reclaim them here so a terminated process cannot leak
       physical pages even if it exited through a fault path. */
    zx_u64 *tables[2] = {space->user_table, space->user_table_high};
    for (unsigned int table = 0; table < 2; ++table) {
      if (tables[table] != 0) {
        for (unsigned int i = 0; i < 512; ++i) {
            zx_u64 entry = tables[table][i];
            /* The initial table is copied from the supervisor identity map;
               only leaves marked USER were allocated for this process. */
            if ((entry & (PAGE_PRESENT | 0x004ULL)) ==
                (PAGE_PRESENT | 0x004ULL)) {
                tables[table][i] = 0;
                if ((entry & PAGE_SHARED) == 0)
                    pmm_free_page((void *)(entry & 0x000ffffffffff000ULL));
            }
        }
      }
    }
    if (space->user_table != 0) pmm_free_page(space->user_table);
    if (space->user_table_high != 0) pmm_free_page(space->user_table_high);
    if (space->directory != 0) pmm_free_page(space->directory);
    if (space->pdpt != 0) pmm_free_page(space->pdpt);
    if (space->pml4 != 0) pmm_free_page(space->pml4);
    space->pml4 = 0;
    space->pdpt = 0;
    space->directory = 0;
    space->user_table = 0;
    space->user_table_high = 0;
}

static zx_u64 *user_table_for(zx_u64 virtual_address, unsigned int *page_index) {
    if (virtual_address < 0x800000ULL || virtual_address >= 0xc00000ULL) return 0;
    if (virtual_address < 0xa00000ULL) {
        *page_index = (unsigned int)((virtual_address - 0x800000ULL) / PAGE_SIZE);
        return active_user_tables[0];
    }
    *page_index = (unsigned int)((virtual_address - 0xa00000ULL) / PAGE_SIZE);
    return active_user_tables[1];
}

int paging_map_user_page(zx_u64 virtual_address, zx_u64 physical_address,
                         int writable, int executable) {
    const zx_u64 user_region_start = 0x800000ULL;
    unsigned int page_index;
    zx_u64 *table = user_table_for(virtual_address, &page_index);
    if (table == 0 || (virtual_address & (PAGE_SIZE - 1)) != 0 ||
        (physical_address & (PAGE_SIZE - 1)) != 0 ||
        virtual_address < user_region_start || virtual_address >= 0xc00000ULL ||
        physical_address < MIN_ALLOC_ADDRESS || physical_address >= MAX_MAPPED_ADDRESS)
        return 0;
    zx_u64 flags = PAGE_PRESENT | 0x004ULL; /* user-accessible leaf */
    if (writable) flags |= PAGE_WRITABLE;
    if (paging_nx_enabled && !executable) flags |= NX_BIT;

    table[page_index] = physical_address | flags;
    zx_u64 cr3;
    __asm__ __volatile__("mov %%cr3, %0" : "=r"(cr3));
    __asm__ __volatile__("mov %0, %%cr3" : : "r"(cr3) : "memory");
    return 1;
}

int paging_map_shared_user_page(zx_u64 virtual_address,
                                zx_u64 physical_address, int writable) {
    if (virtual_address < ZX_USER_SHARED_BOTTOM ||
        virtual_address >= ZX_USER_SHARED_TOP ||
        (virtual_address & (PAGE_SIZE - 1)) != 0 ||
        (physical_address & (PAGE_SIZE - 1)) != 0 ||
        physical_address < MIN_ALLOC_ADDRESS ||
        physical_address >= MAX_MAPPED_ADDRESS)
        return 0;
    unsigned int page_index;
    zx_u64 *table = user_table_for(virtual_address, &page_index);
    if (table == 0) return 0;
    zx_u64 existing = table[page_index];
    if ((existing & (PAGE_PRESENT | 0x004ULL)) ==
        (PAGE_PRESENT | 0x004ULL))
        return 0;
    zx_u64 flags = PAGE_PRESENT | 0x004ULL | PAGE_SHARED;
    if (writable) flags |= PAGE_WRITABLE;
    if (paging_nx_enabled) flags |= NX_BIT;
    table[page_index] = physical_address | flags;
    zx_u64 cr3;
    __asm__ __volatile__("mov %%cr3, %0" : "=r"(cr3));
    __asm__ __volatile__("mov %0, %%cr3" : : "r"(cr3) : "memory");
    return 1;
}

/* A user process inherits the supervisor identity-map leaves for the
   8–12 MiB window. A demand-zero access may therefore fault as a protection
   fault, not only as a not-present fault. Permit replacing only an absent
   leaf or that exact supervisor identity mapping. */
int paging_user_page_is_demandable(zx_u64 virtual_address) {
    if ((virtual_address & (PAGE_SIZE - 1)) != 0) return 0;
    unsigned int page_index;
    zx_u64 *table = user_table_for(virtual_address, &page_index);
    if (table == 0) return 0;
    zx_u64 entry = table[page_index];
    if ((entry & PAGE_PRESENT) == 0) return 1;
    return (entry & 0x004ULL) == 0 &&
           (entry & 0x000ffffffffff000ULL) == virtual_address;
}

int paging_user_range_mapped(zx_u64 address, zx_u64 length) {
    if (active_user_tables[0] == 0 || active_user_tables[1] == 0 || length == 0 ||
        address < 0x800000ULL || address >= 0xc00000ULL ||
        length > 0xc00000ULL - address)
        return 0;
    zx_u64 first = address & ~(PAGE_SIZE - 1);
    zx_u64 last = (address + length - 1) & ~(PAGE_SIZE - 1);
    for (zx_u64 page = first; page <= last; page += PAGE_SIZE) {
        unsigned int index;
        zx_u64 *table = user_table_for(page, &index);
        if (table == 0) return 0;
        zx_u64 pte = table[index];
        if ((pte & (PAGE_PRESENT | 0x004ULL)) != (PAGE_PRESENT | 0x004ULL)) return 0;
    }
    return 1;
}

int paging_user_range_writable(zx_u64 address, zx_u64 length) {
    if (!paging_user_range_mapped(address, length)) return 0;
    zx_u64 first = address & ~(PAGE_SIZE - 1);
    zx_u64 last = (address + length - 1) & ~(PAGE_SIZE - 1);
    for (zx_u64 page = first; page <= last; page += PAGE_SIZE) {
        unsigned int index;
        zx_u64 *table = user_table_for(page, &index);
        if (table == 0 || (table[index] & PAGE_WRITABLE) == 0) return 0;
    }
    return 1;
}

zx_u64 paging_unmap_user_page(zx_u64 virtual_address) {
    if ((virtual_address & (PAGE_SIZE - 1)) != 0 ||
        virtual_address < 0x800000ULL || virtual_address >= 0xc00000ULL)
        return 0;
    unsigned int index;
    zx_u64 *table = user_table_for(virtual_address, &index);
    if (table == 0) return 0;
    zx_u64 old_entry = table[index];
    if ((old_entry & (PAGE_PRESENT | 0x004ULL)) != (PAGE_PRESENT | 0x004ULL)) return 0;
    table[index] = low_page_tables[virtual_address < 0xa00000ULL ? 4 : 5][index];
    zx_u64 cr3;
    __asm__ __volatile__("mov %%cr3, %0" : "=r"(cr3));
    __asm__ __volatile__("mov %0, %%cr3" : : "r"(cr3) : "memory");
    return old_entry & 0x000ffffffffff000ULL;
}

void pmm_free_page(void *page) {
    zx_u64 address = (zx_u64)page;
    if (address < MIN_ALLOC_ADDRESS || address >= MAX_MAPPED_ADDRESS ||
        (address & (PAGE_SIZE - 1)) != 0 || recycled_count >= MAX_RECYCLED_PAGES)
        return;
    int belongs_to_free_memory = 0;
    for (unsigned int i = 0; i < range_count; ++i)
        if (address >= ranges[i].start && address < ranges[i].next)
            belongs_to_free_memory = 1;
    if (!belongs_to_free_memory) return;
    recycled_pages[recycled_count++] = address;
}

zx_u64 pmm_total_pages(void) {
    return available_pages;
}

zx_u64 pmm_free_pages(void) {
    zx_u64 free_pages = recycled_count;
    for (unsigned int i = 0; i < range_count; ++i)
        free_pages += (ranges[i].end - ranges[i].next) / PAGE_SIZE;
    return free_pages;
}
