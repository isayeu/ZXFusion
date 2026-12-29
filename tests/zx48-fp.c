#include <stdio.h>
#include <string.h>
#include "../src/user/include/zx48_fp.h"

static int check(const char *name, const uint8_t got[5], const uint8_t want[5]) {
    if (memcmp(got, want, 5) == 0) return 0;
    fprintf(stderr, "%s: got %02X%02X%02X%02X%02X want %02X%02X%02X%02X%02X\n",
            name, got[0],got[1],got[2],got[3],got[4],
            want[0],want[1],want[2],want[3],want[4]);
    return 1;
}

static void make_float(uint8_t out[5], unsigned int exponent,
                       uint32_t mantissa, int negative) {
    out[0] = (uint8_t)exponent;
    out[1] = (uint8_t)((mantissa >> 24) & 0x7f);
    if (negative) out[1] |= 0x80;
    out[2] = (uint8_t)(mantissa >> 16);
    out[3] = (uint8_t)(mantissa >> 8);
    out[4] = (uint8_t)mantissa;
}

/* Independent arithmetic model of the ROM's 32 retained quotient bits and
 * DIVN_EXPT/TEST_NORM exponent transitions. The ROM 31FF defect is covered
 * by captured fixtures; this matrix checks every exponent-byte pair against
 * the documented retained-bit path, including output under/overflow. */
static int reference_div(const uint8_t left[5], const uint8_t right[5],
                         uint8_t out[5]) {
    uint32_t lm = 0x80000000u | ((uint32_t)(left[1] & 0x7f) << 24) |
                  ((uint32_t)left[2] << 16) | ((uint32_t)left[3] << 8) | left[4];
    uint32_t rm = 0x80000000u | ((uint32_t)(right[1] & 0x7f) << 24) |
                  ((uint32_t)right[2] << 16) | ((uint32_t)right[3] << 8) | right[4];
    unsigned int shift = lm < rm ? 32u : 31u;
    int exponent = (int)left[0] - (int)right[0] + 129 - (lm < rm);
    uint64_t quotient = ((uint64_t)lm << shift) / rm;
    memset(out, 0, 5);
    if (exponent < 0) return 0;
    if (exponent > 255) return 1;
    if (exponent == 0) {
        out[0] = 1;
        out[1] = (uint8_t)((left[1] ^ right[1]) & 0x80);
        return 0;
    }
    out[0] = (uint8_t)exponent;
    out[1] = (uint8_t)((quotient >> 24) & 0x7f);
    out[1] |= (uint8_t)((left[1] ^ right[1]) & 0x80);
    out[2] = (uint8_t)(quotient >> 16);
    out[3] = (uint8_t)(quotient >> 8);
    out[4] = (uint8_t)quotient;
    return 0;
}

static int check_div_exponent_matrix(void) {
    static const uint32_t mantissas[][2] = {
        {0x80000000u, 0x80000000u},
        {0x80000001u, 0xffffffffu},
        {0xffffffffu, 0x80000001u},
        {0xbffffffeu, 0xc0000001u},
        {0xc0000001u, 0xbffffffeu},
    };
    unsigned int cases = 0;
    for (unsigned int le = 1; le <= 255; ++le) {
        for (unsigned int re = 1; re <= 255; ++re) {
            for (unsigned int m = 0; m < sizeof(mantissas) / sizeof(mantissas[0]); ++m) {
                for (unsigned int neg = 0; neg < 2; ++neg) {
                    uint8_t lb[5], rb[5], expected[5], actual[5];
                    zx48_fp left, right, result;
                    make_float(lb, le, mantissas[m][0], (int)neg);
                    make_float(rb, re, mantissas[m][1], 0);
                    int want_status = reference_div(lb, rb, expected);
                    zx48_fp_from_bytes(&left, lb);
                    zx48_fp_from_bytes(&right, rb);
                    int got_status = zx48_fp_div(&left, &right, &result);
                    zx48_fp_to_bytes(&result, actual);
                    ++cases;
                    if (got_status != want_status ||
                        (!want_status && memcmp(actual, expected, 5) != 0)) {
                        fprintf(stderr,
                                "DIV exponent matrix e=%u/%u mant=%08X/%08X sign=%u: status %d/%d got %02X%02X%02X%02X%02X expected %02X%02X%02X%02X%02X\n",
                                le, re, mantissas[m][0], mantissas[m][1], neg,
                                got_status, want_status,
                                actual[0], actual[1], actual[2], actual[3], actual[4],
                                expected[0], expected[1], expected[2], expected[3], expected[4]);
                        return 1;
                    }
                }
            }
        }
    }
    printf("DIV exponent matrix OK (%u exponent/mantissa/sign cases)\n", cases);
    return 0;
}

/* Exercise every pair of 7-bit mantissa-prefix buckets at both ends of each
 * bucket. This is not exhaustive over the 31-bit mantissas, but it exposes
 * carries/borrows and quotient guard transitions at all high-byte boundaries.
 * A second fixed-seed walk varies all remaining mantissa bits independently. */
static int check_div_mantissa_classes(void) {
    static const unsigned int exponent_pairs[][2] = {
        {0x80, 0x80}, {0x80, 0x81}, {0x81, 0x80},
        {0x01, 0xff}, {0xff, 0x01}, {0xfe, 0xfe}, {0xff, 0xff},
    };
    uint32_t mantissas[256];
    for (unsigned int prefix = 0; prefix < 128; ++prefix) {
        mantissas[prefix * 2] = 0x80000000u | (prefix << 24);
        mantissas[prefix * 2 + 1] = mantissas[prefix * 2] | 0x00ffffffu;
    }

    unsigned int cases = 0;
    for (unsigned int e = 0;
         e < sizeof(exponent_pairs) / sizeof(exponent_pairs[0]); ++e) {
        for (unsigned int mi = 0; mi < 256; ++mi) {
            for (unsigned int di = 0; di < 256; ++di) {
                for (unsigned int sign = 0; sign < 4; ++sign) {
                    uint8_t lb[5], rb[5], expected[5], actual[5];
                    zx48_fp left, right, result;
                    make_float(lb, exponent_pairs[e][0], mantissas[mi],
                               (sign & 1u) != 0);
                    make_float(rb, exponent_pairs[e][1], mantissas[di],
                               (sign & 2u) != 0);
                    int want_status = reference_div(lb, rb, expected);
                    zx48_fp_from_bytes(&left, lb);
                    zx48_fp_from_bytes(&right, rb);
                    int got_status = zx48_fp_div(&left, &right, &result);
                    zx48_fp_to_bytes(&result, actual);
                    ++cases;
                    if (got_status != want_status ||
                        (!want_status && memcmp(actual, expected, 5) != 0)) {
                        fprintf(stderr,
                            "DIV mantissa classes e=%02X/%02X mant=%08X/%08X sign=%u: status %d/%d\n",
                            exponent_pairs[e][0], exponent_pairs[e][1],
                            mantissas[mi], mantissas[di], sign,
                            got_status, want_status);
                        return 1;
                    }
                }
            }
        }
    }

    uint32_t state = 0x5a17c9e3u;
    for (unsigned int i = 0; i < 100000; ++i) {
        state = state * 1664525u + 1013904223u;
        uint32_t lm = 0x80000000u | (state & 0x7fffffffu);
        state = state * 1664525u + 1013904223u;
        uint32_t rm = 0x80000000u | (state & 0x7fffffffu);
        state = state * 1664525u + 1013904223u;
        unsigned int le = (state >> 24) % 255u + 1u;
        state = state * 1664525u + 1013904223u;
        unsigned int re = (state >> 24) % 255u + 1u;
        unsigned int sign = state & 3u;
        uint8_t lb[5], rb[5], expected[5], actual[5];
        zx48_fp left, right, result;
        make_float(lb, le, lm, (sign & 1u) != 0);
        make_float(rb, re, rm, (sign & 2u) != 0);
        int want_status = reference_div(lb, rb, expected);
        zx48_fp_from_bytes(&left, lb);
        zx48_fp_from_bytes(&right, rb);
        int got_status = zx48_fp_div(&left, &right, &result);
        zx48_fp_to_bytes(&result, actual);
        ++cases;
        if (got_status != want_status ||
            (!want_status && memcmp(actual, expected, 5) != 0)) {
            fprintf(stderr,
                "DIV seeded mantissa sample e=%02X/%02X mant=%08X/%08X sign=%u: status %d/%d got=%02X%02X%02X%02X%02X expected=%02X%02X%02X%02X%02X\n",
                le, re, lm, rm, sign, got_status, want_status,
                actual[0], actual[1], actual[2], actual[3], actual[4],
                expected[0], expected[1], expected[2], expected[3], expected[4]);
            return 1;
        }
    }
    printf("DIV mantissa classes OK (%u bucket-boundary and seeded cases)\n",
           cases);
    return 0;
}

int main(void) {
    const uint8_t one[5]={0x81,0,0,0,0}, half[5]={0x80,0,0,0,0};
    const uint8_t zero[5]={0,0,0,0,0};
    const uint8_t one_half[5]={0x81,0x40,0,0,0}, two[5]={0x82,0,0,0,0};
    const uint8_t three[5]={0x82,0x40,0,0,0};
    const uint8_t two_half[5]={0x82,0x20,0,0,0}, neg_one[5]={0x81,0x80,0,0,0};
    const uint8_t inv_two_pi[5]={0x7E,0x22,0xF9,0x83,0x6E};
    const uint8_t inv_ln_two[5]={0x81,0x38,0xAA,0x3B,0x29};
    zx48_fp a,b,r; uint8_t out[5]; int failures=0;
    zx48_fp_from_bytes(&a,one); zx48_fp_from_bytes(&b,one); zx48_fp_add(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("1+1",out,two);
    zx48_fp_from_bytes(&a,one_half); zx48_fp_from_bytes(&b,half); zx48_fp_add(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("1.5+.5",out,two);
    zx48_fp_from_bytes(&a,zero); zx48_fp_from_bytes(&b,half); zx48_fp_add(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("0+.5",out,half);
    zx48_fp_from_bytes(&a,one_half); zx48_fp_from_bytes(&b,two); zx48_fp_mul(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("1.5*2",out,three);
    zx48_fp_sub(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("1.5-2",out,(uint8_t[]){0x80,0x80,0,0,0});
    zx48_fp_from_bytes(&a,two); zx48_fp_from_bytes(&b,half); zx48_fp_add(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("2+.5",out,two_half);
    zx48_fp_from_bytes(&a,neg_one); zx48_fp_from_bytes(&b,one); zx48_fp_add(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("-1+1",out,(uint8_t[]){0,0,0,0,0});
    zx48_fp_from_bytes(&a,neg_one); zx48_fp_from_bytes(&b,one); zx48_fp_mul(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("-1*1",out,neg_one);
    zx48_fp_from_bytes(&a,zero); zx48_fp_from_bytes(&b,inv_two_pi); zx48_fp_mul(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("0*1/(2pi)",out,(uint8_t[]){0,0,0,0,0});
    zx48_fp_from_bytes(&a,one); zx48_fp_from_bytes(&b,inv_ln_two); zx48_fp_mul(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("1*1/ln2",out,inv_ln_two);
    const uint8_t restack_vectors[][10] = {
        {0,0,2,0,0, 0x82,0,0,0,0},
        {0,0xff,0xff,0xff,0, 0x81,0x80,0,0,0},
        {0,0xff,0xfe,0xff,0, 0x82,0x80,0,0,0},
        {0,0,0xff,0x7f,0, 0x8f,0x7f,0xfe,0,0},
        {0,0,0xff,0xff,0, 0x90,0x7f,0xff,0,0},
    };
    for (unsigned int i = 0; i < sizeof(restack_vectors) / sizeof(restack_vectors[0]); ++i) {
        zx48_fp_from_bytes(&a, restack_vectors[i]);
        if (zx48_fp_restack(&a, &r) != 0) {
            fputs("RE-STACK status mismatch\n", stderr);
            ++failures;
        }
        zx48_fp_to_bytes(&r, out);
        failures += check("RE-STACK", out, restack_vectors[i] + 5);
    }
    const uint8_t short_two[5]={0,0,2,0,0}, short_three[5]={0,0,3,0,0};
    const uint8_t short_neg_seven[5]={0,0xff,0xf9,0xff,0};
    const uint8_t short_neg_four[5]={0,0xff,0xfc,0xff,0};
    const uint8_t short_five[5]={0,0,5,0,0};
    const uint8_t short_seven[5]={0,0,7,0,0}, short_nine[5]={0,0,9,0,0};
    const uint8_t short_sixty_three[5]={0,0,63,0,0};
    const uint8_t short_neg_sixty_three[5]={0,0xff,0xc1,0xff,0};
    zx48_fp_from_bytes(&a,short_two); zx48_fp_from_bytes(&b,short_three); zx48_fp_add(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("short 2+3",out,short_five);
    zx48_fp_from_bytes(&a,short_neg_seven); zx48_fp_from_bytes(&b,short_three); zx48_fp_add(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("short -7+3",out,short_neg_four);
    zx48_fp_from_bytes(&a,short_seven); zx48_fp_from_bytes(&b,short_nine); zx48_fp_mul(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("short 7*9",out,short_sixty_three);
    zx48_fp_from_bytes(&a,short_neg_seven); zx48_fp_from_bytes(&b,short_nine); zx48_fp_mul(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("short -7*9",out,short_neg_sixty_three);
    zx48_fp_from_bytes(&a,short_two); zx48_fp_from_bytes(&b,(uint8_t[]){0x81,0x40,0,0,0}); zx48_fp_add(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("short 2+float 1.5",out,(uint8_t[]){0x82,0x60,0,0,0});
    const uint8_t short_max[5]={0,0,0xff,0xff,0};
    const uint8_t short_one[5]={0,0,1,0,0};
    zx48_fp_from_bytes(&a,short_max); zx48_fp_from_bytes(&b,short_one); zx48_fp_add(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("short 65535+1",out,(uint8_t[]){0x91,0,0,0,0});
    zx48_fp_from_bytes(&a,(uint8_t[]){0,0xff,0x18,0x02,0}); zx48_fp_from_bytes(&b,(uint8_t[]){0,0xff,0xe8,0xfd,0}); zx48_fp_add(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("short -65000-536 legacy edge",out,(uint8_t[]){0,0xff,0,0,0});
    zx48_fp_from_bytes(&a,(uint8_t[]){0x81,0,0,0,0}); zx48_fp_from_bytes(&b,(uint8_t[]){0x80,0,0,0,1}); zx48_fp_add(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("ADD_BACK low-bit carry",out,(uint8_t[]){0x81,0x40,0,0,1});
    zx48_fp_from_bytes(&a,(uint8_t[]){0x81,0,0,0,0}); zx48_fp_from_bytes(&b,(uint8_t[]){0x80,0x80,0,0,1}); zx48_fp_add(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("ADD_BACK negative carry",out,(uint8_t[]){0x80,0,0,0,0});
    /* ROM SHIFT_FP carries back only the last discarded bit. A nonzero
     * lower remainder with a clear guard bit must not round the addend up. */
    zx48_fp_from_bytes(&a,(uint8_t[]){0x7a,0x98,0xc9,0x13,0x5f}); zx48_fp_from_bytes(&b,(uint8_t[]){0x7e,0x92,0x0d,0xcd,0xed}); zx48_fp_add(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("SHIFT_FP final guard only",out,(uint8_t[]){0x7e,0x9b,0x9a,0x5f,0x23});
    zx48_fp_from_bytes(&a,(uint8_t[]){0,0xff,0xff,0xff,0}); zx48_fp_negate(&a); zx48_fp_to_bytes(&a,out); failures+=check("NEGATE short -1",out,(uint8_t[]){0,0,1,0,0});
    zx48_fp_from_bytes(&a,(uint8_t[]){0,0xff,0,0x80,0}); zx48_fp_negate(&a); zx48_fp_to_bytes(&a,out); failures+=check("NEGATE short -32768 promotion",out,(uint8_t[]){0x90,0,0,0,0});
    zx48_fp_from_bytes(&a,one); zx48_fp_from_bytes(&b,two); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("1/2",out,half);
    zx48_fp_from_bytes(&a,two); zx48_fp_from_bytes(&b,one); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("2/1",out,two);
    zx48_fp_from_bytes(&a,short_three); zx48_fp_from_bytes(&b,short_two); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("short 3/2",out,one_half);
    zx48_fp_from_bytes(&a,one); zx48_fp_from_bytes(&b,short_three); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("1/3 quotient truncation",out,(uint8_t[]){0x7f,0x2a,0xaa,0xaa,0xaa});
    zx48_fp_from_bytes(&a,neg_one); zx48_fp_from_bytes(&b,two); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("-1/2",out,(uint8_t[]){0x80,0x80,0,0,0});
    /* ROM DIVN_EXPT / TEST_NORM boundary vectors captured from 48.ROM. */
    zx48_fp_from_bytes(&a,(uint8_t[]){0x01,0,0,0,0}); zx48_fp_from_bytes(&b,one); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("DIV minimum normal / 1",out,(uint8_t[]){0x01,0,0,0,0});
    zx48_fp_from_bytes(&a,(uint8_t[]){0x01,0,0,0,0}); zx48_fp_from_bytes(&b,(uint8_t[]){0x81,0x40,0,0,0}); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("DIV low exponent edge",out,(uint8_t[]){0x01,0,0,0,0});
    zx48_fp_from_bytes(&a,(uint8_t[]){0x01,0,0,0,0}); zx48_fp_from_bytes(&b,(uint8_t[]){0x82,0x40,0,0,0}); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("DIV underflow to zero",out,zero);
    zx48_fp_from_bytes(&a,(uint8_t[]){0xff,0x7f,0xff,0xff,0xff}); zx48_fp_from_bytes(&b,two); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("DIV maximum normal / 2",out,(uint8_t[]){0xfe,0x7f,0xff,0xff,0xff});
    zx48_fp_from_bytes(&a,one); zx48_fp_from_bytes(&b,one); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("DIV exact zero remainder",out,one);
    zx48_fp_from_bytes(&a,one); zx48_fp_from_bytes(&b,(uint8_t[]){0x81,0x00,0x07,0x8a,0xdc}); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("DIV guard boundary below",out,(uint8_t[]){0x80,0x7f,0xf0,0xeb,0x2b});
    zx48_fp_from_bytes(&a,one); zx48_fp_from_bytes(&b,(uint8_t[]){0x81,0x00,0x15,0x97,0x5c}); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("DIV guard boundary above",out,(uint8_t[]){0x80,0x7f,0xd4,0xd8,0x8f});
    zx48_fp_from_bytes(&a,one); zx48_fp_from_bytes(&b,(uint8_t[]){0x81,0x60,0xc1,0x8d,0x71}); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("DIV remainder near divisor",out,(uint8_t[]){0x80,0x11,0xcb,0x2a,0x9a});
    zx48_fp_from_bytes(&a,(uint8_t[]){0xff,0x7f,0xff,0xff,0xff}); zx48_fp_from_bytes(&b,(uint8_t[]){0x80,0,0,0,0}); if (zx48_fp_div(&a,&b,&r) != 1) { fputs("division upper exponent status mismatch\n", stderr); ++failures; }
    zx48_fp_from_bytes(&a,zero); zx48_fp_from_bytes(&b,one); zx48_fp_div(&a,&b,&r); zx48_fp_to_bytes(&r,out); failures+=check("DIV zero numerator",out,zero);
    zx48_fp_from_bytes(&a,one); zx48_fp_from_bytes(&b,zero); if (zx48_fp_div(&a,&b,&r) != 2) { fputs("division by zero status mismatch\n", stderr); ++failures; }
    zx48_fp_from_bytes(&a,one); zx48_fp_from_bytes(&b,(uint8_t[]){1,0,0,0,0}); if (zx48_fp_div(&a,&b,&r) != 1) { fputs("division overflow status mismatch\n", stderr); ++failures; }
    failures += check_div_exponent_matrix();
    failures += check_div_mantissa_classes();
    puts(failures ? "ZX48 FP core FAILED" : "ZX48 FP core OK"); return failures != 0;
}
