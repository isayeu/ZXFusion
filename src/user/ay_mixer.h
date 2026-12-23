#ifndef ZX_AY_MIXER_H_
#define ZX_AY_MIXER_H_

#include <stdint.h>

/* Small integer AY-3-8912 sample mixer.  It has no OS dependencies and can be
 * used by the user runtime or a future PCM sink.  Samples are signed 16-bit
 * mono; the three AY voices are mixed with the standard logarithmic volume
 * table and the 17-bit AY noise LFSR. */
typedef struct {
    uint32_t clock_hz;
    uint32_t sample_rate;
    uint8_t registers[16];
    uint32_t tone_phase[3];
    uint32_t noise_phase;
    uint32_t envelope_phase;
    uint32_t noise_lfsr;
    uint8_t selected;
    uint8_t noise_bit;
} zx_ay_mixer;

void zx_ay_mixer_init(zx_ay_mixer *mixer, uint32_t clock_hz,
                      uint32_t sample_rate);
void zx_ay_mixer_write(zx_ay_mixer *mixer, uint8_t reg, uint8_t value);
int16_t zx_ay_mixer_sample(zx_ay_mixer *mixer);
/* Render a contiguous mono PCM block. Mixer state advances across calls. */
void zx_ay_mixer_render(zx_ay_mixer *mixer, int16_t *samples, uint32_t count);

#endif
