#ifndef ZX48_Z80_SNAPSHOT_H
#define ZX48_Z80_SNAPSHOT_H

#include "z80/z80.h"

enum {
    ZX48_Z80_OK = 0,
    ZX48_Z80_BAD_FILE = -1,
    ZX48_Z80_UNSUPPORTED_MACHINE = -2
};

/* Restore a 48K .Z80 snapshot into a CPU whose callbacks are already set.
 * Both loaders restore frame phase and clear transient interrupt state on
 * success. On failure, RAM may have been partially filled; do not resume it. */
int zx48_load_z80(const unsigned char *file, unsigned int size,
                  unsigned char memory[65536], z80 *cpu,
                  unsigned char *border);

/* Return true for 128K and original +2 hardware modes of v2/v3 images. */
int zx48_z80_is_128(const unsigned char *file, unsigned int size);
int zx48_z80_is_plus2(const unsigned char *file, unsigned int size);
/* AY present for a standard AY expansion or a Fuller Audio Box. */
int zx48_z80_has_ay(const unsigned char *file, unsigned int size);
/* Fuller Audio Box mode is a 48K-only extension. */
int zx48_z80_is_fuller(const unsigned char *file, unsigned int size);

int zx48_load_z80_128(const unsigned char *file, unsigned int size,
                      unsigned char banks[8][16384], z80 *cpu,
                      unsigned char *border, unsigned char *paging);

/* Version-3 snapshots encode the current position in the video frame.
 * Older snapshots and invalid counters fall back to frame start. */
unsigned int zx48_z80_frame_phase(const unsigned char *file, unsigned int size,
                                  int mode128);

/* Write a version-3 snapshot, including built-in/optional AY. Each RAM page
 * uses standard RLE only when smaller than raw. Capacity must accommodate the
 * worst case: 86 + (mode128 ? 8 : 3) * (3 + 16384) bytes.
 * Returns its actual byte length, or zero when capacity is too small. */
unsigned int zx48_save_z80(unsigned char *file, unsigned int capacity,
                           const unsigned char memory[65536],
                           const unsigned char banks[8][16384],
                           const z80 *cpu, unsigned char border, int mode128,
                           int mode_plus2, int ay_present, int ay_fuller,
                           unsigned char paging, unsigned char ay_selected,
                           const unsigned char ay_registers[16]);

#endif
