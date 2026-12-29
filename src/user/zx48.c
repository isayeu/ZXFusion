#include "zxos.h"
#include "z80/z80.h"
#include "zx48_tap.h"
#include "zx48_tap_stream.h"
#include "zx48_pulse.h"
#include "zx48_tzx.h"
#include "zx48_z80.h"
#include "zx48_timing.h"
#include "zx48_paging.h"
#include "zx48_fdc.h"
#include "zx48_log.h"
#include "ay_mixer.h"
#include "beeper_mixer.h"
#include "pcm_sink.h"
#include <stdint.h>

/* A Spectrum machine is a user process. No Z80 address points into the
 * kernel or into native applications. The 48K SNA image occupies 27+49152
 * bytes; its PC is stored on the emulated stack. */
enum { ZX48_RAM_START = 0x4000, ZX48_SNA_SIZE = 49179,
       ZX48_SNA128_SIZE = 131103, ZX48_SNA128_DUP_SIZE = 147487,
       ZX48_FILE_MAX = ZX_SYS_READ_MAX, ZX48_AUDIO_SAMPLES = 882,
       ZX48_AUDIO_BLOCK = 256, ZX48_BEEPER_AMPLITUDE = 8192 };

typedef struct {
    z80 cpu;
    unsigned char memory[65536];
    unsigned char ram128[8][16384];
    unsigned char rom128[4][16384];
    unsigned char file[ZX48_FILE_MAX];
    unsigned int disk_size;
    unsigned char disk_writable;
    char disk_path[64];
    zx48_fdc fdc;
    unsigned char snapshot[ZX48_SNA128_DUP_SIZE];
    zx48_tap_stream tape_stream;
    unsigned int tape_size;
    unsigned int tape_position;
    unsigned int tape_blocks_read;
    unsigned int tape_reads_failed;
    unsigned char tape_autoload;
    unsigned char tape_failed;
    zx_spectrum_input input;
    unsigned char input_mode;
    unsigned char rom_file_session;
    unsigned char exit_requested;
    unsigned char f2_held;
    unsigned char f8_held;
    unsigned char f7_held;
    unsigned char f10_held;
    unsigned char paused;
    unsigned char step_frame;
    unsigned char screen_refresh;
    zx48_pulse pulse;
    unsigned long beeper_last_edge;
    unsigned long beeper_period_sum;
    unsigned long ay_envelope_start_cyc;
    unsigned int beeper_period_count;
    unsigned int beeper_frequency;
    unsigned int tone_frequency;
    unsigned char beeper_edge_seen;
    unsigned char beeper_level;
    unsigned char beeper_levels[ZX48_AUDIO_SAMPLES];
    unsigned int beeper_sample_count;
    unsigned long beeper_sample_start;
    unsigned long beeper_sample_next;
    unsigned long beeper_sample_span;
    unsigned char rom_present;
    unsigned char mode128;
    unsigned char mode16k;
    unsigned char mode_plus2;
    unsigned char mode_plus3;
    unsigned char paging;
    unsigned char port1ffd;
    unsigned char bus_value;
    unsigned long bus_time;
    unsigned char ay_present;
    unsigned char ay_fuller;
    unsigned char ay_selected;
    unsigned char ay_registers[16];
    unsigned char pulse_mode;
    unsigned char pulse_started;
    unsigned char pulse_format;
    unsigned char f9_held;
    unsigned char f5_held;
    unsigned char f6_held;
    unsigned char f4_held;
    unsigned char full_frame;
    unsigned char snapshot_notice_frames;
    char snapshot_notice[32];
    unsigned char border;
    zx_border_full_frame border_frame;
    unsigned long border_frame_start;
    unsigned long border_sample_cycle;
    zx_beeper_mixer beeper_mixer;
    zx_ay_mixer ay_mixer;
    zx_pcm_sink ay_sink;
    int ay_pcm_state;
} zx48_machine;

static zx48_machine machine;

static unsigned int ay_clock_hz(const zx48_machine *m) {
    if (m->ay_fuller) return 1638190u;
    return m->mode128 ? 1773450u : 1750000u;
}

static const unsigned char ay_register_masks[16] = {
    0xff, 0x0f, 0xff, 0x0f, 0xff, 0x0f, 0x1f, 0xff,
    0x1f, 0x1f, 0x1f, 0xff, 0xff, 0x0f, 0xff, 0xff
};

static int ay_pcm_submit(void *context, const int16_t *samples, uint32_t count) {
    (void)context;
    return zx_pcm_write(samples, count) == (int)count ? 0 : -1;
}

static void ay_pcm_setup(zx48_machine *m) {
    if (!m->ay_present)
        for (unsigned int reg = 0; reg < 16; ++reg) m->ay_registers[reg] = 0;
    zx_ay_mixer_init(&m->ay_mixer, ay_clock_hz(m), 44100u);
    for (unsigned int reg = 0; reg < 16; ++reg)
        zx_ay_mixer_write(&m->ay_mixer, (unsigned char)reg,
                          m->ay_registers[reg]);
    zx_pcm_sink_init(&m->ay_sink, 44100u, ay_pcm_submit, m);
    m->ay_pcm_state = 0;
}

static void audio_reset(zx48_machine *m) {
    m->beeper_last_edge = 0;
    m->beeper_period_sum = 0;
    m->beeper_period_count = 0;
    m->beeper_frequency = 0;
    m->tone_frequency = 0;
    m->beeper_edge_seen = 0;
    m->beeper_level = 0;
    m->beeper_sample_count = 0;
    m->beeper_sample_start = 0;
    m->beeper_sample_next = 0;
    m->beeper_sample_span = 0;
    zx_beeper_mixer_init(&m->beeper_mixer, ZX48_BEEPER_AMPLITUDE, 0);
}

static void say(const char *text) {
    zx_size_t length = 0;
    while (text[length]) ++length;
    zx_write(text, length);
}

static void say_unsigned(const char *label, unsigned int value) {
    char message[64];
    unsigned int length = 0;
    while (label[length] && length < sizeof(message) - 12) {
        message[length] = label[length];
        ++length;
    }
    char digits[10];
    unsigned int count = 0;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value);
    while (count) message[length++] = digits[--count];
    message[length] = 0;
    say(message);
}

/* Path prompts and ZXFM launches are submitted with Enter. A snapshot can
 * resume in the very next frame, so do not let that still-held submit key become
 * Spectrum keyboard input. Wait briefly for all host keys to be released. */
static void wait_for_key_release(void) {
    unsigned char state[ZX_KEYBOARD_STATE_BYTES];
    for (unsigned int attempt = 0; attempt < 50u; ++attempt) {
        if (zx_keyboard_state(state) < 0) return;
        unsigned int pressed = 0;
        for (unsigned int i = 0; i < sizeof(state); ++i) pressed |= state[i];
        if (!pressed) return;
        zx_sleep(1);
    }
}

static uint16_t word_at(const unsigned char *data, unsigned int offset) {
    return (uint16_t)(data[offset] | ((uint16_t)data[offset + 1] << 8));
}

static bool interrupt_line(z80 *cpu) {
    const zx48_machine *m = (const zx48_machine *)cpu->userdata;
    cpu->int_data = 0xffu;
    if (m->mode_plus3)
        return zx48_plus3_frame_int_active(cpu->cyc);
    return zx48_frame_int_active(cpu->cyc, m->mode128);
}

static int plus3_special(const zx48_machine *m) {
    return m->mode_plus3 && zx48_plus3_special_paging(m->port1ffd);
}

static unsigned int ram_bank_for_slot(const zx48_machine *m, unsigned int slot) {
    if (plus3_special(m))
        return zx48_plus3_special_bank(m->port1ffd, slot);
    if (slot == 1) return 5;
    if (slot == 2) return 2;
    return m->paging & 7u;
}

static unsigned int rom_bank_for_machine(const zx48_machine *m) {
    if (m->mode_plus3)
        return zx48_plus3_rom_bank(m->paging, m->port1ffd);
    return (m->paging >> 4) & 1u;
}

/* +2A/+3 retains the last value on the ULA/video bus. CPU accesses to home
 * RAM banks 4-7 update that latch, as do display fetches; only qualified low
 * mirror ports expose it, and only while paging is unlocked. This is the
 * gate-array behavior documented by Fuse's +3 bus model. */
static void plus3_bus_transfer(zx48_machine *m, unsigned long cycle,
                               unsigned char value) {
    m->bus_value = value;
    m->bus_time = cycle;
}

static unsigned char plus3_screen_byte(const zx48_machine *m,
                                       unsigned int line,
                                       unsigned int slot) {
    unsigned int column = ((slot >> 3) << 1) | ((slot & 7u) >> 1);
    unsigned int offset;
    if (slot & 1u)
        offset = 6144u + (line >> 3) * 32u + column;
    else
        offset = ((line & 0xc0u) << 5) | ((line & 7u) << 8) |
                 ((line & 0x38u) << 2) | column;
    return m->ram128[(m->paging & 8u) ? 7 : 5][offset];
}

static void plus3_bus_sync(zx48_machine *m, unsigned long cycles) {
    unsigned long frame = ZX128_FRAME_TSTATES;
    unsigned long first = ZXPLUS3_BUS_FIRST_FETCH;
    unsigned long line_length = ZX128_LINE_TSTATES;
    unsigned long frame_number = cycles / frame;
    unsigned long local = cycles % frame;
    unsigned int line, slot;
    if (local < first) {
        if (frame_number == 0) return;
        --frame_number;
        line = ZX128_VISIBLE_LINES - 1u;
        slot = 123u;
    } else {
        local -= first;
        line = (unsigned int)(local / line_length);
        slot = (unsigned int)(local % line_length);
        if (line >= ZX128_VISIBLE_LINES) {
            line = ZX128_VISIBLE_LINES - 1u;
            slot = 123u;
        } else if (slot > 123u) {
            slot = 123u;
        } else if ((slot & 7u) > 3u) {
            slot = (slot & ~7u) + 3u;
        }
    }
    unsigned long fetch = frame_number * frame + first +
                          (unsigned long)line * line_length + slot;
    if (fetch <= m->bus_time) return;
    m->bus_value = plus3_screen_byte(m, line, slot);
    m->bus_time = fetch;
}

static unsigned char memory_read(void *context, uint16_t address) {
    zx48_machine *m = (zx48_machine *)context;
    unsigned char value;
    if (m->mode128) {
        unsigned int offset = address & 0x3fffu;
        if (address < 0x4000u) {
            value = plus3_special(m) ?
                m->ram128[zx48_plus3_special_bank(m->port1ffd, 0u)][offset] :
                m->rom128[rom_bank_for_machine(m)][offset];
        } else {
            value = m->ram128[ram_bank_for_slot(m, address >> 14)][offset];
        }
    } else if (m->mode16k && address >= 0x8000u) {
        value = 0xffu; /* Upper 32K is not fitted; reads idle open bus. */
    } else {
        value = m->memory[address];
    }
    if (m->mode_plus3 &&
        zx48_plus3_address_contended(m->paging, m->port1ffd, address))
        plus3_bus_transfer(m, m->cpu.bus_cyc, value);
    return value;
}

static void memory_write(void *context, uint16_t address, unsigned char value) {
    zx48_machine *m = (zx48_machine *)context;
    if (address < ZX48_RAM_START && !plus3_special(m)) return;
    if (m->mode128) {
        unsigned int offset = address & 0x3fffu;
        if (address < 0x4000u) {
            m->ram128[zx48_plus3_special_bank(m->port1ffd, 0u)][offset] = value;
        } else {
            m->ram128[ram_bank_for_slot(m, address >> 14)][offset] = value;
        }
    } else if (!(m->mode16k && address >= 0x8000u)) {
        m->memory[address] = value;
    }
    if (m->mode_plus3 &&
        zx48_plus3_address_contended(m->paging, m->port1ffd, address))
        plus3_bus_transfer(m, m->cpu.bus_cyc, value);
}

/* On 48K/128K machines an unattached odd I/O port sees the byte currently
 * fetched by the ULA, or 0xff while the ULA bus is idle. Two bitmap/attribute
 * pairs occupy the first four T-states of each eight-T-state group. */
static unsigned char floating_bus(const zx48_machine *m, unsigned long cycles) {
    unsigned long frame = m->mode128 ? ZX128_FRAME_TSTATES : ZX48_FRAME_TSTATES;
    unsigned long first_fetch = m->mode128 ? ZX128_DISPLAY_FETCH_START :
                                              ZX48_DISPLAY_FETCH_START;
    unsigned long line_length = m->mode128 ? ZX128_LINE_TSTATES : ZX48_LINE_TSTATES;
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

/* Border samples for the current frame. ZX48 records the border colour for
 * every T-state of every scanline; the host uses the left/right windows of
 * visible lines and can render top/bottom border detail per T-state. */
static unsigned int border_line_count(const zx48_machine *m) {
    return m->mode128 ? 311u : 312u;
}

static void border_fill(zx48_machine *m, unsigned long frame_start,
                        unsigned long cursor) {
    unsigned int total = border_line_count(m);
    unsigned int line_len = m->mode128 ? ZX128_LINE_TSTATES : ZX48_LINE_TSTATES;
    for (unsigned int i = 0; i < total; ++i)
        m->border_frame.lines[i] = m->border;
    for (unsigned int i = 0; i < 192u; ++i)
        m->border_frame.right[i] = m->border;
    for (unsigned int n = 0; n < total; ++n)
        for (unsigned int t = 0; t < line_len; ++t)
            m->border_frame.scan[n * ZX_BORDER_SCAN_STRIDE + t] = m->border;
    m->border_frame_start = frame_start;
    m->border_sample_cycle = cursor;
}

static void border_sample_until(zx48_machine *m, unsigned long target) {
    unsigned long frame_len = m->mode128 ? ZX128_FRAME_TSTATES : ZX48_FRAME_TSTATES;
    unsigned long line_len = m->mode128 ? ZX128_LINE_TSTATES : ZX48_LINE_TSTATES;
    unsigned long frame_start = m->border_frame_start;
    unsigned long frame_end = frame_start + frame_len;
    if (target > frame_end) target = frame_end;
    if (target <= m->border_sample_cycle) return;
    unsigned long rel_cursor = m->border_sample_cycle - frame_start;
    unsigned long rel_target = target - frame_start;
    unsigned int total = border_line_count(m);
    unsigned int first_display = m->mode128 ? ZX128_DISPLAY_LINE : ZX48_DISPLAY_LINE;
    unsigned long line_index = rel_cursor / line_len + 1u;
    unsigned long last_line = rel_target / line_len;
    if (last_line >= total) last_line = total - 1u;
    while (line_index <= last_line) {
        m->border_frame.lines[line_index] = m->border;
        ++line_index;
    }
    unsigned long base_right = (unsigned long)first_display * line_len + 128ul;
    if (rel_target >= base_right) {
        unsigned long d_start = 0;
        if (rel_cursor >= base_right)
            d_start = (rel_cursor - base_right) / line_len + 1u;
        unsigned long d_end = (rel_target - base_right) / line_len;
        if (d_end >= 192u) d_end = 191u;
        while (d_start <= d_end && d_start < 192u) {
            m->border_frame.right[d_start] = m->border;
            ++d_start;
        }
    }
    unsigned long scan_first = rel_cursor / line_len;
    unsigned long scan_last = rel_target / line_len;
    if (scan_last >= total) scan_last = total - 1u;
    for (unsigned long n = scan_first; n <= scan_last; ++n) {
        unsigned long start = n * line_len;
        unsigned long end = start + line_len;
        unsigned long lo = rel_cursor + 1u;
        if (lo < start) lo = start;
        unsigned long hi = rel_target;
        if (hi >= end) hi = end - 1u;
        for (unsigned long r = lo; r <= hi; ++r)
            m->border_frame.scan[n * ZX_BORDER_SCAN_STRIDE + (r - start)] =
                m->border;
    }
    m->border_sample_cycle = target;
}

/* The audio frame follows the emulated CPU timeline: 882 samples per 50 Hz
 * frame, with each sample taken at its T-state position.  Bit 4 writes fill
 * the old level up to their exact bus cycle and the new level afterwards. */
static void beeper_audio_begin(zx48_machine *m, unsigned long frame_start,
                               unsigned long frame_tstates) {
    m->beeper_sample_start = frame_start;
    m->beeper_sample_span = frame_tstates;
    m->beeper_sample_count = 0;
    m->beeper_sample_next = frame_start;
}

static void beeper_sample_until(zx48_machine *m, unsigned long target) {
    if (!m->beeper_sample_span || m->ay_pcm_state < 0) return;
    unsigned long frame_end = m->beeper_sample_start + m->beeper_sample_span;
    if (target > frame_end) target = frame_end;
    while (m->beeper_sample_count < ZX48_AUDIO_SAMPLES &&
           m->beeper_sample_next <= target) {
        m->beeper_levels[m->beeper_sample_count++] = m->beeper_level & 1u;
        m->beeper_sample_next = m->beeper_sample_start +
            (unsigned long)m->beeper_sample_count * m->beeper_sample_span /
            ZX48_AUDIO_SAMPLES;
    }
}

/* ULA contention for the standard Spectrum memory map. The Ferranti ULA
 * steals the contended RAM bus during the 192 visible lines; each
 * eight-T-state group uses the NMOS delay pattern 6,5,4,3,2,1,0,0. The
 * Amstrad gate array contends high banks 4-7 with the 1,0,7,6,5,4,3,2
 * pattern and a 129-T-state window. The callback is optional in the generic
 * Z80 core, so host reference tests retain an uncontended model. */
static unsigned int memory_contention(z80 *cpu, uint16_t address, bool write) {
    (void)write;
    zx48_machine *m = (zx48_machine *)cpu->userdata;
    if (m->mode_plus3) {
        if (!zx48_plus3_address_contended(m->paging, m->port1ffd, address))
            return 0;
        return zx48_plus3_contention_delay(cpu->bus_cyc);
    }
    unsigned int contended = address >= 0x4000u && address < 0x8000u;
    if (m->mode128 && address >= 0xc000u)
        contended = (m->paging & 7u) & 1u;
    if (!contended) return 0;
    return zx48_ula_contention_delay(cpu->bus_cyc, m->mode128);
}

/* Even-port I/O shares the ULA bus during the visible display interval. The
 * Z80 core keeps the nominal I/O time in its opcode table; this callback adds
 * only the phase-dependent stolen T-states before the device operation. */
static unsigned int io_contention(z80 *cpu, uint16_t port, bool write) {
    (void)write;
    zx48_machine *m = (zx48_machine *)cpu->userdata;
    if (m->mode_plus3) return 0; /* Gate array contends MREQ, not IORQ. */
    if (port & 1u) return 0;
    return zx48_ula_contention_delay(cpu->bus_cyc, m->mode128);
}

static int ay_register_port(const zx48_machine *m, uint16_t port) {
    if (m->ay_fuller) return (port & 0xffu) == 0x3fu;
    return (port & 0xc002u) == 0xc000u;
}

static int ay_data_port(const zx48_machine *m, uint16_t port) {
    if (m->ay_fuller) return (port & 0xffu) == 0x5fu;
    return (port & 0xc002u) == 0x8000u;
}

static unsigned char fuller_joystick(const zx48_machine *m) {
    unsigned char value = 0xffu;
    unsigned char controls = m->input.controls;
    if (controls & ZX_GAME_FIRE) value &= (unsigned char)~0x80u;
    if (controls & ZX_GAME_RIGHT) value &= (unsigned char)~0x10u;
    if (controls & ZX_GAME_LEFT) value &= (unsigned char)~0x08u;
    if (controls & ZX_GAME_DOWN) value &= (unsigned char)~0x04u;
    if (controls & ZX_GAME_UP) value &= (unsigned char)~0x02u;
    return value;
}

static unsigned char port_read(z80 *cpu, uint16_t port) {
    zx48_machine *m = (zx48_machine *)cpu->userdata;
    if (m->ay_present) {
        if (ay_register_port(m, port))
            return (unsigned char)(m->ay_selected & 15u);
        if (ay_data_port(m, port))
            return m->ay_registers[m->ay_selected & 15u];
        if (m->ay_fuller && (port & 0xffu) == 0x7fu)
            return fuller_joystick(m);
    }
    /* A +3 exposes the uPD765A status register at 0x2FFD and its data
     * register at 0x3FFD. Boot setup installs the controller before execution;
     * the uninitialised fallback keeps such reads off the floating bus. */
    if (m->mode_plus3 && zx48_plus3_fdc_port(port)) {
        if (!m->fdc.controller) return 0xffu;
        return (port & 0x1000u) ? zx48_fdc_read_data(&m->fdc) :
                                  zx48_fdc_status(&m->fdc);
    }
    if (m->mode_plus3) {
        if (zx48_plus3_bus_port(port)) {
            if (m->paging & 0x20u) return 0xffu;
            plus3_bus_sync(m, cpu->bus_cyc);
            return (unsigned char)(m->bus_value | 1u);
        }
    } else if ((port & 1u) && (port & 0xe0u)) {
        return floating_bus(m, cpu->bus_cyc);
    }
    int value = zx_spectrum_input_read(&m->input, port);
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
    if (m->mode_plus3 && zx48_plus3_fdc_port(port)) {
        if (m->fdc.controller && (port & 0x1000u))
            zx48_fdc_write_data(&m->fdc, value);
        return;
    }
    if (m->ay_present) {
        if (ay_register_port(m, port))
            m->ay_selected = value & 15u;
        else if (ay_data_port(m, port)) {
            unsigned int reg = m->ay_selected & 15u;
            m->ay_registers[reg] = value & ay_register_masks[reg];
            zx_ay_mixer_write(&m->ay_mixer, (unsigned char)reg,
                              m->ay_registers[reg]);
            if (reg == 13) m->ay_envelope_start_cyc = cpu->cyc;
        }
    }
    if (m->mode_plus3 && zx48_plus3_1ffd_port(port) &&
        !(m->paging & 0x20u)) {
        m->port1ffd = value;
    } else if (m->mode128 && (port & 0x8002u) == 0 &&
               (!m->mode_plus3 || zx48_plus3_7ffd_port(port)) &&
               !(m->paging & 0x20u)) {
        if (m->mode_plus3 && ((m->paging ^ value) & 8u))
            plus3_bus_sync(m, cpu->bus_cyc ? cpu->bus_cyc - 1u : 0u);
        m->paging = value & 0x3fu;
    }
    if ((port & 1u) != 0) return;
    unsigned char level = (value >> 4) & 1u;
    if (level != m->beeper_level) {
        beeper_sample_until(m, cpu->bus_cyc);
        if (m->beeper_edge_seen) {
            unsigned long period = cpu->bus_cyc - m->beeper_last_edge;
            if (period >= 88 && period <= 87500) {
                m->beeper_period_sum += period;
                ++m->beeper_period_count;
            }
        }
        m->beeper_last_edge = cpu->bus_cyc;
        m->beeper_edge_seen = 1;
        m->beeper_level = level;
    }
    unsigned char border = value & 7u;
    if (border != m->border) {
        border_sample_until(m, cpu->bus_cyc);
        m->border = border;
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
    if (!m->ay_present) return 0;
    unsigned int best_level = 0;
    unsigned int best_frequency = 0;
    unsigned int noise_period = m->ay_registers[6] & 0x1fu;
    if (!noise_period) noise_period = 1;
    unsigned int noise_frequency = ay_clock_hz(m) / (16u * noise_period);
    unsigned int mixer = m->ay_registers[7];
    unsigned int envelope_level = ay_envelope_level(m);
    for (unsigned int channel = 0; channel < 3; ++channel) {
        unsigned int tone_enabled = (mixer & (1u << channel)) == 0;
        unsigned int noise_enabled = (mixer & (1u << (channel + 3u))) == 0;
        if (!tone_enabled && !noise_enabled) continue;
        unsigned int amplitude = m->ay_registers[8 + channel];
        unsigned int level = (amplitude & 0x10u) ? envelope_level :
                             (amplitude & 15u);
        if (!level || level <= best_level) continue;
        unsigned int frequency = 0;
        if (tone_enabled) {
            unsigned int period = m->ay_registers[2 * channel] |
                                  ((unsigned int)m->ay_registers[2 * channel + 1] << 8);
            if (!period) period = 1;
            frequency = ay_clock_hz(m) / (16u * period);
        } else if (noise_enabled) {
            /* The PC speaker backend cannot mix a true LFSR noise stream;
             * use the AY noise clock as the closest audible fallback. */
            frequency = noise_frequency;
        }
        if (frequency < 20u || frequency > 20000u) continue;
        best_level = level;
        best_frequency = frequency;
    }
    return best_frequency;
}

static int render_audio_frame(zx48_machine *m) {
    int16_t ay[ZX48_AUDIO_BLOCK];
    int16_t pcm[ZX48_AUDIO_BLOCK];
    while (m->beeper_sample_count < ZX48_AUDIO_SAMPLES)
        m->beeper_levels[m->beeper_sample_count++] = m->beeper_level & 1u;
    unsigned int offset = 0;
    while (offset < ZX48_AUDIO_SAMPLES) {
        unsigned int block = ZX48_AUDIO_SAMPLES - offset;
        if (block > ZX48_AUDIO_BLOCK) block = ZX48_AUDIO_BLOCK;
        for (unsigned int i = 0; i < block; ++i)
            pcm[i] = zx_beeper_mixer_sample(&m->beeper_mixer,
                                            m->beeper_levels[offset + i]);
        if (m->ay_present) {
            zx_ay_mixer_render(&m->ay_mixer, ay, block);
            for (unsigned int i = 0; i < block; ++i)
                pcm[i] = zx_pcm_add_saturating(pcm[i], ay[i]);
        }
        if (zx_pcm_sink_submit(&m->ay_sink, pcm, block) != 0) return -1;
        offset += block;
    }
    return 0;
}

static void update_audio(zx48_machine *m) {
    unsigned int frequency = 0;
    unsigned long frame_tstates = m->mode128 ? ZX128_FRAME_TSTATES :
                                  ZX48_FRAME_TSTATES;
    if (m->beeper_period_count && m->beeper_period_sum) {
        unsigned long half_period = m->beeper_period_sum /
                                    m->beeper_period_count;
        if (half_period) frequency = (unsigned int)(
            (m->mode128 ? 3546900ul : 3500000ul) / (2ul * half_period));
        if (frequency < 20 || frequency > 20000) frequency = 0;
    } else if (m->beeper_frequency && m->beeper_edge_seen &&
               m->cpu.cyc - m->beeper_last_edge < 2ul * frame_tstates) {
        frequency = m->beeper_frequency;
    }
    m->beeper_frequency = frequency;
    if (m->paused) {
        if (m->tone_frequency && zx_tone(0) == 0) m->tone_frequency = 0;
        m->beeper_period_sum = 0;
        m->beeper_period_count = 0;
        return;
    }
    if (m->ay_pcm_state >= 0) {
        if (render_audio_frame(m) == 0) {
            m->ay_pcm_state = 1;
            if (m->tone_frequency && zx_tone(0) == 0) m->tone_frequency = 0;
            m->beeper_period_sum = 0;
            m->beeper_period_count = 0;
            return;
        }
        m->ay_pcm_state = -1;
    }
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
    m->screen_refresh = 1;
}

static void save_snapshot(zx48_machine *m, int z80_format) {
    if (!z80_format && (m->mode_plus3 || m->mode16k)) {
        snapshot_notice(m, m->mode16k ? "SAVE FAILED: 16K SNA UNSUPPORTED" :
                        "SAVE FAILED: +3 SNA SNAPSHOT UNSUPPORTED");
        return;
    }
    unsigned int length = z80_format ?
        zx48_save_z80_mode(m->snapshot, sizeof(m->snapshot), m->memory,
                           m->ram128, &m->cpu, m->border, m->mode128,
                           m->mode_plus2, m->mode16k, m->mode_plus3,
                           m->port1ffd, m->ay_present, m->ay_fuller,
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
    m->cpu.memory_wait = memory_contention;
    m->cpu.io_wait = io_contention;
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
    m->ay_present = 1;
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

static unsigned int zx48_text_length(const char *text) {
    unsigned int length = 0;
    while (text[length]) ++length;
    return length;
}

static int zx48_keyword_code(const char *text, unsigned int remaining,
                             unsigned char *code, unsigned int *length) {
    static const char *const names[91] = {
        [0x00]="RND", [0x01]="INKEY$", [0x02]="PI", [0x03]="FN",
        [0x04]="POINT", [0x05]="SCREEN$", [0x06]="ATTR", [0x07]="AT",
        [0x08]="TAB", [0x09]="VAL$", [0x0a]="CODE", [0x0b]="VAL",
        [0x0c]="LEN", [0x0d]="SIN", [0x0e]="COS", [0x0f]="TAN",
        [0x10]="ASN", [0x11]="ACS", [0x12]="ATN", [0x13]="LN",
        [0x14]="EXP", [0x15]="INT", [0x16]="SQR", [0x17]="SGN",
        [0x18]="ABS", [0x19]="PEEK", [0x1a]="IN", [0x1b]="USR",
        [0x1c]="STR$", [0x1d]="CHR$", [0x1e]="NOT", [0x1f]="BIN",
        [0x20]="OR", [0x21]="AND", [0x22]="<=", [0x23]=">=",
        [0x24]="<>", [0x25]="LINE", [0x26]="THEN", [0x27]="TO",
        [0x28]="STEP", [0x29]="DEF FN", [0x2a]="CAT", [0x2b]="FORMAT",
        [0x2c]="MOVE", [0x2d]="ERASE", [0x2e]="OPEN #", [0x2f]="CLOSE #",
        [0x30]="MERGE", [0x31]="VERIFY", [0x32]="BEEP", [0x33]="CIRCLE",
        [0x34]="INK", [0x35]="PAPER", [0x36]="FLASH", [0x37]="BRIGHT",
        [0x38]="INVERSE", [0x39]="OVER", [0x3a]="OUT", [0x3b]="LPRINT",
        [0x3c]="LLIST", [0x3d]="STOP", [0x3e]="READ", [0x3f]="DATA",
        [0x40]="RESTORE", [0x41]="NEW", [0x42]="BORDER", [0x43]="CONTINUE",
        [0x44]="DIM", [0x45]="REM", [0x46]="FOR", [0x47]="GO TO",
        [0x48]="GO SUB", [0x49]="INPUT", [0x4a]="LOAD", [0x4b]="LIST",
        [0x4c]="LET", [0x4d]="PAUSE", [0x4e]="NEXT", [0x4f]="POKE",
        [0x50]="PRINT", [0x51]="PLOT", [0x52]="RUN", [0x53]="SAVE",
        [0x54]="RANDOMIZE", [0x55]="IF", [0x56]="CLS", [0x57]="DRAW",
        [0x58]="CLEAR", [0x59]="RETURN", [0x5a]="COPY"
    };
    unsigned int best = 0;
    unsigned char best_code = 0;
    for (unsigned int i = 0; i < 91; ++i) {
        if (!names[i]) continue;
        unsigned int n = zx48_text_length(names[i]);
        if (n <= best || n > remaining) continue;
        unsigned int j = 0;
        while (j < n) {
            char a = text[j], b = names[i][j];
            if (a >= 'a' && a <= 'z') a -= 'a' - 'A';
            if (a != b) break;
            ++j;
        }
        if (j == n) { best = n; best_code = (unsigned char)(0xa5 + i); }
    }
    if (!best) return 0;
    *code = best_code; *length = best;
    return 1;
}

static unsigned int zx48_append_integer(unsigned char *out, unsigned int offset,
                                        long long value) {
    unsigned long long magnitude = value < 0 ? (unsigned long long)(-value) :
                                   (unsigned long long)value;
    if (value < 0) out[offset++] = '-';
    char digits[24]; unsigned int count = 0;
    do { digits[count++] = (char)('0' + magnitude % 10); magnitude /= 10; }
    while (magnitude);
    for (unsigned int i = count; i > 0; --i) out[offset++] = (unsigned char)digits[i - 1];
    out[offset++] = 0x0e;
    if (value >= -32768 && value <= 32767) {
        int v = (int)value; out[offset++] = 0; out[offset++] = (unsigned char)v;
        out[offset++] = (unsigned char)(v >> 8); out[offset++] = 0; out[offset++] = 0;
    } else {
        out[offset++] = 0; out[offset++] = 0; out[offset++] = 0; out[offset++] = 0; out[offset++] = 0;
    }
    return offset;
}

static int zx48_tokenize_basic(const unsigned char *source, unsigned int size,
                               unsigned char *output, unsigned int capacity,
                               unsigned int *payload_size) {
    unsigned int in = 0, out = 0;
    while (in < size) {
        while (in < size && (source[in] == '\r' || source[in] == '\n')) ++in;
        if (in == size) break;
        unsigned int number = 0, digits = 0;
        while (in < size && source[in] >= '0' && source[in] <= '9') {
            number = number * 10u + source[in++] - '0'; ++digits;
        }
        if (!digits || number > 9999 || in >= size) return -1;
        unsigned int start = out; out += 4; if (out >= capacity) return -1;
        int quoted = 0, remark = 0;
        while (in < size && source[in] != '\r' && source[in] != '\n') {
            if (source[in] == '"') { if (out >= capacity) return -1; output[out++] = source[in++]; quoted = !quoted; continue; }
            if (!quoted && !remark) {
                unsigned char code; unsigned int length;
                if (zx48_keyword_code((const char *)source + in, size - in, &code, &length)) {
                    if (out >= capacity) return -1;
                    output[out++] = code;
                    in += length;
                    if (code == 0xea) remark = 1;
                    continue;
                }
                if (source[in] >= '0' && source[in] <= '9') {
                    long long value = 0;
                    while (in < size && source[in] >= '0' && source[in] <= '9') {
                        value = value * 10 + source[in++] - '0';
                        if (value > 32767) value = 32767;
                    }
                    out = zx48_append_integer(output, out, value); if (out >= capacity) return -1; continue;
                }
            }
            if (out >= capacity) return -1;
            unsigned char ch = source[in++];
            if (ch >= 'a' && ch <= 'z' && !quoted && !remark) ch -= 'a' - 'A';
            output[out++] = ch;
        }
        if (in < size) while (in < size && (source[in] == '\r' || source[in] == '\n')) ++in;
        if (out >= capacity) return -1;
        output[out++] = 0x0d;
        output[start] = (unsigned char)(number >> 8); output[start + 1] = (unsigned char)number;
        unsigned int length = out - start - 4;
        output[start + 2] = (unsigned char)length; output[start + 3] = (unsigned char)(length >> 8);
    }
    if (!out) return -1;
    *payload_size = out;
    return 0;
}

/* Turn a raw or textual Spectrum BASIC listing into the two standard TAP
 * blocks expected by the ROM loader. */
static int prepare_bas_tape(zx48_machine *m, const char *path) {
    int size = zx_read_file(path, (char *)m->file, sizeof(m->file));
    if (size <= 0) return -1;
    int looks_like_basic_tap = size >= 21 && (unsigned char)m->file[0] == 19 &&
                               (unsigned char)m->file[2] == 0 &&
                               (unsigned char)m->file[3] == 0;
    if (looks_like_basic_tap &&
        zx48_tap_validate(m->file, (unsigned int)size) == ZX48_TAP_OK) {
        if ((unsigned int)size > sizeof(m->snapshot)) return -1;
        for (unsigned int i = 0; i < (unsigned int)size; ++i)
            m->snapshot[i] = m->file[i];
        return size;
    }
    unsigned int first = 0;
    while (first < (unsigned int)size &&
           (m->file[first] == ' ' || m->file[first] == '\t' ||
            m->file[first] == '\r' || m->file[first] == '\n')) ++first;
    if (first >= (unsigned int)size) return -1;
    unsigned int raw_size = (unsigned int)size;
    if (m->file[first] >= '0') {
        unsigned int tokenized = 0;
        if (zx48_tokenize_basic((unsigned char *)m->file + first,
                                (unsigned int)size - first, m->snapshot + 64,
                                sizeof(m->snapshot) - 64, &tokenized) < 0) return -2;
        for (unsigned int i = 0; i < tokenized; ++i) m->file[i] = m->snapshot[64 + i];
        raw_size = tokenized;
    }
    /* Some exporters append Spectrum's two-byte end marker after the last
     * tokenized line. It is not part of the BASIC data block; leaving it in
     * makes ROM BASIC execute a phantom line 0 and report `0:1`. */
    while (raw_size >= 2 && m->file[raw_size - 1] == 0 &&
           m->file[raw_size - 2] == 0) raw_size -= 2;
    /* A BASIC header (19 bytes) plus data block (payload + 2 bytes) is
     * comfortably below the snapshot scratch buffer for normal listings. */
    unsigned int payload = raw_size;
    unsigned int total = 2 + 19 + 2 + payload + 2;
    if (total > sizeof(m->snapshot) || payload > 65533u) return -1;
    unsigned char *out = m->snapshot;
    unsigned char header[19] = {0, 0, 'R', 'O', 'M', ' ', 'B', 'A', 'S', ' ',
                                ' ', ' ', ' ', ' ', ' ', 0, 0, 0, 0};
    header[12] = (unsigned char)payload;
    header[13] = (unsigned char)(payload >> 8);
    header[14] = 0;
    header[15] = 0;
    header[16] = 0;
    header[17] = 0;
    header[18] = 0;
    for (unsigned int i = 0; i < 18; ++i) header[18] ^= header[i];
    out[0] = 19; out[1] = 0;
    for (unsigned int i = 0; i < 19; ++i) out[2 + i] = header[i];
    unsigned int offset = 21;
    unsigned int data_length = payload + 2;
    out[offset] = (unsigned char)data_length;
    out[offset + 1] = (unsigned char)(data_length >> 8);
    out[offset + 2] = 0xff;
    for (unsigned int i = 0; i < payload; ++i)
        out[offset + 3 + i] = m->file[i];
    unsigned char parity = 0xff;
    for (unsigned int i = 0; i < payload; ++i) parity ^= m->file[i];
    out[offset + 3 + payload] = parity;
    return (int)(offset + 3 + payload + 1);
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

static void store_rom_plus3(zx48_machine *m) {
    for (unsigned int bank = 0; bank < 4; ++bank)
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

static int load_rom_plus3_path(zx48_machine *m, const char *path) {
    int size = zx_read_file(path, (char *)m->file, 65537);
    if (size != 65536) return 0;
    store_rom_plus3(m);
    return 1;
}

/* A direct .ROM path identifies the Spectrum model by its exact image size. */
static int load_rom_auto_path(zx48_machine *m, const char *path) {
    int size = zx_read_file(path, (char *)m->file, 65537);
    if (size == 16384) {
        store_rom48(m);
        return 48;
    }
    if (size == 32768) {
        store_rom128(m);
        return 128;
    }
    if (size == 65536) {
        store_rom_plus3(m);
        return 3;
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

static int load_optional_rom_plus3(zx48_machine *m) {
    static const char *paths[] = {"/HOME/PLUS3.ROM", "/MNT/VDISK/PLUS3.ROM"};
    for (unsigned int path = 0; path < 2; ++path)
        if (load_rom_plus3_path(m, paths[path])) return 1;
    return 0;
}

static int path_prefix_ci(const char *path, const char *prefix) {
    unsigned int i = 0;
    for (; prefix[i]; ++i) {
        char ch = path[i];
        if (!ch) return 0;
        if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        if (ch != prefix[i]) return 0;
    }
    return 1;
}

static int path_is_read_only(const char *path) {
    return path_prefix_ci(path, "/MNT/VDISK") ||
           path_prefix_ci(path, "/VDISK");
}

static int load_disk_image(zx48_machine *m, const char *path) {
    int size = zx_read_file(path, (char *)m->file, sizeof(m->file));
    if (size <= 0) return 0;
    int read_only = path_is_read_only(path);
    zx48_fdc_init(&m->fdc, m->file, (unsigned int)size, read_only);
    if (!m->fdc.present) return 0;
    m->disk_size = (unsigned int)size;
    m->disk_writable = (unsigned char)!read_only;
    unsigned int i = 0;
    while (path[i] && i < sizeof(m->disk_path) - 1u) {
        m->disk_path[i] = path[i];
        ++i;
    }
    m->disk_path[i] = 0;
    return 1;
}

static int command_is(const char *path, const char *command) {
    unsigned int i = 0;
    while (command[i] && path[i]) {
        char ch = path[i];
        if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        if (ch != command[i]) return 0;
        ++i;
    }
    return command[i] == 0 && path[i] == 0;
}

static void resolve_rom_file_fallback(char path[64]) {
    int has_slash = 0;
    unsigned int length = 0;
    while (path[length]) {
        if (path[length] == '/') has_slash = 1;
        ++length;
    }
    if (has_slash || length == 0 || length >= 64 - 10) return;
    int fd = zx_file_open(path, ZX_O_READ);
    if (fd >= 0) {
        zx_file_close(fd);
        return;
    }
    static const char prefix[] = "/MNT/VDISK/";
    char candidate[64];
    unsigned int used = 0;
    while (prefix[used]) {
        candidate[used] = prefix[used];
        ++used;
    }
    for (unsigned int i = 0; i <= length; ++i) candidate[used + i] = path[i];
    fd = zx_file_open(candidate, ZX_O_READ);
    if (fd < 0) return;
    zx_file_close(fd);
    for (unsigned int i = 0; i <= used + length; ++i) path[i] = candidate[i];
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

/* Submit a tokenized direct command only after NEW has initialized RAM and
 * the original 48K ROM reaches its editor. Skip CALL EDITOR, not the ROM's
 * syntax checker or LOAD implementation. See ROM MAIN-2 and SET-MIN. */
static void autoload_tape(zx48_machine *m) {
    if (!m->tape_autoload || m->cpu.pc != 0x12b1u) return;
    m->tape_autoload = 0;
    unsigned int line = word_at(m->memory, 0x5c59u);
    /* LOAD "" followed by the ROM RUN token.  Keeping RUN in the same
     * editor line makes direct TAP sessions deterministic and avoids relying
     * on host keyboard layout after the loader returns to BASIC. */
    static const unsigned char command[] = {
        0xef, '"', '"', ':', 0xf7, 0x0d, 0x80
    };
    if (line < 0x5ccbu || line + sizeof(command) + 32u >= m->cpu.sp ||
        m->memory[0x12b1] != 0xcd || m->memory[0x12b2] != 0x2c ||
        m->memory[0x12b3] != 0x0f || m->memory[line] != 0x0d) {
        m->tape_failed = 1; /* Unsupported ROM/editor state. */
        return;
    }
    for (unsigned int i = 0; i < sizeof(command); ++i)
        m->memory[line + i] = command[i];
    put_word(m->memory, 0x5c5b, (uint16_t)(line + 3u)); /* K-CUR */
    put_word(m->memory, 0x5c5d, (uint16_t)line);        /* CH-ADD */
    put_word(m->memory, 0x5c61, (uint16_t)(line + sizeof(command)));
    put_word(m->memory, 0x5c63, (uint16_t)(line + sizeof(command)));
    put_word(m->memory, 0x5c65, (uint16_t)(line + sizeof(command)));
    m->cpu.pc = 0x12b4u;
}

/* LD-BYTES reads DE bytes and then a checksum byte, rather than requiring
 * the physical block to have exactly that size. Preserve partial transfers
 * and VERIFY's first mismatching address. No tape signals are generated.
 * https://skoolkid.github.io/rom/asm/0556.html */
static int fast_load_tape(zx48_machine *m) {
    if (m->pulse_mode || !m->tape_size ||
        m->cpu.pc != 0x0556u) return 0;
    if (plus3_special(m)) return 0;
    /* In 128K/+2 mode this address belongs to LD-BYTES only in ROM 1.
     * On +3 it belongs to the 48K BASIC page, ROM 3.  Never consume a file
     * block while executing the +3 editor or +3 BASIC pages. */
    if (m->mode128 &&
        (m->mode_plus3 ? rom_bank_for_machine(m) != 3u :
                         !(m->paging & 0x10u))) return 0;
    /* Entry bytes shared by the bundled 48K, 128K ROM 1 and +2 ROM 1.
     * A replacement ROM must expose the same entry before it can be trapped. */
    static const unsigned char entry[] = {
        0x14, 0x08, 0x15, 0xf3, 0x3e, 0x0f, 0xd3, 0xfe,
        0x21, 0x3f, 0x05, 0xe5, 0xdb, 0xfe, 0x1f, 0xe6
    };
    for (unsigned int i = 0; i < sizeof(entry); ++i) {
        if (memory_read(m, (uint16_t)(0x0556u + i)) != entry[i]) {
            m->tape_failed = 5;
            return 1;
        }
    }
    zx48_tap_block block;
    zx48_load_event event = {
        .offset = m->tape_position, .address = m->cpu.ix,
        .requested = ((unsigned int)m->cpu.d << 8) | m->cpu.e,
        .expected_flag = m->cpu.a, .actual_flag = 256u,
        .caller = memory_read(m, m->cpu.sp) |
            ((unsigned int)memory_read(m, (uint16_t)(m->cpu.sp + 1u)) << 8),
        .verify = !m->cpu.cf, .result = "EOF"
    };
    int block_status = zx48_tap_stream_next(&m->tape_stream, &block);
    m->tape_position = m->tape_stream.position;
    if (block_status != 1) {
        /* Never fall through into the physical tape reader at EOF. */
        m->tape_failed = block_status < 0 ? 4 : 2;
        event.result = block_status < 0 ? "FILE_IO" : "EOF";
        event.remaining = event.requested;
        zx48_log_block(&event);
        return 1;
    }
    ++m->tape_blocks_read;
    event.length = block.length;
    event.actual_flag = block.bytes[0];

    z80 *cpu = &m->cpu;
    unsigned int requested = ((unsigned int)cpu->d << 8) | cpu->e;
    int load = cpu->cf;
    unsigned char parity = block.bytes[0];
    unsigned char mismatch = (unsigned char)(cpu->a ^ block.bytes[0]);
    int checksum_read = 0;
    cpu->h = parity;
    cpu->l = block.bytes[0];
    if (!mismatch) {
        unsigned int processed = 0;
        /* Even the physical block's final byte becomes data if DE asks for
         * it. The ROM then fails while waiting for the missing checksum. */
        for (; processed < requested && processed + 1u < block.length;
             ++processed) {
            uint16_t address = (uint16_t)(cpu->ix + processed);
            unsigned char value = block.bytes[processed + 1];
            parity ^= value;
            cpu->l = value;
            if (load) memory_write(m, address, value);
            else {
                mismatch = (unsigned char)(memory_read(m, address) ^ value);
                if (mismatch) break;
            }
        }
        cpu->ix = (uint16_t)(cpu->ix + processed);
        requested -= processed;
        cpu->d = (unsigned char)(requested >> 8);
        cpu->e = (unsigned char)requested;
        if (!mismatch && !requested && processed + 1u < block.length) {
            cpu->l = block.bytes[processed + 1u];
            parity ^= cpu->l;
            checksum_read = 1;
        }
        cpu->h = parity;
    }
    if (checksum_read) {
        cpu->a = parity;
        /* CP 1: undocumented X/Y bits come from the operand, not result. */
        set_flags(cpu, (unsigned char)(0x02u |
            (((unsigned char)(parity - 1u)) & 0x80u) |
            (parity == 1u ? 0x40u : 0u) |
            ((parity & 15u) == 0 ? 0x10u : 0u) |
            (parity == 0x80u ? 0x04u : 0u) |
            (parity == 0 ? 1u : 0u)));
    } else if (mismatch) {
        /* Type mismatch and VERIFY mismatch return the XOR flags. */
        unsigned char bits = mismatch;
        bits ^= bits >> 4;
        bits ^= bits >> 2;
        bits ^= bits >> 1;
        cpu->a = mismatch;
        set_flags(cpu, (unsigned char)((mismatch & 0xa8u) |
            ((bits & 1u) ? 0u : 4u)));
    } else {
        cpu->cf = 0;
        cpu->zf = 0;
    }
    if (!cpu->cf) ++m->tape_reads_failed;
    event.remaining = requested;
    event.result = checksum_read ? (cpu->cf ? "OK" : "CHECKSUM") :
        mismatch ? (event.expected_flag != event.actual_flag ? "FLAG" : "VERIFY") :
        "SHORT";
    zx48_log_block(&event);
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

/* Host controls remain available while emulated time is stopped. */
static int poll_controls(zx48_machine *m) {
    unsigned char keys[ZX_KEYBOARD_STATE_BYTES];
    int result = zx_keyboard_poll(keys);
    if (result > 0) return 1;
    if (result < 0) return 0;
    if (keys[0] & 0x02u) return 1; /* Escape */
    unsigned char f2 = (keys[0x3cu / 8u] >> (0x3cu % 8u)) & 1u;
    if (f2 && !m->f2_held && m->rom_file_session) {
        m->exit_requested = 1;
        return 1;
    }
    m->f2_held = f2;
    unsigned char f7 = (keys[0x41u / 8u] >> (0x41u % 8u)) & 1u;
    if (f7 && !m->f7_held) {
        m->paused ^= 1u;
        m->step_frame = 0;
        snapshot_notice(m, m->paused ? "PAUSED: F7 RUN / F10 FRAME" : "RUNNING");
    }
    m->f7_held = f7;
    unsigned char f10 = (keys[0x44u / 8u] >> (0x44u % 8u)) & 1u;
    if (f10 && !m->f10_held && m->paused) m->step_frame = 1;
    m->f10_held = f10;
    unsigned char f4 = (keys[0x3eu / 8u] >> (0x3eu % 8u)) & 1u;
    if (f4 && !m->f4_held) {
        unsigned int next = m->full_frame ? 0u : 3u;
        if (zx_gfx_scale(next) < 0) {
            snapshot_notice(m, "DISPLAY SCALE FAILED");
        } else {
            m->full_frame ^= 1u;
            snapshot_notice(m, m->full_frame ?
                "DISPLAY: FULL FRAME 3X" : "DISPLAY: LARGE 4X");
        }
    }
    m->f4_held = f4;
    unsigned char f8 = (keys[0x42u / 8u] >> (0x42u % 8u)) & 1u;
    if (f8 && !m->f8_held) {
        static const char *const labels[ZX_INPUT_MODE_COUNT] = {
            "INPUT: CURSOR 5/6/7/8/0",
            "INPUT: ROM CAPS + 5/6/7/8",
            "INPUT: SINCLAIR 6/7/8/9/0",
            "INPUT: SINCLAIR 1/2/3/4/5",
            "INPUT: QAOP + SPACE",
            "INPUT: KEMPSTON ONLY"
        };
        m->input_mode = (m->input_mode + 1u) % ZX_INPUT_MODE_COUNT;
        snapshot_notice(m, labels[m->input_mode]);
    }
    m->f8_held = f8;
    zx_spectrum_input_update(&m->input, keys, m->input_mode);
    unsigned char f5 = (keys[0x3fu / 8u] >> (0x3fu % 8u)) & 1u;
    if (f5 && !m->f5_held) save_snapshot(m, 0);
    m->f5_held = f5;
    unsigned char f6 = (keys[0x40u / 8u] >> (0x40u % 8u)) & 1u;
    if (f6 && !m->f6_held) save_snapshot(m, 1);
    m->f6_held = f6;
    unsigned char f9 = (keys[0x43u / 8u] >> (0x43u % 8u)) & 1u;
    if (f9 && !m->f9_held) {
        if (m->pulse_mode) {
            m->pulse_started = zx48_pulse_start(&m->pulse, m->file, m->tape_size,
                                              m->pulse_format, m->cpu.cyc);
        } else if (m->tape_stream.fd >= 3) {
            if (zx48_tap_stream_rewind(&m->tape_stream) < 0) {
                snapshot_notice(m, "TAP REWIND FAILED");
            } else {
                m->tape_position = 0;
                snapshot_notice(m, "TAP REWOUND TO FIRST BLOCK");
            }
        } else {
            snapshot_notice(m, "NO TAP FILE MOUNTED");
        }
    }
    m->f9_held = f9;
    return 0;
}

static void present_screen(zx48_machine *m) {
    const unsigned char *screen = m->mode128 ?
        m->ram128[(m->paging & 8u) ? 7 : 5] : &m->memory[ZX48_RAM_START];
    unsigned int first_line = m->mode128 ? ZX128_DISPLAY_LINE : ZX48_DISPLAY_LINE;
    unsigned int total_lines = border_line_count(m);
    unsigned int line_len = m->mode128 ? ZX128_LINE_TSTATES : ZX48_LINE_TSTATES;
    m->border_frame.first_line = first_line;
    m->border_frame.total_lines = total_lines;
    m->border_frame.line_len = line_len;
    if (zx_gfx_border_raster_full(&m->border_frame) < 0) {
        if (zx_gfx_border_raster(m->border_frame.lines, m->border_frame.right,
                                 first_line,
                                 total_lines) < 0)
            zx_gfx_border(m->border);
    }
    zx_gfx_load_screen(screen);
    if (m->snapshot_notice_frames) {
        unsigned int length = 0;
        while (m->snapshot_notice[length]) ++length;
        zx_gfx_colors(7, 0);
        zx_gfx_style(0, 0);
        zx_gfx_text_at(0, 23, m->snapshot_notice, length, 0);
        if (!m->paused) --m->snapshot_notice_frames;
    }
    m->screen_refresh = 0;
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

static void run_machine(void) {
    char path[64];
    int length = zx_get_argv_string(1, path, sizeof(path));
    int rom_file_command = 0;
    if (length > 0 && command_is(path, "ROM")) {
        int next_length = zx_get_argv_string(2, path, sizeof(path));
        if (next_length > 0) {
            length = next_length;
            rom_file_command = 1;
            resolve_rom_file_fallback(path);
        }
    }
    machine.rom_file_session = (unsigned char)rom_file_command;
    machine.exit_requested = 0;
    machine.f2_held = 0;
    say("ZX48: SPECTRUM RUNTIME (SNA, Z80, SCR, ROM)\n");
    machine.full_frame = 0;
    machine.f4_held = 0;
    machine.mode16k = 0;
    machine.mode_plus2 = 0;
    machine.mode_plus3 = 0;
    machine.paging = 0;
    machine.port1ffd = 0;
    machine.fdc.controller = 0;
    machine.fdc.present = 0;
    machine.disk_size = 0;
    machine.disk_writable = 0;
    machine.disk_path[0] = 0;
    if (length < 0) {
        say("CANNOT RECEIVE SPECTRUM FILE PATH\n");
        return;
    }
    if (length == 0) {
        say("ENTER: DEMO; ROM/ROM16/ROM128/ROMPLUS2/ROMPLUS3;\n");
        say("TAPE/TAPE128/TAPEPLUS2/TAPEPLUS3;\n");
        say("PULSE/TZX (WAVEFORM LOADING)\n");
        say("FILE PATH OR COMMAND> ");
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
    /* Explicit TAP files belong to the Spectrum ROM loader. The empty-path
     * built-in CODE demo retains its direct entry-point launch. */
    int direct_tape = length > 0 && has_extension(path, "TAP");
    int bas_tape = length > 0 && has_extension(path, "BAS");
    int tzx_mode = command_is(path, "TZX");
    int pulse_mode = command_is(path, "PULSE") || tzx_mode;
    int tape128 = command_is(path, "TAPE128");
    int tape_plus2 = command_is(path, "TAPEPLUS2");
    int tape_plus3 = command_is(path, "TAPEPLUS3");
    int mount_tape = command_is(path, "TAPE") || tape128 || tape_plus2 ||
                     tape_plus3 ||
                     pulse_mode || direct_tape || (rom_file_command && bas_tape);
    int boot16 = command_is(path, "ROM16");
    int boot128 = command_is(path, "ROM128") || tape128;
    int boot_plus2 = command_is(path, "ROMPLUS2") || tape_plus2;
    int boot_plus3 = command_is(path, "ROMPLUS3") || tape_plus3;
    int direct_rom = has_extension(path, "ROM");
    int direct_disk = has_extension(path, "DSK");
    int boot_rom = command_is(path, "ROM") || boot16 || boot128 || boot_plus2 ||
                   boot_plus3 || mount_tape || direct_rom;
    if (direct_disk) {
        if (!load_optional_rom_plus3(&machine)) {
            say("+3 ROM MISSING OR INVALID (NEED EXACTLY 65536 BYTES)\n");
            return;
        }
        if (!load_disk_image(&machine, path)) {
            say("DISK IMAGE MISSING OR NOT A VALID +3 DSK\n");
            return;
        }
        machine.mode128 = 1;
        machine.mode16k = 0;
        machine.mode_plus2 = 0;
        machine.mode_plus3 = 1;
        machine.ay_present = 1;
        machine.ay_fuller = 0;
        machine.input_mode = ZX_INPUT_ROM_CURSOR;
        init_cpu(&machine);
        say(machine.disk_writable ?
            "DISK IMAGE ATTACHED; WRITABLE\n" :
            "DISK IMAGE ATTACHED; READ-ONLY\n");
        say("+3 ROM + DISK BOOT; STARTING SPECTRUM BASIC\n");
    } else if (boot_rom) {
        int loaded;
        if (boot16) loaded = load_optional_rom(&machine);
        else if (boot_plus2) loaded = load_optional_rom_plus2(&machine);
        else if (boot_plus3) loaded = load_optional_rom_plus3(&machine);
        else if (boot128) loaded = load_optional_rom128(&machine);
        else if (direct_rom) {
            int model = load_rom_auto_path(&machine, path);
            loaded = model != 0;
            boot128 = model == 128;
            boot_plus3 = model == 3;
            /* The named bundled +2 image retains its model on direct open. */
            boot_plus2 = boot128 && plus2_rom_path(path);
        } else loaded = load_optional_rom(&machine);
        if (!loaded) {
            say(direct_rom ?
                "ROM MISSING OR INVALID (NEED 16384, 32768 OR 65536 BYTES)\n" :
                boot_plus3 ?
                "+3 ROM MISSING OR INVALID (NEED EXACTLY 65536 BYTES)\n" :
                boot_plus2 ?
                "+2 ROM MISSING OR INVALID (NEED EXACTLY 32768 BYTES)\n" :
                boot128 ?
                "128K ROM MISSING OR INVALID (NEED EXACTLY 32768 BYTES)\n" :
                "48K ROM MISSING OR INVALID (NEED EXACTLY 16384 BYTES)\n");
            return;
        }
        machine.mode128 = (unsigned char)(boot128 || boot_plus2 || boot_plus3);
        machine.mode16k = (unsigned char)boot16;
        machine.mode_plus2 = (unsigned char)boot_plus2;
        machine.mode_plus3 = (unsigned char)boot_plus3;
        machine.ay_present = machine.mode128;
        machine.ay_fuller = 0;
        machine.input_mode = direct_tape ? ZX_INPUT_CURSOR : ZX_INPUT_ROM_CURSOR;
        init_cpu(&machine);
        if (mount_tape) {
            int memory_tape = 0;
            if (rom_file_command && bas_tape) {
                int bas_size = prepare_bas_tape(&machine, path);
                if (bas_size == -2) {
                    say("TEXT BAS CANNOT BE LOADED BY ROM; USE TOKENIZED BAS OR TAP\n");
                    return;
                }
                if (bas_size < 0 || zx48_tap_stream_open_memory(&machine.tape_stream,
                        machine.snapshot, (unsigned int)bas_size, machine.file,
                        sizeof(machine.file)) < 0) {
                    say("BAS FILE INVALID OR UNREADABLE\n");
                    return;
                }
                machine.tape_size = (unsigned int)bas_size;
                memory_tape = 1;
            }
            if (!direct_tape && !memory_tape) {
                say(tzx_mode ? "TZX PATH> " : "TAP PATH> ");
                if (zx_readline(path, sizeof(path)) <= 0) return;
            }
            if (pulse_mode) {
                int tape_size = zx_read_file(path, (char *)machine.file,
                                             sizeof(machine.file));
                if (tape_size < 0 || (tzx_mode ?
                    !zx48_tzx_validate(machine.file, (unsigned int)tape_size) :
                    !zx48_tap_validate(machine.file, (unsigned int)tape_size))) {
                    say("INVALID OR UNSUPPORTED PULSE IMAGE (MAX 262144 BYTES)\n");
                    return;
                }
                machine.tape_size = (unsigned int)tape_size;
            } else if (!memory_tape) {
                if (zx48_tap_stream_open(&machine.tape_stream, path, machine.file,
                                         sizeof(machine.file)) < 0) {
                    say("TAP OPEN FAILED: INVALID, UNREADABLE OR CANCELLED\n");
                    return;
                }
                machine.tape_size = machine.tape_stream.size;
            }
            machine.pulse_mode = (unsigned char)pulse_mode;
            machine.pulse_format = tzx_mode ? ZX48_PULSE_TZX : ZX48_PULSE_TAP;
            if (direct_tape || memory_tape) {
                zx48_tap_block first;
                if (zx48_tap_stream_next(&machine.tape_stream, &first) != 1 ||
                    zx48_tap_stream_rewind(&machine.tape_stream) < 0) return;
                if (first.length == 19u && first.bytes[0] == 0 &&
                    first.bytes[1] == 3) {
                    zx48_tap_result result;
                    if (zx48_load_code_blocks(zx48_tap_stream_next, &machine.tape_stream,
                                              machine.memory, &result) != ZX48_TAP_OK) {
                        say("INVALID DIRECT CODE TAP\n");
                        return;
                    }
                    init_cpu(&machine);
                    machine.cpu.pc = result.entry;
                    machine.cpu.sp = 0xfffeu;
                    machine.cpu.interrupt_mode = 1;
                    zx48_tap_stream_close(&machine.tape_stream);
                    machine.tape_size = 0;
                } else {
                    machine.tape_autoload = 1;
                }
            }
            if (pulse_mode)
                say("TAPE PULSE/TZX MODE; USE ROM LOAD OR F9 TO RESTART\n");
            else if (!direct_tape) {
                say("TAP DIRECT FILE LOADING; F9 REWINDS FILE\n");
                say(machine.mode128 ? "SELECT TAPE LOADER IN THE ROM MENU OR USE LOAD\n" :
                                      "USE ROM LOAD OR VERIFY\n");
            }
            else
                say("TAP AUTOLOAD: DIRECT FILE BLOCKS\n");
        }
        say(boot_plus3 ? "+3 ROM BOOT; STARTING SPECTRUM BASIC\n" :
              boot_plus2 ? "+2 ROM BOOT; STARTING SPECTRUM BASIC\n" :
              boot128 ? "128K ROM BOOT; STARTING SPECTRUM BASIC\n" :
              boot16 ? "16K ROM BOOT; STARTING SPECTRUM BASIC\n" :
              "48K ROM BOOT; STARTING SPECTRUM BASIC\n");
    } else {
        int size = zx_read_file(path, (char *)machine.file, sizeof(machine.file));
        if (size < 0) {
            say("FILE UNREADABLE OR TOO LARGE (MAX 262144 BYTES)\n");
            return;
        }
        machine.ay_present = 0;
        machine.ay_fuller = 0;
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
            machine.mode16k = zx48_z80_is_16k(machine.file, (unsigned int)size);
            machine.mode_plus2 = zx48_z80_is_plus2(machine.file, (unsigned int)size);
            machine.mode_plus3 = zx48_z80_is_plus3(machine.file, (unsigned int)size);
            int status = machine.mode128 ?
                zx48_load_z80_128_mode(machine.file, (unsigned int)size,
                                       machine.ram128, &machine.cpu,
                                       &machine.border, &machine.paging,
                                       &machine.port1ffd) :
                zx48_load_z80(machine.file, (unsigned int)size,
                               machine.memory, &machine.cpu, &machine.border);
            if (status != ZX48_Z80_OK) {
                if (status == ZX48_Z80_UNSUPPORTED_MACHINE)
                    say("Z80 SNAPSHOT REQUIRES UNSUPPORTED HARDWARE\n");
                else say("INVALID Z80 SNAPSHOT\n");
                return;
            }
            machine.ay_present = zx48_z80_has_ay(machine.file, (unsigned int)size);
            machine.ay_fuller = zx48_z80_is_fuller(machine.file, (unsigned int)size);
            if (machine.ay_present) {
                machine.ay_selected = machine.file[38] & 15u;
                for (unsigned int i = 0; i < 16; ++i)
                    machine.ay_registers[i] = machine.file[39 + i] &
                                               ay_register_masks[i];
                /* Snapshots store the shape, but not envelope progress. */
                machine.ay_envelope_start_cyc = machine.cpu.cyc;
            }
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
        if (!(machine.mode_plus3 ? load_optional_rom_plus3(&machine) :
              machine.mode_plus2 ? load_optional_rom_plus2(&machine) :
              machine.mode128 ? load_optional_rom128(&machine) :
                                load_optional_rom(&machine)))
            say("ROM MISSING; RAM-ONLY SNAPSHOTS CAN STILL RUN\n");
    }
    /* A real +3 always has the uPD765A controller; media may be absent. */
    if (machine.mode_plus3 && !machine.fdc.controller)
        zx48_fdc_init(&machine.fdc, machine.file, 0, 1);
    wait_for_key_release();
    machine.bus_value = 0xffu;
    machine.bus_time = machine.cpu.cyc;
    if (zx_gfx_mode(1) < 0) {
        say("ZX BITMAP DISPLAY UNAVAILABLE\n");
        return;
    }
    zx_gfx_border(machine.border);
    const unsigned char *screen = machine.mode128 ?
        machine.ram128[(machine.paging & 8u) ? 7 : 5] :
        &machine.memory[ZX48_RAM_START];
    if (zx_gfx_load_screen(screen) < 0) return;
    audio_reset(&machine);
    ay_pcm_setup(&machine);
    if (machine.tape_size && !machine.pulse_mode) zx48_log_start(path);
    zx48_math_trace_start(path);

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
    unsigned long next_input = machine.cpu.cyc;
    border_fill(&machine, frame_end - frame_tstates, machine.cpu.cyc);
    beeper_audio_begin(&machine, frame_end - frame_tstates, frame_tstates);
emulation_loop:
    for (;;) {
        if (machine.paused) {
            while (machine.paused && !machine.step_frame) {
                if (poll_controls(&machine)) goto stop;
                if (machine.screen_refresh) present_screen(&machine);
                if (machine.paused && !machine.step_frame) zx_sleep(1);
            }
            machine.step_frame = 0;
            /* Wall time spent paused must never become a catch-up burst.
             * Keep the last host snapshot through the first input interval. */
            deadline = zx_ticks() + 2;
            next_input = machine.cpu.cyc + frame_tstates / 4u;
        }
        while (machine.cpu.cyc < frame_end) {
            /* The oracle session only needs ROM execution and its trace. Keep
             * the expensive per-T-state raster path out of that headless
             * diagnostic run; the normal interactive renderer still samples
             * every border cycle. */
            if (!rom_file_command)
                border_sample_until(&machine, machine.cpu.cyc);
            autoload_tape(&machine);
            if (machine.tape_autoload && machine.cpu.cyc > 10ul * 3500000ul)
                machine.tape_failed = 3;
            if (machine.tape_failed) goto stop;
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
            if (!fast_load_tape(&machine)) {
                unsigned int trace_pc = machine.cpu.pc;
                unsigned int trace_sp = machine.cpu.sp;
                unsigned int trace_hl = ((unsigned int)machine.cpu.h << 8) |
                                        machine.cpu.l;
                z80_step(&machine.cpu);
                zx48_math_trace_step(trace_pc, machine.cpu.pc, trace_sp, trace_hl,
                                     machine.memory, &machine.cpu);
            }
            if (machine.tape_failed) goto stop;
            if (machine.cpu.cyc >= next_input) {
                /* Four host snapshots per frame (~5 ms emulated intervals).
                 * Guest IN loops use only the decoded local snapshot. */
                next_input = machine.cpu.cyc + frame_tstates / 4u;
                if (poll_controls(&machine)) goto stop;
            }
        }
        if (!rom_file_command)
            border_sample_until(&machine, frame_end);
        beeper_sample_until(&machine, frame_end);
        present_screen(&machine);
        update_audio(&machine);
        /* INT is sampled by the CPU throughout its active window. Keep host
         * frame deadlines fixed so instruction overshoot cannot accumulate. */
        border_fill(&machine, frame_end, frame_end);
        beeper_audio_begin(&machine, frame_end, frame_tstates);
        frame_end += frame_tstates;
        unsigned long now = zx_ticks();
        if (now < deadline) zx_sleep(deadline - now);
        deadline += 2;
        if (zx_ticks() > deadline + 4) deadline = zx_ticks() + 2;
    }
stop:
    zx_tone(0);
    if (zx48_math_trace_finish() < 0)
        say("ZX48: COULD NOT WRITE /VAR/LOG/ZX48.MATH\n");
    if (!rom_file_command) zx_gfx_mode(0);
    if (zx48_log_finish(machine.cpu.pc, machine.tape_failed) < 0)
        say("ZX48: COULD NOT WRITE /VAR/LOG/ZX48.LOG\n");
    if (machine.tape_failed == 1)
        say("TAP AUTOLOAD FAILED: UNSUPPORTED ROM EDITOR STATE\n");
    else if (machine.tape_failed == 2)
        say("TAP LOAD FAILED: NO NEXT FILE BLOCK\n");
    else if (machine.tape_failed == 3)
        say("TAP AUTOLOAD FAILED: ROM STARTUP TIMEOUT\n");
    if (machine.tape_failed == 4)
        say("TAP LOAD FAILED: FILE READ ERROR\n");
    else if (machine.tape_failed == 5)
        say("TAP LOAD FAILED: UNSUPPORTED ROM LOAD ROUTINE\n");
    if (machine.tape_size && !machine.pulse_mode) {
        say_unsigned("TAP BLOCKS READ: ", machine.tape_blocks_read);
        say_unsigned("FAILED READS: ", machine.tape_reads_failed);
        say_unsigned("FILE OFFSET: ", machine.tape_position);
        say_unsigned("FILE SIZE: ", machine.tape_size);
    }
    if (machine.fdc.present && machine.disk_writable &&
        zx48_fdc_dirty(&machine.fdc) && machine.disk_path[0]) {
        if (zx_replace_file(machine.disk_path, (const char *)machine.file,
                            machine.disk_size) < 0)
            say("DISK SAVE FAILED\n");
        else
            say("DISK SAVED\n");
    }
    /* A ROM file launch is an interactive ROM session.  Stopping the
     * transient loader (Escape, Ctrl+C, or an exhausted TAP) must not return
     * to the ZX Fusion shell: the caller asked to stay in the Spectrum ROM.
     * Keep the current ROM/editor screen alive and resume from the current
     * CPU state after releasing the host key.  This is also important for a
     * BASIC program that has already returned to READY>; the shell must not
     * replace that screen with `ZX>` merely because the loader stopped. */
    if (rom_file_command && !machine.exit_requested) {
        machine.tape_failed = 0;
        machine.tape_autoload = 0;
        machine.tape_size = 0;
        wait_for_key_release();
        goto emulation_loop;
    }
    say("ZX48 STOPPED\n");
}

void zx_main(void) {
    machine.tape_stream.fd = -1;
    run_machine();
    zx48_tap_stream_close(&machine.tape_stream);
}
