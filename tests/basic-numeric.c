#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Exercise the interpreter's actual static expression parser and arithmetic. */
#include "../src/user/basic.c"

static int test_inkey = -1;
static const unsigned char *test_file_data;
static unsigned int test_file_size;
static char test_output[256];
static unsigned int test_output_length;
int zx_inkey(void) { return test_inkey; }
int zx_check_break(void) { return 0; }
int zx_get_key(void) { return 0; }
int zx_put_char(int character) { (void)character; return 0; }
unsigned long zx_ticks(void) { return 0; }
int zx_write_file(const char *path, const char *buffer, zx_size_t length) {
    (void)path; (void)buffer; (void)length; return -1;
}
int zx_delete_path(const char *path) { (void)path; return -1; }
int zx_gfx_border(int color) { (void)color; return 0; }
int zx_gfx_plot(int x, int y) { (void)x; (void)y; return 0; }
int zx_gfx_set_udg(unsigned int index, const unsigned char rows[8]) {
    (void)index; (void)rows; return 0;
}
int zx_beep(unsigned int frequency_hz, unsigned int ticks) {
    (void)frequency_hz; (void)ticks; return 0;
}
int zx_write(const char *text, zx_size_t length) {
    for (zx_size_t i = 0; i < length && test_output_length + 1 < sizeof(test_output); ++i)
        test_output[test_output_length++] = text[i];
    test_output[test_output_length] = '\0';
    return (int)length;
}
int zx_read_file(const char *path, char *buffer, zx_size_t capacity) {
    (void)path;
    if (!test_file_data || test_file_size > capacity) return -1;
    for (unsigned int i = 0; i < test_file_size; ++i)
        buffer[i] = (char)test_file_data[i];
    return (int)test_file_size;
}
int zx_gfx_mode(int enabled) { (void)enabled; return 0; }
int zx_gfx_clear(void) { return 0; }
int zx_gfx_scroll(void) { return 0; }
int zx_gfx_point(int x, int y) { (void)x; (void)y; return 0; }
int zx_gfx_read_byte(unsigned int address) { (void)address; return 0; }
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

    static const unsigned char spectrum_program[] = {
        0x00, 0x0a, 0x07, 0x00, 0xf5, ' ', '"', 'O', 'K', '"', 0x0d,
        0x00, 0x14, 0x0d, 0x00, 0xf1, ' ', 'A', '=', '4', '2', 0x0e,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x0d,
        0x00, 0x1e, 0x12, 0x00, 0xe4, ' ', 'P', 'R', 'I', 'N', 'T', ',',
        '4', '2', ':', 0xf5, ' ', '"', 'O', 'K', '"', 0x0d,
        0x00, 0x28, 0x06, 0x00, 0xf5, ' ', '"', 0x90, '"', 0x0d,
        0x00, 0x32, 0x06, 0x00, 0xf5, ' ', '"', 0x80, '"', 0x0d,
        0x00, 0x00
    };
    test_file_data = spectrum_program;
    test_file_size = sizeof(spectrum_program);
    if (load_program("\"TEST.P\"") != BASIC_OK || program_count != 5 ||
        program[0].number != 10 || strcmp(program[0].text, "PRINT \"OK\"") != 0 ||
        program[1].number != 20 || strcmp(program[1].text, "LET A=42") != 0 ||
        program[2].number != 30 ||
        strcmp(program[2].text, "DATA PRINT,42:PRINT \"OK\"") != 0 ||
        program[3].number != 40 || (unsigned char)program[3].text[7] != 0x80 ||
        program[3].text[8] != '"' || program[3].text[9] != '\0' ||
        program[4].number != 50 || (unsigned char)program[4].text[7] != 0x95 ||
        program[4].text[8] != '"' || program[4].text[9] != '\0') {
        fprintf(stderr, "tokenized: count=%u line0=%u [%s] line1=%u [%s] line2=%u [%s] line3=%u [%s] line4=%u [%s]\n",
                program_count, program[0].number, program[0].text,
                program[1].number, program[1].text, program[2].number,
                program[2].text, program[3].number, program[3].text,
                program[4].number, program[4].text);
        fputs("Spectrum tokenized BASIC import failed\n", stderr);
        return 1;
    }

    /* A real TAP program stores lower-case ASCII variable names alongside
     * uppercase keyword tokens.  Line 130 uses LET j=INT(200+RND*1000). */
    static const unsigned char lowercase_spectrum_line[] = {
        0xf1, 'j', '=', 0xba, '(', '2', '0', '0', 0x0e,
        0x00, 0x00, 0xc8, 0x00, 0x00, '+', 0xa5, '*',
        '1', '0', '0', '0', 0x0e, 0x00, 0x00, 0xe8,
        0x03, 0x00, ')', 0x0d
    };
    char decoded_line[BASIC_LINE_TEXT];
    int decoded_length = decode_spectrum_line(lowercase_spectrum_line,
        sizeof(lowercase_spectrum_line), decoded_line);
    if (decoded_length <= 0) {
        fputs("Lowercase Spectrum line failed to decode\n", stderr);
        return 1;
    }
    decoded_line[decoded_length] = '\0';
    if (strcmp(decoded_line, "LET J=INT (200+RND *1000)") != 0 ||
        execute_let(command_argument(decoded_line, "LET")) != BASIC_OK ||
        fixed_round(variables['J' - 'A']) < 200 ||
        fixed_round(variables['J' - 'A']) > 1199) {
        fprintf(stderr, "Spectrum lowercase numeric line decoded as [%s]\n",
                decoded_line);
        return 1;
    }

    int branch = 0;
    unsigned int branch_target = 0;
    if (execute_statement("ON 2 GO TO 100,200,300", &branch,
                          &branch_target) != BASIC_OK ||
        branch != 1 || branch_target != 200) {
        fputs("ON GO TO did not select the indexed line target\n", stderr);
        return 1;
    }
    branch = 0;
    branch_target = 0;
    if (execute_statement("ON 2 GO SUB 100,200", &branch,
                          &branch_target) != BASIC_OK ||
        branch != 3 || branch_target != 200) {
        fputs("ON GO SUB did not select a subroutine target\n", stderr);
        return 1;
    }
    branch = 0;
    branch_target = 0;
    if (execute_statement("ON 0 GO TO 100,200", &branch,
                          &branch_target) != BASIC_OK || branch != 0) {
        fputs("Out-of-range ON selector should not branch\n", stderr);
        return 1;
    }

    static const unsigned char malformed_program[] = {0x00, 0x0a, 0x03, 0x00, 0xf5};
    test_file_data = malformed_program;
    test_file_size = sizeof(malformed_program);
    if (load_program("\"BROKEN.P\"") != BASIC_BAD_FILE_FORMAT || program_count != 5 ||
        program[0].number != 10) {
        fputs("Malformed Spectrum import changed the active BASIC program\n", stderr);
        return 1;
    }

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
    test_inkey = '\n';
    if (evaluate_string("INKEY$", text, sizeof(text)) != BASIC_OK || text[0] != '\n' || text[1] != '\0') {
        fputs("INKEY$ did not preserve the Spectrum ENTER control code\n", stderr);
        return 1;
    }
    test_inkey = '\t';
    if (evaluate_string("INKEY$", text, sizeof(text)) != BASIC_OK || text[0] != '\t' || text[1] != '\0') {
        fputs("INKEY$ did not preserve the Spectrum TAB control code\n", stderr);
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
    execution_count = 6;
    execution[0].number = 10;
    strcpy(execution[0].text, "GOSUB 100");
    execution[1].number = 20;
    strcpy(execution[1].text, "NEXT J");
    execution[2].number = 30;
    strcpy(execution[2].text, "END");
    execution[3].number = 100;
    strcpy(execution[3].text, "FOR J=1 TO 1");
    execution[4].number = 110;
    strcpy(execution[4].text, "RETURN");
    execution[5].number = 120;
    strcpy(execution[5].text, "NEXT J");
    continuation_pc = continuation_steps = 0;
    continuation_loop_depth = continuation_return_depth = 0;
    continuation_valid = 0;
    test_output_length = 0;
    test_output[0] = '\0';
    execute_program();
    if (strstr(test_output, "?NEXT WITHOUT FOR") == 0) {
        fprintf(stderr, "GOSUB leaked its local FOR loop to caller: [%s]\n", test_output);
        return 1;
    }
    execution_count = 4;
    execution[0].number = 10;
    strcpy(execution[0].text, "GOSUB 100");
    execution[1].number = 20;
    strcpy(execution[1].text, "END");
    execution[2].number = 100;
    strcpy(execution[2].text, "STOP");
    execution[3].number = 110;
    strcpy(execution[3].text, "RETURN");
    continuation_pc = continuation_steps = 0;
    continuation_loop_depth = continuation_return_depth = 0;
    continuation_valid = 0;
    test_output_length = 0;
    test_output[0] = '\0';
    execute_program();
    if (!continuation_valid || continuation_return_depth != 1) {
        fputs("STOP did not preserve the active GOSUB frame\n", stderr);
        return 1;
    }
    continue_program();
    if (strstr(test_output, "?RETURN WITHOUT GOSUB") != 0 || continuation_valid) {
        fprintf(stderr, "CONTINUE did not resume through RETURN: [%s]\n", test_output);
        return 1;
    }
    execution_count = 6;
    execution[0].number = 10;
    strcpy(execution[0].text, "ON A GO SUB 100,200");
    execution[1].number = 20;
    strcpy(execution[1].text, "END");
    execution[2].number = 100;
    strcpy(execution[2].text, "LET B=1");
    execution[3].number = 110;
    strcpy(execution[3].text, "RETURN");
    execution[4].number = 200;
    strcpy(execution[4].text, "LET B=2");
    execution[5].number = 210;
    strcpy(execution[5].text, "RETURN");
    variables['A' - 'A'] = 2 * BASIC_FIXED_ONE;
    variable_set['A' - 'A'] = 1;
    variable_set['B' - 'A'] = 0;
    continuation_pc = continuation_steps = 0;
    continuation_loop_depth = continuation_return_depth = 0;
    continuation_valid = 0;
    execute_program();
    if (!variable_set['B' - 'A'] ||
        variables['B' - 'A'] != 2 * BASIC_FIXED_ONE) {
        fprintf(stderr, "ON GO SUB executed the wrong branch: B=%lld\n",
                variables['B' - 'A']);
        return 1;
    }
    puts("BASIC numeric expressions, INKEY$, and SCREEN$ OK");
    return 0;
}
