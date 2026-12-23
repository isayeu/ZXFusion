#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "zx48_pulse.h"

static void tap_timing(void) {
    /* A five-byte payload: flag FF, data 55 AA 00 and checksum 00. */
    static const unsigned char tap[] = {
        5, 0, 0xFF, 0x55, 0xAA, 0x00, 0x00,
    };
    static const unsigned char payload[] = {0xFF, 0x55, 0xAA, 0x00, 0x00};
    zx48_pulse pulse;
    memset(&pulse, 0, sizeof(pulse));
    assert(zx48_pulse_start(&pulse, tap, sizeof(tap),
                            ZX48_PULSE_TAP, 0) == 1);
    assert(pulse.ear == 1);
    assert(pulse.pilot_left == 3223);
    assert(pulse.next_edge == 2168);

    unsigned long now = 0;
    unsigned char level = 1;
    for (unsigned int i = 0; i < 3223; ++i) {
        now += 2168;
        level ^= 1;
        assert(zx48_pulse_ear(&pulse, now) == level);
    }
    assert(pulse.pilot_left == 0);
    assert(pulse.next_edge == now + 667);

    now += 667;
    level ^= 1;
    assert(zx48_pulse_ear(&pulse, now) == level);
    assert(pulse.next_edge == now + 735);
    now += 735;
    level ^= 1;
    assert(zx48_pulse_ear(&pulse, now) == level);

    for (unsigned int byte = 0; byte < sizeof(payload); ++byte) {
        for (unsigned int bit = 0; bit < 8; ++bit) {
            unsigned long duration =
                payload[byte] & (1u << (7u - bit)) ? 1710ul : 855ul;
            for (unsigned int half = 0; half < 2; ++half) {
                now += duration;
                level ^= 1;
                unsigned char ear = zx48_pulse_ear(&pulse, now);
                assert(ear == level);
            }
        }
    }
    assert(pulse.next_edge == now + 3500ul * 1000ul);
    assert(pulse.ear == level);

    static const unsigned char header_tap[] = {2, 0, 0x00, 0x00};
    memset(&pulse, 0, sizeof(pulse));
    assert(zx48_pulse_start(&pulse, header_tap, sizeof(header_tap),
                            ZX48_PULSE_TAP, 0) == 1);
    assert(pulse.pilot_left == 8063);
}

static void tzx_timing(void) {
    unsigned char tzx[64];
    unsigned int length = 0;
    static const unsigned char signature[] = {
        'Z', 'X', 'T', 'a', 'p', 'e', '!', 0x1a, 0x01, 0x14,
    };
    memcpy(tzx, signature, sizeof(signature));
    length = sizeof(signature);
    tzx[length++] = 0x11; /* turbo data block */
    static const unsigned char header[] = {
        100 & 255, 100 >> 8,
        10 & 255, 10 >> 8,
        20 & 255, 20 >> 8,
        30 & 255, 30 >> 8,
        50 & 255, 50 >> 8,
        2 & 255, 2 >> 8,
        4,                    /* used bits in last byte */
        1 & 255, 1 >> 8,      /* pause */
        2, 0, 0,              /* data length */
    };
    memcpy(tzx + length, header, sizeof(header));
    length += sizeof(header);
    tzx[length++] = 0x00;
    tzx[length++] = 0xFF;
    assert(zx48_tzx_validate(tzx, length) == 1);

    zx48_pulse pulse;
    memset(&pulse, 0, sizeof(pulse));
    assert(zx48_pulse_start(&pulse, tzx, length, ZX48_PULSE_TZX, 0) == 1);
    assert(pulse.ear == 0);
    assert(pulse.pilot_left == 2);
    assert(pulse.next_edge == 100);

    unsigned long now = 0;
    unsigned char level = 0;
    for (unsigned int i = 0; i < 2; ++i) {
        now += 100;
        level ^= 1;
        assert(zx48_pulse_ear(&pulse, now) == level);
    }
    assert(pulse.next_edge == now + 10);
    now += 10;
    level ^= 1;
    assert(zx48_pulse_ear(&pulse, now) == level);
    assert(pulse.next_edge == now + 20);
    now += 20;
    level ^= 1;
    assert(zx48_pulse_ear(&pulse, now) == level);

    unsigned int half_bits = 0;
    for (unsigned int byte = 0; byte < 2; ++byte) {
        unsigned int bits = byte == 0 ? 8 : 4;
        unsigned char value = byte == 0 ? 0x00 : 0xFF;
        for (unsigned int bit = 0; bit < bits; ++bit) {
            unsigned long duration =
                value & (1u << (7u - bit)) ? 50ul : 30ul;
            for (unsigned int half = 0; half < 2; ++half) {
                now += duration;
                ++half_bits;
                level ^= 1;
                unsigned char ear = zx48_pulse_ear(&pulse, now);
                if (half_bits == 24)
                    assert(ear == 1); /* TZX pause lead-in level. */
                else
                    assert(ear == level);
            }
        }
    }
    assert(pulse.next_edge == now + 3500ul);
    assert(pulse.ear == 1);
}

int main(void) {
    tap_timing();
    tzx_timing();
    puts("ZX48 pulse timing: TAP pilot/sync/data and TZX turbo data passed");
    return 0;
}
