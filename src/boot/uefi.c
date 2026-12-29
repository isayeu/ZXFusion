#include "bootinfo.h"

typedef unsigned char UINT8;
typedef unsigned short UINT16;
typedef unsigned int UINT32;
typedef unsigned long long UINT64;
typedef unsigned long long UINTN;
typedef UINT16 CHAR16;
typedef UINTN EFI_STATUS;
typedef void *EFI_HANDLE;

#define EFIAPI __attribute__((ms_abi))
#define EFI_ERROR(s) (((s) >> 63) != 0)
#define EFI_BUFFER_TOO_SMALL ((EFI_STATUS)0x8000000000000005ULL)
#define EFI_SUCCESS ((EFI_STATUS)0)
#define ALLOCATE_ADDRESS 2
#define LOADER_DATA 2

typedef struct { UINT64 signature; UINT32 revision, header_size, crc32, reserved; } EFI_TABLE_HEADER;
typedef struct { UINT32 data1; UINT16 data2, data3; UINT8 data4[8]; } EFI_GUID;
typedef struct { EFI_GUID vendor_guid; void *vendor_table; } EFI_CONFIGURATION_TABLE;

typedef struct {
    UINT32 version, horizontal_resolution, vertical_resolution, pixel_format;
    UINT32 pixel_information[4], pixels_per_scan_line;
} GOP_INFO;
typedef struct {
    UINT32 max_mode, mode;
    GOP_INFO *info;
    UINTN size_of_info;
    UINT64 framebuffer_base, framebuffer_size;
} GOP_MODE;
typedef struct { void *query_mode, *set_mode, *blt; GOP_MODE *mode; } GOP;

typedef struct {
    EFI_TABLE_HEADER header;
    CHAR16 *firmware_vendor;
    UINT32 firmware_revision, padding;
    EFI_HANDLE console_in_handle; void *con_in;
    EFI_HANDLE console_out_handle; void *con_out;
    EFI_HANDLE standard_error_handle; void *std_err;
    void *runtime_services;
    void *boot_services;
    UINTN number_of_table_entries;
    EFI_CONFIGURATION_TABLE *configuration_table;
} EFI_SYSTEM_TABLE_PREFIX;

typedef EFI_STATUS(EFIAPI *TEXT_OUT)(void *, const CHAR16 *);
typedef EFI_STATUS(EFIAPI *HANDLE_PROTOCOL)(EFI_HANDLE, EFI_GUID *, void **);
typedef EFI_STATUS(EFIAPI *ALLOCATE_PAGES)(UINT32, UINT32, UINTN, UINT64 *);
typedef EFI_STATUS(EFIAPI *ALLOCATE_POOL)(UINT32, UINTN, void **);
typedef EFI_STATUS(EFIAPI *GET_MEMORY_MAP)(UINTN *, void *, UINTN *, UINTN *, UINT32 *);
typedef EFI_STATUS(EFIAPI *EXIT_BOOT_SERVICES)(EFI_HANDLE, UINTN);
typedef EFI_STATUS(EFIAPI *LOCATE_PROTOCOL)(EFI_GUID *, void *, void **);

static EFI_GUID loaded_image_guid = {0x5b1b31a1,0x9562,0x11d2,{0x8e,0x3f,0x00,0xa0,0xc9,0x69,0x72,0x3b}};
static EFI_GUID filesystem_guid = {0x964e5b22,0x6459,0x11d2,{0x8e,0x39,0x00,0xa0,0xc9,0x69,0x72,0x3b}};
static EFI_GUID gop_guid = {0x9042a9de,0x23dc,0x4a38,{0x96,0xfb,0x7a,0xde,0xd0,0x80,0x51,0x6a}};
static EFI_GUID acpi20_guid = {0x8868e871,0xe4f1,0x11d3,{0xbc,0x22,0x00,0x80,0xc7,0x3c,0x88,0x81}};
static EFI_GUID acpi10_guid = {0xeb9d2d30,0x2d88,0x11d3,{0x9a,0x16,0x00,0x90,0x27,0x3f,0xc1,0x4d}};

static void debug_write(const char *s) {
    while (*s) { UINT8 c = (UINT8)*s++; __asm__ __volatile__("outb %0, $0xe9" : : "a"(c)); }
}
static void debug_hex(UINT64 value) {
    static const char digits[] = "0123456789ABCDEF";
    for (int shift = 60; shift >= 0; shift -= 4) {
        char digit[2] = {digits[(value >> shift) & 0x0f], 0};
        debug_write(digit);
    }
}
/* There are 32 prelinked kernel layouts in 64 KiB steps. */
static UINT32 random_u32(void) {
    UINT32 eax = 1, ebx = 0, ecx = 0, edx = 0;
    __asm__ __volatile__("cpuid"
                         : "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx));
    if ((ecx & (1u << 30)) != 0) {
        for (UINTN attempt = 0; attempt < 8; ++attempt) {
            UINT32 value = 0;
            UINT8 ok = 0;
            __asm__ __volatile__("rdrand %0; setc %1"
                                 : "=r"(value), "=m"(ok) : : "cc");
            if (ok) return value;
        }
    }
    UINT32 low, high, low2, high2;
    __asm__ __volatile__("rdtsc" : "=a"(low), "=d"(high));
    for (volatile UINTN i = 0; i < 1000; ++i) {}
    __asm__ __volatile__("rdtsc" : "=a"(low2), "=d"(high2));
    UINT64 first = ((UINT64)high << 32) | low;
    UINT64 second = ((UINT64)high2 << 32) | low2;
    return (UINT32)(first ^ (second << 13) ^ (second >> 7));
}
static void kernel_file_name(UINTN index, CHAR16 *name) {
    const CHAR16 prefix[] = {'B','O','O','T','\\','K','E','R','N','E','L'};
    UINTN n = 0;
    for (UINTN i = 0; i < sizeof(prefix) / sizeof(prefix[0]); ++i)
        name[n++] = prefix[i];
    if (index > 0) {
        if (index >= 10) name[n++] = (CHAR16)('0' + index / 10);
        name[n++] = (CHAR16)('0' + index % 10);
    }
    const CHAR16 suffix[] = {'.','B','I','N',0};
    for (UINTN i = 0; i < sizeof(suffix) / sizeof(suffix[0]); ++i)
        name[n++] = suffix[i];
}
static void *bs_fn(void *bs, UINTN index) { return ((void **)((UINT8 *)bs + sizeof(EFI_TABLE_HEADER)))[index]; }
static int guid_equal(const EFI_GUID *left, const EFI_GUID *right) {
    const UINT8 *a = (const UINT8 *)left;
    const UINT8 *b = (const UINT8 *)right;
    for (UINTN i = 0; i < sizeof(EFI_GUID); ++i)
        if (a[i] != b[i]) return 0;
    return 1;
}
static void *find_acpi_rsdp(EFI_SYSTEM_TABLE_PREFIX *st) {
    if (!st || !st->configuration_table) return 0;
    for (UINTN pass = 0; pass < 2; ++pass) {
        EFI_GUID *wanted = pass == 0 ? &acpi20_guid : &acpi10_guid;
        for (UINTN i = 0; i < st->number_of_table_entries; ++i)
            if (guid_equal(&st->configuration_table[i].vendor_guid, wanted))
                return st->configuration_table[i].vendor_table;
    }
    return 0;
}
static EFI_STATUS allocate_pages(void *bs, UINT64 address, UINTN pages) {
    return ((ALLOCATE_PAGES)bs_fn(bs, 2))(ALLOCATE_ADDRESS, LOADER_DATA, pages, &address);
}

/* Small subset of the UEFI file protocol, accessed by its specification-defined slots. */
static EFI_STATUS file_read(void *file, UINTN *size, void *buffer) {
    typedef EFI_STATUS(EFIAPI *READ_FILE)(void *, UINTN *, void *);
    return ((READ_FILE)((void **)file)[4])(file, size, buffer);
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE image, EFI_SYSTEM_TABLE_PREFIX *st) {
    if (!st || !st->boot_services) return 1;
    void *bs = st->boot_services;
    debug_write("ZX Fusion: UEFI loader started\r\n");

    /* Resolve the ESP associated with this loader and select a kernel layout. */
    void *loaded = 0, *fs = 0, *root = 0, *file = 0;
    HANDLE_PROTOCOL handle_protocol = (HANDLE_PROTOCOL)bs_fn(bs, 16);
    if (EFI_ERROR(handle_protocol(image, &loaded_image_guid, &loaded)) || !loaded) goto fail;
    EFI_HANDLE device = *(EFI_HANDLE *)((UINT8 *)loaded + 24);
    if (EFI_ERROR(handle_protocol(device, &filesystem_guid, &fs)) || !fs) goto fail;
    typedef EFI_STATUS(EFIAPI *OPEN_VOLUME)(void *, void **);
    if (EFI_ERROR(((OPEN_VOLUME)((void **)fs)[1])(fs, &root))) goto fail;
    typedef EFI_STATUS(EFIAPI *OPEN_FILE)(void *, void **, const CHAR16 *, UINT64, UINT64);
    /* KERNEL31 would overlap the fixed scheduler stack; the image builder
       ships variants 0..30. */
    UINTN variant = (UINTN)(random_u32() % 31u);
    UINT64 kernel_base = 0x200000ULL + (UINT64)variant * 0x10000ULL;
    CHAR16 kernel_name[24];
    kernel_file_name(variant, kernel_name);
    if (EFI_ERROR(((OPEN_FILE)((void **)root)[1])(root, &file, kernel_name, 1, 0))) goto fail;

    /* Reserve 6 MiB: all prelinked layouts and the fixed boot/TSS stacks
       must fit below the 8 MiB user-image window. */
    if (EFI_ERROR(allocate_pages(bs, 0x200000, 1536))) {
        debug_write("ZX Fusion: cannot reserve kernel/page-table region\r\n");
        goto fail;
    }
    debug_write("ZX Fusion: kernel KASLR base=0x");
    debug_hex(kernel_base);
    debug_write("\r\n");

    void *file_buffer = 0;
    /* The generated Unicode LFN table is part of the kernel image. Keep the
     * loader limit above the current image size while remaining well inside
     * the reserved kernel region. */
    const UINTN max_kernel_size = 2 * 1024 * 1024;
    if (EFI_ERROR(((ALLOCATE_POOL)bs_fn(bs, 5))(2, max_kernel_size, &file_buffer))) goto fail;
    UINTN kernel_size = max_kernel_size;
    if (EFI_ERROR(file_read(file, &kernel_size, file_buffer)) || kernel_size == 0 || kernel_size > max_kernel_size) goto fail;

    UINT8 *kernel_dst = (UINT8 *)kernel_base;
    const UINT8 *kernel_src = (const UINT8 *)file_buffer;
    for (UINTN i = 0; i < kernel_size; ++i) kernel_dst[i] = kernel_src[i];

    zx_boot_info info = {0};
    info.acpi_rsdp = (UINT64)find_acpi_rsdp(st);
    GOP *gop = 0;
    LOCATE_PROTOCOL locate = (LOCATE_PROTOCOL)bs_fn(bs, 37);
    if (locate && !EFI_ERROR(locate(&gop_guid, 0, (void **)&gop)) && gop && gop->mode && gop->mode->info) {
        info.framebuffer = gop->mode->framebuffer_base;
        info.framebuffer_size = gop->mode->framebuffer_size;
        info.width = gop->mode->info->horizontal_resolution;
        info.height = gop->mode->info->vertical_resolution;
        info.pixels_per_scanline = gop->mode->info->pixels_per_scan_line;
        info.pixel_format = gop->mode->info->pixel_format;
    }

    /* Allocate the map buffer before the final map read; no more allocations after it. */
    void *map = 0;
    const UINTN map_capacity = 128 * 1024;
    if (EFI_ERROR(((ALLOCATE_POOL)bs_fn(bs, 5))(2, map_capacity, &map))) goto fail;
    UINTN map_size = map_capacity, map_key = 0, descriptor_size = 0;
    UINT32 descriptor_version = 0;
    GET_MEMORY_MAP get_map = (GET_MEMORY_MAP)bs_fn(bs, 4);
    EFI_STATUS status = get_map(&map_size, map, &map_key, &descriptor_size, &descriptor_version);
    if (EFI_ERROR(status)) goto fail;
    info.memory_map = (UINT64)map;
    info.memory_map_size = map_size;
    info.descriptor_size = descriptor_size;
    info.descriptor_version = descriptor_version;
    status = ((EXIT_BOOT_SERVICES)bs_fn(bs, 26))(image, map_key);
    if (EFI_ERROR(status)) {
        /* A changed map key is rare here; retry with a fresh map and no intervening allocation. */
        map_size = map_capacity;
        status = get_map(&map_size, map, &map_key, &descriptor_size, &descriptor_version);
        if (EFI_ERROR(status)) goto fail;
        info.memory_map_size = map_size;
        info.descriptor_size = descriptor_size;
        info.descriptor_version = descriptor_version;
        status = ((EXIT_BOOT_SERVICES)bs_fn(bs, 26))(image, map_key);
        if (EFI_ERROR(status)) goto fail;
    }

    debug_write("ZX Fusion: ExitBootServices complete; jumping to kernel\r\n");
    typedef void(__attribute__((sysv_abi)) *KERNEL_ENTRY)(zx_boot_info *);
    ((KERNEL_ENTRY)kernel_base)(&info);
    for (;;) __asm__ __volatile__("hlt");

fail:
    debug_write("ZX Fusion: UEFI loader failed to load/enter kernel\r\n");
    if (st->con_out) {
        const CHAR16 msg[] = {'Z','X',' ','F','u','s','i','o','n',' ','l','o','a','d','e','r',' ','f','a','i','l','e','d','\r','\n',0};
        ((TEXT_OUT)((void **)st->con_out)[1])(st->con_out, msg);
    }
    return 1;
}
