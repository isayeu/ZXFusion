#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Include the runtime so the test exercises the actual Z80 port path, sample
 * capture, AY phase, beeper DAC and PCM mixer. */
#include "../src/user/zx48.c"

static int16_t captured[4 * ZX48_AUDIO_SAMPLES];
static unsigned int captured_count;
static int pcm_available = 1;
static unsigned int tone_calls;
static unsigned int tone_last;

int zx_pcm_write(const int16_t *samples, unsigned int count) {
    if (!pcm_available) return -1;
    assert(captured_count + count <=
           sizeof(captured) / sizeof(captured[0]));
    for (unsigned int i = 0; i < count; ++i)
        captured[captured_count + i] = samples[i];
    captured_count += count;
    return (int)count;
}

int zx_tone(unsigned int frequency_hz) {
    ++tone_calls;
    tone_last = frequency_hz;
    return 0;
}

/* port_read is reachable from retained runtime code, but this test drives
 * only OUT (FEh) and never reads the keyboard or a pulse stream. */
int zx_spectrum_input_read(const zx_spectrum_input *input, unsigned int port) {
    (void)input;
    (void)port;
    return 0xff;
}

unsigned char zx48_pulse_ear(zx48_pulse *pulse, unsigned long now) {
    (void)pulse;
    (void)now;
    return 0;
}

static const unsigned char idle_code[] = {0xF3, 0x18, 0xFE};
static const unsigned char beeper_code[] = {
    0xF3,                   /* DI */
    0x3E, 0x10,             /* LD A,10h */
    0xD3, 0xFE,             /* OUT (FEh),A: bit 4 high */
    0x06, 0x85,             /* LD B,133 */
    0x10, 0xFE,             /* DJNZ $ */
    0xAF,                   /* XOR A */
    0xD3, 0xFE,             /* OUT (FEh),A: bit 4 low */
    0x06, 0x85,             /* LD B,133 */
    0x10, 0xFE,             /* DJNZ $ */
    0x18, 0xEF              /* JR loop */
};

static void tone_a_registers(unsigned char registers[16]) {
    memset(registers, 0, 16);
    registers[0] = 250;     /* AY tone A period */
    registers[7] = 0xFE;    /* tone A enabled, noise and B/C disabled */
    registers[8] = 15;      /* channel A volume */
}

static void setup_machine(int mode128, int ay_present, int ay_fuller,
                          const unsigned char *registers,
                          const unsigned char *code, unsigned int code_length) {
    memset(&machine, 0, sizeof(machine));
    memset(captured, 0, sizeof(captured));
    captured_count = 0;
    pcm_available = 1;
    tone_calls = 0;
    tone_last = 0;
    machine.mode128 = (unsigned char)mode128;
    machine.ay_present = (unsigned char)ay_present;
    machine.ay_fuller = (unsigned char)ay_fuller;
    if (registers)
        for (unsigned int i = 0; i < 16; ++i)
            machine.ay_registers[i] = registers[i];
    audio_reset(&machine);
    ay_pcm_setup(&machine);
    z80_init(&machine.cpu);
    machine.cpu.userdata = &machine;
    machine.cpu.read_byte = memory_read;
    machine.cpu.write_byte = memory_write;
    machine.cpu.port_out = port_write;
    machine.cpu.pc = 0x8000;
    machine.cpu.sp = mode128 ? 0xBF00 : 0xFF00;
    machine.cpu.iff1 = machine.cpu.iff2 = 0;
    machine.cpu.interrupt_mode = 1;
    for (unsigned int i = 0; i < code_length; ++i)
        memory_write(&machine, (uint16_t)(0x8000u + i), code[i]);
}

static unsigned long run_frame(unsigned long frame_start,
                               unsigned long frame_tstates) {
    unsigned long frame_end = frame_start + frame_tstates;
    beeper_audio_begin(&machine, frame_start, frame_tstates);
    while (machine.cpu.cyc < frame_end) z80_step(&machine.cpu);
    beeper_sample_until(&machine, frame_end);
    update_audio(&machine);
    return frame_end;
}

static unsigned int ay_test_clock(int mode128, int ay_fuller) {
    if (ay_fuller) return 1638190u;
    return mode128 ? 1773450u : 1750000u;
}

static void ay_reference(unsigned int clock, const unsigned char *registers,
                         int16_t *samples, unsigned int count) {
    zx_ay_mixer reference;
    zx_ay_mixer_init(&reference, clock, 44100u);
    for (unsigned int i = 0; i < 16; ++i)
        zx_ay_mixer_write(&reference, (unsigned char)i, registers[i]);
    zx_ay_mixer_render(&reference, samples, count);
}

/* Independent first-frame model of the unrolled 3507-T beeper loop. */
static void check_beeper_first_frame(unsigned long frame_tstates) {
    struct edge { unsigned long cycle; unsigned char level; } edges[128];
    unsigned int edge_count = 0;
    for (unsigned long high = 22, low = 1768;
         high < frame_tstates || low < frame_tstates;
         high += 3507, low += 3507) {
        if (high < frame_tstates)
            edges[edge_count++] = (struct edge){high, 1};
        if (low < frame_tstates)
            edges[edge_count++] = (struct edge){low, 0};
    }
    unsigned int next = 0;
    unsigned char level = 0;
    unsigned int transitions = 0;
    for (unsigned int sample = 0; sample < ZX48_AUDIO_SAMPLES; ++sample) {
        unsigned long time = (unsigned long)sample * frame_tstates /
                             ZX48_AUDIO_SAMPLES;
        while (next < edge_count && edges[next].cycle < time) {
            if (edges[next].level != level) ++transitions;
            level = edges[next++].level;
        }
        assert(machine.beeper_levels[sample] == level);
    }
    assert(transitions > 0);
}

static void check_pcm_ay_only(int mode128) {
    unsigned char registers[16];
    tone_a_registers(registers);
    setup_machine(mode128, 1, 0, registers, idle_code, sizeof(idle_code));
    unsigned long frame_tstates = mode128 ? ZX128_FRAME_TSTATES :
                                           ZX48_FRAME_TSTATES;
    run_frame(0, frame_tstates);
    run_frame(frame_tstates, frame_tstates);
    assert(captured_count == 2u * ZX48_AUDIO_SAMPLES);
    assert(tone_calls == 0);
    assert(machine.ay_pcm_state == 1);
    static int16_t expected[2 * ZX48_AUDIO_SAMPLES];
    ay_reference(ay_test_clock(mode128, 0), registers, expected,
                 2u * ZX48_AUDIO_SAMPLES);
    assert(memcmp(captured, expected, sizeof(expected)) == 0);
}

static void check_pcm_beeper_only(void) {
    setup_machine(0, 0, 0, 0, beeper_code, sizeof(beeper_code));
    zx_beeper_mixer reference;
    zx_beeper_mixer_init(&reference, ZX48_BEEPER_AMPLITUDE, 0);
    run_frame(0, ZX48_FRAME_TSTATES);
    assert(captured_count == ZX48_AUDIO_SAMPLES);
    assert(tone_calls == 0);
    check_beeper_first_frame(ZX48_FRAME_TSTATES);
    for (unsigned int i = 0; i < ZX48_AUDIO_SAMPLES; ++i)
        assert(captured[i] ==
               zx_beeper_mixer_sample(&reference, machine.beeper_levels[i]));
    run_frame(ZX48_FRAME_TSTATES, ZX48_FRAME_TSTATES);
    assert(captured_count == 2u * ZX48_AUDIO_SAMPLES);
    for (unsigned int i = 0; i < ZX48_AUDIO_SAMPLES; ++i)
        assert(captured[ZX48_AUDIO_SAMPLES + i] ==
               zx_beeper_mixer_sample(&reference, machine.beeper_levels[i]));
}

static void check_pcm_mixed(int mode128) {
    unsigned char registers[16];
    tone_a_registers(registers);
    setup_machine(mode128, 1, 0, registers, beeper_code, sizeof(beeper_code));
    unsigned long frame_tstates = mode128 ? ZX128_FRAME_TSTATES :
                                           ZX48_FRAME_TSTATES;
    run_frame(0, frame_tstates);
    assert(captured_count == ZX48_AUDIO_SAMPLES);
    assert(tone_calls == 0);
    check_beeper_first_frame(frame_tstates);
    int16_t ay[ZX48_AUDIO_SAMPLES];
    ay_reference(ay_test_clock(mode128, 0), registers, ay,
                 ZX48_AUDIO_SAMPLES);
    zx_beeper_mixer reference;
    zx_beeper_mixer_init(&reference, ZX48_BEEPER_AMPLITUDE, 0);
    for (unsigned int i = 0; i < ZX48_AUDIO_SAMPLES; ++i) {
        int16_t beeper = zx_beeper_mixer_sample(&reference,
                                                machine.beeper_levels[i]);
        assert(captured[i] == zx_pcm_add_saturating(beeper, ay[i]));
    }
}

static void check_fallback(void) {
    unsigned char registers[16];
    tone_a_registers(registers);

    /* AY-only: the single-voice fallback remains available without AC'97. */
    setup_machine(0, 1, 0, registers, idle_code, sizeof(idle_code));
    pcm_available = 0;
    run_frame(0, ZX48_FRAME_TSTATES);
    assert(captured_count == 0 && tone_calls == 1 && tone_last == 437);
    assert(machine.ay_pcm_state == -1);

    /* Fuller Box AY clock is 1.63819 MHz, so the same period sounds lower. */
    setup_machine(0, 1, 1, registers, idle_code, sizeof(idle_code));
    pcm_available = 0;
    run_frame(0, ZX48_FRAME_TSTATES);
    assert(captured_count == 0 && tone_calls == 1 && tone_last == 409);
    assert(machine.ay_pcm_state == -1);

    /* Beeper: fallback uses the measured bit-4 frequency. */
    setup_machine(0, 0, 0, 0, beeper_code, sizeof(beeper_code));
    pcm_available = 0;
    run_frame(0, ZX48_FRAME_TSTATES);
    assert(captured_count == 0 && tone_calls == 1);
    assert(tone_last >= 900 && tone_last <= 1100);
    assert(machine.ay_pcm_state == -1);

    /* With both sources, the single-voice fallback follows the beeper. */
    setup_machine(0, 1, 0, registers, beeper_code, sizeof(beeper_code));
    pcm_available = 0;
    run_frame(0, ZX48_FRAME_TSTATES);
    assert(captured_count == 0 && tone_calls == 1);
    assert(tone_last >= 900 && tone_last <= 1100);
}

static void check_pcm_ay_only_fuller(void) {
    unsigned char registers[16];
    tone_a_registers(registers);
    setup_machine(0, 1, 1, registers, idle_code, sizeof(idle_code));
    run_frame(0, ZX48_FRAME_TSTATES);
    run_frame(ZX48_FRAME_TSTATES, ZX48_FRAME_TSTATES);
    assert(captured_count == 2u * ZX48_AUDIO_SAMPLES);
    assert(tone_calls == 0);
    assert(machine.ay_pcm_state == 1);
    static int16_t expected[2 * ZX48_AUDIO_SAMPLES];
    ay_reference(1638190u, registers, expected, 2u * ZX48_AUDIO_SAMPLES);
    assert(memcmp(captured, expected, sizeof(expected)) == 0);
}

static void check_ay_ports(void) {
    unsigned char registers[16] = {0};

    for (int mode128 = 0; mode128 < 2; ++mode128) {
        setup_machine(mode128, 1, 0, registers, idle_code, sizeof(idle_code));
        port_write(&machine.cpu, 0xFFFD, 7);
        port_write(&machine.cpu, 0xBFFD, 0x7E);
        assert(machine.ay_selected == 7);
        assert(port_read(&machine.cpu, 0xFFFD) == 7);
        assert(port_read(&machine.cpu, 0xBFFD) == 0x7E);
    }

    setup_machine(0, 1, 1, registers, idle_code, sizeof(idle_code));
    port_write(&machine.cpu, 0x003F, 7);
    port_write(&machine.cpu, 0x005F, 0x7E);
    assert(machine.ay_selected == 7);
    assert(port_read(&machine.cpu, 0x003F) == 7);
    assert(port_read(&machine.cpu, 0x005F) == 0x7E);
    /* The standard 128K ports are not decoded on a Fuller Box. */
    port_write(&machine.cpu, 0xFFFD, 0);
    port_write(&machine.cpu, 0xBFFD, 0x12);
    assert(machine.ay_selected == 7);
    assert(machine.ay_registers[7] == 0x7E);
    /* Fuller joystick: active low F--RLDU; bits 6, 5 and 0 stay high. */
    machine.input.controls = ZX_GAME_FIRE | ZX_GAME_RIGHT |
                             ZX_GAME_LEFT | ZX_GAME_DOWN | ZX_GAME_UP;
    assert(port_read(&machine.cpu, 0x007F) == 0x61);
    machine.input.controls = 0;
    assert(port_read(&machine.cpu, 0x007F) == 0xFF);
}

int main(void) {
    check_pcm_ay_only(0);
    check_pcm_ay_only(1);
    check_pcm_ay_only_fuller();
    check_pcm_beeper_only();
    check_pcm_mixed(0);
    check_pcm_mixed(1);
    check_fallback();
    check_ay_ports();
    puts("ZX48 audio: T-state beeper, AY phase, mixed PCM, Fuller Box ports/clocks and PC-speaker fallback passed");
    return 0;
}
