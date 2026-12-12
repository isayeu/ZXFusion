#include "ssh_kex.h"
#include "sha256.h"
#include "x25519.h"

static void store_be32(unsigned char output[4], unsigned long value)
{
    output[0] = (unsigned char)(value >> 24);
    output[1] = (unsigned char)(value >> 16);
    output[2] = (unsigned char)(value >> 8);
    output[3] = (unsigned char)value;
}

static int valid_span(const unsigned char *data, unsigned long length,
                      unsigned long maximum, int allow_empty)
{
    return (allow_empty || length != 0) && length <= maximum &&
           (length == 0 || data != 0);
}

static int is_zero32(const unsigned char value[32])
{
    unsigned char aggregate = 0;
    for (unsigned int i = 0; i < 32; ++i) aggregate |= value[i];
    return aggregate == 0;
}

static void hash_string(zx_sha256_ctx *hash, const unsigned char *data,
                        unsigned long length)
{
    unsigned char encoded_length[4];
    store_be32(encoded_length, length);
    zx_sha256_update(hash, encoded_length, sizeof(encoded_length));
    zx_sha256_update(hash, data, length);
}

static unsigned long encode_mpint(unsigned char encoded[37],
                                  const unsigned char shared_secret[32])
{
    unsigned long first = 0, length;
    unsigned int i;
    /* RFC 8731 reinterprets the X25519 output bytes as a network-order
       integer for SSH mpint encoding (the X25519 operation itself is LE). */
    while (first < 31 && shared_secret[first] == 0) ++first;
    if (first == 31 && shared_secret[first] == 0) return 0;
    length = 32 - first;
    if (shared_secret[first] & 0x80) {
        encoded[0] = 0;
        for (i = 0; i < length; ++i) encoded[i + 1] = shared_secret[first + i];
        ++length;
    } else {
        for (i = 0; i < length; ++i) encoded[i] = shared_secret[first + i];
    }
    return length;
}

static unsigned long encode_shared_mpint(unsigned char encoded[37],
                                         const unsigned char shared_secret[32])
{
    unsigned char value[37];
    unsigned long value_length = encode_mpint(value, shared_secret);
    store_be32(encoded, value_length);
    for (unsigned long i = 0; i < value_length; ++i) encoded[4 + i] = value[i];
    return value_length + 4;
}

int zx_ssh_curve25519_keypair(zx_hmac_drbg_ctx *random,
                              unsigned char private_key[32],
                              unsigned char public_key[32])
{
    static const unsigned char basepoint[32] = {9};
    if (random == 0 || private_key == 0 || public_key == 0 ||
        zx_hmac_drbg_generate(random, private_key, 32) != 0) return -1;
    if (zx_x25519(public_key, private_key, basepoint) != 0) {
        for (unsigned int i = 0; i < 32; ++i) private_key[i] = 0;
        return -1;
    }
    return 0;
}

int zx_ssh_curve25519_shared(unsigned char shared_secret[32],
                             const unsigned char private_key[32],
                             const unsigned char peer_public_key[32])
{
    return zx_x25519(shared_secret, private_key, peer_public_key);
}

int zx_ssh_curve25519_exchange_hash(
    unsigned char hash_output[ZX_SSH_KEX_HASH_SIZE],
    const unsigned char *client_identification, unsigned long client_identification_length,
    const unsigned char *server_identification, unsigned long server_identification_length,
    const unsigned char *client_kexinit, unsigned long client_kexinit_length,
    const unsigned char *server_kexinit, unsigned long server_kexinit_length,
    const unsigned char *server_host_key, unsigned long server_host_key_length,
    const unsigned char client_ephemeral[32],
    const unsigned char server_ephemeral[32],
    const unsigned char shared_secret[32])
{
    zx_sha256_ctx hash;
    unsigned char encoded_secret[37];
    unsigned long secret_length;
    if (hash_output == 0 || client_ephemeral == 0 || server_ephemeral == 0 ||
        shared_secret == 0 ||
        !valid_span(client_identification, client_identification_length, 255, 0) ||
        !valid_span(server_identification, server_identification_length, 255, 0) ||
        !valid_span(client_kexinit, client_kexinit_length, ZX_SSH_KEX_MAX_STRING, 0) ||
        !valid_span(server_kexinit, server_kexinit_length, ZX_SSH_KEX_MAX_STRING, 0) ||
        !valid_span(server_host_key, server_host_key_length, 8192, 0) ||
        is_zero32(shared_secret)) return -1;

    secret_length = encode_shared_mpint(encoded_secret, shared_secret);
    zx_sha256_init(&hash);
    hash_string(&hash, client_identification, client_identification_length);
    hash_string(&hash, server_identification, server_identification_length);
    hash_string(&hash, client_kexinit, client_kexinit_length);
    hash_string(&hash, server_kexinit, server_kexinit_length);
    hash_string(&hash, server_host_key, server_host_key_length);
    hash_string(&hash, client_ephemeral, 32);
    hash_string(&hash, server_ephemeral, 32);
    zx_sha256_update(&hash, encoded_secret, secret_length);
    zx_sha256_final(&hash, hash_output);
    for (unsigned int i = 0; i < sizeof(encoded_secret); ++i) encoded_secret[i] = 0;
    return 0;
}

int zx_ssh_derive_key(unsigned char *output, unsigned long key_length,
                      unsigned char letter,
                      const unsigned char shared_secret[32],
                      const unsigned char exchange_hash[32],
                      const unsigned char session_id[32])
{
    unsigned char encoded_secret[37], digest[32], accumulated[64];
    unsigned long encoded_secret_length, produced = 0;
    if (output == 0 || key_length == 0 || key_length > sizeof(accumulated) ||
        letter < 'A' || letter > 'F' || shared_secret == 0 ||
        exchange_hash == 0 || session_id == 0 || is_zero32(shared_secret)) return -1;

    encoded_secret_length = encode_shared_mpint(encoded_secret, shared_secret);
    while (produced < key_length) {
        zx_sha256_ctx hash;
        zx_sha256_init(&hash);
        zx_sha256_update(&hash, encoded_secret, encoded_secret_length);
        zx_sha256_update(&hash, exchange_hash, 32);
        if (produced == 0) {
            zx_sha256_update(&hash, &letter, 1);
            zx_sha256_update(&hash, session_id, 32);
        } else {
            zx_sha256_update(&hash, accumulated, produced);
        }
        zx_sha256_final(&hash, digest);
        unsigned long copy = key_length - produced;
        if (copy > sizeof(digest)) copy = sizeof(digest);
        for (unsigned long i = 0; i < copy; ++i) {
            accumulated[produced + i] = digest[i];
            output[produced + i] = digest[i];
        }
        produced += copy;
    }
    for (unsigned int i = 0; i < sizeof(digest); ++i) digest[i] = 0;
    for (unsigned int i = 0; i < sizeof(accumulated); ++i) accumulated[i] = 0;
    for (unsigned int i = 0; i < sizeof(encoded_secret); ++i) encoded_secret[i] = 0;
    return 0;
}
