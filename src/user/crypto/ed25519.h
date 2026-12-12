#ifndef ZX_ED25519_H
#define ZX_ED25519_H

/* RFC 8032 Ed25519 using a 32-byte seed and detached 64-byte signatures. */
int zx_ed25519_public_from_seed(const unsigned char seed[32],
                               unsigned char public_key[32]);
int zx_ed25519_sign(const unsigned char seed[32],
                    const unsigned char *message, unsigned long message_length,
                    unsigned char public_key[32],
                    unsigned char signature[64]);
int zx_ed25519_verify(const unsigned char public_key[32],
                      const unsigned char *message, unsigned long message_length,
                      const unsigned char signature[64]);

#endif
