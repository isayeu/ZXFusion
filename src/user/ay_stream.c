#include "ay_stream.h"

#define ZX_AY_STREAM_BLOCK 256u

int zx_ay_stream_render(zx_ay_mixer *mixer, zx_pcm_sink *sink, uint32_t count) {
    int16_t samples[ZX_AY_STREAM_BLOCK];
    if (!mixer || !sink) return -1;
    while (count) {
        uint32_t block = count < ZX_AY_STREAM_BLOCK ? count : ZX_AY_STREAM_BLOCK;
        zx_ay_mixer_render(mixer, samples, block);
        if (zx_pcm_sink_submit(sink, samples, block) != 0) return -1;
        count -= block;
    }
    return 0;
}
