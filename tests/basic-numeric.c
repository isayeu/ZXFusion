#include <stdio.h>
#include <stdlib.h>

/* Exercise the interpreter's actual static expression parser and arithmetic. */
#include "../src/user/basic.c"

int zx_inkey(void) { return -1; }
int zx_gfx_mode(int enabled) { (void)enabled; return 0; }
int zx_gfx_clear(void) { return 0; }
int zx_gfx_point(int x, int y) { (void)x; (void)y; return 0; }
int zx_gfx_colors(int ink, int paper) { (void)ink; (void)paper; return 0; }

static void expect_number(const char *expression, long long expected,
                          long long tolerance) {
    long long value = 0;
    int error = evaluate_expression(expression, &value);
    long long difference = value > expected ? value - expected : expected - value;
    if (error != BASIC_OK || difference > tolerance) {
        fprintf(stderr, "%s: error=%d value=%lld expected=%lld tolerance=%lld\n",
                expression, error, value, expected, tolerance);
        exit(1);
    }
}

static void expect_error(const char *expression, int expected_error) {
    long long value = 0;
    int error = evaluate_expression(expression, &value);
    if (error != expected_error) {
        fprintf(stderr, "%s: error=%d expected error=%d\n",
                expression, error, expected_error);
        exit(1);
    }
}

int main(void) {
    expect_number("1E3", 1000 * BASIC_FIXED_ONE, 0);
    expect_number("1E12", 1000000000000LL * BASIC_FIXED_ONE, 0);
    expect_number("1.25E-2", 819, 1);
    expect_number(".5E+1", 5 * BASIC_FIXED_ONE, 0);
    expect_number(".000000000000001E20", 100000 * BASIC_FIXED_ONE, 0);
    expect_number("1.234567890123456", 80909, 2);
    expect_number("2^0.5", 92682, 8);
    expect_number("9^0.5", 3 * BASIC_FIXED_ONE, 40);
    expect_number("2^-0.5", 46341, 8);
    expect_error("(-2)^0.5", BASIC_ILLEGAL_ARGUMENT);
    expect_error("0^-1", BASIC_DIVISION_BY_ZERO);
    puts("BASIC numeric expressions OK");
    return 0;
}
