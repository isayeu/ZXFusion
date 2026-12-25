#ifndef ZX_AES128_H
#define ZX_AES128_H

typedef struct {
    unsigned char round_key[240];
    unsigned char counter[16];
    unsigned char stream[16];
    unsigned int stream_offset;
    unsigned int rounds;
} zx_aes128_ctr_ctx;

int zx_aes128_ctr_init(zx_aes128_ctr_ctx *ctx,
                       const unsigned char key[16],
                       const unsigned char iv[16]);
int zx_aes192_ctr_init(zx_aes128_ctr_ctx *ctx,
                       const unsigned char key[24],
                       const unsigned char iv[16]);
int zx_aes256_ctr_init(zx_aes128_ctr_ctx *ctx,
                       const unsigned char key[32],
                       const unsigned char iv[16]);
int zx_aes128_ctr_xor(zx_aes128_ctr_ctx *ctx,
                      unsigned char *data, unsigned long length);
void zx_aes128_ctr_clear(zx_aes128_ctr_ctx *ctx);

/* Raw single-block encryption with the key schedule already prepared by one
   of the ctr_init functions.  Used by GCM, which needs the key schedule for
   counter-mode blocks and for the GHASH subkey. */
void zx_aes_block_encrypt(const zx_aes128_ctr_ctx *ctx,
                          const unsigned char input[16],
                          unsigned char output[16]);

#endif
