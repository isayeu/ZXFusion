#include "elf64.h"
#include "memory.h"

typedef unsigned char zx_u8;
typedef unsigned short zx_u16;
typedef unsigned int zx_u32;
typedef signed long long zx_s64;

typedef struct {
    zx_u64 virtual_address;
    zx_u64 physical_address;
} loaded_page;

/* The 8–12 MiB user window contains 1024 4 KiB pages. */
static loaded_page loaded_pages[1024];
static unsigned int loaded_page_count;

typedef struct __attribute__((packed)) {
    zx_u8 ident[16];
    zx_u16 type;
    zx_u16 machine;
    zx_u32 version;
    zx_u64 entry;
    zx_u64 program_offset;
    zx_u64 section_offset;
    zx_u32 flags;
    zx_u16 header_size;
    zx_u16 program_entry_size;
    zx_u16 program_count;
    zx_u16 section_entry_size;
    zx_u16 section_count;
    zx_u16 section_names;
} elf64_header;

typedef struct __attribute__((packed)) {
    zx_u32 type;
    zx_u32 flags;
    zx_u64 offset;
    zx_u64 virtual_address;
    zx_u64 physical_address;
    zx_u64 file_size;
    zx_u64 memory_size;
    zx_u64 alignment;
} elf64_program;

typedef struct __attribute__((packed)) {
    zx_u32 name;
    zx_u32 type;
    zx_u64 flags;
    zx_u64 address;
    zx_u64 offset;
    zx_u64 size;
    zx_u32 link;
    zx_u32 info;
    zx_u64 alignment;
    zx_u64 entry_size;
} elf64_section;

typedef struct __attribute__((packed)) {
    zx_u64 offset;
    zx_u64 info;
    zx_s64 addend;
} elf64_rela;

#define ELF64_SHT_RELA 4u
#define ELF64_R_X86_64_64 1u
#define ELF64_R_X86_64_PC32 2u
#define ELF64_R_X86_64_PLT32 4u
#define ELF64_R_X86_64_32 10u
#define ELF64_R_X86_64_32S 11u

static int range_fits(zx_u64 offset, zx_u64 length, zx_u64 total) {
    return offset <= total && length <= total - offset;
}

int elf64_validate(const void *image, zx_u64 image_size) {
    if (image == 0 || image_size < sizeof(elf64_header)) return 0;
    const elf64_header *header = (const elf64_header *)image;
    if (header->ident[0] != 0x7f || header->ident[1] != 'E' ||
        header->ident[2] != 'L' || header->ident[3] != 'F' ||
        header->ident[4] != 2 || header->ident[5] != 1 || header->ident[6] != 1 ||
        header->type != 2 || header->machine != 0x3e || header->version != 1 ||
        header->header_size != sizeof(elf64_header) ||
        header->program_entry_size != sizeof(elf64_program) ||
        header->program_count == 0 || header->program_count > 128)
        return 0;
    zx_u64 table_size = (zx_u64)header->program_count * sizeof(elf64_program);
    if (!range_fits(header->program_offset, table_size, image_size)) return 0;
    if (header->section_count == 0 ||
        header->section_entry_size != sizeof(elf64_section))
        return 0;
    zx_u64 section_table_size =
        (zx_u64)header->section_count * sizeof(elf64_section);
    if (!range_fits(header->section_offset, section_table_size, image_size))
        return 0;
    const elf64_section *sections = (const elf64_section *)
        ((const zx_u8 *)image + header->section_offset);
    for (zx_u16 i = 0; i < header->section_count; ++i) {
        const elf64_section *section = &sections[i];
        if (section->type != ELF64_SHT_RELA) continue;
        if (section->entry_size != sizeof(elf64_rela) ||
            section->size % section->entry_size != 0 ||
            !range_fits(section->offset, section->size, image_size))
            return 0;
    }

    int executable_entry_found = 0;
    const elf64_program *programs = (const elf64_program *)((const zx_u8 *)image + header->program_offset);
    for (zx_u16 i = 0; i < header->program_count; ++i) {
        const elf64_program *program = &programs[i];
        if (program->type != 1) continue;
        if (program->memory_size < program->file_size ||
            !range_fits(program->offset, program->file_size, image_size) ||
            program->virtual_address > 0x00007fffffffffffULL ||
            program->memory_size > 0x0000800000000000ULL - program->virtual_address ||
            (program->alignment > 1 &&
             ((program->alignment & (program->alignment - 1)) != 0 ||
              (program->virtual_address - program->offset) % program->alignment != 0)) ||
            (program->flags & 3) == 3)
            return 0;
        if ((program->flags & 1) != 0 && header->entry >= program->virtual_address &&
            header->entry - program->virtual_address < program->memory_size)
            executable_entry_found = 1;
    }
    return executable_entry_found;
}

int elf64_image_extent(const void *image, zx_u64 image_size,
                       zx_u64 *highest_address) {
    if (highest_address == 0 || !elf64_validate(image, image_size)) return 0;
    const elf64_header *header = (const elf64_header *)image;
    const elf64_program *programs = (const elf64_program *)
        ((const zx_u8 *)image + header->program_offset);
    zx_u64 highest = 0;
    for (zx_u16 i = 0; i < header->program_count; ++i) {
        const elf64_program *program = &programs[i];
        if (program->type != 1 || program->memory_size == 0) continue;
        zx_u64 end = program->virtual_address + program->memory_size;
        if (end > highest) highest = end;
    }
    if (highest < 0x800000ULL || highest > ZX_USER_IMAGE_TOP) return 0;
    *highest_address = highest;
    return 1;
}

static loaded_page *loaded_page_for(zx_u64 virtual_address) {
    for (unsigned int i = 0; i < loaded_page_count; ++i) {
        if (virtual_address >= loaded_pages[i].virtual_address &&
            virtual_address - loaded_pages[i].virtual_address < 4096)
            return &loaded_pages[i];
    }
    return 0;
}

static zx_u8 *loaded_byte(zx_u64 virtual_address) {
    loaded_page *page = loaded_page_for(virtual_address);
    if (page == 0) return 0;
    return (zx_u8 *)page->physical_address + (virtual_address & 4095ULL);
}

static int relocation_read(zx_u64 virtual_address, unsigned int size,
                           zx_u64 *value) {
    zx_u64 result = 0;
    for (unsigned int byte = 0; byte < size; ++byte) {
        zx_u8 *location = loaded_byte(virtual_address + byte);
        if (location == 0) return 0;
        result |= (zx_u64)(*location) << (byte * 8);
    }
    *value = result;
    return 1;
}

static int relocation_write(zx_u64 virtual_address, unsigned int size,
                            zx_u64 value) {
    for (unsigned int byte = 0; byte < size; ++byte) {
        zx_u8 *location = loaded_byte(virtual_address + byte);
        if (location == 0) return 0;
        *location = (zx_u8)(value >> (byte * 8));
    }
    return 1;
}

static int apply_relocations(const void *image, const elf64_header *header,
                             zx_u64 load_bias) {
    const elf64_section *sections = (const elf64_section *)
        ((const zx_u8 *)image + header->section_offset);
    for (zx_u16 i = 0; i < header->section_count; ++i) {
        const elf64_section *section = &sections[i];
        if (section->type != ELF64_SHT_RELA) continue;
        const elf64_rela *entries = (const elf64_rela *)
            ((const zx_u8 *)image + section->offset);
        unsigned int count =
            (unsigned int)(section->size / sizeof(elf64_rela));
        for (unsigned int j = 0; j < count; ++j) {
            zx_u64 type = entries[j].info & 0xffffffffULL;
            if (entries[j].offset > 0x7fffffffffffffffULL - load_bias)
                return 0;
            zx_u64 target = entries[j].offset + load_bias;
            if (type == ELF64_R_X86_64_64) {
                zx_u64 value;
                if (!relocation_read(target, 8, &value)) return 0;
                value += load_bias;
                if (!relocation_write(target, 8, value)) return 0;
            } else if (type == ELF64_R_X86_64_32 ||
                       type == ELF64_R_X86_64_32S) {
                zx_u64 value;
                if (!relocation_read(target, 4, &value)) return 0;
                value += (zx_u32)load_bias;
                if (!relocation_write(target, 4, value)) return 0;
            } else if (type != ELF64_R_X86_64_PC32 &&
                       type != ELF64_R_X86_64_PLT32) {
                return 0;
            }
        }
    }
    return 1;
}

int elf64_load(const void *image, zx_u64 image_size, zx_u64 load_bias,
               zx_u64 *entry,
               elf64_lazy_range *lazy_ranges, unsigned int lazy_capacity,
               unsigned int *lazy_count) {
    loaded_page_count = 0;
    if (lazy_count != 0) *lazy_count = 0;
    if (!elf64_validate(image, image_size) || entry == 0 || lazy_count == 0 ||
        (load_bias & 4095ULL) != 0)
        return 0;
    const elf64_header *header = (const elf64_header *)image;
    const elf64_program *programs = (const elf64_program *)((const zx_u8 *)image + header->program_offset);
    for (zx_u16 i = 0; i < header->program_count; ++i) {
        const elf64_program *program = &programs[i];
        if (program->type != 1 || program->memory_size == 0) continue;
        if (program->virtual_address > 0x7fffffffffffffffULL - load_bias)
            return 0;
        zx_u64 virtual_address = program->virtual_address + load_bias;
        if (virtual_address < 0x800000ULL ||
            virtual_address >= ZX_USER_IMAGE_TOP ||
            program->memory_size > ZX_USER_IMAGE_TOP - virtual_address)
            return 0;
        zx_u64 first = virtual_address & ~4095ULL;
        zx_u64 last = (virtual_address + program->memory_size + 4095ULL) & ~4095ULL;
        zx_u64 file_end = virtual_address + program->file_size;
        zx_u64 lazy_start = (file_end + 4095ULL) & ~4095ULL;
        if (lazy_start < first) lazy_start = first;
        if (lazy_start > last) lazy_start = last;

        /* Keep the file-backed portion and its final partial page eager. Pure
           zero-fill pages are mapped on their first user-mode page fault. */
        zx_u64 eager_end = lazy_start;
        for (zx_u64 address = first; address < eager_end; address += 4096) {
            if (loaded_page_count >= sizeof(loaded_pages) / sizeof(loaded_pages[0])) {
                elf64_unload();
                return 0;
            }
            void *page = pmm_alloc_page();
            if (page == 0) {
                elf64_unload();
                return 0;
            }
            zx_u8 *page_bytes = (zx_u8 *)page;
            for (zx_u32 byte = 0; byte < 4096; ++byte) page_bytes[byte] = 0;
            zx_u64 file_begin = address > virtual_address ? address : virtual_address;
            zx_u64 file_end = address + 4096 < virtual_address + program->file_size
                ? address + 4096 : virtual_address + program->file_size;
            if (file_begin < file_end) {
                zx_u64 source_offset = program->offset + file_begin - virtual_address;
                zx_u64 page_offset = file_begin - address;
                const zx_u8 *source = (const zx_u8 *)image + source_offset;
                zx_u8 *destination = (zx_u8 *)page + page_offset;
                for (zx_u64 byte = 0; byte < file_end - file_begin; ++byte)
                    destination[byte] = source[byte];
            }
            if (!paging_map_user_page(address, (zx_u64)page,
                                      (program->flags & 2) != 0,
                                      (program->flags & 1) != 0)) {
                pmm_free_page(page);
                elf64_unload();
                return 0;
            }
            loaded_pages[loaded_page_count].virtual_address = address;
            loaded_pages[loaded_page_count].physical_address = (zx_u64)page;
            ++loaded_page_count;
        }
        if (lazy_start < last) {
            if (lazy_ranges == 0 || *lazy_count >= lazy_capacity) {
                elf64_unload();
                *lazy_count = 0;
                return 0;
            }
            elf64_lazy_range *range = &lazy_ranges[(*lazy_count)++];
            range->start = lazy_start;
            range->end = last;
            range->writable = (program->flags & 2) != 0;
            range->executable = (program->flags & 1) != 0;
        }
    }
    if (!apply_relocations(image, header, load_bias)) {
        elf64_unload();
        *lazy_count = 0;
        return 0;
    }
    if (header->entry > 0x7fffffffffffffffULL - load_bias) {
        elf64_unload();
        *lazy_count = 0;
        return 0;
    }
    *entry = header->entry + load_bias;
    if (*entry < 0x800000ULL || *entry >= ZX_USER_IMAGE_TOP) {
        elf64_unload();
        *lazy_count = 0;
        return 0;
    }
    return 1;
}

void elf64_unload(void) {
    while (loaded_page_count != 0) {
        loaded_page page = loaded_pages[--loaded_page_count];
        zx_u64 physical = paging_unmap_user_page(page.virtual_address);
        if (physical == page.physical_address) pmm_free_page((void *)physical);
    }
}
