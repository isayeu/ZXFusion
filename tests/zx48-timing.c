#include <assert.h>
#include <stdio.h>
#include "zx48_timing.h"

int main(void) {
    const unsigned long start48 = ZX48_CONTENTION_START;
    const unsigned long visible48 = ZX48_LINE_TSTATES * ZX48_VISIBLE_LINES;
    const unsigned long start128 = ZX128_CONTENTION_START;
    const unsigned long visible128 = ZX128_LINE_TSTATES * ZX128_VISIBLE_LINES;
    static const unsigned char pattern[8] = {6, 5, 4, 3, 2, 1, 0, 0};

    assert(zx48_ula_contention_delay(start48 - 1u, 0) == 0);
    assert(zx48_ula_contention_delay(start48, 0) == 6);
    assert(zx48_ula_contention_delay(start48 + 1u, 0) == 5);
    assert(zx48_ula_contention_delay(start48 + 5u, 0) == 1);
    assert(zx48_ula_contention_delay(start48 + 6u, 0) == 0);
    assert(zx48_ula_contention_delay(start48 + 7u, 0) == 0);
    /* Only the first 128 T-states of a display line are contended. */
    assert(zx48_ula_contention_delay(start48 + 120u, 0) == 6);
    assert(zx48_ula_contention_delay(start48 + 127u, 0) == 0);
    assert(zx48_ula_contention_delay(start48 + 128u, 0) == 0);
    assert(zx48_ula_contention_delay(start48 + ZX48_LINE_TSTATES - 1u, 0) == 0);
    assert(zx48_ula_contention_delay(start48 + ZX48_LINE_TSTATES, 0) == 6);
    assert(zx48_ula_contention_delay(start48 + visible48 - 1u, 0) == 0);
    assert(zx48_ula_contention_delay(start48 + visible48, 0) == 0);
    assert(zx48_ula_contention_delay(ZX48_FRAME_TSTATES + start48, 0) == 6);

    assert(zx48_ula_contention_delay(start128 - 1u, 1) == 0);
    assert(zx48_ula_contention_delay(start128, 1) == 6);
    assert(zx48_ula_contention_delay(start128 + 7u, 1) == 0);
    assert(zx48_ula_contention_delay(start128 + 128u, 1) == 0);
    assert(zx48_ula_contention_delay(start128 + ZX128_LINE_TSTATES, 1) == 6);
    assert(zx48_ula_contention_delay(start128 + ZX128_LINE_TSTATES + 1u, 1) == 5);
    assert(zx48_ula_contention_delay(start128 + visible128, 1) == 0);
    assert(zx48_ula_contention_delay(ZX128_FRAME_TSTATES + start128, 1) == 6);

    for (unsigned int line = 0; line < ZX48_VISIBLE_LINES; ++line) {
        unsigned long line_start = start128 + (unsigned long)line * ZX128_LINE_TSTATES;
        for (unsigned int phase = 0; phase < 128u; ++phase)
            assert(zx48_ula_contention_delay(line_start + phase, 1) ==
                   pattern[phase & 7u]);
        assert(zx48_ula_contention_delay(line_start + 128u, 1) == 0);
        assert(zx48_ula_contention_delay(line_start + ZX128_LINE_TSTATES - 1u, 1) == 0);
        assert(zx48_ula_contention_delay(line_start + ZX128_LINE_TSTATES, 1) ==
               (line + 1u < ZX48_VISIBLE_LINES ? 6 : 0));
    }

    puts("ZX48 raster contention: frame and scanline boundaries passed");
    return 0;
}
