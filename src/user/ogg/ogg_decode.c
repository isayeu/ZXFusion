#include "ogg_decode.h"
#include "ivorbisfile.h"
#include "zxos.h"

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

typedef struct {
    int fd;
    OggVorbis_File vf;
} ogg_private;

static size_t ogg_callback_read(void *pointer, size_t size, size_t count,
                                void *datasource) {
    ogg_private *priv = (ogg_private *)datasource;
    if (!pointer || !priv || size == 0 || count == 0) return 0;
    if (count > (size_t)-1 / size) {
        errno = 1;
        return 0;
    }
    size_t total = size * count;
    size_t done = 0;
    while (done < total) {
        unsigned int remaining = total - done > 0x40000000u ?
            0x40000000u : (unsigned int)(total - done);
        int got = zx_file_read(priv->fd, (unsigned char *)pointer + done,
                               remaining);
        if (got <= 0 || (unsigned int)got > remaining) {
            if (got < 0) errno = 1;
            break;
        }
        done += (unsigned int)got;
    }
    return done / size;
}

static int ogg_callback_seek(void *datasource, ogg_int64_t offset, int whence) {
    ogg_private *priv = (ogg_private *)datasource;
    if (!priv) return -1;
    unsigned int zx_whence;
    if (whence == SEEK_SET) zx_whence = ZX_SEEK_SET;
    else if (whence == SEEK_CUR) zx_whence = ZX_SEEK_CUR;
    else if (whence == SEEK_END) zx_whence = ZX_SEEK_END;
    else return -1;
    return zx_file_seek(priv->fd, offset, zx_whence) < 0 ? -1 : 0;
}

static long ogg_callback_tell(void *datasource) {
    ogg_private *priv = (ogg_private *)datasource;
    if (!priv) return -1;
    long long position = zx_file_seek(priv->fd, 0, ZX_SEEK_CUR);
    return position < 0 ? -1 : (long)position;
}

int ogg_decode_open(ogg_stream *stream, int fd) {
    if (!stream || fd < 0) return -1;
    memset(stream, 0, sizeof(*stream));
    if (zx_file_seek(fd, 0, ZX_SEEK_SET) < 0) return -1;

    ogg_private *priv = (ogg_private *)malloc(sizeof(*priv));
    if (!priv) return -1;
    memset(priv, 0, sizeof(*priv));
    priv->fd = fd;

    ov_callbacks callbacks;
    callbacks.read_func = ogg_callback_read;
    callbacks.seek_func = ogg_callback_seek;
    callbacks.close_func = 0;
    callbacks.tell_func = ogg_callback_tell;
    if (ov_open_callbacks(priv, &priv->vf, 0, 0, callbacks) != 0) {
        free(priv);
        return -1;
    }
    long links = ov_streams(&priv->vf);
    if (links < 1) {
        ov_clear(&priv->vf);
        free(priv);
        return -1;
    }

    vorbis_info *info = ov_info(&priv->vf, 0);
    if (!info) {
        ov_clear(&priv->vf);
        free(priv);
        return -1;
    }
    long rate = info->rate;
    ogg_int64_t total = ov_pcm_total(&priv->vf, -1);
    if (info->channels < 1 || info->channels > 8 || total <= 0 ||
        rate < 8000 || rate > 192000) {
        ov_clear(&priv->vf);
        free(priv);
        return -1;
    }
    for (long link = 1; link < links; ++link) {
        vorbis_info *link_info = ov_info(&priv->vf, (int)link);
        if (!link_info || link_info->channels != info->channels ||
            link_info->rate != info->rate) {
            ov_clear(&priv->vf);
            free(priv);
            return -1;
        }
    }
    /* For a chained seekable file the initial read position may be the last
       link; explicitly rewind so ov_read starts at the first link. */
    if (ov_pcm_seek(&priv->vf, 0) != 0) {
        ov_clear(&priv->vf);
        free(priv);
        return -1;
    }
    stream->state = priv;
    stream->channels = (unsigned int)info->channels;
    stream->rate = (unsigned int)rate;
    stream->frames = (uint64_t)total;
    return 0;
}

int ogg_decode_read(ogg_stream *stream, int16_t *pcm, unsigned int frames) {
    if (!stream || !stream->state || !pcm || frames == 0) return 0;
    ogg_private *priv = (ogg_private *)stream->state;
    unsigned int channels = stream->channels;
    if (channels == 0 || frames > 0x7fffffffu / (channels * 2u)) return -1;
    int bitstream = 0;
    long bytes = ov_read(&priv->vf, (char *)pcm,
                         (int)(frames * channels * 2u), &bitstream);
    if (bytes > 0)
        return (int)((unsigned int)bytes / (channels * 2u));
    return bytes == 0 ? 0 : -1;
}

void ogg_decode_close(ogg_stream *stream) {
    if (!stream || !stream->state) return;
    ogg_private *priv = (ogg_private *)stream->state;
    ov_clear(&priv->vf);
    free(priv);
    memset(stream, 0, sizeof(*stream));
}
