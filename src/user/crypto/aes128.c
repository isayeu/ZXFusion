#include "aes128.h"

static unsigned char gf_multiply(unsigned char left, unsigned char right)
{
    unsigned char product = 0;
    for (unsigned int bit = 0; bit < 8; ++bit) {
        unsigned char use_left = (unsigned char)(0u - (right & 1u));
        unsigned char high = (unsigned char)(left >> 7);
        product ^= (unsigned char)(left & use_left);
        left = (unsigned char)((left << 1) ^ (0x1b & (0u - high)));
        right >>= 1;
    }
    return product;
}

/* Fixed-work algebraic AES S-box; avoids secret-indexed lookup tables. */
static unsigned char aes_sbox(unsigned char value)
{
    unsigned char x2 = gf_multiply(value, value);
    unsigned char x4 = gf_multiply(x2, x2);
    unsigned char x8 = gf_multiply(x4, x4);
    unsigned char x16 = gf_multiply(x8, x8);
    unsigned char x32 = gf_multiply(x16, x16);
    unsigned char x64 = gf_multiply(x32, x32);
    unsigned char x128 = gf_multiply(x64, x64);
    unsigned char inverse = gf_multiply(x2, x4);
    inverse = gf_multiply(inverse, x8);
    inverse = gf_multiply(inverse, x16);
    inverse = gf_multiply(inverse, x32);
    inverse = gf_multiply(inverse, x64);
    inverse = gf_multiply(inverse, x128);
    return (unsigned char)(inverse ^ (unsigned char)((inverse << 1) | (inverse >> 7)) ^
                           (unsigned char)((inverse << 2) | (inverse >> 6)) ^
                           (unsigned char)((inverse << 3) | (inverse >> 5)) ^
                           (unsigned char)((inverse << 4) | (inverse >> 4)) ^ 0x63);
}

static unsigned char xtime(unsigned char value)
{
    return (unsigned char)((value << 1) ^ ((value >> 7) * 0x1b));
}

static void add_round_key(unsigned char state[16], const unsigned char *key)
{
    for (unsigned int i = 0; i < 16; ++i) state[i] ^= key[i];
}

static void aes_encrypt(const unsigned char *round_key, unsigned int rounds,
                        const unsigned char input[16], unsigned char output[16])
{
    unsigned char state[16];
    for (unsigned int i = 0; i < 16; ++i) state[i] = input[i];
    add_round_key(state, round_key);
    for (unsigned int round = 1; round <= rounds; ++round) {
        for (unsigned int i = 0; i < 16; ++i) state[i] = aes_sbox(state[i]);
        {
            unsigned char shifted[16];
            for (unsigned int row = 0; row < 4; ++row)
                for (unsigned int col = 0; col < 4; ++col)
                    shifted[row + 4 * col] = state[row + 4 * ((col + row) & 3)];
            for (unsigned int i = 0; i < 16; ++i) state[i] = shifted[i];
        }
        if (round != rounds) {
            for (unsigned int col = 0; col < 4; ++col) {
                unsigned char *a = state + col * 4;
                unsigned char all = (unsigned char)(a[0] ^ a[1] ^ a[2] ^ a[3]);
                unsigned char first = a[0];
                a[0] ^= (unsigned char)(all ^ xtime((unsigned char)(a[0] ^ a[1])));
                a[1] ^= (unsigned char)(all ^ xtime((unsigned char)(a[1] ^ a[2])));
                a[2] ^= (unsigned char)(all ^ xtime((unsigned char)(a[2] ^ a[3])));
                a[3] ^= (unsigned char)(all ^ xtime((unsigned char)(a[3] ^ first)));
            }
        }
        add_round_key(state, round_key + round * 16);
    }
    for (unsigned int i = 0; i < 16; ++i) output[i] = state[i];
    for (unsigned int i = 0; i < 16; ++i) state[i] = 0;
}

static void increment_counter(unsigned char counter[16])
{
    for (unsigned int i = 16; i != 0; --i) {
        ++counter[i - 1];
        if (counter[i - 1] != 0) break;
    }
}

static int aes_ctr_init(zx_aes128_ctr_ctx *ctx, const unsigned char *key,
                        unsigned int key_bytes, const unsigned char iv[16])
{
    static const unsigned char rcon[10] =
        {0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x1b,0x36};
    unsigned int generated = key_bytes, round = 0;
    unsigned int schedule_bytes = key_bytes == 16 ? 176 :
                                  key_bytes == 24 ? 208 : 240;
    unsigned char temp[4];
    if (!ctx || !key || !iv ||
        (key_bytes != 16 && key_bytes != 24 && key_bytes != 32)) return -1;
    for (unsigned int i = 0; i < sizeof(ctx->round_key); ++i)
        ctx->round_key[i] = 0;
    for (unsigned int i = 0; i < key_bytes; ++i)
        ctx->round_key[i] = key[i];
    for (unsigned int i = 0; i < 16; ++i)
        ctx->counter[i] = iv[i];
    while (generated < schedule_bytes) {
        for (unsigned int i = 0; i < 4; ++i)
            temp[i] = ctx->round_key[generated - 4 + i];
        if ((generated % key_bytes) == 0) {
            unsigned char first = temp[0];
            temp[0] = (unsigned char)(aes_sbox(temp[1]) ^ rcon[round++]);
            temp[1] = aes_sbox(temp[2]);
            temp[2] = aes_sbox(temp[3]);
            temp[3] = aes_sbox(first);
        } else if (key_bytes == 32 && (generated % key_bytes) == 16) {
            for (unsigned int i = 0; i < 4; ++i) temp[i] = aes_sbox(temp[i]);
        }
        for (unsigned int i = 0; i < 4; ++i) {
            ctx->round_key[generated] =
                (unsigned char)(ctx->round_key[generated - key_bytes] ^ temp[i]);
            ++generated;
        }
    }
    ctx->rounds = key_bytes == 16 ? 10 : key_bytes == 24 ? 12 : 14;
    ctx->stream_offset = sizeof(ctx->stream);
    for (unsigned int i = 0; i < sizeof(ctx->stream); ++i) ctx->stream[i] = 0;
    for (unsigned int i = 0; i < sizeof(temp); ++i) temp[i] = 0;
    return 0;
}

int zx_aes192_ctr_init(zx_aes128_ctr_ctx *ctx,
                       const unsigned char key[24],
                       const unsigned char iv[16])
{
    return aes_ctr_init(ctx, key, 24, iv);
}

int zx_aes128_ctr_init(zx_aes128_ctr_ctx *ctx,
                       const unsigned char key[16],
                       const unsigned char iv[16])
{
    return aes_ctr_init(ctx, key, 16, iv);
}

int zx_aes256_ctr_init(zx_aes128_ctr_ctx *ctx,
                       const unsigned char key[32],
                       const unsigned char iv[16])
{
    return aes_ctr_init(ctx, key, 32, iv);
}

int zx_aes128_ctr_xor(zx_aes128_ctr_ctx *ctx,
                      unsigned char *data, unsigned long length)
{
    if (!ctx || (!data && length) || ctx->stream_offset > sizeof(ctx->stream))
        return -1;
    for (unsigned long i = 0; i < length; ++i) {
        if (ctx->stream_offset == sizeof(ctx->stream)) {
            if (ctx->rounds != 10 && ctx->rounds != 12 && ctx->rounds != 14)
                return -1;
            aes_encrypt(ctx->round_key, ctx->rounds, ctx->counter, ctx->stream);
            increment_counter(ctx->counter);
            ctx->stream_offset = 0;
        }
        data[i] ^= ctx->stream[ctx->stream_offset++];
    }
    return 0;
}

void zx_aes_block_encrypt(const zx_aes128_ctr_ctx *ctx,
                          const unsigned char input[16],
                          unsigned char output[16])
{
    if (!ctx || !input || !output ||
        (ctx->rounds != 10 && ctx->rounds != 12 && ctx->rounds != 14))
        return;
    aes_encrypt(ctx->round_key, ctx->rounds, input, output);
}

void zx_aes128_ctr_clear(zx_aes128_ctr_ctx *ctx)
{
    volatile unsigned char *bytes = (volatile unsigned char *)ctx;
    if (!ctx) return;
    for (unsigned int i = 0; i < sizeof(*ctx); ++i) bytes[i] = 0;
}
