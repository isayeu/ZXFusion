#include "zx48_tap_stream.h"
#include "zxos.h"

static int read_exact(int fd, unsigned char *buffer, unsigned int length) {
    while (length) {
        int count = zx_file_read(fd, buffer, length);
        if (count <= 0 || (unsigned int)count > length) return -1;
        buffer += count;
        length -= (unsigned int)count;
    }
    return 0;
}

void zx48_tap_stream_close(zx48_tap_stream *stream) {
    if (stream->fd >= 3) zx_file_close(stream->fd);
    stream->fd = -1;
    stream->memory = 0;
    stream->memory_size = 0;
    stream->size = stream->position = 0;
}

int zx48_tap_stream_rewind(zx48_tap_stream *stream) {
    if (stream->fd == -2) {
        stream->position = 0;
        return 0;
    }
    if (stream->fd < 3 || zx_file_seek(stream->fd, 0, ZX_SEEK_SET) != 0)
        return -1;
    stream->position = 0;
    return 0;
}

static int block_length(zx48_tap_stream *stream, unsigned int *length) {
    unsigned char header[2];
    if (stream->position > stream->size) return -1;
    if (stream->position == stream->size) return 0;
    if (stream->size - stream->position < 2)
        return -1;
    if (stream->fd == -2) {
        header[0] = stream->memory[stream->position];
        header[1] = stream->memory[stream->position + 1];
    } else if (
        zx_file_seek(stream->fd, stream->position, ZX_SEEK_SET) != stream->position ||
        read_exact(stream->fd, header, 2) < 0) return -1;
    *length = (unsigned int)header[0] | ((unsigned int)header[1] << 8);
    if (*length < 2 || *length > stream->size - stream->position - 2)
        return -1;
    return 1;
}

int zx48_tap_stream_open(zx48_tap_stream *stream, const char *path,
                         unsigned char *buffer, unsigned int capacity) {
    if (!stream || !path || !buffer || capacity < 65535u) return -1;
    zx48_tap_stream_close(stream);
    stream->buffer = buffer;
    stream->capacity = capacity;
    stream->fd = zx_file_open(path, ZX_O_READ);
    if (stream->fd < 3) goto fail;
    long long size = zx_file_seek(stream->fd, 0, ZX_SEEK_END);
    if (size <= 0 || (unsigned long long)size > 0xffffffffu) goto fail;
    stream->size = (unsigned int)size;
    unsigned int length;
    int status;
    while ((status = block_length(stream, &length)) > 0) {
        stream->position += 2 + length;
        if (zx_check_break()) goto fail;
    }
    if (status < 0 || zx48_tap_stream_rewind(stream) < 0) goto fail;
    return 0;
fail:
    zx48_tap_stream_close(stream);
    return -1;
}

int zx48_tap_stream_open_memory(zx48_tap_stream *stream,
                                const unsigned char *tape,
                                unsigned int size,
                                unsigned char *buffer,
                                unsigned int capacity) {
    if (!stream || !tape || !buffer || capacity < 65535u || size == 0)
        return -1;
    zx48_tap_stream_close(stream);
    stream->fd = -2;
    stream->memory = tape;
    stream->memory_size = size;
    stream->size = size;
    stream->buffer = buffer;
    stream->capacity = capacity;
    unsigned int length;
    int status;
    while ((status = block_length(stream, &length)) > 0)
        stream->position += 2 + length;
    if (status < 0) {
        zx48_tap_stream_close(stream);
        return -1;
    }
    return zx48_tap_stream_rewind(stream);
}

int zx48_tap_stream_next(void *context, zx48_tap_block *block) {
    zx48_tap_stream *stream = context;
    if (!stream || !block || (stream->fd < 3 && stream->fd != -2)) return -1;
    unsigned int length;
    int status = block_length(stream, &length);
    if (status != 1) return status;
    if (length > stream->capacity) return -1;
    if (stream->fd == -2) {
        for (unsigned int i = 0; i < length; ++i)
            stream->buffer[i] = stream->memory[stream->position + 2 + i];
    } else if (read_exact(stream->fd, stream->buffer, length) < 0) return -1;
    block->bytes = stream->buffer;
    block->length = length;
    stream->position += 2 + length;
    return 1;
}
