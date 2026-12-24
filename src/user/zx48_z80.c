#include "zx48_z80.h"

enum { RAM_START = 0x4000, RAM_SIZE = 49152, PAGE_SIZE = 16384 };

static unsigned int word_at(const unsigned char *data, unsigned int offset) {
    return data[offset] | ((unsigned int)data[offset + 1] << 8);
}

/* ED ED count value is the only escape; a lone ED remains literal. */
static int expand(const unsigned char *src, unsigned int src_size,
                  unsigned char *dst, unsigned int dst_size,
                  unsigned int *consumed) {
    unsigned int in = 0, out = 0;
    while (out < dst_size) {
        if (in >= src_size) return 0;
        if (src[in] == 0xed && in + 1 < src_size && src[in + 1] == 0xed) {
            if (src_size - in < 4) return 0;
            unsigned int count = src[in + 2];
            if (!count || count > dst_size - out) return 0;
            unsigned char value = src[in + 3];
            in += 4;
            while (count--) dst[out++] = value;
        } else {
            dst[out++] = src[in++];
        }
    }
    *consumed = in;
    return 1;
}

static void set_flags(z80 *cpu, unsigned char f) {
    cpu->sf = (f & 0x80u) != 0;
    cpu->zf = (f & 0x40u) != 0;
    cpu->yf = (f & 0x20u) != 0;
    cpu->hf = (f & 0x10u) != 0;
    cpu->xf = (f & 0x08u) != 0;
    cpu->pf = (f & 0x04u) != 0;
    cpu->nf = (f & 0x02u) != 0;
    cpu->cf = (f & 0x01u) != 0;
}

static int load_pages(const unsigned char *file, unsigned int size,
                      unsigned int offset, unsigned char *memory) {
    unsigned int seen = 0;
    while (offset < size) {
        if (size - offset < 3) return 0;
        unsigned int block_size = word_at(file, offset);
        unsigned int page = file[offset + 2];
        offset += 3;
        unsigned int address, mask;
        if (page == 8) { address = 0x4000; mask = 1; }
        else if (page == 4) { address = 0x8000; mask = 2; }
        else if (page == 5) { address = 0xc000; mask = 4; }
        else return 0;
        if (seen & mask) return 0;
        seen |= mask;
        if (block_size == 0xffffu) {
            if (size - offset < PAGE_SIZE) return 0;
            for (unsigned int i = 0; i < PAGE_SIZE; ++i)
                memory[address + i] = file[offset + i];
            offset += PAGE_SIZE;
        } else {
            unsigned int consumed = 0;
            if (block_size > size - offset ||
                !expand(file + offset, block_size, memory + address,
                        PAGE_SIZE, &consumed) || consumed != block_size)
                return 0;
            offset += block_size;
        }
    }
    return seen == 7;
}

static int load_pages_128(const unsigned char *file, unsigned int size,
                          unsigned int offset, unsigned char banks[8][16384]) {
    unsigned int seen = 0;
    while (offset < size) {
        if (size - offset < 3) return 0;
        unsigned int block_size = word_at(file, offset);
        unsigned int page = file[offset + 2];
        offset += 3;
        if (page < 3 || page > 10 || (seen & (1u << (page - 3)))) return 0;
        unsigned int bank = page - 3;
        seen |= 1u << bank;
        if (block_size == 0xffffu) {
            if (size - offset < PAGE_SIZE) return 0;
            for (unsigned int i = 0; i < PAGE_SIZE; ++i)
                banks[bank][i] = file[offset + i];
            offset += PAGE_SIZE;
        } else {
            unsigned int consumed = 0;
            if (block_size > size - offset ||
                !expand(file + offset, block_size, banks[bank],
                        PAGE_SIZE, &consumed) || consumed != block_size)
                return 0;
            offset += block_size;
        }
    }
    return seen == 0xffu;
}

/* Check the complete header before inspecting model-specific fields. */
static unsigned int extended_header(const unsigned char *file, unsigned int size) {
    if (!file || size < 32 || word_at(file, 6) != 0) return 0;
    unsigned int extra = word_at(file, 30);
    if ((extra != 23 && extra != 54 && extra != 55) || extra > size - 32)
        return 0;
    return extra;
}

static int peripheral_rom_paged(const unsigned char *file, unsigned int extra) {
    return file[36] != 0 ||
        (extra >= 54 && (file[59] != 0 || file[60] != 0));
}

static int fuller_audio(const unsigned char *file) {
    return (file[37] & 0x44u) == 0x44u;
}

int zx48_z80_has_ay(const unsigned char *file, unsigned int size) {
    if (!extended_header(file, size)) return 0;
    return zx48_z80_is_128(file, size) || (file[37] & 4u) != 0;
}

int zx48_z80_is_fuller(const unsigned char *file, unsigned int size) {
    return extended_header(file, size) && fuller_audio(file);
}

int zx48_z80_is_128(const unsigned char *file, unsigned int size) {
    unsigned int extra = extended_header(file, size);
    if (!extra) return 0;
    if (extra == 23) return file[34] == 3 || file[34] == 12;
    if (extra == 54 || extra == 55)
        return file[34] == 4 || file[34] == 12 ||
               file[34] == 7 || file[34] == 8 || file[34] == 13;
    return 0;
}

int zx48_z80_is_plus2(const unsigned char *file, unsigned int size) {
    if (!zx48_z80_is_128(file, size) || zx48_z80_is_plus3(file, size) ||
        size < 38) return 0;
    return file[34] == 12 || (file[37] & 0x80u) != 0;
}

int zx48_z80_is_plus3(const unsigned char *file, unsigned int size) {
    unsigned int extra = extended_header(file, size);
    if (extra != 54 && extra != 55) return 0;
    return file[34] == 7 || file[34] == 8 || file[34] == 13;
}

int zx48_z80_is_16k(const unsigned char *file, unsigned int size) {
    unsigned int extra = extended_header(file, size);
    if (!extra || zx48_z80_is_128(file, size)) return 0;
    return file[34] == 0u && (file[37] & 0x80u) != 0;
}

static void restore_registers(const unsigned char *file, z80 *cpu,
                              unsigned char *border, unsigned int pc) {
    unsigned char flags = file[12] == 0xffu ? 1u : file[12];
    cpu->a = file[0]; set_flags(cpu, file[1]);
    cpu->c = file[2]; cpu->b = file[3];
    cpu->l = file[4]; cpu->h = file[5];
    cpu->sp = (uint16_t)word_at(file, 8);
    cpu->i = file[10];
    cpu->r = (file[11] & 0x7fu) | ((flags & 1u) << 7);
    cpu->e = file[13]; cpu->d = file[14];
    cpu->c_ = file[15]; cpu->b_ = file[16];
    cpu->e_ = file[17]; cpu->d_ = file[18];
    cpu->l_ = file[19]; cpu->h_ = file[20];
    cpu->a_ = file[21]; cpu->f_ = file[22];
    cpu->iy = (uint16_t)word_at(file, 23);
    cpu->ix = (uint16_t)word_at(file, 25);
    cpu->iff1 = file[27] != 0;
    cpu->iff2 = file[28] != 0;
    cpu->interrupt_mode = file[29] & 3u;
    cpu->pc = (uint16_t)pc;
    cpu->halted = 0;
    /* These internal fields are not represented in .Z80. Never inherit
     * a previous machine's interrupt request or EI inhibition interval. */
    cpu->iff_delay = 0;
    cpu->int_pending = 0;
    cpu->nmi_pending = 0;
    cpu->int_data = 0xffu;
    cpu->mem_ptr = 0;
    *border = (flags >> 1) & 7u;
}

int zx48_load_z80(const unsigned char *file, unsigned int size,
                  unsigned char memory[65536], z80 *cpu,
                  unsigned char *border) {
    if (!file || !memory || !cpu || !border || size < 30) return ZX48_Z80_BAD_FILE;
    unsigned int pc = word_at(file, 6);
    unsigned char flags = file[12] == 0xffu ? 1u : file[12];
    if ((file[29] & 3u) == 3u) return ZX48_Z80_BAD_FILE;
    if (pc) {
        if (flags & 0x10u) return ZX48_Z80_UNSUPPORTED_MACHINE;
        if (flags & 0x20u) {
            unsigned int consumed = 0;
            if (!expand(file + 30, size - 30, memory + RAM_START,
                        RAM_SIZE, &consumed)) return ZX48_Z80_BAD_FILE;
            unsigned int tail = size - 30 - consumed;
            if (tail && (tail != 4 || file[30 + consumed] != 0 ||
                         file[31 + consumed] != 0xed ||
                         file[32 + consumed] != 0xed ||
                         file[33 + consumed] != 0)) return ZX48_Z80_BAD_FILE;
        } else {
            if (size != 30 + RAM_SIZE) return ZX48_Z80_BAD_FILE;
            for (unsigned int i = 0; i < RAM_SIZE; ++i)
                memory[RAM_START + i] = file[30 + i];
        }
    } else {
        unsigned int extra = extended_header(file, size);
        if (!extra) return ZX48_Z80_BAD_FILE;
        /* Bit 7 turns the 48K model into 16K; the runtime selects that model
         * separately before resuming the loaded CPU. */
        if (file[34] != 0 || peripheral_rom_paged(file, extra))
            return ZX48_Z80_UNSUPPORTED_MACHINE;
        pc = word_at(file, 32);
        if (!load_pages(file, size, 32 + extra, memory))
            return ZX48_Z80_BAD_FILE;
    }

    restore_registers(file, cpu, border, pc);
    cpu->cyc = zx48_z80_frame_phase(file, size, 0);
    return ZX48_Z80_OK;
}

int zx48_load_z80_128_mode(const unsigned char *file, unsigned int size,
                           unsigned char banks[8][16384], z80 *cpu,
                           unsigned char *border, unsigned char *paging,
                           unsigned char *port1ffd) {
    if (!file || !banks || !cpu || !border || !paging)
        return ZX48_Z80_BAD_FILE;
    if (!port1ffd) return ZX48_Z80_BAD_FILE;
    unsigned int extra = extended_header(file, size);
    if (!extra || (file[29] & 3u) == 3u) return ZX48_Z80_BAD_FILE;
    if (!zx48_z80_is_128(file, size) || peripheral_rom_paged(file, extra) ||
        fuller_audio(file))
        return ZX48_Z80_UNSUPPORTED_MACHINE;
    *port1ffd = 0;
    if (zx48_z80_is_plus3(file, size) && extra == 55)
        *port1ffd = file[86];
    unsigned int pc = word_at(file, 32);
    if (!load_pages_128(file, size, 32 + extra, banks))
        return ZX48_Z80_BAD_FILE;
    *paging = file[35] & 0x3fu;
    restore_registers(file, cpu, border, pc);
    cpu->cyc = zx48_z80_frame_phase(file, size, 1);
    return ZX48_Z80_OK;
}

int zx48_load_z80_128(const unsigned char *file, unsigned int size,
                      unsigned char banks[8][16384], z80 *cpu,
                      unsigned char *border, unsigned char *paging) {
    unsigned char port1ffd;
    return zx48_load_z80_128_mode(file, size, banks, cpu, border, paging,
                                  &port1ffd);
}

unsigned int zx48_z80_frame_phase(const unsigned char *file, unsigned int size,
                                  int mode128) {
    if (!file || size < 86u || word_at(file, 6) != 0) return 0;
    unsigned int extra = word_at(file, 30);
    if ((extra != 54u && extra != 55u) || extra > size - 32u)
        return 0;
    unsigned int quarter = mode128 ? 17727u : 17472u;
    unsigned int low = word_at(file, 55);
    unsigned int high = file[57];
    if (low >= quarter || high > 3u) return 0;
    return (((high + 1u) & 3u) * quarter) + (quarter - 1u - low);
}

static unsigned char flags_byte(const z80 *cpu) {
    return (unsigned char)((cpu->sf << 7) | (cpu->zf << 6) |
        (cpu->yf << 5) | (cpu->hf << 4) | (cpu->xf << 3) |
        (cpu->pf << 2) | (cpu->nf << 1) | cpu->cf);
}

static void put_word(unsigned char *data, unsigned int offset, unsigned int value) {
    data[offset] = (unsigned char)value;
    data[offset + 1] = (unsigned char)(value >> 8);
}

/* Version 2/3 pages use ED ED count value without a v1 end marker.
 * Limit output to one raw page; callers can fall back without extra buffers.
 * A literal ED must consume the following byte literally too, otherwise a
 * following run marker would be mistaken for an escape starting at that ED. */
static unsigned int compress_page(unsigned char *dst, const unsigned char *ram) {
    unsigned int in = 0, out = 0;
    while (in < PAGE_SIZE) {
        unsigned char value = ram[in];
        unsigned int run = 1;
        while (run < 255u && run < PAGE_SIZE - in && ram[in + run] == value)
            ++run;
        if (run >= 5u || (value == 0xedu && run >= 2u)) {
            if (PAGE_SIZE - out < 4u) return 0;
            dst[out++] = 0xed;
            dst[out++] = 0xed;
            dst[out++] = (unsigned char)run;
            dst[out++] = value;
            in += run;
        } else {
            unsigned int literals = value == 0xedu && in + 1u < PAGE_SIZE ? 2u : run;
            if (PAGE_SIZE - out < literals) return 0;
            while (literals--) dst[out++] = ram[in++];
        }
    }
    return out < PAGE_SIZE ? out : 0;
}

static unsigned int write_page(unsigned char *file, unsigned int offset,
                               unsigned int page, const unsigned char *ram) {
    unsigned int compressed = compress_page(file + offset + 3u, ram);
    file[offset + 2] = (unsigned char)page;
    if (compressed) {
        put_word(file, offset, compressed);
        return offset + 3u + compressed;
    }
    put_word(file, offset, 0xffffu); /* Raw page when compression cannot help. */
    for (unsigned int i = 0; i < PAGE_SIZE; ++i)
        file[offset + 3 + i] = ram[i];
    return offset + 3 + PAGE_SIZE;
}

unsigned int zx48_save_z80_mode(unsigned char *file, unsigned int capacity,
                                const unsigned char memory[65536],
                                const unsigned char banks[8][16384],
                                const z80 *cpu, unsigned char border,
                                int mode128, int mode_plus2, int mode16k,
                                int mode_plus3, unsigned char port1ffd,
                                int ay_present, int ay_fuller,
                                unsigned char paging,
                                unsigned char ay_selected,
                                const unsigned char ay_registers[16]) {
    unsigned int pages = mode128 ? 8u : 3u;
    unsigned int extra = mode_plus3 ? 55u : 54u;
    unsigned int header = 32u + extra;
    unsigned int length = header + pages * (3u + PAGE_SIZE);
    if (!file || !memory || !banks || !cpu || !ay_registers ||
        capacity < length) return 0;
    if (mode16k && (mode128 || mode_plus2 || mode_plus3)) return 0;
    for (unsigned int i = 0; i < header; ++i) file[i] = 0;
    file[0] = cpu->a;
    file[1] = flags_byte(cpu);
    file[2] = cpu->c; file[3] = cpu->b;
    file[4] = cpu->l; file[5] = cpu->h;
    put_word(file, 8, cpu->sp);
    file[10] = cpu->i;
    file[11] = cpu->r & 0x7fu;
    file[12] = (unsigned char)(((cpu->r >> 7) & 1u) |
                               ((border & 7u) << 1));
    file[13] = cpu->e; file[14] = cpu->d;
    file[15] = cpu->c_; file[16] = cpu->b_;
    file[17] = cpu->e_; file[18] = cpu->d_;
    file[19] = cpu->l_; file[20] = cpu->h_;
    file[21] = cpu->a_; file[22] = cpu->f_;
    put_word(file, 23, cpu->iy);
    put_word(file, 25, cpu->ix);
    file[27] = cpu->iff1 ? 1u : 0u;
    file[28] = cpu->iff2 ? 1u : 0u;
    file[29] = cpu->interrupt_mode & 3u;
    put_word(file, 30, extra); /* Version 3 extended header. */
    put_word(file, 32, cpu->pc);
    file[34] = mode_plus3 ? 7u : mode_plus2 ? 12u : mode128 ? 4u : 0u;
    file[37] = 1u; /* Emulate all bits of the R register. */
    if (mode16k) file[37] |= 0x80u;
    unsigned int quarter = mode128 ? 17727u : 17472u;
    unsigned int phase = (unsigned int)(cpu->cyc % (4u * quarter));
    put_word(file, 55, quarter - 1u - phase % quarter);
    file[57] = (unsigned char)(((phase / quarter) + 3u) & 3u);
    if (mode128) file[35] = paging & 0x3fu;
    if (mode_plus3) file[86] = port1ffd;
    if (mode128 || ay_present || ay_fuller) {
        file[37] |= 4u;
        file[38] = ay_selected & 15u;
        for (unsigned int i = 0; i < 16u; ++i)
            file[39 + i] = ay_registers[i];
    }
    if (ay_fuller) file[37] |= 0x40u;
    unsigned int offset = header;
    if (mode128) {
        for (unsigned int bank = 0; bank < 8u; ++bank)
            offset = write_page(file, offset, bank + 3u, banks[bank]);
    } else {
        offset = write_page(file, offset, 8u, memory + 0x4000u);
        offset = write_page(file, offset, 4u, memory + 0x8000u);
        offset = write_page(file, offset, 5u, memory + 0xc000u);
    }
    return offset;
}

unsigned int zx48_save_z80(unsigned char *file, unsigned int capacity,
                           const unsigned char memory[65536],
                           const unsigned char banks[8][16384],
                           const z80 *cpu, unsigned char border, int mode128,
                           int mode_plus2, int ay_present, int ay_fuller,
                           unsigned char paging, unsigned char ay_selected,
                           const unsigned char ay_registers[16]) {
    return zx48_save_z80_mode(file, capacity, memory, banks, cpu, border,
                              mode128, mode_plus2, 0, 0, 0, ay_present,
                              ay_fuller, paging, ay_selected, ay_registers);
}
