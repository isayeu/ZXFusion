#ifndef ZX_SHA256_H
#define ZX_SHA256_H

typedef unsigned int zx_u32;
typedef unsigned long zx_u64;

typedef struct {
    zx_u32 state[8];
    zx_u64 total_bytes;
    unsigned char block[64];
    unsigned int block_length;
} zx_sha256_ctx;

typedef struct {
    zx_sha256_ctx inner;
    zx_sha256_ctx outer;
} zx_hmac_sha256_ctx;

void zx_sha256_init(zx_sha256_ctx *ctx);
void zx_sha256_update(zx_sha256_ctx *ctx, const void *data, unsigned long length);
void zx_sha256_final(zx_sha256_ctx *ctx, unsigned char digest[32]);
void zx_sha256(const void *data, unsigned long length, unsigned char digest[32]);

void zx_hmac_sha256_init(zx_hmac_sha256_ctx *ctx, const void *key,
                         unsigned long key_length);
void zx_hmac_sha256_update(zx_hmac_sha256_ctx *ctx, const void *data,
                           unsigned long length);
void zx_hmac_sha256_final(zx_hmac_sha256_ctx *ctx, unsigned char digest[32]);
void zx_hmac_sha256(const void *key, unsigned long key_length,
                    const void *data, unsigned long data_length,
                    unsigned char digest[32]);

#endif
