#include "zxos.h"
#include "ogg/ogg_decode.h"
#include "ay_mixer.h"
#include "stc_player.h"

#include <stdint.h>

#define PLAYWAV_PATH_MAX 64u
#define PLAYWAV_HEADER_MAX 4096u
#define PLAYWAV_BLOCK_FRAMES 1024u
#define PLAYWAV_OUTPUT_FRAMES (PLAYWAV_BLOCK_FRAMES * 2u + 4u)
#define PLAYWAV_FIR_TAPS 63u
#define PLAYWAV_OUTPUT_RATE 44100u
#define PLAYWAV_STC_FRAME_SAMPLES 882u
#define PLAYWAV_STC_CLOCK 1773400u

static uint16_t le16(const unsigned char *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t le32(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int tag(const unsigned char *p, char a, char b, char c, char d) {
    return p[0] == (unsigned char)a && p[1] == (unsigned char)b &&
           p[2] == (unsigned char)c && p[3] == (unsigned char)d;
}

static int32_t sample16(const unsigned char *p, unsigned int bits,
                        int float_samples) {
    if (float_samples) {
        union { uint32_t word; float value; } sample;
        sample.word = le32(p);
        float value = sample.value;
        if (value != value) return 0;
        if (value <= -1.0f) return -32768;
        if (value >= 1.0f) return 32767;
        return (int32_t)(value * 32767.0f);
    }
    if (bits == 8) return ((int32_t)p[0] - 128) * 256;
    if (bits == 16) return (int16_t)le16(p);
    if (bits == 24) return (int16_t)le16(p + 1);
    return (int16_t)le16(p + 2); /* 32-bit PCM: keep the signed high word. */
}

static int read_exact(int fd, unsigned char *buffer, unsigned int length) {
    unsigned int done = 0;
    while (done < length) {
        int got = zx_file_read(fd, buffer + done, length - done);
        if (got <= 0 || (unsigned int)got > length - done) return -1;
        done += (unsigned int)got;
    }
    return 0;
}

static int file_is_ogg(int fd) {
    unsigned char magic[4];
    if (zx_file_seek(fd, 0, ZX_SEEK_SET) < 0) return 0;
    int result = read_exact(fd, magic, 4) == 0 &&
                 tag(magic, 'O', 'g', 'g', 'S');
    if (zx_file_seek(fd, 0, ZX_SEEK_SET) < 0) return 0;
    return result;
}

static void message(const char *text) {
    zx_size_t length = 0;
    while (text[length]) ++length;
    zx_write(text, length);
}

static int path_has_stc_extension(const char *path) {
    unsigned int length = 0;
    while (path && path[length]) ++length;
    if (length < 5u || path[length - 4u] != '.') return 0;
    char a = path[length - 3u], b = path[length - 2u], c = path[length - 1u];
    return (a == 'S' || a == 's') && (b == 'T' || b == 't') &&
           (c == 'C' || c == 'c');
}

static int parse_wav(int fd, unsigned int *channels, unsigned int *rate,
                     unsigned int *bits, int *float_samples,
                     unsigned int *data_offset, uint32_t *data_size) {
    unsigned char header[PLAYWAV_HEADER_MAX];
    long long file_size = zx_file_seek(fd, 0, ZX_SEEK_END);
    if (file_size < 12 || zx_file_seek(fd, 0, ZX_SEEK_SET) < 0) return -1;
    unsigned int header_size = file_size < PLAYWAV_HEADER_MAX ?
        (unsigned int)file_size : PLAYWAV_HEADER_MAX;
    if (read_exact(fd, header, header_size) < 0) return -1;
    int got = (int)header_size;
    if (got < 12 || !tag(header, 'R', 'I', 'F', 'F') ||
        !tag(header + 8, 'W', 'A', 'V', 'E')) return -1;
    uint64_t riff_end = (uint64_t)le32(header + 4) + 8u;
    if (riff_end < 12 || riff_end > (uint64_t)file_size) return -1;
    unsigned int offset = 12;
    int have_fmt = 0;
    int have_data = 0;
    while (offset + 8 <= (unsigned int)got) {
        uint32_t size = le32(header + offset + 4);
        unsigned int payload = offset + 8;
        if ((uint64_t)payload + size + (size & 1u) > riff_end) return -1;
        if (payload > (unsigned int)got) break;
        if (tag(header + offset, 'f', 'm', 't', ' ') && size >= 16) {
            if (size > (unsigned int)got - payload) break;
            unsigned int format = le16(header + payload);
            unsigned int channel_count = le16(header + payload + 2);
            unsigned int sample_bits = le16(header + payload + 14);
            unsigned int float_format = 0;
            if (format == 0xfffeu) {
                static const unsigned char guid_tail[8] = {
                    0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71
                };
                if (size < 40 || le16(header + payload + 16) < 22) return -1;
                format = le32(header + payload + 24);
                if ((format != 1u && format != 3u) ||
                    le16(header + payload + 28) != 0 ||
                    le16(header + payload + 30) != 0x0010u) return -1;
                for (unsigned int i = 0; i < sizeof(guid_tail); ++i)
                    if (header[payload + 32u + i] != guid_tail[i]) return -1;
                unsigned int valid_bits = le16(header + payload + 18);
                if (!valid_bits || valid_bits > sample_bits) return -1;
            }
            if (format == 3u) {
                if (sample_bits != 32u) return -1;
                float_format = 1;
            } else if (format == 1u) {
                if (sample_bits != 8u && sample_bits != 16u &&
                    sample_bits != 24u && sample_bits != 32u) return -1;
            } else {
                return -1;
            }
            if (channel_count != 1u && channel_count != 2u) return -1;
            *channels = channel_count;
            *rate = le32(header + payload + 4);
            *bits = sample_bits;
            *float_samples = (int)float_format;
            unsigned int align = channel_count * (sample_bits / 8u);
            if (le16(header + payload + 12) != align ||
                (*rate != 22050u && *rate != 44100u && *rate != 48000u) ||
                le32(header + payload + 8) != *rate * align) return -1;
            have_fmt = 1;
        } else if (tag(header + offset, 'd', 'a', 't', 'a')) {
            *data_offset = payload;
            *data_size = size;
            have_data = 1;
            break;
        }
        if (size > (unsigned int)got - payload) return -1;
        offset = payload + size + (size & 1u);
    }
    if (!have_fmt || !have_data ||
        (*rate != 22050u && *rate != 44100u && *rate != 48000u) ||
        *data_size % (*channels * (*bits / 8u))) return -1;
    return 0;
}

/* 63-tap Hamming-windowed sinc low-pass, Q15, normalized to 32768. It is
 * applied to the 48 kHz stream before decimation so frequencies above the
 * 44.1 kHz Nyquist limit are attenuated instead of aliased. */
static const int16_t playwav_fir[PLAYWAV_FIR_TAPS] = {
    -21, 27, -32, 34, -31, 20, 0, -31,
    69, -111, 147, -167, 161, -119, 36, 84,
    -230, 384, -517, 598, -595, 480, -237, -140,
    639, -1230, 1870, -2507, 3081, -3538, 3833, 28854,
    3833, -3538, 3081, -2507, 1870, -1230, 639, -140,
    -237, 480, -595, 598, -517, 384, -230, 84,
    36, -119, 161, -167, 147, -111, 69, -31,
    0, 20, -31, 34, -32, 27, -21
};

typedef struct {
    int16_t history[PLAYWAV_FIR_TAPS];
    unsigned int position;
    int primed;
} playwav_fir_state;

static int16_t playwav_lowpass(playwav_fir_state *state, int16_t sample) {
    if (!state->primed) {
        /* Assume the signal before the first block equals its first sample;
         * this avoids a startup transient and keeps constant tones exact. */
        for (unsigned int i = 0; i < PLAYWAV_FIR_TAPS; ++i) state->history[i] = sample;
        state->position = 0;
        state->primed = 1;
    }
    state->history[state->position] = sample;
    int64_t sum = 0;
    unsigned int index = state->position;
    for (unsigned int i = 0; i < PLAYWAV_FIR_TAPS; ++i) {
        sum += (int64_t)playwav_fir[i] * state->history[index];
        index = index == 0 ? PLAYWAV_FIR_TAPS - 1u : index - 1u;
    }
    state->position = (state->position + 1u) % PLAYWAV_FIR_TAPS;
    int64_t value = sum >= 0 ? (sum + 16384) / 32768 :
                    -((-sum + 16384) / 32768);
    return (int16_t)value;
}

typedef struct {
    unsigned int rate;
    uint64_t total_outputs;
    uint64_t next_output;
    uint64_t input_index;
    int32_t previous;
    int32_t last;
    int have_previous;
    int overflow;
    playwav_fir_state fir;
} playwav_resampler;

static void playwav_resampler_init(playwav_resampler *r, unsigned int rate,
                                   uint64_t source_frames) {
    r->rate = rate;
    r->total_outputs = source_frames * PLAYWAV_OUTPUT_RATE / rate;
    r->next_output = 0;
    r->input_index = 0;
    r->previous = 0;
    r->last = 0;
    r->have_previous = 0;
    r->overflow = 0;
    r->fir.position = 0;
    r->fir.primed = 0;
}

static void playwav_resampler_push(playwav_resampler *r, int16_t sample,
                                   int16_t *output, unsigned int capacity,
                                   unsigned int *count) {
    int16_t filtered = r->rate == 48000u ? playwav_lowpass(&r->fir, sample) : sample;
    if (!r->have_previous) {
        if (r->total_outputs > 0) {
            if (*count >= capacity) { r->overflow = 1; return; }
            output[(*count)++] = filtered;
            r->next_output = 1;
        }
        r->previous = filtered;
        r->last = filtered;
        r->have_previous = 1;
        r->input_index = 1;
        return;
    }
    uint64_t limit = r->input_index * (uint64_t)PLAYWAV_OUTPUT_RATE;
    uint64_t base = (r->input_index - 1) * (uint64_t)PLAYWAV_OUTPUT_RATE;
    while (r->next_output < r->total_outputs) {
        uint64_t position = r->next_output * (uint64_t)r->rate;
        if (position > limit) break;
        uint64_t delta = position - base;
        int64_t difference = (int64_t)filtered - (int64_t)r->previous;
        int64_t scaled = difference * (int64_t)delta;
        int64_t rounded = scaled >= 0 ? (scaled + 22050) / 44100 :
                          -((-scaled + 22050) / 44100);
        if (*count >= capacity) { r->overflow = 1; return; }
        output[(*count)++] = (int16_t)(r->previous + rounded);
        ++r->next_output;
    }
    r->previous = filtered;
    r->last = filtered;
    ++r->input_index;
}

static unsigned int playwav_resampler_flush(playwav_resampler *r,
                                            int16_t *output, unsigned int capacity) {
    unsigned int count = 0;
    while (r->next_output < r->total_outputs) {
        if (count >= capacity) { r->overflow = 1; break; }
        output[count++] = (int16_t)r->last;
        ++r->next_output;
    }
    return count;
}

/* Queue one converted block, honoring backpressure and Ctrl+C. Returns 0 on
 * success, -1 when the PCM device is unavailable; *interrupted reports a
 * cancellation request. */
static int playwav_send(const int16_t *samples, unsigned int count, int *interrupted) {
    unsigned int sent = 0;
    while (sent < count) {
        if (zx_check_break()) {
            *interrupted = 1;
            return 0;
        }
        unsigned int chunk = count - sent;
        if (chunk > ZX_SYS_PCM_MAX_SAMPLES) chunk = ZX_SYS_PCM_MAX_SAMPLES;
        int accepted = zx_pcm_write(samples + sent, chunk);
        if (accepted < 0) return -1;
        if (accepted == 0) {
            zx_yield();
            continue;
        }
        sent += (unsigned int)accepted;
    }
    return 0;
}

static void playwav_play_stc(const char *path) {
    static unsigned char stc_file[ZX_STC_MAX_FILE_SIZE];
    static zx_stc_player player;
    int size = zx_read_file(path, (char *)stc_file, sizeof(stc_file));
    if (size < 0) {
        message("PLAYWAV: cannot read STC module\n");
        return;
    }
    if (zx_stc_player_init(&player, stc_file, (uint32_t)size) < 0) {
        message("PLAYWAV: unsupported STC module\n");
        return;
    }
    zx_ay_mixer mixer;
    zx_ay_mixer_init(&mixer, PLAYWAV_STC_CLOCK, PLAYWAV_OUTPUT_RATE);
    int16_t samples[PLAYWAV_STC_FRAME_SAMPLES];
    int interrupted = 0;
    int error = 0;
    int looped = 0;
    message("PLAYWAV: STC output started; Ctrl+C stops\n");
    for (;;) {
        if (zx_check_break()) {
            interrupted = 1;
            break;
        }
        zx_stc_frame frame;
        if (zx_stc_player_frame(&player, &frame) < 0) {
            error = 1;
            break;
        }
        for (unsigned int i = 0; i < frame.count; ++i)
            zx_ay_mixer_write(&mixer, frame.writes[i].reg,
                              frame.writes[i].value);
        zx_ay_mixer_render(&mixer, samples, PLAYWAV_STC_FRAME_SAMPLES);
        if (playwav_send(samples, PLAYWAV_STC_FRAME_SAMPLES, &interrupted) < 0) {
            error = 1;
            break;
        }
        if (interrupted) break;
        if (player.looped) {
            looped = 1;
            break;
        }
    }
    if (error) {
        zx_pcm_stop();
        message("PLAYWAV: STC decode error\n");
        return;
    }
    if (interrupted) {
        zx_pcm_stop();
        message("PLAYWAV: playback stopped\n");
        return;
    }
    if (looped) {
        message("PLAYWAV: playback queued\n");
        while (zx_pcm_pending() > 0) {
            if (zx_check_break()) {
                zx_pcm_stop();
                message("PLAYWAV: playback stopped\n");
                return;
            }
            zx_yield();
        }
        zx_pcm_stop();
        message("PLAYWAV: STC playback complete\n");
    }
}

static void playwav_play_ogg(int fd) {
    ogg_stream ogg;
    if (ogg_decode_open(&ogg, fd) < 0) {
        message("PLAYWAV: unsupported OGG (Vorbis, 1-8 channels, "
                "8-192 kHz, same-format chained, seekable required)\n");
        return;
    }
    static int16_t raw[PLAYWAV_BLOCK_FRAMES * 8u];
    int16_t mono[PLAYWAV_OUTPUT_FRAMES];
    playwav_resampler resampler;
    playwav_resampler_init(&resampler, ogg.rate, ogg.frames);
    int interrupted = 0;
    int read_error = 0;
    int error = 0;
    message("PLAYWAV: OGG Vorbis output started; Ctrl+C stops\n");
    for (;;) {
        int got = ogg_decode_read(&ogg, raw, PLAYWAV_BLOCK_FRAMES);
        if (got < 0) {
            read_error = 1;
            break;
        }
        if (got == 0) break;
        unsigned int frames_in_block = 0;
        for (unsigned int i = 0; i < (unsigned int)got; ++i) {
            int32_t sample = 0;
            for (unsigned int channel = 0; channel < ogg.channels; ++channel)
                sample += raw[i * ogg.channels + channel];
            if (ogg.channels > 1) sample /= (int32_t)ogg.channels;
            playwav_resampler_push(&resampler, (int16_t)sample, mono,
                                   PLAYWAV_OUTPUT_FRAMES, &frames_in_block);
            if (resampler.overflow) break;
        }
        if (resampler.overflow) {
            message("PLAYWAV: resampler overflow\n");
            error = 1;
            break;
        }
        if (playwav_send(mono, frames_in_block, &interrupted) < 0) {
            message("PLAYWAV: PCM device unavailable\n");
            error = 1;
            break;
        }
        if (interrupted) break;
    }
    if (!error && !interrupted && !read_error) {
        unsigned int tail = playwav_resampler_flush(&resampler, mono,
                                                    PLAYWAV_OUTPUT_FRAMES);
        if (resampler.overflow) {
            message("PLAYWAV: resampler overflow\n");
            error = 1;
        } else if (playwav_send(mono, tail, &interrupted) < 0) {
            message("PLAYWAV: PCM device unavailable\n");
            error = 1;
        }
    }
    ogg_decode_close(&ogg);
    if (error) {
        zx_pcm_stop();
        return;
    }
    if (interrupted) {
        zx_pcm_stop();
        message("PLAYWAV: playback stopped\n");
        return;
    }
    if (read_error) {
        zx_pcm_stop();
        message("PLAYWAV: OGG decode error\n");
        return;
    }
    message("PLAYWAV: playback queued\n");
    while (zx_pcm_pending() > 0) {
        if (zx_check_break()) {
            zx_pcm_stop();
            message("PLAYWAV: playback stopped\n");
            return;
        }
        zx_yield();
    }
    zx_pcm_stop();
    message("PLAYWAV: playback complete\n");
}

void zx_main(void) {
    char path[PLAYWAV_PATH_MAX];
    int path_length = zx_get_argv_string(1, path, sizeof(path));
    if (path_length < 0) {
        message("PLAYWAV: cannot receive file path\n");
        zx_exit();
    }
    if (path_length == 0) {
        static const char default_path[] = "/MNT/VDISK/PCMTEST.WAV";
        unsigned int i = 0;
        while (default_path[i] && i + 1 < sizeof(path)) {
            path[i] = default_path[i];
            ++i;
        }
        path[i] = '\0';
    }
    if (path_has_stc_extension(path)) {
        playwav_play_stc(path);
        zx_exit();
    }
    int fd = zx_file_open(path, ZX_O_READ);
    if (fd < 0) {
        message("PLAYWAV: cannot open ");
        message(path);
        message("\n");
        zx_exit();
    }

    if (file_is_ogg(fd)) {
        playwav_play_ogg(fd);
        zx_file_close(fd);
        zx_exit();
    }

    unsigned int channels = 0, rate = 0, bits = 0, data_offset = 0;
    int float_samples = 0;
    uint32_t data_size = 0;
    if (parse_wav(fd, &channels, &rate, &bits, &float_samples,
                  &data_offset, &data_size) < 0 ||
        zx_file_seek(fd, data_offset, ZX_SEEK_SET) < 0) {
        message("PLAYWAV: unsupported WAV (PCM 8/16/24/32-bit or 32-bit float, 22.05/44.1/48 kHz required)\n");
        zx_file_close(fd);
        zx_exit();
    }

    unsigned char raw[PLAYWAV_BLOCK_FRAMES * 8u];
    int16_t mono[PLAYWAV_OUTPUT_FRAMES];
    uint32_t remaining = data_size;
    unsigned int sample_bytes = bits / 8u;
    unsigned int frame_bytes = channels * sample_bytes;
    uint64_t source_frames = (uint64_t)data_size / frame_bytes;
    int interrupted = 0;
    playwav_resampler resampler;
    playwav_resampler_init(&resampler, rate, source_frames);
    message("PLAYWAV: PCM output started; Ctrl+C stops\n");
    while (remaining >= frame_bytes) {
        unsigned int want = PLAYWAV_BLOCK_FRAMES * frame_bytes;
        if (want > remaining) want = remaining;
        if (read_exact(fd, raw, want) < 0) break;
        unsigned int bytes = want;
        unsigned int frames = bytes / frame_bytes;
        unsigned int frames_in_block = 0;
        for (unsigned int i = 0; i < frames; ++i) {
            int32_t left = sample16(raw + i * frame_bytes, bits, float_samples);
            if (channels == 2) {
                int32_t right = sample16(raw + i * frame_bytes + sample_bytes,
                                         bits, float_samples);
                left = (left + right) / 2;
            }
            playwav_resampler_push(&resampler, (int16_t)left, mono,
                                   PLAYWAV_OUTPUT_FRAMES, &frames_in_block);
            if (resampler.overflow) break;
        }
        if (resampler.overflow) {
            message("PLAYWAV: resampler overflow\n");
            zx_file_close(fd);
            zx_pcm_stop();
            zx_exit();
        }
        if (playwav_send(mono, frames_in_block, &interrupted) < 0) {
            message("PLAYWAV: PCM device unavailable\n");
            zx_file_close(fd);
            zx_pcm_stop();
            zx_exit();
        }
        if (interrupted) break;
        remaining -= bytes;
    }
    if (!interrupted && remaining == 0) {
        unsigned int tail = playwav_resampler_flush(&resampler, mono,
                                                    PLAYWAV_OUTPUT_FRAMES);
        if (resampler.overflow) {
            message("PLAYWAV: resampler overflow\n");
            zx_file_close(fd);
            zx_pcm_stop();
            zx_exit();
        }
        if (playwav_send(mono, tail, &interrupted) < 0) {
            message("PLAYWAV: PCM device unavailable\n");
            zx_file_close(fd);
            zx_pcm_stop();
            zx_exit();
        }
    }
    zx_file_close(fd);
    if (interrupted) {
        zx_pcm_stop();
        message("PLAYWAV: playback stopped\n");
    } else if (remaining != 0) {
        zx_pcm_stop();
        message("PLAYWAV: read error\n");
    } else {
        message("PLAYWAV: playback queued\n");
        while (zx_pcm_pending() > 0) {
            if (zx_check_break()) {
                zx_pcm_stop();
                message("PLAYWAV: playback stopped\n");
                zx_exit();
            }
            zx_yield();
        }
        zx_pcm_stop();
        message("PLAYWAV: playback complete\n");
    }
    zx_exit();
}
