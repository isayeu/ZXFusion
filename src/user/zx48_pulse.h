#ifndef ZX48_PULSE_H
#define ZX48_PULSE_H

#include "zx48_tap.h"
#include "zx48_tzx.h"

enum { ZX48_PULSE_TAP = 0, ZX48_PULSE_TZX = 1 };

typedef struct {
    const unsigned char *tape;
    unsigned int tape_size;
    unsigned int position;
    zx48_tzx_block block;
    unsigned int pilot_left;
    unsigned int pulse_index;
    unsigned int byte_index;
    unsigned int bits_left;
    unsigned char bit_index;
    unsigned char half_bit;
    unsigned char ear;
    unsigned char stage;
    unsigned char format;
    unsigned long next_edge;
} zx48_pulse;

/* Start standard TAP playback at the ROM's first cassette load request.
 * Returns zero if the mounted tape has no valid first block. */
int zx48_pulse_start(zx48_pulse *pulse, const unsigned char *tape,
                     unsigned int tape_size, unsigned char format,
                     unsigned long now);

/* Return the EAR input level after advancing the tape to this Z80 T-state. */
unsigned char zx48_pulse_ear(zx48_pulse *pulse, unsigned long now);

#endif
