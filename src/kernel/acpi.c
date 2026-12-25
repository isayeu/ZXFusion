#include "acpi.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

#define ACPI_FADT_DSDT 40u
#define ACPI_FADT_PM1A_CONTROL 64u
#define ACPI_FADT_PM1B_CONTROL 68u
#define ACPI_FADT_FLAGS 112u
#define ACPI_FADT_RESET_REGISTER 116u
#define ACPI_FADT_RESET_VALUE 128u
#define ACPI_FADT_XDSDT 140u
#define ACPI_TABLE_HEADER_SIZE 36u
#define ACPI_FADT_RESET_SUPPORTED (1u << 10)

static int acpi_ready;
static u16 acpi_pm1a_control;
static u16 acpi_pm1b_control;
static u8 acpi_slp_typa;
static u8 acpi_slp_typb;
static u8 acpi_s5_ready;
static u64 acpi_hpet_address;
static u8 acpi_reset_space;
static u8 acpi_reset_width;
static u8 acpi_reset_value;
static u64 acpi_reset_address;

static void debug_write(const char *text) {
    while (*text) __asm__ __volatile__("outb %0, $0xe9" : : "a"(*text++));
}

static u16 read_le16(const u8 *p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

static u32 read_le32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) |
           ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static u64 read_le64(const u8 *p) {
    return (u64)read_le32(p) | ((u64)read_le32(p + 4) << 32);
}

static int signature_is(const u8 *p, const char *signature) {
    for (u32 i = 0; i < 4; ++i)
        if (p[i] != (u8)signature[i]) return 0;
    return 1;
}

static int checksum_ok(const u8 *data, u32 length) {
    u8 sum = 0;
    for (u32 i = 0; i < length; ++i) sum = (u8)(sum + data[i]);
    return sum == 0;
}

static int rsdp_signature_is(const u8 *rsdp) {
    static const char signature[8] = {'R','S','D',' ','P','T','R',' '};
    for (u32 i = 0; i < 8; ++i)
        if (rsdp[i] != (u8)signature[i]) return 0;
    return 1;
}

static int rsdp_valid(const u8 *rsdp) {
    if (!rsdp_signature_is(rsdp) || !checksum_ok(rsdp, 20)) return 0;
    if (rsdp[15] >= 2) {
        u32 length = read_le32(rsdp + 20);
        if (length < 36 || length > 4096 || !checksum_ok(rsdp, length))
            return 0;
    }
    return 1;
}

static u64 find_rsdp(u64 hint) {
    if (hint && rsdp_valid((const u8 *)(u64)hint)) return hint;
    for (u64 address = 0xe0000; address < 0x100000; address += 16) {
        const u8 *candidate = (const u8 *)(u64)address;
        if (rsdp_signature_is(candidate) && checksum_ok(candidate, 20))
            return address;
    }
    return 0;
}

static const u8 *root_table;
static u32 root_length;
static u32 root_entry_size;
static u32 root_count;

static int select_root_table(const u8 *rsdp) {
    u32 rsdt_address = read_le32(rsdp + 16);
    u64 xsdt_address = 0;
    if (rsdp[15] >= 2) xsdt_address = read_le64(rsdp + 24);
    root_table = 0;
    root_length = root_entry_size = root_count = 0;
    if (xsdt_address) {
        const u8 *table = (const u8 *)(u64)xsdt_address;
        u32 length = read_le32(table + 4);
        if (signature_is(table, "XSDT") && length >= ACPI_TABLE_HEADER_SIZE &&
            checksum_ok(table, length)) {
            root_table = table;
            root_length = length;
            root_entry_size = 8;
        }
    }
    if (!root_table && rsdt_address) {
        const u8 *table = (const u8 *)(u64)rsdt_address;
        u32 length = read_le32(table + 4);
        if (signature_is(table, "RSDT") && length >= ACPI_TABLE_HEADER_SIZE &&
            checksum_ok(table, length)) {
            root_table = table;
            root_length = length;
            root_entry_size = 4;
        }
    }
    if (!root_table) return 0;
    root_count = (root_length - ACPI_TABLE_HEADER_SIZE) / root_entry_size;
    return 1;
}

static int aml_integer(const u8 *data, u32 length, u32 *offset, u64 *value) {
    if (*offset >= length) return 0;
    u8 op = data[*offset];
    if (op == 0x00) { *value = 0; ++*offset; return 1; }
    if (op == 0x01) { *value = 1; ++*offset; return 1; }
    if (op == 0xff) { *value = 0xffffffffULL; ++*offset; return 1; }
    if (op == 0x0a) {
        if (*offset + 1 >= length) return 0;
        *value = data[*offset + 1];
        *offset += 2;
        return 1;
    }
    if (op == 0x0b) {
        if (*offset + 2 >= length) return 0;
        *value = read_le16(data + *offset + 1);
        *offset += 3;
        return 1;
    }
    if (op == 0x0c) {
        if (*offset + 4 >= length) return 0;
        *value = read_le32(data + *offset + 1);
        *offset += 5;
        return 1;
    }
    if (op == 0x0e) {
        if (*offset + 8 >= length) return 0;
        *value = read_le64(data + *offset + 1);
        *offset += 9;
        return 1;
    }
    return 0;
}

static int find_s5(const u8 *data, u32 length, u8 *typa, u8 *typb) {
    if (length < 8) return 0;
    static const u8 name[5] = {0x08, '_', 'S', '5', '_'};
    for (u32 i = 0; i + 6 < length; ++i) {
        for (u32 j = 0; j < sizeof(name); ++j)
            if (data[i + j] != name[j]) goto next;
        {
            u32 package = i + sizeof(name);
            if (data[package] != 0x12) goto next;
            u32 first = data[package + 1];
            u32 length_bytes = 1 + (first >> 6);
            u32 count_offset = package + 1 + length_bytes;
            if (count_offset >= length) goto next;
            u32 count = data[count_offset];
            if (count < 2) goto next;
            u32 offset = count_offset + 1;
            u64 value_a = 0, value_b = 0;
            if (!aml_integer(data, length, &offset, &value_a) ||
                !aml_integer(data, length, &offset, &value_b))
                goto next;
            *typa = (u8)(value_a & 7u);
            *typb = (u8)(value_b & 7u);
            return 1;
        }
next:
        ;
    }
    return 0;
}

static int scan_tables_for_s5(void) {
    for (u32 i = 0; i < root_count; ++i) {
        const u8 *entry = root_table + ACPI_TABLE_HEADER_SIZE +
                          i * root_entry_size;
        u64 address = root_entry_size == 8 ? read_le64(entry) : read_le32(entry);
        if (!address) continue;
        const u8 *table = (const u8 *)(u64)address;
        u32 length = read_le32(table + 4);
        if (!signature_is(table, "DSDT") && !signature_is(table, "SSDT")) continue;
        if (length < ACPI_TABLE_HEADER_SIZE || !checksum_ok(table, length)) continue;
        if (find_s5(table, length, &acpi_slp_typa, &acpi_slp_typb)) {
            acpi_s5_ready = 1;
            return 1;
        }
    }
    return 0;
}

static void read_fadt(const u8 *fadt) {
    u32 length = read_le32(fadt + 4);
    if (length < 72) {
        debug_write("ZX Fusion: ACPI FADT too short\r\n");
        return;
    }
    u32 pm1a = read_le32(fadt + ACPI_FADT_PM1A_CONTROL);
    u32 pm1b = read_le32(fadt + ACPI_FADT_PM1B_CONTROL);
    if (pm1a <= 0xffffu) acpi_pm1a_control = (u16)pm1a;
    if (pm1b <= 0xffffu) acpi_pm1b_control = (u16)pm1b;
    if (length >= 116) {
        u32 flags = read_le32(fadt + ACPI_FADT_FLAGS);
        if (length >= 129 && (flags & ACPI_FADT_RESET_SUPPORTED)) {
            u8 width = fadt[ACPI_FADT_RESET_REGISTER + 1];
            u8 space = fadt[ACPI_FADT_RESET_REGISTER];
            u64 address = read_le64(fadt + ACPI_FADT_RESET_REGISTER + 4);
            u8 value = fadt[ACPI_FADT_RESET_VALUE];
            if (address && value && width <= 32 &&
                (space == 0 || space == 1)) {
                acpi_reset_space = space;
                acpi_reset_width = width;
                acpi_reset_address = address;
                acpi_reset_value = value;
            }
        }
    }
    u64 dsdt_address = 0;
    if (length >= 148) dsdt_address = read_le64(fadt + ACPI_FADT_XDSDT);
    if (!dsdt_address) dsdt_address = read_le32(fadt + ACPI_FADT_DSDT);
    if (dsdt_address) {
        const u8 *dsdt = (const u8 *)(u64)dsdt_address;
        u32 dsdt_length = read_le32(dsdt + 4);
        if (signature_is(dsdt, "DSDT") && dsdt_length >= ACPI_TABLE_HEADER_SIZE &&
            checksum_ok(dsdt, dsdt_length) &&
            find_s5(dsdt, dsdt_length, &acpi_slp_typa, &acpi_slp_typb))
            acpi_s5_ready = 1;
    }
    if (!acpi_s5_ready) (void)scan_tables_for_s5();
}

static int read_hpet_table(void) {
    for (u32 i = 0; i < root_count; ++i) {
        const u8 *entry = root_table + ACPI_TABLE_HEADER_SIZE +
                          i * root_entry_size;
        u64 address = root_entry_size == 8 ? read_le64(entry) : read_le32(entry);
        if (!address) continue;
        const u8 *table = (const u8 *)(u64)address;
        u32 length = read_le32(table + 4);
        if (!signature_is(table, "HPET") || length < 56 ||
            !checksum_ok(table, length)) continue;
        if (table[40] != 0) continue; /* SystemMemory address space */
        u64 base = read_le64(table + 44);
        if (!base) continue;
        acpi_hpet_address = base;
        return 1;
    }
    return 0;
}

static const u8 *find_fadt(void) {
    for (u32 i = 0; i < root_count; ++i) {
        const u8 *entry = root_table + ACPI_TABLE_HEADER_SIZE +
                          i * root_entry_size;
        u64 address = root_entry_size == 8 ? read_le64(entry) : read_le32(entry);
        if (!address) continue;
        const u8 *table = (const u8 *)(u64)address;
        u32 length = read_le32(table + 4);
        if (signature_is(table, "FACP") && length >= ACPI_TABLE_HEADER_SIZE &&
            checksum_ok(table, length))
            return table;
    }
    return 0;
}

static void outb(u16 port, u8 value) {
    __asm__ __volatile__("outb %0, %1" : : "a"(value), "Nd"(port));
}

static void outw(u16 port, u16 value) {
    __asm__ __volatile__("outw %0, %1" : : "a"(value), "Nd"(port));
}

static u8 inb(u16 port) {
    u8 value;
    __asm__ __volatile__("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void outl(u16 port, u32 value) {
    __asm__ __volatile__("outl %0, %1" : : "a"(value), "Nd"(port));
}

static void spin_after_power_action(void) {
    for (volatile u32 i = 0; i < 20000000u; ++i)
        __asm__ __volatile__("pause");
}

int acpi_init(unsigned long long rsdp_address) {
    acpi_ready = 0;
    acpi_pm1a_control = acpi_pm1b_control = 0;
    acpi_slp_typa = acpi_slp_typb = 0;
    acpi_s5_ready = 0;
    acpi_hpet_address = 0;
    acpi_reset_space = acpi_reset_width = acpi_reset_value = 0;
    acpi_reset_address = 0;
    root_table = 0;
    root_length = root_entry_size = root_count = 0;

    u64 address = find_rsdp(rsdp_address);
    if (!address) {
        debug_write("ZX Fusion: ACPI RSDP not found\r\n");
        return 0;
    }
    const u8 *rsdp = (const u8 *)(u64)address;
    if (!select_root_table(rsdp)) {
        debug_write("ZX Fusion: ACPI RSDT/XSDT unavailable\r\n");
        return 0;
    }
    (void)read_hpet_table();
    const u8 *fadt = find_fadt();
    if (!fadt) {
        debug_write("ZX Fusion: ACPI FADT not found\r\n");
        return 0;
    }
    acpi_ready = 1;
    read_fadt(fadt);
    debug_write("ZX Fusion: ACPI tables found");
    if (acpi_s5_ready && acpi_pm1a_control)
        debug_write("; poweroff ready");
    else
        debug_write("; poweroff unavailable");
    if (acpi_reset_address)
        debug_write("; reset register ready");
    if (acpi_hpet_address)
        debug_write("; HPET ready");
    debug_write("\r\n");
    return 1;
}

int acpi_hpet_base(unsigned long long *base) {
    if (!base || !acpi_hpet_address) return 0;
    *base = acpi_hpet_address;
    return 1;
}

int acpi_poweroff(void) {
    if (!acpi_ready || !acpi_s5_ready || !acpi_pm1a_control) return 0;
    outw(acpi_pm1a_control,
         (u16)(((u16)acpi_slp_typa << 10) | (1u << 13)));
    if (acpi_pm1b_control)
        outw(acpi_pm1b_control,
             (u16)(((u16)acpi_slp_typb << 10) | (1u << 13)));
    spin_after_power_action();
    return 1;
}

int acpi_reboot(void) {
    if (acpi_reset_address && acpi_reset_value) {
        if (acpi_reset_space == 1) {
            u16 port = (u16)acpi_reset_address;
            if (acpi_reset_width <= 8) outb(port, acpi_reset_value);
            else if (acpi_reset_width <= 16) outw(port, acpi_reset_value);
            else outl(port, acpi_reset_value);
        } else if (acpi_reset_space == 0) {
            volatile u8 *memory = (volatile u8 *)(u64)acpi_reset_address;
            if (acpi_reset_width <= 8) *memory = acpi_reset_value;
            else if (acpi_reset_width <= 16)
                *(volatile u16 *)memory = acpi_reset_value;
            else *(volatile u32 *)memory = acpi_reset_value;
        }
        spin_after_power_action();
        return 1;
    }
    for (u32 i = 0; i < 1000000u; ++i)
        if ((inb(0x64) & 2u) == 0) break;
    outb(0x64, 0xfe);
    spin_after_power_action();
    return 1;
}
