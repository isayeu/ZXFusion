#include <stdio.h>
#include "ed25519.h"

static int nibble(char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    return -1;
}

static int from_hex(const char *text, unsigned char *output, unsigned int size)
{
    for (unsigned int i = 0; i < size; ++i) {
        int hi = nibble(text[i * 2]), lo = nibble(text[i * 2 + 1]);
        if (hi < 0 || lo < 0) return -1;
        output[i] = (unsigned char)((hi << 4) | lo);
    }
    return text[size * 2] == 0 ? 0 : -1;
}

static int is_hex(const unsigned char *value, unsigned int size,
                  const char *expected)
{
    static const char digits[] = "0123456789abcdef";
    for (unsigned int i = 0; i < size; ++i)
        if (digits[value[i] >> 4] != expected[i * 2] ||
            digits[value[i] & 15] != expected[i * 2 + 1]) return 0;
    return expected[size * 2] == 0;
}

int main(void)
{
    unsigned char seed[32], public_key[32], signature[64];
    static const char seed_hex[] =
        "9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60";
    static const char public_hex[] =
        "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a";
    static const char signature_hex[] =
        "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e06522490155"
        "5fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b";
    static const char seed2_hex[] =
        "4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb";
    static const char public2_hex[] =
        "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c";
    static const char signature2_hex[] =
        "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
        "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00";
    if (from_hex(seed_hex, seed, sizeof(seed)) != 0 ||
        zx_ed25519_public_from_seed(seed, public_key) != 0 ||
        !is_hex(public_key, sizeof(public_key), public_hex)) return 1;
    if (zx_ed25519_sign(seed, 0, 0, public_key, signature) != 0 ||
        !is_hex(signature, sizeof(signature), signature_hex) ||
        !is_hex(public_key, sizeof(public_key), public_hex)) return 2;
    if (zx_ed25519_verify(public_key, 0, 0, signature) != 0) return 7;
    signature[0] ^= 1;
    if (zx_ed25519_verify(public_key, 0, 0, signature) == 0) return 8;
    signature[0] ^= 1;
    if (from_hex(seed2_hex, seed, sizeof(seed)) != 0) return 3;
    if (zx_ed25519_sign(seed, (const unsigned char *)"r", 1,
                        public_key, signature) != 0) return 4;
    if (!is_hex(public_key, sizeof(public_key), public2_hex)) return 5;
    if (!is_hex(signature, sizeof(signature), signature2_hex)) return 6;
    if (zx_ed25519_verify(public_key, (const unsigned char *)"r", 1,
                          signature) != 0) return 9;
    puts("Ed25519 RFC 8032 key and empty/one-byte signature vectors OK");
    return 0;
}
