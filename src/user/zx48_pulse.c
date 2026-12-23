#include "zx48_pulse.h"

enum { PILOT = 1, SYNC_ONE, SYNC_TWO, DATA, TONE, SEQUENCE,
       PAUSE_LEAD, PAUSE, FINISHED };

static unsigned int little16(const unsigned char *p) {
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

static unsigned int bit_duration(const zx48_pulse *pulse) {
    unsigned char value = pulse->block.data[pulse->byte_index];
    return (value & (1u << pulse->bit_index)) ?
           pulse->block.one_length : pulse->block.zero_length;
}

static void enter_data(zx48_pulse *pulse, unsigned long now) {
    pulse->stage = DATA;
    pulse->byte_index = 0;
    pulse->bit_index = 7;
    pulse->half_bit = 0;
    pulse->bits_left = (pulse->block.length - 1u) * 8u +
                       pulse->block.used_last;
    pulse->next_edge = now + bit_duration(pulse);
}

static void enter_sync_or_data(zx48_pulse *pulse, unsigned long now) {
    if (pulse->block.sync_one) {
        pulse->stage = SYNC_ONE;
        pulse->next_edge = now + pulse->block.sync_one;
    } else if (pulse->block.sync_two) {
        pulse->stage = SYNC_TWO;
        pulse->next_edge = now + pulse->block.sync_two;
    } else enter_data(pulse, now);
}

static void enter_pause(zx48_pulse *pulse, unsigned long now) {
    if (pulse->format == ZX48_PULSE_TAP) {
        /* Leave the final data edge visible to the ROM's last bit sampler;
         * forcing the idle level here would cancel a 1->0 final transition. */
        pulse->stage = PAUSE;
        pulse->next_edge = now + 3500ul * pulse->block.pause_ms;
    } else {
        /* TZX places an opposite-level lead-in of one millisecond before
         * the low pause, so the final pulse still produces an edge. */
        pulse->ear = 1;
        pulse->stage = PAUSE_LEAD;
        pulse->next_edge = now + 3500ul;
    }
}

static int next_block(zx48_pulse *pulse, unsigned long now) {
    for (;;) {
        int status;
        if (pulse->format == ZX48_PULSE_TAP) {
            zx48_tap_block tap;
            status = zx48_tap_next(pulse->tape, pulse->tape_size,
                                   &pulse->position, &tap);
            if (status == 1) {
                pulse->block.kind = ZX48_TZX_DATA;
                pulse->block.data = tap.bytes;
                pulse->block.length = tap.length;
                pulse->block.pilot_length = 2168;
                pulse->block.pilot_count = tap.bytes[0] < 128 ? 8063 : 3223;
                pulse->block.sync_one = 667;
                pulse->block.sync_two = 735;
                pulse->block.zero_length = 855;
                pulse->block.one_length = 1710;
                pulse->block.used_last = 8;
                pulse->block.pause_ms = 1000;
            }
        } else {
            status = zx48_tzx_next(pulse->tape, pulse->tape_size,
                                   &pulse->position, &pulse->block);
        }
        if (status != 1) {
            pulse->stage = FINISHED;
            pulse->ear = pulse->format == ZX48_PULSE_TAP;
            return 0;
        }
        switch (pulse->block.kind) {
        case ZX48_TZX_LEVEL:
            pulse->ear = pulse->block.level;
            continue;
        case ZX48_TZX_PAUSE:
            enter_pause(pulse, now);
            return 1;
        case ZX48_TZX_TONE:
            pulse->stage = TONE;
            pulse->pulse_index = 0;
            pulse->next_edge = now + pulse->block.tone_length;
            return 1;
        case ZX48_TZX_SEQUENCE:
            pulse->stage = SEQUENCE;
            pulse->pulse_index = 0;
            pulse->next_edge = now + little16(pulse->block.data);
            return 1;
        case ZX48_TZX_DATA:
            pulse->pilot_left = pulse->block.pilot_count;
            if (pulse->pilot_left) {
                pulse->stage = PILOT;
                pulse->next_edge = now + pulse->block.pilot_length;
            } else enter_sync_or_data(pulse, now);
            return 1;
        default:
            pulse->stage = FINISHED;
            return 0;
        }
    }
}

int zx48_pulse_start(zx48_pulse *pulse, const unsigned char *tape,
                     unsigned int tape_size, unsigned char format,
                     unsigned long now) {
    pulse->tape = tape;
    pulse->tape_size = tape_size;
    pulse->format = format;
    pulse->position = format == ZX48_PULSE_TZX ? 10 : 0;
    pulse->stage = FINISHED;
    pulse->ear = format == ZX48_PULSE_TAP;
    return next_block(pulse, now);
}

unsigned char zx48_pulse_ear(zx48_pulse *pulse, unsigned long now) {
    while (pulse->stage != FINISHED && now >= pulse->next_edge) {
        unsigned long edge = pulse->next_edge;
        switch (pulse->stage) {
        case PILOT:
            pulse->ear ^= 1;
            if (--pulse->pilot_left) pulse->next_edge = edge + pulse->block.pilot_length;
            else enter_sync_or_data(pulse, edge);
            break;
        case SYNC_ONE:
            pulse->ear ^= 1;
            if (pulse->block.sync_two) {
                pulse->stage = SYNC_TWO;
                pulse->next_edge = edge + pulse->block.sync_two;
            } else enter_data(pulse, edge);
            break;
        case SYNC_TWO:
            pulse->ear ^= 1;
            enter_data(pulse, edge);
            break;
        case DATA:
            pulse->ear ^= 1;
            if (!pulse->half_bit) {
                pulse->half_bit = 1;
                pulse->next_edge = edge + bit_duration(pulse);
                break;
            }
            pulse->half_bit = 0;
            if (--pulse->bits_left == 0) {
                if (pulse->block.pause_ms) enter_pause(pulse, edge);
                else next_block(pulse, edge);
            } else {
                if (pulse->bit_index) --pulse->bit_index;
                else {
                    pulse->bit_index = 7;
                    ++pulse->byte_index;
                }
                pulse->next_edge = edge + bit_duration(pulse);
            }
            break;
        case TONE:
            pulse->ear ^= 1;
            if (++pulse->pulse_index == pulse->block.pulse_count)
                next_block(pulse, edge);
            else pulse->next_edge = edge + pulse->block.tone_length;
            break;
        case SEQUENCE:
            pulse->ear ^= 1;
            if (++pulse->pulse_index == pulse->block.pulse_count)
                next_block(pulse, edge);
            else pulse->next_edge = edge + little16(pulse->block.data +
                                                    2u * pulse->pulse_index);
            break;
        case PAUSE:
            next_block(pulse, edge);
            break;
        case PAUSE_LEAD:
            pulse->ear = 0;
            if (pulse->block.pause_ms > 1) {
                pulse->stage = PAUSE;
                pulse->next_edge = edge + 3500ul * (pulse->block.pause_ms - 1);
            } else next_block(pulse, edge);
            break;
        default:
            pulse->stage = FINISHED;
            break;
        }
    }
    return pulse->ear;
}
