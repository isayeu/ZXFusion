#include <stdio.h>

#include "../src/user/zx48_paging.h"

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "plus3 paging check failed: %s\n", #condition); \
        return 1; \
    } \
} while (0)

int main(void) {
    CHECK(zx48_plus3_rom_bank(0x00u, 0x00u) == 0);
    CHECK(zx48_plus3_rom_bank(0x10u, 0x00u) == 1);
    CHECK(zx48_plus3_rom_bank(0x00u, 0x04u) == 2);
    CHECK(zx48_plus3_rom_bank(0x10u, 0x04u) == 3);

    CHECK(!zx48_plus3_special_paging(0x00u));
    CHECK(zx48_plus3_special_paging(0x01u));

    static const unsigned char expected[4][4] = {
        {0, 1, 2, 3},
        {4, 5, 6, 7},
        {4, 5, 6, 3},
        {4, 7, 6, 3}
    };
    for (unsigned int mode = 0; mode < 4; ++mode)
        for (unsigned int slot = 0; slot < 4; ++slot)
            CHECK(zx48_plus3_special_bank((mode << 1) | 1u, slot) ==
                  expected[mode][slot]);

    /* Only banks 4-7 are contended, in any slot. */
    CHECK(!zx48_plus3_address_contended(0x00u, 0x00u, 0x0000u));
    CHECK(zx48_plus3_address_contended(0x00u, 0x00u, 0x4000u));
    CHECK(!zx48_plus3_address_contended(0x00u, 0x00u, 0x8000u));
    CHECK(!zx48_plus3_address_contended(0x00u, 0x00u, 0xc000u));
    CHECK(zx48_plus3_address_contended(0x05u, 0x00u, 0xc000u));
    CHECK(zx48_plus3_address_contended(0x01u, 0x00u, 0x4000u));
    CHECK(!zx48_plus3_address_contended(0x00u, 0x01u, 0x0000u));
    CHECK(!zx48_plus3_address_contended(0x00u, 0x01u, 0xc000u));
    CHECK(zx48_plus3_address_contended(0x00u, 0x03u, 0x0000u));
    CHECK(zx48_plus3_address_contended(0x00u, 0x05u, 0x0000u));
    CHECK(zx48_plus3_address_contended(0x00u, 0x05u, 0x4000u));
    CHECK(zx48_plus3_address_contended(0x00u, 0x05u, 0x8000u));
    CHECK(!zx48_plus3_address_contended(0x00u, 0x05u, 0xc000u));
    CHECK(zx48_plus3_address_contended(0x00u, 0x07u, 0x4000u));
    CHECK(!zx48_plus3_address_contended(0x00u, 0x07u, 0xc000u));

    CHECK(zx48_plus3_1ffd_port(0x1ffdu));
    CHECK(!zx48_plus3_1ffd_port(0x0ffdu));
    CHECK(!zx48_plus3_1ffd_port(0x7ffdu));
    CHECK(zx48_plus3_7ffd_port(0x7ffdu));
    CHECK(zx48_plus3_7ffd_port(0x5ffdu));
    CHECK(!zx48_plus3_7ffd_port(0x1ffdu));

    CHECK(zx48_plus3_fdc_port(0x2ffdu));
    CHECK(zx48_plus3_fdc_port(0x3ffdu));
    CHECK(zx48_plus3_fdc_port(0x2f0du));
    CHECK(!zx48_plus3_fdc_port(0x1ffdu));
    CHECK(!zx48_plus3_fdc_port(0x7ffdu));

    puts("ZX48 +2A/+3 paging helpers passed");
    return 0;
}
