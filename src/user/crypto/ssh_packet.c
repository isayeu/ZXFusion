#include "ssh_packet.h"
#include "sha256.h"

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

static void packet_mac(unsigned int sequence_number,
                       const unsigned char mac_key[32],
                       const unsigned char *packet,
                       unsigned long packet_length,
                       unsigned char mac[ZX_SSH_MAC_SIZE])
{
    unsigned char sequence[4];
    zx_hmac_sha256_ctx ctx;

    store_u32_be(sequence, sequence_number);
    zx_hmac_sha256_init(&ctx, mac_key, 32);
    zx_hmac_sha256_update(&ctx, sequence, sizeof(sequence));
    zx_hmac_sha256_update(&ctx, packet, packet_length);
    zx_hmac_sha256_final(&ctx, mac);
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
                         const unsigned char mac_key[32],
                         unsigned long mac_length,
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
    unsigned char mac[ZX_SSH_MAC_SIZE];

    if ((mac_length && !mac_key) || !random || !payload || !payload_length || !frame ||
        !valid_block_size(block_size) ||
        payload_length > ZX_SSH_PACKET_MAX_PAYLOAD)
        return ZX_SSH_PACKET_INVALID;

    alignment = block_size < 8 ? 8 : block_size;
    base_length = 4 + 1 + payload_length;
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

    if (mac_length) {
        packet_mac(sequence_number, mac_key, frame, 4 + packet_length, mac);
    {
        unsigned long i;
        for (i = 0; i < ZX_SSH_MAC_SIZE; ++i)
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
    return packet_encode(sequence_number, mac_key, ZX_SSH_MAC_SIZE, block_size,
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
                         const unsigned char mac_key[32],
                         unsigned long mac_length,
                         unsigned int block_size,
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
    unsigned char expected_mac[ZX_SSH_MAC_SIZE];

    if (payload_length)
        *payload_length = 0;
    if ((mac_length && !mac_key) || !frame || !payload || !payload_length ||
        !valid_block_size(block_size))
        return ZX_SSH_PACKET_INVALID;
    if (frame_length < 4)
        return 0;

    packet_length = load_u32_be(frame);
    if (packet_length < 5 || packet_length > ZX_SSH_PACKET_MAX_FRAME - 4 - mac_length)
        return ZX_SSH_PACKET_INVALID;

    alignment = block_size < 8 ? 8 : block_size;
    total_length = 4 + packet_length + mac_length;
    if ((4 + packet_length) % alignment != 0 ||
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
        packet_mac(sequence_number, mac_key, frame, 4 + packet_length, expected_mac);
        if (!constant_time_equal(expected_mac, frame + 4 + packet_length,
                                 ZX_SSH_MAC_SIZE))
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
    return packet_decode(sequence_number, mac_key, ZX_SSH_MAC_SIZE, block_size,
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
    return packet_decode(0, 0, 0, block_size, frame, frame_length, payload,
                         payload_capacity, payload_length);
}
