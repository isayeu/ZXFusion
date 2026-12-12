#include "sha256.h"

static const zx_u32 round_constant[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,
    0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,
    0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,
    0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,
    0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,
    0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,
    0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,
    0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,
    0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

static zx_u32 rotate_right(zx_u32 value, unsigned int count) {
    return (value >> count) | (value << (32u - count));
}

static zx_u32 load_be32(const unsigned char *p) {
    return ((zx_u32)p[0] << 24) | ((zx_u32)p[1] << 16) |
           ((zx_u32)p[2] << 8) | (zx_u32)p[3];
}

static void store_be32(unsigned char *p, zx_u32 value) {
    p[0] = (unsigned char)(value >> 24);
    p[1] = (unsigned char)(value >> 16);
    p[2] = (unsigned char)(value >> 8);
    p[3] = (unsigned char)value;
}

static void transform(zx_sha256_ctx *ctx, const unsigned char block[64]) {
    zx_u32 words[64];
    for (unsigned int i = 0; i < 16; ++i) words[i] = load_be32(block + i * 4u);
    for (unsigned int i = 16; i < 64; ++i) {
        zx_u32 x = words[i - 15];
        zx_u32 y = words[i - 2];
        zx_u32 s0 = rotate_right(x, 7) ^ rotate_right(x, 18) ^ (x >> 3);
        zx_u32 s1 = rotate_right(y, 17) ^ rotate_right(y, 19) ^ (y >> 10);
        words[i] = words[i - 16] + s0 + words[i - 7] + s1;
    }

    zx_u32 a = ctx->state[0], b = ctx->state[1];
    zx_u32 c = ctx->state[2], d = ctx->state[3];
    zx_u32 e = ctx->state[4], f = ctx->state[5];
    zx_u32 g = ctx->state[6], h = ctx->state[7];
    for (unsigned int i = 0; i < 64; ++i) {
        zx_u32 s1 = rotate_right(e, 6) ^ rotate_right(e, 11) ^ rotate_right(e, 25);
        zx_u32 choose = (e & f) ^ (~e & g);
        zx_u32 t1 = h + s1 + choose + round_constant[i] + words[i];
        zx_u32 s0 = rotate_right(a, 2) ^ rotate_right(a, 13) ^ rotate_right(a, 22);
        zx_u32 majority = (a & b) ^ (a & c) ^ (b & c);
        zx_u32 t2 = s0 + majority;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->state[0] += a; ctx->state[1] += b;
    ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f;
    ctx->state[6] += g; ctx->state[7] += h;
}

void zx_sha256_init(zx_sha256_ctx *ctx) {
    static const zx_u32 initial[8] = {
        0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
        0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u
    };
    for (unsigned int i = 0; i < 8; ++i) ctx->state[i] = initial[i];
    ctx->total_bytes = 0;
    ctx->block_length = 0;
}

void zx_sha256_update(zx_sha256_ctx *ctx, const void *data, unsigned long length) {
    const unsigned char *input = (const unsigned char *)data;
    ctx->total_bytes += (zx_u64)length;
    while (length != 0) {
        unsigned int available = 64u - ctx->block_length;
        unsigned int take = length < available ? (unsigned int)length : available;
        for (unsigned int i = 0; i < take; ++i)
            ctx->block[ctx->block_length + i] = input[i];
        ctx->block_length += take;
        input += take;
        length -= take;
        if (ctx->block_length == 64u) {
            transform(ctx, ctx->block);
            ctx->block_length = 0;
        }
    }
}

void zx_sha256_final(zx_sha256_ctx *ctx, unsigned char digest[32]) {
    zx_u64 bit_length = ctx->total_bytes << 3;
    ctx->block[ctx->block_length++] = 0x80u;
    if (ctx->block_length > 56u) {
        while (ctx->block_length < 64u) ctx->block[ctx->block_length++] = 0;
        transform(ctx, ctx->block);
        ctx->block_length = 0;
    }
    while (ctx->block_length < 56u) ctx->block[ctx->block_length++] = 0;
    for (unsigned int i = 0; i < 8; ++i)
        ctx->block[56u + i] = (unsigned char)(bit_length >> (56u - i * 8u));
    transform(ctx, ctx->block);
    for (unsigned int i = 0; i < 8; ++i) store_be32(digest + i * 4u, ctx->state[i]);
    for (unsigned int i = 0; i < sizeof(*ctx); ++i) ((unsigned char *)ctx)[i] = 0;
}

void zx_sha256(const void *data, unsigned long length, unsigned char digest[32]) {
    zx_sha256_ctx ctx;
    zx_sha256_init(&ctx);
    zx_sha256_update(&ctx, data, length);
    zx_sha256_final(&ctx, digest);
}

void zx_hmac_sha256_init(zx_hmac_sha256_ctx *ctx, const void *key,
                         unsigned long key_length) {
    unsigned char key_block[64];
    for (unsigned int i = 0; i < 64; ++i) key_block[i] = 0;
    if (key_length > 64u) zx_sha256(key, key_length, key_block);
    else {
        const unsigned char *bytes = (const unsigned char *)key;
        for (unsigned long i = 0; i < key_length; ++i) key_block[i] = bytes[i];
    }
    unsigned char inner_pad[64], outer_pad[64];
    for (unsigned int i = 0; i < 64; ++i) {
        inner_pad[i] = (unsigned char)(key_block[i] ^ 0x36u);
        outer_pad[i] = (unsigned char)(key_block[i] ^ 0x5cu);
    }
    zx_sha256_init(&ctx->inner);
    zx_sha256_update(&ctx->inner, inner_pad, sizeof(inner_pad));
    zx_sha256_init(&ctx->outer);
    zx_sha256_update(&ctx->outer, outer_pad, sizeof(outer_pad));
    for (unsigned int i = 0; i < sizeof(key_block); ++i) key_block[i] = 0;
    for (unsigned int i = 0; i < sizeof(inner_pad); ++i) {
        inner_pad[i] = 0;
        outer_pad[i] = 0;
    }
}

void zx_hmac_sha256_update(zx_hmac_sha256_ctx *ctx, const void *data,
                           unsigned long length) {
    zx_sha256_update(&ctx->inner, data, length);
}

void zx_hmac_sha256_final(zx_hmac_sha256_ctx *ctx, unsigned char digest[32]) {
    unsigned char inner_digest[32];
    zx_sha256_final(&ctx->inner, inner_digest);
    zx_sha256_update(&ctx->outer, inner_digest, sizeof(inner_digest));
    zx_sha256_final(&ctx->outer, digest);
    for (unsigned int i = 0; i < sizeof(inner_digest); ++i) inner_digest[i] = 0;
    for (unsigned int i = 0; i < sizeof(*ctx); ++i) ((unsigned char *)ctx)[i] = 0;
}

void zx_hmac_sha256(const void *key, unsigned long key_length,
                    const void *data, unsigned long data_length,
                    unsigned char digest[32]) {
    zx_hmac_sha256_ctx ctx;
    zx_hmac_sha256_init(&ctx, key, key_length);
    zx_hmac_sha256_update(&ctx, data, data_length);
    zx_hmac_sha256_final(&ctx, digest);
}
