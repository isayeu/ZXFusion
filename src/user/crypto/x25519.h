#ifndef ZX_X25519_H
#define ZX_X25519_H

/* RFC 7748 X25519. Inputs and output are 32-byte little-endian values.
   Returns 0 on success, or -1 for invalid pointers or an all-zero shared key. */
int zx_x25519(unsigned char output[32],
              const unsigned char scalar[32],
              const unsigned char point[32]);

#endif
