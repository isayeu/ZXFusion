#include <stdio.h>

#include "ssh_kex.h"
#include "x25519.h"

static int hex_nibble(char value)
{
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    return -1;
}

static int parse_hex(const char *text, unsigned char *output,
                     unsigned long output_length)
{
    for (unsigned long i = 0; i < output_length; ++i) {
        int high = hex_nibble(text[i * 2]);
        int low = hex_nibble(text[i * 2 + 1]);
        if (high < 0 || low < 0) return -1;
        output[i] = (unsigned char)((high << 4) | low);
    }
    return text[output_length * 2] == '\0' ? 0 : -1;
}

static int equal_hex(const unsigned char *value, unsigned long value_length,
                     const char *expected)
{
    unsigned char decoded[64];
    if (value_length > sizeof(decoded) ||
        parse_hex(expected, decoded, value_length) != 0) return 0;
    for (unsigned long i = 0; i < value_length; ++i)
        if (value[i] != decoded[i]) return 0;
    return 1;
}

/* The host-side harness links the freestanding DRBG object, whose OS entropy
   syscall is intentionally unavailable here. */
int zx_random(unsigned char *buffer, unsigned int length)
{
    (void)buffer;
    (void)length;
    return -1;
}

int main(void)
{
    static const unsigned char client_id[] = "SSH-2.0-client-test";
    static const unsigned char server_id[] = "SSH-2.0-server-test";
    static const unsigned char client_kexinit[] = {20, 'c','l','i','e','n','t',' ','k','e','x'};
    static const unsigned char server_kexinit[] = {20, 's','e','r','v','e','r',' ','k','e','x'};
    static const unsigned char host_key[] = "host-key-blob";
    unsigned char alice_private[32], alice_public[32], bob_public[32];
    unsigned char shared[32], expected_shared[32], hash[32], key[32], key64[64];
    unsigned char zero[32] = {0};

    if (parse_hex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a",
                  alice_private, 32) != 0 ||
        parse_hex("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a",
                  alice_public, 32) != 0 ||
        parse_hex("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f",
                  bob_public, 32) != 0 ||
        parse_hex("4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742",
                  expected_shared, 32) != 0) return 1;

    if (zx_x25519(alice_public, alice_private, (const unsigned char[32]){9}) != 0 ||
        !equal_hex(alice_public, 32,
                   "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a"))
        return 2;
    if (zx_ssh_curve25519_shared(shared, alice_private, bob_public) != 0 ||
        !equal_hex(shared, 32,
                   "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742"))
        return 3;
    if (zx_ssh_curve25519_shared(shared, alice_private, zero) == 0) return 4;

    if (zx_ssh_curve25519_exchange_hash(
            hash, client_id, sizeof(client_id) - 1,
            server_id, sizeof(server_id) - 1,
            client_kexinit, sizeof(client_kexinit),
            server_kexinit, sizeof(server_kexinit),
            host_key, sizeof(host_key) - 1,
            alice_public, bob_public, expected_shared) != 0 ||
        !equal_hex(hash, 32,
                   "8eaa40748687235007d1604f34eaa92f80359b87ecaf7496da54be74e4008ed9"))
        return 5;

    if (zx_ssh_derive_key(key, sizeof(key), 'A', expected_shared, zero, zero) != 0 ||
        !equal_hex(key, 32,
                   "cf4dd27e13734f5abb042a6c2bdb6c2fe65d26a37159c879ec9f3fc4ee9e1f0c"))
        return 6;
    if (zx_ssh_derive_key(key, sizeof(key), 'A', zero, zero, zero) == 0) return 7;
    if (zx_ssh_derive_key(key64, sizeof(key64), 'C', expected_shared, zero, zero) != 0 ||
        !equal_hex(key64, sizeof(key64),
                   "3e70475b26ec5e8f4426e8518b12660bee727b5f4fc60c5ff815e78139306800"
                   "e6b5f44ff9890d0fa7bdc9a8839f66266670f54e74909dc56adeec3f084bb6a3"))
        return 8;

    puts("SSH X25519, exchange hash, mpint, and key expansion vectors OK");
    return 0;
}
