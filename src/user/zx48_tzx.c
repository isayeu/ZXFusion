#include "zx48_tzx.h"

static unsigned int little16(const unsigned char *p) {
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

static unsigned int little24(const unsigned char *p) {
    return little16(p) | ((unsigned int)p[2] << 16);
}

static unsigned int little32(const unsigned char *p) {
    return little16(p) | (little16(p + 2) << 16);
}

static int take(unsigned int size, unsigned int *position, unsigned int length) {
    if (*position > size || length > size - *position) return 0;
    *position += length;
    return 1;
}

int zx48_tzx_next(const unsigned char *file, unsigned int size,
                  unsigned int *position, zx48_tzx_block *block) {
    if (!file || !position || !block || *position < 10 || *position > size)
        return -1;
    while (*position < size) {
        unsigned int cursor = *position;
        unsigned int id = file[cursor++];
        if (cursor > size) return -1;
        unsigned int remain = size - cursor;
        const unsigned char *p = file + cursor;
        unsigned int payload = 0;
        block->kind = 0;
        block->data = 0;
        block->length = 0;
        block->pilot_length = block->pilot_count = 0;
        block->sync_one = block->sync_two = 0;
        block->zero_length = block->one_length = 0;
        block->used_last = 8;
        block->pause_ms = block->pulse_count = block->tone_length = 0;
        block->level = 0;
        switch (id) {
        case 0x10: /* Standard-speed data. */
            if (remain < 4) return -1;
            payload = 4u + little16(p + 2);
            if (payload > remain || payload == 4) return -1;
            block->kind = ZX48_TZX_DATA;
            block->pause_ms = little16(p);
            block->data = p + 4;
            block->length = little16(p + 2);
            block->pilot_length = 2168;
            block->pilot_count = block->data[0] < 128 ? 8063 : 3223;
            block->sync_one = 667;
            block->sync_two = 735;
            block->zero_length = 855;
            block->one_length = 1710;
            break;
        case 0x11: /* Turbo data with individual pulse lengths. */
            if (remain < 18) return -1;
            payload = 18u + little24(p + 15);
            if (payload > remain || payload == 18) return -1;
            block->kind = ZX48_TZX_DATA;
            block->pilot_length = little16(p);
            block->sync_one = little16(p + 2);
            block->sync_two = little16(p + 4);
            block->zero_length = little16(p + 6);
            block->one_length = little16(p + 8);
            block->pilot_count = little16(p + 10);
            block->used_last = p[12];
            block->pause_ms = little16(p + 13);
            block->data = p + 18;
            block->length = little24(p + 15);
            if (block->pilot_count && !block->pilot_length) return -1;
            if (!block->zero_length || !block->one_length ||
                block->used_last < 1 || block->used_last > 8) return -1;
            break;
        case 0x12: /* Pure tone. */
            if (remain < 4) return -1;
            payload = 4;
            block->kind = ZX48_TZX_TONE;
            block->tone_length = little16(p);
            block->pulse_count = little16(p + 2);
            if (!block->tone_length || !block->pulse_count) return -1;
            break;
        case 0x13: /* Pulse sequence. */
            if (remain < 1) return -1;
            payload = 1u + 2u * p[0];
            if (payload > remain || p[0] == 0) return -1;
            block->kind = ZX48_TZX_SEQUENCE;
            block->data = p + 1;
            block->pulse_count = p[0];
            for (unsigned int i = 0; i < p[0]; ++i)
                if (!little16(p + 1 + 2 * i)) return -1;
            break;
        case 0x14: /* Pure data, no pilot or sync. */
            if (remain < 10) return -1;
            payload = 10u + little24(p + 7);
            if (payload > remain || payload == 10) return -1;
            block->kind = ZX48_TZX_DATA;
            block->zero_length = little16(p);
            block->one_length = little16(p + 2);
            block->used_last = p[4];
            block->pause_ms = little16(p + 5);
            block->data = p + 10;
            block->length = little24(p + 7);
            if (!block->zero_length || !block->one_length ||
                block->used_last < 1 || block->used_last > 8) return -1;
            break;
        case 0x20: /* Pause; zero requires interactive tape resume. */
            if (remain < 2 || !little16(p)) return -1;
            payload = 2;
            block->kind = ZX48_TZX_PAUSE;
            block->pause_ms = little16(p);
            break;
        case 0x2b: /* Set signal level. */
            if (remain < 5 || little32(p) != 1 || p[4] > 1) return -1;
            payload = 5;
            block->kind = ZX48_TZX_LEVEL;
            block->level = p[4];
            break;
        case 0x21: /* Group start. */
        case 0x30: /* Text description. */
            if (remain < 1) return -1;
            payload = 1u + p[0];
            break;
        case 0x22: /* Group end. */
            payload = 0;
            break;
        case 0x31: /* Message. */
            if (remain < 2 || p[0] == 0) return -1;
            payload = 2u + p[1];
            break;
        case 0x32: /* Archive info. */
            if (remain < 2) return -1;
            payload = 2u + little16(p);
            break;
        case 0x33: /* Hardware type. */
            if (remain < 1) return -1;
            payload = 1u + 3u * p[0];
            break;
        case 0x35: /* Custom info. */
            if (remain < 20) return -1;
            payload = 20u + little32(p + 16);
            if (payload < 20) return -1;
            break;
        case 0x5a: /* Glue. */
            payload = 9;
            break;
        default:
            /* Control flow, direct recording, CSW and generalized data need
             * dedicated playback semantics. Do not silently skip them. */
            return -1;
        }
        if (!take(size, &cursor, payload)) return -1;
        *position = cursor;
        if (block->kind) return 1;
    }
    return 0;
}

int zx48_tzx_validate(const unsigned char *file, unsigned int size) {
    static const unsigned char signature[8] =
        {'Z', 'X', 'T', 'a', 'p', 'e', '!', 0x1a};
    if (!file || size < 10 || file[8] != 1) return 0;
    for (unsigned int i = 0; i < 8; ++i)
        if (file[i] != signature[i]) return 0;
    unsigned int position = 10;
    zx48_tzx_block block;
    unsigned int playable = 0;
    int status;
    while ((status = zx48_tzx_next(file, size, &position, &block)) > 0)
        if (block.kind != ZX48_TZX_LEVEL) ++playable;
    return status == 0 && playable != 0;
}
