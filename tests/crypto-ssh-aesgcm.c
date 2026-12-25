#include <stdio.h>
#include <string.h>

#include "ssh_aesgcm.h"

int zx_random(unsigned char *buffer, unsigned int length)
{
    for (unsigned int i = 0; i < length; ++i) buffer[i] = (unsigned char)(i * 5 + 1);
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

static int check_vector_128(const unsigned char *key, const unsigned char nonce[12],
                            const unsigned char *aad, unsigned long aad_length,
                            const unsigned char *plaintext, unsigned long length,
                            const unsigned char *ciphertext,
                            const unsigned char *tag)
{
    zx_aes_gcm_ctx ctx;
    unsigned char output[64], computed_tag[16], decoded[64];
    if (zx_aes_gcm_init(&ctx, key, 16) != 0) return -1;
    if (zx_aes_gcm_encrypt(&ctx, nonce, aad, aad_length,
                           plaintext, length, output, computed_tag) != 0) return -2;
    if (memcmp(output, ciphertext, length) != 0 ||
        memcmp(computed_tag, tag, 16) != 0) return -3;
    if (zx_aes_gcm_decrypt(&ctx, nonce, aad, aad_length,
                           ciphertext, length, decoded, tag) != 0) return -4;
    if (memcmp(decoded, plaintext, length) != 0) return -5;
    return 0;
}

int main(void)
{
    unsigned char key[32], nonce[12], plaintext[64], ciphertext[64], aad[20];
    unsigned char tag[16];
    zx_aes_gcm_ctx ctx;
    memset(key, 0, sizeof(key));
    memset(nonce, 0, sizeof(nonce));
    memset(plaintext, 0, sizeof(plaintext));
    if (zx_aes_gcm_init(&ctx, key, 16) != 0) return 1;
    if (zx_aes_gcm_encrypt(&ctx, nonce, NULL, 0, NULL, 0, NULL, tag) != 0) return 2;
    if (parse_hex("58e2fccefa7e3061367f1d57a4e7455a", tag, 16) != 0) return 3;
    if (zx_aes_gcm_encrypt(&ctx, nonce, NULL, 0, plaintext, 16,
                           ciphertext, tag) != 0 ||
        parse_hex("0388dace60b6a392f328c2b971b2fe78", ciphertext, 16) != 0 ||
        parse_hex("ab6e47d42cec13bdf53a67b21257bddf", tag, 16) != 0) return 4;

    if (parse_hex("feffe9928665731c6d6a8f9467308308", key, 16) != 0 ||
        parse_hex("cafebabefacedbaddecaf888", nonce, 12) != 0 ||
        parse_hex("d9313225f88406e5a55909c5aff5269a"
                  "86a7a9531534f7da2e4c303d8a318a72"
                  "1c3c0c95956809532fcf0e2449a6b525"
                  "b16aedf5aa0de657ba637b391aafd255", plaintext, 64) != 0 ||
        parse_hex("42831ec2217774244b7221b784d0d49c"
                  "e3aa212f2c02a4e035c17e2329aca12e"
                  "21d514b25466931c7d8f6a5aac84aa05"
                  "1ba30b396a0aac973d58e091473f5985", ciphertext, 64) != 0 ||
        parse_hex("4d5c2af327cd64a62cf35abd2ba6fab4", tag, 16) != 0) return 5;
    if (check_vector_128(key, nonce, NULL, 0, plaintext, 64, ciphertext, tag)) return 6;

    if (parse_hex("feedfacedeadbeeffeedfacedeadbeefabaddad2", aad, 20) != 0 ||
        parse_hex("42831ec2217774244b7221b784d0d49c"
                  "e3aa212f2c02a4e035c17e2329aca12e"
                  "21d514b25466931c7d8f6a5aac84aa05"
                  "1ba30b396a0aac973d58e091", ciphertext, 60) != 0 ||
        parse_hex("5bc94fbc3221a5db94fae95ae7121a47", tag, 16) != 0) return 7;
    if (check_vector_128(key, nonce, aad, 20, plaintext, 60, ciphertext, tag)) return 8;

    memset(key, 0, sizeof(key));
    memset(nonce, 0, sizeof(nonce));
    if (zx_aes_gcm_init(&ctx, key, 32) != 0 ||
        zx_aes_gcm_encrypt(&ctx, nonce, NULL, 0, NULL, 0, NULL, tag) != 0 ||
        parse_hex("530f8afbc74536b9a963b4f1c4cb738b", tag, 16) != 0) return 9;
    if (zx_aes_gcm_encrypt(&ctx, nonce, NULL, 0, plaintext, 16,
                           ciphertext, tag) != 0 ||
        parse_hex("cea7403d4d606b6e074ec5d3baf39d18", ciphertext, 16) != 0 ||
        parse_hex("d0d1c8a799996bf0265b98b5d48ab919", tag, 16) != 0) return 10;

    {
        zx_hmac_drbg_ctx random;
        zx_ssh_aesgcm_ctx sender, receiver, tampered;
        unsigned char ssh_key[32], iv[16], frame[512], copy[512];
        unsigned char payload[400], output[512];
        unsigned long output_length = 0;
        for (unsigned int i = 0; i < sizeof(ssh_key); ++i) ssh_key[i] = (unsigned char)(i * 7 + 3);
        for (unsigned int i = 0; i < sizeof(iv); ++i) iv[i] = (unsigned char)(i + 1);
        for (unsigned int i = 0; i < sizeof(payload); ++i) payload[i] = (unsigned char)(i * 3 + 1);
        if (zx_hmac_drbg_init(&random) != 0) return 11;
        if (zx_ssh_aesgcm_init(&sender, ssh_key, 32, iv) != 0 ||
            zx_ssh_aesgcm_init(&receiver, ssh_key, 32, iv) != 0) return 12;
        int first = zx_ssh_aesgcm_encode(&sender, &random, payload, 137,
                                         frame, sizeof(frame));
        if (first <= 0 || (frame[3] & 15) ||
            zx_ssh_aesgcm_frame_size(&receiver, frame, 4) != first) return 13;
        memcpy(copy, frame, (unsigned long)first);
        tampered = receiver;
        copy[first - 1] ^= 0x80;
        if (zx_ssh_aesgcm_decode(&tampered, copy, (unsigned long)first,
                                 output, sizeof(output), &output_length) >= 0) return 14;
        if (zx_ssh_aesgcm_decode(&receiver, frame, (unsigned long)first,
                                 output, sizeof(output), &output_length) != first ||
            output_length != 137 || memcmp(output, payload, 137) != 0) return 15;
        int second = zx_ssh_aesgcm_encode(&sender, &random, payload, 399,
                                          frame, sizeof(frame));
        if (second <= 0 || zx_ssh_aesgcm_decode(&receiver, frame,
                (unsigned long)second, output, sizeof(output), &output_length) != second ||
            output_length != 399 || memcmp(output, payload, 399) != 0) return 16;
        zx_ssh_aesgcm_clear(&sender);
        zx_ssh_aesgcm_clear(&receiver);
        zx_ssh_aesgcm_clear(&tampered);
        zx_hmac_drbg_clear(&random);
    }
    puts("AES-GCM NIST vectors and SSH packet round trip OK");
    return 0;
}
