#ifndef ZX_AES_GCM_H
#define ZX_AES_GCM_H

#include "aes128.h"

typedef struct {
    zx_aes128_ctr_ctx aes;
    unsigned char h[16];
} zx_aes_gcm_ctx;

int zx_aes_gcm_init(zx_aes_gcm_ctx *ctx, const unsigned char *key,
                    unsigned int key_length);
void zx_aes_gcm_clear(zx_aes_gcm_ctx *ctx);

int zx_aes_gcm_encrypt(const zx_aes_gcm_ctx *ctx,
                       const unsigned char nonce[12],
                       const unsigned char *aad, unsigned long aad_length,
                       const unsigned char *plaintext, unsigned long length,
                       unsigned char *ciphertext, unsigned char tag[16]);

/* Returns 0 only after the 16-byte tag verifies; plaintext is untouched when
   verification fails. */
int zx_aes_gcm_decrypt(const zx_aes_gcm_ctx *ctx,
                       const unsigned char nonce[12],
                       const unsigned char *aad, unsigned long aad_length,
                       const unsigned char *ciphertext, unsigned long length,
                       unsigned char *plaintext, const unsigned char tag[16]);

#endif
