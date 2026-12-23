#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "z80/z80.h"

static unsigned char memory[65536];
static unsigned int waits;
static unsigned int contended_reads;
static unsigned long phases[8];
static unsigned int phase_count;

static unsigned char read_byte(void *context, uint16_t address) {
    (void)context;
    return memory[address];
}

static void write_byte(void *context, uint16_t address, unsigned char value) {
    (void)context;
    memory[address] = value;
}

static unsigned int memory_wait(z80 *cpu, uint16_t address, bool write) {
    (void)write;
    assert(phase_count < sizeof(phases) / sizeof(phases[0]));
    phases[phase_count++] = cpu->bus_cyc;
    ++waits;
    if (address == 0x4000u) {
        ++contended_reads;
        return 3;
    }
    return 0;
}

int main(void) {
    z80 cpu;
    memset(memory, 0, sizeof(memory));
    memory[0] = 0x3a; /* LD A,(nn) */
    memory[1] = 0x00;
    memory[2] = 0x40;
    memory[0x4000] = 0x5a;
    z80_init(&cpu);
    cpu.read_byte = read_byte;
    cpu.write_byte = write_byte;
    cpu.memory_wait = memory_wait;
    z80_step(&cpu);
    assert(cpu.a == 0x5a && cpu.pc == 3);
    assert(waits == 4 && contended_reads == 1);
    assert(cpu.cyc == 16 && cpu.bus_cyc == 16);
    assert(phase_count == 4 && phases[0] < phases[1] &&
           phases[1] < phases[2] && phases[2] < phases[3]);
    assert(phases[0] == 0 && phases[1] == 4 && phases[2] == 7 && phases[3] == 10);
    puts("Z80 memory-wait callback: address hook and wait accounting passed");
    return 0;
}
