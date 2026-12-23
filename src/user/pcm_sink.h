#ifndef ZX_PCM_SINK_H_
#define ZX_PCM_SINK_H_

#include <stdint.h>

/* Minimal OS-independent PCM hand-off. A backend owns the samples only for
 * the duration of submit(); it may copy or enqueue them before returning. */
typedef int (*zx_pcm_sink_submit_fn)(void *context, const int16_t *samples,
                                     uint32_t count);

typedef struct {
    zx_pcm_sink_submit_fn submit;
    void *context;
    uint32_t sample_rate;
} zx_pcm_sink;

void zx_pcm_sink_init(zx_pcm_sink *sink, uint32_t sample_rate,
                      zx_pcm_sink_submit_fn submit, void *context);
int zx_pcm_sink_submit(zx_pcm_sink *sink, const int16_t *samples,
                       uint32_t count);

#endif
