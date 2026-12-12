#include "x25519.h"

typedef unsigned long long u64;
typedef unsigned __int128 u128;

#define FE_MASK 2251799813685247ULL

typedef struct {
    u64 limb[5];
} fe25519;

static u64 load64_le(const unsigned char *input)
{
    u64 value = 0;
    unsigned int i;
    for (i = 0; i < 8; ++i)
        value |= (u64)input[i] << (i * 8);
    return value;
}

static void fe_carry(fe25519 *value)
{
    u64 carry;
    carry = value->limb[0] >> 51; value->limb[0] &= FE_MASK; value->limb[1] += carry;
    carry = value->limb[1] >> 51; value->limb[1] &= FE_MASK; value->limb[2] += carry;
    carry = value->limb[2] >> 51; value->limb[2] &= FE_MASK; value->limb[3] += carry;
    carry = value->limb[3] >> 51; value->limb[3] &= FE_MASK; value->limb[4] += carry;
    carry = value->limb[4] >> 51; value->limb[4] &= FE_MASK; value->limb[0] += carry * 19;
    carry = value->limb[0] >> 51; value->limb[0] &= FE_MASK; value->limb[1] += carry;
}

static void fe_add(fe25519 *output, const fe25519 *left, const fe25519 *right)
{
    unsigned int i;
    for (i = 0; i < 5; ++i) output->limb[i] = left->limb[i] + right->limb[i];
    fe_carry(output);
}

static void fe_sub(fe25519 *output, const fe25519 *left, const fe25519 *right)
{
    output->limb[0] = left->limb[0] + 4503599627370458ULL - right->limb[0];
    output->limb[1] = left->limb[1] + 4503599627370494ULL - right->limb[1];
    output->limb[2] = left->limb[2] + 4503599627370494ULL - right->limb[2];
    output->limb[3] = left->limb[3] + 4503599627370494ULL - right->limb[3];
    output->limb[4] = left->limb[4] + 4503599627370494ULL - right->limb[4];
    fe_carry(output);
}

static void fe_mul(fe25519 *output, const fe25519 *left, const fe25519 *right)
{
    u128 t[5];
    u64 carry;
    t[0] = (u128)left->limb[0] * right->limb[0] +
           19 * ((u128)left->limb[1] * right->limb[4] +
                 (u128)left->limb[2] * right->limb[3] +
                 (u128)left->limb[3] * right->limb[2] +
                 (u128)left->limb[4] * right->limb[1]);
    t[1] = (u128)left->limb[0] * right->limb[1] +
           (u128)left->limb[1] * right->limb[0] +
           19 * ((u128)left->limb[2] * right->limb[4] +
                 (u128)left->limb[3] * right->limb[3] +
                 (u128)left->limb[4] * right->limb[2]);
    t[2] = (u128)left->limb[0] * right->limb[2] +
           (u128)left->limb[1] * right->limb[1] +
           (u128)left->limb[2] * right->limb[0] +
           19 * ((u128)left->limb[3] * right->limb[4] +
                 (u128)left->limb[4] * right->limb[3]);
    t[3] = (u128)left->limb[0] * right->limb[3] +
           (u128)left->limb[1] * right->limb[2] +
           (u128)left->limb[2] * right->limb[1] +
           (u128)left->limb[3] * right->limb[0] +
           19 * (u128)left->limb[4] * right->limb[4];
    t[4] = (u128)left->limb[0] * right->limb[4] +
           (u128)left->limb[1] * right->limb[3] +
           (u128)left->limb[2] * right->limb[2] +
           (u128)left->limb[3] * right->limb[1] +
           (u128)left->limb[4] * right->limb[0];

    carry = (u64)(t[0] >> 51); t[1] += carry; t[0] &= FE_MASK;
    carry = (u64)(t[1] >> 51); t[2] += carry; t[1] &= FE_MASK;
    carry = (u64)(t[2] >> 51); t[3] += carry; t[2] &= FE_MASK;
    carry = (u64)(t[3] >> 51); t[4] += carry; t[3] &= FE_MASK;
    carry = (u64)(t[4] >> 51); t[0] += (u128)carry * 19; t[4] &= FE_MASK;
    carry = (u64)(t[0] >> 51); t[1] += carry; t[0] &= FE_MASK;
    output->limb[0] = (u64)t[0]; output->limb[1] = (u64)t[1];
    output->limb[2] = (u64)t[2]; output->limb[3] = (u64)t[3];
    output->limb[4] = (u64)t[4];
}

static void fe_square(fe25519 *output, const fe25519 *value)
{
    fe_mul(output, value, value);
}

static void fe_cswap(fe25519 *left, fe25519 *right, unsigned int swap)
{
    u64 mask = (u64)0 - (u64)swap;
    unsigned int i;
    for (i = 0; i < 5; ++i) {
        u64 difference = mask & (left->limb[i] ^ right->limb[i]);
        left->limb[i] ^= difference;
        right->limb[i] ^= difference;
    }
}

static void fe_frombytes(fe25519 *output, const unsigned char input[32])
{
    unsigned char encoded[32];
    unsigned int i;
    for (i = 0; i < 32; ++i) encoded[i] = input[i];
    encoded[31] &= 0x7f;
    output->limb[0] = load64_le(encoded) & FE_MASK;
    output->limb[1] = (load64_le(encoded + 6) >> 3) & FE_MASK;
    output->limb[2] = (load64_le(encoded + 12) >> 6) & FE_MASK;
    output->limb[3] = (load64_le(encoded + 19) >> 1) & FE_MASK;
    output->limb[4] = (load64_le(encoded + 24) >> 12) & FE_MASK;
}

static void fe_tobytes(unsigned char output[32], const fe25519 *input)
{
    fe25519 value = *input;
    u64 quotient, carry;
    unsigned int i;
    fe_carry(&value);
    quotient = (value.limb[0] + 19) >> 51;
    quotient = (value.limb[1] + quotient) >> 51;
    quotient = (value.limb[2] + quotient) >> 51;
    quotient = (value.limb[3] + quotient) >> 51;
    quotient = (value.limb[4] + quotient) >> 51;
    value.limb[0] += quotient * 19;
    carry = value.limb[0] >> 51; value.limb[0] &= FE_MASK; value.limb[1] += carry;
    carry = value.limb[1] >> 51; value.limb[1] &= FE_MASK; value.limb[2] += carry;
    carry = value.limb[2] >> 51; value.limb[2] &= FE_MASK; value.limb[3] += carry;
    carry = value.limb[3] >> 51; value.limb[3] &= FE_MASK; value.limb[4] += carry;
    value.limb[4] &= FE_MASK;
    for (i = 0; i < 32; ++i) {
        unsigned int bit = i * 8;
        unsigned int limb = bit / 51;
        unsigned int offset = bit % 51;
        u64 byte = value.limb[limb] >> offset;
        if (offset > 43 && limb < 4) byte |= value.limb[limb + 1] << (51 - offset);
        output[i] = (unsigned char)byte;
    }
    output[31] &= 0x7f;
}

static void fe_invert(fe25519 *output, const fe25519 *input)
{
    static const unsigned char exponent[32] = {
        0xeb, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
        0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f
    };
    fe25519 result = {{1, 0, 0, 0, 0}};
    int bit;
    for (bit = 254; bit >= 0; --bit) {
        fe_square(&result, &result);
        if ((exponent[(unsigned int)bit >> 3] >> ((unsigned int)bit & 7)) & 1u)
            fe_mul(&result, &result, input);
    }
    *output = result;
}

static int all_zero(const unsigned char value[32])
{
    unsigned int accumulated = 0;
    unsigned int i;
    for (i = 0; i < 32; ++i) accumulated |= value[i];
    return accumulated == 0;
}

int zx_x25519(unsigned char output[32], const unsigned char scalar[32],
              const unsigned char point[32])
{
    unsigned char clamped[32];
    fe25519 x1, x2 = {{1, 0, 0, 0, 0}}, z2 = {{0, 0, 0, 0, 0}};
    fe25519 x3, z3 = {{1, 0, 0, 0, 0}}, a, aa, b, bb, e, c, d, da, cb;
    fe25519 temporary, inverse;
    unsigned int swap = 0, bit;
    int position;

    if (!output || !scalar || !point) return -1;
    for (bit = 0; bit < 32; ++bit) clamped[bit] = scalar[bit];
    clamped[0] &= 248;
    clamped[31] &= 127;
    clamped[31] |= 64;
    fe_frombytes(&x1, point);
    x3 = x1;

    for (position = 254; position >= 0; --position) {
        unsigned int scalar_bit = (clamped[(unsigned int)position >> 3] >>
                                   ((unsigned int)position & 7)) & 1u;
        swap ^= scalar_bit;
        fe_cswap(&x2, &x3, swap);
        fe_cswap(&z2, &z3, swap);
        swap = scalar_bit;

        fe_add(&a, &x2, &z2);
        fe_square(&aa, &a);
        fe_sub(&b, &x2, &z2);
        fe_square(&bb, &b);
        fe_sub(&e, &aa, &bb);
        fe_add(&c, &x3, &z3);
        fe_sub(&d, &x3, &z3);
        fe_mul(&da, &d, &a);
        fe_mul(&cb, &c, &b);
        fe_add(&temporary, &da, &cb);
        fe_square(&x3, &temporary);
        fe_sub(&temporary, &da, &cb);
        fe_square(&temporary, &temporary);
        fe_mul(&z3, &x1, &temporary);
        fe_mul(&x2, &aa, &bb);
        temporary.limb[0] = 121665;
        temporary.limb[1] = temporary.limb[2] = 0;
        temporary.limb[3] = temporary.limb[4] = 0;
        fe_mul(&temporary, &e, &temporary);
        fe_add(&temporary, &aa, &temporary);
        fe_mul(&z2, &e, &temporary);
    }
    fe_cswap(&x2, &x3, swap);
    fe_cswap(&z2, &z3, swap);
    fe_invert(&inverse, &z2);
    fe_mul(&x2, &x2, &inverse);
    fe_tobytes(output, &x2);
    for (bit = 0; bit < 32; ++bit) clamped[bit] = 0;
    return all_zero(output) ? -1 : 0;
}
