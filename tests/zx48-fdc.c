#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "zx48_fdc.h"

#define IMAGE_MAX 300000u

static unsigned char image[IMAGE_MAX];
static unsigned int image_size;
static zx48_fdc fdc;

static int contains(const unsigned char *data, unsigned int length,
                    const char *needle) {
    unsigned int needle_length = (unsigned int)strlen(needle);
    if (needle_length > length) return 0;
    for (unsigned int i = 0; i + needle_length <= length; ++i) {
        unsigned int j = 0;
        while (j < needle_length && data[i + j] == (unsigned char)needle[j]) ++j;
        if (j == needle_length) return 1;
    }
    return 0;
}

static void send_command(const unsigned char *bytes, unsigned int length) {
    for (unsigned int i = 0; i < length; ++i)
        zx48_fdc_write_data(&fdc, bytes[i]);
}

static void read_data(unsigned char *buffer, unsigned int length) {
    for (unsigned int i = 0; i < length; ++i)
        buffer[i] = zx48_fdc_read_data(&fdc);
}

static void read_result(unsigned char result[7]) {
    read_data(result, 7);
}

static void specify(void) {
    const unsigned char command[3] = {0x03, 0xdf, 0x02};
    send_command(command, sizeof(command));
}

static void seek(unsigned int track) {
    const unsigned char command[3] = {0x0f, 0x00, (unsigned char)track};
    send_command(command, sizeof(command));
    const unsigned char sense = 0x08;
    send_command(&sense, 1);
    unsigned char result[2];
    read_data(result, 2);
    assert((result[0] & 0x20u) != 0);
    assert(result[1] == track);
}

static void read_sector(unsigned int track, unsigned int sector,
                        unsigned int sector_count, unsigned char *buffer) {
    unsigned char command[9] = {0x06, 0x00, (unsigned char)track, 0x00,
        (unsigned char)sector, 0x02, (unsigned char)(sector + sector_count - 1),
        0x1b, 0xff};
    send_command(command, sizeof(command));
    assert((zx48_fdc_status(&fdc) & 0x80u) != 0);
    read_data(buffer, sector_count * 512u);
    unsigned char result[7];
    read_result(result);
    assert((result[0] & 0xc0u) == 0);
    assert(result[3] == track);
    assert(result[4] == 0);
    assert(result[5] == sector + sector_count - 1);
    assert(result[6] == 2);
}

static void write_sectors(unsigned int track, unsigned int sector,
                          unsigned int sector_count,
                          const unsigned char *buffer, int write_protected) {
    unsigned char command[9] = {0x05, 0x00, (unsigned char)track, 0x00,
        (unsigned char)sector, 0x02,
        (unsigned char)(sector + sector_count - 1), 0x1b, 0xff};
    send_command(command, sizeof(command));
    unsigned int count = write_protected ? 1u : sector_count * 512u;
    for (unsigned int i = 0; i < count; ++i)
        zx48_fdc_write_data(&fdc, buffer[i]);
    unsigned char result[7];
    read_result(result);
    if (write_protected)
        assert((result[0] & 0x08u) != 0);
    else
        assert((result[0] & 0xc0u) == 0);
}

static void format_track(unsigned int track, unsigned int sector_count,
                         unsigned int n, unsigned char fill,
                         int write_protected) {
    const unsigned char command[6] = {0x0d, 0x00, (unsigned char)n,
        (unsigned char)sector_count, 0x1b, fill};
    send_command(command, sizeof(command));
    for (unsigned int sector = 1; sector <= sector_count; ++sector) {
        const unsigned char id[4] = {(unsigned char)track, 0x00,
            (unsigned char)sector, (unsigned char)n};
        send_command(id, sizeof(id));
    }
    unsigned char result[7];
    read_result(result);
    if (write_protected) {
        assert((result[0] & 0x40u) != 0);
        assert((result[1] & 0x02u) != 0);
    }
    else {
        assert((result[0] & 0xc0u) == 0);
    }
}

static void prepare(void) {
    zx48_fdc_init(&fdc, image, image_size, 0);
    assert(fdc.present);
    assert(fdc.tracks == 42 && fdc.sides == 1);
    specify();
    const unsigned char recalibrate[2] = {0x07, 0x00};
    send_command(recalibrate, sizeof(recalibrate));
    const unsigned char sense = 0x08;
    send_command(&sense, 1);
    unsigned char result[2];
    read_data(result, 2);
    assert((result[0] & 0x20u) != 0);
    assert(result[1] == 0);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *file = fopen(argv[1], "rb");
    assert(file);
    assert(!fseek(file, 0, SEEK_END));
    long length = ftell(file);
    assert(length > 0 && (unsigned long)length <= IMAGE_MAX);
    assert(!fseek(file, 0, SEEK_SET));
    image_size = (unsigned int)length;
    assert(fread(image, 1, image_size, file) == image_size);
    assert(!fclose(file));

    zx48_fdc_init(&fdc, image, image_size, 0);
    assert(fdc.present);
    const unsigned char empty_sense = 0x08;
    send_command(&empty_sense, 1);
    unsigned char no_interrupt;
    read_data(&no_interrupt, 1);
    assert(no_interrupt == 0x80);

    prepare();
    const unsigned char seek_one[3] = {0x0f, 0x00, 0x01};
    send_command(seek_one, sizeof(seek_one));
    const unsigned char sense = 0x08;
    send_command(&sense, 1);
    unsigned char status_result[2];
    read_data(status_result, 2);
    assert((status_result[0] & 0x20u) != 0);
    assert(status_result[1] == 1);

    const unsigned char read_id[2] = {0x0a, 0x00};
    send_command(read_id, sizeof(read_id));
    unsigned char id[7];
    read_result(id);
    assert(id[3] == 1 && id[4] == 0 && id[5] == 1 && id[6] == 2);

    unsigned char directory[512];
    read_sector(1, 1, 1, directory);
    /* +3DOS stores the 8.3 name and extension in separate space-padded
       fields; the friendly "NAME.EXT" spelling is reconstructed by 8.3
       directory readers. */
    assert(contains(directory, sizeof(directory), "ALOUETTE"));
    assert(contains(directory, sizeof(directory), "HELLO"));

    unsigned char directory_track[2048];
    read_sector(1, 1, 4, directory_track);
    assert(contains(directory_track, sizeof(directory_track), "HELLO"));

    unsigned char pattern[512];
    for (unsigned int i = 0; i < sizeof(pattern); ++i)
        pattern[i] = (unsigned char)(0xa5u ^ i);
    prepare();
    seek(20);
    write_sectors(20, 9, 1, pattern, 0);
    assert(zx48_fdc_dirty(&fdc));

    prepare();
    seek(20);
    unsigned char readback[512];
    read_sector(20, 9, 1, readback);
    assert(!memcmp(pattern, readback, sizeof(pattern)));

    unsigned char pair[1024];
    for (unsigned int i = 0; i < sizeof(pair); ++i)
        pair[i] = (unsigned char)(0x5au ^ (i * 3u));
    prepare();
    seek(20);
    write_sectors(20, 8, 2, pair, 0);
    prepare();
    seek(20);
    unsigned char pair_readback[1024];
    read_sector(20, 8, 2, pair_readback);
    assert(!memcmp(pair, pair_readback, sizeof(pair)));

    unsigned char formatted[9 * 512];
    prepare();
    seek(20);
    format_track(20, 9, 2, 0xaa, 0);
    prepare();
    seek(20);
    read_sector(20, 1, 9, formatted);
    for (unsigned int i = 0; i < sizeof(formatted); ++i)
        assert(formatted[i] == 0xaa);

    zx48_fdc_init(&fdc, image, image_size, 1);
    assert(fdc.present);
    specify();
    seek(20);
    write_sectors(20, 9, 1, pattern, 1);
    format_track(20, 9, 2, 0xaa, 1);

    puts("ZX48 FDC: uPD765 reset, read/write, multi-sector, format, seek and DSK parsing passed");
    return 0;
}
