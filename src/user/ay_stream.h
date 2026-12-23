#ifndef ZX_AY_STREAM_H_
#define ZX_AY_STREAM_H_

#include <stdint.h>
#include "ay_mixer.h"
#include "pcm_sink.h"

/* Render AY samples in bounded blocks so a future device backend never needs
 * to know about mixer internals or allocate memory in the audio path. */
int zx_ay_stream_render(zx_ay_mixer *mixer, zx_pcm_sink *sink, uint32_t count);

#endif
