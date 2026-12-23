#include "pcm_sink.h"

void zx_pcm_sink_init(zx_pcm_sink *sink, uint32_t sample_rate,
                      zx_pcm_sink_submit_fn submit, void *context) {
    if (!sink) return;
    sink->submit = submit;
    sink->context = context;
    sink->sample_rate = sample_rate ? sample_rate : 44100u;
}

int zx_pcm_sink_submit(zx_pcm_sink *sink, const int16_t *samples,
                       uint32_t count) {
    if (!sink || !sink->submit || (!samples && count)) return -1;
    if (!count) return 0;
    return sink->submit(sink->context, samples, count);
}
