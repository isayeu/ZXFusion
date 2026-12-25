#ifndef ZX_FUSION_BOOTINFO_H
#define ZX_FUSION_BOOTINFO_H

typedef unsigned long long zx_u64;
typedef unsigned int zx_u32;

typedef struct {
    zx_u64 framebuffer;
    zx_u64 framebuffer_size;
    zx_u32 width;
    zx_u32 height;
    zx_u32 pixels_per_scanline;
    zx_u32 pixel_format;
    zx_u64 memory_map;
    zx_u64 memory_map_size;
    zx_u64 descriptor_size;
    zx_u32 descriptor_version;
    zx_u64 acpi_rsdp;
} zx_boot_info;

#endif
