#ifndef ZX48_TIMING_H
#define ZX48_TIMING_H

enum {
    ZX48_FRAME_TSTATES = 69888,
    ZX128_FRAME_TSTATES = 70908
};

/* ULA /INT is a level, active for the opening 32 T-states on 48K and
 * 36 on the original 128K/+2. A missed pulse does not become pending. */
static inline int zx48_frame_int_active(unsigned long cycles, int mode128) {
    unsigned long frame = mode128 ? ZX128_FRAME_TSTATES : ZX48_FRAME_TSTATES;
    unsigned int length = mode128 ? 36u : 32u;
    return cycles % frame < length;
}

#endif
