#ifndef ZX48_FDC_H
#define ZX48_FDC_H
#include "upd765.h"

/* One +3 single-sided floppy image behind a uPD765A controller. The DSK
 * container remains in caller-owned memory so writes can be committed by the
 * runtime when the guest exits. */
typedef struct {
    upd765_t upd;
    unsigned char *image;
    unsigned int image_size;
    unsigned int tracks;
    unsigned int sides;
    unsigned int track_count;
    unsigned int track_size;
    int controller;
    int present;
    int extended;
    int write_protected;
    int dirty;
    int current_track;
    int current_side;
    unsigned char *sector;
    unsigned int sector_length;
    unsigned int sector_index;
} zx48_fdc;

void zx48_fdc_init(zx48_fdc *fdc, unsigned char *image, unsigned int size,
                   int write_protected);
unsigned char zx48_fdc_status(zx48_fdc *fdc);
unsigned char zx48_fdc_read_data(zx48_fdc *fdc);
void zx48_fdc_write_data(zx48_fdc *fdc, unsigned char value);
int zx48_fdc_dirty(const zx48_fdc *fdc);
#endif
