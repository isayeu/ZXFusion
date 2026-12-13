#include <stdio.h>
#include <stdlib.h>

/* Exercise the interpreter's actual static expression parser and arithmetic. */
#include "../src/user/basic.c"

static int test_inkey = -1;
int zx_inkey(void) { return test_inkey; }
int zx_gfx_mode(int enabled) { (void)enabled; return 0; }
int zx_gfx_clear(void) { return 0; }
int zx_gfx_scroll(void) { return 0; }
int zx_gfx_point(int x, int y) { (void)x; (void)y; return 0; }
int zx_gfx_colors(int ink, int paper) { (void)ink; (void)paper; return 0; }
int zx_gfx_style(int bright, int inverse) { (void)bright; (void)inverse; return 0; }
int zx_gfx_text_at(unsigned int column, unsigned int row, const char *text,
                   zx_size_t length, unsigned int flags) {
    (void)column; (void)row; (void)text; (void)length; (void)flags;
    return 0;
}
int zx_console_clear(void) { return 0; }
int zx_console_rows(void) { return 24; }
int zx_console_scroll(void) { return 0; }
int zx_console_draw_at(unsigned int column, unsigned int row, const char *text,
                       zx_size_t length, unsigned int attribute) {
    (void)column; (void)row; (void)text; (void)length; (void)attribute;
    return 0;
}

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
    basic_print_style style = {7, 0, 0, 0, 0, 0};
    char text[BASIC_STRING_LENGTH];

    test_inkey = 'x';
    if (evaluate_string("INKEY$", text, sizeof(text)) != BASIC_OK ||
        text[0] != 'x' || text[1] != '\0') {
        fputs("INKEY$ did not return the held printable key\n", stderr);
        return 1;
    }
    test_inkey = ZX_KEY_UP;
    if (evaluate_string("INKEY$", text, sizeof(text)) != BASIC_OK || text[0] != '\0') {
        fputs("INKEY$ exposed a platform-only special key\n", stderr);
        return 1;
    }
    test_inkey = -1;
    if (evaluate_string("INKEY$", text, sizeof(text)) != BASIC_OK || text[0] != '\0') {
        fputs("INKEY$ should be empty when no key is held\n", stderr);
        return 1;
    }

    print_screen_ready = 0;
    print_row = print_column = 0;
    reset_basic_screen();
    if (print_character('Z', &style) != BASIC_OK ||
        evaluate_string("SCREEN$(0,0)", text, sizeof(text)) != BASIC_OK ||
        text[0] != 'Z' || text[1] != '\0') {
        fputs("SCREEN$ did not read the BASIC text screen\n", stderr);
        return 1;
    }
    if (evaluate_string("SCREEN$(0,0)(1)", text, sizeof(text)) != BASIC_OK ||
        text[0] != 'Z') {
        fputs("SCREEN$ string slicing failed\n", stderr);
        return 1;
    }
    print_row = 3;
    print_column = 2;
    if (print_character('Q', &style) != BASIC_OK ||
        evaluate_string("SCREEN$(3,2)", text, sizeof(text)) != BASIC_OK ||
        text[0] != 'Q') {
        fputs("SCREEN$ PRINT AT coordinate tracking failed\n", stderr);
        return 1;
    }
    if (evaluate_string("SCREEN$(24,0)", text, sizeof(text)) !=
        BASIC_ILLEGAL_ARGUMENT) {
        fputs("SCREEN$ accepted an out-of-range screen row\n", stderr);
        return 1;
    }
    print_row = BASIC_SCREEN_ROWS - 1;
    print_column = 0;
    basic_screen[0][0] = 'A';
    basic_screen[BASIC_SCREEN_ROWS - 1][0] = 'Z';
    if (print_newline() != BASIC_OK || basic_screen[0][0] != ' ' ||
        evaluate_string("SCREEN$(22,0)", text, sizeof(text)) != BASIC_OK ||
        text[0] != 'Z') {
        fputs("SCREEN$ screen scrolling failed\n", stderr);
        return 1;
    }
    if (print_clear_screen() != BASIC_OK ||
        evaluate_string("SCREEN$(22,0)", text, sizeof(text)) != BASIC_OK ||
        text[0] != ' ') {
        fputs("SCREEN$ screen clear failed\n", stderr);
        return 1;
    }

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
    puts("BASIC numeric expressions, INKEY$, and SCREEN$ OK");
    return 0;
}
