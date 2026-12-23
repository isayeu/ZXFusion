#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "ay_mixer.h"

int main(void) {
    zx_ay_mixer mixer;
    int16_t block[256];
    zx_ay_mixer_init(&mixer, 1750000u, 44100u);
    zx_ay_mixer_write(&mixer, 0, 20);
    zx_ay_mixer_write(&mixer, 8, 15);
    zx_ay_mixer_write(&mixer, 7, 0xf8u); /* tone A only */
    int16_t first = zx_ay_mixer_sample(&mixer);
    int changed = 0;
    for (unsigned int i = 0; i < 128; ++i)
        if (zx_ay_mixer_sample(&mixer) != first) changed = 1;
    assert(changed);
    zx_ay_mixer_write(&mixer, 7, 0xf7u); /* noise A only */
    zx_ay_mixer_write(&mixer, 6, 1);
    int noise_changed = 0;
    int16_t previous = zx_ay_mixer_sample(&mixer);
    for (unsigned int i = 0; i < 512; ++i) {
        int16_t sample = zx_ay_mixer_sample(&mixer);
        if (sample != previous) noise_changed = 1;
        previous = sample;
    }
    assert(noise_changed);
    zx_ay_mixer_render(&mixer, block, 256);
    int block_changed = 0;
    for (unsigned int i = 1; i < 256; ++i)
        if (block[i] != block[0]) block_changed = 1;
    assert(block_changed);

    /* Period 250 at the 1.75 MHz AY clock is 437.5 Hz.  Sign changes occur
     * twice per square-wave cycle, so one second has about 875 of them. */
    zx_ay_mixer_init(&mixer, 1750000u, 44100u);
    zx_ay_mixer_write(&mixer, 0, 250);
    zx_ay_mixer_write(&mixer, 1, 0);
    zx_ay_mixer_write(&mixer, 7, 0xFEu); /* tone A only */
    zx_ay_mixer_write(&mixer, 8, 15);
    int previous_sign = 0;
    int first_sign = 1;
    int transitions = 0;
    for (unsigned int i = 0; i < 44100u; ++i) {
        int sign = zx_ay_mixer_sample(&mixer) >= 0;
        if (!first_sign && sign != previous_sign) ++transitions;
        previous_sign = sign;
        first_sign = 0;
    }
    assert(transitions >= 865 && transitions <= 885);
    puts("AY mixer: three-channel tone/noise sample generation passed");
    return 0;
}
