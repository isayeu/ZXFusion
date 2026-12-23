#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "stc_player.h"

#define EXPECTED_FRAMES 100u
#define EXPECTED_WRITES 14u
#define EXPECTED_HASH 0x96eabb2e87215f21ULL

static uint8_t data[ZX_STC_MAX_FILE_SIZE];
static zx_stc_player player;

int main(void) {
    FILE *file = fopen("vdisk/STCDEMO.STC", "rb");
    if (file == 0) {
        fprintf(stderr, "cannot open vdisk/STCDEMO.STC\n");
        return 1;
    }
    size_t size = fread(data, 1, sizeof(data), file);
    int extra = fgetc(file);
    fclose(file);
    if (size == 0 || extra != EOF) {
        fprintf(stderr, "unexpected STC fixture size\n");
        return 1;
    }
    if (zx_stc_player_init(&player, data, (uint32_t)size) < 0) {
        fprintf(stderr, "initialization failed\n");
        return 1;
    }
    if (player.tempo != 100u || player.position_count != 1u) {
        fprintf(stderr, "unexpected header: tempo=%u positions=%u\n",
                (unsigned)player.tempo, (unsigned)player.position_count);
        return 1;
    }
    unsigned int samples = 0, ornaments = 0, patterns = 0;
    for (unsigned int i = 0; i < 16u; ++i) {
        samples += player.sample_present[i] != 0u;
        ornaments += player.ornament_present[i] != 0u;
    }
    for (unsigned int i = 0; i < ZX_STC_MAX_PATTERNS; ++i)
        patterns += player.pattern_present[i] != 0u;
    if (samples != 1u || ornaments != 1u || patterns != 1u) {
        fprintf(stderr, "unexpected parsed counts: samples=%u ornaments=%u "
                "patterns=%u\n", samples, ornaments, patterns);
        return 1;
    }

    uint64_t hash = 14695981039346656037ULL;
    uint64_t frames = 0, writes = 0;
    for (;;) {
        zx_stc_frame frame;
        if (zx_stc_player_frame(&player, &frame) < 0) {
            fprintf(stderr, "playback failed at frame %llu\n",
                    (unsigned long long)frames);
            return 1;
        }
        ++frames;
        hash ^= frame.count;
        hash *= 1099511628211ULL;
        for (unsigned int i = 0; i < frame.count; ++i) {
            hash ^= frame.writes[i].reg;
            hash *= 1099511628211ULL;
            hash ^= frame.writes[i].value;
            hash *= 1099511628211ULL;
        }
        writes += frame.count;
        if (player.looped) break;
    }
    if (frames != EXPECTED_FRAMES || writes != EXPECTED_WRITES ||
        hash != EXPECTED_HASH) {
        fprintf(stderr, "event stream mismatch: frames=%llu writes=%llu "
                "hash=0x%016llx\n",
                (unsigned long long)frames, (unsigned long long)writes,
                (unsigned long long)hash);
        return 1;
    }
    if (zx_stc_player_init(&player, data, 0) >= 0 ||
        zx_stc_player_init(&player, data, 27) >= 0) {
        fprintf(stderr, "malformed input was accepted\n");
        return 1;
    }
    printf("STC player: %llu frames, %llu register writes, hash %016llx\n",
           (unsigned long long)frames, (unsigned long long)writes,
           (unsigned long long)hash);
    return 0;
}
