#ifndef ZX_STC_PLAYER_H
#define ZX_STC_PLAYER_H

#include <stdint.h>

/* STC (ST Song Compiler / Sound Tracker) module playback.
 *
 * This is a freestanding C port of the MIT-licensed ReVerieTracker
 * `stcformat` parser and `stcengine` playback engine.  See stc_LICENSE.txt
 * for attribution and license text.  The module is intentionally independent
 * of the kernel and of zx_ay_mixer: callers apply the returned AY register
 * writes to their own AY device at 50 Hz, then render the audio block.
 */

#define ZX_STC_MAX_FILE_SIZE 65536u
#define ZX_STC_MAX_PATTERN_ROWS 512u
#define ZX_STC_MAX_PATTERNS 256u
#define ZX_STC_MAX_POSITIONS 256u
#define ZX_STC_MAX_WRITES 16u

typedef struct {
    uint8_t reg;
    uint8_t value;
} zx_stc_write;

typedef struct {
    uint8_t count;
    zx_stc_write writes[ZX_STC_MAX_WRITES];
} zx_stc_frame;

typedef struct {
    uint8_t volumes[32];
    uint8_t noise_levels[32];
    uint8_t tone_masks[32];
    uint8_t noise_masks[32];
    int16_t tones[32];
    uint8_t repeat;
    uint8_t repeat_length;
} zx_stc_sample;

typedef struct {
    int8_t tones[32];
} zx_stc_ornament;

typedef struct {
    uint8_t note;
    uint8_t sample;
    uint8_t effect;
    uint8_t param;
} zx_stc_row;

typedef struct {
    const uint8_t *data;
    uint32_t size;
    uint8_t tempo;
    uint16_t position_count;
    uint8_t positions_pattern[ZX_STC_MAX_POSITIONS];
    int8_t positions_transpose[ZX_STC_MAX_POSITIONS];
    uint8_t sample_present[16];
    zx_stc_sample samples[16];
    uint8_t ornament_present[16];
    zx_stc_ornament ornaments[16];
    uint8_t pattern_present[ZX_STC_MAX_PATTERNS];
    uint16_t pattern_channels[ZX_STC_MAX_PATTERNS][3];
    zx_stc_row rows[3][ZX_STC_MAX_PATTERN_ROWS];
    uint16_t pattern_length;
    uint16_t position_number;
    int8_t transpose;
    uint16_t row_number;
    uint16_t row_frame_number;
    struct {
        int16_t note;
        int16_t sample;
        int16_t ornament;
        uint32_t sample_frame;
        uint8_t envelope;
        uint8_t envelope_period;
    } channels[3];
    uint16_t last_register_writes[16];
    uint8_t looped;
} zx_stc_player;

/* Parse a complete STC file and load position/row zero.  Returns 0 on
 * success, -1 for a malformed or unsupported module. */
int zx_stc_player_init(zx_stc_player *player, const uint8_t *data,
                       uint32_t size);

/* Produce the AY register writes for one 50 Hz frame in `frame`.  The caller
 * must apply them before rendering the next frame.  Returns 0 on success or -1
 * if the module contains an invalid pattern at playback time. */
int zx_stc_player_frame(zx_stc_player *player, zx_stc_frame *frame);

#endif
