#include <stdio.h>
#include <string.h>

#include "ssh_packet.h"

int zx_random(unsigned char *buffer, unsigned int length)
{
    (void)buffer;
    (void)length;
    return -1;
}

static int parse_hex(const char *text, unsigned char *output,
                     unsigned long output_length)
{
    for (unsigned long i = 0; i < output_length; ++i) {
        unsigned char high = (unsigned char)text[i * 2];
        unsigned char low = (unsigned char)text[i * 2 + 1];
        high = (unsigned char)(high >= '0' && high <= '9' ? high - '0' :
               high >= 'a' && high <= 'f' ? high - 'a' + 10 : 255);
        low = (unsigned char)(low >= '0' && low <= '9' ? low - '0' :
              low >= 'a' && low <= 'f' ? low - 'a' + 10 : 255);
        if (high > 15 || low > 15) return -1;
        output[i] = (unsigned char)((high << 4) | low);
    }
    return text[output_length * 2] == '\0' ? 0 : -1;
}

int main(void)
{
    static const char *plain_hex[] = {
        "6bc1bee22e409f96e93d7e117393172a",
        "ae2d8a571e03ac9c9eb76fac45af8e51",
        "30c81c46a35ce411e5fbc1191a0a52ef",
        "f69f2445df4f9b17ad2b417be66c3710"
    };
    static const char *cipher_hex[] = {
        "874d6191b620e3261bef6864990db6ce",
        "9806f66b7970fdff8617187bb9fffdff",
        "5ae4df3edbd5d35e5b4f09020db03eab",
        "1e031dda2fbe03d1792170a0f3009cee"
    };
    static const char *aes256_cipher_hex[] = {
        "601ec313775789a5b7a7f504bbf3d228",
        "f443e3ca4d62b59aca84e990cacaf5c5",
        "2b0930daa23de94ce87017ba2d84988d",
        "dfc9c58db67aada613c2dd08457941a6"
    };
    static const char *aes192_cipher_hex[] = {
        "1abc932417521ca24f2b0459fe7e6e0b",
        "090339ec0aa6faefd5ccc2c6f4ce8e94",
        "1e36b26bd1ebc670d1bd1d665620abf7",
        "4f78a7f6d29809585a97daec58c6b050"
    };
    unsigned char key[16], iv[16], block[64], expected[64];
    unsigned char key192[24], key256[32];
    zx_aes128_ctr_ctx aes;
    if (parse_hex("2b7e151628aed2a6abf7158809cf4f3c", key, sizeof(key)) != 0 ||
        parse_hex("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff", iv, sizeof(iv)) != 0)
        return 1;
    for (unsigned int i = 0; i < 4; ++i) {
        if (parse_hex(plain_hex[i], block + i * 16, 16) != 0 ||
            parse_hex(cipher_hex[i], expected + i * 16, 16) != 0) return 2;
    }
    if (zx_aes128_ctr_init(&aes, key, iv) != 0 ||
        zx_aes128_ctr_xor(&aes, block, 5) != 0 ||
        zx_aes128_ctr_xor(&aes, block + 5, 59) != 0 ||
        memcmp(block, expected, sizeof(block)) != 0) return 3;

    if (parse_hex("603deb1015ca71be2b73aef0857d7781"
                  "1f352c073b6108d72d9810a30914dff4",
                  key256, sizeof(key256)) != 0) return 12;
    if (parse_hex("8e73b0f7da0e6452c810f32b809079e5"
                  "62f8ead2522c6b7b", key192, sizeof(key192)) != 0)
        return 21;
    for (unsigned int i = 0; i < 4; ++i) {
        if (parse_hex(plain_hex[i], block + i * 16, 16) != 0 ||
            parse_hex(aes192_cipher_hex[i], expected + i * 16, 16) != 0)
            return 22;
    }
    if (zx_aes192_ctr_init(&aes, key192, iv) != 0 ||
        zx_aes128_ctr_xor(&aes, block, 11) != 0 ||
        zx_aes128_ctr_xor(&aes, block + 11, 53) != 0 ||
        memcmp(block, expected, sizeof(block)) != 0) return 23;
    for (unsigned int i = 0; i < 4; ++i) {
        if (parse_hex(plain_hex[i], block + i * 16, 16) != 0 ||
            parse_hex(aes256_cipher_hex[i], expected + i * 16, 16) != 0)
            return 13;
    }
    if (zx_aes256_ctr_init(&aes, key256, iv) != 0 ||
        zx_aes128_ctr_xor(&aes, block, 19) != 0 ||
        zx_aes128_ctr_xor(&aes, block + 19, 45) != 0 ||
        memcmp(block, expected, sizeof(block)) != 0) return 14;

    {
        static const unsigned char seed[32] = {
            0x11,0x3a,0x9f,0x62,0x88,0x42,0x55,0xa7,
            0xd1,0x03,0x2e,0x7b,0x44,0x90,0xfc,0x31,
            0x5d,0xb0,0x6a,0xe2,0x29,0x71,0x48,0xc3,
            0x97,0x14,0x80,0x5a,0x36,0xee,0x02,0xb9
        };
        static const unsigned char nonce[] = "packet test nonce";
        static const unsigned char message[] = "SSH encrypted transport packet";
        unsigned char mac_key[32], frame[256], decoded[64], bad_frame[256];
        unsigned char mac_key512[64];
        unsigned long decoded_length = 0;
        unsigned int frame_length;
        zx_hmac_drbg_ctx random;
        zx_aes128_ctr_ctx tx, rx, tx_bad, rx_bad, rx_sequence, before;
        zx_aes128_ctr_ctx tx256, rx256;

        for (unsigned int i = 0; i < sizeof(mac_key); ++i)
            mac_key[i] = (unsigned char)(0x80 + i);
        for (unsigned int i = 0; i < sizeof(mac_key512); ++i)
            mac_key512[i] = (unsigned char)(0x20 + i);
        if (zx_hmac_drbg_init_material(&random, seed, sizeof(seed),
                                       nonce, sizeof(nonce) - 1) != 0 ||
            zx_aes128_ctr_init(&tx, key, iv) != 0 ||
            zx_aes128_ctr_init(&rx, key, iv) != 0 ||
            zx_aes128_ctr_init(&tx_bad, key, iv) != 0 ||
            zx_aes128_ctr_init(&rx_bad, key, iv) != 0 ||
            zx_aes128_ctr_init(&rx_sequence, key, iv) != 0) return 4;
        frame_length = (unsigned int)zx_ssh_packet_encode_aes128_ctr(
            7, &tx, mac_key, &random, message, sizeof(message) - 1,
            frame, sizeof(frame));
        if (frame_length < 48 || frame_length > sizeof(frame)) return 5;
        before = rx;
        if (zx_ssh_packet_decode_aes128_ctr(
                7, &rx, mac_key, frame, 16, decoded, sizeof(decoded),
                &decoded_length) != 0 || memcmp(&rx, &before, sizeof(rx)) != 0)
            return 6;
        if (zx_ssh_packet_decode_aes128_ctr(
                7, &rx, mac_key, frame, frame_length, decoded, sizeof(decoded),
                &decoded_length) != (int)frame_length ||
            decoded_length != sizeof(message) - 1 ||
            memcmp(decoded, message, decoded_length) != 0) return 7;

        if (zx_hmac_drbg_init_material(&random, seed, sizeof(seed),
                                       nonce, sizeof(nonce) - 1) != 0 ||
            zx_aes256_ctr_init(&tx256, key256, iv) != 0 ||
            zx_aes256_ctr_init(&rx256, key256, iv) != 0) return 15;
        frame_length = (unsigned int)zx_ssh_packet_encode_aes128_ctr(
            3, &tx256, mac_key, &random, message, sizeof(message) - 1,
            frame, sizeof(frame));
        if (frame_length < 48 || frame_length > sizeof(frame) ||
            zx_ssh_packet_decode_aes128_ctr(
                3, &rx256, mac_key, frame, frame_length, decoded,
                sizeof(decoded), &decoded_length) != (int)frame_length ||
            decoded_length != sizeof(message) - 1 ||
            memcmp(decoded, message, decoded_length) != 0) return 16;

        if (zx_hmac_drbg_init_material(&random, seed, sizeof(seed),
                                       nonce, sizeof(nonce) - 1) != 0) return 8;

        if (zx_hmac_drbg_init_material(&random, seed, sizeof(seed),
                                       nonce, sizeof(nonce) - 1) != 0 ||
            zx_aes128_ctr_init(&tx, key, iv) != 0 ||
            zx_aes128_ctr_init(&rx, key, iv) != 0) return 17;
        frame_length = (unsigned int)zx_ssh_packet_encode_aes_ctr(
            9, &tx, ZX_SSH_MAC_SHA512, mac_key512, &random, message,
            sizeof(message) - 1, frame, sizeof(frame));
        if (frame_length < 80 || frame_length > sizeof(frame) ||
            zx_ssh_packet_aes_ctr_frame_size(&rx, ZX_SSH_MAC_SHA512, frame,
                16) != (int)frame_length ||
            zx_ssh_packet_aes_ctr_frame_size(&rx, ZX_SSH_MAC_SHA512, frame,
                frame_length) != (int)frame_length ||
            zx_ssh_packet_decode_aes_ctr(9, &rx, ZX_SSH_MAC_SHA512,
                mac_key512, frame, frame_length, decoded, sizeof(decoded),
                &decoded_length) != (int)frame_length ||
            decoded_length != sizeof(message) - 1 ||
            memcmp(decoded, message, decoded_length) != 0) return 18;

        if (zx_aes128_ctr_init(&rx_bad, key, iv) != 0) return 19;
        frame[frame_length - 1] ^= 0x40;
        if (zx_ssh_packet_decode_aes_ctr(9, &rx_bad, ZX_SSH_MAC_SHA512,
                mac_key512, frame, frame_length, decoded, sizeof(decoded),
                &decoded_length) != ZX_SSH_PACKET_INVALID) return 20;

        for (unsigned int etm_index = 0; etm_index < 2; ++etm_index) {
            unsigned int algorithm = etm_index ? ZX_SSH_MAC_SHA512_ETM :
                                                  ZX_SSH_MAC_SHA256_ETM;
            const unsigned char *etm_key = etm_index ? mac_key512 : mac_key;
            if (zx_hmac_drbg_init_material(&random, seed, sizeof(seed),
                                           nonce, sizeof(nonce) - 1) != 0 ||
                zx_aes128_ctr_init(&tx, key, iv) != 0 ||
                zx_aes128_ctr_init(&rx, key, iv) != 0 ||
                zx_aes128_ctr_init(&rx_bad, key, iv) != 0) return 24;
            frame_length = (unsigned int)zx_ssh_packet_encode_aes_ctr(
                11 + etm_index, &tx, algorithm, etm_key, &random, message,
                sizeof(message) - 1, frame, sizeof(frame));
            if (frame_length < (etm_index ? 80 : 48) ||
                frame_length > sizeof(frame) ||
                zx_ssh_packet_aes_ctr_frame_size(&rx, algorithm, frame, 3) != 0 ||
                zx_ssh_packet_aes_ctr_frame_size(&rx, algorithm, frame, 4) !=
                    (int)frame_length ||
                zx_ssh_packet_decode_aes_ctr(11 + etm_index, &rx, algorithm,
                    etm_key, frame, frame_length, decoded, sizeof(decoded),
                    &decoded_length) != (int)frame_length ||
                decoded_length != sizeof(message) - 1 ||
                memcmp(decoded, message, decoded_length) != 0) return 25;
            frame[frame_length - 1] ^= 0x20;
            if (zx_ssh_packet_decode_aes_ctr(11 + etm_index, &rx_bad, algorithm,
                    etm_key, frame, frame_length, decoded, sizeof(decoded),
                    &decoded_length) != ZX_SSH_PACKET_INVALID) return 26;
        }

        frame_length = (unsigned int)zx_ssh_packet_encode_aes128_ctr(
            0, &tx_bad, mac_key, &random, message, sizeof(message) - 1,
            bad_frame, sizeof(bad_frame));
        if (frame_length < 48 || frame_length > sizeof(bad_frame)) return 9;
        if (zx_ssh_packet_decode_aes128_ctr(
                1, &rx_sequence, mac_key, bad_frame, frame_length, decoded,
                sizeof(decoded), &decoded_length) != ZX_SSH_PACKET_INVALID)
            return 10;
        bad_frame[frame_length - 1] ^= 0x80;
        if (zx_ssh_packet_decode_aes128_ctr(
                0, &rx_bad, mac_key, bad_frame, frame_length, decoded,
                sizeof(decoded), &decoded_length) != ZX_SSH_PACKET_INVALID)
            return 11;
    }

    puts("AES-128/192/256-CTR vectors and SSH standard/EtM packet MAC checks OK");
    return 0;
}
