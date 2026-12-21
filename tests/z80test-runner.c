/* Host runner for Patrik Rak's Z80 tests (tests/fixtures/z80test, MIT).
 * The harness matches the usual Spectrum-free setup: even ports read 0xBF,
 * RST 0x10 is the print character hook, and 0x0000-0x3FFF stays read-only. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "z80/z80.h"

static unsigned char mem[65536];
static char text[1 << 20];
static size_t text_len;
static int failed;

static unsigned char read_byte(void *context, uint16_t address) {
    (void)context;
    return mem[address];
}

static void write_byte(void *context, uint16_t address, unsigned char byte) {
    (void)context;
    if (address >= 0x4000) mem[address] = byte;
}

static unsigned char port_in(z80 *cpu, uint16_t port) {
    (void)cpu;
    return (port & 1u) ? 0xffu : 0xbfu;
}

static void port_out(z80 *cpu, uint16_t port, unsigned char value) {
    (void)cpu;
    (void)port;
    (void)value;
}

static int load_code(const char *path) {
    FILE *file = fopen(path, "rb");
    unsigned char data[256 * 1024];
    size_t size;
    size_t offset = 0;
    if (!file) {
        perror(path);
        return 0;
    }
    size = fread(data, 1, sizeof(data), file);
    fclose(file);
    memset(mem, 0, sizeof(mem));
    while (offset + 2 < size) {
        unsigned int length = data[offset] | ((unsigned int)data[offset + 1] << 8);
        const unsigned char *block;
        offset += 2;
        if (length < 2 || offset + length > size) return 0;
        block = data + offset;
        offset += length;
        if (block[0] == 0x00 && block[1] == 0x03 && length >= 17) {
            unsigned int origin = block[14] | ((unsigned int)block[15] << 8);
            unsigned int code_len = block[12] | ((unsigned int)block[13] << 8);
            unsigned int payload;
            if (offset + 2 > size) return 0;
            payload = data[offset] | ((unsigned int)data[offset + 1] << 8);
            if (payload != code_len + 2u || offset + 2u + payload > size) return 0;
            if (origin + code_len > 65536u) return 0;
            memcpy(mem + origin, data + offset + 3, code_len);
            return 1;
        }
    }
    return 0;
}

static void record(unsigned char ch) {
    if (ch == 13) ch = '\n';
    if (ch != '\n' && (ch < 32 || ch > 126)) return;
    if (text_len + 1 < sizeof(text)) text[text_len++] = (char)ch;
}

static int run_tape(const char *path) {
    z80 cpu;
    unsigned long long steps = 0;
    const char *result;
    text_len = 0;
    if (!load_code(path)) {
        fprintf(stderr, "%s: TAP has no CODE block\n", path);
        return 1;
    }
    mem[0x0010] = 0xc9; /* RST 0x10 print hook */
    mem[0x0d6b] = 0xc9; /* CLS */
    mem[0x1601] = 0xc9; /* CHAN-OPEN */
    mem[0x7000] = 0xcd;
    mem[0x7001] = 0x00;
    mem[0x7002] = 0x80; /* CALL 0x8000 */
    mem[0x7003] = 0x76; /* HALT: test returned */
    z80_init(&cpu);
    cpu.read_byte = read_byte;
    cpu.write_byte = write_byte;
    cpu.port_in = port_in;
    cpu.port_out = port_out;
    cpu.i = 0x3f;
    cpu.interrupt_mode = 1;
    cpu.iy = 0x5c3a;
    cpu.pc = 0x7000;
    cpu.sp = 0xfffe;
    while (steps < 20000000000ull && !cpu.halted && cpu.pc != 0x7003) {
        if (cpu.pc == 0x0010) record(cpu.a);
        z80_step(&cpu);
        ++steps;
    }
    text[text_len] = 0;
    if (getenv("ZX_Z80_VERBOSE")) fwrite(text, 1, text_len, stdout);
    result = strstr(text, "Result:");
    printf("%s (%llu steps)\n%s", path, steps, result ? result : text);
    if (!result || !strstr(result, "all tests passed") || strstr(text, "FAILED")) {
        fprintf(stderr, "%s failed\n", path);
        return 1;
    }
    return cpu.pc == 0x7003 ? 0 : 1;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s z80doc.tap ...\n", argv[0]);
        return 1;
    }
    for (int i = 1; i < argc; ++i) failed |= run_tape(argv[i]);
    return failed;
}
