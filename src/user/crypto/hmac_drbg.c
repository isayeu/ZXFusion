#include "hmac_drbg.h"
#include "sha256.h"
#include "../include/zxos.h"

static void wipe(void *memory, unsigned long length) {
    volatile unsigned char *bytes = (volatile unsigned char *)memory;
    for (unsigned long i = 0; i < length; ++i) bytes[i] = 0;
}

static void copy_bytes(unsigned char *destination, const unsigned char *source,
                       unsigned long length) {
    for (unsigned long i = 0; i < length; ++i) destination[i] = source[i];
}

static void hmac_drbg_step(const unsigned char key[32],
                       const unsigned char value[32], unsigned char separator,
                       const unsigned char *first, unsigned long first_length,
                       const unsigned char *second, unsigned long second_length,
                       unsigned char output[32]) {
    zx_hmac_sha256_ctx hmac;
    zx_hmac_sha256_init(&hmac, key, 32);
    zx_hmac_sha256_update(&hmac, value, 32);
    zx_hmac_sha256_update(&hmac, &separator, 1);
    zx_hmac_sha256_update(&hmac, first, first_length);
    zx_hmac_sha256_update(&hmac, second, second_length);
    zx_hmac_sha256_final(&hmac, output);
}

static void update_state(zx_hmac_drbg_ctx *ctx,
                         const unsigned char *first, unsigned long first_length,
                         const unsigned char *second, unsigned long second_length) {
    unsigned char next[32];
    hmac_drbg_step(ctx->key, ctx->value, 0, first, first_length,
                   second, second_length, next);
    copy_bytes(ctx->key, next, sizeof(ctx->key));
    zx_hmac_sha256(ctx->key, sizeof(ctx->key), ctx->value, sizeof(ctx->value), next);
    copy_bytes(ctx->value, next, sizeof(ctx->value));

    if (first_length != 0 || second_length != 0) {
        hmac_drbg_step(ctx->key, ctx->value, 1, first, first_length,
                       second, second_length, next);
        copy_bytes(ctx->key, next, sizeof(ctx->key));
        zx_hmac_sha256(ctx->key, sizeof(ctx->key), ctx->value, sizeof(ctx->value), next);
        copy_bytes(ctx->value, next, sizeof(ctx->value));
    }
    wipe(next, sizeof(next));
}

void zx_hmac_drbg_clear(zx_hmac_drbg_ctx *ctx) {
    if (ctx != 0) wipe(ctx, sizeof(*ctx));
}

int zx_hmac_drbg_init_material(zx_hmac_drbg_ctx *ctx,
                               const void *entropy, unsigned long entropy_length,
                               const void *nonce, unsigned long nonce_length) {
    if (ctx == 0) return -1;
    zx_hmac_drbg_clear(ctx);
    if (entropy == 0 || entropy_length < 32 || entropy_length > 1024 ||
        (nonce_length != 0 && nonce == 0) || nonce_length > 1024) return -1;
    for (unsigned int i = 0; i < sizeof(ctx->value); ++i) ctx->value[i] = 1;
    update_state(ctx, (const unsigned char *)entropy, entropy_length,
                 (const unsigned char *)nonce, nonce_length);
    ctx->bytes_since_reseed = 0;
    ctx->ready = 1;
    return 0;
}

int zx_hmac_drbg_init(zx_hmac_drbg_ctx *ctx) {
    if (ctx == 0) return -1;
    unsigned char seed[48];
    if (zx_random(seed, sizeof(seed)) != 0) {
        wipe(seed, sizeof(seed));
        zx_hmac_drbg_clear(ctx);
        return -1;
    }
    int result = zx_hmac_drbg_init_material(ctx, seed, 32, seed + 32, 16);
    wipe(seed, sizeof(seed));
    return result;
}

int zx_hmac_drbg_reseed_material(zx_hmac_drbg_ctx *ctx,
                                 const void *entropy, unsigned long entropy_length) {
    if (ctx == 0 || !ctx->ready || entropy == 0 || entropy_length < 32 ||
        entropy_length > 1024) return -1;
    update_state(ctx, (const unsigned char *)entropy, entropy_length, 0, 0);
    ctx->bytes_since_reseed = 0;
    return 0;
}

int zx_hmac_drbg_reseed(zx_hmac_drbg_ctx *ctx) {
    if (ctx == 0 || !ctx->ready) return -1;
    unsigned char entropy[32];
    if (zx_random(entropy, sizeof(entropy)) != 0) {
        wipe(entropy, sizeof(entropy));
        zx_hmac_drbg_clear(ctx);
        return -1;
    }
    int result = zx_hmac_drbg_reseed_material(ctx, entropy, sizeof(entropy));
    wipe(entropy, sizeof(entropy));
    return result;
}

int zx_hmac_drbg_generate(zx_hmac_drbg_ctx *ctx, unsigned char *output,
                          unsigned long length) {
    if (ctx == 0 || !ctx->ready || output == 0 || length == 0 ||
        length > ZX_HMAC_DRBG_MAX_REQUEST) return -1;
    if (ctx->bytes_since_reseed > ZX_HMAC_DRBG_RESEED_BYTES - length &&
        zx_hmac_drbg_reseed(ctx) != 0) return -1;

    unsigned long written = 0;
    while (written < length) {
        unsigned char next[32];
        zx_hmac_sha256(ctx->key, sizeof(ctx->key), ctx->value, sizeof(ctx->value), next);
        copy_bytes(ctx->value, next, sizeof(ctx->value));
        unsigned long take = length - written;
        if (take > sizeof(next)) take = sizeof(next);
        copy_bytes(output + written, next, take);
        written += take;
        wipe(next, sizeof(next));
    }

    update_state(ctx, 0, 0, 0, 0);
    ctx->bytes_since_reseed += length;
    return 0;
}
