/* The vendored uPD765 header contains its implementation in this translation
 * unit. +3 hardware does not provide DMA or interrupt-driven transfers, which
 * are the parts the header deliberately omits. */
#define CHIPS_IMPL
#define CHIPS_ASSERT(condition) ((void)(condition))
#include "zx48_fdc.h"

#define ZX48_DSK_HEADER_SIZE 0x100u
#define ZX48_DSK_TRACK_INFO_SIZE 0x100u
#define ZX48_DSK_MAX_TRACKS 0xccu

static int signature_at(const unsigned char *image, unsigned int size,
                        unsigned int offset, const char *signature,
                        unsigned int length) {
    if (offset > size || size - offset < length) return 0;
    for (unsigned int i = 0; i < length; ++i)
        if (image[offset + i] != (unsigned char)signature[i]) return 0;
    return 1;
}

static unsigned int track_size_at(const zx48_fdc *fdc, unsigned int index) {
    if (fdc->extended)
        return (unsigned int)fdc->image[0x34u + index] * 256u;
    return fdc->track_size;
}

static int dsk_geometry(zx48_fdc *fdc) {
    if (!fdc->image || fdc->image_size < ZX48_DSK_HEADER_SIZE) return 0;
    const unsigned char *header = fdc->image;
    if (signature_at(header, fdc->image_size, 0, "MV - CPC", 8))
        fdc->extended = 0;
    else if (signature_at(header, fdc->image_size, 0, "EXTENDED", 8))
        fdc->extended = 1;
    else
        return 0;

    fdc->tracks = header[0x30];
    fdc->sides = header[0x31];
    if (!fdc->tracks || !fdc->sides) return 0;
    if ((unsigned int)fdc->tracks * fdc->sides > ZX48_DSK_MAX_TRACKS) return 0;
    fdc->track_count = (unsigned int)fdc->tracks * fdc->sides;
    fdc->track_size = 0;
    if (!fdc->extended) {
        fdc->track_size = (unsigned int)header[0x32] |
                          ((unsigned int)header[0x33] << 8);
        if (fdc->track_size < ZX48_DSK_TRACK_INFO_SIZE) return 0;
    }

    unsigned int offset = ZX48_DSK_HEADER_SIZE;
    for (unsigned int index = 0; index < fdc->track_count; ++index) {
        unsigned int size = track_size_at(fdc, index);
        if (!size) {
            if (!fdc->extended) return 0;
            continue;
        }
        if (size < ZX48_DSK_TRACK_INFO_SIZE ||
            offset > fdc->image_size || size > fdc->image_size - offset)
            return 0;
        if (!signature_at(fdc->image, fdc->image_size, offset, "Track-Info", 10))
            return 0;
        offset += size;
    }
    return 1;
}

static int dsk_track(const zx48_fdc *fdc, unsigned int track, unsigned int side,
                     const unsigned char **block, unsigned int *block_size) {
    if (!fdc->present || side >= fdc->sides || track >= fdc->tracks) return 0;
    unsigned int index = track * fdc->sides + side;
    if (index >= fdc->track_count) return 0;
    unsigned int offset = ZX48_DSK_HEADER_SIZE;
    for (unsigned int i = 0; i <= index; ++i) {
        unsigned int size = track_size_at(fdc, i);
        if (i == index) {
            if (!size || offset > fdc->image_size ||
                size > fdc->image_size - offset) return 0;
            *block = fdc->image + offset;
            *block_size = size;
            return 1;
        }
        offset += size;
        if (offset > fdc->image_size) return 0;
    }
    return 0;
}

static int dsk_sector_data(const unsigned char *block, unsigned int block_size,
                           unsigned int index, unsigned int *offset,
                           unsigned int *length) {
    unsigned int data = ZX48_DSK_TRACK_INFO_SIZE;
    for (unsigned int i = 0; i <= index; ++i) {
        const unsigned char *descriptor = block + 0x18u + i * 8u;
        unsigned int n = descriptor[3];
        if (n > 7u) return 0;
        unsigned int length_here = (unsigned int)descriptor[6] |
                                   ((unsigned int)descriptor[7] << 8);
        if (!length_here) length_here = 128u << n;
        if (!length_here || data > block_size ||
            length_here > block_size - data) return 0;
        if (i == index) {
            *offset = data;
            *length = length_here;
            return 1;
        }
        data += length_here;
    }
    return 0;
}

static int dsk_seek_sector(zx48_fdc *fdc, unsigned int side,
                           upd765_sectorinfo_t *info) {
    const unsigned char *block;
    unsigned int block_size;
    if (!dsk_track(fdc, (unsigned int)fdc->current_track, side,
                   &block, &block_size)) return 0;
    unsigned int count = block[0x15];
    if (!count || 0x18u + count * 8u > ZX48_DSK_TRACK_INFO_SIZE) return 0;
    for (unsigned int i = 0; i < count; ++i) {
        const unsigned char *descriptor = block + 0x18u + i * 8u;
        if (descriptor[0] != info->c || descriptor[1] != info->h ||
            descriptor[2] != info->r) continue;
        unsigned int offset, length;
        if (!dsk_sector_data(block, block_size, i, &offset, &length))
            return 0;
        info->c = descriptor[0];
        info->h = descriptor[1];
        info->r = descriptor[2];
        info->n = descriptor[3];
        info->st1 = 0;
        info->st2 = 0;
        fdc->sector = (unsigned char *)(block + offset);
        fdc->sector_length = length;
        fdc->sector_index = 0;
        return 1;
    }
    return 0;
}

static int dsk_first_sector(zx48_fdc *fdc, unsigned int side,
                            upd765_sectorinfo_t *info) {
    const unsigned char *block;
    unsigned int block_size;
    if (!dsk_track(fdc, (unsigned int)fdc->current_track, side,
                   &block, &block_size)) return 0;
    unsigned int count = block[0x15];
    if (!count || 0x18u + count * 8u > ZX48_DSK_TRACK_INFO_SIZE) return 0;
    const unsigned char *descriptor = block + 0x18u;
    unsigned int offset, length;
    if (!dsk_sector_data(block, block_size, 0, &offset, &length))
        return 0;
    (void)offset;
    (void)length;
    info->c = descriptor[0];
    info->h = descriptor[1];
    info->r = descriptor[2];
    info->n = descriptor[3];
    info->st1 = 0;
    info->st2 = 0;
    return 1;
}

static int dsk_find_sector_index(const unsigned char *block,
                                 unsigned int sector_count, unsigned int c,
                                 unsigned int h, unsigned int r,
                                 unsigned int n, unsigned int *index) {
    for (unsigned int i = 0; i < sector_count; ++i) {
        const unsigned char *descriptor = block + 0x18u + i * 8u;
        if (descriptor[0] == c && descriptor[1] == h &&
            descriptor[2] == r && descriptor[3] == n) {
            *index = i;
            return 1;
        }
    }
    return 0;
}

static int fdc_format_track(int drive, int side, const uint8_t *ids,
                            int count, int n, int fill, void *user_data) {
    zx48_fdc *fdc = (zx48_fdc *)user_data;
    (void)drive;
    if (!fdc->present) return UPD765_RESULT_NOT_READY;
    if (fdc->write_protected) return UPD765_RESULT_WRITE_PROTECTED;
    if (side < 0 || (unsigned int)side >= fdc->sides ||
        count <= 0 || count > UPD765_FORMAT_MAX_SECTORS ||
        n < 0 || n > 7) return UPD765_RESULT_NOT_FOUND;

    const unsigned char *block;
    unsigned int block_size;
    if (!dsk_track(fdc, (unsigned int)fdc->current_track,
                   (unsigned int)side, &block, &block_size))
        return UPD765_RESULT_NOT_FOUND;
    unsigned int sector_count = block[0x15];
    if (!sector_count || sector_count > UPD765_FORMAT_MAX_SECTORS ||
        (unsigned int)count != sector_count)
        return UPD765_RESULT_NOT_FOUND;

    unsigned char seen[UPD765_FORMAT_MAX_SECTORS];
    unsigned int indices[UPD765_FORMAT_MAX_SECTORS];
    unsigned int offsets[UPD765_FORMAT_MAX_SECTORS];
    unsigned int lengths[UPD765_FORMAT_MAX_SECTORS];
    for (unsigned int i = 0; i < UPD765_FORMAT_MAX_SECTORS; ++i) seen[i] = 0;
    for (int i = 0; i < count; ++i) {
        const uint8_t *id = &ids[i * 4];
        if (id[3] != (unsigned int)n) return UPD765_RESULT_NOT_FOUND;
        unsigned int index;
        if (!dsk_find_sector_index(block, sector_count, id[0], id[1],
                                   id[2], id[3], &index))
            return UPD765_RESULT_NOT_FOUND;
        if (seen[index]) return UPD765_RESULT_NOT_FOUND;
        seen[index] = 1;
        if (!dsk_sector_data(block, block_size, index, &offsets[i],
                             &lengths[i]))
            return UPD765_RESULT_NOT_FOUND;
        indices[i] = index;
    }
    unsigned char *mutable_block = (unsigned char *)block;
    for (int i = 0; i < count; ++i) {
        unsigned char *data = mutable_block + offsets[i];
        for (unsigned int byte = 0; byte < lengths[i]; ++byte)
            data[byte] = (unsigned char)fill;
        mutable_block[0x18u + indices[i] * 8u + 4u] = 0;
        mutable_block[0x18u + indices[i] * 8u + 5u] = 0;
    }
    fdc->current_side = side;
    fdc->sector = 0;
    fdc->sector_length = 0;
    fdc->sector_index = 0;
    fdc->dirty = 1;
    return UPD765_RESULT_SUCCESS;
}

static int fdc_seek_track(int drive, int track, void *user_data) {
    zx48_fdc *fdc = (zx48_fdc *)user_data;
    (void)drive;
    if (!fdc->present) return UPD765_RESULT_NOT_READY;
    if (track < 0 || (unsigned int)track >= fdc->tracks) return UPD765_RESULT_NOT_FOUND;
    const unsigned char *block;
    unsigned int block_size;
    if (!dsk_track(fdc, (unsigned int)track, 0, &block, &block_size))
        return UPD765_RESULT_NOT_FOUND;
    fdc->current_track = track;
    return UPD765_RESULT_SUCCESS;
}

static int fdc_seek_sector(int drive, int side, upd765_sectorinfo_t *info,
                           void *user_data) {
    zx48_fdc *fdc = (zx48_fdc *)user_data;
    (void)drive;
    if (!fdc->present) return UPD765_RESULT_NOT_READY;
    if (side < 0 || (unsigned int)side >= fdc->sides) return UPD765_RESULT_NOT_FOUND;
    fdc->current_side = side;
    if (!dsk_seek_sector(fdc, (unsigned int)side, info))
        return UPD765_RESULT_NOT_FOUND;
    return UPD765_RESULT_SUCCESS;
}

static int fdc_read_byte(int drive, int side, void *user_data, uint8_t *out) {
    zx48_fdc *fdc = (zx48_fdc *)user_data;
    (void)drive;
    (void)side;
    if (!fdc->sector || fdc->sector_index >= fdc->sector_length)
        return UPD765_RESULT_NOT_FOUND;
    *out = fdc->sector[fdc->sector_index++];
    return fdc->sector_index >= fdc->sector_length ?
        UPD765_RESULT_END_OF_SECTOR : UPD765_RESULT_SUCCESS;
}

static int fdc_write_byte(int drive, int side, void *user_data, uint8_t value) {
    zx48_fdc *fdc = (zx48_fdc *)user_data;
    (void)drive;
    (void)side;
    if (!fdc->sector || fdc->sector_index >= fdc->sector_length)
        return UPD765_RESULT_NOT_FOUND;
    if (fdc->write_protected) return UPD765_RESULT_NOT_READY;
    fdc->sector[fdc->sector_index++] = value;
    fdc->dirty = 1;
    return fdc->sector_index >= fdc->sector_length ?
        UPD765_RESULT_END_OF_SECTOR : UPD765_RESULT_SUCCESS;
}

static int fdc_track_info(int drive, int side, void *user_data,
                          upd765_sectorinfo_t *info) {
    zx48_fdc *fdc = (zx48_fdc *)user_data;
    (void)drive;
    if (!fdc->present) return UPD765_RESULT_NOT_READY;
    if (side < 0 || (unsigned int)side >= fdc->sides) return UPD765_RESULT_NOT_FOUND;
    fdc->current_side = side;
    if (!dsk_first_sector(fdc, (unsigned int)side, info))
        return UPD765_RESULT_NOT_FOUND;
    info->physical_track = fdc->current_track;
    return UPD765_RESULT_SUCCESS;
}

static void fdc_drive_info(int drive, void *user_data,
                           upd765_driveinfo_t *info) {
    zx48_fdc *fdc = (zx48_fdc *)user_data;
    (void)drive;
    info->physical_track = fdc->current_track;
    info->sides = (int)fdc->sides;
    info->head = fdc->current_side;
    info->ready = fdc->present != 0;
    info->write_protected = fdc->write_protected != 0;
    info->fault = false;
}

void zx48_fdc_init(zx48_fdc *fdc, unsigned char *image, unsigned int size,
                   int write_protected) {
    fdc->controller = 1;
    fdc->image = image;
    fdc->image_size = size;
    fdc->tracks = 0;
    fdc->sides = 0;
    fdc->track_count = 0;
    fdc->track_size = 0;
    fdc->extended = 0;
    fdc->present = dsk_geometry(fdc);
    fdc->write_protected = write_protected;
    fdc->dirty = 0;
    fdc->current_track = 0;
    fdc->current_side = 0;
    fdc->sector = 0;
    fdc->sector_length = 0;
    fdc->sector_index = 0;

    upd765_desc_t description;
    description.seektrack_cb = fdc_seek_track;
    description.seeksector_cb = fdc_seek_sector;
    description.read_cb = fdc_read_byte;
    description.write_cb = fdc_write_byte;
    description.trackinfo_cb = fdc_track_info;
    description.driveinfo_cb = fdc_drive_info;
    description.format_cb = fdc_format_track;
    description.user_data = fdc;
    upd765_init(&fdc->upd, &description);
}

unsigned char zx48_fdc_status(zx48_fdc *fdc) {
    uint64_t pins = UPD765_CS | UPD765_RD;
    pins = upd765_iorq(&fdc->upd, pins);
    return UPD765_GET_DATA(pins);
}

unsigned char zx48_fdc_read_data(zx48_fdc *fdc) {
    uint64_t pins = UPD765_CS | UPD765_RD | UPD765_A0;
    pins = upd765_iorq(&fdc->upd, pins);
    return UPD765_GET_DATA(pins);
}

void zx48_fdc_write_data(zx48_fdc *fdc, unsigned char value) {
    uint64_t pins = UPD765_CS | UPD765_WR | UPD765_A0;
    UPD765_SET_DATA(pins, value);
    (void)upd765_iorq(&fdc->upd, pins);
}

int zx48_fdc_dirty(const zx48_fdc *fdc) {
    return fdc->dirty;
}
