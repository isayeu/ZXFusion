#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "z80/z80.h"

static unsigned char memory[65536];
static unsigned long phases[16];
static unsigned int phase_count;
static int wait_enabled;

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
    if (wait_enabled && address >= 0x4000u && address < 0x8000u) return 3;
    return 0;
}

static void begin(z80 *cpu, uint16_t pc, uint16_t sp, int contended) {
    memset(memory, 0, sizeof(memory));
    z80_init(cpu);
    cpu->read_byte = read_byte;
    cpu->write_byte = write_byte;
    cpu->memory_wait = memory_wait;
    cpu->pc = pc;
    cpu->sp = sp;
    wait_enabled = contended;
    phase_count = 0;
}

static void expect(const z80 *cpu, const unsigned long *expected,
                   unsigned int count, unsigned long cyc, unsigned long bus) {
    assert(phase_count == count);
    for (unsigned int i = 0; i < count; ++i) assert(phases[i] == expected[i]);
    assert(cpu->cyc == cyc);
    assert(cpu->bus_cyc == bus);
}

int main(void) {
    z80 cpu;
    static const unsigned long call_phases[] = {0, 4, 7, 11, 14};
    static const unsigned long call_operand[] = {0, 4, 7};
    static const unsigned long push_phases[] = {0, 5, 8};
    static const unsigned long pop_phases[] = {0, 4, 7};
    static const unsigned long ret_cc_taken[] = {0, 5, 8};
    static const unsigned long ret_cc_skipped[] = {0};
    static const unsigned long jr_operand[] = {0, 4};
    static const unsigned long push_ix_phases[] = {0, 4, 9, 12};
    static const unsigned long jp_phases[] = {0, 4, 7};
    static const unsigned long push_contended[] = {0, 5, 11};
    static const unsigned long call_contended[] = {0, 4, 7, 11, 17};
    static const unsigned long push_ix_contended[] = {0, 4, 9, 15};
    static const unsigned long ex_sp_hl_phases[] = {0, 4, 7, 11, 14};
    static const unsigned long ex_sp_ix_phases[] = {0, 4, 8, 11, 15, 18};
    static const unsigned long rld_phases[] = {0, 4, 8, 15};
    static const unsigned long reti_phases[] = {0, 4, 8, 11};
    static const unsigned long ex_sp_hl_contended[] = {0, 4, 10, 17, 23};
    static const unsigned long rld_contended[] = {0, 4, 8, 18};

    /* CALL nn: the extra internal T-state separates operand reads from the
     * two return-address stack writes. */
    begin(&cpu, 0x0000, 0x7002, 0);
    memory[0] = 0xCD; memory[1] = 0x34; memory[2] = 0x12;
    z80_step(&cpu);
    expect(&cpu, call_phases, 5, 17, 17);
    assert(cpu.pc == 0x1234 && cpu.sp == 0x7000);
    assert(memory[0x7000] == 0x03 && memory[0x7001] == 0x00);

    /* CALL cc: taken adds the internal T-state, not-taken does not. */
    begin(&cpu, 0x0000, 0x7002, 0);
    memory[0] = 0xC4; memory[1] = 0x34; memory[2] = 0x12;
    cpu.zf = 0;
    z80_step(&cpu);
    expect(&cpu, call_phases, 5, 17, 17);
    assert(cpu.pc == 0x1234);
    begin(&cpu, 0x0000, 0x7002, 0);
    memory[0] = 0xC4; memory[1] = 0x34; memory[2] = 0x12;
    cpu.zf = 1;
    z80_step(&cpu);
    expect(&cpu, call_operand, 3, 10, 10);
    assert(cpu.pc == 0x0003 && cpu.sp == 0x7002);

    /* RST n: one internal T-state before the stack writes. */
    begin(&cpu, 0x0000, 0x7002, 0);
    memory[0] = 0xFF;
    z80_step(&cpu);
    expect(&cpu, push_phases, 3, 11, 11);
    assert(cpu.pc == 0x0038 && cpu.sp == 0x7000);
    assert(memory[0x7000] == 0x01 && memory[0x7001] == 0x00);

    /* PUSH/POP register instructions. */
    begin(&cpu, 0x0000, 0x7002, 0);
    memory[0] = 0xC5;
    cpu.b = 0x12; cpu.c = 0x34;
    z80_step(&cpu);
    expect(&cpu, push_phases, 3, 11, 11);
    assert(cpu.sp == 0x7000);
    assert(memory[0x7000] == 0x34 && memory[0x7001] == 0x12);
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0xC1;
    memory[0x7000] = 0x34; memory[0x7001] = 0x12;
    z80_step(&cpu);
    expect(&cpu, pop_phases, 3, 10, 10);
    assert(cpu.sp == 0x7002 && cpu.b == 0x12 && cpu.c == 0x34);

    /* RET and conditional RET: the conditional form checks its condition
     * before the two stack reads. */
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0xC9;
    memory[0x7000] = 0x34; memory[0x7001] = 0x12;
    z80_step(&cpu);
    expect(&cpu, pop_phases, 3, 10, 10);
    assert(cpu.pc == 0x1234 && cpu.sp == 0x7002);
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0xC8;
    memory[0x7000] = 0x34; memory[0x7001] = 0x12;
    cpu.zf = 1;
    z80_step(&cpu);
    expect(&cpu, ret_cc_taken, 3, 11, 11);
    assert(cpu.pc == 0x1234);
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0xC8;
    cpu.zf = 0;
    z80_step(&cpu);
    expect(&cpu, ret_cc_skipped, 1, 5, 5);
    assert(cpu.pc == 0x0001 && cpu.sp == 0x7000);

    /* DJNZ and JR internal T-states. */
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0x10; memory[1] = 0xFE;
    cpu.b = 2;
    z80_step(&cpu);
    expect(&cpu, jr_operand, 2, 13, 13);
    assert(cpu.pc == 0x0000 && cpu.b == 1);
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0x10; memory[1] = 0xFE;
    cpu.b = 1;
    z80_step(&cpu);
    expect(&cpu, jr_operand, 2, 8, 8);
    assert(cpu.pc == 0x0002 && cpu.b == 0);
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0x18; memory[1] = 0xFE;
    z80_step(&cpu);
    expect(&cpu, jr_operand, 2, 12, 12);
    assert(cpu.pc == 0x0000);
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0x20; memory[1] = 0xFE;
    cpu.zf = 0;
    z80_step(&cpu);
    expect(&cpu, jr_operand, 2, 12, 12);
    assert(cpu.pc == 0x0000);
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0x20; memory[1] = 0xFE;
    cpu.zf = 1;
    z80_step(&cpu);
    expect(&cpu, jr_operand, 2, 7, 7);
    assert(cpu.pc == 0x0002);

    /* JP family has no trailing internal T-state. */
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0xC3; memory[1] = 0x34; memory[2] = 0x12;
    z80_step(&cpu);
    expect(&cpu, jp_phases, 3, 10, 10);
    assert(cpu.pc == 0x1234);

    /* Prefixed PUSH IX/IY also has one internal T-state before the stack
     * writes, after the prefix and opcode fetches. */
    begin(&cpu, 0x0000, 0x7002, 0);
    memory[0] = 0xDD; memory[1] = 0xE5;
    cpu.ix = 0x1234;
    z80_step(&cpu);
    expect(&cpu, push_ix_phases, 4, 15, 15);
    assert(cpu.sp == 0x7000);
    assert(memory[0x7000] == 0x34 && memory[0x7001] == 0x12);

    /* EX (SP),HL has an internal T-state after the second stack read and
     * two more T-states after the second stack write. */
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0xE3;
    memory[0x7000] = 0x34; memory[0x7001] = 0x12;
    cpu.h = 0xAB; cpu.l = 0xCD;
    z80_step(&cpu);
    expect(&cpu, ex_sp_hl_phases, 5, 19, 19);
    assert(cpu.sp == 0x7000 && cpu.h == 0x12 && cpu.l == 0x34);
    assert(memory[0x7000] == 0xCD && memory[0x7001] == 0xAB);

    /* The indexed exchange adds the DD/FD prefix fetch before the exchange. */
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0xDD; memory[1] = 0xE3;
    memory[0x7000] = 0x34; memory[0x7001] = 0x12;
    cpu.ix = 0xABCD;
    z80_step(&cpu);
    expect(&cpu, ex_sp_ix_phases, 6, 23, 23);
    assert(cpu.ix == 0x1234);
    assert(memory[0x7000] == 0xCD && memory[0x7001] == 0xAB);

    /* RLD/RRD spend four internal T-states between the read and write of
     * the same contended memory location. */
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0xED; memory[1] = 0x6F;
    memory[0x7000] = 0x34;
    cpu.h = 0x70; cpu.l = 0x00; cpu.a = 0x12;
    z80_step(&cpu);
    expect(&cpu, rld_phases, 4, 18, 18);
    assert(cpu.a == 0x13 && memory[0x7000] == 0x42);
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0xED; memory[1] = 0x67;
    memory[0x7000] = 0x34;
    cpu.h = 0x70; cpu.l = 0x00; cpu.a = 0x12;
    z80_step(&cpu);
    expect(&cpu, rld_phases, 4, 18, 18);
    assert(cpu.a == 0x14 && memory[0x7000] == 0x23);

    /* RETI/RETN only add the ED prefix; both stack reads are still three T. */
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0xED; memory[1] = 0x4D;
    memory[0x7000] = 0x34; memory[0x7001] = 0x12;
    z80_step(&cpu);
    expect(&cpu, reti_phases, 4, 14, 14);
    assert(cpu.pc == 0x1234 && cpu.sp == 0x7002);
    begin(&cpu, 0x0000, 0x7000, 0);
    memory[0] = 0xED; memory[1] = 0x45;
    memory[0x7000] = 0x34; memory[0x7001] = 0x12;
    cpu.iff2 = 1;
    z80_step(&cpu);
    expect(&cpu, reti_phases, 4, 14, 14);
    assert(cpu.pc == 0x1234 && cpu.sp == 0x7002 && cpu.iff1);

    /* Contended stack accesses confirm that the internal T-state moves the
     * stack write/read phases into the right contended T-states. */
    begin(&cpu, 0x0000, 0x7002, 1);
    memory[0] = 0xC5;
    z80_step(&cpu);
    expect(&cpu, push_contended, 3, 17, 17);
    begin(&cpu, 0x0000, 0x7002, 1);
    memory[0] = 0xCD; memory[1] = 0x34; memory[2] = 0x12;
    z80_step(&cpu);
    expect(&cpu, call_contended, 5, 23, 23);
    begin(&cpu, 0x0000, 0x7000, 1);
    memory[0] = 0xC8;
    memory[0x7000] = 0x34; memory[0x7001] = 0x12;
    cpu.zf = 1;
    z80_step(&cpu);
    expect(&cpu, push_contended, 3, 17, 17);
    begin(&cpu, 0x0000, 0x7002, 1);
    memory[0] = 0xDD; memory[1] = 0xE5;
    cpu.ix = 0x1234;
    z80_step(&cpu);
    expect(&cpu, push_ix_contended, 4, 21, 21);
    begin(&cpu, 0x0000, 0x7000, 1);
    memory[0] = 0xE3;
    memory[0x7000] = 0x34; memory[0x7001] = 0x12;
    cpu.h = 0xAB; cpu.l = 0xCD;
    z80_step(&cpu);
    expect(&cpu, ex_sp_hl_contended, 5, 31, 31);
    begin(&cpu, 0x0000, 0x7000, 1);
    memory[0] = 0xED; memory[1] = 0x6F;
    memory[0x7000] = 0x34;
    cpu.h = 0x70; cpu.l = 0x00; cpu.a = 0x12;
    z80_step(&cpu);
    expect(&cpu, rld_contended, 4, 24, 24);

    puts("Z80 internal T-state bus phases: CALL/RST/PUSH/EX (SP)/RLD/RETI/DJNZ/JR passed");
    return 0;
}
