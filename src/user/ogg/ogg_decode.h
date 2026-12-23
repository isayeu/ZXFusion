#ifndef ZX_OGG_DECODE_H
#define ZX_OGG_DECODE_H
#include <stdint.h>

typedef struct {
    void *state;
    unsigned int channels;
    unsigned int rate;
    uint64_t frames;
} ogg_stream;

/* Open a seekable Ogg Vorbis stream over an already-open ZX file descriptor.
 * The descriptor is not closed by this API. Returns 0 on success. */
int ogg_decode_open(ogg_stream *stream, int fd);

/* Decode up to 'frames' interleaved 16-bit frames. Returns the frame count,
 * 0 at end of stream, or -1 on a decode/read error. */
int ogg_decode_read(ogg_stream *stream, int16_t *pcm, unsigned int frames);

void ogg_decode_close(ogg_stream *stream);
#endif
