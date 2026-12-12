#include "sha512.h"

static const unsigned long long round_constant[80] = {
    0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,
    0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,
    0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,
    0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,
    0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,
    0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,
    0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,
    0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,
    0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,
    0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,
    0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,
    0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,
    0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL
};

static unsigned long long rotate_right(unsigned long long value,
                                       unsigned int count)
{
    return (value >> count) | (value << (64 - count));
}

static unsigned long long load_be64(const unsigned char *data)
{
    unsigned long long value = 0;
    for (unsigned int i = 0; i < 8; ++i) value = (value << 8) | data[i];
    return value;
}

static void store_be64(unsigned char *data, unsigned long long value)
{
    for (unsigned int i = 0; i < 8; ++i) {
        data[7 - i] = (unsigned char)value;
        value >>= 8;
    }
}

static void transform(zx_sha512_ctx *ctx, const unsigned char block[128])
{
    unsigned long long words[80];
    unsigned long long a,b,c,d,e,f,g,h;
    for (unsigned int i = 0; i < 16; ++i) words[i] = load_be64(block + i * 8);
    for (unsigned int i = 16; i < 80; ++i) {
        unsigned long long x = words[i - 15], y = words[i - 2];
        unsigned long long small0 = rotate_right(x, 1) ^ rotate_right(x, 8) ^ (x >> 7);
        unsigned long long small1 = rotate_right(y, 19) ^ rotate_right(y, 61) ^ (y >> 6);
        words[i] = words[i - 16] + small0 + words[i - 7] + small1;
    }
    a=ctx->state[0]; b=ctx->state[1]; c=ctx->state[2]; d=ctx->state[3];
    e=ctx->state[4]; f=ctx->state[5]; g=ctx->state[6]; h=ctx->state[7];
    for (unsigned int i = 0; i < 80; ++i) {
        unsigned long long big1 = rotate_right(e,14) ^ rotate_right(e,18) ^ rotate_right(e,41);
        unsigned long long choose = (e & f) ^ (~e & g);
        unsigned long long t1 = h + big1 + choose + round_constant[i] + words[i];
        unsigned long long big0 = rotate_right(a,28) ^ rotate_right(a,34) ^ rotate_right(a,39);
        unsigned long long majority = (a & b) ^ (a & c) ^ (b & c);
        unsigned long long t2 = big0 + majority;
        h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    ctx->state[0]+=a; ctx->state[1]+=b; ctx->state[2]+=c; ctx->state[3]+=d;
    ctx->state[4]+=e; ctx->state[5]+=f; ctx->state[6]+=g; ctx->state[7]+=h;
    for (unsigned int i = 0; i < 80; ++i) words[i] = 0;
}

void zx_sha512_init(zx_sha512_ctx *ctx)
{
    static const unsigned long long initial[8] = {
        0x6a09e667f3bcc908ULL,0xbb67ae8584caa73bULL,
        0x3c6ef372fe94f82bULL,0xa54ff53a5f1d36f1ULL,
        0x510e527fade682d1ULL,0x9b05688c2b3e6c1fULL,
        0x1f83d9abfb41bd6bULL,0x5be0cd19137e2179ULL
    };
    for (unsigned int i = 0; i < 8; ++i) ctx->state[i] = initial[i];
    ctx->total_bytes_low = 0;
    ctx->total_bytes_high = 0;
    ctx->block_used = 0;
}

void zx_sha512_update(zx_sha512_ctx *ctx, const void *data,
                      unsigned long length)
{
    const unsigned char *input = (const unsigned char *)data;
    unsigned long long previous = ctx->total_bytes_low;
    ctx->total_bytes_low += length;
    if (ctx->total_bytes_low < previous) ++ctx->total_bytes_high;
    while (length) {
        unsigned int available = 128 - ctx->block_used;
        unsigned int copied = length < available ? (unsigned int)length : available;
        for (unsigned int i = 0; i < copied; ++i)
            ctx->block[ctx->block_used + i] = input[i];
        ctx->block_used += copied;
        input += copied;
        length -= copied;
        if (ctx->block_used == 128) {
            transform(ctx, ctx->block);
            ctx->block_used = 0;
        }
    }
}

void zx_sha512_final(zx_sha512_ctx *ctx, unsigned char digest[64])
{
    unsigned long long bit_length_high = (ctx->total_bytes_high << 3) |
                                        (ctx->total_bytes_low >> 61);
    unsigned long long bit_length_low = ctx->total_bytes_low << 3;
    ctx->block[ctx->block_used++] = 0x80;
    if (ctx->block_used > 112) {
        while (ctx->block_used < 128) ctx->block[ctx->block_used++] = 0;
        transform(ctx, ctx->block);
        ctx->block_used = 0;
    }
    while (ctx->block_used < 112) ctx->block[ctx->block_used++] = 0;
    store_be64(ctx->block + 112, bit_length_high);
    store_be64(ctx->block + 120, bit_length_low);
    transform(ctx, ctx->block);
    for (unsigned int i = 0; i < 8; ++i) store_be64(digest + i * 8, ctx->state[i]);
    {
        volatile unsigned char *bytes = (volatile unsigned char *)ctx;
        for (unsigned int i = 0; i < sizeof(*ctx); ++i) bytes[i] = 0;
    }
}

void zx_sha512_digest(const void *data, unsigned long length,
                      unsigned char digest[64])
{
    zx_sha512_ctx ctx;
    zx_sha512_init(&ctx);
    zx_sha512_update(&ctx, data, length);
    zx_sha512_final(&ctx, digest);
}

void zx_hmac_sha512_init(zx_hmac_sha512_ctx *ctx, const void *key,
                         unsigned long key_length)
{
    unsigned char key_block[128], digest[64];
    const unsigned char *key_bytes = (const unsigned char *)key;
    unsigned int i;
    for (i = 0; i < sizeof(key_block); ++i) key_block[i] = 0;
    if (key_length > sizeof(key_block)) {
        zx_sha512_digest(key, key_length, digest);
        key_bytes = digest;
        key_length = sizeof(digest);
    }
    for (i = 0; i < key_length; ++i) key_block[i] = key_bytes[i];
    for (i = 0; i < sizeof(key_block); ++i) key_block[i] ^= 0x36;
    zx_sha512_init(&ctx->inner);
    zx_sha512_update(&ctx->inner, key_block, sizeof(key_block));
    for (i = 0; i < sizeof(key_block); ++i) key_block[i] ^= 0x36 ^ 0x5c;
    zx_sha512_init(&ctx->outer);
    zx_sha512_update(&ctx->outer, key_block, sizeof(key_block));
    {
        volatile unsigned char *p = key_block;
        for (i = 0; i < sizeof(key_block); ++i) p[i] = 0;
        p = digest;
        for (i = 0; i < sizeof(digest); ++i) p[i] = 0;
    }
}

void zx_hmac_sha512_update(zx_hmac_sha512_ctx *ctx, const void *data,
                           unsigned long length)
{
    zx_sha512_update(&ctx->inner, data, length);
}

void zx_hmac_sha512_final(zx_hmac_sha512_ctx *ctx, unsigned char mac[64])
{
    unsigned char inner_digest[64];
    zx_sha512_final(&ctx->inner, inner_digest);
    zx_sha512_update(&ctx->outer, inner_digest, sizeof(inner_digest));
    zx_sha512_final(&ctx->outer, mac);
    {
        volatile unsigned char *p = inner_digest;
        for (unsigned int i = 0; i < sizeof(inner_digest); ++i) p[i] = 0;
        p = (volatile unsigned char *)ctx;
        for (unsigned int i = 0; i < sizeof(*ctx); ++i) p[i] = 0;
    }
}

void zx_hmac_sha512(const void *key, unsigned long key_length,
                    const void *data, unsigned long length,
                    unsigned char mac[64])
{
    zx_hmac_sha512_ctx ctx;
    zx_hmac_sha512_init(&ctx, key, key_length);
    zx_hmac_sha512_update(&ctx, data, length);
    zx_hmac_sha512_final(&ctx, mac);
}
