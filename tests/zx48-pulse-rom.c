#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Include the actual runtime and run the real 48K ROM LD-BYTES routine with
 * the waveform pulse engine, so leader/sync/edge timing is checked against
 * the ROM rather than only against the pulse generator's own state. */
#include "../src/user/zx48.c"

int zx_pcm_write(const int16_t *samples, unsigned int count) {
    (void)samples;
    return (int)count;
}

int zx_tone(unsigned int frequency_hz) {
    (void)frequency_hz;
    return 0;
}

int zx_spectrum_input_read(const zx_spectrum_input *input, unsigned int port) {
    (void)input;
    (void)port;
    return 0xff;
}

static void corpus_vdisk_path(char *buffer, size_t size, const char *name) {
    const char *root = getenv("ZXFUSION_CORPUS_DIR");
    if (!root || !*root) root = "external";
    snprintf(buffer, size, "%s/vdisk/%s", root, name);
}

int main(void) {
    memset(&machine, 0, sizeof(machine));
    char rom_path[4096];
    corpus_vdisk_path(rom_path, sizeof(rom_path), "48.ROM");
    FILE *rom = fopen(rom_path, "rb");
    assert(rom);
    assert(fread(machine.memory, 1, 16384, rom) == 16384);
    fclose(rom);
    FILE *tap = fopen("vdisk/PULSEBAS.TAP", "rb");
    assert(tap);
    assert(fseek(tap, 0, SEEK_END) == 0);
    long tape_size = ftell(tap);
    assert(tape_size > 21 && tape_size < (long)sizeof(machine.file));
    assert(fseek(tap, 0, SEEK_SET) == 0);
    assert(fread(machine.file, 1, (size_t)tape_size, tap) ==
           (size_t)tape_size);
    fclose(tap);

    machine.mode128 = 0;
    machine.ay_present = 0;
    machine.input_mode = 0;
    machine.rom_present = 1;
    machine.tape_size = (unsigned int)tape_size;
    machine.pulse_mode = 1;
    machine.pulse_format = ZX48_PULSE_TAP;
    init_cpu(&machine);
    machine.cpu.a = 0x00;
    machine.cpu.d = 0x00;
    machine.cpu.e = 17; /* header data bytes; checksum follows separately */
    machine.cpu.ix = 0x8100;
    machine.cpu.sp = 0x7FFE;
    machine.cpu.pc = 0x0556;
    machine.cpu.cf = 1;
    machine.cpu.iff1 = machine.cpu.iff2 = 0;
    machine.cpu.interrupt_mode = 1;
    memory_write(&machine, 0x7FFE, 0x00);
    memory_write(&machine, 0x7FFF, 0x90); /* return sentinel 0x9000 */
    machine.memory[0x5c48] = 0x38;        /* white border for SA/LD-RET */
    memset(machine.memory + 0x8100, 0, 17);

    machine.pulse_started = zx48_pulse_start(
        &machine.pulse, machine.file, machine.tape_size,
        ZX48_PULSE_TAP, 0);
    assert(machine.pulse_started == 1);

    static unsigned short trace_pc[64];
    static unsigned char trace_a[64];
    static unsigned char trace_f[64];
    unsigned int trace_count = 0;
    unsigned long steps = 0;
    while (machine.cpu.pc != 0x9000 && steps < 12000000ul) {
        trace_pc[trace_count & 63u] = machine.cpu.pc;
        trace_a[trace_count & 63u] = machine.cpu.a;
        trace_f[trace_count & 63u] =
            (unsigned char)((machine.cpu.sf << 7) |
                            (machine.cpu.zf << 6) |
                            (machine.cpu.hf << 4) |
                            (machine.cpu.pf << 2) |
                            (machine.cpu.nf << 1) |
                            machine.cpu.cf);
        ++trace_count;
        z80_step(&machine.cpu);
        ++steps;
    }
    if (machine.cpu.pc != 0x9000) {
        fprintf(stderr, "ROM pulse load stalled: pc=%04x cyc=%lu steps=%lu "
                        "pilot_left=%u ear=%u\n",
                machine.cpu.pc, machine.cpu.cyc, steps,
                machine.pulse.pilot_left, machine.pulse.ear);
        return 1;
    }
    if (machine.cpu.cf != 1) {
        fprintf(stderr, "ROM pulse load returned with carry clear: "
                        "pc=%04x cyc=%lu steps=%lu a=%02x h=%02x "
                        "l=%02x d=%02x e=%02x f=%02x "
                        "pulse_stage=%u ear=%u pilot_left=%u "
                        "block_len=%u byte_index=%u bit_index=%u "
                        "bits_left=%u used_last=%u\n",
                machine.cpu.pc, machine.cpu.cyc, steps, machine.cpu.a,
                machine.cpu.h, machine.cpu.l, machine.cpu.d, machine.cpu.e,
                (unsigned int)(machine.cpu.sf << 7) |
                (unsigned int)(machine.cpu.zf << 6) |
                (unsigned int)(machine.cpu.hf << 4) |
                (unsigned int)(machine.cpu.pf << 2) |
                (unsigned int)(machine.cpu.nf << 1) |
                (unsigned int)machine.cpu.cf,
                machine.pulse.stage, machine.pulse.ear,
                machine.pulse.pilot_left, machine.pulse.block.length,
                machine.pulse.byte_index, machine.pulse.bit_index,
                machine.pulse.bits_left, machine.pulse.block.used_last);
        fprintf(stderr, "loaded:");
        for (unsigned int i = 0; i < 18; ++i)
            fprintf(stderr, " %02x", machine.memory[0x8100 + i]);
        fputc('\n', stderr);
        fprintf(stderr, "pulse block last byte=%02x length=%u\n",
                machine.pulse.block.data[18], machine.pulse.block.length);
        fprintf(stderr, "last PCs:");
        unsigned int begin = trace_count > 64 ? trace_count - 64 : 0;
        for (unsigned int i = begin; i < trace_count; ++i)
            fprintf(stderr, " %04x/%02x/%02x", trace_pc[i & 63u],
                    trace_a[i & 63u], trace_f[i & 63u]);
        fputc('\n', stderr);
        return 1;
    }
    assert(machine.cpu.sp == 0x8000);
    static const unsigned char expected[] = {
        0x00, 'P', 'U', 'L', 'S', 'E', 'B', 'A', 'S', ' ', ' ',
        0x0F, 0x00, 0x00, 0x80, 0x0F, 0x00,
    };
    assert(memcmp(machine.memory + 0x8100, expected, sizeof(expected)) == 0);
    printf("ZX48 pulse ROM: header loaded via real 48K LD-BYTES in %lu steps, "
           "%lu T-states\n", steps, machine.cpu.cyc);
    return 0;
}
