#include "beeper_mixer.h"

void zx_beeper_mixer_init(zx_beeper_mixer *mixer, int32_t amplitude,
                          unsigned int level) {
    if (!mixer) return;
    mixer->amplitude = amplitude;
    mixer->dc_input = (level & 1u) ? amplitude : -amplitude;
    mixer->dc_output = 0;
}

int16_t zx_beeper_mixer_sample(zx_beeper_mixer *mixer, unsigned int level) {
    if (!mixer) return 0;
    int32_t raw = (level & 1u) ? mixer->amplitude : -mixer->amplitude;
    /* One-pole high-pass in Q12.  Expressing R as 1 - 1/4096 avoids an
     * overflow-prone 32-bit multiply and gives a proper exponential DC decay. */
    int32_t decayed = mixer->dc_output - mixer->dc_output / 4096;
    int32_t state = ((raw - mixer->dc_input) << 12) + decayed;
    mixer->dc_input = raw;
    mixer->dc_output = state;
    int32_t filtered = state / 4096;
    if (filtered > 32767) filtered = 32767;
    else if (filtered < -32768) filtered = -32768;
    return (int16_t)filtered;
}

int16_t zx_pcm_add_saturating(int16_t a, int16_t b) {
    int32_t sum = (int32_t)a + (int32_t)b;
    if (sum > 32767) sum = 32767;
    else if (sum < -32768) sum = -32768;
    return (int16_t)sum;
}
