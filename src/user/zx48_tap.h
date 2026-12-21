#ifndef ZX48_TAP_H
#define ZX48_TAP_H

#include <stdint.h>

typedef struct {
    uint16_t entry;
    unsigned int code_blocks;
} zx48_tap_result;

typedef struct {
    const unsigned char *bytes; /* Flag, payload, XOR parity. */
    unsigned int length;
} zx48_tap_block;

enum {
    ZX48_TAP_OK = 0,
    ZX48_TAP_BAD_FORMAT = -1,
    ZX48_TAP_NO_CODE = -2,
    ZX48_TAP_BAD_ADDRESS = -3
};

typedef int (*zx48_tap_reader)(void *context, zx48_tap_block *block);
int zx48_load_code_blocks(zx48_tap_reader next, void *context,
                          unsigned char memory[65536], zx48_tap_result *result);

/* Load standard Spectrum CODE header/data pairs into the private 48K RAM.
 * This is a direct CODE loader, not ROM cassette signal emulation. */
int zx48_load_code_tap(const unsigned char *tape, unsigned int size,
                       unsigned char memory[65536], zx48_tap_result *result);

/* Iterate a standard TAP image without interpreting its block contents.
 * Returns 1 for a block, 0 at end of tape, or -1 for a malformed length. */
int zx48_tap_next(const unsigned char *tape, unsigned int size,
                  unsigned int *position, zx48_tap_block *block);
int zx48_tap_validate(const unsigned char *tape, unsigned int size);

#endif
