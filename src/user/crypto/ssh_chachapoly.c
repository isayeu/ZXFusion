#include "ssh_chachapoly.h"
#include "ssh_packet.h"

#define PACKET_MAX_PAYLOAD ZX_SSH_PACKET_MAX_PAYLOAD
#define PACKET_MAX_FRAME (ZX_SSH_PACKET_MAX_FRAME + ZX_SSH_CHACHAPOLY_TAG_SIZE)

static unsigned int load32(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static void store32(unsigned char *p, unsigned int v)
{
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

static unsigned int rotl32(unsigned int x, unsigned int n)
{
    return (x << n) | (x >> (32 - n));
}

#define QR(a,b,c,d) do { \
    a += b; d ^= a; d = rotl32(d, 16); \
    c += d; b ^= c; b = rotl32(b, 12); \
    a += b; d ^= a; d = rotl32(d, 8);  \
    c += d; b ^= c; b = rotl32(b, 7);  \
} while (0)

static void chacha_block(const unsigned char key[32],
                         const unsigned char nonce[8],
                         unsigned long long counter, unsigned char output[64])
{
    static const unsigned int constants[4] = {
        0x61707865u, 0x3320646eu, 0x79622d32u, 0x6b206574u
    };
    unsigned int x[16], initial[16];
    for (unsigned int i = 0; i < 4; ++i) initial[i] = constants[i];
    for (unsigned int i = 0; i < 8; ++i) initial[4 + i] = load32(key + i * 4);
    initial[12] = (unsigned int)counter;
    initial[13] = (unsigned int)(counter >> 32);
    initial[14] = load32(nonce);
    initial[15] = load32(nonce + 4);
    for (unsigned int i = 0; i < 16; ++i) x[i] = initial[i];
    for (unsigned int i = 0; i < 10; ++i) {
        QR(x[0],x[4],x[8],x[12]); QR(x[1],x[5],x[9],x[13]);
        QR(x[2],x[6],x[10],x[14]); QR(x[3],x[7],x[11],x[15]);
        QR(x[0],x[5],x[10],x[15]); QR(x[1],x[6],x[11],x[12]);
        QR(x[2],x[7],x[8],x[13]); QR(x[3],x[4],x[9],x[14]);
    }
    for (unsigned int i = 0; i < 16; ++i) store32(output + i * 4, x[i] + initial[i]);
}

#undef QR

void zx_chacha20_xor(const unsigned char key[32], const unsigned char nonce[8],
                     unsigned long long counter, unsigned char *data,
                     unsigned long length)
{
    unsigned char stream[64];
    while (length) {
        chacha_block(key, nonce, counter++, stream);
        unsigned long take = length < sizeof(stream) ? length : sizeof(stream);
        for (unsigned long i = 0; i < take; ++i) data[i] ^= stream[i];
        data += take;
        length -= take;
    }
    volatile unsigned char *wipe = stream;
    for (unsigned int i = 0; i < sizeof(stream); ++i) wipe[i] = 0;
}

static void poly1305_block(unsigned int h[5], const unsigned int r[5],
                           const unsigned char block[16], unsigned int hibit)
{
    unsigned long long d[5];
    unsigned int c;
    h[0] += load32(block) & 0x3ffffffu;
    h[1] += (load32(block + 3) >> 2) & 0x3ffffffu;
    h[2] += (load32(block + 6) >> 4) & 0x3ffffffu;
    h[3] += (load32(block + 9) >> 6) & 0x3ffffffu;
    h[4] += (load32(block + 12) >> 8) | hibit;
    d[0] = (unsigned long long)h[0]*r[0] + (unsigned long long)h[1]*r[4]*5 +
           (unsigned long long)h[2]*r[3]*5 + (unsigned long long)h[3]*r[2]*5 +
           (unsigned long long)h[4]*r[1]*5;
    d[1] = (unsigned long long)h[0]*r[1] + (unsigned long long)h[1]*r[0] +
           (unsigned long long)h[2]*r[4]*5 + (unsigned long long)h[3]*r[3]*5 +
           (unsigned long long)h[4]*r[2]*5;
    d[2] = (unsigned long long)h[0]*r[2] + (unsigned long long)h[1]*r[1] +
           (unsigned long long)h[2]*r[0] + (unsigned long long)h[3]*r[4]*5 +
           (unsigned long long)h[4]*r[3]*5;
    d[3] = (unsigned long long)h[0]*r[3] + (unsigned long long)h[1]*r[2] +
           (unsigned long long)h[2]*r[1] + (unsigned long long)h[3]*r[0] +
           (unsigned long long)h[4]*r[4]*5;
    d[4] = (unsigned long long)h[0]*r[4] + (unsigned long long)h[1]*r[3] +
           (unsigned long long)h[2]*r[2] + (unsigned long long)h[3]*r[1] +
           (unsigned long long)h[4]*r[0];
    c = (unsigned int)(d[0] >> 26); h[0] = (unsigned int)d[0] & 0x3ffffffu; d[1] += c;
    c = (unsigned int)(d[1] >> 26); h[1] = (unsigned int)d[1] & 0x3ffffffu; d[2] += c;
    c = (unsigned int)(d[2] >> 26); h[2] = (unsigned int)d[2] & 0x3ffffffu; d[3] += c;
    c = (unsigned int)(d[3] >> 26); h[3] = (unsigned int)d[3] & 0x3ffffffu; d[4] += c;
    c = (unsigned int)(d[4] >> 26); h[4] = (unsigned int)d[4] & 0x3ffffffu;
    h[0] += c * 5;
    c = h[0] >> 26; h[0] &= 0x3ffffffu; h[1] += c;
}

void zx_poly1305_auth(unsigned char tag[16], const unsigned char *message,
                      unsigned long length, const unsigned char key[32])
{
    unsigned int r[5], h[5] = {0,0,0,0,0}, g[5], c, mask;
    unsigned int pad[4];
    unsigned char last[16];
    r[0] = load32(key) & 0x3ffffffu;
    r[1] = (load32(key + 3) >> 2) & 0x3ffff03u;
    r[2] = (load32(key + 6) >> 4) & 0x3ffc0ffu;
    r[3] = (load32(key + 9) >> 6) & 0x3f03fffu;
    r[4] = (load32(key + 12) >> 8) & 0x00fffffu;
    pad[0] = load32(key + 16); pad[1] = load32(key + 20);
    pad[2] = load32(key + 24); pad[3] = load32(key + 28);
    while (length >= 16) {
        poly1305_block(h, r, message, 1u << 24);
        message += 16; length -= 16;
    }
    if (length) {
        for (unsigned long i = 0; i < length; ++i) last[i] = message[i];
        last[length] = 1;
        for (unsigned long i = length + 1; i < sizeof(last); ++i) last[i] = 0;
        poly1305_block(h, r, last, 0);
    }
    c = h[1] >> 26; h[1] &= 0x3ffffffu; h[2] += c;
    c = h[2] >> 26; h[2] &= 0x3ffffffu; h[3] += c;
    c = h[3] >> 26; h[3] &= 0x3ffffffu; h[4] += c;
    c = h[4] >> 26; h[4] &= 0x3ffffffu; h[0] += c * 5;
    c = h[0] >> 26; h[0] &= 0x3ffffffu; h[1] += c;
    g[0] = h[0] + 5; c = g[0] >> 26; g[0] &= 0x3ffffffu;
    for (unsigned int i = 1; i < 4; ++i) { g[i] = h[i] + c; c = g[i] >> 26; g[i] &= 0x3ffffffu; }
    g[4] = h[4] + c - (1u << 26);
    mask = (g[4] >> 31) - 1u;
    for (unsigned int i = 0; i < 5; ++i) g[i] &= mask;
    mask = ~mask;
    for (unsigned int i = 0; i < 5; ++i) h[i] = (h[i] & mask) | g[i];
    h[0] = (h[0] | (h[1] << 26)) & 0xffffffffu;
    h[1] = ((h[1] >> 6) | (h[2] << 20)) & 0xffffffffu;
    h[2] = ((h[2] >> 12) | (h[3] << 14)) & 0xffffffffu;
    h[3] = ((h[3] >> 18) | (h[4] << 8)) & 0xffffffffu;
    unsigned long long f = (unsigned long long)h[0] + pad[0]; store32(tag, (unsigned int)f);
    f = (unsigned long long)h[1] + pad[1] + (f >> 32); store32(tag + 4, (unsigned int)f);
    f = (unsigned long long)h[2] + pad[2] + (f >> 32); store32(tag + 8, (unsigned int)f);
    f = (unsigned long long)h[3] + pad[3] + (f >> 32); store32(tag + 12, (unsigned int)f);
    volatile unsigned char *wipe = last;
    for (unsigned int i = 0; i < sizeof(last); ++i) wipe[i] = 0;
}

static void ssh_nonce(unsigned int sequence_number, unsigned char nonce[8])
{
    nonce[0] = nonce[1] = nonce[2] = nonce[3] = 0;
    nonce[4] = (unsigned char)(sequence_number >> 24);
    nonce[5] = (unsigned char)(sequence_number >> 16);
    nonce[6] = (unsigned char)(sequence_number >> 8);
    nonce[7] = (unsigned char)sequence_number;
}

int zx_ssh_chachapoly_init(zx_ssh_chachapoly_ctx *ctx,
                           const unsigned char key[ZX_SSH_CHACHAPOLY_KEY_SIZE])
{
    if (!ctx || !key) return -1;
    for (unsigned int i = 0; i < ZX_SSH_CHACHAPOLY_KEY_SIZE; ++i) ctx->key[i] = key[i];
    return 0;
}

void zx_ssh_chachapoly_clear(zx_ssh_chachapoly_ctx *ctx)
{
    if (!ctx) return;
    volatile unsigned char *p = ctx->key;
    for (unsigned int i = 0; i < sizeof(ctx->key); ++i) p[i] = 0;
}

int zx_ssh_chachapoly_encode(unsigned int sequence_number,
                             const zx_ssh_chachapoly_ctx *cipher,
                             zx_hmac_drbg_ctx *random,
                             const unsigned char *payload,
                             unsigned long payload_length,
                             unsigned char *frame,
                             unsigned long frame_capacity)
{
    unsigned char pad[255], nonce[8], poly_key[64];
    unsigned long base, packet_length, total;
    if (!cipher || !random || !payload || !payload_length || !frame ||
        payload_length > PACKET_MAX_PAYLOAD) return ZX_SSH_PACKET_INVALID;
    base = 1 + payload_length;
    packet_length = base + 4;
    /* With ChaCha20-Poly1305 the encrypted length is authenticated as AAD;
       only packet_length bytes are encrypted and block aligned. */
    while (packet_length % ZX_SSH_CHACHAPOLY_BLOCK_SIZE || packet_length < 8)
        ++packet_length;
    unsigned long padding_length = packet_length - base;
    if (padding_length < 4 || padding_length > sizeof(pad)) return ZX_SSH_PACKET_INVALID;
    total = packet_length + 4 + ZX_SSH_CHACHAPOLY_TAG_SIZE;
    if (total > frame_capacity || total > PACKET_MAX_FRAME) return ZX_SSH_PACKET_NO_SPACE;
    if (zx_hmac_drbg_generate(random, pad, padding_length) != 0)
        return ZX_SSH_PACKET_INVALID;
    frame[0] = (unsigned char)(packet_length >> 24);
    frame[1] = (unsigned char)(packet_length >> 16);
    frame[2] = (unsigned char)(packet_length >> 8);
    frame[3] = (unsigned char)packet_length;
    frame[4] = (unsigned char)padding_length;
    for (unsigned long i = 0; i < payload_length; ++i) frame[5 + i] = payload[i];
    for (unsigned long i = 0; i < padding_length; ++i) frame[5 + payload_length + i] = pad[i];
    ssh_nonce(sequence_number, nonce);
    for (unsigned int i = 0; i < sizeof(poly_key); ++i) poly_key[i] = 0;
    zx_chacha20_xor(cipher->key, nonce, 0, poly_key, sizeof(poly_key));
    zx_chacha20_xor(cipher->key, nonce, 1, frame + 4, packet_length);
    zx_chacha20_xor(cipher->key + 32, nonce, 0, frame, 4);
    zx_poly1305_auth(frame + 4 + packet_length, frame, 4 + packet_length, poly_key);
    for (unsigned int i = 0; i < sizeof(pad); ++i) pad[i] = 0;
    for (unsigned int i = 0; i < sizeof(poly_key); ++i) poly_key[i] = 0;
    return (int)total;
}

int zx_ssh_chachapoly_frame_size(const zx_ssh_chachapoly_ctx *cipher,
                                 unsigned int sequence_number,
                                 const unsigned char *frame,
                                 unsigned long frame_length)
{
    unsigned char nonce[8], length_bytes[4];
    if (!cipher || !frame) return ZX_SSH_PACKET_INVALID;
    if (frame_length < 4) return 0;
    for (unsigned int i = 0; i < 4; ++i) length_bytes[i] = frame[i];
    ssh_nonce(sequence_number, nonce);
    zx_chacha20_xor(cipher->key + 32, nonce, 0, length_bytes, sizeof(length_bytes));
    unsigned long packet_length = ((unsigned long)length_bytes[0] << 24) |
        ((unsigned long)length_bytes[1] << 16) | ((unsigned long)length_bytes[2] << 8) |
        (unsigned long)length_bytes[3];
    if (packet_length < 8 || packet_length > ZX_SSH_PACKET_MAX_FRAME - 4 ||
        (packet_length % ZX_SSH_CHACHAPOLY_BLOCK_SIZE))
        return ZX_SSH_PACKET_INVALID;
    if (packet_length + 4 + ZX_SSH_CHACHAPOLY_TAG_SIZE > PACKET_MAX_FRAME)
        return ZX_SSH_PACKET_INVALID;
    return (int)(packet_length + 4 + ZX_SSH_CHACHAPOLY_TAG_SIZE);
}

int zx_ssh_chachapoly_decode(unsigned int sequence_number,
                             const zx_ssh_chachapoly_ctx *cipher,
                             unsigned char *frame,
                             unsigned long frame_length,
                             unsigned char *payload,
                             unsigned long payload_capacity,
                             unsigned long *payload_length)
{
    unsigned char nonce[8], poly_key[64], expected[16];
    unsigned long packet_length;
    if (!cipher || !frame || !payload || !payload_length) return ZX_SSH_PACKET_INVALID;
    int total = zx_ssh_chachapoly_frame_size(cipher, sequence_number, frame, frame_length);
    if (total < 0) return total;
    if (!total || frame_length < (unsigned long)total) return 0;
    if (frame_length != (unsigned long)total) return ZX_SSH_PACKET_INVALID;
    packet_length = (unsigned long)total - 4 - ZX_SSH_CHACHAPOLY_TAG_SIZE;
    if (packet_length > payload_capacity + 256 || packet_length < 5)
        return ZX_SSH_PACKET_NO_SPACE;
    ssh_nonce(sequence_number, nonce);
    for (unsigned int i = 0; i < sizeof(poly_key); ++i) poly_key[i] = 0;
    zx_chacha20_xor(cipher->key, nonce, 0, poly_key, sizeof(poly_key));
    zx_poly1305_auth(expected, frame, 4 + packet_length, poly_key);
    unsigned int mismatch = 0;
    for (unsigned int i = 0; i < sizeof(expected); ++i)
        mismatch |= expected[i] ^ frame[4 + packet_length + i];
    for (unsigned int i = 0; i < sizeof(poly_key); ++i) poly_key[i] = 0;
    if (mismatch) return ZX_SSH_PACKET_INVALID;
    zx_chacha20_xor(cipher->key, nonce, 1, frame + 4, packet_length);
    zx_chacha20_xor(cipher->key + 32, nonce, 0, frame, 4);
    unsigned long clear_length = ((unsigned long)frame[0] << 24) |
        ((unsigned long)frame[1] << 16) | ((unsigned long)frame[2] << 8) |
        (unsigned long)frame[3];
    if (clear_length != packet_length) return ZX_SSH_PACKET_INVALID;
    unsigned int padding_length = frame[4];
    if (padding_length < 4 || padding_length + 1 > packet_length)
        return ZX_SSH_PACKET_INVALID;
    *payload_length = packet_length - padding_length - 1;
    if (!*payload_length || *payload_length > payload_capacity) return ZX_SSH_PACKET_NO_SPACE;
    for (unsigned long i = 0; i < *payload_length; ++i) payload[i] = frame[5 + i];
    return total;
}
