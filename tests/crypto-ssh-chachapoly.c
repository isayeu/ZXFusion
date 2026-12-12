#include <stdio.h>
#include <string.h>

#include "ssh_chachapoly.h"

int zx_random(unsigned char *buffer, unsigned int length)
{
    static unsigned int counter;
    for (unsigned int i = 0; i < length; ++i) buffer[i] = (unsigned char)(++counter);
    return 0;
}

static int parse_hex(const char *text, unsigned char *out, unsigned long length)
{
    for (unsigned long i = 0; i < length; ++i) {
        unsigned char a = (unsigned char)text[2 * i];
        unsigned char b = (unsigned char)text[2 * i + 1];
        a = (unsigned char)(a >= '0' && a <= '9' ? a - '0' : a - 'a' + 10);
        b = (unsigned char)(b >= '0' && b <= '9' ? b - '0' : b - 'a' + 10);
        if (a > 15 || b > 15) return -1;
        out[i] = (unsigned char)((a << 4) | b);
    }
    return text[2 * length] ? -1 : 0;
}

int main(void)
{
    unsigned char zero_key[32] = {0}, zero_nonce[8] = {0}, stream[64] = {0};
    unsigned char expected[64], poly_key[32], tag[16], tag_expected[16];
    if (parse_hex("76b8e0ada0f13d90405d6ae55386bd28"
                  "bdd219b8a08ded1aa836efcc8b770dc7"
                  "da41597c5157488d7724e03fb8d84a37"
                  "6a43b8f41518a11cc387b669b2ee6586", expected, 64)) return 1;
    zx_chacha20_xor(zero_key, zero_nonce, 0, stream, sizeof(stream));
    if (memcmp(stream, expected, sizeof(stream))) return 2;

    if (parse_hex("85d6be7857556d337f4452fe42d506a8"
                  "0103808afb0db2fd4abff6af4149f51b", poly_key, 32) ||
        parse_hex("a8061dc1305136c6c22b8baf0c0127a9", tag_expected, 16)) return 3;
    static const unsigned char message[] = "Cryptographic Forum Research Group";
    zx_poly1305_auth(tag, message, sizeof(message) - 1, poly_key);
    if (memcmp(tag, tag_expected, sizeof(tag))) return 4;

    {
        zx_hmac_drbg_ctx random;
        zx_ssh_chachapoly_ctx cipher;
        unsigned char key[64], frame[512], decoded[256];
        static const unsigned char payload[] = "SSH chacha20-poly1305 packet round trip";
        unsigned long decoded_length = 0;
        for (unsigned int i = 0; i < sizeof(key); ++i) key[i] = (unsigned char)i;
        if (zx_hmac_drbg_init(&random) || zx_ssh_chachapoly_init(&cipher, key)) return 5;
        int frame_length = zx_ssh_chachapoly_encode(7, &cipher, &random,
            payload, sizeof(payload) - 1, frame, sizeof(frame));
        if (frame_length <= 0 || zx_ssh_chachapoly_frame_size(&cipher, 7,
                frame, 4) != frame_length ||
            zx_ssh_chachapoly_decode(7, &cipher, frame, (unsigned long)frame_length,
                decoded, sizeof(decoded), &decoded_length) != frame_length ||
            decoded_length != sizeof(payload) - 1 ||
            memcmp(decoded, payload, decoded_length)) return 6;
        frame[frame_length - 1] ^= 0x80;
        if (zx_ssh_chachapoly_decode(7, &cipher, frame,
                (unsigned long)frame_length, decoded, sizeof(decoded),
                &decoded_length) >= 0) return 7;
        {
            static const unsigned char newkeys[] = {21};
            frame_length = zx_ssh_chachapoly_encode(8, &cipher, &random,
                newkeys, sizeof(newkeys), frame, sizeof(frame));
            if (frame_length != 28 ||
                zx_ssh_chachapoly_frame_size(&cipher, 8, frame, 4) != frame_length ||
                zx_ssh_chachapoly_decode(8, &cipher, frame,
                    (unsigned long)frame_length, decoded, sizeof(decoded),
                    &decoded_length) != frame_length || decoded_length != 1 ||
                decoded[0] != 21) return 8;
        }
        zx_ssh_chachapoly_clear(&cipher);
        zx_hmac_drbg_clear(&random);
    }
    puts("SSH ChaCha20/Poly1305 RFC vectors, authenticated packet round trip OK");
    return 0;
}
