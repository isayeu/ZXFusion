#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "z80/z80.h"

static unsigned char memory[65536];
static unsigned int phases[8];
static unsigned int phase_count;
static unsigned int port_reads;
static unsigned int port_writes;
static unsigned int last_port_in;
static unsigned int last_port_out;
static unsigned long last_io_phase;

static unsigned int bc(const z80 *cpu) {
    return ((unsigned int)cpu->b << 8) | cpu->c;
}

static unsigned char read_byte(void *context, uint16_t address) {
    (void)context;
    return memory[address];
}

static void write_byte(void *context, uint16_t address, unsigned char value) {
    (void)context;
    memory[address] = value;
}

static unsigned int memory_wait(z80 *cpu, uint16_t address, bool write) {
    (void)address;
    (void)write;
    assert(phase_count < sizeof(phases) / sizeof(phases[0]));
    phases[phase_count++] = (unsigned int)cpu->bus_cyc;
    return 0;
}

static unsigned char port_in(z80 *cpu, uint16_t port) {
    (void)cpu;
    last_port_in = port;
    ++port_reads;
    return 0x5a;
}

static void port_out(z80 *cpu, uint16_t port, unsigned char value) {
    (void)cpu;
    last_port_out = port;
    (void)value;
    ++port_writes;
}

static unsigned int io_wait(z80 *cpu, uint16_t port, bool write) {
    (void)port;
    (void)write;
    last_io_phase = cpu->bus_cyc;
    return 0;
}

static void init(z80 *cpu, unsigned char opcode) {
    memset(memory, 0, sizeof(memory));
    memset(phases, 0, sizeof(phases));
    phase_count = port_reads = port_writes = 0;
    last_port_in = last_port_out = 0;
    last_io_phase = 0;
    memory[0] = 0xed;
    memory[1] = opcode;
    z80_init(cpu);
    cpu->read_byte = read_byte;
    cpu->write_byte = write_byte;
    cpu->memory_wait = memory_wait;
    cpu->port_in = port_in;
    cpu->port_out = port_out;
    cpu->io_wait = io_wait;
    cpu->a = 0;
    cpu->b = 2;
    cpu->c = 1;
    cpu->h = 0x40;
    cpu->l = 0;
    cpu->d = 0x41;
    cpu->e = 0;
    cpu->sp = 0xfffe;
    memory[0x4000] = 0x11;
    memory[0x4001] = 0x22;
}

static void check_ldir(void) {
    z80 cpu;
    init(&cpu, 0xb0);
    z80_step(&cpu);
    assert(cpu.pc == 0 && bc(&cpu) == 0x0200); /* repeated instruction rewinds PC */
    assert(cpu.cyc == 21 && cpu.bus_cyc == 21);
    assert(memory[0x4100] == 0x11);
    assert(phase_count == 4 && phases[0] == 0 && phases[1] == 4 &&
           phases[2] == 8 && phases[3] == 13);
}

static void check_lddr(void) {
    z80 cpu;
    init(&cpu, 0xb8);
    cpu.h = 0x40; cpu.l = 0x01;
    cpu.d = 0x41; cpu.e = 0x01;
    z80_step(&cpu);
    assert(cpu.pc == 0 && bc(&cpu) == 0x0200);
    assert(cpu.cyc == 21 && cpu.bus_cyc == 21);
    assert(memory[0x4101] == 0x22);
    assert(phase_count == 4 && phases[0] == 0 && phases[1] == 4 &&
           phases[2] == 8 && phases[3] == 13);
}

static void check_cpir(void) {
    z80 cpu;
    init(&cpu, 0xb1);
    cpu.a = 0xff;
    z80_step(&cpu);
    assert(cpu.pc == 0 && bc(&cpu) == 0x0200);
    assert(cpu.cyc == 21 && cpu.bus_cyc == 16);
    assert(phase_count == 3 && phases[0] == 0 && phases[1] == 4 &&
           phases[2] == 8);
}

static void check_cpdr(void) {
    z80 cpu;
    init(&cpu, 0xb9);
    cpu.a = 0xff;
    cpu.h = 0x40; cpu.l = 0x01;
    z80_step(&cpu);
    assert(cpu.pc == 0 && bc(&cpu) == 0x0200);
    assert(cpu.cyc == 21 && cpu.bus_cyc == 16);
    assert(phase_count == 3 && phases[0] == 0 && phases[1] == 4 &&
           phases[2] == 8);
}

static void check_inir(void) {
    z80 cpu;
    init(&cpu, 0xb2);
    z80_step(&cpu);
    assert(cpu.pc == 0 && bc(&cpu) == 0x0101);
    assert(cpu.cyc == 21 && cpu.bus_cyc == 21);
    assert(port_reads == 1 && memory[0x4000] == 0x5a);
    /* INI/IND use B before it is decremented; OUTI/OUTD after. */
    assert(last_port_in == 0x0201);
    assert(last_io_phase == 9);
    assert(phase_count == 3 && phases[0] == 0 && phases[1] == 4 &&
           phases[2] == 12);
}

static void check_indr(void) {
    z80 cpu;
    init(&cpu, 0xba);
    cpu.h = 0x40; cpu.l = 0x01;
    z80_step(&cpu);
    assert(cpu.pc == 0 && bc(&cpu) == 0x0101 && cpu.h == 0x40 && cpu.l == 0x00);
    assert(cpu.cyc == 21 && cpu.bus_cyc == 21);
    assert(port_reads == 1 && memory[0x4001] == 0x5a && last_port_in == 0x0201);
    assert(last_io_phase == 9);
    assert(phase_count == 3 && phases[0] == 0 && phases[1] == 4 &&
           phases[2] == 12);
}

static void check_otir(void) {
    z80 cpu;
    init(&cpu, 0xb3);
    z80_step(&cpu);
    assert(cpu.pc == 0 && bc(&cpu) == 0x0101);
    assert(cpu.cyc == 21 && cpu.bus_cyc == 21);
    assert(port_writes == 1 && last_port_out == 0x0101);
    assert(last_io_phase == 12);
    assert(phase_count == 3 && phases[0] == 0 && phases[1] == 4 &&
           phases[2] == 9);
}

static void check_otdr(void) {
    z80 cpu;
    init(&cpu, 0xbb);
    cpu.h = 0x40; cpu.l = 0x01;
    z80_step(&cpu);
    assert(cpu.pc == 0 && bc(&cpu) == 0x0101 && cpu.h == 0x40 && cpu.l == 0x00);
    assert(cpu.cyc == 21 && cpu.bus_cyc == 21);
    assert(port_writes == 1 && last_port_out == 0x0101);
    assert(last_io_phase == 12);
    assert(phase_count == 3 && phases[0] == 0 && phases[1] == 4 &&
           phases[2] == 9);
}

int main(void) {
    check_ldir();
    check_lddr();
    check_cpir();
    check_cpdr();
    check_inir();
    check_indr();
    check_otir();
    check_otdr();
    puts("Z80 repeated block timing: LDIR/LDDR/CPIR/CPDR/INIR/INDR/OTIR/OTDR bus phases passed");
    return 0;
}
