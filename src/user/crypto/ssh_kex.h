#ifndef ZX_SSH_KEX_H
#define ZX_SSH_KEX_H

#include "hmac_drbg.h"

#define ZX_SSH_KEX_HASH_SIZE 32u
#define ZX_SSH_KEX_MAX_STRING 35000u

/* Generate an ephemeral X25519 scalar and its SSH wire-format public value. */
int zx_ssh_curve25519_keypair(zx_hmac_drbg_ctx *random,
                              unsigned char private_key[32],
                              unsigned char public_key[32]);
/* Derive the X25519 shared secret; rejects the all-zero result. */
int zx_ssh_curve25519_shared(unsigned char shared_secret[32],
                             const unsigned char private_key[32],
                             const unsigned char peer_public_key[32]);

/* Compute RFC 8731 exchange hash H for curve25519-sha256. Identifications
   exclude CRLF; KEXINIT buffers include the SSH_MSG_KEXINIT message byte. */
int zx_ssh_curve25519_exchange_hash(
    unsigned char hash[ZX_SSH_KEX_HASH_SIZE],
    const unsigned char *client_identification, unsigned long client_identification_length,
    const unsigned char *server_identification, unsigned long server_identification_length,
    const unsigned char *client_kexinit, unsigned long client_kexinit_length,
    const unsigned char *server_kexinit, unsigned long server_kexinit_length,
    const unsigned char *server_host_key, unsigned long server_host_key_length,
    const unsigned char client_ephemeral[32],
    const unsigned char server_ephemeral[32],
    const unsigned char shared_secret[32]);

/* RFC 4253 key expansion. Letter must be A..F; key_length is 1..64 bytes. */
int zx_ssh_derive_key(unsigned char *output, unsigned long key_length,
                      unsigned char letter,
                      const unsigned char shared_secret[32],
                      const unsigned char exchange_hash[32],
                      const unsigned char session_id[32]);

#endif
