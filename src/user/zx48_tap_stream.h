#ifndef ZX48_TAP_STREAM_H
#define ZX48_TAP_STREAM_H

#include "zx48_tap.h"

typedef struct {
    int fd;
    const unsigned char *memory;
    unsigned int memory_size;
    unsigned int size;
    unsigned int position;
    unsigned char *buffer;
    unsigned int capacity;
} zx48_tap_stream;

/* Caller initializes fd to -1. Buffer must hold a maximum TAP block (65535).
 * Open validates block boundaries without reading payloads. */
int zx48_tap_stream_open(zx48_tap_stream *stream, const char *path,
                         unsigned char *buffer, unsigned int capacity);
/* Open a validated TAP image already held by the caller.  This is used by
 * ZX48's ROM command to wrap a raw tokenized BASIC file without audio or a
 * guest-visible temporary file. */
int zx48_tap_stream_open_memory(zx48_tap_stream *stream,
                                const unsigned char *tape,
                                unsigned int size,
                                unsigned char *buffer,
                                unsigned int capacity);
void zx48_tap_stream_close(zx48_tap_stream *stream);
int zx48_tap_stream_rewind(zx48_tap_stream *stream);
/* Same iterator contract as zx48_tap_next; bytes valid until next call. */
int zx48_tap_stream_next(void *context, zx48_tap_block *block);

#endif
