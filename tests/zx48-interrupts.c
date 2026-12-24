#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "z80/z80.h"
#include "zx48_timing.h"
#include "zx48_z80.h"

static unsigned char ram[65536];
static unsigned char banks[8][16384];
static unsigned char snapshot[131200];
static unsigned char ay[16];
static int mode128;

static unsigned char read_byte(void *context, uint16_t address) {
    (void)context;
    return ram[address];
}

static void write_byte(void *context, uint16_t address, unsigned char byte) {
    (void)context;
    ram[address] = byte;
}

static bool ula_int(z80 *cpu) {
    cpu->int_data = 0xff;
    return zx48_frame_int_active(cpu->cyc, mode128);
}

static void reset(z80 *cpu, int banked) {
    memset(ram, 0, sizeof(ram));
    z80_init(cpu);
    cpu->read_byte = read_byte;
    cpu->write_byte = write_byte;
    cpu->int_line = ula_int;
    cpu->pc = 0x8000;
    cpu->sp = 0xfffe;
    cpu->interrupt_mode = 1;
    mode128 = banked;
}

static unsigned int stack_pc(const z80 *cpu) {
    return ram[cpu->sp] | ((unsigned int)ram[(uint16_t)(cpu->sp + 1)] << 8);
}

static void pulse_boundaries(void) {
    /* Check every possible NOP completion around the pulse's trailing edge,
     * including a NOP straddling a new frame and subsequent frame periods. */
    const unsigned long frames[] = {69888, 70908};
    const unsigned int lengths[] = {32, 36};
    for (int model = 0; model < 2; ++model) {
        for (unsigned int n = 1; n <= 3; ++n) {
            for (unsigned int phase = 0; phase <= 40; ++phase) {
                z80 cpu;
                reset(&cpu, model);
                cpu.iff1 = cpu.iff2 = 1;
                unsigned long boundary = frames[model] * n + phase;
                cpu.cyc = boundary - 4;
                z80_step(&cpu);
                int accepted = phase < lengths[model];
                assert(cpu.pc == (accepted ? 0x38 : 0x8001));
                assert(cpu.cyc == boundary + (accepted ? 13 : 0));
                assert(cpu.r == (accepted ? 2 : 1));
                assert(!cpu.int_pending);
                if (accepted) assert(stack_pc(&cpu) == 0x8001);
            }
        }
    }
}

static void ei_delay_and_expiry(void) {
    for (int model = 0; model < 2; ++model) {
        for (unsigned int start = 0; start < 40; ++start) {
            z80 cpu;
            reset(&cpu, model);
            ram[0x8000] = 0xfb; /* EI */
            ram[0x8001] = 0x3e; ram[0x8002] = 0x42; /* LD A,42 */
            cpu.cyc = start;
            z80_step(&cpu);
            assert(cpu.pc == 0x8001 && cpu.iff_delay == 1);
            z80_step(&cpu);
            int accepted = start + 11 < (model ? 36u : 32u);
            assert(cpu.a == 0x42);
            assert(cpu.pc == (accepted ? 0x38 : 0x8003));
            if (accepted) assert(stack_pc(&cpu) == 0x8003);
            assert(!cpu.int_pending);
        }
    }
    z80 cpu;
    reset(&cpu, 0);
    ram[0x8000] = 0xfb; ram[0x8001] = 0xf3; /* EI; DI */
    z80_step(&cpu); z80_step(&cpu);
    assert(cpu.pc == 0x8002 && !cpu.iff1 && !cpu.iff2);
    /* DI throughout a pulse must not leave a request waiting for a late EI. */
    while (cpu.cyc < 40) z80_step(&cpu);
    ram[cpu.pc] = 0xfb;
    z80_step(&cpu); z80_step(&cpu);
    assert(cpu.pc != 0x38 && cpu.iff1 && !cpu.int_pending);
    cpu.cyc = 69884;
    z80_step(&cpu);
    assert(cpu.pc == 0x38 && cpu.cyc == 69901);
}

static void halt_and_modes(void) {
    for (unsigned int mode = 0; mode < 3; ++mode) {
        z80 cpu;
        reset(&cpu, 0);
        cpu.interrupt_mode = mode;
        cpu.i = 0xff;
        ram[0xffff] = 0x34; ram[0] = 0x12; /* IM2 vector wraps at FFFF. */
        ram[0x8000] = 0xfb; ram[0x8001] = 0x76; /* EI; HALT */
        cpu.cyc = 69880;
        z80_step(&cpu);
        assert(cpu.pc == 0x8001);
        z80_step(&cpu);
        assert(!cpu.halted && !cpu.iff1 && !cpu.iff2);
        assert(cpu.pc == (mode == 2 ? 0x1234 : 0x38));
        assert(cpu.cyc == 69888 + (mode == 2 ? 19u : 13u));
        assert(cpu.r == 3 && stack_pc(&cpu) == 0x8002);
    }
    z80 cpu;
    reset(&cpu, 0);
    cpu.cyc = 32;
    ram[0x8000] = 0x76;
    cpu.iff1 = cpu.iff2 = 1;
    z80_step(&cpu); z80_step(&cpu);
    assert(cpu.halted && cpu.pc == 0x8001);
    cpu.cyc = 69884;
    z80_step(&cpu);
    assert(!cpu.halted && cpu.pc == 0x38 && stack_pc(&cpu) == 0x8001);
}

static void nmi_priority(void) {
    z80 cpu;
    reset(&cpu, 0);
    cpu.iff1 = cpu.iff2 = 1;
    ram[0x66] = 0xed; ram[0x67] = 0x45; /* RETN */
    z80_gen_nmi(&cpu);
    z80_step(&cpu);
    assert(cpu.pc == 0x66 && cpu.cyc == 15 && !cpu.iff1 && cpu.iff2);
    z80_step(&cpu); /* RETN finishes at 29: ULA is still asserted. */
    assert(cpu.pc == 0x38 && cpu.cyc == 42 && stack_pc(&cpu) == 0x8001);
}

static void restored_phase(void) {
    const unsigned int phases[] = {0, 31, 32, 35, 36, 69887};
    for (int model = 0; model < 3; ++model) {
        for (unsigned int i = 0; i < sizeof(phases) / sizeof(phases[0]); ++i) {
            z80 cpu;
            reset(&cpu, model != 0);
            cpu.iff1 = cpu.iff2 = 1;
            cpu.cyc = phases[i];
            unsigned int size = zx48_save_z80(snapshot, sizeof(snapshot),
                ram, banks, &cpu, 0, model != 0, model == 2, model != 0,
                0, 0, 0, ay);
            assert(size);
            assert(zx48_z80_is_128(snapshot, size) == (model != 0));
            assert(zx48_z80_is_plus2(snapshot, size) == (model == 2));
            reset(&cpu, model != 0);
            unsigned char border, paging;
            int result = model ? zx48_load_z80_128(snapshot, size, banks,
                &cpu, &border, &paging) : zx48_load_z80(snapshot, size, ram,
                &cpu, &border);
            assert(result == ZX48_Z80_OK);
            cpu.cyc = zx48_z80_frame_phase(snapshot, size, model != 0);
            assert(cpu.cyc == phases[i]);
            /* Match the runtime's first instruction-boundary sample. */
            if (ula_int(&cpu)) z80_pulse_int(&cpu, 0xff);
            assert(cpu.pc == (phases[i] < (model ? 36u : 32u) ? 0x38 : 0x8000));
        }
    }
}

static void compressed_roundtrip(void) {
    static unsigned char expected_ram[65536], expected_banks[8][16384];
    for (int model=0; model<3; ++model) for (int pattern=0; pattern<3; ++pattern) {
        z80 cpu;
        reset(&cpu, model != 0);
        unsigned int state=0x12345678u;
        for (unsigned int i=0; i<sizeof(expected_banks); ++i) {
            state=state*1664525u+1013904223u;
            unsigned char value=pattern==0 ? 0xed : pattern==1 ?
                (unsigned char)(state>>24) : (i%257<255 ? 0xed : 0x42);
            ((unsigned char *)banks)[i]=value;
            if (i<sizeof(ram)) ram[i]=value;
        }
        memcpy(expected_ram,ram,sizeof(ram));
        memcpy(expected_banks,banks,sizeof(banks));
        unsigned int size=zx48_save_z80(snapshot,sizeof(snapshot),ram,banks,&cpu,
            3,model!=0,model==2,model!=0,0,0,0,ay);
        assert(size);
        if (pattern==0) assert(size<4096);
        memset(ram,0,sizeof(ram)); memset(banks,0,sizeof(banks));
        unsigned char border,paging;
        int result=model ? zx48_load_z80_128(snapshot,size,banks,&cpu,&border,&paging) :
            zx48_load_z80(snapshot,size,ram,&cpu,&border);
        assert(result==ZX48_Z80_OK && border==3);
        if (model) assert(!memcmp(banks,expected_banks,sizeof(banks)));
        else assert(!memcmp(ram+16384,expected_ram+16384,49152));
    }
}

static void plus3_snapshot_roundtrip(void) {
    static unsigned char expected[8][16384];
    z80 cpu;
    unsigned char border = 0;
    unsigned char paging = 0x35, port1ffd = 0x05;
    unsigned char paging_out = 0, port1ffd_out = 0;
    unsigned char selected = 9;
    reset(&cpu, 1);
    for (unsigned int i = 0; i < sizeof(expected); ++i) {
        unsigned char value = (unsigned char)(i * 29u + 7u);
        ((unsigned char *)banks)[i] = value;
        ((unsigned char *)expected)[i] = value;
    }
    for (unsigned int i = 0; i < 16u; ++i) ay[i] = (unsigned char)(i * 11u + 3u);
    unsigned int size = zx48_save_z80_mode(snapshot, sizeof(snapshot), ram,
        banks, &cpu, border, 1, 0, 0, 1, port1ffd, 1, 0, paging,
        selected, ay);
    assert(size && size <= 131183u);
    assert(snapshot[30] == 55 && snapshot[31] == 0);
    assert(snapshot[34] == 7);
    assert(snapshot[35] == (paging & 0x3fu));
    assert(snapshot[86] == port1ffd);
    assert(snapshot[38] == selected);
    for (unsigned int i = 0; i < 16u; ++i)
        assert(snapshot[39 + i] == ay[i]);
    assert(zx48_z80_has_ay(snapshot, size));
    assert(zx48_z80_is_128(snapshot, size));
    assert(zx48_z80_is_plus3(snapshot, size));
    assert(!zx48_z80_is_plus2(snapshot, size));
    memset(banks, 0, sizeof(banks));
    assert(zx48_load_z80_128_mode(snapshot, size, banks, &cpu, &border,
                                  &paging_out, &port1ffd_out) == ZX48_Z80_OK);
    assert(paging_out == (paging & 0x3fu));
    assert(port1ffd_out == port1ffd);
    assert(!memcmp(banks, expected, sizeof(expected)));

    /* XZX-Pro-style +3 hardware mode 8 and +2A mode 13 also belong here. */
    snapshot[34] = 8;
    assert(zx48_z80_is_plus3(snapshot, size));
    assert(!zx48_z80_is_plus2(snapshot, size));
    snapshot[34] = 13;
    assert(zx48_z80_is_plus3(snapshot, size));
    assert(!zx48_z80_is_plus2(snapshot, size));
}

static void sixteen_k_snapshot(void) {
    z80 cpu;
    unsigned char border = 2;
    reset(&cpu, 0);
    cpu.pc = 0x6000;
    cpu.sp = 0x7ffe;
    ram[0x4000] = 0x5a;
    ram[0x6000] = 0x76;
    unsigned int size = zx48_save_z80_mode(snapshot, sizeof(snapshot), ram,
        banks, &cpu, border, 0, 0, 1, 0, 0, 0, 0, 0, 0, ay);
    assert(size);
    assert(snapshot[30] == 54 && snapshot[31] == 0);
    assert(snapshot[34] == 0 && (snapshot[37] & 0x80u));
    assert(zx48_z80_is_16k(snapshot, size));
    assert(!zx48_z80_is_128(snapshot, size));
    assert(!zx48_z80_is_plus2(snapshot, size));
    assert(!zx48_z80_is_plus3(snapshot, size));
    z80 loaded;
    reset(&loaded, 0);
    assert(zx48_load_z80(snapshot, size, ram, &loaded, &border) ==
           ZX48_Z80_OK);
    assert(loaded.pc == 0x6000 && loaded.sp == 0x7ffe && border == 2);
    assert(ram[0x4000] == 0x5a && ram[0x6000] == 0x76);
}

static void fuller_flags(void) {
    z80 cpu;
    unsigned char border, paging;
    reset(&cpu, 0);
    unsigned int size = zx48_save_z80(snapshot, sizeof(snapshot), ram, banks,
        &cpu, 0, 0, 0, 1, 1, 0, 5, ay);
    assert(size && (snapshot[37] & 0x44u) == 0x44u);
    assert(zx48_z80_has_ay(snapshot, size));
    assert(zx48_z80_is_fuller(snapshot, size));
    assert(zx48_load_z80(snapshot, size, ram, &cpu, &border) == ZX48_Z80_OK);

    reset(&cpu, 1);
    size = zx48_save_z80(snapshot, sizeof(snapshot), ram, banks,
        &cpu, 0, 1, 0, 1, 1, 0, 5, ay);
    assert(size && zx48_z80_is_fuller(snapshot, size));
    assert(zx48_load_z80_128(snapshot, size, banks, &cpu, &border, &paging) ==
           ZX48_Z80_UNSUPPORTED_MACHINE);

    reset(&cpu, 0);
    size = zx48_save_z80(snapshot, sizeof(snapshot), ram, banks,
        &cpu, 0, 0, 0, 1, 0, 0, 5, ay);
    assert(size && zx48_z80_has_ay(snapshot, size));
    assert(!zx48_z80_is_fuller(snapshot, size));
    assert(zx48_load_z80(snapshot, size, ram, &cpu, &border) == ZX48_Z80_OK);
}

static void ay_roundtrip(void) {
    static const unsigned char masks[16] = {
        0xff, 0x0f, 0xff, 0x0f, 0xff, 0x0f, 0x1f, 0xff,
        0x1f, 0x1f, 0x1f, 0xff, 0xff, 0x0f, 0xff, 0xff
    };
    for (int mode = 0; mode < 4; ++mode) {
        int banked = mode >= 2;
        int plus2 = mode == 3;
        int fuller = mode == 1;
        z80 cpu;
        unsigned char border = 0, paging = (unsigned char)(0x30u + (unsigned)mode);
        unsigned char selected = (unsigned char)(5 + mode);
        unsigned char paging_out = 0;
        reset(&cpu, banked);
        for (unsigned int i = 0; i < 16u; ++i)
            ay[i] = (unsigned char)((i * 37u + 9u + (unsigned int)mode) &
                                    masks[i]);
        unsigned int size = zx48_save_z80(snapshot, sizeof(snapshot), ram,
            banks, &cpu, border, banked, plus2, 1, fuller, paging,
            selected, ay);
        assert(size);
        assert(zx48_z80_has_ay(snapshot, size));
        assert(zx48_z80_is_fuller(snapshot, size) == fuller);
        assert(zx48_z80_is_128(snapshot, size) == banked);
        assert(zx48_z80_is_plus2(snapshot, size) == plus2);
        assert((snapshot[38] & 15u) == selected);
        for (unsigned int i = 0; i < 16u; ++i)
            assert(snapshot[39 + i] == ay[i]);
        if (banked) {
            assert(zx48_load_z80_128(snapshot, size, banks, &cpu, &border,
                                     &paging_out) == ZX48_Z80_OK);
            assert(paging_out == (paging & 0x3fu));
        } else {
            assert(zx48_load_z80(snapshot, size, ram, &cpu, &border) ==
                   ZX48_Z80_OK);
        }
    }
}

int main(void) {
    pulse_boundaries();
    ei_delay_and_expiry();
    halt_and_modes();
    nmi_priority();
    restored_phase();
    compressed_roundtrip();
    plus3_snapshot_roundtrip();
    sixteen_k_snapshot();
    fuller_flags();
    ay_roundtrip();
    puts("ZX48 interrupt checks passed: pulse edges, EI/DI, HALT, IM0/1/2, NMI, snapshot phase, compressed/raw RAM, Fuller flags, +2A/+3 .Z80 snapshots, 16K hardware modifier and AY register/selection roundtrip");
    return 0;
}
