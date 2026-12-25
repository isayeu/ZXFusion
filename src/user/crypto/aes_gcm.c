#include "aes_gcm.h"

static void bytes_copy(unsigned char *target, const unsigned char *source,
                       unsigned long length)
{
    for (unsigned long i = 0; i < length; ++i) target[i] = source[i];
}

static void bytes_zero(unsigned char *target, unsigned long length)
{
    for (unsigned long i = 0; i < length; ++i) target[i] = 0;
}

static void increment_counter32(unsigned char counter[16])
{
    for (unsigned int i = 16; i > 12; --i) {
        ++counter[i - 1];
        if (counter[i - 1] != 0) break;
    }
}

static void ghash_multiply(unsigned char value[16], const unsigned char h[16])
{
    unsigned char product[16];
    unsigned char v[16];
    bytes_zero(product, sizeof(product));
    bytes_copy(v, h, sizeof(v));
    for (unsigned int bit = 0; bit < 128; ++bit) {
        unsigned char selected = (unsigned char)(
            (value[bit / 8u] >> (7u - (bit % 8u))) & 1u);
        unsigned char mask = (unsigned char)(0u - selected);
        for (unsigned int i = 0; i < 16; ++i)
            product[i] ^= (unsigned char)(v[i] & mask);
        unsigned char carry = (unsigned char)(v[15] & 1u);
        for (int i = 15; i > 0; --i)
            v[i] = (unsigned char)((v[i] >> 1) | ((v[i - 1] & 1u) << 7));
        v[0] = (unsigned char)(v[0] >> 1);
        unsigned char reduce = (unsigned char)(0u - carry);
        v[0] ^= (unsigned char)(0xe1 & reduce);
    }
    bytes_copy(value, product, sizeof(product));
}

static void ghash_update(unsigned char state[16], const unsigned char h[16],
                         const unsigned char *data, unsigned long length)
{
    while (length >= 16) {
        for (unsigned int i = 0; i < 16; ++i) state[i] ^= data[i];
        ghash_multiply(state, h);
        data += 16;
        length -= 16;
    }
    if (length) {
        unsigned char block[16];
        bytes_zero(block, sizeof(block));
        bytes_copy(block, data, length);
        for (unsigned int i = 0; i < 16; ++i) state[i] ^= block[i];
        ghash_multiply(state, h);
    }
}

static void store_be64(unsigned char *target, unsigned long long value)
{
    for (int i = 7; i >= 0; --i) {
        target[i] = (unsigned char)value;
        value >>= 8;
    }
}

static void ghash_lengths(unsigned char state[16], const unsigned char h[16],
                          unsigned long aad_length, unsigned long length)
{
    unsigned char block[16];
    store_be64(block, (unsigned long long)aad_length * 8u);
    store_be64(block + 8, (unsigned long long)length * 8u);
    for (unsigned int i = 0; i < 16; ++i) state[i] ^= block[i];
    ghash_multiply(state, h);
}

static void make_j0(unsigned char j0[16], const unsigned char nonce[12])
{
    bytes_copy(j0, nonce, 12);
    j0[12] = j0[13] = j0[14] = 0;
    j0[15] = 1;
}

static void gcm_tag(const zx_aes_gcm_ctx *ctx, const unsigned char j0[16],
                    const unsigned char *aad, unsigned long aad_length,
                    const unsigned char *ciphertext, unsigned long length,
                    unsigned char tag[16])
{
    unsigned char state[16];
    unsigned char mask[16];
    bytes_zero(state, sizeof(state));
    if (aad_length) ghash_update(state, ctx->h, aad, aad_length);
    if (length) ghash_update(state, ctx->h, ciphertext, length);
    ghash_lengths(state, ctx->h, aad_length, length);
    zx_aes_block_encrypt(&ctx->aes, j0, mask);
    for (unsigned int i = 0; i < 16; ++i) tag[i] = (unsigned char)(mask[i] ^ state[i]);
}

static void gcm_counter_xor(const zx_aes_gcm_ctx *ctx,
                            const unsigned char j0[16],
                            unsigned char *data, unsigned long length,
                            int decrypt)
{
    unsigned char counter[16];
    unsigned char keystream[16];
    bytes_copy(counter, j0, sizeof(counter));
    unsigned char *target = data;
    unsigned char *source = data;
    while (length) {
        increment_counter32(counter);
        zx_aes_block_encrypt(&ctx->aes, counter, keystream);
        unsigned long block = length > 16 ? 16 : length;
        if (decrypt) {
            for (unsigned long i = 0; i < block; ++i) target[i] = (unsigned char)(source[i] ^ keystream[i]);
        } else {
            for (unsigned long i = 0; i < block; ++i) target[i] = (unsigned char)(source[i] ^ keystream[i]);
        }
        target += block;
        source += block;
        length -= block;
    }
}

int zx_aes_gcm_init(zx_aes_gcm_ctx *ctx, const unsigned char *key,
                    unsigned int key_length)
{
    if (!ctx || !key) return -1;
    bytes_zero((unsigned char *)ctx, sizeof(*ctx));
    unsigned char zero_iv[16];
    bytes_zero(zero_iv, sizeof(zero_iv));
    int result;
    if (key_length == 16)
        result = zx_aes128_ctr_init(&ctx->aes, key, zero_iv);
    else if (key_length == 24)
        result = zx_aes192_ctr_init(&ctx->aes, key, zero_iv);
    else if (key_length == 32)
        result = zx_aes256_ctr_init(&ctx->aes, key, zero_iv);
    else
        return -1;
    if (result != 0) return -1;
    unsigned char zero[16];
    bytes_zero(zero, sizeof(zero));
    zx_aes_block_encrypt(&ctx->aes, zero, ctx->h);
    return 0;
}

void zx_aes_gcm_clear(zx_aes_gcm_ctx *ctx)
{
    if (!ctx) return;
    volatile unsigned char *bytes = (volatile unsigned char *)ctx;
    for (unsigned int i = 0; i < sizeof(*ctx); ++i) bytes[i] = 0;
}

int zx_aes_gcm_encrypt(const zx_aes_gcm_ctx *ctx,
                       const unsigned char nonce[12],
                       const unsigned char *aad, unsigned long aad_length,
                       const unsigned char *plaintext, unsigned long length,
                       unsigned char *ciphertext, unsigned char tag[16])
{
    if (!ctx || !nonce || !tag || (aad_length && !aad) ||
        (length && (!plaintext || !ciphertext))) return -1;
    unsigned char j0[16];
    make_j0(j0, nonce);
    if (length) bytes_copy(ciphertext, plaintext, length);
    gcm_counter_xor(ctx, j0, ciphertext, length, 0);
    gcm_tag(ctx, j0, aad, aad_length, ciphertext, length, tag);
    return 0;
}

int zx_aes_gcm_decrypt(const zx_aes_gcm_ctx *ctx,
                       const unsigned char nonce[12],
                       const unsigned char *aad, unsigned long aad_length,
                       const unsigned char *ciphertext, unsigned long length,
                       unsigned char *plaintext, const unsigned char tag[16])
{
    if (!ctx || !nonce || !tag || (aad_length && !aad) ||
        (length && (!plaintext || !ciphertext))) return -1;
    unsigned char j0[16];
    unsigned char expected[16];
    make_j0(j0, nonce);
    gcm_tag(ctx, j0, aad, aad_length, ciphertext, length, expected);
    unsigned char difference = 0;
    for (unsigned int i = 0; i < 16; ++i) difference |= (unsigned char)(expected[i] ^ tag[i]);
    if (difference) return -1;
    if (length) {
        bytes_copy(plaintext, ciphertext, length);
        gcm_counter_xor(ctx, j0, plaintext, length, 1);
    }
    return 0;
}
