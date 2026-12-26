#include <assert.h>
#include <math.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include "../src/user/playwav.c"

/* The host WAV test does not exercise the Ogg decoder. */
int ogg_decode_open(ogg_stream *stream, int fd) {
    (void)stream; (void)fd; return -1;
}
int ogg_decode_read(ogg_stream *stream, int16_t *pcm, unsigned int frames) {
    (void)stream; (void)pcm; (void)frames; return 0;
}
void ogg_decode_close(ogg_stream *stream) { (void)stream; }

/* This host test covers WAV only; the STC path has its own test. */
int zx_read_file(const char *path, char *buffer, zx_size_t capacity) {
    (void)path; (void)buffer; (void)capacity; return -1;
}
int zx_stc_player_init(zx_stc_player *player, const uint8_t *data,
                       uint32_t size) {
    (void)player; (void)data; (void)size; return -1;
}
int zx_stc_player_frame(zx_stc_player *player, zx_stc_frame *frame) {
    (void)player; (void)frame; return -1;
}
void zx_ay_mixer_init(zx_ay_mixer *mixer, uint32_t clock_hz,
                      uint32_t sample_rate) {
    (void)mixer; (void)clock_hz; (void)sample_rate;
}
void zx_ay_mixer_write(zx_ay_mixer *mixer, uint8_t reg, uint8_t value) {
    (void)mixer; (void)reg; (void)value;
}
void zx_ay_mixer_render(zx_ay_mixer *mixer, int16_t *samples, uint32_t count) {
    (void)mixer; (void)samples; (void)count;
}

static unsigned char fixture[24000];
static unsigned int file_length, position, total, writes, stops, pending_calls;
static unsigned int fragment, cancel_at;
static int expected_sample, backpressure;
static char output[1024];
static char opened_path[64];
static char provided_path[64];
static int capture_mode;
static int16_t captured[16384];
static unsigned int captured_count;
static jmp_buf exited;

int zx_get_argv_string(unsigned int index, char *buffer, zx_size_t capacity) {
    if (index != 1 || !provided_path[0]) return 0;
    unsigned int length = 0;
    while (provided_path[length] && length + 1 < capacity) {
        buffer[length] = provided_path[length];
        ++length;
    }
    if (length + 1 > capacity) return -1;
    buffer[length] = '\0';
    return (int)length;
}
int zx_file_open(const char *path, unsigned int flags) {
    (void)flags; position = 0;
    strncpy(opened_path, path, sizeof(opened_path) - 1);
    opened_path[sizeof(opened_path) - 1] = '\0';
    return 1;
}
int zx_file_close(int fd) { (void)fd; return 0; }
long long zx_file_seek(int fd, long long offset, unsigned int whence) {
    (void)fd;
    long long next = (whence == ZX_SEEK_END ? file_length : 0) + offset;
    if (next < 0 || next > file_length) return -1;
    position = (unsigned int)next; return next;
}
int zx_file_read(int fd, void *buffer, unsigned int length) {
    (void)fd;
    if (length > file_length - position) length = file_length - position;
    if (fragment && length > fragment) length = fragment;
    memcpy(buffer, fixture + position, length); position += length;
    return (int)length;
}
int zx_write(const char *text, zx_size_t length) {
    assert(strlen(output) + length < sizeof(output));
    strncat(output, text, length); return (int)length;
}
void zx_exit(void) { longjmp(exited, 1); }
void zx_yield(void) {}
int zx_check_break(void) { return cancel_at && total >= cancel_at; }
int zx_pcm_write(const int16_t *samples, unsigned int count) {
    assert(count > 0 && count <= ZX_SYS_PCM_MAX_SAMPLES);
    ++writes;
    if (backpressure && writes % 3 == 1) return 0;
    /* Also exercise partial acceptance. */
    if (count > 137) count = 137;
    if (capture_mode) {
        assert(captured_count + count <= sizeof(captured) / sizeof(captured[0]));
        for (unsigned int i = 0; i < count; ++i) captured[captured_count++] = samples[i];
    } else {
        for (unsigned int i = 0; i < count; ++i) assert(samples[i] == expected_sample);
    }
    total += count; return (int)count;
}
int zx_pcm_pending(void) { return pending_calls++ < 2; }
int zx_pcm_stop(void) { ++stops; return 0; }

static void put16(unsigned int p, unsigned int x) {
    fixture[p] = x; fixture[p+1] = x >> 8;
}
static void put32(unsigned int p, unsigned int x) {
    put16(p, x); put16(p+2, x >> 16);
}
static void make_fixture(unsigned int bits, unsigned int channels,
                         unsigned int rate, unsigned int frames, int sample) {
    memset(fixture, 0, sizeof(fixture));
    unsigned int align = channels * (bits / 8);
    unsigned int size = frames * align;
    file_length = 44 + size + (size & 1);
    assert(file_length <= sizeof(fixture));
    memcpy(fixture, "RIFF", 4); put32(4, file_length - 8);
    memcpy(fixture+8, "WAVEfmt ", 8); put32(16, 16); put16(20, 1);
    put16(22, channels); put32(24, rate); put32(28, rate * align);
    put16(32, align); put16(34, bits);
    memcpy(fixture+36, "data", 4); put32(40, size);
    for (unsigned int p = 44; p < 44 + size; p += bits / 8) {
        if (bits == 8) fixture[p] = sample / 256 + 128;
        else if (bits == 16) put16(p, (unsigned int)sample);
        else if (bits == 24) { fixture[p] = 123; put16(p+1, (unsigned int)sample); }
        else { fixture[p] = 0; fixture[p+1] = 0; put16(p+2, (unsigned int)sample); }
    }
    expected_sample = sample;
}

/* Build a 32-bit IEEE-float WAV, optionally in WAVE_FORMAT_EXTENSIBLE form. */
static void make_float_fixture(unsigned int channels, unsigned int rate,
                               unsigned int frames, float value,
                               int extensible) {
    memset(fixture, 0, sizeof(fixture));
    unsigned int align = channels * 4u;
    unsigned int size = frames * align;
    unsigned int fmt_size = extensible ? 40u : 16u;
    unsigned int data_start = 28u + fmt_size;
    file_length = data_start + size + (size & 1u);
    assert(file_length <= sizeof(fixture));
    memcpy(fixture, "RIFF", 4); put32(4, file_length - 8);
    memcpy(fixture+8, "WAVEfmt ", 8); put32(16, fmt_size);
    put16(20, extensible ? 0xfffeu : 3u);
    put16(22, channels); put32(24, rate); put32(28, rate * align);
    put16(32, align); put16(34, 32);
    if (extensible) {
        put16(36, 22); put16(38, 32); put32(40, 0);
        put32(44, 3); put16(48, 0); put16(50, 0x0010);
        memcpy(fixture + 52, "\x80\x00\x00\xaa\x00\x38\x9b\x71", 8);
    }
    memcpy(fixture + data_start - 8, "data", 4);
    put32(data_start - 4, size);
    uint32_t word;
    memcpy(&word, &value, sizeof(word));
    for (unsigned int p = data_start; p < data_start + size; p += 4)
        put32(p, word);
    expected_sample = (int)(value * 32767.0f);
}
static void run(void) {
    total = writes = stops = pending_calls = 0; output[0] = 0;
    if (!setjmp(exited)) zx_main();
}
static uint64_t captured_energy(void) {
    unsigned int start = captured_count > 512 ? 512u : 0u;
    unsigned int end = captured_count > 64 ? captured_count - 64u : captured_count;
    if (end <= start) return 0;
    uint64_t sum = 0;
    for (unsigned int i = start; i < end; ++i)
        sum += (uint64_t)((int64_t)captured[i] * captured[i]);
    return sum / (end - start);
}
static void make_sine(unsigned int rate, unsigned int frames,
                      double frequency, double amplitude) {
    make_fixture(16, 1, rate, frames, 0);
    for (unsigned int i = 0; i < frames; ++i) {
        double phase = 2.0 * 3.14159265358979323846 * frequency * i / rate;
        int sample = (int)(amplitude * sin(phase));
        put16(44u + i * 2u, (unsigned int)(uint16_t)sample);
    }
}
int main(void) {
    const unsigned int rates[] = {22050, 44100, 48000};
    const unsigned int bits[] = {8, 16, 24, 32};
    const int samples[] = {-32768, 0, 32512};
    fragment = 7; backpressure = 1;
    for (unsigned int b = 0; b < 4; ++b)
    for (unsigned int c = 1; c <= 2; ++c)
    for (unsigned int r = 0; r < 3; ++r)
    for (unsigned int s = 0; s < 3; ++s) {
        make_fixture(bits[b], c, rates[r], 2501, samples[s]); run();
        assert(strstr(output, "playback complete"));
        assert(total == (uint64_t)2501 * 44100 / rates[r]);
        assert(stops == 1 && pending_calls == 3);
    }
    make_fixture(24, 2, 44100, 2501, 0);
    for (unsigned int p = 44; p < file_length; p += 6) {
        put16(p+1, 32767); put16(p+4, (unsigned int)-32767);
    }
    run(); assert(total == 2501); /* opposite stereo channels cancel */
    make_fixture(8, 1, 22050, 2501, 0);
    cancel_at = 137; run();
    assert(strstr(output, "playback stopped") && stops == 1 && total < 5002);
    cancel_at = 0;
    make_fixture(24, 2, 48000, 2501, 0);
    put16(32, 4); run(); assert(!total && strstr(output, "unsupported"));
    make_fixture(24, 2, 48000, 2501, 0);
    --file_length; run(); assert(!total && strstr(output, "unsupported"));
    make_fixture(24, 2, 48000, 2501, 0);
    put32(40, 0xfffffff0u); run(); assert(!total && strstr(output, "unsupported"));
    make_fixture(24, 2, 48000, 2501, 0);
    put32(40, 15005); run(); assert(!total && strstr(output, "unsupported"));
    provided_path[0] = '\0';
    make_fixture(16, 1, 44100, 2501, 0); run();
    assert(strcmp(opened_path, "/MNT/VDISK/PCMTEST.WAV") == 0);

    /* 32-bit IEEE float, including the extensible PCM/float GUID layout. */
    make_float_fixture(1, 44100, 2501, 0.5f, 0); run();
    assert(total == 2501);
    make_float_fixture(2, 48000, 2501, -0.25f, 0); run();
    assert(total == (uint64_t)2501 * 44100 / 48000);
    make_float_fixture(2, 44100, 2501, 0.5f, 1); run();
    assert(total == 2501);
    strcpy(provided_path, "/MNT/VDISK/OTHER.WAV");
    make_fixture(16, 1, 44100, 2501, 0); run();
    assert(strcmp(opened_path, provided_path) == 0);

    /* 48 kHz -> 44.1 kHz must attenuate a 23 kHz tone instead of aliasing it. */
    backpressure = 0; capture_mode = 1; captured_count = 0;
    make_sine(48000, 8192, 23000.0, 20000.0);
    run();
    assert(strstr(output, "playback complete"));
    assert(total == 8192u * 44100u / 48000u);
    assert(captured_count == total);
    assert(captured_energy() < 1000000u);

    captured_count = 0;
    make_sine(48000, 8192, 1000.0, 20000.0);
    run();
    assert(strstr(output, "playback complete"));
    assert(captured_count == total);
    /* A 1 kHz passband tone keeps its expected mean-square amplitude. */
    assert(captured_energy() > 100000000u);

    /* 22.05 kHz -> 44.1 kHz interpolates instead of repeating samples. */
    captured_count = 0;
    make_sine(22050, 4096, 1000.0, 20000.0);
    run();
    assert(strstr(output, "playback complete"));
    assert(total == 8192u);
    assert(captured_count == total);
    assert(captured_energy() > 100000000u);
    capture_mode = 0; backpressure = 1;
    puts("PLAYWAV: 72 PCM format/rate cases, 32-bit PCM, float/extensible WAV, stereo mix, bounded writes, short reads, cancellation and malformed WAV passed");
    return 0;
}
