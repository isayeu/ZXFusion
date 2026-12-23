#include "ac97.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define PCI_CONFIG_ADDRESS 0x0cf8
#define PCI_CONFIG_DATA 0x0cfc
#define AC97_BDL_COUNT 32u
#define AC97_BUFFER_BYTES 4096u

typedef struct __attribute__((packed, aligned(8))) {
    u32 address;
    u16 length;
    u16 flags;
} ac97_bdl_entry;

static ac97_bdl_entry output_bdl[AC97_BDL_COUNT] __attribute__((aligned(32)));
static u8 output_buffers[AC97_BDL_COUNT][AC97_BUFFER_BYTES]
    __attribute__((aligned(4096)));
static u16 nam_base;
static u16 nabm_base;
static int ready;
static unsigned int write_index;
static int stream_started;
static unsigned int controller_irq = 0xffu;
static int irq_reported;
static int pcm_reported;

static void debug_write(const char *text) {
    while (*text) __asm__ __volatile__("outb %0, $0xe9" : : "a"(*text++));
}

static void debug_hex(u32 value) {
    static const char digits[] = "0123456789abcdef";
    char text[9];
    for (unsigned int i = 0; i < 8; ++i)
        text[7u - i] = digits[(value >> (i * 4u)) & 0xfu];
    text[8] = '\0';
    debug_write(text);
}

static void outl(u16 port, u32 value) {
    __asm__ __volatile__("outl %0, %1" : : "a"(value), "Nd"(port));
}

static u32 inl(u16 port) {
    u32 value;
    __asm__ __volatile__("inl %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static u8 inb(u16 port) {
    u8 value;
    __asm__ __volatile__("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static u32 pci_read(u8 bus, u8 device, u8 function, u8 offset) {
    u32 address = 0x80000000u | ((u32)bus << 16) |
                  ((u32)device << 11) | ((u32)function << 8) |
                  (offset & 0xfcu);
    outl(PCI_CONFIG_ADDRESS, address);
    return inl(PCI_CONFIG_DATA);
}

static void pci_write(u8 bus, u8 device, u8 function, u8 offset, u32 value) {
    u32 address = 0x80000000u | ((u32)bus << 16) |
                  ((u32)device << 11) | ((u32)function << 8) |
                  (offset & 0xfcu);
    outl(PCI_CONFIG_ADDRESS, address);
    outl(PCI_CONFIG_DATA, value);
}

int ac97_probe(void) {
    for (unsigned int bus = 0; bus < 256; ++bus) {
        for (unsigned int device = 0; device < 32; ++device) {
            u32 header = pci_read((u8)bus, (u8)device, 0, 0x0c);
            unsigned int functions = (header & 0x00800000u) ? 8u : 1u;
            for (unsigned int function = 0; function < functions; ++function) {
                u32 id = pci_read((u8)bus, (u8)device, (u8)function, 0x00);
                if (id == 0xffffffffu || id == 0) continue;
                u32 class_code = pci_read((u8)bus, (u8)device, (u8)function, 0x08);
                if (((class_code >> 24) & 0xffu) != 0x04u ||
                    ((class_code >> 16) & 0xffu) != 0x01u) continue;

                u32 command = pci_read((u8)bus, (u8)device, (u8)function, 0x04);
                pci_write((u8)bus, (u8)device, (u8)function, 0x04,
                          command | 0x0005u); /* I/O + bus mastering. */
                u32 nam = pci_read((u8)bus, (u8)device, (u8)function, 0x10);
                u32 nabm = pci_read((u8)bus, (u8)device, (u8)function, 0x14);
                if (!(nam & 1u) || !(nabm & 1u)) {
                    debug_write("ZX Fusion: AC97 controller has no I/O BARs\r\n");
                    return 0;
                }
                debug_write("ZX Fusion: AC97 PCM controller detected NAM=0x");
                debug_hex(nam & ~3u);
                debug_write(" NABM=0x");
                debug_hex(nabm & ~3u);
                debug_write("\r\n");
                nam_base = (u16)(nam & ~3u);
                nabm_base = (u16)(nabm & ~3u);
                controller_irq = pci_read((u8)bus, (u8)device,
                                          (u8)function, 0x3cu) & 0xffu;
                return 1;
            }
        }
    }
    return 0;
}

static void outb(u16 port, u8 value) {
    __asm__ __volatile__("outb %0, %1" : : "a"(value), "Nd"(port));
}

static void outw(u16 port, u16 value) {
    __asm__ __volatile__("outw %0, %1" : : "a"(value), "Nd"(port));
}

static void outl_port(u16 port, u32 value) {
    __asm__ __volatile__("outl %0, %1" : : "a"(value), "Nd"(port));
}

int ac97_init(void) {
    if (ready) return 1;
    if (!ac97_probe()) return 0;

    /* Program a quiet 44.1 kHz codec stream first. Every descriptor loops
     * back to a zeroed page, proving the DMA path without audible artifacts. */
    outw((u16)(nam_base + 0x02u), 0x0000u); /* master volume, max output */
    outw((u16)(nam_base + 0x18u), 0x0000u); /* PCM out volume */
    outw((u16)(nam_base + 0x2cu), 44100u);  /* PCM front DAC rate */
    for (unsigned int i = 0; i < AC97_BDL_COUNT; ++i) {
        for (unsigned int j = 0; j < AC97_BUFFER_BYTES; ++j)
            output_buffers[i][j] = 0;
        output_bdl[i].address = (u32)(unsigned long)output_buffers[i];
        /* AC'97 BDL length is expressed in 16-bit samples, not bytes. */
        output_bdl[i].length = AC97_BUFFER_BYTES / 2u;
        output_bdl[i].flags = 0x8000u; /* interrupt on completion */
    }
    debug_write("ZX Fusion: AC97 BDL=");
    debug_hex((u32)(unsigned long)output_bdl);
    debug_write(" BUF0=");
    debug_hex(output_bdl[0].address);
    debug_write("\r\n");
    outb((u16)(nabm_base + 0x1bu), 0x02u); /* reset PCM-out stream */
    outl_port((u16)(nabm_base + 0x10u),
              (u32)(unsigned long)output_bdl);
    outb((u16)(nabm_base + 0x15u), 0u);
    outw((u16)(nabm_base + 0x16u), 0x1cu); /* clear stale status */
    outb((u16)(nabm_base + 0x1bu), 0x04u); /* completion IRQ, held stopped */
    write_index = 0;
    stream_started = 0;
    ready = 1;
    debug_write("ZX Fusion: AC97 PCM-out DMA ring prepared (stopped)\r\n");
    return 1;
}

int ac97_pcm_write(const void *samples, unsigned int sample_count) {
    if (!ready || !samples || !sample_count ||
        sample_count > AC97_BUFFER_BYTES / 4u) return -1;
    unsigned int next = (write_index + 1u) % AC97_BDL_COUNT;
    unsigned int current = (unsigned int)inb((u16)(nabm_base + 0x14u));
    if (stream_started && next == current) return 0; /* bounded backpressure */
    const u16 *source = (const u16 *)samples;
    /* AC'97 PCM-out is a 16-bit stereo stream. The user ABI accepts mono
       samples, so duplicate each sample into the left and right channels. */
    unsigned int bytes = sample_count * 4u;
    for (unsigned int i = 0; i < sample_count; ++i) {
        output_buffers[write_index][i * 4u] = (u8)source[i];
        output_buffers[write_index][i * 4u + 1u] = (u8)(source[i] >> 8);
        output_buffers[write_index][i * 4u + 2u] = (u8)source[i];
        output_buffers[write_index][i * 4u + 3u] = (u8)(source[i] >> 8);
    }
    for (unsigned int i = bytes; i < AC97_BUFFER_BYTES; ++i)
        output_buffers[write_index][i] = 0;
    /* The controller consumes a stereo frame as two 16-bit samples. */
    output_bdl[write_index].length = (u16)(bytes / 2u);
    outb((u16)(nabm_base + 0x15u), (u8)write_index);
    write_index = next;
    if (!stream_started || !(inb((u16)(nabm_base + 0x1bu)) & 1u)) {
        /* Start only after the first real buffer is linked. This avoids
           pre-playing the boot-time silence ring and lets AC'97 stop at LVI. */
        outb((u16)(nabm_base + 0x1bu), 0x05u); /* run + completion IRQ */
        stream_started = 1;
    }
    if (!pcm_reported) {
        pcm_reported = 1;
        debug_write("ZX Fusion: AC97 PCM user samples accepted\r\n");
    }
    return (int)sample_count;
}

unsigned int ac97_irq_line(void) {
    return controller_irq;
}

void ac97_irq(void) {
    if (!ready) return;
    u16 status_port = (u16)(nabm_base + 0x16u);
    u16 status;
    __asm__ __volatile__("inw %1, %0" : "=a"(status) : "Nd"(status_port));
    if (status) {
        outw(status_port, status); /* write-one-to-clear */
        if (!irq_reported) {
            irq_reported = 1;
            debug_write("ZX Fusion: AC97 PCM completion IRQ received\r\n");
        }
    }
}

int ac97_pcm_pending(void) {
    if (!ready || !stream_started) return 0;
    u16 status;
    __asm__ __volatile__("inw %1, %0" : "=a"(status) :
                         "Nd"((u16)(nabm_base + 0x16u)));
    if (status & 0x0001u) {
        stream_started = 0;
        return 0;
    }
    return 1;
}

void ac97_pcm_stop(void) {
    if (!ready) return;
    /* Reset CIV/PIV as well as RUN: the software queue restarts at slot 0. */
    outb((u16)(nabm_base + 0x1bu), 0x02u);
    outl_port((u16)(nabm_base + 0x10u),
              (u32)(unsigned long)output_bdl);
    outw((u16)(nabm_base + 0x16u), 0x1cu);
    for (unsigned int i = 0; i < AC97_BDL_COUNT; ++i) {
        for (unsigned int j = 0; j < AC97_BUFFER_BYTES; ++j)
            output_buffers[i][j] = 0;
        output_bdl[i].length = AC97_BUFFER_BYTES / 2u;
    }
    outb((u16)(nabm_base + 0x15u), 0u);
    outb((u16)(nabm_base + 0x1bu), 0x04u);
    write_index = 0;
    stream_started = 0;
}
