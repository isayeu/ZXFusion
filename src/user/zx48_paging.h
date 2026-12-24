#ifndef ZX48_PAGING_H
#define ZX48_PAGING_H

/* +2A/+3 memory paging. Port 0x7FFD keeps the 128K layout, while port
 * 0x1FFD selects special all-RAM maps and the high ROM bank bit. */
static inline unsigned int zx48_plus3_rom_bank(unsigned int port7ffd,
                                                unsigned int port1ffd) {
    return ((port1ffd >> 1) & 2u) | ((port7ffd >> 4) & 1u);
}

static inline int zx48_plus3_special_paging(unsigned int port1ffd) {
    return (port1ffd & 1u) != 0;
}

static inline unsigned int zx48_plus3_special_bank(unsigned int port1ffd,
                                                    unsigned int slot) {
    static const unsigned char map[4][4] = {
        {0, 1, 2, 3},
        {4, 5, 6, 7},
        {4, 5, 6, 3},
        {4, 7, 6, 3}
    };
    return map[(port1ffd >> 1) & 3u][slot & 3u];
}

/* The Amstrad gate array contends high RAM banks 4-7 in any slot. On the
 * normal map that is bank 5 at 0x4000 and the paged top bank; 0x8000 holds
 * bank 2 and is uncontended. Special modes can place high banks at any slot. */
static inline int zx48_plus3_address_contended(unsigned int port7ffd,
                                                unsigned int port1ffd,
                                                unsigned int address) {
    if (zx48_plus3_special_paging(port1ffd))
        return zx48_plus3_special_bank(port1ffd, address >> 14) >= 4u;
    if (address < 0x4000u) return 0;
    if (address < 0x8000u) return 1;
    if (address < 0xc000u) return 0;
    return (port7ffd & 7u) >= 4u;
}

static inline int zx48_plus3_1ffd_port(unsigned int port) {
    return (port & 0x8002u) == 0 && (port & 0x7000u) == 0x1000u;
}

static inline int zx48_plus3_7ffd_port(unsigned int port) {
    return (port & 0x8002u) == 0 && (port & 0x4000u) != 0;
}

/* The +3 gate array decodes its uPD765A floppy controller at 0x2FFD (main
 * status) and 0x3FFD (data/command). A12 selects the register and A1 is clear;
 * the other low address bits are mirrors. */
static inline int zx48_plus3_fdc_port(unsigned int port) {
    unsigned int decoded = port & 0xf002u;
    return decoded == 0x2000u || decoded == 0x3000u;
}

/* The +2A/+3 gate array exposes the retained video bus value only on the
 * low-page mirror ports where A15..A12=0, A1=0 and A0=1. */
static inline int zx48_plus3_bus_port(unsigned int port) {
    return (port & 0xf003u) == 1u;
}

#endif
