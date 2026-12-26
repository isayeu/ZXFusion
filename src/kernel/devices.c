#include "interrupts.h"
#include "ac97.h"
#include "ahci.h"
#include "acpi.h"

extern int console_switch_scancode(unsigned char scan);

static volatile zx_u64 ticks;
/* Byte-sized indices wrap naturally, so the queue must have 256 slots. */
static volatile unsigned char scancodes[256];
static volatile unsigned char queue_head;
static volatile unsigned char queue_tail;
static volatile int timer_reported;
static volatile int keyboard_reported;

#define HPET_GCAP 0x000u
#define HPET_GCFG 0x010u
#define HPET_MAIN 0x0f0u
#define HPET_T0_CFG 0x100u
#define HPET_T0_CMP 0x108u
#define HPET_CFG_ENABLE 0x001u
#define HPET_CFG_LEGACY 0x002u
#define HPET_TN_LEVEL 0x002u
#define HPET_TN_ENABLE 0x004u
#define HPET_TN_PERIODIC 0x008u
#define HPET_TN_SETVAL 0x040u
#define HPET_TN_32BIT 0x100u
#define HPET_TN_INT_ROUTE_MASK 0x3e00u
#define HPET_TN_FSB 0x4000u
#define HPET_GCAP_COUNT_SIZE (1ULL << 13)

static unsigned long long hpet_base_address;
static unsigned long long hpet_frequency;
static int hpet_active;

static void debug_write(const char *text) {
    while (*text) {
        unsigned char c = (unsigned char)*text++;
        __asm__ __volatile__("outb %0, $0xe9" : : "a"(c));
    }
}

static void outb(unsigned short port, unsigned char value) {
    __asm__ __volatile__("outb %0, %1" : : "a"(value), "Nd"(port));
}

static unsigned char inb(unsigned short port) {
    unsigned char value;
    __asm__ __volatile__("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

int pc_speaker_tone(unsigned int frequency_hz) {
    if (frequency_hz == 0) {
        outb(0x61, (unsigned char)(inb(0x61) & (unsigned char)~0x03u));
        return 1;
    }
    if (frequency_hz < 20 || frequency_hz > 20000) return 0;
    const unsigned int pit_frequency = 1193182;
    unsigned int divisor = pit_frequency / frequency_hz;
    outb(0x43, 0xb6); /* PIT channel 2, square wave, low byte then high byte. */
    outb(0x42, (unsigned char)(divisor & 0xffu));
    outb(0x42, (unsigned char)(divisor >> 8));
    outb(0x61, (unsigned char)(inb(0x61) | 0x03u));
    return 1;
}

static unsigned int mmio_read32(unsigned long long address) {
    return *(volatile unsigned int *)(unsigned long long)address;
}

static unsigned long long mmio_read64(unsigned long long address) {
    return *(volatile unsigned long long *)(unsigned long long)address;
}

static void mmio_write32(unsigned long long address, unsigned int value) {
    *(volatile unsigned int *)(unsigned long long)address = value;
}

static void mmio_write64(unsigned long long address, unsigned long long value) {
    *(volatile unsigned long long *)(unsigned long long)address = value;
}

static unsigned long long timer_frequency_hz(void) {
    return hpet_active ? hpet_frequency : 1193182ULL;
}

static zx_u64 timer_clocks(void) {
    if (hpet_active)
        return (zx_u64)mmio_read64(hpet_base_address + HPET_MAIN);
    for (;;) {
        zx_u64 first = timer_ticks();
        outb(0x43, 0x00); /* Latch PIT channel 0 without changing its mode. */
        unsigned int count = inb(0x40);
        count |= (unsigned int)inb(0x40) << 8;
        zx_u64 second = timer_ticks();
        if (first == second)
            return first * 11932u + (11932u - count);
    }
}

int pc_speaker_beep_us(unsigned int frequency_hz, unsigned int duration_us) {
    if (frequency_hz == 0 || duration_us == 0 ||
        !pc_speaker_tone(frequency_hz)) return 0;

    const unsigned long long timer_hz = timer_frequency_hz();
    unsigned long long duration_clocks =
        ((unsigned long long)duration_us * timer_hz + 500000ull) / 1000000ull;
    if (duration_clocks == 0) duration_clocks = 1;
    unsigned long long target = timer_clocks() + duration_clocks;
    /* HLT until the last two 100 Hz ticks, then spin for sub-tick precision. */
    unsigned long long margin = 2ull * (timer_hz / 100ull);
    while (target > timer_clocks() + margin)
        __asm__ __volatile__("sti; hlt; cli" : : : "memory");
    /* Keep ticks flowing during the final sub-tick spin. */
    __asm__ __volatile__("sti" : : : "memory");
    while (timer_clocks() < target)
        __asm__ __volatile__("pause");
    __asm__ __volatile__("cli" : : : "memory");

    pc_speaker_tone(0);
    return 1;
}

int pc_speaker_beep(unsigned int frequency_hz, unsigned int duration_ticks) {
    if (duration_ticks > 60000u) return 0;
    return pc_speaker_beep_us(frequency_hz, duration_ticks * 10000u);
}

static void io_wait(void) {
    outb(0x80, 0);
}

static void pic_remap(void) {
    outb(0x20, 0x11); io_wait();
    outb(0xa0, 0x11); io_wait();
    outb(0x21, 0x20); io_wait();
    outb(0xa1, 0x28); io_wait();
    outb(0x21, 0x04); io_wait();
    outb(0xa1, 0x02); io_wait();
    outb(0x21, 0x01); io_wait();
    outb(0xa1, 0x01); io_wait();
    outb(0x21, 0xfc); /* Unmask only PIT (IRQ0) and keyboard (IRQ1). */
    outb(0xa1, 0xff);
}

static void pit_start_100hz(void) {
    const unsigned short divisor = 11932;
    outb(0x43, 0x34); /* Channel 0, mode 2 rate generator. */
    outb(0x40, (unsigned char)(divisor & 0xff));
    outb(0x40, (unsigned char)(divisor >> 8));
}

static int hpet_start(void) {
    unsigned long long base = 0;
    hpet_active = 0;
    if (!acpi_hpet_base(&base) || !base) return 0;
    unsigned long long capabilities = mmio_read64(base + HPET_GCAP);
    unsigned long long period_fs = (capabilities >> 32) & 0xffffffffULL;
    unsigned int timers = (unsigned int)((capabilities >> 8) & 0x1fu);
    if (!period_fs || !timers || !(capabilities & HPET_GCAP_COUNT_SIZE))
        return 0;
    unsigned long long hz = 1000000000000000ULL / period_fs;
    if (hz < 100) return 0;

    unsigned int general = mmio_read32(base + HPET_GCFG);
    general &= ~(HPET_CFG_ENABLE | HPET_CFG_LEGACY);
    mmio_write32(base + HPET_GCFG, general);
    unsigned int timer = mmio_read32(base + HPET_T0_CFG);
    timer &= ~(HPET_TN_LEVEL | HPET_TN_ENABLE | HPET_TN_PERIODIC |
               HPET_TN_SETVAL | HPET_TN_FSB | HPET_TN_INT_ROUTE_MASK);
    mmio_write32(base + HPET_T0_CFG, timer);
    mmio_write64(base + HPET_MAIN, 0);

    timer |= HPET_TN_ENABLE | HPET_TN_PERIODIC | HPET_TN_SETVAL |
             HPET_TN_32BIT;
    mmio_write32(base + HPET_T0_CFG, timer);
    unsigned int delta = (unsigned int)((hz + 50) / 100);
    if (!delta) delta = 1;
    mmio_write32(base + HPET_T0_CMP, delta);
    mmio_write32(base + HPET_T0_CMP, delta);
    general = mmio_read32(base + HPET_GCFG);
    general |= HPET_CFG_ENABLE | HPET_CFG_LEGACY;
    mmio_write32(base + HPET_GCFG, general);
    hpet_base_address = base;
    hpet_frequency = hz;
    hpet_active = 1;
    debug_write("ZX Fusion: HPET timer active at 100 Hz\r\n");
    return 1;
}

int system_timer_is_hpet(void) {
    return hpet_active;
}

void interrupts_init(void) {
    ticks = 0;
    queue_head = 0;
    queue_tail = 0;
    timer_reported = 0;
    keyboard_reported = 0;
    hpet_active = 0;
    pic_remap();
    if (!hpet_start()) {
        debug_write("ZX Fusion: HPET unavailable; using PIT timer\r\n");
        pit_start_100hz();
    }
}

void interrupts_enable_irq(unsigned int line) {
    if (line < 8u) {
        unsigned char mask;
        __asm__ __volatile__("inb $0x21, %0" : "=a"(mask));
        mask = (unsigned char)(mask & (unsigned char)~(1u << line));
        outb(0x21, mask);
    } else if (line < 16u) {
        unsigned char mask;
        __asm__ __volatile__("inb $0xa1, %0" : "=a"(mask));
        mask = (unsigned char)(mask & (unsigned char)~(1u << (line - 8u)));
        outb(0x21, (unsigned char)(inb(0x21) & (unsigned char)~4u));
        outb(0xa1, mask);
    }
}

zx_u64 irq_dispatch(zx_u64 vector, zx_u64 frame_pointer) {
    zx_u64 scheduled_frame = 0;
    if (vector == 32) {
        if (!timer_reported) {
            timer_reported = 1;
            debug_write(hpet_active ? "ZX Fusion: HPET timer IRQ received\r\n" :
                                      "ZX Fusion: PIT timer IRQ received\r\n");
        }
        ++ticks;
        scheduled_frame = scheduler_tick(frame_pointer);
    } else if (vector == 33) {
        if (!keyboard_reported) {
            keyboard_reported = 1;
            debug_write("ZX Fusion: PS/2 keyboard IRQ received\r\n");
        }
        unsigned char scan = 0;
        __asm__ __volatile__("inb $0x60, %0" : "=a"(scan));
        if (!console_switch_scancode(scan)) {
            unsigned char next = (unsigned char)(queue_head + 1);
            if (next != queue_tail) {
                scancodes[queue_head] = scan;
                queue_head = next;
            }
        }
    } else if (vector >= 32 && vector < 48) {
        unsigned int line = vector - 32u;
        if (ac97_irq_line() < 16u && line == ac97_irq_line()) ac97_irq();
        if (ahci_irq_line() < 16u && line == ahci_irq_line()) ahci_irq();
    }

    if (vector >= 40) outb(0xa0, 0x20);
    outb(0x20, 0x20);
    return scheduled_frame;
}

zx_u64 timer_ticks(void) {
    return ticks;
}

int keyboard_pop_scancode(unsigned char *scancode) {
    unsigned char tail = queue_tail;
    if (tail == queue_head) return 0;
    *scancode = scancodes[tail];
    queue_tail = (unsigned char)(tail + 1);
    return 1;
}
