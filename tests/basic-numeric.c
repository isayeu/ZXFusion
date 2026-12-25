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
static unsigned char test_attributes[768];
static unsigned char test_bitmap[6144];
static unsigned int test_spectrum_port, test_spectrum_value = 0xbf;
static int test_gfx_ink, test_gfx_paper = 7, test_gfx_bright;
static int (*test_inkey_hook)(void);
static int (*test_break_hook)(void);
int zx_inkey(void) { return test_inkey_hook ? test_inkey_hook() : test_inkey; }
int zx_check_break(void) { return test_break_hook ? test_break_hook() : 0; }
int zx_get_key(void) { return 0; }
int zx_put_char(int character) { (void)character; return 0; }
unsigned long zx_ticks(void) { return 0; }
int zx_write_file(const char *path, const char *buffer, zx_size_t length) {
    (void)path; (void)buffer; (void)length; return -1;
}
static unsigned char saved_file[65536];
static unsigned int saved_size;
int zx_replace_file(const char *path, const char *buffer, zx_size_t length) {
    if (strncmp(path,"/HOME/",6) || length>sizeof(saved_file)) return -1;
    memcpy(saved_file,buffer,length); saved_size=(unsigned int)length; return 0;
}
int zx_delete_path(const char *path) { (void)path; return -1; }
static zx_dir_entry test_directory[4];
static unsigned int test_directory_count;
static char test_cwd[64] = "/HOME";
static char test_move_source[64];
static char test_move_destination[64];
static int test_move_result;
int zx_getcwd(char *buffer, zx_size_t capacity) {
    unsigned int length = (unsigned int)strlen(test_cwd);
    if (length + 1 > capacity) return -1;
    memcpy(buffer, test_cwd, length + 1);
    return (int)length;
}
int zx_list_directory(const char *path, zx_dir_entry *entries,
                      unsigned int capacity) {
    (void)path;
    if (test_directory_count > capacity) return -1;
    for (unsigned int i = 0; i < test_directory_count; ++i)
        entries[i] = test_directory[i];
    return (int)test_directory_count;
}
int zx_move_file(const char *source, const char *destination) {
    strncpy(test_move_source, source, sizeof(test_move_source) - 1);
    test_move_source[sizeof(test_move_source) - 1] = '\0';
    strncpy(test_move_destination, destination, sizeof(test_move_destination) - 1);
    test_move_destination[sizeof(test_move_destination) - 1] = '\0';
    return test_move_result;
}
int zx_gfx_border(int color) { (void)color; return 0; }
int zx_gfx_plot(int x, int y) { (void)x; (void)y; return 0; }
int zx_gfx_set_udg(unsigned int index, const unsigned char rows[8]) {
    (void)index; (void)rows; return 0;
}
int zx_beep(unsigned int frequency_hz, unsigned int ticks) {
    (void)frequency_hz; (void)ticks; return 0;
}
static unsigned int test_beep_frequency;
static unsigned int test_beep_microseconds;
int zx_beep_us(unsigned int frequency_hz, unsigned int microseconds) {
    test_beep_frequency = frequency_hz;
    test_beep_microseconds = microseconds;
    return 0;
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
int zx_gfx_clear(void) {
    memset(test_attributes, test_gfx_ink | (test_gfx_paper << 3) |
           (test_gfx_bright << 6), sizeof(test_attributes));
    return 0;
}
int zx_gfx_scroll(void) { return 0; }
int zx_gfx_point(int x, int y) { (void)x; (void)y; return 0; }
int zx_gfx_read_byte(unsigned int address) {
    if (address >= 16384 && address < 22528) return test_bitmap[address - 16384];
    return address >= 22528 && address < 23296 ? test_attributes[address - 22528] : 0;
}
int zx_gfx_write_byte(unsigned int address, unsigned int value) {
    if (address < 16384 || address >= 22528 || value > 255) return -1;
    test_bitmap[address - 16384] = (unsigned char)value;
    return 0;
}
int zx_spectrum_in(unsigned int port) {
    test_spectrum_port = port;
    return port & 1u ? 255 : (int)test_spectrum_value;
}
int zx_gfx_write_attribute(unsigned int address, unsigned int value) {
    if (address < 22528 || address >= 23296 || value > 255) return -1;
    test_attributes[address - 22528] = (unsigned char)value;
    return 0;
}
int zx_gfx_colors(int ink, int paper) { test_gfx_ink = ink; test_gfx_paper = paper; return 0; }
int zx_gfx_style(int bright, int inverse) { test_gfx_bright = bright; (void)inverse; return 0; }
int zx_gfx_text_at(unsigned int column, unsigned int row, const char *text,
                   zx_size_t length, unsigned int flags) {
    (void)text;
    for (unsigned int i = 0; i < length; ++i)
        test_attributes[row * 32 + column + i] = (unsigned char)(test_gfx_ink |
            (test_gfx_paper << 3) | (test_gfx_bright << 6) | ((flags & 2u) << 6));
    return 0;
}
int zx_console_clear(void) { return 0; }
int zx_console_rows(void) { return 24; }
int zx_console_scroll(void) { return 0; }
int zx_console_draw_at(unsigned int column, unsigned int row, const char *text,
                       zx_size_t length, unsigned int attribute) {
    (void)text;
    for (unsigned int i = 0; i < length; ++i)
        test_attributes[row * 32 + column + i] = (unsigned char)((attribute & 7u) |
            ((attribute >> 1) & 56u) | ((attribute & 8u) << 3) |
            ((attribute & ZX_CONSOLE_PRINT_FLASH) ? 128u : 0));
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

static void check_spectrum_playfield(int graphics) {
    graphics_enabled = graphics;
    graphics_ink = 0;
    graphics_paper = 7;
    graphics_bright = graphics_flash = graphics_inverse = graphics_over = 0;
    if (print_clear_screen() != BASIC_OK) exit(1);
    graphics_ink = 8;
    /* Snake's board relies on the comma filling columns 1..15, followed
     * by four literal spaces at 16..19. The wall at column 20 must survive. */
    if (execute_print("PAPER 0;AT 9,1,\"    \"") != BASIC_OK) exit(1);
    expect_number("PEEK (22528+9*32+1)", 0, 0);
    expect_number("PEEK (22528+9*32+15)", 0, 0);
    expect_number("PEEK (22528+9*32+19)", 0, 0);
    expect_number("PEEK (22528+9*32+20)", 56 * BASIC_FIXED_ONE, 0);
    expect_number("ATTR(9,20)", 56 * BASIC_FIXED_ONE, 0);
    if (graphics_ink != 8 || graphics_paper != 7) {
        fputs("Inline PRINT colors escaped into the next statement\n", stderr);
        exit(1);
    }
    if (execute_poke("22826,54") != BASIC_OK ||
        execute_print("INK 8;PAPER 8;AT 9,10;\"Q\"") != BASIC_OK) exit(1);
    expect_number("ATTR(9,10)", 54 * BASIC_FIXED_ONE, 0);
    expect_number("PEEK 22826", 54 * BASIC_FIXED_ONE, 0);
    expect_number("CODE SCREEN$(9,10)", 81 * BASIC_FIXED_ONE, 0);
    if (execute_poke("22826,0") != BASIC_OK) exit(1);
    expect_number("ATTR(9,10)", 0, 0);
    expect_number("CODE SCREEN$(9,10)", 81 * BASIC_FIXED_ONE, 0);
    if (execute_print("INK 7;PAPER 8;AT 9,5;\"*\"") != BASIC_OK) exit(1);
    expect_number("ATTR(9,5)", 7 * BASIC_FIXED_ONE, 0);
    expect_number("PEEK (22528+9*32+5)", 7 * BASIC_FIXED_ONE, 0);
    /* A second RUN/CLS after Snake's permanent PAPER 8 keeps the previous
       default white paper; it must not turn the walls into black playfield. */
    graphics_paper = 8;
    if (set_graphics_colors() != BASIC_OK || print_clear_screen() != BASIC_OK) exit(1);
    expect_number("ATTR(9,20)", 56 * BASIC_FIXED_ONE, 0);
    expect_number("PEEK 23693", 56 * BASIC_FIXED_ONE, 0);
    graphics_enabled = 0;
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
    if (evaluate_string("CHR$ (81)", text, sizeof(text)) != BASIC_OK ||
        strcmp(text, "Q") != 0 ||
        evaluate_string("STR$ (42)", text, sizeof(text)) != BASIC_OK ||
        strcmp(text, "42") != 0) {
        fprintf(stderr, "String function with token spacing failed: [%s]\n", text);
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
    test_beep_frequency = 0;
    test_beep_microseconds = 0;
    if (execute_beep("0.125,0") != BASIC_OK ||
        test_beep_frequency != 131 || test_beep_microseconds != 125000) {
        fputs("BEEP did not pass a rounded microsecond duration\n", stderr);
        return 1;
    }
    test_beep_microseconds = 0;
    if (execute_beep("601,0") != BASIC_ILLEGAL_ARGUMENT ||
        test_beep_microseconds != 0) {
        fputs("BEEP accepted a duration beyond its limit\n", stderr);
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

    /* Some valid TAP files, including SPACE10.TAP, begin with line 0. Its
       number shares the prefix of the optional zero-filled end marker. */
    unsigned char zero_line_tap[47] = {
        19, 0, 0, 0, 'Z', 'E', 'R', 'O', ' ', ' ', ' ', ' ', ' ', ' ',
        22, 0, 0, 0x80, 22, 0, 0,
        24, 0, 0xff,
        0, 0, 7, 0, 0xf5, ' ', '"', 'O', 'K', '"', 0x0d,
        0, 1, 7, 0, 0xf5, ' ', '"', 'H', 'I', '"', 0x0d,
        0
    };
    for (unsigned int i = 2; i < 20; ++i) zero_line_tap[20] ^= zero_line_tap[i];
    for (unsigned int i = 23; i < 46; ++i) zero_line_tap[46] ^= zero_line_tap[i];
    test_file_data = zero_line_tap;
    test_file_size = sizeof(zero_line_tap);
    if (load_program("\"ZERO.TAP\"") != BASIC_OK || program_count != 2 ||
        program[0].number != 0 || strcmp(program[0].text, "PRINT \"OK\"") != 0 ||
        program[1].number != 1 || strcmp(program[1].text, "PRINT \"HI\"") != 0) {
        fputs("TAP import with BASIC line 0 failed\n", stderr);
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
    long long screen_code = 0;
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
    if (evaluate_string("SCREEN$(23,0)", text, sizeof(text)) != BASIC_OK ||
        evaluate_expression("ATTR(23,0)", &screen_code) != BASIC_OK ||
        execute_print("AT 22,0;\"X\"") != BASIC_GRAPHICS_RANGE) {
        fputs("Spectrum screen read/PRINT AT row bounds are incorrect\n", stderr);
        return 1;
    }
    basic_screen[3][2] = 'Q';
    if (evaluate_expression("CODE SCREEN$ (3,2)", &screen_code) != BASIC_OK ||
        screen_code != 'Q' * BASIC_FIXED_ONE) {
        fputs("Spectrum CODE SCREEN$ expression with spaced parentheses failed\n", stderr);
        return 1;
    }
    print_row = 4;
    print_column = 3;
    basic_screen[4][10] = 'X';
    if (print_comma(&style) != BASIC_OK || print_column != 16 ||
        basic_screen[4][10] != ' ' || test_attributes[4 * 32 + 10] != 7) {
        fputs("PRINT comma did not fill the zone with spaces and attributes\n", stderr);
        return 1;
    }
    if (execute_poke("22826,54") != BASIC_OK ||
        basic_attributes[9][10] != 54) {
        fputs("POKE did not update Spectrum display attribute RAM\n", stderr);
        return 1;
    }
    print_row = BASIC_SCREEN_ROWS - 1;
    print_column = 0;
    basic_screen[0][0] = 'A';
    basic_screen[BASIC_SCREEN_ROWS - 1][0] = 'Z';
    if (print_newline() != BASIC_OK || basic_screen[0][0] != ' ' ||
        basic_screen[BASIC_SPECTRUM_TEXT_ROWS][0] != 'Z') {
        fputs("SCREEN$ screen scrolling failed\n", stderr);
        return 1;
    }
    if (print_clear_screen() != BASIC_OK ||
        basic_screen[BASIC_SPECTRUM_TEXT_ROWS][0] != ' ') {
        fputs("SCREEN$ screen clear failed\n", stderr);
        return 1;
    }

    char print_value[BASIC_LINE_TEXT];
    unsigned int print_length;
    int print_numeric;
    if (format_print_item("PEEK 22528", print_value, sizeof(print_value),
                          &print_length, &print_numeric) != BASIC_OK ||
        !print_numeric || strcmp(print_value, "56") != 0 ||
        format_print_item("PI", print_value, sizeof(print_value),
                          &print_length, &print_numeric) != BASIC_OK ||
        !print_numeric || strcmp(print_value, "3.141586") != 0) {
        fprintf(stderr, "PRINT numeric function rendered as [%s]\n", print_value);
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

    /* Reproduce the first Snake TAP loop's line 7 with its initialized
     * variables.  It combines Spectrum PRINT AT/CHR$, PEEK and colon-separated
     * LET statements, which used to be reported as an undefined variable. */
    program_count = 4;
    program[0].number = 10;
    strcpy(program[0].text, "LET A=22528:LET H=22826:LET D=1");
    program[1].number = 20;
    strcpy(program[1].text, "LET F=INT ((H-A)/32):LET E=H-A-F*32");
    program[2].number = 30;
    strcpy(program[2].text,
           "PRINT AT F,E;CHR$ (D+80):LET H=H+D:LET Z=PEEK H:PRINT AT 0,21;\"to move\"");
    program[3].number = 40;
    strcpy(program[3].text, "STOP");
    test_output_length = 0;
    test_output[0] = '\0';
    run_program(0);
    if (strstr(test_output, "?UNDEFINED VARIABLE") != 0 ||
        !variable_set['Z' - 'A']) {
        fprintf(stderr, "Snake TAP line 7 regression: [%s]\n", test_output);
        return 1;
    }
    check_spectrum_playfield(0);
    check_spectrum_playfield(1);
    if (execute_poke("23693,6") != BASIC_OK ||
        execute_poke("65024,123") != BASIC_OK ||
        execute_poke("16384,170") != BASIC_OK) {
        fputs("Spectrum POKE memory mapping failed\n", stderr);
        return 1;
    }
    expect_number("PEEK 23693", 6 * BASIC_FIXED_ONE, 0);
    expect_number("PEEK 65024", 123 * BASIC_FIXED_ONE, 0);
    expect_number("PEEK 16384", 170 * BASIC_FIXED_ONE, 0);
    test_spectrum_value = 190;
    expect_number("IN 32766", 190 * BASIC_FIXED_ONE, 0);
    expect_number("1=1>0.5", BASIC_FIXED_ONE, 0);
    char conditional_string[16];
    if (evaluate_string("\"ACTIVE\" AND 0", conditional_string,
                        sizeof(conditional_string)) != BASIC_OK ||
        conditional_string[0] != '\0' ||
        evaluate_string("\"ACTIVE\" AND 1", conditional_string,
                        sizeof(conditional_string)) != BASIC_OK ||
        strcmp(conditional_string, "ACTIVE") != 0) {
        fputs("Spectrum string AND failed\n", stderr);
        return 1;
    }
    if (test_spectrum_port != 32766 ||
        execute_poke("65536,1") != BASIC_ILLEGAL_ARGUMENT) {
        fputs("Spectrum port/address range failed\n", stderr);
        return 1;
    }
    program_count = 2;
    program[0].number = 10;
    strcpy(program[0].text, "GO TO 9999");
    program[1].number = 20;
    strcpy(program[1].text, "LET A=1/0");
    test_output_length = 0;
    test_output[0] = '\0';
    run_program(0);
    if (test_output_length != 0) {
        fprintf(stderr, "GO TO past the last line should finish normally: %s\n", test_output);
        return 1;
    }
    if (save_program("/HOME/NEW.BAS") != BASIC_OK ||
        saved_size != strlen("10 GO TO 9999\n20 LET A=1/0\n") ||
        memcmp(saved_file,"10 GO TO 9999\n20 LET A=1/0\n",saved_size)) {
        fputs("BASIC atomic program save failed\n",stderr); return 1;
    }
    test_file_data=saved_file; test_file_size=saved_size;
    program_count=0;
    if (load_program("/HOME/NEW.BAS") != BASIC_OK || program_count!=2) {
        fputs("BASIC saved program reload failed\n",stderr); return 1;
    }
    numeric_array_set[0]=1; numeric_array_counts[0]=1;
    numeric_array_extents[0][0]=2;
    numeric_arrays[0][0]=42; numeric_arrays[0][1]=99;
    if (execute_array_file("/HOME/NEW.DAT DATA A()",1)!=BASIC_OK || saved_size!=32) {
        fputs("BASIC atomic array save failed\n",stderr); return 1;
    }
    test_file_data=saved_file; test_file_size=saved_size;
    numeric_arrays[0][0]=numeric_arrays[0][1]=0;
    if (execute_array_file("/HOME/NEW.DAT DATA A()",0)!=BASIC_OK ||
        numeric_arrays[0][0]!=42 || numeric_arrays[0][1]!=99) {
        fputs("BASIC compact array reload failed\n",stderr); return 1;
    }
    test_directory_count = 2;
    memset(test_directory, 0, sizeof(test_directory));
    strcpy(test_directory[0].name, "HELLO.BAS");
    test_directory[0].size = 123;
    strcpy(test_directory[1].name, "TREE/");
    test_directory[1].is_directory = 1;
    test_output_length = 0;
    test_output[0] = '\0';
    branch = 0;
    branch_target = 0;
    if (execute_statement("CAT", &branch, &branch_target) != BASIC_OK ||
        strcmp(test_output,
               "HELLO.BAS     123 B\nTREE/         DIR\n") != 0) {
        fprintf(stderr, "BASIC CAT output mismatch: [%s]\n", test_output);
        return 1;
    }
    test_directory_count = 0;
    test_output_length = 0;
    test_output[0] = '\0';
    if (execute_statement("CAT", &branch, &branch_target) != BASIC_OK ||
        strcmp(test_output, "DIRECTORY EMPTY\n") != 0) {
        fprintf(stderr, "BASIC empty CAT output mismatch: [%s]\n", test_output);
        return 1;
    }
    test_move_result = 0;
    test_move_source[0] = '\0';
    test_move_destination[0] = '\0';
    if (execute_statement("MOVE \"OLD.TXT\" TO \"NEW.TXT\"",
                          &branch, &branch_target) != BASIC_OK ||
        strcmp(test_move_source, "OLD.TXT") != 0 ||
        strcmp(test_move_destination, "NEW.TXT") != 0) {
        fputs("BASIC MOVE did not pass source and destination\n", stderr);
        return 1;
    }
    test_move_result = -1;
    if (execute_statement("MOVE \"A\" TO \"B\"",
                          &branch, &branch_target) != BASIC_FILE_ERROR) {
        fputs("BASIC MOVE failure was not reported\n", stderr);
        return 1;
    }
    puts("BASIC numeric expressions, screen attributes, INKEY$, SCREEN$, CAT/MOVE, atomic program/array SAVE OK");
    return 0;
}
