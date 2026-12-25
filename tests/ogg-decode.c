#include <stdio.h>
#include <stdint.h>
#include "ivorbisfile.h"

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s FILE\n", argv[0]);
        return 2;
    }
    OggVorbis_File file;
    FILE *input = fopen(argv[1], "rb");
    if (!input || ov_open(input, &file, 0, 0) != 0) {
        fprintf(stderr, "ov_open failed\n");
        if (input) fclose(input);
        return 2;
    }
    vorbis_info *info = ov_info(&file, -1);
    if (!info) {
        ov_clear(&file);
        return 2;
    }
    if (ov_pcm_seek(&file, 0) != 0) {
        fprintf(stderr, "ov_pcm_seek failed\n");
        ov_clear(&file);
        return 2;
    }
    fprintf(stderr, "%u %ld %lld\n", (unsigned)info->channels, info->rate,
            (long long)ov_pcm_total(&file, -1));
    int16_t buffer[4096];
    for (;;) {
        int bitstream = 0;
        long bytes = ov_read(&file, (char *)buffer, (int)sizeof(buffer),
                             &bitstream);
        if (bytes == 0) break;
        if (bytes < 0) {
            fprintf(stderr, "ov_read error %ld\n", bytes);
            ov_clear(&file);
            return 3;
        }
        if (fwrite(buffer, 1, (size_t)bytes, stdout) != (size_t)bytes) {
            ov_clear(&file);
            return 4;
        }
    }
    ov_clear(&file);
    return 0;
}
