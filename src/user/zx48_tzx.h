#ifndef ZX48_TZX_H
#define ZX48_TZX_H

enum {
    ZX48_TZX_DATA = 1,
    ZX48_TZX_TONE,
    ZX48_TZX_SEQUENCE,
    ZX48_TZX_PAUSE,
    ZX48_TZX_LEVEL
};

typedef struct {
    unsigned char kind;
    const unsigned char *data;
    unsigned int length;
    unsigned int pilot_length;
    unsigned int pilot_count;
    unsigned int sync_one;
    unsigned int sync_two;
    unsigned int zero_length;
    unsigned int one_length;
    unsigned int used_last;
    unsigned int pause_ms;
    unsigned int pulse_count;
    unsigned int tone_length;
    unsigned char level;
} zx48_tzx_block;

/* A supported block is returned as 1, EOF as 0, malformed/unsupported as -1.
 * Metadata blocks are skipped. Position starts immediately after the 10-byte
 * TZX header. Unsupported control flow is rejected during validation. */
int zx48_tzx_next(const unsigned char *file, unsigned int size,
                  unsigned int *position, zx48_tzx_block *block);
int zx48_tzx_validate(const unsigned char *file, unsigned int size);

#endif
