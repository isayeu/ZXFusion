#ifndef ZX_SSH_AESGCM_H
#define ZX_SSH_AESGCM_H

#include "aes_gcm.h"
#include "hmac_drbg.h"

#define ZX_SSH_AESGCM_TAG_SIZE 16u
#define ZX_SSH_AESGCM_BLOCK_SIZE 16u

typedef struct {
    zx_aes_gcm_ctx gcm;
    unsigned char nonce[12];
} zx_ssh_aesgcm_ctx;

int zx_ssh_aesgcm_init(zx_ssh_aesgcm_ctx *ctx, const unsigned char *key,
                       unsigned int key_length, const unsigned char iv[16]);
void zx_ssh_aesgcm_clear(zx_ssh_aesgcm_ctx *ctx);

int zx_ssh_aesgcm_encode(zx_ssh_aesgcm_ctx *ctx, zx_hmac_drbg_ctx *random,
                         const unsigned char *payload,
                         unsigned long payload_length,
                         unsigned char *frame, unsigned long frame_capacity);
int zx_ssh_aesgcm_frame_size(const zx_ssh_aesgcm_ctx *ctx,
                             const unsigned char *frame,
                             unsigned long frame_length);
int zx_ssh_aesgcm_decode(zx_ssh_aesgcm_ctx *ctx, unsigned char *frame,
                         unsigned long frame_length, unsigned char *payload,
                         unsigned long payload_capacity,
                         unsigned long *payload_length);

#endif
