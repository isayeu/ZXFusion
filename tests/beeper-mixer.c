#include <assert.h>
#include <stdio.h>
#include "beeper_mixer.h"

static int abs_i16(int16_t value) {
    return value < 0 ? -(int)value : (int)value;
}

int main(void) {
    zx_beeper_mixer mixer;

    /* A static level has no AC component, including at start-up. */
    zx_beeper_mixer_init(&mixer, 1000, 0);
    for (unsigned int i = 0; i < 32; ++i)
        assert(zx_beeper_mixer_sample(&mixer, 0) == 0);
    zx_beeper_mixer_init(&mixer, 1000, 1);
    for (unsigned int i = 0; i < 32; ++i)
        assert(zx_beeper_mixer_sample(&mixer, 1) == 0);

    /* A low-to-high edge starts with a 2*amplitude transient and decays. */
    zx_beeper_mixer_init(&mixer, 1000, 0);
    assert(zx_beeper_mixer_sample(&mixer, 1) == 2000);
    for (unsigned int i = 0; i < 4096; ++i)
        (void)zx_beeper_mixer_sample(&mixer, 1);
    int16_t decayed = zx_beeper_mixer_sample(&mixer, 1);
    assert(decayed > 100 && decayed < 1500);
    for (unsigned int i = 0; i < 100000; ++i)
        (void)zx_beeper_mixer_sample(&mixer, 1);
    assert(abs_i16(zx_beeper_mixer_sample(&mixer, 1)) < 5);

    /* Alternating bits produce a zero-mean square waveform. */
    zx_beeper_mixer_init(&mixer, 4000, 0);
    for (unsigned int i = 0; i < 50000; ++i)
        (void)zx_beeper_mixer_sample(&mixer, i & 1u);
    int64_t sum = 0;
    int16_t peak = 0;
    for (unsigned int i = 0; i < 8192; ++i) {
        int16_t sample = zx_beeper_mixer_sample(
            &mixer, (unsigned int)(50000 + i) & 1u);
        sum += sample;
        if (abs_i16(sample) > abs_i16(peak)) peak = sample;
    }
    assert(abs_i16(peak) >= 4000);
    assert(sum > -1000 && sum < 1000);

    assert(zx_pcm_add_saturating(30000, 10000) == 32767);
    assert(zx_pcm_add_saturating(-30000, -10000) == -32768);
    assert(zx_pcm_add_saturating(1000, -500) == 500);

    puts("beeper mixer: DC blocking, edge transients and saturating PCM add passed");
    return 0;
}
