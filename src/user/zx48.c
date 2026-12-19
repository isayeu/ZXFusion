#include "zxos.h"
#include "z80/z80.h"
#include "zx48_tap.h"
#include "zx48_pulse.h"
#include "zx48_tzx.h"
#include "zx48_z80.h"
#include "zx48_timing.h"
#include <stdint.h>

/* A Spectrum machine is a user process. No Z80 address points into the
 * kernel or into native applications. The 48K SNA image occupies 27+49152
 * bytes; its PC is stored on the emulated stack. */
enum { ZX48_RAM_START = 0x4000, ZX48_SNA_SIZE = 49179,
       ZX48_SNA128_SIZE = 131103, ZX48_SNA128_DUP_SIZE = 147487,
       ZX48_FILE_MAX = ZX_SYS_READ_MAX };

typedef struct {
    z80 cpu;
    unsigned char memory[65536];
    unsigned char ram128[8][16384];
    unsigned char rom128[2][16384];
    unsigned char file[ZX48_FILE_MAX];
    unsigned char snapshot[ZX48_SNA128_DUP_SIZE];
    unsigned int tape_size;
    unsigned int tape_position;
    zx48_pulse pulse;
    unsigned long beeper_last_edge;
    unsigned long beeper_period_sum;
    unsigned long ay_envelope_start_cyc;
    unsigned int beeper_period_count;
    unsigned int beeper_frequency;
    unsigned int tone_frequency;
    unsigned char beeper_edge_seen;
    unsigned char beeper_level;
    unsigned char rom_present;
    unsigned char mode128;
    unsigned char mode_plus2;
    unsigned char paging;
    unsigned char ay_selected;
    unsigned char ay_registers[16];
    unsigned char pulse_mode;
    unsigned char pulse_started;
    unsigned char pulse_format;
    unsigned char f9_held;
    unsigned char f5_held;
    unsigned char f6_held;
    unsigned char snapshot_notice_frames;
    char snapshot_notice[32];
    unsigned char border;
} zx48_machine;

static zx48_machine machine;
static const unsigned char ay_register_masks[16] = {
    0xff, 0x0f, 0xff, 0x0f, 0xff, 0x0f, 0x1f, 0xff,
    0x1f, 0x1f, 0x1f, 0xff, 0xff, 0x0f, 0xff, 0xff
};

static void say(const char *text) {
    zx_size_t length = 0;
    while (text[length]) ++length;
    zx_write(text, length);
}

static uint16_t word_at(const unsigned char *data, unsigned int offset) {
    return (uint16_t)(data[offset] | ((uint16_t)data[offset + 1] << 8));
}

static bool interrupt_line(z80 *cpu) {
    const zx48_machine *m = (const zx48_machine *)cpu->userdata;
    cpu->int_data = 0xffu;
    return zx48_frame_int_active(cpu->cyc, m->mode128);
}

static unsigned char memory_read(void *context, uint16_t address) {
    zx48_machine *m = (zx48_machine *)context;
    if (m->mode128) {
        unsigned int offset = address & 0x3fffu;
        if (address < 0x4000u) return m->rom128[(m->paging >> 4) & 1u][offset];
        if (address < 0x8000u) return m->ram128[5][offset];
        if (address < 0xc000u) return m->ram128[2][offset];
        return m->ram128[m->paging & 7u][offset];
    }
    return m->memory[address];
}

static void memory_write(void *context, uint16_t address, unsigned char value) {
    zx48_machine *m = (zx48_machine *)context;
    if (address < ZX48_RAM_START) return;
    if (m->mode128) {
        unsigned int offset = address & 0x3fffu;
        if (address < 0x8000u) m->ram128[5][offset] = value;
        else if (address < 0xc000u) m->ram128[2][offset] = value;
        else m->ram128[m->paging & 7u][offset] = value;
    } else m->memory[address] = value;
}

/* On 48K/128K machines an unattached odd I/O port sees the byte currently
 * fetched by the ULA, or 0xff while the ULA bus is idle. Two bitmap/attribute
 * pairs occupy the first four T-states of each eight-T-state group. */
static unsigned char floating_bus(const zx48_machine *m, unsigned long cycles) {
    unsigned long frame = m->mode128 ? ZX128_FRAME_TSTATES : ZX48_FRAME_TSTATES;
    unsigned long first_fetch = m->mode128 ? 14364ul : 14338ul;
    unsigned long line_length = m->mode128 ? 228ul : 224ul;
    unsigned long position = cycles % frame;
    if (position < first_fetch) return 0xffu;
    position -= first_fetch;
    unsigned int line = (unsigned int)(position / line_length);
    unsigned int within_line = (unsigned int)(position % line_length);
    if (line >= 192u || within_line >= 128u || (within_line & 7u) >= 4u)
        return 0xffu;
    unsigned int column = ((within_line >> 3) << 1) |
                          ((within_line & 7u) >> 1);
    unsigned int offset;
    if (within_line & 1u)
        offset = 6144u + (line >> 3) * 32u + column;
    else
        offset = ((line & 0xc0u) << 5) | ((line & 7u) << 8) |
                 ((line & 0x38u) << 2) | column;
    const unsigned char *screen = m->mode128 ?
        m->ram128[(m->paging & 8u) ? 7 : 5] :
        m->memory + ZX48_RAM_START;
    return screen[offset];
}

static unsigned char port_read(z80 *cpu, uint16_t port) {
    zx48_machine *m = (zx48_machine *)cpu->userdata;
    if (m->mode128 && (port & 0xc002u) == 0xc000u)
        return m->ay_registers[m->ay_selected & 15u];
    if ((port & 1u) && (port & 0xe0u))
        return floating_bus(m, cpu->cyc);
    int value = zx_spectrum_in(port);
    unsigned char input = value < 0 ? 0xffu : (unsigned char)value;
    if (m->pulse_mode && (port & 1u) == 0) {
        unsigned char ear = m->pulse_started ?
            zx48_pulse_ear(&m->pulse, cpu->cyc) :
            (m->pulse_format == ZX48_PULSE_TAP);
        input = (unsigned char)((input & ~0x40u) | (ear << 6));
    }
    return input;
}

static void port_write(z80 *cpu, uint16_t port, unsigned char value) {
    zx48_machine *m = (zx48_machine *)cpu->userdata;
    if (m->mode128 && (port & 0xc002u) == 0xc000u)
        m->ay_selected = value & 15u;
    else if (m->mode128 && (port & 0xc002u) == 0x8000u) {
        unsigned int reg = m->ay_selected & 15u;
        m->ay_registers[reg] = value & ay_register_masks[reg];
        if (reg == 13) m->ay_envelope_start_cyc = cpu->cyc;
    }
    if (m->mode128 && (port & 0x8002u) == 0 && !(m->paging & 0x20u))
        m->paging = value & 0x3fu;
    if ((port & 1u) != 0) return;
    unsigned char level = (value >> 4) & 1u;
    if (level != m->beeper_level) {
        if (m->beeper_edge_seen) {
            unsigned long period = cpu->cyc - m->beeper_last_edge;
            if (period >= 88 && period <= 87500) {
                m->beeper_period_sum += period;
                ++m->beeper_period_count;
            }
        }
        m->beeper_last_edge = cpu->cyc;
        m->beeper_edge_seen = 1;
        m->beeper_level = level;
    }
    unsigned char border = value & 7u;
    if (border != m->border) {
        m->border = border;
        zx_gfx_border(border);
    }
}

static unsigned int ay_envelope_level(const zx48_machine *m) {
    unsigned int period = m->ay_registers[11] |
                          ((unsigned int)m->ay_registers[12] << 8);
    if (!period) period = 1;
    unsigned long steps = (m->cpu.cyc - m->ay_envelope_start_cyc) /
                          (512ul * period);
    unsigned int shape = m->ay_registers[13] & 15u;
    unsigned int attack = (shape & 4u) != 0;
    if (!(shape & 8u) && steps >= 16) return 0;
    if ((shape & 9u) == 9u && steps >= 16)
        return (attack ^ ((shape & 2u) != 0)) ? 15u : 0u;
    if ((shape & 8u) && !(shape & 1u) && (shape & 2u) &&
        ((steps / 16u) & 1u)) attack ^= 1u;
    unsigned int index = (unsigned int)(steps & 15u);
    return attack ? index : 15u - index;
}

static unsigned int ay_tone_frequency(const zx48_machine *m) {
    if (!m->mode128) return 0;
    unsigned int best_level = 0;
    unsigned int best_frequency = 0;
    unsigned int envelope_level = ay_envelope_level(m);
    for (unsigned int channel = 0; channel < 3; ++channel) {
        if (m->ay_registers[7] & (1u << channel)) continue;
        unsigned int amplitude = m->ay_registers[8 + channel];
        unsigned int level = (amplitude & 0x10u) ? envelope_level :
                             (amplitude & 15u);
        if (!level || level <= best_level) continue;
        unsigned int period = m->ay_registers[2 * channel] |
                              ((unsigned int)m->ay_registers[2 * channel + 1] << 8);
        if (!period) period = 1;
        unsigned int frequency = 1773450u / (16u * period);
        if (frequency < 20u || frequency > 20000u) continue;
        best_level = level;
        best_frequency = frequency;
    }
    return best_frequency;
}

static void update_beeper(zx48_machine *m) {
    unsigned int frequency = 0;
    if (m->beeper_period_count && m->beeper_period_sum) {
        unsigned long half_period = m->beeper_period_sum /
                                    m->beeper_period_count;
        if (half_period) frequency = (unsigned int)(3500000ul /
                                                     (2ul * half_period));
        if (frequency < 20 || frequency > 20000) frequency = 0;
    } else if (m->beeper_frequency && m->beeper_edge_seen &&
               m->cpu.cyc - m->beeper_last_edge < 2ul * ZX48_FRAME_TSTATES) {
        frequency = m->beeper_frequency;
    }
    m->beeper_frequency = frequency;
    if (!frequency) frequency = ay_tone_frequency(m);
    if (frequency != m->tone_frequency && zx_tone(frequency) == 0)
        m->tone_frequency = frequency;
    m->beeper_period_sum = 0;
    m->beeper_period_count = 0;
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

static unsigned char flags_byte(const z80 *cpu) {
    return (unsigned char)((cpu->sf << 7) | (cpu->zf << 6) |
        (cpu->yf << 5) | (cpu->hf << 4) | (cpu->xf << 3) |
        (cpu->pf << 2) | (cpu->nf << 1) | cpu->cf);
}

static void put_word(unsigned char *data, unsigned int offset, uint16_t value) {
    data[offset] = (unsigned char)value;
    data[offset + 1] = (unsigned char)(value >> 8);
}

static void snapshot_header(zx48_machine *m, uint16_t saved_sp) {
    unsigned char *out = m->snapshot;
    const z80 *cpu = &m->cpu;
    out[0] = cpu->i;
    out[1] = cpu->l_; out[2] = cpu->h_;
    out[3] = cpu->e_; out[4] = cpu->d_;
    out[5] = cpu->c_; out[6] = cpu->b_;
    out[7] = cpu->f_; out[8] = cpu->a_;
    out[9] = cpu->l; out[10] = cpu->h;
    out[11] = cpu->e; out[12] = cpu->d;
    out[13] = cpu->c; out[14] = cpu->b;
    put_word(out, 15, cpu->iy);
    put_word(out, 17, cpu->ix);
    out[19] = cpu->iff2 ? 4u : 0u;
    out[20] = cpu->r;
    out[21] = flags_byte(cpu);
    out[22] = cpu->a;
    put_word(out, 23, saved_sp);
    out[25] = cpu->interrupt_mode;
    out[26] = m->border;
}

static unsigned int serialize_sna(zx48_machine *m) {
    unsigned char *out = m->snapshot;
    if (!m->mode128) {
        /* 48K SNA has no PC field. Place PC on a copy of the Z80 stack so
         * saving never changes the running program's RAM or SP. */
        uint16_t saved_sp = (uint16_t)(m->cpu.sp - 2u);
        if (saved_sp < ZX48_RAM_START || saved_sp == 0xffffu) return 0;
        snapshot_header(m, saved_sp);
        for (unsigned int i = 0; i < 49152u; ++i)
            out[27u + i] = m->memory[ZX48_RAM_START + i];
        put_word(out, 27u + saved_sp - ZX48_RAM_START, m->cpu.pc);
        return ZX48_SNA_SIZE;
    }

    snapshot_header(m, m->cpu.sp);
    unsigned int paged = m->paging & 7u;
    for (unsigned int i = 0; i < 16384u; ++i) {
        out[27u + i] = m->ram128[5][i];
        out[27u + 16384u + i] = m->ram128[2][i];
        out[27u + 32768u + i] = m->ram128[paged][i];
    }
    put_word(out, 49179u, m->cpu.pc);
    out[49181u] = m->paging;
    out[49182u] = 0; /* ZX48 does not emulate TR-DOS. */
    unsigned int offset = 49183u;
    for (unsigned int bank = 0; bank < 8; ++bank) {
        if (bank == 5 || bank == 2 || bank == paged) continue;
        for (unsigned int i = 0; i < 16384u; ++i)
            out[offset + i] = m->ram128[bank][i];
        offset += 16384u;
    }
    return offset;
}

static zx_dir_entry snapshot_directory[ZX_SYS_DIR_MAX];

static void snapshot_notice(zx48_machine *m, const char *message) {
    unsigned int i = 0;
    while (message[i] && i + 1u < sizeof(m->snapshot_notice)) {
        m->snapshot_notice[i] = message[i];
        ++i;
    }
    m->snapshot_notice[i] = 0;
    m->snapshot_notice_frames = 100;
}

static void save_snapshot(zx48_machine *m, int z80_format) {
    unsigned int length = z80_format ?
        zx48_save_z80(m->snapshot, sizeof(m->snapshot), m->memory,
                      m->ram128, &m->cpu, m->border, m->mode128,
                      m->mode_plus2,
                      m->paging, m->ay_selected, m->ay_registers) :
        serialize_sna(m);
    if (!length) {
        snapshot_notice(m, z80_format ? "SAVE FAILED: Z80 FORMAT" :
                        "SAVE FAILED: SP OUTSIDE RAM");
        return;
    }
    int count = zx_list_directory("/HOME", snapshot_directory, ZX_SYS_DIR_MAX);
    if (count < 0) {
        snapshot_notice(m, "SAVE FAILED: /HOME UNAVAILABLE");
        return;
    }
    if (count == ZX_SYS_DIR_MAX) {
        snapshot_notice(m, "SAVE FAILED: /HOME TOO LARGE");
        return;
    }
    char path[] = "/HOME/SNAP0000.SNA";
    if (z80_format) {
        path[15] = 'Z'; path[16] = '8'; path[17] = '0';
    }
    for (unsigned int number = 0; number < 10000u; ++number) {
        unsigned int digits = number;
        for (int position = 13; position >= 10; --position) {
            path[position] = (char)('0' + digits % 10u);
            digits /= 10u;
        }
        int occupied = 0;
        for (int i = 0; i < count; ++i) {
            unsigned int j = 0;
            while (j < 12u && snapshot_directory[i].name[j] &&
                   path[6u + j] == snapshot_directory[i].name[j]) ++j;
            if (j == 12u && !snapshot_directory[i].name[j]) {
                occupied = 1;
                break;
            }
        }
        if (occupied) continue;
        if (zx_replace_file(path, (const char *)m->snapshot, length) < 0)
            snapshot_notice(m, "SAVE FAILED: DISK ERROR");
        else snapshot_notice(m, path);
        return;
    }
    snapshot_notice(m, "SAVE FAILED: NO FREE NAME");
}

static void init_cpu(zx48_machine *m) {
    z80_init(&m->cpu);
    m->cpu.userdata = m;
    m->cpu.read_byte = memory_read;
    m->cpu.write_byte = memory_write;
    m->cpu.port_in = port_read;
    m->cpu.port_out = port_write;
    m->cpu.int_line = interrupt_line;
}

static int restore_sna_cpu(zx48_machine *m) {
    init_cpu(m);
    m->cpu.i = m->file[0];
    m->cpu.l_ = m->file[1]; m->cpu.h_ = m->file[2];
    m->cpu.e_ = m->file[3]; m->cpu.d_ = m->file[4];
    m->cpu.c_ = m->file[5]; m->cpu.b_ = m->file[6];
    m->cpu.f_ = m->file[7]; m->cpu.a_ = m->file[8];
    m->cpu.l = m->file[9]; m->cpu.h = m->file[10];
    m->cpu.e = m->file[11]; m->cpu.d = m->file[12];
    m->cpu.c = m->file[13]; m->cpu.b = m->file[14];
    m->cpu.iy = word_at(m->file, 15);
    m->cpu.ix = word_at(m->file, 17);
    m->cpu.iff1 = m->cpu.iff2 = (m->file[19] & 4u) != 0;
    m->cpu.r = m->file[20];
    m->cpu.a = m->file[22];
    set_flags(&m->cpu, m->file[21]);
    m->cpu.sp = word_at(m->file, 23);
    m->cpu.interrupt_mode = m->file[25] & 3u;
    m->border = m->file[26] & 7u;
    return m->cpu.interrupt_mode != 3u;
}

static int load_sna(zx48_machine *m, int size) {
    if (size != ZX48_SNA_SIZE || !restore_sna_cpu(m)) return 0;
    /* A 48K SNA stores PC on the emulated stack, so both bytes must be RAM. */
    if (m->cpu.sp < ZX48_RAM_START || m->cpu.sp == 0xffffu) return 0;
    for (unsigned int i = 0; i < 49152; ++i)
        m->memory[ZX48_RAM_START + i] = m->file[27 + i];
    m->cpu.pc = (uint16_t)(memory_read(m, m->cpu.sp) |
                     ((uint16_t)memory_read(m, (uint16_t)(m->cpu.sp + 1u)) << 8));
    m->cpu.sp = (uint16_t)(m->cpu.sp + 2u);
    return 1;
}

static int load_sna128(zx48_machine *m, int size) {
    if (size != ZX48_SNA128_SIZE && size != ZX48_SNA128_DUP_SIZE) return 0;
    if (m->file[49182] != 0) return 0; /* TR-DOS ROM is not emulated. */
    unsigned int paged = m->file[49181] & 7u;
    int duplicate = paged == 2 || paged == 5;
    if (size != (duplicate ? ZX48_SNA128_DUP_SIZE : ZX48_SNA128_SIZE))
        return 0;
    m->mode128 = 1;
    m->paging = m->file[49181] & 0x3fu;
    if (!restore_sna_cpu(m)) return 0;
    for (unsigned int i = 0; i < 16384; ++i) {
        m->ram128[5][i] = m->file[27 + i];
        m->ram128[2][i] = m->file[27 + 16384 + i];
        /* When n is 2 or 5 this copy is redundant; the first two screen and
         * fixed-bank images are authoritative. */
        if (!duplicate) m->ram128[paged][i] = m->file[27 + 32768 + i];
    }
    unsigned int offset = 49183;
    for (unsigned int bank = 0; bank < 8; ++bank) {
        if (bank == 5 || bank == 2 || bank == paged) continue;
        for (unsigned int i = 0; i < 16384; ++i)
            m->ram128[bank][i] = m->file[offset + i];
        offset += 16384;
    }
    m->cpu.pc = word_at(m->file, 49179);
    return 1;
}

static int has_extension(const char *path, const char *extension) {
    unsigned int length = 0;
    while (path[length]) ++length;
    if (length < 4 || path[length - 4] != '.') return 0;
    for (unsigned int i = 0; i < 3; ++i) {
        char actual = path[length - 3 + i];
        if (actual >= 'a' && actual <= 'z') actual -= 'a' - 'A';
        if (actual != extension[i]) return 0;
    }
    return 1;
}

static int load_tap(zx48_machine *m, int size) {
    zx48_tap_result result;
    int status = zx48_load_code_tap(m->file, (unsigned int)size,
                                    m->memory, &result);
    if (status != ZX48_TAP_OK) return status;
    init_cpu(m);
    m->cpu.pc = result.entry;
    m->cpu.sp = 0xfffeu;
    m->cpu.interrupt_mode = 1;
    return ZX48_TAP_OK;
}

static void store_rom48(zx48_machine *m) {
    for (unsigned int i = 0; i < 16384; ++i) m->memory[i] = m->file[i];
    m->rom_present = 1;
}

static void store_rom128(zx48_machine *m) {
    for (unsigned int bank = 0; bank < 2; ++bank)
        for (unsigned int i = 0; i < 16384; ++i)
            m->rom128[bank][i] = m->file[bank * 16384 + i];
    m->rom_present = 1;
}

static int load_rom_path(zx48_machine *m, const char *path) {
    /* Read one byte past the ROM size so an oversized file is not silently
     * accepted as a valid 16 KiB image. */
    int size = zx_read_file(path, (char *)m->file, 16385);
    if (size != 16384) return 0;
    store_rom48(m);
    return 1;
}

static int load_optional_rom(zx48_machine *m) {
    static const char *paths[] = {"/HOME/48.ROM", "/MNT/VDISK/48.ROM"};
    for (unsigned int path = 0; path < 2; ++path)
        if (load_rom_path(m, paths[path])) return 1;
    return 0;
}

static int load_rom128_path(zx48_machine *m, const char *path) {
    int size = zx_read_file(path, (char *)m->file, 32769);
    if (size != 32768) return 0;
    store_rom128(m);
    return 1;
}

/* A direct .ROM path identifies the Spectrum model by its exact image size. */
static int load_rom_auto_path(zx48_machine *m, const char *path) {
    int size = zx_read_file(path, (char *)m->file, 32769);
    if (size == 16384) {
        store_rom48(m);
        return 48;
    }
    if (size == 32768) {
        store_rom128(m);
        return 128;
    }
    return 0;
}

static int load_optional_rom128(zx48_machine *m) {
    static const char *paths[] = {"/HOME/128.ROM", "/MNT/VDISK/128.ROM"};
    for (unsigned int path = 0; path < 2; ++path)
        if (load_rom128_path(m, paths[path])) return 1;
    return 0;
}

static int load_optional_rom_plus2(zx48_machine *m) {
    static const char *paths[] = {"/HOME/PLUS2.ROM", "/MNT/VDISK/PLUS2.ROM"};
    for (unsigned int path = 0; path < 2; ++path)
        if (load_rom128_path(m, paths[path])) return 1;
    return 0;
}

static int rom_command(const char *path) {
    return (path[0] == 'R' || path[0] == 'r') &&
           (path[1] == 'O' || path[1] == 'o') &&
           (path[2] == 'M' || path[2] == 'm') && path[3] == 0;
}

static int rom128_command(const char *path) {
    return (path[0] == 'R' || path[0] == 'r') &&
           (path[1] == 'O' || path[1] == 'o') &&
           (path[2] == 'M' || path[2] == 'm') &&
           path[3] == '1' && path[4] == '2' && path[5] == '8' &&
           path[6] == 0;
}

static int rom_plus2_command(const char *path) {
    const char *command = "ROMPLUS2";
    unsigned int i = 0;
    while (command[i] && path[i]) {
        char ch = path[i];
        if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        if (ch != command[i]) return 0;
        ++i;
    }
    return command[i] == 0 && path[i] == 0;
}

static int plus2_rom_path(const char *path) {
    const char *name = path;
    for (const char *p = path; *p; ++p)
        if (*p == '/') name = p + 1;
    const char *expected = "PLUS2.ROM";
    unsigned int i = 0;
    while (name[i] && expected[i]) {
        char ch = name[i];
        if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        if (ch != expected[i]) return 0;
        ++i;
    }
    return name[i] == 0 && expected[i] == 0;
}

static int tape_command(const char *path) {
    return (path[0] == 'T' || path[0] == 't') &&
           (path[1] == 'A' || path[1] == 'a') &&
           (path[2] == 'P' || path[2] == 'p') &&
           (path[3] == 'E' || path[3] == 'e') && path[4] == 0;
}

static int pulse_command(const char *path) {
    return (path[0] == 'P' || path[0] == 'p') &&
           (path[1] == 'U' || path[1] == 'u') &&
           (path[2] == 'L' || path[2] == 'l') &&
           (path[3] == 'S' || path[3] == 's') &&
           (path[4] == 'E' || path[4] == 'e') && path[5] == 0;
}

static int tzx_command(const char *path) {
    return (path[0] == 'T' || path[0] == 't') &&
           (path[1] == 'Z' || path[1] == 'z') &&
           (path[2] == 'X' || path[2] == 'x') && path[3] == 0;
}

/* A mounted standard TAP feeds the original 48K ROM's LD-BYTES entry at
 * 0x0556. The ROM supplies A=flag, DE=payload length, IX=destination, and
 * carry=LOAD (clear means VERIFY). The call still returns to the ROM caller;
 * only cassette pulse decoding is accelerated. See the 48K ROM disassembly:
 * https://skoolkid.github.io/rom/asm/0556.html */
static int fast_load_tape(zx48_machine *m) {
    if (m->pulse_mode || !m->tape_size || m->tape_position == m->tape_size ||
        m->cpu.pc != 0x0556u) return 0;
    zx48_tap_block block;
    if (zx48_tap_next(m->file, m->tape_size,
                      &m->tape_position, &block) != 1) return 0;

    z80 *cpu = &m->cpu;
    unsigned int requested = ((unsigned int)cpu->d << 8) | cpu->e;
    unsigned char parity = 0;
    for (unsigned int i = 0; i < block.length; ++i)
        parity ^= block.bytes[i];
    int success = block.bytes[0] == cpu->a &&
                  block.length == requested + 2u;
    if (success) {
        unsigned int processed = 0;
        for (; processed < requested; ++processed) {
            uint16_t address = (uint16_t)(cpu->ix + processed);
            unsigned char value = block.bytes[processed + 1];
            if (cpu->cf) memory_write(m, address, value);
            else if (memory_read(m, address) != value) {
                success = 0;
                break;
            }
        }
        cpu->ix = (uint16_t)(cpu->ix + processed);
        requested -= processed;
        cpu->d = (unsigned char)(requested >> 8);
        cpu->e = (unsigned char)requested;
        if (parity) success = 0;
    }
    if (success) {
        cpu->a = 0;
        set_flags(cpu, 0xbbu); /* CP 1 with A=0: carry means success. */
    } else {
        cpu->cf = 0;
        cpu->zf = 0;
    }
    /* LD-BYTES disables interrupts while reading, then enables them before
     * returning via SA/LD-RET. Pop the original CALL return address. */
    cpu->iff1 = cpu->iff2 = 1;
    cpu->iff_delay = 1;
    cpu->pc = (uint16_t)(memory_read(m, cpu->sp) |
                         ((uint16_t)memory_read(m, (uint16_t)(cpu->sp + 1u)) << 8));
    cpu->sp = (uint16_t)(cpu->sp + 2u);
    cpu->cyc += 10;
    return 1;
}

static void display_scr(zx48_machine *m, const char *path) {
    int size = zx_read_file(path, (char *)m->file, 6913);
    if (size != 6912) {
        say("INVALID SCR SCREEN (NEED EXACTLY 6912 BYTES)\n");
        return;
    }
    if (zx_gfx_mode(1) < 0) {
        say("ZX BITMAP DISPLAY UNAVAILABLE\n");
        return;
    }
    zx_gfx_border(0);
    if (zx_gfx_load_screen(m->file) < 0) {
        zx_gfx_mode(0);
        say("CANNOT DISPLAY SCR SCREEN\n");
        return;
    }
    for (;;) {
        if (zx_get_key() == ZX_KEY_ESCAPE || zx_check_break()) break;
        zx_sleep(1);
    }
    zx_gfx_mode(0);
}

void zx_main(void) {
    char path[64];
    int length = zx_spectrum_take_path(path, sizeof(path));
    say("ZX48: SPECTRUM RUNTIME (SNA, Z80, SCR, ROM)\n");
    if (length < 0) {
        say("CANNOT RECEIVE SPECTRUM FILE PATH\n");
        return;
    }
    if (length == 0) {
        say("FILE PATH (ENTER: DEMO; ROM; ROM128; ROMPLUS2; TAPE; PULSE; TZX)> ");
        length = zx_readline(path, sizeof(path));
        if (length < 0) return;
        if (length == 0) {
            static const char demo[] = "/MNT/VDISK/Z80DEMO.TAP";
            for (unsigned int i = 0; i < sizeof(demo); ++i) path[i] = demo[i];
        }
    }
    if (has_extension(path, "SCR")) {
        display_scr(&machine, path);
        return;
    }
    int tzx_mode = tzx_command(path);
    int pulse_mode = pulse_command(path) || tzx_mode;
    int mount_tape = tape_command(path) || pulse_mode;
    int boot128 = rom128_command(path);
    int boot_plus2 = rom_plus2_command(path);
    int direct_rom = has_extension(path, "ROM");
    int boot_rom = rom_command(path) || boot128 || boot_plus2 || mount_tape || direct_rom;
    if (boot_rom) {
        int loaded;
        if (boot_plus2) loaded = load_optional_rom_plus2(&machine);
        else if (boot128) loaded = load_optional_rom128(&machine);
        else if (direct_rom) {
            int model = load_rom_auto_path(&machine, path);
            loaded = model != 0;
            boot128 = model == 128;
            /* The named bundled +2 image retains its model on direct open. */
            boot_plus2 = boot128 && plus2_rom_path(path);
        } else loaded = load_optional_rom(&machine);
        if (!loaded) {
            say(direct_rom ?
                "ROM MISSING OR INVALID (NEED 16384 OR 32768 BYTES)\n" :
                boot_plus2 ?
                "+2 ROM MISSING OR INVALID (NEED EXACTLY 32768 BYTES)\n" :
                boot128 ?
                "128K ROM MISSING OR INVALID (NEED EXACTLY 32768 BYTES)\n" :
                "48K ROM MISSING OR INVALID (NEED EXACTLY 16384 BYTES)\n");
            return;
        }
        machine.mode128 = (unsigned char)(boot128 || boot_plus2);
        machine.mode_plus2 = (unsigned char)boot_plus2;
        init_cpu(&machine);
        if (mount_tape) {
            say(tzx_mode ? "TZX PATH> " : "TAP PATH> ");
            if (zx_readline(path, sizeof(path)) <= 0) return;
            int tape_size = zx_read_file(path, (char *)machine.file,
                                         sizeof(machine.file));
            if (tape_size < 0 || (tzx_mode ?
                !zx48_tzx_validate(machine.file, (unsigned int)tape_size) :
                !zx48_tap_validate(machine.file, (unsigned int)tape_size))) {
                say(tzx_mode ? "INVALID OR UNSUPPORTED TZX (MAX 65536 BYTES)\n" :
                    "INVALID OR UNREADABLE TAP (MAX 65536 BYTES)\n");
                return;
            }
            machine.tape_size = (unsigned int)tape_size;
            machine.pulse_mode = (unsigned char)pulse_mode;
            machine.pulse_format = tzx_mode ? ZX48_PULSE_TZX : ZX48_PULSE_TAP;
            if (pulse_mode)
                say("TAPE PULSE MODE; USE ROM LOAD OR F9 TO RESTART\n");
            else
                say("TAP FAST-LOAD MODE; USE ROM LOAD OR VERIFY\n");
        }
        say(boot_plus2 ? "+2 ROM BOOT; STARTING SPECTRUM BASIC\n" :
              boot128 ? "128K ROM BOOT; STARTING SPECTRUM BASIC\n" :
              "48K ROM BOOT; STARTING SPECTRUM BASIC\n");
    } else {
        int size = zx_read_file(path, (char *)machine.file, sizeof(machine.file));
        if (size < 0) {
            say("FILE UNREADABLE OR TOO LARGE (MAX 262144 BYTES)\n");
            return;
        }
        if (has_extension(path, "TAP")) {
            int status = load_tap(&machine, size);
            if (status != ZX48_TAP_OK) {
                if (status == ZX48_TAP_NO_CODE)
                    say("NO CODE BLOCK; OPEN BASIC-ONLY TAP WITH BASIC\n");
                else if (status == ZX48_TAP_BAD_ADDRESS)
                    say("CODE BLOCK OUTSIDE 48K RAM\n");
                else say("BAD TAP BLOCK OR CHECKSUM\n");
                return;
            }
            say("CODE TAP LOADED; STARTING AT FIRST CODE ADDRESS\n");
        } else if (has_extension(path, "Z80")) {
            init_cpu(&machine);
            machine.mode128 = zx48_z80_is_128(machine.file, (unsigned int)size);
            machine.mode_plus2 = zx48_z80_is_plus2(machine.file, (unsigned int)size);
            int status = machine.mode128 ?
                zx48_load_z80_128(machine.file, (unsigned int)size,
                                  machine.ram128, &machine.cpu,
                                  &machine.border, &machine.paging) :
                zx48_load_z80(machine.file, (unsigned int)size,
                               machine.memory, &machine.cpu, &machine.border);
            if (status != ZX48_Z80_OK) {
                if (status == ZX48_Z80_UNSUPPORTED_MACHINE)
                    say("Z80 SNAPSHOT REQUIRES UNSUPPORTED HARDWARE\n");
                else say("INVALID Z80 SNAPSHOT\n");
                return;
            }
            if (machine.mode128) {
                machine.ay_selected = machine.file[38] & 15u;
                for (unsigned int i = 0; i < 16; ++i)
                    machine.ay_registers[i] = machine.file[39 + i] &
                                               ay_register_masks[i];
            }
            machine.cpu.cyc = zx48_z80_frame_phase(
                machine.file, (unsigned int)size, machine.mode128);
        } else if (has_extension(path, "SNA")) {
            if (size == ZX48_SNA128_SIZE || size == ZX48_SNA128_DUP_SIZE ?
                !load_sna128(&machine, size) : !load_sna(&machine, size)) {
                say("INVALID 48K/128K SNA SNAPSHOT\n");
                return;
            }
        } else {
            say("USE A SNA, Z80, SCR, TAP OR ROM FILE\n");
            return;
        }
        if (!(machine.mode_plus2 ? load_optional_rom_plus2(&machine) :
              machine.mode128 ? load_optional_rom128(&machine) :
                                load_optional_rom(&machine)))
            say("ROM MISSING; RAM-ONLY SNAPSHOTS CAN STILL RUN\n");
    }
    if (zx_gfx_mode(1) < 0) {
        say("ZX BITMAP DISPLAY UNAVAILABLE\n");
        return;
    }
    zx_gfx_border(machine.border);
    const unsigned char *screen = machine.mode128 ?
        machine.ram128[(machine.paging & 8u) ? 7 : 5] :
        &machine.memory[ZX48_RAM_START];
    if (zx_gfx_load_screen(screen) < 0) return;

    /* A restored snapshot is already at an instruction boundary. Sample an
     * active ULA signal before executing its first instruction as well. */
    if (interrupt_line(&machine.cpu)) z80_pulse_int(&machine.cpu, 0xffu);
    unsigned long frame_tstates = machine.mode128 ? ZX128_FRAME_TSTATES :
                                  ZX48_FRAME_TSTATES;
    unsigned long first_frame_left = frame_tstates -
                                     machine.cpu.cyc % frame_tstates;
    unsigned long frame_end = machine.cpu.cyc + first_frame_left;
    unsigned long deadline = zx_ticks() +
                             (first_frame_left <= frame_tstates / 2u ? 1u : 2u);
    for (;;) {
        unsigned int steps = 0;
        while (machine.cpu.cyc < frame_end) {
            if (!machine.rom_present && machine.cpu.pc < ZX48_RAM_START) {
                zx_gfx_mode(0);
                say(machine.mode_plus2 ?
                    "SNAPSHOT ENTERED ROM; PLACE PLUS2.ROM IN /HOME OR /MNT/VDISK\n" :
                    machine.mode128 ?
                    "SNAPSHOT ENTERED ROM; PLACE 128.ROM IN /HOME OR /MNT/VDISK\n" :
                    "SNAPSHOT ENTERED ROM; PLACE 48.ROM IN /HOME OR /MNT/VDISK\n");
                return;
            }
            if (machine.pulse_mode && !machine.pulse_started &&
                machine.cpu.pc == 0x0556u) {
                machine.pulse_started = zx48_pulse_start(
                    &machine.pulse, machine.file, machine.tape_size,
                    machine.pulse_format, machine.cpu.cyc);
            }
            if (!fast_load_tape(&machine)) z80_step(&machine.cpu);
            if ((++steps & 1023u) == 0) {
                /* Guest IN polling consumes raw scan events while updating the
                 * held-key map. Read that map so Escape still exits ZX48 even
                 * when the guest has already polled the keyboard port. */
                unsigned char keys[ZX_KEYBOARD_STATE_BYTES];
                if (zx_keyboard_state(keys) == 0) {
                    if (keys[0] & 0x02u)
                        goto stop; /* PC set-1 scan code 0x01: Escape. */
                    unsigned char f5 = (keys[0x3fu / 8u] &
                                        (1u << (0x3fu % 8u))) != 0;
                    if (f5 && !machine.f5_held) save_snapshot(&machine, 0);
                    machine.f5_held = f5;
                    unsigned char f6 = (keys[0x40u / 8u] &
                                        (1u << (0x40u % 8u))) != 0;
                    if (f6 && !machine.f6_held) save_snapshot(&machine, 1);
                    machine.f6_held = f6;
                    unsigned char f9 = (keys[0x43u / 8u] &
                                        (1u << (0x43u % 8u))) != 0;
                    if (machine.pulse_mode && f9 && !machine.f9_held)
                        machine.pulse_started = zx48_pulse_start(
                            &machine.pulse, machine.file, machine.tape_size,
                            machine.pulse_format, machine.cpu.cyc);
                    machine.f9_held = f9;
                }
                if (zx_check_break()) goto stop;
            }
        }
        screen = machine.mode128 ?
            machine.ram128[(machine.paging & 8u) ? 7 : 5] :
            &machine.memory[ZX48_RAM_START];
        zx_gfx_load_screen(screen);
        if (machine.snapshot_notice_frames) {
            unsigned int length = 0;
            while (machine.snapshot_notice[length]) ++length;
            zx_gfx_colors(7, 0);
            zx_gfx_style(0, 0);
            zx_gfx_text_at(0, 23, machine.snapshot_notice, length, 0);
            --machine.snapshot_notice_frames;
        }
        update_beeper(&machine);
        /* INT is sampled by the CPU throughout its active window. Keep host
         * frame deadlines fixed so instruction overshoot cannot accumulate. */
        frame_end += frame_tstates;
        unsigned long now = zx_ticks();
        if (now < deadline) zx_sleep(deadline - now);
        deadline += 2;
        if (zx_ticks() > deadline + 4) deadline = zx_ticks() + 2;
    }
stop:
    zx_tone(0);
    zx_gfx_mode(0);
    say("ZX48 STOPPED\n");
}
