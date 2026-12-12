/*
 * Ed25519 arithmetic follows the equations in RFC 8032 section 5.1.
 * Field elements use radix 2^16; secret scalar multiplication uses a
 * fixed 256-round ladder with conditional swaps.
 */
#include "ed25519.h"
#include "sha512.h"

typedef long long i64;
typedef unsigned long long u64;
typedef i64 fe[16];

static const fe field_zero = {0};
static const fe curve_d2 = {
    0xf159,0x26b2,0x9b94,0xebd6,0xb156,0x8283,0x149a,0x00e0,
    0xd130,0xeef3,0x80f2,0x198e,0xfce7,0x56df,0xd9dc,0x2406
};
static const fe base_x = {
    0xd51a,0x8f25,0x2d60,0xc956,0xa7b2,0x9525,0xc760,0x692c,
    0xdc5c,0xfdd6,0xe231,0xc0a4,0x53fe,0xcd6e,0x36d3,0x2169
};
static const fe base_y = {
    0x6658,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,
    0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666,0x6666
};
static const fe curve_d = {
    0x78a3,0x1359,0x4dca,0x75eb,0xd8ab,0x4141,0x0a4d,0x0070,
    0xe898,0x7779,0x4079,0x8cc7,0xfe73,0x2b6f,0x6cee,0x5203
};
static const fe sqrt_minus_one = {
    0xa0b0,0x4a0e,0x1b27,0xc4ee,0xe478,0xad2f,0x1806,0x2f43,
    0xd7a7,0x3dfb,0x0099,0x2b4d,0xdf0b,0x4fc1,0x2480,0x2b83
};

typedef struct { fe x, y, z, t; } ed_point;
static void wipe(void *memory, unsigned long length);

static void fe_carry(fe value)
{
    for (unsigned int i = 0; i < 16; ++i) {
        i64 carry;
        value[i] += (i64)1 << 16;
        carry = value[i] >> 16;
        value[(i + 1) & 15] += carry - 1 + (i == 15 ? 37 * (carry - 1) : 0);
        value[i] -= carry << 16;
    }
}

static void fe_select(fe left, fe right, unsigned int choose_right)
{
    i64 mask = (i64)0 - (i64)choose_right;
    for (unsigned int i = 0; i < 16; ++i) {
        i64 swap = mask & (left[i] ^ right[i]);
        left[i] ^= swap;
        right[i] ^= swap;
    }
}

static void fe_pack(unsigned char output[32], const fe input)
{
    fe t, reduced;
    for (unsigned int i = 0; i < 16; ++i) t[i] = input[i];
    fe_carry(t); fe_carry(t); fe_carry(t);
    for (unsigned int round = 0; round < 2; ++round) {
        reduced[0] = t[0] - 0xffed;
        for (unsigned int i = 1; i < 15; ++i)
            reduced[i] = t[i] - 0xffff - ((reduced[i - 1] >> 16) & 1);
        reduced[15] = t[15] - 0x7fff - ((reduced[14] >> 16) & 1);
        unsigned int borrow = (unsigned int)((reduced[15] >> 16) & 1);
        reduced[15] &= 0xffff;
        fe_select(t, reduced, 1u - borrow);
    }
    for (unsigned int i = 0; i < 16; ++i) {
        output[2 * i] = (unsigned char)t[i];
        output[2 * i + 1] = (unsigned char)(t[i] >> 8);
    }
}

static void fe_add(fe output, const fe left, const fe right)
{
    for (unsigned int i = 0; i < 16; ++i) output[i] = left[i] + right[i];
}

static void fe_sub(fe output, const fe left, const fe right)
{
    for (unsigned int i = 0; i < 16; ++i) output[i] = left[i] - right[i];
}

static void fe_mul(fe output, const fe left, const fe right)
{
    i64 product[31] = {0};
    for (unsigned int i = 0; i < 16; ++i)
        for (unsigned int j = 0; j < 16; ++j)
            product[i + j] += left[i] * right[j];
    for (unsigned int i = 0; i < 15; ++i) product[i] += 38 * product[i + 16];
    for (unsigned int i = 0; i < 16; ++i) output[i] = product[i];
    fe_carry(output);
    fe_carry(output);
    {
        volatile i64 *wipe = product;
        for (unsigned int i = 0; i < 31; ++i) wipe[i] = 0;
    }
}

static void fe_square(fe output, const fe input) { fe_mul(output, input, input); }

static void fe_invert(fe output, const fe input)
{
    fe value;
    for (unsigned int i = 0; i < 16; ++i) value[i] = input[i];
    for (int bit = 253; bit >= 0; --bit) {
        fe_square(value, value);
        if (bit != 2 && bit != 4) fe_mul(value, value, input);
    }
    for (unsigned int i = 0; i < 16; ++i) output[i] = value[i];
    {
        volatile i64 *wipe = value;
        for (unsigned int i = 0; i < 16; ++i) wipe[i] = 0;
    }
}

static int fe_equal(const fe left, const fe right)
{
    unsigned char a[32], b[32];
    unsigned int difference = 0;
    fe_pack(a, left);
    fe_pack(b, right);
    for (unsigned int i = 0; i < 32; ++i) difference |= a[i] ^ b[i];
    return difference == 0;
}

static unsigned int fe_parity(const fe value)
{
    unsigned char packed[32];
    fe_pack(packed, value);
    return packed[0] & 1u;
}

static int point_unpack_negative(ed_point *point, const unsigned char encoded[32])
{
    fe y2, numerator, denominator, ratio, check, x, one = {1};
    unsigned char packed[32];
    for (unsigned int i = 0; i < 16; ++i)
        point->y[i] = (i64)encoded[2 * i] + ((i64)encoded[2 * i + 1] << 8);
    point->y[15] &= 0x7fff;
    fe_pack(packed, point->y);
    for (unsigned int i = 0; i < 32; ++i) {
        unsigned char expected = encoded[i];
        if (i == 31) expected &= 0x7f;
        if (packed[i] != expected) return -1;
    }
    fe_square(y2, point->y);
    fe_sub(numerator, y2, (const fe){1});
    fe_mul(denominator, y2, curve_d);
    denominator[0] += 1;
    fe_invert(ratio, denominator);
    fe_mul(ratio, ratio, numerator);
    for (unsigned int i = 0; i < 16; ++i) x[i] = one[i];
    /* (p + 3) / 8 = 2^252 - 2. */
    for (int bit = 251; bit >= 0; --bit) {
        fe_square(x, x);
        if (bit >= 1) fe_mul(x, x, ratio);
    }
    fe_square(check, x);
    if (!fe_equal(check, ratio)) {
        fe_mul(x, x, sqrt_minus_one);
        fe_square(check, x);
        if (!fe_equal(check, ratio)) return -2;
    }
    if (fe_parity(x) == (encoded[31] >> 7))
        for (unsigned int i = 0; i < 16; ++i) x[i] = -x[i];
    for (unsigned int i = 0; i < 16; ++i) {
        point->x[i] = x[i];
        point->z[i] = field_zero[i];
    }
    point->z[0] = 1;
    fe_mul(point->t, point->x, point->y);
    return 1;
}

static void point_add(ed_point *left, const ed_point *right)
{
    fe a,b,c,d,e,f,g,h;
    fe_sub(a, left->y, left->x);
    fe_sub(b, right->y, right->x);
    fe_mul(a, a, b);
    fe_add(b, left->x, left->y);
    fe_add(c, right->x, right->y);
    fe_mul(b, b, c);
    fe_mul(c, left->t, right->t);
    fe_mul(c, c, curve_d2);
    fe_mul(d, left->z, right->z);
    fe_add(d, d, d);
    fe_sub(e, b, a);
    fe_sub(f, d, c);
    fe_add(g, d, c);
    fe_add(h, b, a);
    fe_mul(left->x, e, f);
    fe_mul(left->y, h, g);
    fe_mul(left->z, g, f);
    fe_mul(left->t, e, h);
}

static void point_swap(ed_point *left, ed_point *right, unsigned int swap)
{
    fe_select(left->x, right->x, swap);
    fe_select(left->y, right->y, swap);
    fe_select(left->z, right->z, swap);
    fe_select(left->t, right->t, swap);
}

static void point_base(ed_point *point)
{
    for (unsigned int i = 0; i < 16; ++i) {
        point->x[i] = base_x[i];
        point->y[i] = base_y[i];
        point->z[i] = field_zero[i];
        point->t[i] = field_zero[i];
    }
    point->z[0] = 1;
    fe_mul(point->t, point->x, point->y);
}

static void point_scalar_base(ed_point *output, const unsigned char scalar[32])
{
    ed_point point;
    point_base(&point);
    for (unsigned int i = 0; i < 16; ++i) {
        output->x[i] = field_zero[i];
        output->y[i] = field_zero[i];
        output->z[i] = field_zero[i];
        output->t[i] = field_zero[i];
    }
    output->y[0] = 1;
    output->z[0] = 1;
    for (int bit = 255; bit >= 0; --bit) {
        unsigned int value = (scalar[(unsigned int)bit >> 3] >>
                              ((unsigned int)bit & 7)) & 1u;
        point_swap(output, &point, value);
        point_add(&point, output);
        point_add(output, output);
        point_swap(output, &point, value);
    }
    {
        volatile unsigned char *wipe = (volatile unsigned char *)&point;
        for (unsigned int i = 0; i < sizeof(point); ++i) wipe[i] = 0;
    }
}

static void point_scalar_multiply(ed_point *output, const ed_point *input,
                                  const unsigned char scalar[32])
{
    ed_point point;
    for (unsigned int i = 0; i < 16; ++i) {
        point.x[i] = input->x[i]; point.y[i] = input->y[i];
        point.z[i] = input->z[i]; point.t[i] = input->t[i];
        output->x[i] = field_zero[i]; output->y[i] = field_zero[i];
        output->z[i] = field_zero[i]; output->t[i] = field_zero[i];
    }
    output->y[0] = output->z[0] = 1;
    for (int bit = 255; bit >= 0; --bit) {
        unsigned int value = (scalar[(unsigned int)bit >> 3] >>
                              ((unsigned int)bit & 7)) & 1u;
        point_swap(output, &point, value);
        point_add(&point, output);
        point_add(output, output);
        point_swap(output, &point, value);
    }
    wipe(&point, sizeof(point));
}

static void point_pack(unsigned char output[32], const ed_point *point)
{
    fe inverse, x, y;
    unsigned char packed_x[32];
    fe_invert(inverse, point->z);
    fe_mul(x, point->x, inverse);
    fe_mul(y, point->y, inverse);
    fe_pack(packed_x, x);
    fe_pack(output, y);
    output[31] ^= (unsigned char)((packed_x[0] & 1) << 7);
}

static const u64 scalar_order[4] = {
    0x5812631a5cf5d3edULL, 0x14def9dea2f79cd6ULL,
    0x0000000000000000ULL, 0x1000000000000000ULL
};

static int scalar_ge_order(const u64 value[4])
{
    for (int i = 3; i >= 0; --i) {
        if (value[i] > scalar_order[i]) return 1;
        if (value[i] < scalar_order[i]) return 0;
    }
    return 1;
}

static int scalar_is_canonical(const unsigned char encoded[32])
{
    u64 value[4] = {0,0,0,0};
    for (unsigned int i = 0; i < 4; ++i)
        for (unsigned int j = 0; j < 8; ++j)
            value[i] |= (u64)encoded[i * 8 + j] << (8 * j);
    int canonical = !scalar_ge_order(value);
    wipe(value, sizeof(value));
    return canonical;
}

static void scalar_sub_order(u64 value[4])
{
    u64 borrow = 0;
    for (unsigned int i = 0; i < 4; ++i) {
        u64 old = value[i];
        value[i] = old - scalar_order[i] - borrow;
        borrow = (old < scalar_order[i]) ||
                 (borrow && old == scalar_order[i]);
    }
}

static void scalar_reduce(unsigned char output[32], const unsigned char input[64])
{
    u64 remainder[4] = {0,0,0,0};
    for (int bit = 511; bit >= 0; --bit) {
        u64 carry = (input[(unsigned int)bit >> 3] >> ((unsigned int)bit & 7)) & 1u;
        for (unsigned int limb = 0; limb < 4; ++limb) {
            u64 next = remainder[limb] >> 63;
            remainder[limb] = (remainder[limb] << 1) | carry;
            carry = next;
        }
        if (scalar_ge_order(remainder)) scalar_sub_order(remainder);
    }
    for (unsigned int i = 0; i < 4; ++i)
        for (unsigned int j = 0; j < 8; ++j)
            output[i * 8 + j] = (unsigned char)(remainder[i] >> (j * 8));
    {
        volatile u64 *wipe = remainder;
        for (unsigned int i = 0; i < 4; ++i) wipe[i] = 0;
    }
}

static void scalar_mul_add(unsigned char output[32],
                           const unsigned char left[32],
                           const unsigned char right[32],
                           const unsigned char addend[32])
{
    u64 a[4] = {0}, b[4] = {0}, wide[8] = {0};
    unsigned char encoded[64];
    for (unsigned int i = 0; i < 4; ++i) {
        for (unsigned int j = 0; j < 8; ++j) {
            a[i] |= (u64)left[i * 8 + j] << (8 * j);
            b[i] |= (u64)right[i * 8 + j] << (8 * j);
        }
    }
    for (unsigned int i = 0; i < 4; ++i) {
        u64 carry = 0;
        for (unsigned int j = 0; j < 4; ++j) {
            unsigned __int128 value = (unsigned __int128)a[i] * b[j] +
                                      wide[i + j] + carry;
            wide[i + j] = (u64)value;
            carry = (u64)(value >> 64);
        }
        for (unsigned int k = i + 4; k < 8; ++k) {
            unsigned __int128 value = (unsigned __int128)wide[k] + carry;
            wide[k] = (u64)value;
            carry = (u64)(value >> 64);
        }
    }
    for (unsigned int i = 0; i < 8; ++i)
        for (unsigned int j = 0; j < 8; ++j)
            encoded[i * 8 + j] = (unsigned char)(wide[i] >> (j * 8));
    scalar_reduce(output, encoded);
    {
        u64 sum[4] = {0,0,0,0}, carry = 0;
        for (unsigned int i = 0; i < 4; ++i) {
            u64 add = 0;
            for (unsigned int j = 0; j < 8; ++j)
                add |= (u64)addend[i * 8 + j] << (8 * j);
            unsigned __int128 value = (unsigned __int128)(u64)(
                ((u64)output[i * 8]) | ((u64)output[i * 8 + 1] << 8) |
                ((u64)output[i * 8 + 2] << 16) | ((u64)output[i * 8 + 3] << 24) |
                ((u64)output[i * 8 + 4] << 32) | ((u64)output[i * 8 + 5] << 40) |
                ((u64)output[i * 8 + 6] << 48) | ((u64)output[i * 8 + 7] << 56)) + add + carry;
            sum[i] = (u64)value;
            carry = (u64)(value >> 64);
        }
        if (scalar_ge_order(sum)) scalar_sub_order(sum);
        for (unsigned int i = 0; i < 4; ++i)
            for (unsigned int j = 0; j < 8; ++j)
                output[i * 8 + j] = (unsigned char)(sum[i] >> (8 * j));
        {
            volatile u64 *wipe = sum;
            for (unsigned int i = 0; i < 4; ++i) wipe[i] = 0;
        }
    }
    {
        volatile unsigned char *wipe = encoded;
        for (unsigned int i = 0; i < sizeof(encoded); ++i) wipe[i] = 0;
    }
    {
        volatile u64 *wipe = wide;
        for (unsigned int i = 0; i < 8; ++i) wipe[i] = 0;
    }
    for (unsigned int i = 0; i < 4; ++i) a[i] = b[i] = 0;
}

static void wipe(void *memory, unsigned long length)
{
    volatile unsigned char *bytes = (volatile unsigned char *)memory;
    while (length--) *bytes++ = 0;
}

static void expand_seed(const unsigned char seed[32], unsigned char expanded[64])
{
    zx_sha512_digest(seed, 32, expanded);
    expanded[0] &= 248;
    expanded[31] &= 63;
    expanded[31] |= 64;
}

int zx_ed25519_public_from_seed(const unsigned char seed[32],
                               unsigned char public_key[32])
{
    unsigned char expanded[64];
    ed_point point;
    if (!seed || !public_key) return -1;
    expand_seed(seed, expanded);
    point_scalar_base(&point, expanded);
    point_pack(public_key, &point);
    wipe(expanded, sizeof(expanded));
    wipe(&point, sizeof(point));
    return 0;
}

int zx_ed25519_sign(const unsigned char seed[32],
                    const unsigned char *message, unsigned long message_length,
                    unsigned char public_key[32],
                    unsigned char signature[64])
{
    unsigned char expanded[64], nonce_hash[64], challenge_hash[64];
    unsigned char nonce[32], challenge[32];
    ed_point point;
    zx_sha512_ctx hash;
    if (!seed || (!message && message_length) || !public_key || !signature)
        return -1;
    expand_seed(seed, expanded);
    point_scalar_base(&point, expanded);
    point_pack(public_key, &point);

    zx_sha512_init(&hash);
    zx_sha512_update(&hash, expanded + 32, 32);
    zx_sha512_update(&hash, message, message_length);
    zx_sha512_final(&hash, nonce_hash);
    scalar_reduce(nonce, nonce_hash);
    point_scalar_base(&point, nonce);
    point_pack(signature, &point);

    zx_sha512_init(&hash);
    zx_sha512_update(&hash, signature, 32);
    zx_sha512_update(&hash, public_key, 32);
    zx_sha512_update(&hash, message, message_length);
    zx_sha512_final(&hash, challenge_hash);
    scalar_reduce(challenge, challenge_hash);
    scalar_mul_add(signature + 32, challenge, expanded, nonce);

    wipe(expanded, sizeof(expanded));
    wipe(nonce_hash, sizeof(nonce_hash));
    wipe(challenge_hash, sizeof(challenge_hash));
    wipe(nonce, sizeof(nonce));
    wipe(challenge, sizeof(challenge));
    wipe(&point, sizeof(point));
    return 0;
}

int zx_ed25519_verify(const unsigned char public_key[32],
                      const unsigned char *message, unsigned long message_length,
                      const unsigned char signature[64])
{
    unsigned char challenge_hash[64], challenge[32], calculated[32];
    ed_point public_point, left, right;
    zx_sha512_ctx hash;
    unsigned int difference = 0;
    if (!public_key || (!message && message_length) || !signature) return -1;
    if (!scalar_is_canonical(signature + 32)) return -2;
    if (point_unpack_negative(&public_point, public_key) != 1) return -1;
    zx_sha512_init(&hash);
    zx_sha512_update(&hash, signature, 32);
    zx_sha512_update(&hash, public_key, 32);
    zx_sha512_update(&hash, message, message_length);
    zx_sha512_final(&hash, challenge_hash);
    scalar_reduce(challenge, challenge_hash);
    point_scalar_base(&left, signature + 32);
    point_scalar_multiply(&right, &public_point, challenge);
    point_add(&left, &right);
    point_pack(calculated, &left);
    for (unsigned int i = 0; i < 32; ++i)
        difference |= calculated[i] ^ signature[i];
    wipe(challenge_hash, sizeof(challenge_hash));
    wipe(challenge, sizeof(challenge));
    wipe(calculated, sizeof(calculated));
    wipe(&public_point, sizeof(public_point));
    wipe(&left, sizeof(left));
    wipe(&right, sizeof(right));
    return difference == 0 ? 0 : -1;
}
