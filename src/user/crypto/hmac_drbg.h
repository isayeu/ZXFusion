#ifndef ZX_HMAC_DRBG_H
#define ZX_HMAC_DRBG_H

#define ZX_HMAC_DRBG_MAX_REQUEST 65536u
#define ZX_HMAC_DRBG_RESEED_BYTES 1048576u

typedef struct {
    unsigned char key[32];
    unsigned char value[32];
    unsigned long bytes_since_reseed;
    unsigned int ready;
} zx_hmac_drbg_ctx;

/* Seed from the OS RDRAND syscall; returns -1 if entropy is unavailable. */
int zx_hmac_drbg_init(zx_hmac_drbg_ctx *ctx);
/* Deterministic seed injection for protocol test vectors and reproducible tests. */
int zx_hmac_drbg_init_material(zx_hmac_drbg_ctx *ctx,
                               const void *entropy, unsigned long entropy_length,
                               const void *nonce, unsigned long nonce_length);
int zx_hmac_drbg_reseed(zx_hmac_drbg_ctx *ctx);
int zx_hmac_drbg_reseed_material(zx_hmac_drbg_ctx *ctx,
                                 const void *entropy, unsigned long entropy_length);
/* Generates 1..65536 bytes; reseeds from the OS after each 1 MiB output. */
int zx_hmac_drbg_generate(zx_hmac_drbg_ctx *ctx, unsigned char *output,
                          unsigned long length);
void zx_hmac_drbg_clear(zx_hmac_drbg_ctx *ctx);

#endif
