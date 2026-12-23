/* STC (ST Song Compiler / Sound Tracker) parser and playback engine.
 *
 * Freestanding C port of the MIT-licensed ReVerieTracker projects:
 *   https://github.com/reverietracker/stcformat  (readSTC)
 *   https://github.com/reverietracker/stcengine  (STCEngine)
 * Author of the reference implementation: Matt Westcott.
 * See src/user/stc_LICENSE.txt for attribution and license text.
 */

#include "stc_player.h"

static const uint16_t stc_tone_periods[96] = {
    0x0ef8, 0x0e10, 0x0d60, 0x0c80, 0x0bd8, 0x0b28, 0x0a88, 0x09f0,
    0x0960, 0x08e0, 0x0858, 0x07e0, 0x077c, 0x0708, 0x06b0, 0x0640,
    0x05ec, 0x0594, 0x0544, 0x04f8, 0x04b0, 0x0470, 0x042c, 0x03f0,
    0x03be, 0x0384, 0x0358, 0x0320, 0x02f6, 0x02ca, 0x02a2, 0x027c,
    0x0258, 0x0238, 0x0216, 0x01f8, 0x01df, 0x01c2, 0x01ac, 0x0190,
    0x017b, 0x0165, 0x0151, 0x013e, 0x012c, 0x011c, 0x010b, 0x00fc,
    0x00ef, 0x00e1, 0x00d6, 0x00c8, 0x00bd, 0x00b2, 0x00a8, 0x009f,
    0x0096, 0x008e, 0x0085, 0x007e, 0x0077, 0x0070, 0x006b, 0x0064,
    0x005e, 0x0059, 0x0054, 0x004f, 0x004b, 0x0047, 0x0042, 0x003f,
    0x003b, 0x0038, 0x0035, 0x0032, 0x002f, 0x002c, 0x002a, 0x0027,
    0x0025, 0x0023, 0x0021, 0x001f, 0x001d, 0x001c, 0x001a, 0x0019,
    0x0017, 0x0016, 0x0015, 0x0013, 0x0012, 0x0011, 0x0010, 0x000f
};

static void stc_zero(void *pointer, uint32_t length) {
    volatile uint8_t *bytes = (volatile uint8_t *)pointer;
    while (length-- != 0u) *bytes++ = 0;
}

static uint16_t stc_u16(const uint8_t *bytes) {
    return (uint16_t)bytes[0] | (uint16_t)((uint16_t)bytes[1] << 8);
}

static void stc_empty_row(zx_stc_row *row) {
    row->note = 0x81u;
    row->sample = 0;
    row->effect = 0;
    row->param = 0;
}

static int stc_parse_samples(zx_stc_player *player, uint32_t positions_offset) {
    if ((positions_offset - 27u) % 99u != 0u) return -1;
    for (uint32_t offset = 27u; offset < positions_offset; offset += 99u) {
        uint8_t number = player->data[offset];
        if (number >= 16u) return -1;
        zx_stc_sample *sample = &player->samples[number];
        sample->repeat = player->data[offset + 97u];
        sample->repeat_length = player->data[offset + 98u];
        for (unsigned int i = 0; i < 32u; ++i) {
            uint8_t b1 = player->data[offset + 1u + i * 3u];
            uint8_t b2 = player->data[offset + 2u + i * 3u];
            uint8_t b3 = player->data[offset + 3u + i * 3u];
            uint16_t tone = (uint16_t)b3 |
                            (uint16_t)((uint16_t)(b1 & 0xf0u) << 4);
            sample->volumes[i] = (uint8_t)(b1 & 0x0fu);
            sample->noise_levels[i] = (uint8_t)(b2 & 0x1fu);
            sample->tone_masks[i] = (uint8_t)((b2 & 0x40u) != 0u);
            sample->noise_masks[i] = (uint8_t)((b2 & 0x80u) != 0u);
            sample->tones[i] = (b2 & 0x20u) ? (int16_t)(-(int16_t)tone) :
                                                  (int16_t)tone;
        }
        player->sample_present[number] = 1;
    }
    return 0;
}

static int stc_parse_ornaments(zx_stc_player *player, uint32_t ornaments_offset,
                               uint32_t patterns_offset) {
    if ((patterns_offset - ornaments_offset) % 33u != 0u) return -1;
    for (uint32_t offset = ornaments_offset; offset < patterns_offset;
         offset += 33u) {
        uint8_t number = player->data[offset];
        if (number >= 16u) return -1;
        for (unsigned int i = 0; i < 32u; ++i)
            player->ornaments[number].tones[i] =
                (int8_t)player->data[offset + 1u + i];
        player->ornament_present[number] = 1;
    }
    return 0;
}

static int stc_parse_positions(zx_stc_player *player, uint32_t positions_offset,
                               uint32_t ornaments_offset) {
    if (positions_offset + 1u > ornaments_offset) return -1;
    uint16_t count = (uint16_t)player->data[positions_offset] + 1u;
    if (count > ZX_STC_MAX_POSITIONS) return -1;
    if ((uint32_t)positions_offset + 1u + (uint32_t)count * 2u >
        ornaments_offset)
        return -1;
    for (uint16_t i = 0; i < count; ++i) {
        uint32_t offset = positions_offset + 1u + (uint32_t)i * 2u;
        player->positions_pattern[i] = player->data[offset];
        player->positions_transpose[i] = (int8_t)player->data[offset + 1u];
    }
    player->position_count = count;
    return 0;
}

static int stc_parse_patterns(zx_stc_player *player, uint32_t patterns_offset) {
    uint32_t offset = patterns_offset;
    for (unsigned int header = 0; header < 1024u; ++header) {
        if (offset >= player->size) return -1;
        uint8_t number = player->data[offset];
        if (number == 0xffu) return 0;
        if (offset + 7u > player->size) return -1;
        uint16_t channel0 = stc_u16(player->data + offset + 1u);
        uint16_t channel1 = stc_u16(player->data + offset + 3u);
        uint16_t channel2 = stc_u16(player->data + offset + 5u);
        if (channel0 >= player->size || channel1 >= player->size ||
            channel2 >= player->size)
            return -1;
        player->pattern_channels[number][0] = channel0;
        player->pattern_channels[number][1] = channel1;
        player->pattern_channels[number][2] = channel2;
        player->pattern_present[number] = 1;
        offset += 7u;
    }
    return -1;
}

static int stc_decode_channel(zx_stc_player *player, unsigned int channel,
                              uint32_t offset, uint16_t *rows_out) {
    zx_stc_row row;
    stc_empty_row(&row);
    uint8_t skip = 0;
    uint16_t rows = 0;
    for (;;) {
        if (offset >= player->size) return -1;
        uint8_t code = player->data[offset++];
        int put_note = 0;
        if (code < 0x60u) {
            row.note = code;
            put_note = 1;
        } else if (code < 0x70u) {
            row.sample = (uint8_t)(code & 0x0fu);
        } else if (code < 0x80u) {
            row.effect = 0x0fu;
            row.param = (uint8_t)(code & 0x0fu);
        } else if (code == 0x80u) {
            row.note = 0x80u;
            put_note = 1;
        } else if (code == 0x81u) {
            row.note = 0x81u;
            put_note = 1;
        } else if (code < 0x88u) {
            return -1;
        } else if (code < 0x8fu) {
            row.effect = (uint8_t)(code & 0x0fu);
            if (offset >= player->size) return -1;
            row.param = player->data[offset++];
        } else if (code < 0xa1u) {
            return -1;
        } else if (code < 0xe1u) {
            skip = (uint8_t)(code - 0xa1u);
        } else if (code == 0xffu) {
            break;
        } else {
            return -1;
        }
        if (put_note) {
            if (rows >= ZX_STC_MAX_PATTERN_ROWS) return -1;
            player->rows[channel][rows++] = row;
            for (unsigned int i = 0; i < skip; ++i) {
                if (rows >= ZX_STC_MAX_PATTERN_ROWS) return -1;
                zx_stc_row empty;
                stc_empty_row(&empty);
                player->rows[channel][rows++] = empty;
            }
            stc_empty_row(&row);
        }
    }
    *rows_out = rows;
    return 0;
}

static int stc_load_pattern(zx_stc_player *player, uint8_t number) {
    if (!player->pattern_present[number]) return -1;
    for (unsigned int channel = 0; channel < 3u; ++channel)
        for (unsigned int row = 0; row < ZX_STC_MAX_PATTERN_ROWS; ++row) {
            zx_stc_row empty;
            stc_empty_row(&empty);
            player->rows[channel][row] = empty;
        }
    uint16_t lengths[3] = {0, 0, 0};
    for (unsigned int channel = 0; channel < 3u; ++channel) {
        if (stc_decode_channel(player, channel,
                               player->pattern_channels[number][channel],
                               &lengths[channel]) < 0)
            return -1;
    }
    uint16_t length = 0;
    for (unsigned int channel = 0; channel < 3u; ++channel)
        if (lengths[channel] > length) length = lengths[channel];
    if (length == 0) return -1;
    player->pattern_length = length;
    return 0;
}

static int stc_load_row(zx_stc_player *player, uint16_t row);
static int stc_load_position(zx_stc_player *player, uint16_t position);

static int stc_load_row(zx_stc_player *player, uint16_t row) {
    if (row >= player->pattern_length) return -1;
    player->row_number = row;
    player->row_frame_number = 0;
    for (unsigned int channel = 0; channel < 3u; ++channel) {
        const zx_stc_row *data = &player->rows[channel][row];
        if (data->note == 0x80u) {
            player->channels[channel].note = -1;
        } else if (data->note == 0x81u) {
            /* Leave the channel state unchanged. */
        } else {
            player->channels[channel].note =
                (int16_t)data->note + (int16_t)player->transpose;
            player->channels[channel].sample_frame = 0;
            if (data->sample != 0u) {
                if (data->sample < 16u && player->sample_present[data->sample])
                    player->channels[channel].sample = data->sample;
                else
                    player->channels[channel].sample = -1;
            }
            if (data->effect == 0x0fu) {
                player->channels[channel].envelope = 0;
                if (data->param == 0u)
                    player->channels[channel].ornament = -1;
                else if (data->param < 16u &&
                         player->ornament_present[data->param])
                    player->channels[channel].ornament = data->param;
                else
                    player->channels[channel].ornament = -1;
            } else if (data->effect != 0u) {
                player->channels[channel].ornament = -1;
                player->channels[channel].envelope = data->effect;
                player->channels[channel].envelope_period = data->param;
            }
        }
    }
    return 0;
}

static int stc_load_position(zx_stc_player *player, uint16_t position) {
    if (position >= player->position_count) return -1;
    uint8_t pattern = player->positions_pattern[position];
    if (stc_load_pattern(player, pattern) < 0) return -1;
    player->position_number = position;
    player->transpose = player->positions_transpose[position];
    return stc_load_row(player, 0);
}

static int stc_advance_row(zx_stc_player *player) {
    uint16_t next = (uint16_t)(player->row_number + 1u);
    if (next >= player->pattern_length) {
        uint16_t next_position = (uint16_t)(player->position_number + 1u);
        if (next_position >= player->position_count) {
            player->looped = 1;
            next_position = 0;
        }
        return stc_load_position(player, next_position);
    }
    return stc_load_row(player, next);
}

static void stc_write_register(zx_stc_player *player, zx_stc_frame *frame,
                               uint8_t reg, uint8_t value) {
    if (player->last_register_writes[reg] == (uint16_t)value) return;
    player->last_register_writes[reg] = value;
    if (frame->count < ZX_STC_MAX_WRITES) {
        frame->writes[frame->count].reg = reg;
        frame->writes[frame->count].value = value;
        ++frame->count;
    }
}

int zx_stc_player_init(zx_stc_player *player, const uint8_t *data,
                       uint32_t size) {
    if (player == 0 || data == 0 || size < 27u ||
        size > ZX_STC_MAX_FILE_SIZE)
        return -1;
    stc_zero(player, (uint32_t)sizeof(*player));
    player->data = data;
    player->size = size;
    uint8_t tempo = data[0];
    if (tempo == 0u) return -1;
    player->tempo = tempo;
    uint32_t positions_offset = stc_u16(data + 1u);
    uint32_t ornaments_offset = stc_u16(data + 3u);
    uint32_t patterns_offset = stc_u16(data + 5u);
    if (positions_offset < 27u || positions_offset > size ||
        ornaments_offset < positions_offset || ornaments_offset > size ||
        patterns_offset < ornaments_offset || patterns_offset > size)
        return -1;
    if (stc_parse_samples(player, positions_offset) < 0 ||
        stc_parse_positions(player, positions_offset, ornaments_offset) < 0 ||
        stc_parse_ornaments(player, ornaments_offset, patterns_offset) < 0 ||
        stc_parse_patterns(player, patterns_offset) < 0)
        return -1;
    for (unsigned int i = 0; i < 16u; ++i)
        player->last_register_writes[i] = 0xffffu;
    for (unsigned int channel = 0; channel < 3u; ++channel) {
        player->channels[channel].note = -1;
        player->channels[channel].sample = -1;
        player->channels[channel].ornament = -1;
        player->channels[channel].sample_frame = 0;
        player->channels[channel].envelope = 0;
        player->channels[channel].envelope_period = 0;
    }
    if (stc_load_position(player, 0) < 0) return -1;
    return 0;
}

int zx_stc_player_frame(zx_stc_player *player, zx_stc_frame *frame) {
    if (player == 0 || frame == 0) return -1;
    frame->count = 0;
    uint8_t mixer = 0xc0u;
    uint8_t noise_level = 0;
    uint8_t envelope = 0;
    uint8_t envelope_period = 0;
    uint8_t volumes[3] = {0, 0, 0};
    for (unsigned int channel = 0; channel < 3u; ++channel) {
        const zx_stc_sample *sample = 0;
        if (player->channels[channel].sample >= 0 &&
            player->channels[channel].sample < 16)
            sample = &player->samples[player->channels[channel].sample];
        if (player->channels[channel].note < 0 || sample == 0 ||
            (player->channels[channel].sample_frame >= 32u &&
             sample->repeat == 0u)) {
            if (player->last_register_writes[channel * 2u] == 0xffffu)
                stc_write_register(player, frame, (uint8_t)(channel * 2u), 0);
            if (player->last_register_writes[channel * 2u + 1u] == 0xffffu)
                stc_write_register(player, frame,
                                   (uint8_t)(channel * 2u + 1u), 0);
            volumes[channel] = 0;
            continue;
        }
        uint32_t sample_frame = player->channels[channel].sample_frame;
        if (sample_frame >= 32u) {
            if (sample->repeat_length == 0u)
                sample_frame = 0;
            else
                sample_frame =
                    (((sample_frame - 32u) % sample->repeat_length) +
                     sample->repeat) % 32u;
        }
        int32_t note = player->channels[channel].note;
        if (player->channels[channel].ornament >= 0 &&
            player->channels[channel].ornament < 16)
            note += player->ornaments[player->channels[channel].ornament]
                        .tones[sample_frame];
        if (note < 0) note = 0;
        if (note > 95) note = 95;
        int32_t period = (int32_t)stc_tone_periods[note] -
                         (int32_t)sample->tones[sample_frame];
        period &= 0x0fff;
        stc_write_register(player, frame, (uint8_t)(channel * 2u),
                           (uint8_t)(period & 0xff));
        stc_write_register(player, frame, (uint8_t)(channel * 2u + 1u),
                           (uint8_t)((period >> 8) & 0x0fu));
        uint8_t volume;
        if (player->channels[channel].envelope == 0u) {
            volume = sample->volumes[sample_frame];
        } else {
            volume = 16u;
            envelope = player->channels[channel].envelope;
            envelope_period = player->channels[channel].envelope_period;
        }
        if (sample->tone_masks[sample_frame] != 0u)
            mixer |= (uint8_t)(1u << channel);
        if (sample->noise_masks[sample_frame] != 0u)
            mixer |= (uint8_t)(8u << channel);
        else
            noise_level = sample->noise_levels[sample_frame];
        volumes[channel] = volume;
        ++player->channels[channel].sample_frame;
    }
    stc_write_register(player, frame, 6, noise_level);
    stc_write_register(player, frame, 7, mixer);
    for (unsigned int channel = 0; channel < 3u; ++channel)
        stc_write_register(player, frame, (uint8_t)(8u + channel),
                           volumes[channel]);
    stc_write_register(player, frame, 11, envelope_period);
    stc_write_register(player, frame, 12, 0);
    stc_write_register(player, frame, 13, envelope);
    ++player->row_frame_number;
    if (player->row_frame_number >= player->tempo) {
        if (stc_advance_row(player) < 0) return -1;
    }
    return 0;
}
