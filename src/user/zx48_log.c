#include "zx48_log.h"
#include "zxos.h"

enum { EVENT_LIMIT = 32, LOG_CAPACITY = 8192 };
static zx48_load_event events[EVENT_LIMIT];
static char source[64], output[LOG_CAPACITY];
static unsigned int total, count, used, stopped, final_pc, failure;
static unsigned long started;
static int enabled, write_failed;
/* Keep the trace below the fixed user-app BSS/stack boundary.  Checkpoints
 * below preserve the captured prefix even if a session is interrupted. */
enum { MATH_TRACE_CAPACITY = 1048576 };
static char math_output[MATH_TRACE_CAPACITY];
static unsigned int math_used, math_flushed, math_records;
static int math_file_fd = -1;
static int math_file_fallback;
static unsigned int math_operation;
static int math_deep;
static int math_deep_active;
static int math_add_active;
static int math_mul_active;
static int math_enabled, math_write_failed;
static unsigned char math_prev_ram[0x200];
static int math_prev_valid;

static int math_is_fp_operator(unsigned int address) {
    return address == 0x300fu || address == 0x3014u ||
           address == 0x30cau || address == 0x31afu ||
           address == 0x3297u || address == 0x346au ||
           address == 0x36afu;
}

static int math_path_contains(const char *path, const char *token) {
    for (unsigned int i = 0; path[i]; ++i) {
        unsigned int j = 0;
        while (token[j] && path[i + j]) {
            unsigned char left = (unsigned char)path[i + j];
            unsigned char right = (unsigned char)token[j];
            if (left >= 'a' && left <= 'z') left = (unsigned char)(left - 'a' + 'A');
            if (right >= 'a' && right <= 'z') right = (unsigned char)(right - 'a' + 'A');
            if (left != right) break;
            ++j;
        }
        if (!token[j]) return 1;
    }
    return 0;
}

static unsigned int math_operation_from_path(const char *path) {
    /* A per-function oracle session is named ROMMATH-SIN.TAP, etc.  The
     * legacy aggregate ROMMATH.TAP intentionally remains operation 0. */
    for (unsigned int i = 0; path[i]; ++i) {
        const char *name = path + i;
        unsigned char a = (unsigned char)name[0] & 0xdfu;
        unsigned char b = (unsigned char)name[1] & 0xdfu;
        unsigned char c = (unsigned char)name[2] & 0xdfu;
        if (a == 'S' && b == 'I' && c == 'N') return 1;
        if (a == 'C' && b == 'O' && c == 'S') return 2;
        if (a == 'T' && b == 'A' && c == 'N') return 3;
        if (a == 'A' && b == 'T' && c == 'N') return 4;
        if (a == 'L' && b == 'N') return 5;
        if (a == 'E' && b == 'X' && c == 'P') return 6;
        if (a == 'A' && b == 'D' && c == 'D') return 7;
        if (a == 'M' && b == 'U' && c == 'L') return 8;
        if (a == 'D' && b == 'I' && c == 'V') return 9;
        if (a == 'S' && b == 'Q' && c == 'R') return 10;
        if (a == 'A' && b == 'S' && c == 'N') return 11;
        if (a == 'A' && b == 'C' && c == 'S') return 12;
        if (a == 'P' && b == 'O' && c == 'W') return 13;
    }
    if (math_path_contains(path, "DECTOFP")) return 14;
    return 0;
}

static int math_write_file(void) {
    /* Open HOME once and append only bytes added since the previous flush.
     * Replacing the complete growing trace on every checkpoint made total
     * FAT traffic quadratic and stalled long ROM math before its series. */
    if (math_file_fallback)
        return zx_replace_file("/HOME/ZX48.MATH", math_output, math_used);
    if (math_file_fd < 0) {
        math_file_fd = zx_file_open("/HOME/ZX48.MATH",
                                    ZX_O_WRITE | ZX_O_CREATE | ZX_O_TRUNC);
        if (math_file_fd < 0) {
            math_file_fallback = 1;
            return zx_replace_file("/HOME/ZX48.MATH", math_output, math_used);
        }
    }
    while (math_flushed < math_used) {
        unsigned int remaining = math_used - math_flushed;
        unsigned int request = remaining > ZX_FILE_IO_MAX
            ? ZX_FILE_IO_MAX : remaining;
        int written = zx_file_write(math_file_fd,
                                    math_output + math_flushed, request);
        if (written <= 0) return -1;
        math_flushed += (unsigned int)written;
    }
    math_used = 0;
    math_flushed = 0;
    return 0;
}

static void text(const char *s) {
    while (*s && used < sizeof(output)) output[used++] = *s++;
}

static void number(unsigned long value, unsigned int base) {
    char digits[32];
    unsigned int n = 0;
    do {
        digits[n++] = "0123456789ABCDEF"[value % base];
        value /= base;
    } while (value);
    while (n && used < sizeof(output)) output[used++] = digits[--n];
}

static void field(const char *name, unsigned int value, unsigned int base) {
    text(name);
    if (base == 16) text("0x");
    number(value, base);
}

static void flush(void) {
    if (!enabled || write_failed) return;
    used = 0;
    text("ZX48 direct TAP load; latest session, last 32 reads\nfile=");
    text(source);
    text("\nstart_tick="); number(started, 10);
    text(stopped ? " state=stopped" : " state=running");
    field(" reads=", total, 10);
    if (stopped) {
        field(" pc=", final_pc, 16);
        field(" failure=", failure, 10);
    }
    text("\n");
    for (unsigned int n = total - count; n < total; ++n) {
        const zx48_load_event *e = &events[n % EVENT_LIMIT];
        field("read=", n + 1u, 10);
        text(e->verify ? " VERIFY" : " LOAD");
        field(" offset=", e->offset, 10);
        field(" size=", e->length, 10);
        field(" ix=", e->address, 16);
        field(" de=", e->requested, 10);
        field(" left=", e->remaining, 10);
        field(" want=", e->expected_flag, 16);
        field(" got=", e->actual_flag, 16);
        field(" caller=", e->caller, 16);
        text(" result="); text(e->result); text("\n");
    }
    if (zx_replace_file("/VAR/LOG/ZX48.LOG", output, used) < 0)
        write_failed = 1;
}

void zx48_log_start(const char *path) {
    unsigned int i = 0;
    for (; path[i] && i + 1u < sizeof(source); ++i)
        source[i] = (unsigned char)path[i] < 32u ? '?' : path[i];
    source[i] = 0;
    total = count = stopped = failure = final_pc = 0;
    enabled = 1;
    write_failed = 0;
    started = zx_ticks();
    flush();
}

void zx48_log_block(const zx48_load_event *event) {
    if (!enabled) return;
    events[total % EVENT_LIMIT] = *event;
    ++total;
    if (count < EVENT_LIMIT) ++count;
    flush();
}

int zx48_log_finish(unsigned int pc, unsigned int error) {
    if (!enabled) return 0;
    final_pc = pc;
    failure = error;
    stopped = 1;
    flush();
    enabled = 0;
    return write_failed ? -1 : 0;
}

static void math_text(const char *s) {
    while (*s && math_used + 1u < sizeof(math_output))
        math_output[math_used++] = *s++;
}

static void math_hex(unsigned int value, unsigned int width) {
    static const char digits[] = "0123456789ABCDEF";
    char text[8];
    for (unsigned int i = 0; i < width; ++i) {
        text[width - 1u - i] = digits[value & 15u];
        value >>= 4;
    }
    for (unsigned int i = 0; i < width; ++i) math_output[math_used++] = text[i];
}

/* Semantic buckets for the 48K ROM's numeric dispatchers.  The shared
 * series helper is deliberately separate so host checkpoints can be mapped
 * to concrete ROM instruction ranges. */
static const char *math_rom_phase(unsigned int pc) {
    /* ROM 48K's series helper starts at 34E9 in the bundled image.  Keep the
     * older 3449 range as a compatibility alias for alternate ROM dumps. */
    if ((pc >= 0x3449u && pc <= 0x3469u) ||
        (pc >= 0x34e9u && pc <= 0x34f8u)) return "series";
    if (pc >= 0x36c4u && pc <= 0x36efu) return "range-reduction";
    if (pc >= 0x36f0u && pc <= 0x3712u) return "exponent-scaling";
    if (pc >= 0x3713u && pc <= 0x3782u) return "range-reduction";
    if (pc >= 0x37b5u && pc <= 0x37d9u) return "range-reduction";
    if (pc >= 0x37e2u && pc <= 0x3832u) return "range-reduction";
    return "fp-calc";
}

void zx48_math_trace_start(const char *path) {
    if (math_file_fd >= 0) {
        (void)zx_file_close(math_file_fd);
        math_file_fd = -1;
    }
    math_enabled = 0;
    math_write_failed = 0;
    math_used = math_flushed = 0;
    math_file_fallback = 0;
    math_records = 0;
    math_operation = math_operation_from_path(path);
    math_deep = 0;
    math_deep_active = 0;
    math_add_active = 0;
    math_mul_active = 0;
    for (unsigned int i = 0; path[i] && i + 3u < 64u; ++i) {
        if ((path[i] == 'D' || path[i] == 'd') &&
            (path[i + 1] == 'E' || path[i + 1] == 'e') &&
            (path[i + 2] == 'E' || path[i + 2] == 'e') &&
            (path[i + 3] == 'P' || path[i + 3] == 'p')) {
            math_deep = math_operation != 0;
            break;
        }
    }
    math_prev_valid = 0;
    for (unsigned int i = 0; path[i] && i + 7u < 64u; ++i) {
        if ((path[i] == 'R' || path[i] == 'r') &&
            (path[i + 1] == 'O' || path[i + 1] == 'o') &&
            (path[i + 2] == 'M' || path[i + 2] == 'm') &&
            (path[i + 3] == 'M' || path[i + 3] == 'm') &&
            (path[i + 4] == 'A' || path[i + 4] == 'a') &&
            (path[i + 5] == 'T' || path[i + 5] == 't')) {
            math_enabled = 1;
            break;
        }
    }
    if (math_enabled) {
        math_text("ZX48 ROM calculator trace\n");
        if (math_operation == 14u)
            math_text("format=dec stack[5]\n");
        else if (math_deep)
            math_text("format=op phase eppc pc npc sp hl stkend stack[256]\n");
        else
            math_text("format=op eppc pc sp stkend stack[64]\n");
    }
    if (math_enabled && math_write_file() < 0)
        math_write_failed = 1;
}

void zx48_math_trace_step(unsigned int pc, unsigned int next_pc,
                          unsigned int sp, unsigned int hl,
                          const unsigned char *memory, const z80 *cpu) {
    /* Marked records are longer than the legacy line; keep a bounded buffer
     * while admitting the complete 37-record fixture. */
    if (!math_enabled) return;
    if (math_operation == 14u) {
        /* VAL's syntax pass returns from DEC_TO_FP to 0x2695 with the last
         * value (five bytes) at the top of the calculator stack. Capture that
         * result directly instead of parsing printed decimals or injecting
         * keys into the BASIC editor. */
        if (pc != 0x2695u || math_used + 48u >= sizeof(math_output)) return;
        unsigned int stkend = memory[0x5c65u] |
                              ((unsigned int)memory[0x5c66u] << 8);
        if (stkend < 5u) return;
        math_text("dec=");
        for (unsigned int i = 0; i < 5u; ++i) {
            math_hex(memory[(stkend - 5u + i) & 0xffffu], 2);
            if (i != 4u) math_output[math_used++] = ' ';
        }
        math_output[math_used++] = '\n';
        ++math_records;
        if ((math_records & 7u) == 0u && math_write_file() < 0)
            math_write_failed = 1;
        return;
    }
    if (((!math_deep && pc != 0x335bu) ||
         (math_deep && pc > 0x3fffu)) ||
            math_used + (math_deep ? 128u : 232u) >= sizeof(math_output))
        return;
    if (math_deep) {
        /* 335B is the ZX48 FP-CALC dispatcher. Once entered, retain every ROM
         * instruction boundary and a 256-byte window around STKEND until the
         * bounded diagnostic buffer is full. */
        if (pc == 0x335bu) math_deep_active = 1;
        if (!math_deep_active || math_used + 820u >= sizeof(math_output))
            return;
        /* Keep parser/printing code out of the deep stream.  Include the
         * public numeric dispatchers through ATN; the earlier 369F bound
         * accidentally discarded SIN/COS/TAN/ATN and the shared series
         * helper, making phase matching impossible. */
        int arithmetic_trace = math_operation >= 7u && math_operation <= 9u;
        if (arithmetic_trace) {
            if (!((pc >= 0x2f00u && pc <= 0x3214u) ||
                  (pc >= 0x335bu && pc <= 0x3832u)))
                return;
        } else if ((pc < 0x335bu || pc > 0x3832u) &&
                   !math_is_fp_operator(pc) &&
                   !(pc == 0x0028u && math_is_fp_operator(next_pc))) {
            return;
        }
        unsigned int stkend = memory[0x5c65u] |
                              ((unsigned int)memory[0x5c66u] << 8);
        /* Arithmetic oracle traces need the calculator operands at the top
         * of stack even when a tokenised test program has grown beyond the
         * first 256 bytes above STKBOT. Keep only the dispatch/call/return
         * boundaries and anchor this window at STKEND. */
        if (arithmetic_trace &&
            !(pc == 0x335bu ||
              (next_pc >= 0x2f00u && next_pc <= 0x3214u) ||
              pc == 0x3365u))
            return;
        /* For MUL retain the call, each DJNZ boundary at 312E and the return.
         * The CPU registers contain the live partial product and multiplier
         * bits; the RAM stack alone cannot establish the 33rd-pass state. */
        if (math_operation == 8u) {
            if (pc == 0x33a1u && next_pc == 0x30cau)
                math_mul_active = 1;
            if (!math_mul_active ||
                !(pc == 0x33a1u || pc == 0x312eu || pc == 0x3365u))
                return;
        }
        if (math_operation == 7u) {
            if (pc == 0x33a1u && next_pc == 0x3014u)
                math_add_active = 1;
            if (!math_add_active ||
                !(pc == 0x33a1u || pc == 0x2ff5u || pc == 0x3365u))
                return;
        }
        if (math_operation == 9u) {
            if (pc == 0x33a1u && next_pc == 0x31afu)
                math_mul_active = 1;
            if (!math_mul_active ||
                !(pc == 0x33a1u || pc == 0x31d2u || pc == 0x31dbu ||
                  pc == 0x31e0u || pc == 0x31e8u || pc == 0x31efu ||
                  pc == 0x31f2u || pc == 0x31f9u ||
                  pc == 0x31ffu || pc == 0x3201u || pc == 0x3211u ||
                  (pc >= 0x313du && pc <= 0x31adu) ||
                  pc == 0x31adu || pc == 0x31b4u || pc == 0x31b7u ||
                  pc == 0x31bau || pc == 0x31bdu ||
                  pc == 0x3365u))
                return;
        }
        unsigned int current_line = memory[0x5c49u] |
                                    ((unsigned int)memory[0x5c4au] << 8);
        math_text("op="); math_hex(math_operation, 2);
        math_text(" phase="); math_text(math_rom_phase(pc));
        math_text(" eppc="); math_hex(current_line, 4);
        math_text(" pc="); math_hex(pc, 4); math_text(" npc=");
        math_hex(next_pc, 4); math_text(" sp="); math_hex(sp, 4);
        math_text(" hl="); math_hex(hl, 4);
        math_text(" stkend="); math_hex(stkend, 4);
        if (math_operation == 8u) {
            math_text(" af="); math_hex(((unsigned int)cpu->a << 8) |
                                           (cpu->sf << 7) | (cpu->zf << 6) |
                                           (cpu->yf << 5) | (cpu->hf << 4) |
                                           (cpu->xf << 3) | (cpu->pf << 2) |
                                           (cpu->nf << 1) | cpu->cf, 4);
            math_text(" bc="); math_hex(((unsigned int)cpu->b << 8) | cpu->c, 4);
            math_text(" de="); math_hex(((unsigned int)cpu->d << 8) | cpu->e, 4);
            math_text(" hlr="); math_hex(((unsigned int)cpu->h << 8) | cpu->l, 4);
            math_text(" af2="); math_hex(((unsigned int)cpu->a_ << 8) | cpu->f_, 4);
            math_text(" bc2="); math_hex(((unsigned int)cpu->b_ << 8) | cpu->c_, 4);
            math_text(" de2="); math_hex(((unsigned int)cpu->d_ << 8) | cpu->e_, 4);
            math_text(" hl2="); math_hex(((unsigned int)cpu->h_ << 8) | cpu->l_, 4);
        }
        if (math_operation == 9u) {
            math_text(" af="); math_hex(((unsigned int)cpu->a << 8) |
                                           (cpu->sf << 7) | (cpu->zf << 6) |
                                           (cpu->yf << 5) | (cpu->hf << 4) |
                                           (cpu->xf << 3) | (cpu->pf << 2) |
                                           (cpu->nf << 1) | cpu->cf, 4);
        }
        /* Function traces are anchored at STKBOT for stable phase alignment.
         * Arithmetic fixtures instead use the 256 bytes immediately before
         * STKEND so operands remain visible for long tokenized test programs.
         * HL is transient and may point into the BASIC line. */
        unsigned int start = arithmetic_trace ? stkend - 256u : 0x5c63u;
        if (arithmetic_trace) {
            math_text(" base="); math_hex(start, 4);
        }
        math_text(" stack=");
        for (unsigned int i = 0; i < 256u; ++i) {
            math_hex(memory[(start + i) & 0xffffu], 2);
            if (i != 255u) math_output[math_used++] = ':';
        }
        math_output[math_used++] = '\n';
        ++math_records;
        if (math_operation == 8u && pc == 0x3365u)
            math_mul_active = 0;
        if (math_operation == 7u && pc == 0x3365u)
            math_add_active = 0;
        if (math_operation == 9u && pc == 0x3365u)
            math_mul_active = 0;
        /* Deep math emits hundreds of ROM instruction checkpoints. Each flush
         * rewrites the accumulated file, so an 8-record interval makes total
         * FAT traffic quadratic and can stall LN/EXP before their series.
         * Persist every 128th boundary and still flush unconditionally on
         * normal logger shutdown. */
        if ((math_records & 127u) == 0u && math_write_file() < 0)
            math_write_failed = 1;
        return;
    }
    if (math_deep && !math_prev_valid) {
        for (unsigned int i = 0; i < sizeof(math_prev_ram); ++i)
            math_prev_ram[i] = memory[0x5c00u + i];
        math_prev_valid = 1;
    }
    if (math_deep) {
        unsigned int changed = 0;
        for (unsigned int i = 0; i < sizeof(math_prev_ram); ++i) {
            unsigned char value = memory[0x5c00u + i];
            if (value != math_prev_ram[i]) {
                if (changed == 0) {
                    math_text("op="); math_hex(math_operation, 2);
                    math_text(" pc="); math_hex(pc, 4);
                    math_text(" npc="); math_hex(next_pc, 4);
                    math_text(" chg=");
                }
                if (changed < 12u) {
                    math_hex(0x5c00u + i, 4); math_output[math_used++] = ':';
                    math_hex(value, 2); math_output[math_used++] = ',';
                }
                math_prev_ram[i] = value;
                ++changed;
            }
        }
        if (changed) {
            if (math_used && math_output[math_used - 1u] == ',') --math_used;
            math_output[math_used++] = '\n';
            ++math_records;
            if ((math_records & 7u) == 0u && math_write_file() < 0)
                math_write_failed = 1;
            return;
        }
        /* Deep mode is a memory-write trace; avoid filling the bounded
         * buffer with unchanged fetches between calculator phases. */
        return;
    }
    /* ZX48 system variables: E-PPC at 5C49 and STKEND at 5C65. */
    unsigned int stkend = memory[0x5c65u] | ((unsigned int)memory[0x5c66u] << 8);
    unsigned int current_line = memory[0x5c49u] |
                                ((unsigned int)memory[0x5c4au] << 8);
    math_text("op="); math_hex(math_operation, 2); math_text(" eppc=");
    math_hex(current_line, 4); math_text(" pc=");
    math_hex(pc, 4);
    if (math_deep) {
        math_text(" npc="); math_hex(next_pc, 4);
    }
    math_text(" sp="); math_hex(sp, 4);
    math_text(" hl="); math_hex(hl, 4);
    math_text(" stkend="); math_hex(stkend, 4); math_text(" stack=");
    unsigned int stack_bytes = math_deep ? 64u : 64u;
    /* The calculator stack grows below STKEND; retain the 32-byte prefix
     * used by the aggregate fixture and include the following bytes. */
    unsigned int start = stkend >= (stack_bytes / 2u) ?
                         stkend - stack_bytes / 2u : 0u;
    for (unsigned int i = 0; i < stack_bytes; ++i) {
        math_hex(memory[(start + i) & 0xffffu], 2);
        if (i + 1u != stack_bytes) math_output[math_used++] = ':';
    }
    math_output[math_used++] = '\n';
    ++math_records;
    /* Persist checkpoints during long ROM sessions.  A guest exception or
     * BREAK must not discard the already captured prefix before finish(). */
    if ((math_records & 7u) == 0u && math_write_file() < 0)
        math_write_failed = 1;
}

int zx48_math_trace_finish(void) {
    if (!math_enabled) return 0;
    math_enabled = 0;
    if (math_write_file() < 0)
        math_write_failed = 1;
    if (math_file_fd >= 0) {
        if (zx_file_close(math_file_fd) < 0) math_write_failed = 1;
        math_file_fd = -1;
    }
    return math_write_failed ? -1 : 0;
}
