#include "zx48_log.h"
#include "zxos.h"

enum { EVENT_LIMIT = 32, LOG_CAPACITY = 8192 };
static zx48_load_event events[EVENT_LIMIT];
static char source[64], output[LOG_CAPACITY];
static unsigned int total, count, used, stopped, final_pc, failure;
static unsigned long started;
static int enabled, write_failed;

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
