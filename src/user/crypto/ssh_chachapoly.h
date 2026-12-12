#ifndef ZX_SSH_CHACHAPOLY_H
#define ZX_SSH_CHACHAPOLY_H

#include "hmac_drbg.h"

#define ZX_SSH_CHACHAPOLY_KEY_SIZE 64u
#define ZX_SSH_CHACHAPOLY_TAG_SIZE 16u
#define ZX_SSH_CHACHAPOLY_BLOCK_SIZE 8u

typedef struct {
    unsigned char key[ZX_SSH_CHACHAPOLY_KEY_SIZE];
} zx_ssh_chachapoly_ctx;

int zx_ssh_chachapoly_init(zx_ssh_chachapoly_ctx *ctx,
                           const unsigned char key[ZX_SSH_CHACHAPOLY_KEY_SIZE]);
void zx_ssh_chachapoly_clear(zx_ssh_chachapoly_ctx *ctx);

int zx_ssh_chachapoly_encode(unsigned int sequence_number,
                             const zx_ssh_chachapoly_ctx *cipher,
                             zx_hmac_drbg_ctx *random,
                             const unsigned char *payload,
                             unsigned long payload_length,
                             unsigned char *frame,
                             unsigned long frame_capacity);
int zx_ssh_chachapoly_frame_size(const zx_ssh_chachapoly_ctx *cipher,
                                 unsigned int sequence_number,
                                 const unsigned char *frame,
                                 unsigned long frame_length);
int zx_ssh_chachapoly_decode(unsigned int sequence_number,
                             const zx_ssh_chachapoly_ctx *cipher,
                             unsigned char *frame,
                             unsigned long frame_length,
                             unsigned char *payload,
                             unsigned long payload_capacity,
                             unsigned long *payload_length);

/* Exposed for RFC 8439 primitive vectors and embedded protocol testing. */
void zx_chacha20_xor(const unsigned char key[32], const unsigned char nonce[8],
                     unsigned long long counter, unsigned char *data,
                     unsigned long length);
void zx_poly1305_auth(unsigned char tag[16], const unsigned char *message,
                      unsigned long length, const unsigned char key[32]);

#endif
