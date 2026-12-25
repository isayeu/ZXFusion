#include "ssh_aesgcm.h"
#include "ssh_packet.h"

#define PACKET_MAX_PAYLOAD ZX_SSH_PACKET_MAX_PAYLOAD

static void bytes_copy(unsigned char *target, const unsigned char *source,
                       unsigned long length)
{
    for (unsigned long i = 0; i < length; ++i) target[i] = source[i];
}

static void bytes_zero(unsigned char *target, unsigned long length)
{
    for (unsigned long i = 0; i < length; ++i) target[i] = 0;
}

static unsigned long load_u32_be(const unsigned char *input)
{
    return ((unsigned long)input[0] << 24) |
           ((unsigned long)input[1] << 16) |
           ((unsigned long)input[2] << 8) | (unsigned long)input[3];
}

static void store_u32_be(unsigned char *output, unsigned long value)
{
    output[0] = (unsigned char)(value >> 24);
    output[1] = (unsigned char)(value >> 16);
    output[2] = (unsigned char)(value >> 8);
    output[3] = (unsigned char)value;
}

static void increment_nonce(unsigned char nonce[12])
{
    for (unsigned int i = 12; i > 4; --i) {
        ++nonce[i - 1];
        if (nonce[i - 1] != 0) break;
    }
}

int zx_ssh_aesgcm_init(zx_ssh_aesgcm_ctx *ctx, const unsigned char *key,
                       unsigned int key_length, const unsigned char iv[16])
{
    if (!ctx || !key || !iv || (key_length != 16 && key_length != 32))
        return -1;
    bytes_zero((unsigned char *)ctx, sizeof(*ctx));
    if (zx_aes_gcm_init(&ctx->gcm, key, key_length) != 0) return -1;
    bytes_copy(ctx->nonce, iv, sizeof(ctx->nonce));
    return 0;
}

void zx_ssh_aesgcm_clear(zx_ssh_aesgcm_ctx *ctx)
{
    if (!ctx) return;
    zx_aes_gcm_clear(&ctx->gcm);
    bytes_zero(ctx->nonce, sizeof(ctx->nonce));
}

int zx_ssh_aesgcm_encode(zx_ssh_aesgcm_ctx *ctx, zx_hmac_drbg_ctx *random,
                         const unsigned char *payload,
                         unsigned long payload_length,
                         unsigned char *frame, unsigned long frame_capacity)
{
    unsigned char pad[255];
    if (!ctx || !random || !payload || !payload_length || !frame ||
        payload_length > PACKET_MAX_PAYLOAD)
        return ZX_SSH_PACKET_INVALID;
    unsigned long base = 1 + payload_length;
    unsigned long padding_length =
        (ZX_SSH_AESGCM_BLOCK_SIZE - (base % ZX_SSH_AESGCM_BLOCK_SIZE)) %
        ZX_SSH_AESGCM_BLOCK_SIZE;
    if (padding_length < 4) padding_length += ZX_SSH_AESGCM_BLOCK_SIZE;
    if (padding_length > sizeof(pad)) return ZX_SSH_PACKET_INVALID;
    unsigned long packet_length = base + padding_length;
    if (packet_length > ZX_SSH_PACKET_MAX_FRAME - 4 - ZX_SSH_AESGCM_TAG_SIZE)
        return ZX_SSH_PACKET_INVALID;
    unsigned long total = 4 + packet_length + ZX_SSH_AESGCM_TAG_SIZE;
    if (total > frame_capacity || total > ZX_SSH_PACKET_MAX_FRAME)
        return ZX_SSH_PACKET_NO_SPACE;
    if (zx_hmac_drbg_generate(random, pad, padding_length) != 0)
        return ZX_SSH_PACKET_INVALID;
    store_u32_be(frame, packet_length);
    frame[4] = (unsigned char)padding_length;
    bytes_copy(frame + 5, payload, payload_length);
    bytes_copy(frame + 5 + payload_length, pad, padding_length);
    if (zx_aes_gcm_encrypt(&ctx->gcm, ctx->nonce, frame, 4,
                           frame + 4, packet_length, frame + 4,
                           frame + 4 + packet_length) != 0)
        return ZX_SSH_PACKET_INVALID;
    increment_nonce(ctx->nonce);
    bytes_zero(pad, sizeof(pad));
    return (int)total;
}

int zx_ssh_aesgcm_frame_size(const zx_ssh_aesgcm_ctx *ctx,
                             const unsigned char *frame,
                             unsigned long frame_length)
{
    if (!ctx || !frame) return ZX_SSH_PACKET_INVALID;
    if (frame_length < 4) return 0;
    unsigned long packet_length = load_u32_be(frame);
    if (packet_length < ZX_SSH_AESGCM_BLOCK_SIZE ||
        (packet_length % ZX_SSH_AESGCM_BLOCK_SIZE) ||
        packet_length > ZX_SSH_PACKET_MAX_FRAME - 4 - ZX_SSH_AESGCM_TAG_SIZE)
        return ZX_SSH_PACKET_INVALID;
    return (int)(packet_length + 4 + ZX_SSH_AESGCM_TAG_SIZE);
}

int zx_ssh_aesgcm_decode(zx_ssh_aesgcm_ctx *ctx, unsigned char *frame,
                         unsigned long frame_length, unsigned char *payload,
                         unsigned long payload_capacity,
                         unsigned long *payload_length)
{
    if (!ctx || !frame || !payload || !payload_length)
        return ZX_SSH_PACKET_INVALID;
    int total = zx_ssh_aesgcm_frame_size(ctx, frame, frame_length);
    if (total < 0) return total;
    if (!total || frame_length < (unsigned long)total) return 0;
    if (frame_length != (unsigned long)total) return ZX_SSH_PACKET_INVALID;
    unsigned long packet_length = (unsigned long)total - 4 -
                                  ZX_SSH_AESGCM_TAG_SIZE;
    unsigned char *tag = frame + 4 + packet_length;
    if (zx_aes_gcm_decrypt(&ctx->gcm, ctx->nonce, frame, 4,
                           frame + 4, packet_length, frame + 4, tag) != 0)
        return ZX_SSH_PACKET_INVALID;
    unsigned int padding_length = frame[4];
    if (padding_length < 4 || padding_length + 1 > packet_length)
        return ZX_SSH_PACKET_INVALID;
    *payload_length = packet_length - padding_length - 1;
    if (!*payload_length || *payload_length > payload_capacity)
        return ZX_SSH_PACKET_NO_SPACE;
    bytes_copy(payload, frame + 5, *payload_length);
    increment_nonce(ctx->nonce);
    return total;
}
