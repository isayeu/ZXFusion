#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/user/ay_stream.h"

static int16_t received[600];
static int16_t expected[600];
static uint32_t received_count;
static uint32_t calls;

static int collect(void *context, const int16_t *samples, uint32_t count) {
    (void)context;
    assert(count <= 256u);
    assert(received_count + count <= sizeof(received) / sizeof(received[0]));
    memcpy(received + received_count, samples, count * sizeof(*samples));
    received_count += count;
    ++calls;
    return 0;
}

int main(void) {
    zx_ay_mixer mixer;
    zx_ay_mixer reference;
    zx_pcm_sink sink;
    zx_ay_mixer_init(&mixer, 1773450u, 44100u);
    zx_ay_mixer_write(&mixer, 0, 20);
    zx_ay_mixer_write(&mixer, 1, 0);
    zx_ay_mixer_write(&mixer, 8, 15);
    reference = mixer;
    zx_pcm_sink_init(&sink, 44100u, collect, 0);
    assert(zx_ay_stream_render(&mixer, &sink, 513u) == 0);
    zx_ay_mixer_render(&reference, expected, 513u);
    assert(received_count == 513u && calls == 3u);
    assert(memcmp(received, expected, sizeof(expected[0]) * received_count) == 0);
    puts("AY PCM stream: bounded callback blocks and phase continuity passed");
    return 0;
}
