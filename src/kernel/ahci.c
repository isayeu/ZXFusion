#include "ahci.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define PCI_CONFIG_ADDRESS 0x0cf8
#define PCI_CONFIG_DATA 0x0cfc
#define AHCI_CLASS 0x010601u
#define HBA_PORTS 32

typedef struct __attribute__((packed)) {
    u16 flags, prdt_length;
    u32 transferred, table_base_low, table_base_high;
    u32 reserved[4];
} command_header;

typedef struct __attribute__((packed, aligned(256))) {
    u8 bytes[256];
} received_fis;

typedef struct __attribute__((packed)) {
    u32 data_base_low, data_base_high, reserved2, byte_count;
} prdt_entry;

typedef struct __attribute__((packed, aligned(128))) {
    u8 command_fis[64];
    u8 atapi_command[16];
    u8 reserved[48];
    prdt_entry prdt;
} command_table;

static command_header command_list[32] __attribute__((aligned(1024)));
static received_fis fis_area __attribute__((aligned(256)));
static command_table command __attribute__((aligned(128)));
static u8 sector_buffer[512] __attribute__((aligned(4096)));
static volatile u8 *abar;
static volatile u8 *disk_port;
static volatile u8 *disk_ports[HBA_PORTS];
static unsigned int disks_found;
static unsigned int ahci_irq_number = 0xffu;
static void debug_write(const char *text) {
    while (*text) { u8 c = (u8)*text++; __asm__ __volatile__("outb %0, $0xe9" : : "a"(c)); }
}
static void debug_hex(u32 value) {
    static const char digits[] = "0123456789ABCDEF";
    for (int shift = 28; shift >= 0; shift -= 4) {
        u8 c = (u8)digits[(value >> shift) & 15];
        __asm__ __volatile__("outb %0, $0xe9" : : "a"(c));
    }
}

static void outl(u16 port, u32 value) {
    __asm__ __volatile__("outl %0, %1" : : "a"(value), "Nd"(port));
}
static u32 inl(u16 port) {
    u32 value;
    __asm__ __volatile__("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}
static u32 pci_read(u8 bus, u8 device, u8 function, u8 offset) {
    u32 address = 0x80000000u | ((u32)bus << 16) | ((u32)device << 11) |
                  ((u32)function << 8) | (offset & 0xfcu);
    outl(PCI_CONFIG_ADDRESS, address);
    return inl(PCI_CONFIG_DATA);
}
static void pci_write(u8 bus, u8 device, u8 function, u8 offset, u32 value) {
    u32 address = 0x80000000u | ((u32)bus << 16) | ((u32)device << 11) |
                  ((u32)function << 8) | (offset & 0xfcu);
    outl(PCI_CONFIG_ADDRESS, address);
    outl(PCI_CONFIG_DATA, value);
}
static u32 mmio_read(volatile u8 *base, u32 offset) {
    return *(volatile u32 *)(base + offset);
}
static void mmio_write(volatile u8 *base, u32 offset, u32 value) {
    *(volatile u32 *)(base + offset) = value;
}
static int wait_clear(volatile u8 *port, u32 offset, u32 mask) {
    for (u32 i = 0; i < 100000; ++i)
        if ((mmio_read(port, offset) & mask) == 0) return 1;
    return 0;
}

int ahci_init(void) {
    disks_found = 0;
    disk_port = 0;
    ahci_irq_number = 0xffu;
    u8 found_bus = 0, found_device = 0, found_function = 0;
    int found = 0;
    /* Initial platform support: devices on the root PCI bus (Q35/i440FX). */
    for (u32 dev = 0; dev < 32 && !found; ++dev)
            for (u32 fn = 0; fn < 8; ++fn) {
                u32 id = pci_read(0, (u8)dev, (u8)fn, 0);
                if ((id & 0xffffu) == 0xffffu) {
                    if (fn == 0) break;
                    continue;
                }
                if ((pci_read(0, (u8)dev, (u8)fn, 8) >> 8) == AHCI_CLASS) {
                    found_bus = 0; found_device = (u8)dev;
                    found_function = (u8)fn; found = 1; break;
                }
                if (fn == 0 && !(pci_read(0, (u8)dev, 0, 0x0c) & 0x00800000u)) break;
            }
    if (!found) return 0;

    u32 command_reg = pci_read(found_bus, found_device, found_function, 4);
    pci_write(found_bus, found_device, found_function, 4,
              (command_reg | 0x00000006u) & ~(1u << 10));
    u32 irq_line = pci_read(found_bus, found_device, found_function, 0x3c);
    if ((irq_line & 0xffu) < 16u) ahci_irq_number = irq_line & 0xffu;
    debug_write("ZX Fusion: AHCI IRQ line=0x");
    debug_hex(ahci_irq_number);
    debug_write("\r\n");
    u32 bar = pci_read(found_bus, found_device, found_function, 0x24);
    zx_u64 address = (zx_u64)(bar & ~0x0fu);
    if ((bar & 1u) || address == 0 || address == 0xfffffff0u) return 0;
    abar = (volatile u8 *)address;
    u32 cap2 = mmio_read(abar, 0x24);
    if (cap2 & 1u) {
        u32 bohc = mmio_read(abar, 0x28);
        mmio_write(abar, 0x28, bohc | 2u);
        for (u32 wait = 0; wait < 100000; ++wait)
            if ((mmio_read(abar, 0x28) & 0x11u) == 0) break;
    }
    u32 ghc = mmio_read(abar, 4);
    mmio_write(abar, 4, ghc | 0x80000002u);
    mmio_write(abar, 8, 0xffffffffu);
    u32 implemented = mmio_read(abar, 0x0c);
    for (u32 i = 0; i < HBA_PORTS; ++i) {
        if ((implemented & (1u << i)) == 0) continue;
        volatile u8 *port = abar + 0x100 + i * 0x80;
        u32 status = mmio_read(port, 0x28);
        if ((status & 0x0fu) != 3 || ((status >> 8) & 0x0fu) != 1 ||
            mmio_read(port, 0x24) != 0x00000101u) continue;
        u32 control = mmio_read(port, 0x18);
        mmio_write(port, 0x18, control & ~0x00000011u);
        if (!wait_clear(port, 0x18, (1u << 15) | (1u << 14))) continue;
        mmio_write(port, 0x00, (u32)(zx_u64)command_list);
        mmio_write(port, 0x04, (u32)((zx_u64)command_list >> 32));
        mmio_write(port, 0x08, (u32)(zx_u64)&fis_area);
        mmio_write(port, 0x0c, (u32)((zx_u64)&fis_area >> 32));
        mmio_write(port, 0x10, 0xffffffffu);
        mmio_write(port, 0x30, 0xffffffffu);
        mmio_write(port, 0x18, mmio_read(port, 0x18) | (1u << 4));
        for (u32 wait = 0; wait < 100000; ++wait)
            if (mmio_read(port, 0x18) & (1u << 14)) break;
        mmio_write(port, 0x18, mmio_read(port, 0x18) | 1u);
        mmio_write(port, 0x10, 0xffffffffu);
        mmio_write(port, 0x14, mmio_read(port, 0x14) | 1u);
        int command_engine_started = 0;
        for (u32 wait = 0; wait < 100000; ++wait) {
            if (mmio_read(port, 0x18) & (1u << 15)) { command_engine_started = 1; break; }
        }
        if (!command_engine_started) continue;
        if (disks_found < HBA_PORTS) disk_ports[disks_found++] = port;
    }
    if (disks_found != 0) disk_port = disk_ports[0];
    return disks_found != 0;
}

unsigned int ahci_disk_count(void) { return disks_found; }

unsigned int ahci_irq_line(void) { return ahci_irq_number; }

void ahci_irq(void) {
    if (!abar) return;
    u32 global = mmio_read(abar, 0x08);
    if (!global) return;
    for (u32 i = 0; i < HBA_PORTS; ++i) {
        if (!(global & (1u << i))) continue;
        volatile u8 *port = abar + 0x100 + i * 0x80;
        u32 status = mmio_read(port, 0x10);
        if (status) mmio_write(port, 0x10, status);
    }
    mmio_write(abar, 0x08, global);
}

int ahci_read_sector_on(unsigned int disk, zx_u64 lba, void *buffer) {
    if (disk >= disks_found) return 0;
    disk_port = disk_ports[disk];
    return ahci_read_sector(lba, buffer);
}

int ahci_read_sector(zx_u64 lba, void *buffer) {
    if (disk_port == 0 || buffer == 0 || lba >= (1ULL << 48)) return 0;
    for (u32 i = 0; i < 100000; ++i) {
        u32 task = mmio_read(disk_port, 0x20);
        if ((task & ((1u << 7) | (1u << 3))) == 0) break;
        if (i == 99999) { debug_write("AHCI: device busy\r\n"); return 0; }
    }
    command_header *header = &command_list[0];
    header->flags = 5;
    header->prdt_length = 1;
    header->transferred = 0;
    header->table_base_low = (u32)(zx_u64)&command;
    header->table_base_high = (u32)((zx_u64)&command >> 32);
    for (u32 i = 0; i < sizeof(command); ++i) ((u8 *)&command)[i] = 0;
    command.command_fis[0] = 0x27;
    command.command_fis[1] = 0x80;
    command.command_fis[2] = 0x25; /* READ DMA EXT */
    command.command_fis[4] = (u8)lba;
    command.command_fis[5] = (u8)(lba >> 8);
    command.command_fis[6] = (u8)(lba >> 16);
    command.command_fis[7] = 0x40;
    command.command_fis[8] = (u8)(lba >> 24);
    command.command_fis[9] = (u8)(lba >> 32);
    command.command_fis[10] = (u8)(lba >> 40);
    command.command_fis[12] = 1;
    command.prdt.data_base_low = (u32)(zx_u64)sector_buffer;
    command.prdt.data_base_high = (u32)((zx_u64)sector_buffer >> 32);
    command.prdt.byte_count = 511 | (1u << 31);
    __asm__ __volatile__("" : : : "memory");
    mmio_write(disk_port, 0x10, 0xffffffffu);
    mmio_write(disk_port, 0x38, 1);
    /* Most virtual-disk commands complete quickly. Poll briefly before
     * sleeping until the 100 Hz timer, which otherwise adds 10 ms/sector. */
    for (u32 spin = 0; spin < 2048 && (mmio_read(disk_port, 0x38) & 1u); ++spin)
        __asm__ __volatile__("pause" : : : "memory");
    for (u32 i = 0; i < 500; ++i) {
        u32 ci = mmio_read(disk_port, 0x38);
        u32 is = mmio_read(disk_port, 0x10);
        if ((is & (1u << 30)) || (mmio_read(disk_port, 0x20) & 1u)) {
            debug_write("AHCI: command error\r\n"); return 0;
        }
        if ((ci & 1u) == 0) {
            const u8 *src = sector_buffer;
            u8 *dst = (u8 *)buffer;
            for (u32 j = 0; j < 512; ++j) dst[j] = src[j];
            return 1;
        }
        __asm__ __volatile__("sti; hlt" : : : "memory");
    }
    debug_write("AHCI: timeout CI="); debug_hex(mmio_read(disk_port, 0x38));
    debug_write(" IS="); debug_hex(mmio_read(disk_port, 0x10));
    debug_write(" CMD="); debug_hex(mmio_read(disk_port, 0x18));
    debug_write(" TFD="); debug_hex(mmio_read(disk_port, 0x20));
    debug_write(" CLB="); debug_hex(mmio_read(disk_port, 0x00));
    debug_write(" CTBA="); debug_hex(header->table_base_low);
    debug_write(" FLAGS="); debug_hex(header->flags);
    debug_write(" PRDT="); debug_hex(header->prdt_length);
    debug_write("\r\n");
    return 0;
}

int ahci_write_sector(zx_u64 lba, const void *buffer) {
    if (disk_port == 0 || buffer == 0 || lba >= (1ULL << 48)) return 0;
    for (u32 i = 0; i < 100000; ++i) {
        u32 task = mmio_read(disk_port, 0x20);
        if ((task & ((1u << 7) | (1u << 3))) == 0) break;
        if (i == 99999) { debug_write("AHCI: device busy before write\r\n"); return 0; }
    }
    const u8 *src = (const u8 *)buffer;
    for (u32 i = 0; i < 512; ++i) sector_buffer[i] = src[i];

    command_header *header = &command_list[0];
    header->flags = 5 | (1u << 6); /* five FIS dwords, host-to-device */
    header->prdt_length = 1;
    header->transferred = 0;
    header->table_base_low = (u32)(zx_u64)&command;
    header->table_base_high = (u32)((zx_u64)&command >> 32);
    for (u32 i = 0; i < sizeof(command); ++i) ((u8 *)&command)[i] = 0;
    command.command_fis[0] = 0x27;
    command.command_fis[1] = 0x80;
    command.command_fis[2] = 0x35; /* WRITE DMA EXT */
    command.command_fis[4] = (u8)lba;
    command.command_fis[5] = (u8)(lba >> 8);
    command.command_fis[6] = (u8)(lba >> 16);
    command.command_fis[7] = 0x40;
    command.command_fis[8] = (u8)(lba >> 24);
    command.command_fis[9] = (u8)(lba >> 32);
    command.command_fis[10] = (u8)(lba >> 40);
    command.command_fis[12] = 1;
    command.prdt.data_base_low = (u32)(zx_u64)sector_buffer;
    command.prdt.data_base_high = (u32)((zx_u64)sector_buffer >> 32);
    command.prdt.byte_count = 511 | (1u << 31);
    __asm__ __volatile__("" : : : "memory");
    mmio_write(disk_port, 0x10, 0xffffffffu);
    mmio_write(disk_port, 0x38, 1);
    /* Most virtual-disk commands complete quickly. Poll briefly before
     * sleeping until the 100 Hz timer, which otherwise adds 10 ms/sector. */
    for (u32 spin = 0; spin < 2048 && (mmio_read(disk_port, 0x38) & 1u); ++spin)
        __asm__ __volatile__("pause" : : : "memory");
    for (u32 i = 0; i < 500; ++i) {
        u32 ci = mmio_read(disk_port, 0x38);
        u32 is = mmio_read(disk_port, 0x10);
        if ((is & (1u << 30)) || (mmio_read(disk_port, 0x20) & 1u)) {
            debug_write("AHCI: write command error\r\n"); return 0;
        }
        if ((ci & 1u) == 0) return 1;
        __asm__ __volatile__("sti; hlt" : : : "memory");
    }
    debug_write("AHCI: write timeout\r\n");
    return 0;
}

int ahci_write_sector_on(unsigned int disk, zx_u64 lba, const void *buffer) {
    if (disk >= disks_found) return 0;
    disk_port = disk_ports[disk];
    return ahci_write_sector(lba, buffer);
}

int ahci_flush_cache(void) {
    if (disk_port == 0) return 0;
    for (u32 i = 0; i < 100000; ++i) {
        u32 task = mmio_read(disk_port, 0x20);
        if ((task & ((1u << 7) | (1u << 3))) == 0) break;
        if (i == 99999) { debug_write("AHCI: device busy before flush\r\n"); return 0; }
    }
    command_header *header = &command_list[0];
    header->flags = 5;
    header->prdt_length = 0;
    header->transferred = 0;
    header->table_base_low = (u32)(zx_u64)&command;
    header->table_base_high = (u32)((zx_u64)&command >> 32);
    for (u32 i = 0; i < sizeof(command); ++i) ((u8 *)&command)[i] = 0;
    command.command_fis[0] = 0x27;
    command.command_fis[1] = 0x80;
    command.command_fis[2] = 0xea; /* FLUSH CACHE EXT */
    __asm__ __volatile__("" : : : "memory");
    mmio_write(disk_port, 0x10, 0xffffffffu);
    mmio_write(disk_port, 0x38, 1);
    /* Most virtual-disk commands complete quickly. Poll briefly before
     * sleeping until the 100 Hz timer, which otherwise adds 10 ms/sector. */
    for (u32 spin = 0; spin < 2048 && (mmio_read(disk_port, 0x38) & 1u); ++spin)
        __asm__ __volatile__("pause" : : : "memory");
    for (u32 i = 0; i < 500; ++i) {
        u32 ci = mmio_read(disk_port, 0x38);
        u32 is = mmio_read(disk_port, 0x10);
        if ((is & (1u << 30)) || (mmio_read(disk_port, 0x20) & 1u)) {
            debug_write("AHCI: flush command error\r\n"); return 0;
        }
        if ((ci & 1u) == 0) return 1;
        __asm__ __volatile__("sti; hlt" : : : "memory");
    }
    debug_write("AHCI: flush timeout\r\n");
    return 0;
}
