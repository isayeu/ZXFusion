#include "ssh_packet.h"
#include "sha256.h"
#include "sha512.h"

static void store_u32_be(unsigned char *out, unsigned int value)
{
    out[0] = (unsigned char)(value >> 24);
    out[1] = (unsigned char)(value >> 16);
    out[2] = (unsigned char)(value >> 8);
    out[3] = (unsigned char)value;
}

static unsigned int load_u32_be(const unsigned char *in)
{
    return ((unsigned int)in[0] << 24) |
           ((unsigned int)in[1] << 16) |
           ((unsigned int)in[2] << 8) |
           (unsigned int)in[3];
}

static int valid_block_size(unsigned int block_size)
{
    return block_size >= 8 && block_size <= 128;
}

static unsigned int mac_size(unsigned int algorithm)
{
    if (algorithm == ZX_SSH_MAC_SHA256 ||
        algorithm == ZX_SSH_MAC_SHA256_ETM) return 32;
    if (algorithm == ZX_SSH_MAC_SHA512 ||
        algorithm == ZX_SSH_MAC_SHA512_ETM) return 64;
    return 0;
}

static int mac_is_etm(unsigned int algorithm)
{
    return algorithm == ZX_SSH_MAC_SHA256_ETM ||
           algorithm == ZX_SSH_MAC_SHA512_ETM;
}

static unsigned int mac_hash(unsigned int algorithm)
{
    return (algorithm == ZX_SSH_MAC_SHA256 ||
            algorithm == ZX_SSH_MAC_SHA256_ETM) ?
           ZX_SSH_MAC_SHA256 : ZX_SSH_MAC_SHA512;
}

static void packet_mac(unsigned int sequence_number,
                       unsigned int algorithm,
                       const unsigned char *mac_key,
                       const unsigned char *packet,
                       unsigned long packet_length,
                       unsigned char mac[ZX_SSH_MAC_MAX_SIZE])
{
    unsigned char sequence[4];
    store_u32_be(sequence, sequence_number);
    if (mac_hash(algorithm) == ZX_SSH_MAC_SHA256) {
        zx_hmac_sha256_ctx ctx;
        zx_hmac_sha256_init(&ctx, mac_key, 32);
        zx_hmac_sha256_update(&ctx, sequence, sizeof(sequence));
        zx_hmac_sha256_update(&ctx, packet, packet_length);
        zx_hmac_sha256_final(&ctx, mac);
    } else {
        zx_hmac_sha512_ctx ctx;
        zx_hmac_sha512_init(&ctx, mac_key, 64);
        zx_hmac_sha512_update(&ctx, sequence, sizeof(sequence));
        zx_hmac_sha512_update(&ctx, packet, packet_length);
        zx_hmac_sha512_final(&ctx, mac);
    }
}

static int constant_time_equal(const unsigned char *left,
                               const unsigned char *right,
                               unsigned long length)
{
    unsigned int difference = 0;
    unsigned long i;

    for (i = 0; i < length; ++i)
        difference |= (unsigned int)(left[i] ^ right[i]);
    return difference == 0;
}

static int packet_encode(unsigned int sequence_number,
                         const unsigned char *mac_key,
                         unsigned int mac_algorithm,
                         unsigned int block_size,
                         zx_hmac_drbg_ctx *random,
                         const unsigned char *payload,
                         unsigned long payload_length,
                         unsigned char *frame,
                         unsigned long frame_capacity)
{
    unsigned int alignment;
    unsigned long packet_length;
    unsigned long padding_length;
    unsigned long total_length;
    unsigned long base_length;
    unsigned char mac[ZX_SSH_MAC_MAX_SIZE];
    unsigned int mac_length = mac_size(mac_algorithm);

    if ((mac_algorithm && !mac_length) || (mac_length && !mac_key) || !random || !payload || !payload_length || !frame ||
        !valid_block_size(block_size) ||
        payload_length > ZX_SSH_PACKET_MAX_PAYLOAD)
        return ZX_SSH_PACKET_INVALID;

    alignment = block_size < 8 ? 8 : block_size;
    base_length = (mac_is_etm(mac_algorithm) ? 1 : 5) + payload_length;
    padding_length = (alignment - (base_length % alignment)) % alignment;
    if (padding_length < 4)
        padding_length += alignment;
    if (padding_length > 255)
        return ZX_SSH_PACKET_INVALID;

    packet_length = 1 + payload_length + padding_length;
    total_length = 4 + packet_length + mac_length;
    if (packet_length > 0xffffffffUL || total_length > ZX_SSH_PACKET_MAX_FRAME ||
        total_length > frame_capacity)
        return ZX_SSH_PACKET_INVALID;

    store_u32_be(frame, (unsigned int)packet_length);
    frame[4] = (unsigned char)padding_length;
    {
        unsigned long i;
        for (i = 0; i < payload_length; ++i)
            frame[5 + i] = payload[i];
    }
    if (zx_hmac_drbg_generate(random, frame + 5 + payload_length,
                              padding_length) != 0)
        return ZX_SSH_PACKET_INVALID;

    if (mac_length && !mac_is_etm(mac_algorithm)) {
        packet_mac(sequence_number, mac_algorithm, mac_key, frame, 4 + packet_length, mac);
    {
        unsigned long i;
        for (i = 0; i < mac_length; ++i)
            frame[4 + packet_length + i] = mac[i];
    }
    }
    return (int)total_length;
}

int zx_ssh_packet_encode(unsigned int sequence_number,
                         const unsigned char mac_key[32],
                         unsigned int block_size,
                         zx_hmac_drbg_ctx *random,
                         const unsigned char *payload,
                         unsigned long payload_length,
                         unsigned char *frame,
                         unsigned long frame_capacity)
{
    return packet_encode(sequence_number, mac_key, ZX_SSH_MAC_SHA256, block_size,
                         random, payload, payload_length, frame, frame_capacity);
}

int zx_ssh_packet_encode_clear(unsigned int block_size,
                               zx_hmac_drbg_ctx *random,
                               const unsigned char *payload,
                               unsigned long payload_length,
                               unsigned char *frame,
                               unsigned long frame_capacity)
{
    return packet_encode(0, 0, 0, block_size, random, payload, payload_length,
                         frame, frame_capacity);
}

static int packet_decode(unsigned int sequence_number,
                         const unsigned char *mac_key,
                         unsigned int mac_algorithm,
                         unsigned int block_size,
                         int etm_alignment,
                         const unsigned char *frame,
                         unsigned long frame_length,
                         unsigned char *payload,
                         unsigned long payload_capacity,
                         unsigned long *payload_length)
{
    unsigned int alignment;
    unsigned long packet_length;
    unsigned long total_length;
    unsigned long padding_length;
    unsigned long decoded_payload_length;
    unsigned char expected_mac[ZX_SSH_MAC_MAX_SIZE];
    unsigned int mac_length = mac_size(mac_algorithm);

    if (payload_length)
        *payload_length = 0;
    if ((mac_algorithm && !mac_length) || (mac_length && !mac_key) || !frame || !payload || !payload_length ||
        !valid_block_size(block_size))
        return ZX_SSH_PACKET_INVALID;
    if (frame_length < 4)
        return 0;

    packet_length = load_u32_be(frame);
    if (packet_length < 5 || packet_length > ZX_SSH_PACKET_MAX_FRAME - 4 - mac_length)
        return ZX_SSH_PACKET_INVALID;

    alignment = block_size < 8 ? 8 : block_size;
    total_length = 4 + packet_length + mac_length;
    if ((packet_length + (etm_alignment ? 0u : 4u)) % alignment != 0 ||
        total_length > ZX_SSH_PACKET_MAX_FRAME)
        return ZX_SSH_PACKET_INVALID;
    if (frame_length < total_length)
        return 0;

    padding_length = frame[4];
    if (padding_length < 4 || padding_length > 255 ||
        packet_length <= 1 + padding_length)
        return ZX_SSH_PACKET_INVALID;
    decoded_payload_length = packet_length - 1 - padding_length;
    if (!decoded_payload_length || decoded_payload_length > ZX_SSH_PACKET_MAX_PAYLOAD)
        return ZX_SSH_PACKET_INVALID;

    if (mac_length) {
        packet_mac(sequence_number, mac_algorithm, mac_key, frame, 4 + packet_length, expected_mac);
        if (!constant_time_equal(expected_mac, frame + 4 + packet_length,
                                 mac_length))
            return ZX_SSH_PACKET_INVALID;
    }
    if (decoded_payload_length > payload_capacity)
        return ZX_SSH_PACKET_NO_SPACE;

    {
        unsigned long i;
        for (i = 0; i < decoded_payload_length; ++i)
            payload[i] = frame[5 + i];
    }
    *payload_length = decoded_payload_length;
    return (int)total_length;
}

int zx_ssh_packet_decode(unsigned int sequence_number,
                         const unsigned char mac_key[32],
                         unsigned int block_size,
                         const unsigned char *frame,
                         unsigned long frame_length,
                         unsigned char *payload,
                         unsigned long payload_capacity,
                         unsigned long *payload_length)
{
    return packet_decode(sequence_number, mac_key, ZX_SSH_MAC_SHA256, block_size, 0,
                         frame, frame_length, payload, payload_capacity,
                         payload_length);
}

int zx_ssh_packet_decode_clear(unsigned int block_size,
                               const unsigned char *frame,
                               unsigned long frame_length,
                               unsigned char *payload,
                               unsigned long payload_capacity,
                               unsigned long *payload_length)
{
    return packet_decode(0, 0, 0, block_size, 0, frame, frame_length, payload,
                         payload_capacity, payload_length);
}

int zx_ssh_packet_encode_aes_ctr(unsigned int sequence_number,
                                    zx_aes128_ctr_ctx *cipher,
                                    unsigned int mac_algorithm,
                                    const unsigned char *mac_key,
                                    zx_hmac_drbg_ctx *random,
                                    const unsigned char *payload,
                                    unsigned long payload_length,
                                    unsigned char *frame,
                                    unsigned long frame_capacity)
{
    int total_length;
    unsigned long encrypted_length;
    unsigned int length = mac_size(mac_algorithm);
    if (!cipher || !mac_key || !length) return ZX_SSH_PACKET_INVALID;
    total_length = packet_encode(sequence_number, mac_key, mac_algorithm, 16,
                                 random, payload, payload_length, frame,
                                 frame_capacity);
    if (total_length < 0) return total_length;
    if (mac_is_etm(mac_algorithm)) {
        unsigned long packet_length = (unsigned long)total_length - 4 - length;
        if (zx_aes128_ctr_xor(cipher, frame + 4, packet_length) != 0)
            return ZX_SSH_PACKET_INVALID;
        packet_mac(sequence_number, mac_algorithm, mac_key, frame,
                   4 + packet_length, frame + 4 + packet_length);
        return total_length;
    }
    encrypted_length = (unsigned long)total_length - length;
    if (zx_aes128_ctr_xor(cipher, frame, encrypted_length) != 0)
        return ZX_SSH_PACKET_INVALID;
    return total_length;
}

int zx_ssh_packet_encode_aes128_ctr(unsigned int sequence_number,
                                    zx_aes128_ctr_ctx *cipher,
                                    const unsigned char mac_key[32],
                                    zx_hmac_drbg_ctx *random,
                                    const unsigned char *payload,
                                    unsigned long payload_length,
                                    unsigned char *frame,
                                    unsigned long frame_capacity)
{
    return zx_ssh_packet_encode_aes_ctr(sequence_number, cipher,
        ZX_SSH_MAC_SHA256, mac_key, random, payload, payload_length, frame,
        frame_capacity);
}

int zx_ssh_packet_decode_aes_ctr(unsigned int sequence_number,
                                    zx_aes128_ctr_ctx *cipher,
                                    unsigned int mac_algorithm,
                                    const unsigned char *mac_key,
                                    unsigned char *frame,
                                    unsigned long frame_length,
                                    unsigned char *payload,
                                    unsigned long payload_capacity,
                                    unsigned long *payload_length)
{
    zx_aes128_ctr_ctx preview;
    unsigned char first_block[16];
    unsigned long packet_length, encrypted_length, total_length;
    unsigned int length = mac_size(mac_algorithm);
    int result;

    if (payload_length) *payload_length = 0;
    if (!cipher || !mac_key || !length || !frame || !payload || !payload_length)
        return ZX_SSH_PACKET_INVALID;
    if (mac_is_etm(mac_algorithm)) {
        zx_aes128_ctr_ctx next_cipher;
        unsigned char expected_mac[ZX_SSH_MAC_MAX_SIZE];
        if (frame_length < 4) return 0;
        packet_length = load_u32_be(frame);
        if (packet_length < 16 ||
            packet_length > ZX_SSH_PACKET_MAX_FRAME - 4 - length ||
            (packet_length & 15u) != 0)
            return ZX_SSH_PACKET_INVALID;
        encrypted_length = packet_length;
        total_length = encrypted_length + 4 + length;
        if (total_length > ZX_SSH_PACKET_MAX_FRAME)
            return ZX_SSH_PACKET_INVALID;
        if (frame_length < total_length) return 0;
        packet_mac(sequence_number, mac_algorithm, mac_key, frame,
                   4 + encrypted_length, expected_mac);
        if (!constant_time_equal(expected_mac, frame + 4 + encrypted_length,
                                 length))
            return ZX_SSH_PACKET_INVALID;
        next_cipher = *cipher;
        if (zx_aes128_ctr_xor(&next_cipher, frame + 4, encrypted_length) != 0) {
            zx_aes128_ctr_clear(&next_cipher);
            return ZX_SSH_PACKET_INVALID;
        }
        result = packet_decode(sequence_number, 0, 0, 16, 1, frame,
                               4 + encrypted_length, payload,
                               payload_capacity, payload_length);
        if (result >= 0) {
            *cipher = next_cipher;
            result += (int)length;
        }
        zx_aes128_ctr_clear(&next_cipher);
        return result;
    }
    /* AES-CTR hides packet_length. Peek with a cloned state so incomplete
       input never advances the live stream cipher. */
    if (frame_length < sizeof(first_block)) return 0;
    preview = *cipher;
    for (unsigned int i = 0; i < sizeof(first_block); ++i)
        first_block[i] = frame[i];
    if (zx_aes128_ctr_xor(&preview, first_block, sizeof(first_block)) != 0)
        return ZX_SSH_PACKET_INVALID;
    packet_length = load_u32_be(first_block);
    if (packet_length < 12 ||
        packet_length > ZX_SSH_PACKET_MAX_FRAME - 4 - length)
        return ZX_SSH_PACKET_INVALID;
    encrypted_length = 4 + packet_length;
    total_length = encrypted_length + length;
    if ((encrypted_length & 15u) != 0 || total_length > ZX_SSH_PACKET_MAX_FRAME)
        return ZX_SSH_PACKET_INVALID;
    if (frame_length < total_length) return 0;

    if (zx_aes128_ctr_xor(cipher, frame, encrypted_length) != 0)
        return ZX_SSH_PACKET_INVALID;
    result = packet_decode(sequence_number, mac_key, mac_algorithm, 16,
                           mac_is_etm(mac_algorithm),
                           frame, total_length, payload, payload_capacity,
                           payload_length);
    return result;
}

int zx_ssh_packet_decode_aes128_ctr(unsigned int sequence_number,
                                    zx_aes128_ctr_ctx *cipher,
                                    const unsigned char mac_key[32],
                                    unsigned char *frame,
                                    unsigned long frame_length,
                                    unsigned char *payload,
                                    unsigned long payload_capacity,
                                    unsigned long *payload_length)
{
    return zx_ssh_packet_decode_aes_ctr(sequence_number, cipher,
        ZX_SSH_MAC_SHA256, mac_key, frame, frame_length, payload,
        payload_capacity, payload_length);
}

int zx_ssh_packet_aes_ctr_frame_size(const zx_aes128_ctr_ctx *cipher,
                                        unsigned int mac_algorithm,
                                        const unsigned char *frame,
                                        unsigned long frame_length)
{
    zx_aes128_ctr_ctx preview;
    unsigned char first_block[16];
    unsigned long packet_length;
    unsigned int length = mac_size(mac_algorithm);
    if (!cipher || !frame || !length) return ZX_SSH_PACKET_INVALID;
    if (mac_is_etm(mac_algorithm)) {
        if (frame_length < 4) return 0;
        packet_length = load_u32_be(frame);
        if (packet_length < 16 ||
            packet_length > ZX_SSH_PACKET_MAX_FRAME - 4 - length ||
            (packet_length & 15u) != 0)
            return ZX_SSH_PACKET_INVALID;
        if (packet_length + 4 + length > ZX_SSH_PACKET_MAX_FRAME)
            return ZX_SSH_PACKET_INVALID;
        return (int)(packet_length + 4 + length);
    }
    if (frame_length < sizeof(first_block)) return 0;
    preview = *cipher;
    for (unsigned int i = 0; i < sizeof(first_block); ++i) first_block[i] = frame[i];
    if (zx_aes128_ctr_xor(&preview, first_block, sizeof(first_block)) != 0) {
        zx_aes128_ctr_clear(&preview);
        return ZX_SSH_PACKET_INVALID;
    }
    packet_length = load_u32_be(first_block);
    zx_aes128_ctr_clear(&preview);
    for (unsigned int i = 0; i < sizeof(first_block); ++i) first_block[i] = 0;
    if (packet_length < 12 || packet_length > ZX_SSH_PACKET_MAX_FRAME - 4 - length ||
        ((packet_length + 4) & 15u) != 0)
        return ZX_SSH_PACKET_INVALID;
    return (int)(packet_length + 4 + length);
}

int zx_ssh_packet_aes128_ctr_frame_size(const zx_aes128_ctr_ctx *cipher,
                                        const unsigned char *frame,
                                        unsigned long frame_length)
{
    return zx_ssh_packet_aes_ctr_frame_size(cipher, ZX_SSH_MAC_SHA256, frame,
                                            frame_length);
}
