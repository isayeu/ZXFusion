#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "z80/z80.h"

static unsigned char memory[65536];
static unsigned int waits;
static unsigned long phase;

static unsigned char read_byte(void *context, uint16_t address) {
    (void)context; return memory[address];
}
static void write_byte(void *context, uint16_t address, unsigned char value) {
    (void)context; memory[address] = value;
}
static unsigned char port_in(z80 *cpu, uint16_t port) {
    (void)cpu; assert(port == 0x003f); return 0xa5;
}
static void port_out(z80 *cpu, uint16_t port, unsigned char value) {
    (void)cpu; (void)port; (void)value;
}
static unsigned int io_wait(z80 *cpu, uint16_t port, bool write) {
    (void)write; ++waits; phase = cpu->bus_cyc; assert((port & 0xffu) == 0x3fu); return 3;
}

int main(void) {
    memset(memory, 0, sizeof(memory));
    memory[0] = 0xdb; /* IN A,(3Fh) */
    memory[1] = 0x3f;
    z80 cpu;
    z80_init(&cpu);
    cpu.a = 0;
    cpu.read_byte = read_byte; cpu.write_byte = write_byte;
    cpu.port_in = port_in; cpu.port_out = port_out; cpu.io_wait = io_wait;
    z80_step(&cpu);
    assert(cpu.a == 0xa5 && waits == 1 && phase == 7);
    assert(cpu.cyc == 14 && cpu.bus_cyc == 14);
    memory[2] = 0xd3; /* OUT (3Fh),A */
    memory[3] = 0x3f;
    waits = 0;
    cpu.pc = 2;
    cpu.a = 0x5a;
    z80_step(&cpu);
    assert(waits == 1 && phase == 21);
    assert(cpu.cyc == 28 && cpu.bus_cyc == 28);
    puts("Z80 I/O contention callback: wait accounting passed");
    return 0;
}
