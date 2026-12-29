#ifndef ZX48_FP_H
#define ZX48_FP_H

#include <stdint.h>

typedef struct {
    uint8_t bytes[5];
} zx48_fp;

enum {
    ZX48_FP_OK = 0,
    ZX48_FP_OVERFLOW = 1,
    ZX48_FP_DIVIDE_BY_ZERO = 2
};

void zx48_fp_from_bytes(zx48_fp *value, const uint8_t bytes[5]);
void zx48_fp_to_bytes(const zx48_fp *value, uint8_t bytes[5]);
/* Apply the ROM RE-STACK operation: expand a short integer to full FP. */
int zx48_fp_restack(const zx48_fp *source, zx48_fp *result);
void zx48_fp_negate(zx48_fp *value);
int zx48_fp_add(const zx48_fp *left, const zx48_fp *right, zx48_fp *result);
int zx48_fp_sub(const zx48_fp *left, const zx48_fp *right, zx48_fp *result);
int zx48_fp_mul(const zx48_fp *left, const zx48_fp *right, zx48_fp *result);
int zx48_fp_div(const zx48_fp *left, const zx48_fp *right, zx48_fp *result);

#endif
