#include <stdio.h>
#include "sha512.h"

static int matches(const unsigned char digest[64], const char *hex)
{
    static const char digits[] = "0123456789abcdef";
    for (unsigned int i = 0; i < 64; ++i) {
        if (digits[digest[i] >> 4] != hex[i * 2] ||
            digits[digest[i] & 15] != hex[i * 2 + 1]) return 0;
    }
    return hex[128] == '\0';
}

int main(void)
{
    static const char empty_expected[] =
        "cf83e1357eefb8bdf1542850d66d8007d620e4050b5715dc83f4a921d36ce9ce"
        "47d0d13c5d85f2b0ff8318d2877eec2f63b931bd47417a81a538327af927da3e";
    static const char abc_expected[] =
        "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
        "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f";
    static const char boundary_expected[] =
        "b00ad21342988b64ec9a44cd800a8f022a3fbcc018b95b87d35d80134f7e47f6"
        "db8e69b2d79301121402b2cdb029e3e592a53128cb54a648e7dd240ac1162cb2";
    unsigned char digest[64];
    static const char hmac_expected[] =
        "87aa7cdea5ef619d4ff0b4241a1d6cb02379f4e2ce4ec2787ad0b30545e17cde"
        "daa833b7d6b8a702038b274eaea3f4e4be9d914eeb61f1702e696c203a126854";
    zx_sha512_ctx context;

    zx_sha512_digest("", 0, digest);
    if (!matches(digest, empty_expected)) return 1;

    {
        unsigned char key[20];
        for (unsigned int i = 0; i < sizeof(key); ++i) key[i] = 0x0b;
        zx_hmac_sha512(key, sizeof(key), "Hi There", 8, digest);
        if (!matches(digest, hmac_expected)) return 4;
    }

    zx_sha512_init(&context);
    zx_sha512_update(&context, "a", 1);
    zx_sha512_update(&context, "b", 1);
    zx_sha512_update(&context, "c", 1);
    zx_sha512_final(&context, digest);
    if (!matches(digest, abc_expected)) return 2;

    /* Exercise the two-block padding path and block-boundary streaming. */
    {
        unsigned char input[257];
        for (unsigned int i = 0; i < sizeof(input); ++i)
            input[i] = (unsigned char)i;
        zx_sha512_init(&context);
        zx_sha512_update(&context, input, 111);
        zx_sha512_update(&context, input + 111, 1);
        zx_sha512_update(&context, input + 112, 145);
        zx_sha512_final(&context, digest);
        if (!matches(digest, boundary_expected)) return 3;
    }
    puts("SHA-512 and HMAC-SHA-512 vectors and streaming boundaries OK");
    return 0;
}
