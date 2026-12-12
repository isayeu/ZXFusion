#ifndef ZX_SHA512_H
#define ZX_SHA512_H

typedef struct {
    unsigned long long state[8];
    unsigned long long total_bytes_low;
    unsigned long long total_bytes_high;
    unsigned char block[128];
    unsigned int block_used;
} zx_sha512_ctx;

typedef struct {
    zx_sha512_ctx inner;
    zx_sha512_ctx outer;
} zx_hmac_sha512_ctx;

void zx_sha512_init(zx_sha512_ctx *ctx);
void zx_sha512_update(zx_sha512_ctx *ctx, const void *data,
                      unsigned long length);
void zx_sha512_final(zx_sha512_ctx *ctx, unsigned char digest[64]);
void zx_sha512_digest(const void *data, unsigned long length,
                      unsigned char digest[64]);
void zx_hmac_sha512_init(zx_hmac_sha512_ctx *ctx, const void *key,
                         unsigned long key_length);
void zx_hmac_sha512_update(zx_hmac_sha512_ctx *ctx, const void *data,
                           unsigned long length);
void zx_hmac_sha512_final(zx_hmac_sha512_ctx *ctx, unsigned char mac[64]);
void zx_hmac_sha512(const void *key, unsigned long key_length,
                    const void *data, unsigned long length,
                    unsigned char mac[64]);

#endif
