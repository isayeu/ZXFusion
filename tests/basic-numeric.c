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
static unsigned int math_trace_count;
static unsigned int math_trace_operations;
static unsigned int math_trace_phases;
static FILE *math_trace_file;
static void record_math_trace(unsigned int operation, const char *phase,
                              unsigned int step, const char *kind,
                              const unsigned char value[5]) {
    if (operation >= 1 && operation <= 6)
        math_trace_operations |= 1u << operation;
    if (strcmp(phase, "range-reduction") == 0) math_trace_phases |= 1u;
    if (strcmp(phase, "series") == 0) math_trace_phases |= 2u;
    if (strcmp(phase, "exponent-scaling") == 0) math_trace_phases |= 4u;
    if (math_trace_file)
        fprintf(math_trace_file, "op=%02X phase=%s step=%u kind=%s value=%02X%02X%02X%02X%02X\n",
                operation, phase, step, kind, value[0], value[1], value[2], value[3], value[4]);
    ++math_trace_count;
}
int zx_inkey(void) { return test_inkey_hook ? test_inkey_hook() : test_inkey; }
int zx_check_break(void) { return test_break_hook ? test_break_hook() : 0; }
int zx_get_key(void) { return 0; }
int zx_put_char(int character) { (void)character; return 0; }
unsigned long zx_ticks(void) { return 0; }
int zx_write_file(const char *path, const char *buffer, zx_size_t length) {
    (void)path; (void)buffer; (void)length; return -1;
}
int zx_file_open(const char *path, unsigned int flags) {
    (void)path; (void)flags; return -1;
}
int zx_file_close(int fd) { (void)fd; return 0; }
int zx_file_read(int fd, void *buffer, unsigned int length) {
    (void)fd; (void)buffer; (void)length; return -1;
}
int zx_file_write(int fd, const void *buffer, unsigned int length) {
    (void)fd; (void)buffer; return (int)length;
}
int zx_pcm_write(const int16_t *samples, unsigned int count) {
    (void)samples; return (int)count;
}
void zx_ay_mixer_init(zx_ay_mixer *mixer, uint32_t clock_hz,
                      uint32_t sample_rate) {
    memset(mixer, 0, sizeof(*mixer));
    mixer->clock_hz = clock_hz;
    mixer->sample_rate = sample_rate;
}
void zx_ay_mixer_write(zx_ay_mixer *mixer, uint8_t reg, uint8_t value) {
    if (reg < 16) mixer->registers[reg] = value;
}
void zx_ay_mixer_render(zx_ay_mixer *mixer, int16_t *samples, uint32_t count) {
    (void)mixer;
    memset(samples, 0, count * sizeof(*samples));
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

static void verify_special_rom_display_fixtures(void) {
    FILE *fixture = fopen("tests/data/zx48-special-rom-display.txt", "r");
    if (!fixture) {
        fputs("cannot open independent ZX48 special-function ROM fixtures\n", stderr);
        exit(1);
    }
    char line[160], label[16], expression[80], printed[40];
    unsigned int checked = 0;
    while (fgets(line, sizeof(line), fixture)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        if (sscanf(line, "%15[^|]|%79[^|]|%39s", label, expression, printed) != 3) {
            fprintf(stderr, "malformed ZX48 ROM display fixture: %s", line);
            fclose(fixture);
            exit(1);
        }
        long long actual = 0;
        int error = evaluate_expression(expression, &actual);
        double rom_display = strtod(printed, 0);
        long long expected = (long long)(rom_display * BASIC_FIXED_ONE + 0.5);
        long long difference = actual > expected ? actual - expected : expected - actual;
        if (error != BASIC_OK || difference > 1) {
            fprintf(stderr, "ROM %s (%s printed %s): error=%d fixed=%lld expected=%lld\n",
                    label, expression, printed, error, actual, expected);
            fclose(fixture);
            exit(1);
        }
        ++checked;
    }
    fclose(fixture);
    if (checked != 7) {
        fprintf(stderr, "expected 7 independent ZX48 special-function fixtures, got %u\n",
                checked);
        exit(1);
    }
}

static void verify_dec_to_fp_rom_fixtures(void) {
    FILE *fixture = fopen("tests/data/zx48-dec-to-fp-rom.txt", "r");
    if (!fixture) {
        fputs("cannot open raw ZX48 DEC_TO_FP ROM fixtures\n", stderr);
        exit(1);
    }
    char line[160], literal[64], raw_text[64];
    unsigned int checked = 0;
    while (fgets(line, sizeof(line), fixture)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        if (sscanf(line, "%63[^|]|%31[^\n]", literal, raw_text) != 2) {
            fprintf(stderr, "malformed DEC_TO_FP ROM fixture: %s", line);
            fclose(fixture);
            exit(1);
        }
        unsigned int parts[5];
        if (sscanf(raw_text, "%x %x %x %x %x", &parts[0], &parts[1],
                   &parts[2], &parts[3], &parts[4]) != 5) {
            fprintf(stderr, "malformed DEC_TO_FP bytes: %s\n", raw_text);
            fclose(fixture);
            exit(1);
        }
        unsigned char expected[5] = {
            (unsigned char)parts[0], (unsigned char)parts[1],
            (unsigned char)parts[2], (unsigned char)parts[3],
            (unsigned char)parts[4]
        };
        long long ignored = 0;
        int error = evaluate_expression(literal, &ignored);
        if (error != BASIC_OK || !basic_last_numeric.raw_valid ||
            memcmp(basic_last_numeric.raw.bytes, expected, 5) != 0) {
            fprintf(stderr,
                    "DEC_TO_FP ROM mismatch for %s: error=%d got %02X %02X %02X %02X %02X, want %02X %02X %02X %02X %02X\n",
                    literal, error, basic_last_numeric.raw.bytes[0],
                    basic_last_numeric.raw.bytes[1],
                    basic_last_numeric.raw.bytes[2],
                    basic_last_numeric.raw.bytes[3],
                    basic_last_numeric.raw.bytes[4],
                    expected[0], expected[1], expected[2], expected[3],
                    expected[4]);
            fclose(fixture);
            exit(1);
        }
        ++checked;
    }
    fclose(fixture);
    if (checked != 36) {
        fprintf(stderr, "expected 36 raw DEC_TO_FP ROM fixtures, got %u\n",
                checked);
        exit(1);
    }
}

static void expect_raw_math(const char *function,
                            const unsigned char raw[5],
                            int expected_error, long long expected) {
    zx48_fp argument;
    zx48_fp_from_bytes(&argument, raw);
    long long value = 0;
    int error = fixed_math_function_with_spectrum_argument(
        function, spectrum_float_to_fixed(raw), &argument, &value);
    long long difference = value > expected ? value - expected : expected - value;
    if (error != expected_error ||
        (expected_error == BASIC_OK && difference != 0)) {
        fprintf(stderr, "%s raw=%02x%02x%02x%02x%02x: error=%d value=%lld "
                "expected error=%d value=%lld\n", function,
                raw[0], raw[1], raw[2], raw[3], raw[4], error, value,
                expected_error, expected);
        exit(1);
    }
}

static void expect_spectrum_bytes(long long value,
                                  const unsigned char expected[5]) {
    unsigned char encoded[5];
    fixed_to_spectrum_float(value, encoded);
    if (memcmp(encoded, expected, sizeof(encoded)) != 0) {
        fprintf(stderr, "Spectrum float encoding mismatch for %lld: "
                "%02x %02x %02x %02x %02x\n", value,
                encoded[0], encoded[1], encoded[2], encoded[3], encoded[4]);
        exit(1);
    }
    if (spectrum_float_to_fixed(encoded) != spectrum_quantize_fixed(value)) {
        fprintf(stderr, "Spectrum float round-trip mismatch for %lld\n", value);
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

static void check_rom_accumulator_boundaries(void) {
    const long long values[] = {
        -3 * BASIC_FIXED_ONE / 2, -BASIC_FIXED_ONE / 3,
        0, BASIC_FIXED_ONE / 7, BASIC_LN_TWO, 3 * BASIC_FIXED_ONE / 2
    };
    for (unsigned int i = 0; i < sizeof(values) / sizeof(values[0]); ++i) {
        spectrum_accumulator left, right, result;
        if (accumulator_set(&left, values[i]) != BASIC_OK ||
            accumulator_set(&right, values[(i + 1) % (sizeof(values) / sizeof(values[0]))]) != BASIC_OK ||
            accumulator_add(&left, &right, &result) != BASIC_OK ||
            result.fixed != spectrum_quantize_fixed(left.fixed + right.fixed) ||
            accumulator_subtract(&left, &right, &result) != BASIC_OK ||
            result.fixed != spectrum_quantize_fixed(left.fixed - right.fixed) ||
            accumulator_multiply(&left, &right, &result) != BASIC_OK ||
            result.fixed != spectrum_quantize_fixed((__int128)left.fixed * right.fixed /
                                                    BASIC_FIXED_ONE)) {
            fputs("ROM accumulator failed five-byte boundary rounding\n", stderr);
            exit(1);
        }
    }
}

int main(void) {
    const char *trace_path = getenv("ZX_BASIC_MATH_TRACE");
    if (trace_path) math_trace_file = fopen(trace_path, "w");
    if (trace_path && !math_trace_file) {
        perror(trace_path);
        return 1;
    }
    basic_set_math_trace_hook(record_math_trace);
    const char *single_function = getenv("ZX_BASIC_MATH_ONLY");
    if (single_function && *single_function) {
        long long argument = BASIC_FIXED_ONE;
        const char *argument_override = getenv("ZX_BASIC_MATH_ARG");
        if (argument_override && *argument_override) {
            char *end = 0;
            argument = strtoll(argument_override, &end, 0);
            if (!end || *end) {
                fprintf(stderr, "invalid ZX_BASIC_MATH_ARG: %s\n", argument_override);
                return 1;
            }
        } else if (strcmp(single_function, "SIN") == 0) argument = 0;
        else if (strcmp(single_function, "COS") == 0) argument = BASIC_PI / 3;
        else if (strcmp(single_function, "TAN") == 0) argument = BASIC_QUARTER_PI;
        else if (strcmp(single_function, "ATN") == 0) argument = BASIC_FIXED_ONE / 2;
        else if (strcmp(single_function, "LN") == 0) argument = 2 * BASIC_FIXED_ONE;
        else if (strcmp(single_function, "EXP") == 0) argument = BASIC_FIXED_ONE;
        else {
            fprintf(stderr, "unknown single math function: %s\n", single_function);
            return 1;
        }
        zx48_fp spectrum_argument;
        const zx48_fp *spectrum_argument_pointer = 0;
        const char *raw_override = getenv("ZX_BASIC_MATH_ARG_BYTES");
        if (raw_override && *raw_override) {
            if (strlen(raw_override) != 10) {
                fprintf(stderr, "invalid ZX_BASIC_MATH_ARG_BYTES: %s\n", raw_override);
                return 1;
            }
            for (unsigned int i = 0; i < 5; ++i) {
                char pair[3] = {raw_override[i * 2], raw_override[i * 2 + 1], 0};
                char *end = 0;
                unsigned long byte = strtoul(pair, &end, 16);
                if (!end || *end || byte > 0xff) {
                    fprintf(stderr, "invalid ZX_BASIC_MATH_ARG_BYTES: %s\n", raw_override);
                    return 1;
                }
                spectrum_argument.bytes[i] = (uint8_t)byte;
            }
            if (strcmp(single_function, "SIN") == 0 ||
                strcmp(single_function, "COS") == 0 ||
                strcmp(single_function, "TAN") == 0 ||
                strcmp(single_function, "ATN") == 0 ||
                strcmp(single_function, "LN") == 0 ||
                strcmp(single_function, "EXP") == 0)
                spectrum_argument_pointer = &spectrum_argument;
        }
        long long result;
        if (fixed_math_function_with_spectrum_argument(
                single_function, argument, spectrum_argument_pointer, &result) != BASIC_OK) {
            fprintf(stderr, "single math function failed: %s\n", single_function);
            return 1;
        }
        printf("%lld\n", result);
        if (math_trace_file) fclose(math_trace_file);
        return 0;
    }
    check_rom_accumulator_boundaries();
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
        fixed_round(numeric_variables['J' - 'A'].fixed) < 200 ||
        fixed_round(numeric_variables['J' - 'A'].fixed) > 1199) {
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

    /* Strings must retain embedded NUL bytes through every length-aware
       operation, including concatenation, comparison, slicing and READ. */
    int nul_error = evaluate_string("CHR$(65)+CHR$(0)+CHR$(66)", text, sizeof(text));
    unsigned char nul_first[3] = {(unsigned char)text[0],
                                  (unsigned char)text[1],
                                  (unsigned char)text[2]};
    unsigned int nul_first_length = basic_last_string_length;
    long long nul_len = 0, nul_cmp = 0;
    int nul_len_error = evaluate_expression("LEN(CHR$(65)+CHR$(0)+CHR$(66))", &nul_len);
    int nul_cmp_error = evaluate_expression("(CHR$(65)+CHR$(0))=(CHR$(65)+CHR$(0))", &nul_cmp);
    int nul_slice_error = evaluate_string("(CHR$(65)+CHR$(0)+CHR$(66))(2)", text, sizeof(text));
    if (nul_error != BASIC_OK ||
        nul_first_length != 3 || nul_first[0] != 65 || nul_first[1] != 0 ||
        nul_first[2] != 66 ||
        nul_len_error != BASIC_OK || nul_len != 3 * BASIC_FIXED_ONE ||
        nul_cmp_error != BASIC_OK || nul_cmp != BASIC_FIXED_ONE ||
        nul_slice_error != BASIC_OK ||
        basic_last_string_length != 1 || (unsigned char)text[0] != 0) {
        fprintf(stderr, "NUL detail: e=%d len=%d/%lld cmp=%d/%lld slice=%d last=%u bytes=%u,%u,%u\n",
                nul_error, nul_len_error, nul_len, nul_cmp_error, nul_cmp,
                nul_slice_error, basic_last_string_length,
                (unsigned char)text[0], (unsigned char)text[1], (unsigned char)text[2]);
        fputs("Length-aware NUL string operations failed\n", stderr);
        return 1;
    }
    if (execute_let("A$=CHR$(65)+CHR$(0)+CHR$(66)") != BASIC_OK ||
        evaluate_string("A$", text, sizeof(text)) != BASIC_OK ||
        basic_last_string_length != 3 || (unsigned char)text[1] != 0) {
        fputs("NUL string assignment failed\n", stderr);
        return 1;
    }
    execution_count = 1;
    execution[0].number = 10;
    strcpy(execution[0].text, "DATA CHR$(65)+CHR$(0)+CHR$(66)");
    data_line = data_offset = 0;
    if (execute_read("B$") != BASIC_OK ||
        evaluate_string("B$", text, sizeof(text)) != BASIC_OK ||
        basic_last_string_length != 3 || (unsigned char)text[1] != 0) {
        fputs("READ did not preserve an embedded NUL\n", stderr);
        return 1;
    }
    int nul_dim_error = execute_dim("S$(2,3)");
    int nul_array_let_error = execute_let("S$(0)=CHR$(65)+CHR$(0)+CHR$(66)");
    int nul_save_error = execute_array_file("\"NULARR\" DATA S$()", 1);
    if (nul_dim_error != BASIC_OK || nul_array_let_error != BASIC_OK ||
        nul_save_error != BASIC_OK) {
        fprintf(stderr, "NUL array detail: dim=%d let=%d save=%d\n",
                nul_dim_error, nul_array_let_error, nul_save_error);
        fputs("SAVE of a NUL-containing string array failed\n", stderr);
        return 1;
    }
    test_file_data = saved_file;
    test_file_size = saved_size;
    if (execute_array_file("\"NULARR\" DATA S$()", 2) != BASIC_OK ||
        execute_array_file("\"NULARR\" DATA S$()", 0) != BASIC_OK ||
        evaluate_string("S$(0)", text, sizeof(text)) != BASIC_OK ||
        basic_last_string_length != 3 || (unsigned char)text[1] != 0) {
        fputs("VERIFY/LOAD of a NUL-containing string array failed\n", stderr);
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
    expect_number("32767+0", 32767LL * BASIC_FIXED_ONE, 0);
    expect_number("-32768+0", -32768LL * BASIC_FIXED_ONE, 0);
    /* Decimal primaries and scalar arithmetic retain five-byte values across
     * parser levels; fixed results remain the compatibility projection. */
    expect_number("1.5+2.125", 237568, 2);
    expect_number("1.5-2", -32768, 0);
    expect_number("32767+1", 32768LL * BASIC_FIXED_ONE, 0);
    expect_number("1.5+2.125-1", 172032, 2);
    expect_number("1.5*2", 3LL * BASIC_FIXED_ONE, 0);
    expect_number("1/2", BASIC_FIXED_ONE / 2, 0);
    expect_number("300*300", 90000LL * BASIC_FIXED_ONE, 0);
    expect_error("1/0", BASIC_DIVISION_BY_ZERO);
    expect_number("1/3*3", BASIC_FIXED_ONE, 12);
    {
        long long decimal_fixed;
        unsigned char q16_roundtrip[5];
        static const unsigned char rom_tenth[5] =
            {0x7d, 0x4c, 0xcc, 0xcc, 0xcc};
        if (evaluate_expression("0.1", &decimal_fixed) != BASIC_OK) {
            fputs("BASIC raw decimal literal parse failed\n", stderr);
            return 1;
        }
        if (memcmp(basic_last_numeric.raw.bytes, rom_tenth,
                   sizeof(rom_tenth)) != 0) {
            fputs("BASIC DEC_TO_FP 0.1 bytes differ from ROM\n", stderr);
            return 1;
        }
        fixed_to_spectrum_float(decimal_fixed, q16_roundtrip);
        if (memcmp(basic_last_numeric.raw.bytes, q16_roundtrip,
                   sizeof(q16_roundtrip)) == 0) {
            fputs("BASIC decimal literal still passes through Q16.16\n", stderr);
            return 1;
        }
    }
    {
        /* Additional decimal conversion checks from the DEC_TO_FP path:
         * exact integer short/full boundary plus E-format scaling through
         * the real ROM 1/10 result already captured by the DIV oracle. */
        static const struct {
            const char *expression;
            unsigned char bytes[5];
        } literal_cases[] = {
            {"32767", {0x00, 0x00, 0xff, 0x7f, 0x00}},
            {"32768", {0x00, 0x00, 0x00, 0x80, 0x00}},
            {"65535", {0x00, 0x00, 0xff, 0xff, 0x00}},
            {"65536", {0x91, 0x00, 0x00, 0x00, 0x00}},
            {"1E-1",  {0x7d, 0x4c, 0xcc, 0xcc, 0xcc}},
        };
        long long ignored;
        for (unsigned int i = 0;
             i < sizeof(literal_cases) / sizeof(literal_cases[0]); ++i) {
            if (evaluate_expression(literal_cases[i].expression, &ignored) !=
                    BASIC_OK ||
                memcmp(basic_last_numeric.raw.bytes, literal_cases[i].bytes,
                       sizeof(literal_cases[i].bytes)) != 0) {
                fprintf(stderr,
                        "BASIC DEC_TO_FP bytes differ for %s: got %02X %02X %02X %02X %02X, want %02X %02X %02X %02X %02X\n",
                        literal_cases[i].expression,
                        basic_last_numeric.raw.bytes[0],
                        basic_last_numeric.raw.bytes[1],
                        basic_last_numeric.raw.bytes[2],
                        basic_last_numeric.raw.bytes[3],
                        basic_last_numeric.raw.bytes[4],
                        literal_cases[i].bytes[0], literal_cases[i].bytes[1],
                        literal_cases[i].bytes[2], literal_cases[i].bytes[3],
                        literal_cases[i].bytes[4]);
                return 1;
            }
        }
    }
    if (execute_let("A=1/3") != BASIC_OK) {
        fputs("BASIC raw numeric variable assignment failed\n", stderr);
        return 1;
    }
    {
        static const unsigned char one_third[5] =
            {0x7f, 0x2a, 0xaa, 0xaa, 0xaa};
        if (memcmp(numeric_variables[0].raw.bytes, one_third, sizeof(one_third)) != 0) {
            fputs("BASIC scalar variable lost raw ZX48 FP bytes\n", stderr);
            return 1;
        }
    }
    {
        static const unsigned char one_third[5] =
            {0x7f, 0x2a, 0xaa, 0xaa, 0xaa};
        if (assign_input_number(1, "1/3") != BASIC_OK ||
            memcmp(numeric_variables[1].raw.bytes, one_third,
                   sizeof(one_third)) != 0) {
            fputs("BASIC INPUT scalar dropped raw ZX48 FP bytes\n", stderr);
            return 1;
        }
    }
    expect_number("A*3", BASIC_FIXED_ONE - 1, 0);
    /* FOR/NEXT carries the exact parsed bounds and step, and NEXT adds in
     * ZX48 format. At this magnitude the fixed projection saturates, so the
     * old fixed-only control comparison could not observe the increment. */
    execution_count = 3;
    execution[0].number = 10;
    strcpy(execution[0].text, "FOR A=1E15 TO 1E15 STEP 1E8");
    execution[1].number = 20;
    strcpy(execution[1].text, "NEXT A");
    execution[2].number = 30;
    strcpy(execution[2].text, "END");
    continuation_pc = continuation_steps = 0;
    continuation_loop_depth = continuation_return_depth = 0;
    continuation_valid = 0;
    execute_program();
    long long expected_fixed;
    zx48_fp expected_raw;
    if (continuation_valid ||
        evaluate_expression("1E15+1E8", &expected_fixed) != BASIC_OK) {
        fputs("BASIC raw FOR/NEXT failed to terminate at a large bound\n", stderr);
        return 1;
    }
    expected_raw = basic_last_numeric.raw;
    if (memcmp(numeric_variables[0].raw.bytes, expected_raw.bytes,
               sizeof(expected_raw.bytes)) != 0) {
        fputs("BASIC NEXT did not retain the raw ZX48 FP increment\n", stderr);
        return 1;
    }
    {
        static const unsigned char zero[5] = {0, 0, 0, 0, 0};
        static const unsigned char one[5] = {0, 0, 1, 0, 0};
        static const unsigned char negative_one[5] = {0, 0xff, 0xff, 0xff, 0};
        static const unsigned char half[5] = {128, 0, 0, 0, 0};
        static const unsigned char two[5] = {0, 0, 2, 0, 0};
        expect_spectrum_bytes(0, zero);
        expect_spectrum_bytes(BASIC_FIXED_ONE, one);
        expect_spectrum_bytes(-BASIC_FIXED_ONE, negative_one);
        expect_spectrum_bytes(BASIC_FIXED_ONE / 2, half);
        expect_spectrum_bytes(2 * BASIC_FIXED_ONE, two);
    }
    expect_number("2^0.5", 92682, 8);
    expect_number("9^0.5", 3 * BASIC_FIXED_ONE, 40);
    expect_number("2^-0.5", 46341, 8);
    {
        long long ignored, expected_fixed;
        zx48_fp base, exponent, expected_raw;
        if (evaluate_expression("2", &ignored) != BASIC_OK) return 1;
        base = basic_last_numeric.raw;
        if (evaluate_expression("1.000001", &ignored) != BASIC_OK) return 1;
        exponent = basic_last_numeric.raw;
        if (spectrum_power_fp(&base, &exponent, &expected_fixed,
                              &expected_raw) != BASIC_OK ||
            evaluate_expression("2^1.000001", &ignored) != BASIC_OK ||
            memcmp(expected_raw.bytes, basic_last_numeric.raw.bytes, 5) != 0) {
            fputs("fractional POWER classified exponent from fixed projection\n",
                  stderr);
            return 1;
        }
    }
    expect_error("(-2)^0.5", BASIC_ILLEGAL_ARGUMENT);
    expect_error("0^-1", BASIC_INTEGER_OVERFLOW);
    expect_number("0^0", BASIC_FIXED_ONE, 0);
    expect_number("0^0.5", 0, 0);
    expect_number("SQR(0)", 0, 0);
    expect_number("SQR(2)", 92682, 8);
    expect_number("SQR(9)", 3 * BASIC_FIXED_ONE, 40);
    {
        static const unsigned char decimal_half[5] =
            {0x7f, 0x7f, 0xff, 0xff, 0xff};
        long long ignored;
        if (evaluate_expression("0.5", &ignored) != BASIC_OK ||
            memcmp(basic_last_numeric.raw.bytes, decimal_half, 5) != 0) {
            fputs("DEC_TO_FP lost the repeated 1/10 rounding for 0.5\n", stderr);
            return 1;
        }
        if (evaluate_expression("2^0.5", &ignored) != BASIC_OK) return 1;
        zx48_fp fractional_power = basic_last_numeric.raw;
        if (evaluate_expression("SQR(2)", &ignored) != BASIC_OK ||
            memcmp(fractional_power.bytes, basic_last_numeric.raw.bytes, 5) == 0) {
            fputs("SQR did not use ROM's exact STK_HALF constant\n", stderr);
            return 1;
        }
    }
    expect_error("SQR(-1)", BASIC_ILLEGAL_ARGUMENT);
    expect_number("ASN(0.5)", 34315, 4);
    expect_number("ACS(0.5)", 68629, 4);
    expect_number("ASN(1)", 102944, 4);
    expect_number("ACS(-1)", 205887, 4);
    verify_special_rom_display_fixtures();
    verify_dec_to_fp_rom_fixtures();
    {
        long long ignored, powered;
        zx48_fp base, square, expected;
        if (evaluate_expression("1.1", &ignored) != BASIC_OK) return 1;
        base = basic_last_numeric.raw;
        if (zx48_fp_mul(&base, &base, &square) != ZX48_FP_OK ||
            zx48_fp_mul(&base, &square, &expected) != ZX48_FP_OK ||
            evaluate_expression("1.1^3", &powered) != BASIC_OK ||
            memcmp(basic_last_numeric.raw.bytes, expected.bytes, 5) != 0) {
            fputs("BASIC integer POWER did not preserve raw ZX48 FP operations\n", stderr);
            return 1;
        }
        unsigned char projected[5];
        fixed_to_spectrum_float(powered, projected);
        if (memcmp(projected, expected.bytes, 5) == 0) {
            fputs("BASIC integer POWER unexpectedly round-tripped through Q16.16\n",
                  stderr);
            return 1;
        }
    }
    expect_number("0.1+0.2=0.3", BASIC_FIXED_ONE, 0);
    expect_number("0.1+0.2<0.31", BASIC_FIXED_ONE, 0);
    expect_number("1.5>=1.5", BASIC_FIXED_ONE, 0);
    expect_number("1.5<>1.5001", BASIC_FIXED_ONE, 0);
    expect_number("ABS(-1.5001)", 98311, 2);
    expect_number("INT(-1.5001)", -2 * BASIC_FIXED_ONE, 0);
    expect_number("SGN(-0.0001)", -BASIC_FIXED_ONE, 0);
    expect_number("SQR(2)^2", 2 * BASIC_FIXED_ONE, 8);
    expect_number("COS(0)", BASIC_FIXED_ONE, 2);
    expect_number("SIN(PI/2)", BASIC_FIXED_ONE, 80);
    expect_number("SIN(PI)", 0, 120);
    expect_number("COS(PI)", -BASIC_FIXED_ONE, 120);
    expect_number("SIN(-PI/2)", -BASIC_FIXED_ONE, 80);
    expect_number("TAN(0)", 0, 2);
    expect_number("SIN(PI*3/2)", -BASIC_FIXED_ONE, 100);
    expect_number("COS(-PI)", -BASIC_FIXED_ONE, 120);
    expect_number("ATN(100)", 102289, 220);
    /* Chebyshev range-reduction endpoints: W=0, W≈1 and W≈-1. */
    expect_number("EXP(0)", BASIC_FIXED_ONE, 0);
    expect_number("EXP(0.693147)", 2 * BASIC_FIXED_ONE, 500);
    expect_number("EXP(-0.693147)", BASIC_FIXED_ONE / 2, 260);
    expect_number("LN(EXP(1))", BASIC_FIXED_ONE, 180);
    expect_number("EXP(LN(2))", 2 * BASIC_FIXED_ONE, 220);
    expect_number("SIN(PI/4)^2+COS(PI/4)^2", BASIC_FIXED_ONE, 180);
    expect_number("TAN(PI/6)*COS(PI/6)", 32768, 220);
    expect_number("LN(EXP(-2))", -2 * BASIC_FIXED_ONE, 260);
    expect_number("EXP(LN(0.5))", BASIC_FIXED_ONE / 2, 220);
    expect_number("LN(0.8)", -14639, 220);
    expect_number("LN(1.6)", 30772, 220);
    expect_number("ATN(-1)", -51472, 180);
    expect_number("0.1<0.1000001", BASIC_FIXED_ONE, 0);
    expect_number("0.1=0.1000001", 0, 0);
    expect_number("1E15<2E15", BASIC_FIXED_ONE, 0);
    {
        /* Function results now remain five-byte values at the parser boundary.
         * Their legacy Q16.16 result is deliberately retained for old callers. */
        static const char *expressions[] = {
            "SIN(0.1)", "COS(0.1)", "TAN(0.1)", "ATN(0.1)",
            "LN(2)", "EXP(1)"
        };
        for (unsigned int i = 0;
             i < sizeof(expressions) / sizeof(expressions[0]); ++i) {
            long long fixed = 0;
            if (evaluate_expression(expressions[i], &fixed) != BASIC_OK) {
                fprintf(stderr, "raw parser function failed: %s\n", expressions[i]);
                exit(1);
            }
            unsigned char roundtrip[5];
            fixed_to_spectrum_float(fixed, roundtrip);
            if (memcmp(roundtrip, basic_last_numeric.raw.bytes, 5) == 0) {
                fprintf(stderr, "raw function result was projected to Q16.16: %s\n",
                        expressions[i]);
                exit(1);
            }
        }

        /* A following scalar operation must consume the function's raw bytes,
         * not re-encode its fixed compatibility projection. */
        long long ignored = 0;
        if (evaluate_expression("SIN(0.1)", &ignored) != BASIC_OK) exit(1);
        zx48_fp raw_sine = basic_last_numeric.raw;
        zx48_fp raw_three, expected_product;
        zx48_fp_from_integer(3, &raw_three);
        if (zx48_fp_mul(&raw_sine, &raw_three, &expected_product) != ZX48_FP_OK ||
            evaluate_expression("SIN(0.1)*3", &ignored) != BASIC_OK ||
            memcmp(expected_product.bytes, basic_last_numeric.raw.bytes, 5) != 0) {
            fprintf(stderr, "parser did not preserve raw function output in product\n");
            exit(1);
        }
    }
    {
        /* Verify that the raw ROM argument reaches LN/EXP unchanged, rather
         * than only exercising their Q16.16 compatibility wrappers. */
        zx48_fp raw_two, raw_one;
        fixed_to_spectrum_float(2 * BASIC_FIXED_ONE, raw_two.bytes);
        fixed_to_spectrum_float(BASIC_FIXED_ONE, raw_one.bytes);
        long long raw_result = 0;
        if (fixed_math_function_with_spectrum_argument("LN", 2 * BASIC_FIXED_ONE,
                &raw_two, &raw_result) != BASIC_OK || raw_result != 45426) {
            fprintf(stderr, "raw-FP LN(2) path mismatch: %lld\n", raw_result);
            exit(1);
        }
        if (fixed_math_function_with_spectrum_argument("EXP", BASIC_FIXED_ONE,
                &raw_one, &raw_result) != BASIC_OK || raw_result != 178145) {
            fprintf(stderr, "raw-FP EXP(1) path mismatch: %lld\n", raw_result);
            exit(1);
        }
        /* L36C5 explicitly performs RE-STACK before multiplying by 1/LN(2).
         * Exercise that entry with the ROM short-integer representation too. */
        zx48_fp raw_short_one = {{0, 0, 1, 0, 0}};
        static const uint8_t expanded_one_bytes[5] = {0x81, 0, 0, 0, 0};
        zx48_fp expanded_short;
        zx48_fp_restack(&raw_short_one, &expanded_short);
        if (memcmp(expanded_short.bytes, expanded_one_bytes, 5) != 0 ||
            fixed_math_function_with_spectrum_argument("EXP", BASIC_FIXED_ONE,
                &raw_short_one, &raw_result) != BASIC_OK || raw_result != 178145) {
            fprintf(stderr, "raw short-FP EXP(1) RE-STACK path mismatch: %lld\n",
                    raw_result);
            exit(1);
        }
        zx48_fp raw_short_two = {{0, 0, 2, 0, 0}};
        static const uint8_t expanded_two_bytes[5] = {0x82, 0, 0, 0, 0};
        zx48_fp_restack(&raw_short_two, &expanded_short);
        if (memcmp(expanded_short.bytes, expanded_two_bytes, 5) != 0) {
            fprintf(stderr, "RE-STACK failed to expand short integer 2\n");
            exit(1);
        }
        if (fixed_math_function_with_spectrum_argument("LN", 2 * BASIC_FIXED_ONE,
                &raw_short_two, &raw_result) != BASIC_OK || raw_result != 45426) {
            fprintf(stderr, "raw short-FP LN(2) RE-STACK path mismatch: %lld\n",
                    raw_result);
            exit(1);
        }
        zx48_fp raw_short_negative = {{0, 0xff, 0, 0x80, 0}};
        static const uint8_t expanded_negative_bytes[5] = {0x90, 0x80, 0, 0, 0};
        zx48_fp_restack(&raw_short_negative, &expanded_short);
        if (memcmp(expanded_short.bytes, expanded_negative_bytes, 5) != 0) {
            fprintf(stderr, "RE-STACK failed to expand short integer -32768\n");
            exit(1);
        }
        /* -32768 is symmetric under sign-magnitude and two's-complement
         * interpretations, so include asymmetric signs and the positive
         * short boundary to verify the little-endian word decoding. */
        static const struct {
            zx48_fp short_value;
            uint8_t full_value[5];
            const char *label;
        } restack_vectors[] = {
            {{{0, 0xff, 0xff, 0xff, 0}}, {0x81, 0x80, 0, 0, 0}, "-1"},
            {{{0, 0xff, 0xfe, 0xff, 0}}, {0x82, 0x80, 0, 0, 0}, "-2"},
            {{{0, 0, 0xff, 0x7f, 0}}, {0x8f, 0x7f, 0xfe, 0, 0}, "32767"},
            {{{0, 0, 0xff, 0xff, 0}}, {0x90, 0x7f, 0xff, 0, 0}, "65535"},
        };
        for (unsigned int i = 0;
             i < sizeof(restack_vectors) / sizeof(restack_vectors[0]); ++i) {
            zx48_fp_restack(&restack_vectors[i].short_value, &expanded_short);
            if (memcmp(expanded_short.bytes, restack_vectors[i].full_value, 5) != 0) {
                fprintf(stderr, "RE-STACK failed for short integer %s\n",
                        restack_vectors[i].label);
                exit(1);
            }
        }
    }
    expect_error("LN(0)", BASIC_ILLEGAL_ARGUMENT);
    expect_error("LN(-1)", BASIC_ILLEGAL_ARGUMENT);
    expect_error("ASN(1.0001)", BASIC_ILLEGAL_ARGUMENT);
    expect_error("ACS(-1.0001)", BASIC_ILLEGAL_ARGUMENT);
    /* The PI constant itself is still projected from the legacy Q16.16
     * constant, but division and TAN now retain the parser's raw FP values. */
    expect_number("TAN(PI/2)", 20639545672LL, 0);
    {
        static const struct {
            const char *expression;
            long long expected;
            long long tolerance;
        } spectrum_math_reference[] = {
            {"SIN(PI/6)", 32768, 120},
            {"COS(PI/3)", 32768, 120},
            {"LN(2)", 45426, 180},
            {"EXP(1)", 178145, 420},
            {"ATN(1)", 51472, 180},
        };
        for (unsigned int i = 0;
             i < sizeof(spectrum_math_reference) / sizeof(spectrum_math_reference[0]);
             ++i)
            expect_number(spectrum_math_reference[i].expression,
                          spectrum_math_reference[i].expected,
                          spectrum_math_reference[i].tolerance);
    }
    {
        /* Exercise small, medium, and large magnitudes in the fixed-point
         * evaluator. EXP has a wider tolerance because its bounded series
         * intentionally favors a compact ROM-compatible implementation. */
        static const struct {
            const char *expression;
            long long expected;
            long long tolerance;
        } range_math_reference[] = {
            {"SIN(0.1)", 6543, 200},
            {"SIN(2)", 59592, 200},
            {"LN(0.5)", -45426, 220},
            {"LN(10)", 150902, 220},
            {"EXP(-1)", 24109, 800},
            {"EXP(2)", 484249, 1600},
            {"ATN(0.5)", 30386, 220},
        };
        for (unsigned int i = 0;
             i < sizeof(range_math_reference) / sizeof(range_math_reference[0]);
             ++i)
            expect_number(range_math_reference[i].expression,
                          range_math_reference[i].expected,
                          range_math_reference[i].tolerance);
    }
    /* Values captured from the real 48.ROM oracle via the tokenized
     * ROMMATH.TAP direct-loader path.  These are the ROM's printed decimal
     * vectors quantized to BASIC_FIXED_ONE and kept as exact regression
     * points for the compatibility evaluator. */
    {
        static const struct { const char *expression; long long expected; } rom_oracle[] = {
            {"SIN(0)", 0}, {"SIN(PI/6)", 32768}, {"SIN(PI/2)", 65536},
            {"COS(PI/3)", 32768}, {"COS(PI)", -65536}, {"TAN(PI/4)", 65536},
            {"ATN(1)", 51472}, {"ATN(0.5)", 30386},
            {"LN(2)", 45426}, {"LN(0.5)", -45426},
            {"EXP(1)", 178145}, {"EXP(-1)", 24109},
        };
        for (unsigned int i = 0; i < sizeof(rom_oracle) / sizeof(rom_oracle[0]); ++i)
            expect_number(rom_oracle[i].expression, rom_oracle[i].expected, 0);
    }
    /* Adjacent 48.ROM encodings across the documented branch thresholds:
     * |argument|=1 in ATN, mantissa 0.8 in LN, integer reduction at LN(2)
     * in EXP, and the SIN/COS fold boundary at PI/2. These exact values were
     * entered through tokenized TAP numeric payloads in the QEMU ROM oracle. */
    {
        static const unsigned char pi2_below[5] =
            {0x81, 0x49, 0x0f, 0xda, 0xa1};
        static const unsigned char pi2_exact[5] =
            {0x81, 0x49, 0x0f, 0xda, 0xa2};
        static const unsigned char pi2_above[5] =
            {0x81, 0x49, 0x0f, 0xda, 0xa3};
        static const unsigned char atn_pos[5] =
            {0x81, 0x00, 0x00, 0x00, 0x00};
        static const unsigned char atn_pos_above[5] =
            {0x81, 0x00, 0x00, 0x00, 0x01};
        static const unsigned char atn_neg[5] =
            {0x81, 0x80, 0x00, 0x00, 0x00};
        static const unsigned char atn_neg_below[5] =
            {0x81, 0x80, 0x00, 0x00, 0x01};
        static const unsigned char ln_below[5] =
            {0x80, 0x4c, 0xcc, 0xcc, 0xcc};
        static const unsigned char ln_exact[5] =
            {0x80, 0x4c, 0xcc, 0xcc, 0xcd};
        static const unsigned char ln_above[5] =
            {0x80, 0x4c, 0xcc, 0xcc, 0xce};
        static const unsigned char exp_below[5] =
            {0x80, 0x31, 0x72, 0x17, 0xf7};
        static const unsigned char exp_exact[5] =
            {0x80, 0x31, 0x72, 0x17, 0xf8};
        static const unsigned char exp_above[5] =
            {0x80, 0x31, 0x72, 0x17, 0xf9};
        expect_raw_math("SIN", pi2_below, BASIC_OK, BASIC_FIXED_ONE);
        expect_raw_math("SIN", pi2_exact, BASIC_OK, BASIC_FIXED_ONE);
        expect_raw_math("SIN", pi2_above, BASIC_OK, BASIC_FIXED_ONE);
        expect_raw_math("COS", pi2_below, BASIC_OK, 0);
        expect_raw_math("COS", pi2_exact, BASIC_OK, 0);
        expect_raw_math("COS", pi2_above, BASIC_OK, 0);
        /* L37DA retains the raw ratio. The predecessor is finite; the exact
         * pole and its successor take the ROM's Report 6 overflow path. */
        expect_raw_math("TAN", pi2_below, BASIC_OK, 89596267757568LL);
        expect_raw_math("TAN", pi2_exact, BASIC_INTEGER_OVERFLOW, 0);
        expect_raw_math("TAN", pi2_above, BASIC_INTEGER_OVERFLOW, 0);
        expect_raw_math("ATN", atn_pos, BASIC_OK, 51472);
        expect_raw_math("ATN", atn_pos_above, BASIC_OK, 51472);
        expect_raw_math("ATN", atn_neg, BASIC_OK, -51472);
        expect_raw_math("ATN", atn_neg_below, BASIC_OK, -51472);
        expect_raw_math("LN", ln_below, BASIC_OK, -14623);
        expect_raw_math("LN", ln_exact, BASIC_OK, -14623);
        expect_raw_math("LN", ln_above, BASIC_OK, -14623);
        expect_raw_math("EXP", exp_below, BASIC_OK, 131072);
        expect_raw_math("EXP", exp_exact, BASIC_OK, 131072);
        expect_raw_math("EXP", exp_above, BASIC_OK, 131072);
    }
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
    set_numeric_variable('A' - 'A', 2 * BASIC_FIXED_ONE, 0);
    variable_set['A' - 'A'] = 1;
    variable_set['B' - 'A'] = 0;
    continuation_pc = continuation_steps = 0;
    continuation_loop_depth = continuation_return_depth = 0;
    continuation_valid = 0;
    execute_program();
    if (!variable_set['B' - 'A'] ||
        numeric_variables['B' - 'A'].fixed != 2 * BASIC_FIXED_ONE) {
        fprintf(stderr, "ON GO SUB executed the wrong branch: B=%lld\n",
                numeric_variables['B' - 'A'].fixed);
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
    set_numeric_array_element(0,0,42,0); set_numeric_array_element(0,1,99,0);
    if (execute_array_file("/HOME/NEW.DAT DATA A()",1)!=BASIC_OK || saved_size!=26 ||
        saved_file[4] != 3) {
        fputs("BASIC atomic array save failed\n",stderr); return 1;
    }
    test_file_data=saved_file; test_file_size=saved_size;
    set_numeric_array_element(0,0,0,0); set_numeric_array_element(0,1,0,0);
    if (execute_array_file("/HOME/NEW.DAT DATA A()",0)!=BASIC_OK ||
        numeric_arrays[0][0].fixed!=42 || numeric_arrays[0][1].fixed!=99) {
        fputs("BASIC compact array reload failed\n",stderr); return 1;
    }
    set_numeric_array_element(0,0,46341,0);
    set_numeric_array_element(0,1,205887,0);
    if (execute_array_file("/HOME/NEW.DAT DATA A()",1)!=BASIC_OK ||
        execute_array_file("/HOME/NEW.DAT DATA A()",2)!=BASIC_OK) {
        fputs("BASIC Spectrum 5-byte numeric array round-trip failed\n",stderr);
        return 1;
    }
    {
        static const unsigned char one_third[5] =
            {0x7f, 0x2a, 0xaa, 0xaa, 0xaa};
        long long array_value;
        if (execute_let("A(0)=1/3") != BASIC_OK ||
            memcmp(numeric_arrays[0][0].raw.bytes, one_third, 5) != 0 ||
            evaluate_expression("A(0)*3", &array_value) != BASIC_OK ||
            memcmp(basic_last_numeric.raw.bytes, (const unsigned char[])
                   {0x80, 0x7f, 0xff, 0, 0}, 5) != 0 ||
            array_value != BASIC_FIXED_ONE - 1) {
            fputs("BASIC numeric array expression lost raw ZX48 FP bytes\n", stderr);
            return 1;
        }
        if (execute_array_file("/HOME/NEW.DAT DATA A()", 1) != BASIC_OK ||
            memcmp(saved_file + 16, one_third, sizeof(one_third)) != 0) {
            fputs("BASIC numeric array SAVE discarded raw ZX48 FP bytes\n", stderr);
            return 1;
        }
        test_file_data = saved_file;
        test_file_size = saved_size;
        set_numeric_array_element(0, 0, 0, 0);
        if (execute_array_file("/HOME/NEW.DAT DATA A()", 0) != BASIC_OK ||
            memcmp(numeric_arrays[0][0].raw.bytes, one_third,
                   sizeof(one_third)) != 0 ||
            execute_array_file("/HOME/NEW.DAT DATA A()", 2) != BASIC_OK) {
            fputs("BASIC numeric array LOAD/VERIFY lost raw ZX48 FP bytes\n", stderr);
            return 1;
        }
    }
    {
        unsigned char one[5], half[5], minus_one[5], one_half[5];
        unsigned char minus_32768[5], plus_32767[5];
        fixed_to_spectrum_float(BASIC_FIXED_ONE, one);
        fixed_to_spectrum_float(BASIC_FIXED_ONE / 2, half);
        fixed_to_spectrum_float(-BASIC_FIXED_ONE, minus_one);
        fixed_to_spectrum_float(3 * BASIC_FIXED_ONE / 2, one_half);
        fixed_to_spectrum_float(-32768LL * BASIC_FIXED_ONE, minus_32768);
        fixed_to_spectrum_float(32767LL * BASIC_FIXED_ONE, plus_32767);
        if (one[0] != 0 || one[1] != 0 || one[2] != 1 || one[3] != 0 || one[4] != 0 ||
            half[0] != 0x80 || half[1] != 0 || half[2] != 0 || half[3] != 0 || half[4] != 0 ||
            minus_one[0] != 0 || minus_one[1] != 0xff || minus_one[2] != 0xff ||
            minus_one[3] != 0xff || minus_one[4] != 0 ||
            minus_32768[0] != 0 || minus_32768[1] != 0xff ||
            minus_32768[2] != 0 || minus_32768[3] != 0x80 || minus_32768[4] != 0 ||
            plus_32767[0] != 0 || plus_32767[1] != 0 ||
            plus_32767[2] != 0xff || plus_32767[3] != 0x7f || plus_32767[4] != 0 ||
            one_half[0] != 0x81 || one_half[1] != 0x40 || one_half[2] != 0 ||
            one_half[3] != 0 || one_half[4] != 0 ||
            spectrum_float_to_fixed(one) != BASIC_FIXED_ONE ||
            spectrum_float_to_fixed(minus_one) != -BASIC_FIXED_ONE ||
            spectrum_float_to_fixed(minus_32768) != -32768LL * BASIC_FIXED_ONE ||
            spectrum_float_to_fixed(plus_32767) != 32767LL * BASIC_FIXED_ONE ||
            spectrum_float_to_fixed(one_half) != 3 * BASIC_FIXED_ONE / 2) {
            fputs("Spectrum 5-byte canonical 1.0/0.5 encoding mismatch\n", stderr);
            return 1;
        }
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
    if (math_trace_count == 0 || math_trace_operations != 0x7eu ||
        (math_trace_phases & 3u) != 3u || (math_trace_phases & 4u) == 0) {
        fprintf(stderr, "ROM math checkpoint trace is incomplete: count=%u ops=%02x phases=%02x\n",
                math_trace_count, math_trace_operations, math_trace_phases);
        return 1;
    }
    basic_set_math_trace_hook(0);
    if (math_trace_file) fclose(math_trace_file);
    puts("BASIC numeric expressions, screen attributes, INKEY$, SCREEN$, CAT/MOVE, atomic program/array SAVE OK");
    return 0;
}
