#ifndef ZX48_TIMING_H
#define ZX48_TIMING_H

enum {
    ZX48_FRAME_TSTATES = 69888,
    ZX128_FRAME_TSTATES = 70908,
    ZX48_LINE_TSTATES = 224,
    ZX128_LINE_TSTATES = 228,
    ZX48_DISPLAY_LINE = 64,
    ZX128_DISPLAY_LINE = 63,
    ZX48_VISIBLE_LINES = 192,
    ZX128_VISIBLE_LINES = 192,
    /* The Ferranti ULA starts its contended fetch one T-state before the
     * first display pixel on 48K and three T-states before the first fetched
     * byte on 128K. The last fetched byte of each line is 128 T-states later;
     * the remaining border/retrace time is uncontended. */
    ZX48_CONTENTION_START = 14335,
    ZX128_CONTENTION_START = 14361,
    ZX48_DISPLAY_FETCH_START = 14338,
    ZX128_DISPLAY_FETCH_START = 14364
};

/* ULA /INT is a level, active for the opening 32 T-states on 48K and
 * 36 on the original 128K/+2. A missed pulse does not become pending. */
static inline int zx48_frame_int_active(unsigned long cycles, int mode128) {
    unsigned long frame = mode128 ? ZX128_FRAME_TSTATES : ZX48_FRAME_TSTATES;
    unsigned int length = mode128 ? 36u : 32u;
    return cycles % frame < length;
}

/* ULA contention delay for one contended bus access. The visible display
 * starts after the model-specific top border and lasts 192 scanlines. Each
 * scanline's first 128 T-states are the active display fetch; the border and
 * retrace part of the line is uncontended. Within each 8T fetch group the ULA
 * steals 6,5,4,3,2,1,0,0 T-states. Keeping this arithmetic in one helper
 * makes memory and I/O callbacks use identical raster phase rules. */
static inline unsigned int zx48_ula_contention_delay(unsigned long cycles,
                                                      int mode128) {
    unsigned long frame = mode128 ? ZX128_FRAME_TSTATES : ZX48_FRAME_TSTATES;
    unsigned long start = mode128 ? ZX128_CONTENTION_START : ZX48_CONTENTION_START;
    unsigned long line = mode128 ? ZX128_LINE_TSTATES : ZX48_LINE_TSTATES;
    unsigned long position = cycles % frame;
    unsigned long visible = line * ZX48_VISIBLE_LINES;
    static const unsigned char delay[8] = {6, 5, 4, 3, 2, 1, 0, 0};
    if (position < start) return 0;
    unsigned long relative = position - start;
    if (relative >= visible) return 0;
    /* The 128K line is 228 T-states, not a multiple of eight. Reset the
     * ULA fetch phase at every scanline instead of carrying the previous
     * line's remainder into the next one. */
    unsigned long line_phase = relative % line;
    if (line_phase >= 128ul) return 0;
    return delay[line_phase & 7u];
}

#endif
