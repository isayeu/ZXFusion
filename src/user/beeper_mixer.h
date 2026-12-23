#ifndef ZX_BEEPER_MIXER_H_
#define ZX_BEEPER_MIXER_H_

#include <stdint.h>

/* AC-coupled 1-bit beeper DAC for PCM mixing.  The raw port bit is a square
 * level; this high-pass removes its DC component so a static bit is silent
 * and arbitrary edge patterns become the expected waveform. */
typedef struct {
    int32_t amplitude;
    int32_t dc_input;
    int32_t dc_output; /* Q12 high-pass state. */
} zx_beeper_mixer;

void zx_beeper_mixer_init(zx_beeper_mixer *mixer, int32_t amplitude,
                          unsigned int level);
int16_t zx_beeper_mixer_sample(zx_beeper_mixer *mixer, unsigned int level);
int16_t zx_pcm_add_saturating(int16_t a, int16_t b);

#endif
