#include "zxos.h"

#define BASIC_MAX_LINES 320
#define BASIC_LINE_TEXT 576
#define BASIC_STEP_LIMIT 0xffffffffu
#define BASIC_LOOP_DEPTH 8
#define BASIC_ARRAY_ELEMENTS 1600
#define BASIC_ARRAY_DIMENSIONS 4
#define BASIC_VARIABLES 64
#define BASIC_FUNCTION_DEPTH 8
#define BASIC_FUNCTION_ARGUMENTS 26
#define BASIC_MAX_STATEMENTS 1024
#define BASIC_STRING_LENGTH 512
#define BASIC_FIXED_ONE 65536LL
#define BASIC_PI 205887LL
#define BASIC_HALF_PI 102944LL
#define BASIC_TWO_PI 411775LL
#define BASIC_QUARTER_PI 51472LL
#define BASIC_LN_TWO 45426LL
#define BASIC_UDG_BASE 65368
#define BASIC_UDG_BYTES 168
#define BASIC_ARRAY_FILE_SIZE 16384
#define BASIC_SCREEN_COLUMNS 32
#define BASIC_SCREEN_ROWS 24
#define BASIC_SPECTRUM_TEXT_ROWS 22

enum {
    BASIC_OK = 0,
    BASIC_SYNTAX_ERROR,
    BASIC_UNDEFINED_VARIABLE,
    BASIC_DIVISION_BY_ZERO,
    BASIC_INTEGER_OVERFLOW,
    BASIC_NO_SUCH_LINE,
    BASIC_STEP_LIMIT_EXCEEDED,
    BASIC_INVALID_NUMBER,
    BASIC_FOR_WITHOUT_NEXT,
    BASIC_NEXT_WITHOUT_FOR,
    BASIC_LOOP_MISMATCH,
    BASIC_LOOP_DEPTH_EXCEEDED,
    BASIC_FILE_ERROR,
    BASIC_PROGRAM_FULL,
    BASIC_RETURN_WITHOUT_GOSUB,
    BASIC_GOSUB_STACK_FULL,
    BASIC_GRAPHICS_RANGE,
    BASIC_OUT_OF_DATA,
    BASIC_SUBSCRIPT_ERROR,
    BASIC_ILLEGAL_ARGUMENT,
    BASIC_CANT_CONTINUE,
    BASIC_FUNCTION_STACK_FULL,
    BASIC_UNDEFINED_FUNCTION,
    BASIC_BAD_FILE_FORMAT,
    BASIC_INVALID_FILENAME,
    BASIC_TAPE_NAME_NOT_FOUND,
    BASIC_BREAK
};

typedef struct {
    unsigned int number;
    char text[BASIC_LINE_TEXT];
} basic_line;

typedef struct {
    const char *cursor;
    int error;
} expression_parser;

typedef struct {
    unsigned int variable;
    unsigned int for_pc;
    unsigned int next_pc;
    long long limit;
    long long step;
} basic_loop;

static basic_line program[BASIC_MAX_LINES];
static basic_line execution[BASIC_MAX_STATEMENTS];
static unsigned int execution_count;
static basic_line load_staging[BASIC_MAX_LINES];
static char basic_file_buffer[ZX_SYS_READ_MAX];
static unsigned int program_count;
static unsigned int data_line, data_offset;
static long long variables[BASIC_VARIABLES];
static unsigned char variable_set[BASIC_VARIABLES];
static long long numeric_arrays[BASIC_VARIABLES][BASIC_ARRAY_ELEMENTS];
static unsigned short numeric_array_extents[BASIC_VARIABLES][BASIC_ARRAY_DIMENSIONS];
static unsigned short numeric_array_counts[BASIC_VARIABLES];
static unsigned char numeric_array_set[BASIC_VARIABLES];
static char string_variables[BASIC_VARIABLES][BASIC_STRING_LENGTH];
static unsigned char string_variable_set[BASIC_VARIABLES];
static char string_arrays[BASIC_VARIABLES][BASIC_ARRAY_ELEMENTS];
static unsigned short string_array_extents[BASIC_VARIABLES][BASIC_ARRAY_DIMENSIONS];
static unsigned short string_array_counts[BASIC_VARIABLES];
static unsigned char string_array_set[BASIC_VARIABLES];
static char variable_names[BASIC_VARIABLES][16];
static unsigned int variable_name_count = 26;
static int graphics_enabled;
static int graphics_ink, graphics_paper = 7;
static unsigned char graphics_default_attribute = 56;
static int graphics_bright, graphics_inverse;
static int graphics_x, graphics_y;
static int graphics_over, graphics_flash;
static unsigned int print_row, print_column;
static unsigned char basic_screen[BASIC_SCREEN_ROWS][BASIC_SCREEN_COLUMNS];
static unsigned char basic_attributes[BASIC_SCREEN_ROWS][BASIC_SCREEN_COLUMNS];
static unsigned int print_rows = 24;
static int print_screen_ready;
static unsigned int continuation_pc, continuation_steps;
static basic_loop continuation_loops[BASIC_LOOP_DEPTH];
static unsigned int continuation_loop_depth;
static unsigned int continuation_returns[16], continuation_return_depth;
static unsigned int continuation_return_loop_depths[16];
static int continuation_valid;
static char basic_function_expressions[26][BASIC_LINE_TEXT];
static unsigned char basic_function_parameters[26][BASIC_FUNCTION_ARGUMENTS];
static unsigned char basic_function_argument_counts[26];
static unsigned int basic_function_set;
static unsigned int basic_function_depth;
static long long basic_function_saved_values[BASIC_FUNCTION_DEPTH][BASIC_VARIABLES];
static unsigned char basic_function_saved_masks[BASIC_FUNCTION_DEPTH][BASIC_VARIABLES];
static unsigned int basic_random_state = 1;
static unsigned char basic_udg[BASIC_UDG_BYTES];
/* A Spectrum BASIC program may use ordinary RAM as scratch space. Keep that
 * address space private to the interpreter; video bytes remain kernel-owned. */
static unsigned char basic_ram[65536];
static unsigned char array_file_buffer[BASIC_ARRAY_FILE_SIZE];

static int set_graphics_colors(void);
static int set_graphics_style(void);
static int print_contrast_color(int color);

static unsigned char basic_spectrum_attribute(int ink, int paper, int bright,
                                              int inverse, int flash,
                                              unsigned char previous) {
    unsigned int old_ink = previous & 7u;
    unsigned int old_paper = (previous >> 3) & 7u;
    unsigned int new_ink = ink == 8 ? old_ink :
                           ink == 9 ? (unsigned int)print_contrast_color(
                               paper == 8 ? old_paper : (unsigned int)paper) :
                           (unsigned int)ink & 7u;
    unsigned int new_paper = paper == 8 ? old_paper :
                             paper == 9 ? (unsigned int)print_contrast_color(
                                 ink == 8 ? old_ink : (unsigned int)ink) :
                             (unsigned int)paper & 7u;
    if (inverse) {
        unsigned int temporary = new_ink;
        new_ink = new_paper;
        new_paper = temporary;
    }
    return (unsigned char)(new_ink | (new_paper << 3) |
                           (bright == 8 ? previous & 0x40u : (bright != 0) << 6) |
                           (flash == 8 ? previous & 0x80u : (flash != 0) << 7));
}

static unsigned int console_attribute(unsigned char attribute) {
    unsigned int bright = (attribute & 0x40u) ? 8u : 0u;
    return (attribute & 7u) | bright |
        ((((attribute >> 3) & 7u) | bright) << 4) |
        ((attribute & 0x80u) ? ZX_CONSOLE_PRINT_FLASH : 0);
}

/* Transparent selectors are masks; they must not erase the last permanent
   color used by CLS/RUN or ATTR_P. Inline PRINT attributes never change it. */
static unsigned char permanent_attribute(void) {
    graphics_default_attribute = basic_spectrum_attribute(
        graphics_ink, graphics_paper, graphics_bright, 0,
        graphics_flash, graphics_default_attribute);
    return graphics_default_attribute;
}

static int paint_console_blank_row(unsigned int row) {
    static const char blank[] = "                                ";
    return zx_console_draw_at(0, row, blank, 32,
        console_attribute(basic_attributes[row][0])) < 0
        ? BASIC_GRAPHICS_RANGE : BASIC_OK;
}

static void reset_basic_screen(void) {
    unsigned char attribute = permanent_attribute();
    for (unsigned int row = 0; row < BASIC_SCREEN_ROWS; ++row)
        for (unsigned int column = 0; column < BASIC_SCREEN_COLUMNS; ++column) {
            basic_screen[row][column] = ' ';
            basic_attributes[row][column] = attribute;
        }
}

static int print_clear_screen(void) {
    int error;
    if (graphics_enabled) {
        unsigned char attribute = permanent_attribute();
        if (zx_gfx_colors(attribute & 7u, (attribute >> 3) & 7u) < 0 ||
            zx_gfx_style((attribute >> 6) & 1u, 0) < 0 ||
            zx_gfx_clear() < 0) error = BASIC_GRAPHICS_RANGE;
        else if (set_graphics_colors() != BASIC_OK || set_graphics_style() != BASIC_OK)
            error = BASIC_GRAPHICS_RANGE;
        else error = BASIC_OK;
    }
    else
        error = zx_console_clear() < 0 ? BASIC_GRAPHICS_RANGE : BASIC_OK;
    if (error == BASIC_OK) {
        reset_basic_screen();
        print_rows = graphics_enabled ? 24u : (unsigned int)zx_console_rows();
        if (print_rows == 0 || print_rows > 24) print_rows = 24;
        print_row = print_column = 0;
        print_screen_ready = 1;
        graphics_x = graphics_y = 0;
        if (!graphics_enabled)
            for (unsigned int row = 0; row < print_rows; ++row)
                if (paint_console_blank_row(row) != BASIC_OK)
                    return BASIC_GRAPHICS_RANGE;
    }
    return error;
}

static int variable_index(const char **cursor) {
    const char *start = *cursor;
    if (*start < 'A' || *start > 'Z') return -1;
    unsigned int length = 0;
    while ((start[length] >= 'A' && start[length] <= 'Z') ||
           (start[length] >= '0' && start[length] <= '9')) {
        if (length == sizeof(variable_names[0]) - 1) return -1;
        ++length;
    }
    if (length == 1) {
        *cursor = start + length;
        return start[0] - 'A';
    }
    for (unsigned int i = 26; i < variable_name_count; ++i) {
        unsigned int j = 0;
        while (j < length && variable_names[i][j] == start[j]) ++j;
        if (j == length && variable_names[i][j] == '\0') {
            *cursor = start + length;
            return (int)i;
        }
    }
    if (variable_name_count == BASIC_VARIABLES) return -1;
    unsigned int index = variable_name_count++;
    for (unsigned int i = 0; i < length; ++i) variable_names[index][i] = start[i];
    variable_names[index][length] = '\0';
    *cursor = start + length;
    return (int)index;
}

static int fixed_from_integer(long long value, long long *result) {
    return __builtin_mul_overflow(value, BASIC_FIXED_ONE, result)
        ? BASIC_INTEGER_OVERFLOW : BASIC_OK;
}

static long long fixed_round(long long value) {
    long long whole = value / BASIC_FIXED_ONE;
    long long fraction = value % BASIC_FIXED_ONE;
    if (fraction >= BASIC_FIXED_ONE / 2) ++whole;
    else if (fraction <= -BASIC_FIXED_ONE / 2) --whole;
    return whole;
}

static int fixed_multiply(long long left, long long right, long long *result) {
    __int128 product = (__int128)left * right;
    product /= BASIC_FIXED_ONE;
    if (product > 9223372036854775807LL ||
        product < (-(__int128)9223372036854775807LL - 1))
        return BASIC_INTEGER_OVERFLOW;
    *result = (long long)product;
    return BASIC_OK;
}

static int fixed_divide(long long left, long long right, long long *result) {
    if (right == 0) return BASIC_DIVISION_BY_ZERO;
    int negative = (left < 0) != (right < 0);
    unsigned long long numerator = left < 0
        ? (unsigned long long)(-(left + 1)) + 1 : (unsigned long long)left;
    unsigned long long denominator = right < 0
        ? (unsigned long long)(-(right + 1)) + 1 : (unsigned long long)right;
    unsigned long long whole = numerator / denominator;
    unsigned long long remainder = numerator % denominator;
    if (whole > (unsigned long long)9223372036854775807LL / BASIC_FIXED_ONE)
        return BASIC_INTEGER_OVERFLOW;
    unsigned long long value = whole * BASIC_FIXED_ONE;
    unsigned long long fraction = 0;
    for (unsigned int bit = 0; bit < 16; ++bit) {
        fraction <<= 1;
        if (remainder >= denominator - remainder) {
            remainder -= denominator - remainder;
            fraction |= 1;
        } else remainder *= 2;
    }
    if (value > (unsigned long long)9223372036854775807LL - fraction)
        return BASIC_INTEGER_OVERFLOW;
    value += fraction;
    if (negative) {
        if (value > 9223372036854775808ULL) return BASIC_INTEGER_OVERFLOW;
        *result = value == 9223372036854775808ULL
            ? (-9223372036854775807LL - 1) : -(long long)value;
    } else {
        if (value > 9223372036854775807ULL) return BASIC_INTEGER_OVERFLOW;
        *result = (long long)value;
    }
    return BASIC_OK;
}

static int equal_text(const char *left, const char *right);

static int fixed_sqrt(long long value, long long *result) {
    if (value < 0) return BASIC_ILLEGAL_ARGUMENT;
    if (value == 0) { *result = 0; return BASIC_OK; }
    long long root = value > BASIC_FIXED_ONE ? value : BASIC_FIXED_ONE;
    for (unsigned int i = 0; i < 64; ++i) {
        long long quotient;
        int error = fixed_divide(value, root, &quotient);
        if (error != BASIC_OK) return error;
        long long next = root / 2 + quotient / 2 + ((root & 1) && (quotient & 1));
        if (next >= root) break;
        root = next;
    }
    *result = root;
    return BASIC_OK;
}

static int fixed_sin_cos(long long angle, long long *sine, long long *cosine) {
    angle %= BASIC_TWO_PI;
    if (angle > BASIC_PI) angle -= BASIC_TWO_PI;
    if (angle < -BASIC_PI) angle += BASIC_TWO_PI;
    long long square;
    int error = fixed_multiply(angle, angle, &square);
    if (error != BASIC_OK) return error;
    long long sin_term = angle, sin_sum = angle;
    long long cos_term = BASIC_FIXED_ONE, cos_sum = BASIC_FIXED_ONE;
    for (long long n = 1; n <= 10; ++n) {
        long long term;
        error = fixed_multiply(sin_term, square, &term);
        if (error != BASIC_OK) return error;
        sin_term = -term / ((2 * n) * (2 * n + 1));
        sin_sum += sin_term;

        error = fixed_multiply(cos_term, square, &term);
        if (error != BASIC_OK) return error;
        cos_term = -term / ((2 * n - 1) * (2 * n));
        cos_sum += cos_term;
    }
    *sine = sin_sum;
    *cosine = cos_sum;
    return BASIC_OK;
}

static int fixed_atan_small(long long value, long long *result) {
    long long square, power = value, sum = value;
    int error = fixed_multiply(value, value, &square);
    if (error != BASIC_OK) return error;
    for (long long n = 1; n <= 14; ++n) {
        error = fixed_multiply(power, square, &power);
        if (error != BASIC_OK) return error;
        long long term = power / (2 * n + 1);
        sum += (n & 1) ? -term : term;
    }
    *result = sum;
    return BASIC_OK;
}

static int fixed_atan(long long value, long long *result) {
    int negative = value < 0;
    if (negative) value = -value;
    long long angle;
    int error;
    if (value > BASIC_FIXED_ONE) {
        long long reciprocal;
        error = fixed_divide(BASIC_FIXED_ONE, value, &reciprocal);
        if (error != BASIC_OK) return error;
        error = fixed_atan_small(reciprocal, &angle);
        if (error != BASIC_OK) return error;
        angle = BASIC_HALF_PI - angle;
    } else if (value > 27146) { /* tan(pi/8): accelerate the alternating series. */
        long long numerator = value - BASIC_FIXED_ONE;
        long long denominator = value + BASIC_FIXED_ONE;
        long long reduced;
        error = fixed_divide(numerator, denominator, &reduced);
        if (error != BASIC_OK) return error;
        error = fixed_atan_small(reduced, &angle);
        if (error != BASIC_OK) return error;
        angle += BASIC_QUARTER_PI;
    } else {
        error = fixed_atan_small(value, &angle);
        if (error != BASIC_OK) return error;
    }
    *result = negative ? -angle : angle;
    return BASIC_OK;
}

static int fixed_exp(long long value, long long *result) {
    unsigned int halvings = 0;
    while (value > BASIC_FIXED_ONE / 2 || value < -BASIC_FIXED_ONE / 2) {
        value /= 2;
        if (++halvings > 64) return BASIC_INTEGER_OVERFLOW;
    }
    long long term = BASIC_FIXED_ONE, sum = BASIC_FIXED_ONE;
    for (long long n = 1; n <= 24; ++n) {
        int error = fixed_multiply(term, value, &term);
        if (error != BASIC_OK) return error;
        term /= n;
        if (__builtin_add_overflow(sum, term, &sum)) return BASIC_INTEGER_OVERFLOW;
    }
    while (halvings--) {
        int error = fixed_multiply(sum, sum, &sum);
        if (error != BASIC_OK) return error;
    }
    *result = sum;
    return BASIC_OK;
}

static int fixed_ln(long long value, long long *result) {
    if (value <= 0) return BASIC_ILLEGAL_ARGUMENT;
    int exponent = 0;
    while (value >= 2 * BASIC_FIXED_ONE) {
        value /= 2;
        ++exponent;
    }
    while (value < BASIC_FIXED_ONE) {
        value *= 2;
        --exponent;
    }
    long long numerator = value - BASIC_FIXED_ONE;
    long long denominator = value + BASIC_FIXED_ONE;
    long long z, square, power, sum;
    int error = fixed_divide(numerator, denominator, &z);
    if (error != BASIC_OK) return error;
    error = fixed_multiply(z, z, &square);
    if (error != BASIC_OK) return error;
    power = z;
    sum = z;
    for (long long n = 1; n <= 12; ++n) {
        error = fixed_multiply(power, square, &power);
        if (error != BASIC_OK) return error;
        sum += power / (2 * n + 1);
    }
    long long mantissa_log = 2 * sum;
    long long exponent_log = (long long)exponent * BASIC_LN_TWO;
    if (__builtin_add_overflow(mantissa_log, exponent_log, result))
        return BASIC_INTEGER_OVERFLOW;
    return BASIC_OK;
}

static int fixed_math_function(const char *function, long long value,
                               long long *result) {
    if (equal_text(function, "SIN") || equal_text(function, "COS") ||
        equal_text(function, "TAN")) {
        long long sine, cosine;
        int error = fixed_sin_cos(value, &sine, &cosine);
        if (error != BASIC_OK) return error;
        if (equal_text(function, "SIN")) *result = sine;
        else if (equal_text(function, "COS")) *result = cosine;
        else {
            if (cosine >= -4 && cosine <= 4) return BASIC_DIVISION_BY_ZERO;
            return fixed_divide(sine, cosine, result);
        }
        return BASIC_OK;
    }
    if (equal_text(function, "ATN")) return fixed_atan(value, result);
    if (equal_text(function, "ASN") || equal_text(function, "ACS")) {
        if (value < -BASIC_FIXED_ONE || value > BASIC_FIXED_ONE)
            return BASIC_ILLEGAL_ARGUMENT;
        long long square, remainder, root, angle;
        int error = fixed_multiply(value, value, &square);
        if (error != BASIC_OK) return error;
        remainder = BASIC_FIXED_ONE - square;
        if (remainder == 0) angle = value < 0 ? -BASIC_HALF_PI : BASIC_HALF_PI;
        else {
            error = fixed_math_function("SQR", remainder, &root);
            if (error != BASIC_OK) return error;
            long long ratio;
            error = fixed_divide(value, root, &ratio);
            if (error != BASIC_OK) return error;
            error = fixed_atan(ratio, &angle);
            if (error != BASIC_OK) return error;
        }
        *result = equal_text(function, "ASN") ? angle : BASIC_HALF_PI - angle;
        return BASIC_OK;
    }
    if (equal_text(function, "EXP")) return fixed_exp(value, result);
    if (equal_text(function, "LN")) return fixed_ln(value, result);
    if (equal_text(function, "SQR")) return fixed_sqrt(value, result);
    return BASIC_SYNTAX_ERROR;
}

static void basic_random_seed(unsigned long long seed) {
    basic_random_state = (unsigned int)(seed & 0xffffu);
}

static long long basic_random_next(void) {
    unsigned int next = (75u * (basic_random_state + 1u)) % 65537u;
    basic_random_state = next - 1u;
    return (long long)basic_random_state;
}

static void execute_program(void);
static long long parse_defined_function(expression_parser *parser);

static int equal_text(const char *left, const char *right);
static const char *command_argument(const char *line, const char *command);
static int parse_expression_prefix(const char **text, long long *result);
static int evaluate_expression(const char *text, long long *result);
static int parse_string_prefix(const char **text, char *result, unsigned int capacity);
static int evaluate_string(const char *text, char *result, unsigned int capacity);
static int parse_string_array_reference(const char **text, unsigned int variable,
                                       unsigned int *offset, unsigned int *length);
static unsigned int format_integer(char *output, long long value);
static unsigned int format_fixed(char *output, long long value);
static void append_number(char *output, unsigned int *length, unsigned int value);

static int parse_slice_bounds(const char **text, unsigned int length,
                              unsigned int *first, unsigned int *last) {
    const char *cursor = *text;
    if (*cursor++ != '(') return BASIC_SYNTAX_ERROR;
    while (*cursor == ' ') ++cursor;
    long long start = 1, finish = (long long)length;
    int has_to = cursor[0] == 'T' && cursor[1] == 'O' &&
                 (cursor[2] == ' ' || cursor[2] == ')' || cursor[2] == '\0');
    int has_start = 0;
    if (!has_to && *cursor != ')') {
        int error = parse_expression_prefix(&cursor, &start);
        if (error != BASIC_OK) return error;
        start = fixed_round(start);
        has_start = 1;
        while (*cursor == ' ') ++cursor;
    }
    if (cursor[0] == 'T' && cursor[1] == 'O' &&
        (cursor[2] == ' ' || cursor[2] == ')' || cursor[2] == '\0')) {
        cursor += 2;
        while (*cursor == ' ') ++cursor;
        if (*cursor != ')') {
            int error = parse_expression_prefix(&cursor, &finish);
            if (error != BASIC_OK) return error;
            finish = fixed_round(finish);
            while (*cursor == ' ') ++cursor;
        }
    } else if (has_start) {
        finish = start;
    }
    if (*cursor++ != ')') return BASIC_SYNTAX_ERROR;
    if (start < 0 || finish < 0) return BASIC_SUBSCRIPT_ERROR;
    if (start > finish) {
        *first = 1;
        *last = 0;
    } else {
        if (start < 1 || finish > (long long)length || start > (long long)length)
            return BASIC_SUBSCRIPT_ERROR;
        *first = (unsigned int)start;
        *last = (unsigned int)finish;
    }
    *text = cursor;
    return BASIC_OK;
}

static int ensure_graphics(void) {
    if (graphics_enabled) return BASIC_OK;
    if (zx_gfx_mode(1) < 0) return BASIC_GRAPHICS_RANGE;
    graphics_enabled = 1;
    print_rows = 24;
    graphics_x = graphics_y = 0;
    return print_clear_screen();
}

static int set_graphics_colors(void) {
    (void)permanent_attribute();
    if (!graphics_enabled) return BASIC_OK;
    return zx_gfx_colors(graphics_ink, graphics_paper) < 0
        ? BASIC_GRAPHICS_RANGE : BASIC_OK;
}

static int set_graphics_style(void) {
    (void)permanent_attribute();
    if (!graphics_enabled) return BASIC_OK;
    return zx_gfx_style(graphics_bright, graphics_inverse) < 0
        ? BASIC_GRAPHICS_RANGE : BASIC_OK;
}

static int plot_spectrum_pixel(int x, int y) {
    if (x < 0 || x >= 256 || y < 0 || y >= 192) return BASIC_OK;
    return zx_gfx_plot(x, 191 - y) < 0 ? BASIC_GRAPHICS_RANGE : BASIC_OK;
}

static int draw_circle(int center_x, int center_y, int radius) {
    int x = radius;
    int y = 0;
    int decision = 1 - radius;
    while (x >= y) {
        int error = plot_spectrum_pixel(center_x + x, center_y + y);
        if (error == BASIC_OK) error = plot_spectrum_pixel(center_x + y, center_y + x);
        if (error == BASIC_OK) error = plot_spectrum_pixel(center_x - y, center_y + x);
        if (error == BASIC_OK) error = plot_spectrum_pixel(center_x - x, center_y + y);
        if (error == BASIC_OK) error = plot_spectrum_pixel(center_x - x, center_y - y);
        if (error == BASIC_OK) error = plot_spectrum_pixel(center_x - y, center_y - x);
        if (error == BASIC_OK) error = plot_spectrum_pixel(center_x + y, center_y - x);
        if (error == BASIC_OK) error = plot_spectrum_pixel(center_x + x, center_y - y);
        if (error != BASIC_OK) return error;
        ++y;
        if (decision <= 0) decision += 2 * y + 1;
        else {
            --x;
            decision += 2 * (y - x) + 1;
        }
    }
    return BASIC_OK;
}

static int parse_graphics_ink(const char **argument, int *ink) {
    while (**argument == ' ') ++*argument;
    *ink = graphics_ink;
    if ((*argument)[0] != 'I' || (*argument)[1] != 'N' ||
        (*argument)[2] != 'K' ||
        ((*argument)[3] != ' ' && (*argument)[3] != '\0'))
        return BASIC_OK;
    *argument += 3;
    long long value;
    int error = parse_expression_prefix(argument, &value);
    if (error != BASIC_OK) return error;
    while (**argument == ' ') ++*argument;
    if (*(*argument)++ != ';') return BASIC_SYNTAX_ERROR;
    value = fixed_round(value);
    if (value < 0 || value > 15) return BASIC_GRAPHICS_RANGE;
    *ink = (int)value;
    while (**argument == ' ') ++*argument;
    return BASIC_OK;
}

static int set_graphics_statement_ink(int ink) {
    if (!graphics_enabled) return BASIC_OK;
    return zx_gfx_colors((unsigned int)ink, (unsigned int)graphics_paper) < 0
        ? BASIC_GRAPHICS_RANGE : BASIC_OK;
}

static int parse_pair(const char *argument, long long *first, long long *second) {
    int error = parse_expression_prefix(&argument, first);
    if (error != BASIC_OK) return error;
    *first = fixed_round(*first);
    while (*argument == ' ') ++argument;
    if (*argument++ != ',') return BASIC_SYNTAX_ERROR;
    error = evaluate_expression(argument, second);
    if (error == BASIC_OK) *second = fixed_round(*second);
    return error;
}

static int execute_graphics_statement(const char *text, int *matched) {
    const char *argument;
    *matched = 1;
    if (equal_text(text, "CLS")) {
        return print_clear_screen();
    }
    argument = command_argument(text, "INK");
    if (argument != 0) {
        long long value;
        int error = evaluate_expression(argument, &value);
        if (error != BASIC_OK) return error;
        value = fixed_round(value);
        if (value < 0 || value > 15) return BASIC_GRAPHICS_RANGE;
        graphics_ink = (int)value;
        return set_graphics_colors();
    }
    argument = command_argument(text, "PAPER");
    if (argument != 0) {
        long long value;
        int error = evaluate_expression(argument, &value);
        if (error != BASIC_OK) return error;
        value = fixed_round(value);
        if (value < 0 || value > 15) return BASIC_GRAPHICS_RANGE;
        graphics_paper = (int)value;
        return set_graphics_colors();
    }
    argument = command_argument(text, "BRIGHT");
    if (argument != 0) {
        long long value;
        int error = evaluate_expression(argument, &value);
        if (error != BASIC_OK) return error;
        value = fixed_round(value);
        if (value < 0 || value > 1) return BASIC_GRAPHICS_RANGE;
        graphics_bright = (int)value;
        return set_graphics_style();
    }
    argument = command_argument(text, "INVERSE");
    if (argument != 0) {
        long long value;
        int error = evaluate_expression(argument, &value);
        if (error != BASIC_OK) return error;
        value = fixed_round(value);
        if (value < 0 || value > 1) return BASIC_GRAPHICS_RANGE;
        graphics_inverse = (int)value;
        return set_graphics_style();
    }
    argument = command_argument(text, "BORDER");
    if (argument != 0) {
        long long value;
        int error = evaluate_expression(argument, &value);
        if (error != BASIC_OK) return error;
        value = fixed_round(value);
        if (value < 0 || value > 7) return BASIC_GRAPHICS_RANGE;
        error = ensure_graphics();
        if (error != BASIC_OK || zx_gfx_border((int)value) < 0)
            return BASIC_GRAPHICS_RANGE;
        return BASIC_OK;
    }
    argument = command_argument(text, "OVER");
    if (argument != 0) {
        long long value;
        int error = evaluate_expression(argument, &value);
        if (error != BASIC_OK) return error;
        value = fixed_round(value);
        if (value < 0 || value > 1) return BASIC_GRAPHICS_RANGE;
        graphics_over = (int)value;
        return BASIC_OK;
    }
    argument = command_argument(text, "FLASH");
    if (argument != 0) {
        long long value;
        int error = evaluate_expression(argument, &value);
        if (error != BASIC_OK) return error;
        value = fixed_round(value);
        if (value < 0 || value > 1) return BASIC_GRAPHICS_RANGE;
        graphics_flash = (int)value;
        return BASIC_OK;
    }
    argument = command_argument(text, "PLOT");
    if (argument != 0) {
        int ink;
        int error = parse_graphics_ink(&argument, &ink);
        if (error != BASIC_OK) return error;
        long long x, y;
        error = parse_pair(argument, &x, &y);
        if (error != BASIC_OK) return error;
        if (x < 0 || x >= 256 || y < 0 || y >= 192) return BASIC_GRAPHICS_RANGE;
        error = ensure_graphics();
        if (error != BASIC_OK || set_graphics_statement_ink(ink) != BASIC_OK)
            return BASIC_GRAPHICS_RANGE;
        /* Spectrum BASIC coordinates start at the lower-left corner. */
        if (zx_gfx_plot((int)x, 191 - (int)y) < 0) return BASIC_GRAPHICS_RANGE;
        if (set_graphics_colors() != BASIC_OK) return BASIC_GRAPHICS_RANGE;
        graphics_x = (int)x;
        graphics_y = (int)y;
        return BASIC_OK;
    }
    argument = command_argument(text, "CIRCLE");
    if (argument != 0) {
        int ink;
        int error = parse_graphics_ink(&argument, &ink);
        if (error != BASIC_OK) return error;
        long long center_x, center_y, radius;
        error = parse_expression_prefix(&argument, &center_x);
        if (error != BASIC_OK) return error;
        center_x = fixed_round(center_x);
        while (*argument == ' ') ++argument;
        if (*argument++ != ',') return BASIC_SYNTAX_ERROR;
        error = parse_expression_prefix(&argument, &center_y);
        if (error != BASIC_OK) return error;
        center_y = fixed_round(center_y);
        while (*argument == ' ') ++argument;
        if (*argument++ != ',') return BASIC_SYNTAX_ERROR;
        error = evaluate_expression(argument, &radius);
        if (error != BASIC_OK) return error;
        radius = fixed_round(radius);
        if (center_x < 0 || center_x >= 256 || center_y < 0 || center_y >= 192 ||
            radius < 0 || radius > 512) return BASIC_GRAPHICS_RANGE;
        error = ensure_graphics();
        if (error != BASIC_OK || set_graphics_statement_ink(ink) != BASIC_OK)
            return BASIC_GRAPHICS_RANGE;
        error = draw_circle((int)center_x, (int)center_y, (int)radius);
        if (set_graphics_colors() != BASIC_OK) return BASIC_GRAPHICS_RANGE;
        return error;
    }
    argument = command_argument(text, "DRAW");
    if (argument != 0) {
        int ink;
        int error = parse_graphics_ink(&argument, &ink);
        if (error != BASIC_OK) return error;
        long long dx, dy;
        error = parse_pair(argument, &dx, &dy);
        if (error != BASIC_OK) return error;
        if (dx < -255 || dx > 255 || dy < -191 || dy > 191 ||
            graphics_x + dx < 0 || graphics_x + dx >= 256 ||
            graphics_y + dy < 0 || graphics_y + dy >= 192)
            return BASIC_GRAPHICS_RANGE;
        error = ensure_graphics();
        if (error != BASIC_OK || set_graphics_statement_ink(ink) != BASIC_OK)
            return BASIC_GRAPHICS_RANGE;
        int x0 = graphics_x, y0 = graphics_y;
        int x1 = x0 + (int)dx, y1 = y0 + (int)dy;
        int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
        int adx = x1 > x0 ? x1 - x0 : x0 - x1;
        int ady = y1 > y0 ? y1 - y0 : y0 - y1;
        int err = adx - ady;
        for (;;) {
            if (zx_gfx_plot(x0, 191 - y0) < 0) return BASIC_GRAPHICS_RANGE;
            if (x0 == x1 && y0 == y1) break;
            int twice = 2 * err;
            if (twice > -ady) { err -= ady; x0 += sx; }
            if (twice < adx) { err += adx; y0 += sy; }
        }
        if (set_graphics_colors() != BASIC_OK) return BASIC_GRAPHICS_RANGE;
        graphics_x = x1;
        graphics_y = y1;
        return BASIC_OK;
    }
    *matched = 0;
    return BASIC_OK;
}

static int equal_text(const char *left, const char *right) {
    while (*left && *right && *left == *right) {
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

static unsigned int string_length(const char *text) {
    unsigned int length = 0;
    while (text[length]) ++length;
    return length;
}

static void uppercase(char *text) {
    int quoted = 0;
    while (*text) {
        if (*text == '"') quoted = !quoted;
        else if (!quoted && *text >= 'a' && *text <= 'z')
            *text = (char)(*text - 'a' + 'A');
        ++text;
    }
}

static const char *command_argument(const char *line, const char *command) {
    unsigned int i = 0;
    while (command[i] && line[i] == command[i]) ++i;
    if (command[i] != '\0') return 0;
    if (line[i] == '\0') return line + i;
    if (line[i] != ' ') return 0;
    while (line[i] == ' ') ++i;
    return line + i;
}

static void skip_spaces(expression_parser *parser) {
    while (*parser->cursor == ' ') ++parser->cursor;
}

static int starts_screen_string_function(const char *text) {
    if (text[0] != 'S' || text[1] != 'C' || text[2] != 'R' ||
        text[3] != 'E' || text[4] != 'E' || text[5] != 'N' ||
        text[6] != '$') return 0;
    text += 7;
    while (*text == ' ') ++text;
    return *text == '(';
}

static const char *string_function_open(const char *text, const char *name,
                                        unsigned int length) {
    for (unsigned int i = 0; i < length; ++i)
        if (text[i] != name[i]) return 0;
    text += length;
    while (*text == ' ') ++text;
    return *text == '(' ? text + 1 : 0;
}

static int parse_string_primary(const char **text, char *result, unsigned int capacity) {
    const char *cursor = *text;
    while (*cursor == ' ') ++cursor;
    unsigned int length = 0;
    if (*cursor == '(') {
        ++cursor;
        int error = parse_string_prefix(&cursor, result, capacity);
        if (error != BASIC_OK) return error;
        while (*cursor == ' ') ++cursor;
        if (*cursor++ != ')') return BASIC_SYNTAX_ERROR;
        length = string_length(result);
    } else if (*cursor == '"') {
        ++cursor;
        while (*cursor && *cursor != '"') {
            if (length + 1 >= capacity) return BASIC_SYNTAX_ERROR;
            result[length++] = *cursor++;
        }
        if (*cursor != '"') return BASIC_SYNTAX_ERROR;
        ++cursor;
    } else if (string_function_open(cursor, "VAL$", 4) != 0) {
        /* VAL$ evaluates a string expression stored in another string, e.g.
         * A$ = CHR$(34) + "HELLO" + CHR$(34): PRINT VAL$(A$). */
        cursor = string_function_open(cursor, "VAL$", 4);
        char expression[BASIC_STRING_LENGTH];
        int error = parse_string_prefix(&cursor, expression, sizeof(expression));
        if (error != BASIC_OK) return error;
        while (*cursor == ' ') ++cursor;
        if (*cursor++ != ')') return BASIC_SYNTAX_ERROR;
        error = evaluate_string(expression, result, capacity);
        if (error != BASIC_OK) return error;
        length = string_length(result);
    } else if (*cursor >= 'A' && *cursor <= 'Z' &&
               !string_function_open(cursor, "CHR$", 4) &&
               !string_function_open(cursor, "STR$", 4) &&
               !(cursor[0] == 'I' && cursor[1] == 'N' && cursor[2] == 'K' &&
                 cursor[3] == 'E' && cursor[4] == 'Y' && cursor[5] == '$') &&
               !string_function_open(cursor, "VAL$", 4) &&
               !starts_screen_string_function(cursor)) {
        int parsed_index = variable_index(&cursor);
        if (parsed_index < 0 || *cursor++ != '$') return BASIC_SYNTAX_ERROR;
        unsigned int index = (unsigned int)parsed_index;
        if (string_array_set[index]) {
            unsigned int offset, value_length;
            int error = parse_string_array_reference(&cursor, index, &offset,
                                                     &value_length);
            if (error != BASIC_OK) return error;
            if (value_length >= capacity) return BASIC_SYNTAX_ERROR;
            for (; length < value_length; ++length)
                result[length] = string_arrays[index][offset + length];
        } else {
            if (!string_variable_set[index])
                return BASIC_UNDEFINED_VARIABLE;
            while (string_variables[index][length]) {
                if (length + 1 >= capacity) return BASIC_SYNTAX_ERROR;
                result[length] = string_variables[index][length];
                ++length;
            }
        }
    } else if (string_function_open(cursor, "CHR$", 4) != 0) {
        cursor = string_function_open(cursor, "CHR$", 4);
        long long value;
        int error = parse_expression_prefix(&cursor, &value);
        if (error != BASIC_OK) return error;
        value = fixed_round(value);
        /* PRINT needs CHR$ control bytes (6, 8, 12-23), not only glyphs. */
        if (*cursor++ != ')' || value < 1 || value > 255) return BASIC_SYNTAX_ERROR;
        if (capacity < 2) return BASIC_SYNTAX_ERROR;
        result[length++] = (char)value;
    } else if (string_function_open(cursor, "STR$", 4) != 0) {
        cursor = string_function_open(cursor, "STR$", 4);
        long long value;
        int error = parse_expression_prefix(&cursor, &value);
        if (error != BASIC_OK) return error;
        if (*cursor++ != ')') return BASIC_SYNTAX_ERROR;
        char digits[24];
        unsigned int count = format_fixed(digits, value);
        if (count >= capacity) return BASIC_SYNTAX_ERROR;
        for (unsigned int i = 0; i < count; ++i) result[length++] = digits[i];
    } else if (cursor[0] == 'I' && cursor[1] == 'N' && cursor[2] == 'K' &&
               cursor[3] == 'E' && cursor[4] == 'Y' && cursor[5] == '$') {
        cursor += 6;
        int key = zx_inkey();
        /* Spectrum INKEY$ returns the character code, including common
         * control keys represented by the PS/2 layer as ASCII controls. */
        if ((key >= 32 && key <= 126) || key == '\n' || key == '\t' || key == '\b') {
            if (capacity < 2) return BASIC_SYNTAX_ERROR;
            result[length++] = (char)key;
        }
    } else if (cursor[0] == 'S' && cursor[1] == 'C' && cursor[2] == 'R' &&
               cursor[3] == 'E' && cursor[4] == 'E' && cursor[5] == 'N' &&
               cursor[6] == '$') {
        cursor += 7;
        while (*cursor == ' ') ++cursor;
        if (*cursor++ != '(') return BASIC_SYNTAX_ERROR;
        long long row, column;
        int error = parse_expression_prefix(&cursor, &row);
        if (error != BASIC_OK) return error;
        while (*cursor == ' ') ++cursor;
        if (*cursor++ != ',') return BASIC_SYNTAX_ERROR;
        error = parse_expression_prefix(&cursor, &column);
        if (error != BASIC_OK) return error;
        while (*cursor == ' ') ++cursor;
        if (*cursor++ != ')') return BASIC_SYNTAX_ERROR;
        row = fixed_round(row);
        column = fixed_round(column);
        if (row < 0 || row >= BASIC_SCREEN_ROWS || column < 0 ||
            column >= BASIC_SCREEN_COLUMNS) return BASIC_ILLEGAL_ARGUMENT;
        if (capacity < 2) return BASIC_SYNTAX_ERROR;
        result[length++] = (char)basic_screen[row][column];
    } else {
        return BASIC_SYNTAX_ERROR;
    }
    result[length] = '\0';
    if (*cursor == '(') {
        unsigned int first, last;
        int error = parse_slice_bounds(&cursor, length, &first, &last);
        if (error != BASIC_OK) return error;
        if (first > last) {
            result[0] = '\0';
            length = 0;
        } else {
            unsigned int sliced_length = last - first + 1;
            for (unsigned int i = 0; i < sliced_length; ++i)
                result[i] = result[first - 1 + i];
            result[sliced_length] = '\0';
            length = sliced_length;
        }
    }
    (void)length;
    *text = cursor;
    return BASIC_OK;
}

static int parse_string_prefix(const char **text, char *result, unsigned int capacity) {
    if (capacity == 0) return BASIC_SYNTAX_ERROR;
    result[0] = '\0';
    char part[BASIC_STRING_LENGTH];
    int error = parse_string_primary(text, part, sizeof(part));
    if (error != BASIC_OK) return error;
    unsigned int length = string_length(part);
    if (length >= capacity) return BASIC_SYNTAX_ERROR;
    for (unsigned int i = 0; i < length; ++i) result[i] = part[i];
    result[length] = '\0';
    for (;;) {
        const char *cursor = *text;
        while (*cursor == ' ') ++cursor;
        if (*cursor != '+') {
            *text = cursor;
            break;
        }
        ++cursor;
        error = parse_string_primary(&cursor, part, sizeof(part));
        if (error != BASIC_OK) return error;
        unsigned int part_length = string_length(part);
        if (length + part_length >= capacity) return BASIC_SYNTAX_ERROR;
        for (unsigned int i = 0; i < part_length; ++i) result[length++] = part[i];
        result[length] = '\0';
        *text = cursor;
    }
    /* Spectrum's string AND keeps the string when its numeric condition is
     * true, and produces an empty string when it is false. */
    const char *cursor = *text;
    if (cursor[0] == 'A' && cursor[1] == 'N' && cursor[2] == 'D' &&
        !((cursor[3] >= 'A' && cursor[3] <= 'Z') || cursor[3] == '$')) {
        cursor += 3;
        long long condition;
        error = parse_expression_prefix(&cursor, &condition);
        if (error != BASIC_OK) return error;
        if (condition == 0) result[0] = '\0';
        *text = cursor;
    }
    return BASIC_OK;
}

static int evaluate_string(const char *text, char *result, unsigned int capacity) {
    int error = parse_string_prefix(&text, result, capacity);
    if (error != BASIC_OK) return error;
    while (*text == ' ') ++text;
    return *text == '\0' ? BASIC_OK : BASIC_SYNTAX_ERROR;
}

static int parse_numeric_array_index(const char **text, unsigned int variable,
                                     unsigned int *flat_index) {
    if (!numeric_array_set[variable]) return BASIC_UNDEFINED_VARIABLE;
    const char *cursor = *text;
    if (*cursor++ != '(') return BASIC_SYNTAX_ERROR;
    unsigned int offset = 0;
    for (unsigned int dimension = 0; dimension < numeric_array_counts[variable]; ++dimension) {
        long long subscript;
        int error = parse_expression_prefix(&cursor, &subscript);
        if (error != BASIC_OK) return error;
        subscript = fixed_round(subscript);
        unsigned int extent = numeric_array_extents[variable][dimension];
        if (subscript < 0 || (unsigned long long)subscript >= extent)
            return BASIC_SUBSCRIPT_ERROR;
        offset = offset * extent + (unsigned int)subscript;
        while (*cursor == ' ') ++cursor;
        char expected = dimension + 1 == numeric_array_counts[variable] ? ')' : ',';
        if (*cursor++ != expected) return BASIC_SYNTAX_ERROR;
    }
    *text = cursor;
    *flat_index = offset;
    return BASIC_OK;
}

static int parse_string_array_reference(const char **text, unsigned int variable,
                                        unsigned int *offset, unsigned int *length) {
    unsigned int dimensions = string_array_counts[variable];
    if (dimensions == 0) return BASIC_UNDEFINED_VARIABLE;
    unsigned int width = string_array_extents[variable][dimensions - 1];
    const char *cursor = *text;
    while (*cursor == ' ') ++cursor;
    if (*cursor != '(') {
        if (dimensions != 1) return BASIC_SYNTAX_ERROR;
        *offset = 0;
        *length = width;
        *text = cursor;
        return BASIC_OK;
    }
    ++cursor;
    unsigned int row = 0;
    for (unsigned int dimension = 0; dimension + 1 < dimensions; ++dimension) {
        long long subscript;
        int error = parse_expression_prefix(&cursor, &subscript);
        if (error != BASIC_OK) return error;
        subscript = fixed_round(subscript);
        unsigned int extent = string_array_extents[variable][dimension];
        if (subscript < 0 || (unsigned long long)subscript >= extent)
            return BASIC_SUBSCRIPT_ERROR;
        row = row * extent + (unsigned int)subscript;
        while (*cursor == ' ') ++cursor;
        if (dimension + 2 == dimensions && *cursor == ')') {
            ++cursor;
            *offset = row * width;
            *length = width;
            *text = cursor;
            return BASIC_OK;
        }
        if (*cursor++ != ',') return BASIC_SYNTAX_ERROR;
        while (*cursor == ' ') ++cursor;
    }
    unsigned int start = 1, finish = width;
    if (dimensions > 1 && *cursor == ')') {
        ++cursor;
        *offset = row * width;
        *length = width;
        *text = cursor;
        return BASIC_OK;
    }
    int has_start = 0;
    if (!(cursor[0] == 'T' && cursor[1] == 'O' &&
          (cursor[2] == ' ' || cursor[2] == ')' || cursor[2] == '\0')) &&
        *cursor != ')') {
        long long value;
        int error = parse_expression_prefix(&cursor, &value);
        if (error != BASIC_OK) return error;
        value = fixed_round(value);
        if (value < 0 || (unsigned long long)value > width)
            return BASIC_SUBSCRIPT_ERROR;
        start = (unsigned int)value;
        has_start = 1;
        while (*cursor == ' ') ++cursor;
    }
    if (cursor[0] == 'T' && cursor[1] == 'O' &&
        (cursor[2] == ' ' || cursor[2] == ')' || cursor[2] == '\0')) {
        cursor += 2;
        while (*cursor == ' ') ++cursor;
        if (*cursor != ')') {
            long long value;
            int error = parse_expression_prefix(&cursor, &value);
            if (error != BASIC_OK) return error;
            value = fixed_round(value);
            if (value < 0 || (unsigned long long)value > width)
                return BASIC_SUBSCRIPT_ERROR;
            finish = (unsigned int)value;
            while (*cursor == ' ') ++cursor;
        }
    } else if (has_start) {
        finish = start;
    }
    if (*cursor++ != ')') return BASIC_SYNTAX_ERROR;
    if (start == 0 || finish == 0) {
        if (start <= finish) return BASIC_SUBSCRIPT_ERROR;
        *length = 0;
        *offset = row * width;
    } else if (start > finish) {
        *length = 0;
        *offset = row * width;
    } else {
        if (finish > width) return BASIC_SUBSCRIPT_ERROR;
        *offset = row * width + start - 1;
        *length = finish - start + 1;
    }
    *text = cursor;
    return BASIC_OK;
}

static void assign_fixed_string(char *target, unsigned int capacity,
                                const char *value) {
    unsigned int length = string_length(value);
    if (length > capacity) length = capacity;
    unsigned int i = 0;
    for (; i < length; ++i) target[i] = value[i];
    for (; i < capacity; ++i) target[i] = ' ';
}

static long long parse_sum(expression_parser *parser);
static long long parse_or(expression_parser *parser);
static long long parse_power(expression_parser *parser);
static long long parse_unary(expression_parser *parser);

static long long parse_defined_function(expression_parser *parser) {
    parser->cursor += 2;
    skip_spaces(parser);
    if (*parser->cursor < 'A' || *parser->cursor > 'Z') {
        parser->error = BASIC_SYNTAX_ERROR;
        return 0;
    }
    unsigned int function = (unsigned int)(*parser->cursor++ - 'A');
    skip_spaces(parser);
    if (*parser->cursor++ != '(') {
        parser->error = BASIC_SYNTAX_ERROR;
        return 0;
    }

    long long arguments[BASIC_FUNCTION_ARGUMENTS];
    unsigned int argument_count = 0;
    skip_spaces(parser);
    if (*parser->cursor != ')') {
        for (;;) {
            if (argument_count == BASIC_FUNCTION_ARGUMENTS) {
                parser->error = BASIC_SYNTAX_ERROR;
                return 0;
            }
            arguments[argument_count++] = parse_or(parser);
            if (parser->error) return 0;
            skip_spaces(parser);
            if (*parser->cursor != ',') break;
            ++parser->cursor;
            skip_spaces(parser);
        }
    }
    if (*parser->cursor++ != ')') {
        parser->error = BASIC_SYNTAX_ERROR;
        return 0;
    }
    if ((basic_function_set & (1u << function)) == 0) {
        parser->error = BASIC_UNDEFINED_FUNCTION;
        return 0;
    }
    if (argument_count != basic_function_argument_counts[function]) {
        parser->error = BASIC_SYNTAX_ERROR;
        return 0;
    }
    if (basic_function_depth == BASIC_FUNCTION_DEPTH) {
        parser->error = BASIC_FUNCTION_STACK_FULL;
        return 0;
    }

    unsigned int frame = basic_function_depth++;
    for (unsigned int variable = 0; variable < BASIC_VARIABLES; ++variable)
        basic_function_saved_masks[frame][variable] = 0;
    for (unsigned int i = 0; i < argument_count; ++i) {
        unsigned int variable = basic_function_parameters[function][i];
        basic_function_saved_values[frame][variable] = variables[variable];
        basic_function_saved_masks[frame][variable] = variable_set[variable];
        variables[variable] = arguments[i];
        variable_set[variable] = 1;
    }

    long long result = 0;
    int error = evaluate_expression(basic_function_expressions[function], &result);
    for (unsigned int i = 0; i < argument_count; ++i) {
        unsigned int variable = basic_function_parameters[function][i];
        variables[variable] = basic_function_saved_values[frame][variable];
        variable_set[variable] = basic_function_saved_masks[frame][variable];
    }
    --basic_function_depth;
    if (error != BASIC_OK) parser->error = error;
    return result;
}

static long long parse_primary(expression_parser *parser) {
    skip_spaces(parser);
    if (*parser->cursor == '(') {
        ++parser->cursor;
        long long value = parse_or(parser);
        skip_spaces(parser);
        if (*parser->cursor != ')') parser->error = BASIC_SYNTAX_ERROR;
        else ++parser->cursor;
        return value;
    }
    if (parser->cursor[0] == 'B' && parser->cursor[1] == 'I' &&
        parser->cursor[2] == 'N' &&
        (parser->cursor[3] == ' ' || parser->cursor[3] == '\0' ||
         parser->cursor[3] == '0' || parser->cursor[3] == '1')) {
        parser->cursor += 3;
        skip_spaces(parser);
        if (*parser->cursor != '0' && *parser->cursor != '1') {
            parser->error = BASIC_INVALID_NUMBER;
            return 0;
        }
        unsigned int value = 0;
        do {
            unsigned int bit = (unsigned int)(*parser->cursor++ - '0');
            if (value > 65535u / 2u || (value == 65535u / 2u && bit > 1u)) {
                parser->error = BASIC_INVALID_NUMBER;
                return 0;
            }
            value = value * 2u + bit;
        } while (*parser->cursor == '0' || *parser->cursor == '1');
        if ((*parser->cursor >= '0' && *parser->cursor <= '9') ||
            (*parser->cursor >= 'A' && *parser->cursor <= 'Z') ||
            *parser->cursor == '$') {
            parser->error = BASIC_INVALID_NUMBER;
            return 0;
        }
        return (long long)value * BASIC_FIXED_ONE;
    }
    if (parser->cursor[0] == 'P' && parser->cursor[1] == 'I' &&
        !((parser->cursor[2] >= 'A' && parser->cursor[2] <= 'Z') ||
          (parser->cursor[2] >= '0' && parser->cursor[2] <= '9') ||
          parser->cursor[2] == '$')) {
        parser->cursor += 2;
        return BASIC_PI;
    }
    if (parser->cursor[0] == 'I' && parser->cursor[1] == 'N' &&
        !((parser->cursor[2] >= 'A' && parser->cursor[2] <= 'Z') ||
          (parser->cursor[2] >= '0' && parser->cursor[2] <= '9') ||
          parser->cursor[2] == '$')) {
        parser->cursor += 2;
        skip_spaces(parser);
        long long port = fixed_round(parse_unary(parser));
        if (parser->error) return 0;
        if (port < 0 || port > 65535) {
            parser->error = BASIC_ILLEGAL_ARGUMENT;
            return 0;
        }
        int value = zx_spectrum_in((unsigned int)port);
        if (value < 0) parser->error = BASIC_ILLEGAL_ARGUMENT;
        return (long long)value * BASIC_FIXED_ONE;
    }
    if (parser->cursor[0] == 'P' && parser->cursor[1] == 'E' &&
        parser->cursor[2] == 'E' && parser->cursor[3] == 'K' &&
        !((parser->cursor[4] >= 'A' && parser->cursor[4] <= 'Z') ||
          (parser->cursor[4] >= '0' && parser->cursor[4] <= '9') ||
          parser->cursor[4] == '$')) {
        parser->cursor += 4;
        skip_spaces(parser);
        long long address = parse_unary(parser);
        if (parser->error) return 0;
        address = fixed_round(address);
        if (address < 0 || address > 65535) {
            parser->error = BASIC_ILLEGAL_ARGUMENT;
            return 0;
        }
        if (address >= BASIC_UDG_BASE &&
            address < BASIC_UDG_BASE + BASIC_UDG_BYTES)
            return (long long)basic_udg[address - BASIC_UDG_BASE] * BASIC_FIXED_ONE;
        /* The kernel stores the bitmap in the same interleaved byte layout
         * as a Spectrum display file. Read it without changing video mode. */
        if (address >= 16384 && address < 16384 + 6144) {
            int byte = zx_gfx_read_byte((unsigned int)address);
            if (byte < 0) {
                parser->error = BASIC_ILLEGAL_ARGUMENT;
                return 0;
            }
            return (long long)byte * BASIC_FIXED_ONE;
        }
        /* Spectrum's 768-byte attribute area has a direct row/column
         * equivalent in the tracked text screen. */
        if (address >= 22528 && address < 22528 + BASIC_SCREEN_ROWS * BASIC_SCREEN_COLUMNS) {
            int byte = zx_gfx_read_byte((unsigned int)address);
            if (byte < 0) {
                parser->error = BASIC_ILLEGAL_ARGUMENT;
                return 0;
            }
            return (long long)byte * BASIC_FIXED_ONE;
        }
        /* Model the Spectrum's 24-bit FRAMES counter at 50 Hz. The kernel
         * clock runs at 100 Hz, so divide ticks before exposing its bytes. */
        if (address >= 23672 && address <= 23674) {
            unsigned long frames = zx_ticks() / 2;
            unsigned int shift = (unsigned int)(address - 23672) * 8;
            return (long long)((frames >> shift) & 0xffu) * BASIC_FIXED_ONE;
        }
        /* ATTR_P is the persistent attribute used by Spectrum PRINT. */
        if (address == 23693) {
            unsigned char attribute = permanent_attribute();
            return (long long)attribute * BASIC_FIXED_ONE;
        }
        return (long long)basic_ram[address] * BASIC_FIXED_ONE;
    }
    if (parser->cursor[0] == 'A' && parser->cursor[1] == 'T' &&
        parser->cursor[2] == 'T' && parser->cursor[3] == 'R' &&
        !((parser->cursor[4] >= 'A' && parser->cursor[4] <= 'Z') ||
          (parser->cursor[4] >= '0' && parser->cursor[4] <= '9') ||
          parser->cursor[4] == '$')) {
        parser->cursor += 4;
        skip_spaces(parser);
        if (*parser->cursor++ != '(') {
            parser->error = BASIC_SYNTAX_ERROR;
            return 0;
        }
        long long row = parse_or(parser);
        skip_spaces(parser);
        if (parser->error) return 0;
        if (*parser->cursor++ != ',') {
            parser->error = BASIC_SYNTAX_ERROR;
            return 0;
        }
        long long column = parse_or(parser);
        skip_spaces(parser);
        if (parser->error) return 0;
        if (*parser->cursor++ != ')') {
            parser->error = BASIC_SYNTAX_ERROR;
            return 0;
        }
        row = fixed_round(row);
        column = fixed_round(column);
        if (row < 0 || row >= BASIC_SCREEN_ROWS || column < 0 ||
            column >= BASIC_SCREEN_COLUMNS) {
            parser->error = BASIC_ILLEGAL_ARGUMENT;
            return 0;
        }
        int attribute = zx_gfx_read_byte(22528u + (unsigned int)row * 32u +
                                         (unsigned int)column);
        if (attribute < 0) {
            parser->error = BASIC_ILLEGAL_ARGUMENT;
            return 0;
        }
        return (long long)attribute * BASIC_FIXED_ONE;
    }
    if (parser->cursor[0] == 'P' && parser->cursor[1] == 'O' &&
        parser->cursor[2] == 'I' && parser->cursor[3] == 'N' &&
        parser->cursor[4] == 'T' && parser->cursor[5] == '(') {
        parser->cursor += 6;
        long long x = parse_or(parser);
        skip_spaces(parser);
        if (parser->error) return 0;
        x = fixed_round(x);
        if (*parser->cursor++ != ',') {
            parser->error = BASIC_SYNTAX_ERROR;
            return 0;
        }
        long long y = parse_or(parser);
        skip_spaces(parser);
        if (parser->error) return 0;
        y = fixed_round(y);
        if (*parser->cursor++ != ')') {
            parser->error = BASIC_SYNTAX_ERROR;
            return 0;
        }
        if (x < 0 || x >= 256 || y < 0 || y >= 192) {
            parser->error = BASIC_GRAPHICS_RANGE;
            return 0;
        }
        if (!graphics_enabled) {
            int error = ensure_graphics();
            if (error != BASIC_OK) {
                parser->error = error;
                return 0;
            }
        }
        int value = zx_gfx_point((int)x, 191 - (int)y);
        if (value < 0) parser->error = BASIC_GRAPHICS_RANGE;
        return value ? BASIC_FIXED_ONE : 0;
    }
    if (parser->cursor[0] == 'F' && parser->cursor[1] == 'N')
        return parse_defined_function(parser);
    if (parser->cursor[0] == 'U' && parser->cursor[1] == 'S' &&
        parser->cursor[2] == 'R' &&
        !((parser->cursor[3] >= 'A' && parser->cursor[3] <= 'Z') ||
          (parser->cursor[3] >= '0' && parser->cursor[3] <= '9'))) {
        parser->cursor += 3;
        char character[8];
        /* USR's string operand binds tighter than arithmetic: programs use
         * expressions such as POKE USR Q$+J,R. Parsing a full concatenated
         * string expression here would incorrectly consume the numeric +J. */
        int error = parse_string_primary(&parser->cursor, character, sizeof(character));
        if (error != BASIC_OK) {
            parser->error = error;
            return 0;
        }
        if (character[0] >= 'a' && character[0] <= 'u')
            character[0] = (char)(character[0] - 'a' + 'A');
        if (character[0] < 'A' || character[0] > 'U' || character[1] != '\0') {
            parser->error = BASIC_ILLEGAL_ARGUMENT;
            return 0;
        }
        return (BASIC_UDG_BASE + (character[0] - 'A') * 8) * BASIC_FIXED_ONE;
    }
    if (parser->cursor[0] == 'R' && parser->cursor[1] == 'N' &&
        parser->cursor[2] == 'D' &&
        !((parser->cursor[3] >= 'A' && parser->cursor[3] <= 'Z') ||
          (parser->cursor[3] >= '0' && parser->cursor[3] <= '9') ||
          parser->cursor[3] == '$')) {
        parser->cursor += 3;
        skip_spaces(parser);
        return basic_random_next();
    }
    const char *function = 0;
    unsigned int prefix_length = 0;
    int function_parenthesized = 0;
    static const char *const function_names[] = {
        "LEN", "CODE", "VAL", "ABS", "INT", "SGN", "SQR",
        "SIN", "COS", "TAN", "ASN", "ACS", "ATN", "EXP", "LN"
    };
    for (unsigned int i = 0; i < sizeof(function_names) / sizeof(function_names[0]); ++i) {
        const char *name = function_names[i];
        unsigned int length = 0;
        while (name[length]) ++length;
        unsigned int j = 0;
        while (j < length && parser->cursor[j] == name[j]) ++j;
        if (j != length) continue;
        unsigned int call_length = length;
        while (parser->cursor[call_length] == ' ') ++call_length;
        if (parser->cursor[call_length] == '(') {
            function_parenthesized = 1;
            prefix_length = call_length + 1;
        } else {
            /* Sinclair BASIC writes the string functions without required
             * parentheses, e.g. CODE SCREEN$(row,column). */
            if (i > 2 || (parser->cursor[length] >= 'A' &&
                           parser->cursor[length] <= 'Z') ||
                (parser->cursor[length] >= '0' &&
                 parser->cursor[length] <= '9') ||
                parser->cursor[length] == '$') continue;
            function_parenthesized = 0;
            prefix_length = length;
        }
        function = name;
        break;
    }
    if (function != 0) {
        parser->cursor += prefix_length;
        if (equal_text(function, "ABS") || equal_text(function, "INT") ||
            equal_text(function, "SGN") || equal_text(function, "SQR") ||
            equal_text(function, "SIN") || equal_text(function, "COS") ||
            equal_text(function, "TAN") || equal_text(function, "ASN") ||
            equal_text(function, "ACS") || equal_text(function, "ATN") ||
            equal_text(function, "EXP") || equal_text(function, "LN")) {
            long long value = parse_sum(parser);
            skip_spaces(parser);
            if (parser->error) return 0;
            if (*parser->cursor != ')') {
                parser->error = BASIC_SYNTAX_ERROR;
                return 0;
            }
            ++parser->cursor;
            if (equal_text(function, "ABS")) {
                if (value == (-9223372036854775807LL - 1)) {
                    parser->error = BASIC_INTEGER_OVERFLOW;
                    return 0;
                }
                return value < 0 ? -value : value;
            }
            if (equal_text(function, "INT")) {
                long long integer = value / BASIC_FIXED_ONE;
                if (value < 0 && value % BASIC_FIXED_ONE) --integer;
                return integer * BASIC_FIXED_ONE;
            }
            if (equal_text(function, "SGN"))
                return value < 0 ? -BASIC_FIXED_ONE : value > 0 ? BASIC_FIXED_ONE : 0;
            int error = fixed_math_function(function, value, &value);
            if (error != BASIC_OK) parser->error = error;
            return value;
        }
        char text[BASIC_STRING_LENGTH];
        while (*parser->cursor == ' ') ++parser->cursor;
        int error = parse_string_prefix(&parser->cursor, text, sizeof(text));
        if (error != BASIC_OK) {
            parser->error = error;
            return 0;
        }
        skip_spaces(parser);
        if (function_parenthesized) {
            if (*parser->cursor != ')') {
                parser->error = BASIC_SYNTAX_ERROR;
                return 0;
            }
            ++parser->cursor;
        }
        if (function[0] == 'L') return (long long)string_length(text) * BASIC_FIXED_ONE;
        if (function[0] == 'C') return text[0] ? (unsigned char)text[0] * BASIC_FIXED_ONE : 0;
        long long value;
        error = evaluate_expression(text, &value);
        if (error != BASIC_OK) parser->error = error;
        return value;
    }
    if ((*parser->cursor >= '0' && *parser->cursor <= '9') ||
        (*parser->cursor == '.' && parser->cursor[1] >= '0' && parser->cursor[1] <= '9')) {
        unsigned long long significand = 0;
        unsigned int significant_digits = 0, fractional_digits = 0;
        unsigned int dropped_integer_digits = 0, dropped_fraction_digits = 0;
        int has_digits = 0, significant_started = 0;
        while (*parser->cursor >= '0' && *parser->cursor <= '9') {
            unsigned int digit = (unsigned int)(*parser->cursor++ - '0');
            if (!significant_started && digit == 0) {
                /* Ignore leading zeroes in the significand. */
            } else if (significant_digits < 14) {
                significant_started = 1;
                if (significand > (unsigned long long)9223372036854775807LL / 10 ||
                    significand * 10 > (unsigned long long)9223372036854775807LL - digit) {
                    parser->error = BASIC_INTEGER_OVERFLOW;
                    return 0;
                }
                significand = significand * 10 + digit;
                ++significant_digits;
            } else {
                significant_started = 1;
                ++dropped_integer_digits;
            }
            has_digits = 1;
        }
        if (*parser->cursor == '.') {
            ++parser->cursor;
            while (*parser->cursor >= '0' && *parser->cursor <= '9') {
                unsigned int digit = (unsigned int)(*parser->cursor++ - '0');
                ++fractional_digits;
                if (!significant_started && digit == 0) {
                    /* Leading fractional zeroes change scale, not precision. */
                } else if (significant_digits < 14) {
                    significant_started = 1;
                    if (significand > (unsigned long long)9223372036854775807LL / 10 ||
                        significand * 10 > (unsigned long long)9223372036854775807LL - digit) {
                        parser->error = BASIC_INTEGER_OVERFLOW;
                        return 0;
                    }
                    significand = significand * 10 + digit;
                    ++significant_digits;
                } else {
                    significant_started = 1;
                    ++dropped_fraction_digits;
                }
                has_digits = 1;
            }
        }
        if (!has_digits) {
            parser->error = BASIC_SYNTAX_ERROR;
            return 0;
        }
        int decimal_exponent = 0;
        if (*parser->cursor == 'E') {
            ++parser->cursor;
            int exponent_negative = 0;
            if (*parser->cursor == '+' || *parser->cursor == '-') {
                exponent_negative = *parser->cursor == '-';
                ++parser->cursor;
            }
            if (*parser->cursor < '0' || *parser->cursor > '9') {
                parser->error = BASIC_SYNTAX_ERROR;
                return 0;
            }
            while (*parser->cursor >= '0' && *parser->cursor <= '9') {
                unsigned int digit = (unsigned int)(*parser->cursor++ - '0');
                if (decimal_exponent > 100) {
                    parser->error = BASIC_INTEGER_OVERFLOW;
                    return 0;
                }
                decimal_exponent = decimal_exponent * 10 + (int)digit;
            }
            if (exponent_negative) decimal_exponent = -decimal_exponent;
        }
        decimal_exponent += (int)dropped_integer_digits;
        decimal_exponent -= (int)(fractional_digits - dropped_fraction_digits);
        long long value;
        if (fixed_from_integer((long long)significand, &value) != BASIC_OK) {
            parser->error = BASIC_INTEGER_OVERFLOW;
            return 0;
        }
        while (decimal_exponent > 0) {
            if (fixed_multiply(value, 10 * BASIC_FIXED_ONE, &value) != BASIC_OK) {
                parser->error = BASIC_INTEGER_OVERFLOW;
                return 0;
            }
            --decimal_exponent;
        }
        while (decimal_exponent < 0) {
            if (fixed_divide(value, 10 * BASIC_FIXED_ONE, &value) != BASIC_OK) {
                parser->error = BASIC_INTEGER_OVERFLOW;
                return 0;
            }
            ++decimal_exponent;
        }
        return value;
    }
    if (*parser->cursor >= 'A' && *parser->cursor <= 'Z') {
        int parsed_index = variable_index(&parser->cursor);
        if (parsed_index < 0) {
            parser->error = BASIC_SYNTAX_ERROR;
            return 0;
        }
        unsigned int index = (unsigned int)parsed_index;
        if (*parser->cursor == '(') {
            unsigned int flat_index;
            int error = parse_numeric_array_index(&parser->cursor, index, &flat_index);
            if (error != BASIC_OK) {
                parser->error = error;
                return 0;
            }
            return numeric_arrays[index][flat_index];
        }
        if (!variable_set[index]) {
            parser->error = BASIC_UNDEFINED_VARIABLE;
            return 0;
        }
        return variables[index];
    }
    parser->error = BASIC_SYNTAX_ERROR;
    return 0;
}

static long long parse_unary(expression_parser *parser) {
    skip_spaces(parser);
    if (*parser->cursor == '+') {
        ++parser->cursor;
        return parse_unary(parser);
    }
    if (*parser->cursor == '-') {
        ++parser->cursor;
        long long value = parse_unary(parser);
        if (value == (-9223372036854775807LL - 1)) {
            parser->error = BASIC_INTEGER_OVERFLOW;
            return 0;
        }
        return -value;
    }
    return parse_power(parser);
}

static long long parse_power(expression_parser *parser) {
    long long base = parse_primary(parser);
    if (parser->error) return 0;
    skip_spaces(parser);
    if (*parser->cursor != '^') return base;
    ++parser->cursor;
    long long exponent_value = parse_unary(parser);
    if (parser->error) return 0;
    if (exponent_value % BASIC_FIXED_ONE != 0) {
        if (base < 0) {
            parser->error = BASIC_ILLEGAL_ARGUMENT;
            return 0;
        }
        if (base == 0) {
            if (exponent_value <= 0) parser->error = BASIC_ILLEGAL_ARGUMENT;
            return 0;
        }
        long long logarithm, product = 0;
        int error = fixed_math_function("LN", base, &logarithm);
        if (error == BASIC_OK) error = fixed_multiply(logarithm, exponent_value, &product);
        if (error == BASIC_OK) error = fixed_math_function("EXP", product, &product);
        if (error != BASIC_OK) parser->error = error;
        return product;
    }
    long long exponent = exponent_value / BASIC_FIXED_ONE;
    int reciprocal = exponent < 0;
    unsigned long long remaining = (unsigned long long)(reciprocal ? -exponent : exponent);
    long long result = BASIC_FIXED_ONE;
    while (remaining) {
        if (remaining & 1u) {
            long long product;
            if (fixed_multiply(result, base, &product) != BASIC_OK) {
                parser->error = BASIC_INTEGER_OVERFLOW;
                return 0;
            }
            result = product;
        }
        remaining >>= 1;
        if (remaining) {
            long long square;
            if (fixed_multiply(base, base, &square) != BASIC_OK) {
                parser->error = BASIC_INTEGER_OVERFLOW;
                return 0;
            }
            base = square;
        }
    }
    if (reciprocal) {
        long long inverse;
        if (fixed_divide(BASIC_FIXED_ONE, result, &inverse) != BASIC_OK) {
            parser->error = result == 0 ? BASIC_DIVISION_BY_ZERO : BASIC_INTEGER_OVERFLOW;
            return 0;
        }
        result = inverse;
    }
    return result;
}

static long long parse_product(expression_parser *parser) {
    long long value = parse_unary(parser);
    while (!parser->error) {
        skip_spaces(parser);
        char operation = *parser->cursor;
        if (operation != '*' && operation != '/') break;
        ++parser->cursor;
        long long right = parse_unary(parser);
        if (parser->error) break;
        if (operation == '*') {
            long long result;
            if (fixed_multiply(value, right, &result) != BASIC_OK) {
                parser->error = BASIC_INTEGER_OVERFLOW;
                break;
            }
            value = result;
        } else {
            long long result;
            int error = fixed_divide(value, right, &result);
            if (error != BASIC_OK) { parser->error = error; break; }
            value = result;
        }
    }
    return value;
}

static long long parse_sum(expression_parser *parser) {
    long long value = parse_product(parser);
    while (!parser->error) {
        skip_spaces(parser);
        char operation = *parser->cursor;
        if (operation != '+' && operation != '-') break;
        ++parser->cursor;
        long long right = parse_product(parser);
        if (parser->error) break;
        long long result;
        int overflow = operation == '+'
            ? __builtin_add_overflow(value, right, &result)
            : __builtin_sub_overflow(value, right, &result);
        if (overflow) {
            parser->error = BASIC_INTEGER_OVERFLOW;
            break;
        }
        value = result;
    }
    return value;
}

static int consume_expression_operator(expression_parser *parser, const char *word) {
    skip_spaces(parser);
    const char *cursor = parser->cursor;
    unsigned int i = 0;
    while (word[i] && cursor[i] == word[i]) ++i;
    if (word[i] != '\0' || (cursor[i] >= 'A' && cursor[i] <= 'Z')) return 0;
    parser->cursor = cursor + i;
    return 1;
}

enum {
    REL_NONE, REL_EQ, REL_NE, REL_LT, REL_LE, REL_GT, REL_GE
};

static int parse_relation_operator(const char **cursor) {
    const char *text = *cursor;
    while (*text == ' ') ++text;
    int relation = REL_NONE;
    if (text[0] == '=') { relation = REL_EQ; ++text; }
    else if (text[0] == '<' && text[1] == '>') { relation = REL_NE; text += 2; }
    else if (text[0] == '<' && text[1] == '=') { relation = REL_LE; text += 2; }
    else if (text[0] == '>' && text[1] == '=') { relation = REL_GE; text += 2; }
    else if (text[0] == '<') { relation = REL_LT; ++text; }
    else if (text[0] == '>') { relation = REL_GT; ++text; }
    if (relation != REL_NONE) *cursor = text;
    return relation;
}

static int compare_basic_strings(const char *left, const char *right) {
    while (*left && *right && (unsigned char)*left == (unsigned char)*right) {
        ++left;
        ++right;
    }
    if ((unsigned char)*left < (unsigned char)*right) return -1;
    if ((unsigned char)*left > (unsigned char)*right) return 1;
    return 0;
}

static int relation_result(int relation, int comparison) {
    switch (relation) {
        case REL_EQ: return comparison == 0;
        case REL_NE: return comparison != 0;
        case REL_LT: return comparison < 0;
        case REL_LE: return comparison <= 0;
        case REL_GT: return comparison > 0;
        default: return comparison >= 0;
    }
}

static long long parse_relation(expression_parser *parser) {
    const char *string_cursor = parser->cursor;
    char left_string[BASIC_STRING_LENGTH], right_string[BASIC_STRING_LENGTH];
    int string_error = parse_string_prefix(&string_cursor, left_string,
                                           sizeof(left_string));
    if (string_error == BASIC_OK) {
        int string_relation = parse_relation_operator(&string_cursor);
        if (string_relation != REL_NONE) {
            int error = parse_string_prefix(&string_cursor, right_string,
                                            sizeof(right_string));
            if (error != BASIC_OK) {
                parser->error = error;
                return 0;
            }
            parser->cursor = string_cursor;
            return relation_result(string_relation,
                                   compare_basic_strings(left_string, right_string))
                ? BASIC_FIXED_ONE : 0;
        }
    }

    long long left = parse_sum(parser);
    if (parser->error) return 0;
    for (;;) {
        int relation = parse_relation_operator(&parser->cursor);
        if (relation == REL_NONE) return left;
        long long right = parse_sum(parser);
        if (parser->error) return 0;
        left = relation_result(relation, left < right ? -1 : left > right ? 1 : 0)
            ? BASIC_FIXED_ONE : 0;
    }
}

static long long parse_not(expression_parser *parser) {
    if (consume_expression_operator(parser, "NOT"))
        return parse_not(parser) == 0 ? BASIC_FIXED_ONE : 0;
    return parse_relation(parser);
}

static long long parse_and(expression_parser *parser) {
    long long value = parse_not(parser);
    while (!parser->error) {
        const char *saved = parser->cursor;
        if (!consume_expression_operator(parser, "AND")) {
            parser->cursor = saved;
            break;
        }
        long long right = parse_not(parser);
        if (parser->error) break;
        if (right == 0) value = 0;
    }
    return value;
}

static long long parse_or(expression_parser *parser) {
    long long value = parse_and(parser);
    while (!parser->error) {
        const char *saved = parser->cursor;
        if (!consume_expression_operator(parser, "OR")) {
            parser->cursor = saved;
            break;
        }
        long long right = parse_and(parser);
        if (parser->error) break;
        if (right != 0) value = BASIC_FIXED_ONE;
    }
    return value;
}

static int parse_expression_prefix(const char **text, long long *result) {
    expression_parser parser = {*text, BASIC_OK};
    skip_spaces(&parser);
    if (*parser.cursor == '\0') return BASIC_SYNTAX_ERROR;
    *result = parse_or(&parser);
    skip_spaces(&parser);
    if (parser.error) return parser.error;
    *text = parser.cursor;
    return BASIC_OK;
}

static int evaluate_expression(const char *text, long long *result) {
    int error = parse_expression_prefix(&text, result);
    if (error != BASIC_OK) return error;
    while (*text == ' ') ++text;
    return *text == '\0' ? BASIC_OK : BASIC_SYNTAX_ERROR;
}

static int parse_line_target(const char *text, unsigned int *target) {
    long long value;
    int error = evaluate_expression(text, &value);
    if (error != BASIC_OK) return error;
    value = fixed_round(value);
    if (value <= 0 || value > 9999) return BASIC_SYNTAX_ERROR;
    *target = (unsigned int)value;
    return BASIC_OK;
}

static int consume_word(const char **text, const char *word);

static int parse_on_branch(const char *argument, int *jump,
                           unsigned int *target) {
    long long selector_value;
    int error = parse_expression_prefix(&argument, &selector_value);
    if (error != BASIC_OK) return error;
    long long selector = fixed_round(selector_value);
    while (*argument == ' ') ++argument;

    int gosub = 0;
    if (consume_word(&argument, "GOTO")) {
        /* GOTO is the compact spelling. */
    } else if (consume_word(&argument, "GOSUB")) {
        gosub = 1;
    } else if (consume_word(&argument, "GO")) {
        if (consume_word(&argument, "TO")) {
            /* GO TO */
        } else if (consume_word(&argument, "SUB")) {
            gosub = 1;
        } else {
            return BASIC_SYNTAX_ERROR;
        }
    } else {
        return BASIC_SYNTAX_ERROR;
    }

    unsigned int selected_target = 0;
    unsigned int choice = 1;
    for (;;) {
        long long branch_value;
        error = parse_expression_prefix(&argument, &branch_value);
        if (error != BASIC_OK) return error;
        long long rounded = fixed_round(branch_value);
        if (rounded <= 0 || rounded > 9999) return BASIC_SYNTAX_ERROR;
        if (selector == (long long)choice)
            selected_target = (unsigned int)rounded;
        ++choice;
        while (*argument == ' ') ++argument;
        if (*argument != ',') break;
        ++argument;
        if (*argument == '\0') return BASIC_SYNTAX_ERROR;
    }
    if (*argument != '\0') return BASIC_SYNTAX_ERROR;
    if (selected_target != 0) {
        *target = selected_target;
        *jump = gosub ? 3 : 1;
    }
    return BASIC_OK;
}

static int consume_word(const char **text, const char *word) {
    const char *cursor = *text;
    while (*cursor == ' ') ++cursor;
    unsigned int i = 0;
    while (word[i] && cursor[i] == word[i]) ++i;
    if (word[i] != '\0' || (cursor[i] != '\0' && cursor[i] != ' ')) return 0;
    cursor += i;
    while (*cursor == ' ') ++cursor;
    *text = cursor;
    return 1;
}

static int parse_for(const char *argument, unsigned int *variable,
                     long long *start, long long *limit, long long *step) {
    while (*argument == ' ') ++argument;
    int parsed_variable = variable_index(&argument);
    if (parsed_variable < 0) return BASIC_SYNTAX_ERROR;
    *variable = (unsigned int)parsed_variable;
    while (*argument == ' ') ++argument;
    if (*argument++ != '=') return BASIC_SYNTAX_ERROR;
    int error = parse_expression_prefix(&argument, start);
    if (error != BASIC_OK) return error;
    if (!consume_word(&argument, "TO")) return BASIC_SYNTAX_ERROR;
    error = parse_expression_prefix(&argument, limit);
    if (error != BASIC_OK) return error;
    *step = BASIC_FIXED_ONE;
    if (*argument != '\0') {
        if (!consume_word(&argument, "STEP")) return BASIC_SYNTAX_ERROR;
        error = evaluate_expression(argument, step);
        if (error != BASIC_OK) return error;
    }
    /* Sinclair BASIC permits STEP 0. The loop then repeats without changing
     * its control variable until the program is interrupted. */
    return BASIC_OK;
}

static int parse_next(const char *argument, unsigned int *variable) {
    while (*argument == ' ') ++argument;
    /* Sinclair BASIC permits NEXT without a variable name.  The active
     * FOR frame supplies the variable when the statement is executed. */
    if (*argument == '\0') {
        *variable = BASIC_VARIABLES;
        return BASIC_OK;
    }
    int parsed_variable = variable_index(&argument);
    if (parsed_variable < 0) return BASIC_SYNTAX_ERROR;
    *variable = (unsigned int)parsed_variable;
    while (*argument == ' ') ++argument;
    return *argument == '\0' ? BASIC_OK : BASIC_SYNTAX_ERROR;
}

static int find_then(const char *text, const char **condition_end, const char **target_text) {
    int quoted = 0;
    for (const char *p = text; p[0] && p[1] && p[2] && p[3]; ++p) {
        if (*p == '"') {
            quoted = !quoted;
            continue;
        }
        if (!quoted && (p == text || p[-1] == ' ') &&
            p[0] == 'T' && p[1] == 'H' &&
            p[2] == 'E' && p[3] == 'N' && (p[4] == '\0' || p[4] == ' ')) {
            *condition_end = p;
            *target_text = p + 4;
            while (**target_text == ' ') ++*target_text;
            return 1;
        }
    }
    return 0;
}

static int execute_if(const char *argument, int *taken, unsigned int *target) {
    const char *condition_end;
    const char *target_text;
    if (!find_then(argument, &condition_end, &target_text)) return BASIC_SYNTAX_ERROR;
    char condition[BASIC_LINE_TEXT];
    unsigned int length = (unsigned int)(condition_end - argument);
    while (length && argument[length - 1] == ' ') --length;
    if (length == 0 || length >= sizeof(condition)) return BASIC_SYNTAX_ERROR;
    for (unsigned int i = 0; i < length; ++i) condition[i] = argument[i];
    condition[length] = '\0';

    long long condition_value;
    int error = evaluate_expression(condition, &condition_value);
    if (error != BASIC_OK) return error;
    if (*target_text != '\0') {
        const char *line_target = target_text;
        const char *go = command_argument(target_text, "GOTO");
        if (go != 0) {
            line_target = go;
        } else {
            go = command_argument(target_text, "GO");
            if (go != 0 && consume_word(&go, "TO")) line_target = go;
        }
        error = parse_line_target(line_target, target);
        if (error != BASIC_OK) return error;
    } else {
        *target = 0;
    }
    *taken = condition_value != 0;
    return BASIC_OK;
}

static int looks_like_expression(const char *text) {
    static const char *const numeric_prefixes[] = {
        "PI", "PEEK", "ATTR", "POINT", "USR", "FN", "RND",
        "ABS", "INT", "SGN", "SQR", "SIN", "COS", "TAN",
        "ASN", "ACS", "ATN", "EXP", "LN", "LEN", "CODE", "VAL"
    };
    for (unsigned int i = 0;
         i < sizeof(numeric_prefixes) / sizeof(numeric_prefixes[0]); ++i) {
        const char *name = numeric_prefixes[i];
        unsigned int length = 0;
        while (name[length] && text[length] == name[length]) ++length;
        if (name[length] == '\0' &&
            (text[length] == '\0' || text[length] == ' ' || text[length] == '('))
            return 1;
    }
    if (text[0] == 'B' && text[1] == 'I' && text[2] == 'N' &&
        (text[3] == ' ' || text[3] == '\0' || text[3] == '0' || text[3] == '1'))
        return 1;
    if ((text[0] == 'L' && text[1] == 'E' && text[2] == 'N' && text[3] == '(') ||
        (text[0] == 'C' && text[1] == 'O' && text[2] == 'D' && text[3] == 'E' && text[4] == '(') ||
        (text[0] == 'V' && text[1] == 'A' && text[2] == 'L' && text[3] == '(')) return 1;
    unsigned int non_space = 0;
    const char *last = text;
    for (const char *p = text; *p; ++p) {
        if (*p == ' ') continue;
        ++non_space;
        last = p;
        if (*p == '+' || *p == '-' || *p == '*' || *p == '/' || *p == '^' ||
            *p == '(' || *p == ')' ||
            *p == '=' || *p == '<' || *p == '>')
            return 1;
        if ((p == text || p[-1] == ' ') &&
            ((p[0] == 'A' && p[1] == 'N' && p[2] == 'D') ||
             (p[0] == 'O' && p[1] == 'R') ||
             (p[0] == 'N' && p[1] == 'O' && p[2] == 'T')) &&
            (p[(p[0] == 'O') ? 2 : 3] == '\0' || p[(p[0] == 'O') ? 2 : 3] == ' '))
            return 1;
    }
    if ((text[0] >= '0' && text[0] <= '9') ||
        (text[0] == '.' && text[1] >= '0' && text[1] <= '9')) return 1;
    if (text[0] == 'R' && text[1] == 'N' && text[2] == 'D') return 1;
    if (text[0] >= 'A' && text[0] <= 'Z') {
        const char *identifier = text + 1;
        while ((*identifier >= 'A' && *identifier <= 'Z') ||
               (*identifier >= '0' && *identifier <= '9')) ++identifier;
        while (*identifier == ' ') ++identifier;
        if (*identifier == '\0') return 1;
    }
    return non_space == 1 && last >= text && *last >= 'A' && *last <= 'Z';
}

static int looks_like_string_expression(const char *text) {
    if (*text == '"') return 1;
    if (text[0] >= 'A' && text[0] <= 'Z' && text[1] == '$') return 1;
    if ((text[0] == 'C' && text[1] == 'H' && text[2] == 'R' && text[3] == '$') ||
        (text[0] == 'S' && text[1] == 'T' && text[2] == 'R' && text[3] == '$') ||
        (text[0] == 'I' && text[1] == 'N' && text[2] == 'K' &&
         text[3] == 'E' && text[4] == 'Y' && text[5] == '$')) return 1;
    return 0;
}

static unsigned int format_integer(char *output, long long value) {
    char digits[20];
    unsigned int length = 0;
    unsigned int count = 0;
    unsigned long long magnitude;
    if (value < 0) {
        output[length++] = '-';
        magnitude = (unsigned long long)(-(value + 1)) + 1;
    } else {
        magnitude = (unsigned long long)value;
    }
    do {
        digits[count++] = (char)('0' + magnitude % 10);
        magnitude /= 10;
    } while (magnitude && count < sizeof(digits));
    while (count) output[length++] = digits[--count];
    return length;
}

static unsigned int format_fixed(char *output, long long value) {
    unsigned int length = 0;
    unsigned long long magnitude = value < 0
        ? (unsigned long long)(-(value + 1)) + 1 : (unsigned long long)value;
    if (value < 0) output[length++] = '-';
    unsigned long long whole = magnitude / BASIC_FIXED_ONE;
    unsigned long long fraction = magnitude % BASIC_FIXED_ONE;
    unsigned long long decimal = (fraction * 1000000ULL + BASIC_FIXED_ONE / 2) /
                                 BASIC_FIXED_ONE;
    if (decimal == 1000000ULL) { ++whole; decimal = 0; }
    length += format_integer(output + length, (long long)whole);
    if (decimal == 0) return length;
    char digits[6];
    for (int i = 5; i >= 0; --i) {
        digits[i] = (char)('0' + decimal % 10);
        decimal /= 10;
    }
    unsigned int count = 6;
    while (count && digits[count - 1] == '0') --count;
    output[length++] = '.';
    for (unsigned int i = 0; i < count; ++i) output[length++] = digits[i];
    return length;
}

static int execute_dim(const char *argument) {
    while (*argument == ' ') ++argument;
    int parsed_variable = variable_index(&argument);
    if (parsed_variable < 0) return BASIC_SYNTAX_ERROR;
    unsigned int variable = (unsigned int)parsed_variable;
    int string_type = *argument == '$';
    if (string_type) ++argument;
    while (*argument == ' ') ++argument;
    if (*argument++ != '(') return BASIC_SYNTAX_ERROR;
    unsigned int count = 0, elements = 1;
    unsigned int requested[BASIC_ARRAY_DIMENSIONS];
    unsigned short extents[BASIC_ARRAY_DIMENSIONS];
    for (;;) {
        if (count == BASIC_ARRAY_DIMENSIONS) return BASIC_SYNTAX_ERROR;
        long long dimension_size;
        int error = parse_expression_prefix(&argument, &dimension_size);
        if (error != BASIC_OK) return error;
        dimension_size = fixed_round(dimension_size);
        if (dimension_size < 0 || (unsigned long long)dimension_size > BASIC_ARRAY_ELEMENTS)
            return BASIC_SUBSCRIPT_ERROR;
        requested[count++] = (unsigned int)dimension_size;
        while (*argument == ' ') ++argument;
        if (*argument == ')') {
            ++argument;
            break;
        }
        if (*argument++ != ',') return BASIC_SYNTAX_ERROR;
    }
    while (*argument == ' ') ++argument;
    if (*argument != '\0') return BASIC_SYNTAX_ERROR;
    if (string_type) {
        if (count == 1) {
            if (requested[0] == 0 || requested[0] > 63) return BASIC_SUBSCRIPT_ERROR;
            extents[0] = (unsigned short)requested[0];
            elements = requested[0];
        } else {
            elements = 1;
            for (unsigned int i = 0; i + 1 < count; ++i) {
                unsigned int extent = requested[i] + 1;
                if (elements > BASIC_ARRAY_ELEMENTS / extent)
                    return BASIC_SUBSCRIPT_ERROR;
                elements *= extent;
                extents[i] = (unsigned short)extent;
            }
            unsigned int width = requested[count - 1];
            if (width == 0 || width > 63 || elements > BASIC_ARRAY_ELEMENTS / width)
                return BASIC_SUBSCRIPT_ERROR;
            extents[count - 1] = (unsigned short)width;
            elements *= width;
        }
        for (unsigned int i = 0; i < BASIC_ARRAY_DIMENSIONS; ++i)
            string_array_extents[variable][i] = i < count ? extents[i] : 0;
        string_array_counts[variable] = (unsigned short)count;
        for (unsigned int i = 0; i < elements; ++i) string_arrays[variable][i] = ' ';
        string_array_set[variable] = 1;
        string_variable_set[variable] = 0;
        return BASIC_OK;
    }
    elements = 1;
    for (unsigned int i = 0; i < count; ++i) {
        unsigned int extent = requested[i] + 1;
        if (elements > BASIC_ARRAY_ELEMENTS / extent) return BASIC_SUBSCRIPT_ERROR;
        elements *= extent;
        extents[i] = (unsigned short)extent;
    }
    for (unsigned int i = 0; i < BASIC_ARRAY_DIMENSIONS; ++i)
        numeric_array_extents[variable][i] = i < count ? extents[i] : 0;
    numeric_array_counts[variable] = (unsigned short)count;
    for (unsigned int i = 0; i < elements; ++i) numeric_arrays[variable][i] = 0;
    numeric_array_set[variable] = 1;
    return BASIC_OK;
}

static int execute_let(const char *argument) {
    while (*argument == ' ') ++argument;
    int parsed_variable = variable_index(&argument);
    if (parsed_variable < 0) return BASIC_SYNTAX_ERROR;
    unsigned int index = (unsigned int)parsed_variable;
    int string_type = *argument == '$';
    if (string_type) ++argument;
    int array_target = 0;
    unsigned int array_index = 0;
    if (!string_type && *argument == '(') {
        int error = parse_numeric_array_index(&argument, index, &array_index);
        if (error != BASIC_OK) return error;
        array_target = 1;
    }
    if (string_type && string_array_set[index]) {
        unsigned int offset, target_length;
        int error = parse_string_array_reference(&argument, index, &offset,
                                                 &target_length);
        if (error != BASIC_OK) return error;
        while (*argument == ' ') ++argument;
        if (*argument++ != '=') return BASIC_SYNTAX_ERROR;
        char value[64];
        error = evaluate_string(argument, value, sizeof(value));
        if (error != BASIC_OK) return error;
        assign_fixed_string(&string_arrays[index][offset], target_length, value);
        return BASIC_OK;
    }
    int sliced_string = 0;
    unsigned int slice_first = 1, slice_last = 0;
    if (string_type && *argument == '(') {
        if (!string_variable_set[index]) return BASIC_UNDEFINED_VARIABLE;
        unsigned int current_length = string_length(string_variables[index]);
        int error = parse_slice_bounds(&argument, current_length, &slice_first, &slice_last);
        if (error != BASIC_OK) return error;
        sliced_string = 1;
    }
    while (*argument == ' ') ++argument;
    if (*argument++ != '=') return BASIC_SYNTAX_ERROR;
    if (string_type) {
        char value[sizeof(string_variables[index])];
        int error = evaluate_string(argument, value, sizeof(value));
        if (error != BASIC_OK) return error;
        if (sliced_string) {
            unsigned int target_length = slice_first <= slice_last
                ? slice_last - slice_first + 1 : 0;
            unsigned int value_length = string_length(value);
            for (unsigned int i = 0; i < target_length; ++i)
                string_variables[index][slice_first - 1 + i] = i < value_length ? value[i] : ' ';
            return BASIC_OK;
        }
        unsigned int i = 0;
        while (value[i]) {
            string_variables[index][i] = value[i];
            ++i;
        }
        string_variables[index][i] = '\0';
        string_variable_set[index] = 1;
        return BASIC_OK;
    }
    long long value;
    int error = evaluate_expression(argument, &value);
    if (error != BASIC_OK) return error;
    if (array_target) {
        numeric_arrays[index][array_index] = value;
        return BASIC_OK;
    }
    variables[index] = value;
    variable_set[index] = 1;
    return BASIC_OK;
}

static int format_print_item(const char *item, char *output, unsigned int capacity,
                             unsigned int *length, int *numeric) {
    *length = 0;
    *numeric = 0;
    char value[BASIC_LINE_TEXT];
    if (looks_like_string_expression(item)) {
        int error = evaluate_string(item, value, sizeof(value));
        if (error != BASIC_OK) return error;
    } else if (looks_like_expression(item)) {
        long long number;
        int error = evaluate_expression(item, &number);
        if (error != BASIC_OK) return error;
        *length = format_fixed(value, number);
        value[*length] = '\0';
        *numeric = 1;
    } else {
        unsigned int begin = 0, end = string_length(item);
        if (item[0] == '"') {
            if (end < 2 || item[end - 1] != '"') return BASIC_SYNTAX_ERROR;
            begin = 1;
            --end;
        }
        unsigned int source = begin;
        while (source < end) {
            if (item[source] == '\\' && source + 1 < end &&
                item[source + 1] >= 'a' && item[source + 1] <= 'u') {
                value[*length] = (char)(0x80 + item[source + 1] - 'a');
                ++source;
            } else value[*length] = item[source];
            ++source;
            ++*length;
        }
        value[*length] = '\0';
    }
    if (*length >= capacity) return BASIC_SYNTAX_ERROR;
    unsigned int source = 0;
    *length = 0;
    while (value[source] && *length + 1 < capacity) {
        if (value[source] == '\\' && value[source + 1] >= 'a' &&
            value[source + 1] <= 'u') {
            output[(*length)++] = (char)(0x80 + value[source + 1] - 'a');
            source += 2;
        } else output[(*length)++] = value[source++];
    }
    output[*length] = '\0';
    return BASIC_OK;
}

typedef struct {
    int ink, paper, bright, inverse, over, flash;
} basic_print_style;

static int print_ensure_screen(void) {
    if (graphics_enabled || print_screen_ready) return BASIC_OK;
    return print_clear_screen();
}

static int print_scroll(void) {
    unsigned char attribute = permanent_attribute();
    if (graphics_enabled) {
        if (zx_gfx_colors(attribute & 7u, (attribute >> 3) & 7u) < 0 ||
            zx_gfx_style((attribute >> 6) & 1u, 0) < 0 || zx_gfx_scroll() < 0 ||
            set_graphics_colors() != BASIC_OK || set_graphics_style() != BASIC_OK)
            return BASIC_GRAPHICS_RANGE;
    } else {
        int error = print_ensure_screen();
        if (error != BASIC_OK || zx_console_scroll() < 0) return BASIC_GRAPHICS_RANGE;
    }
    for (unsigned int row = 1; row < BASIC_SCREEN_ROWS; ++row)
        for (unsigned int column = 0; column < BASIC_SCREEN_COLUMNS; ++column) {
            basic_screen[row - 1][column] = basic_screen[row][column];
            basic_attributes[row - 1][column] = basic_attributes[row][column];
        }
    for (unsigned int column = 0; column < BASIC_SCREEN_COLUMNS; ++column) {
        basic_screen[BASIC_SCREEN_ROWS - 1][column] = ' ';
        basic_attributes[BASIC_SCREEN_ROWS - 1][column] = attribute;
    }
    print_row = print_rows - 1;
    if (!graphics_enabled) return paint_console_blank_row(print_row);
    return BASIC_OK;
}

static int print_newline(void) {
    print_column = 0;
    if (++print_row >= print_rows) return print_scroll();
    return BASIC_OK;
}

static int print_character(unsigned char character, const basic_print_style *style) {
    int error = print_ensure_screen();
    if (error != BASIC_OK) return error;
    int previous = zx_gfx_read_byte(22528u + print_row * 32u + print_column);
    if (previous < 0) return BASIC_GRAPHICS_RANGE;
    unsigned char attribute = basic_spectrum_attribute(
        style->ink, style->paper, style->bright, style->inverse, style->flash,
        (unsigned char)previous);
    if (graphics_enabled) {
        if (zx_gfx_colors(attribute & 7u, (attribute >> 3) & 7u) < 0 ||
            zx_gfx_style((attribute >> 6) & 1u, 0) < 0 ||
            zx_gfx_text_at(print_column, print_row, (const char *)&character, 1,
                           (unsigned int)(style->over | ((attribute >> 6) & 2u))) < 0)
            return BASIC_GRAPHICS_RANGE;
    } else {
        unsigned int native_attribute = console_attribute(attribute);
        if (style->over) native_attribute |= ZX_CONSOLE_PRINT_OVER;
        if (zx_console_draw_at(print_column, print_row, (const char *)&character,
                               1, native_attribute) < 0)
            return BASIC_GRAPHICS_RANGE;
    }
    if (print_row < BASIC_SCREEN_ROWS && print_column < BASIC_SCREEN_COLUMNS)
        basic_screen[print_row][print_column] = character;
    if (print_row < BASIC_SCREEN_ROWS && print_column < BASIC_SCREEN_COLUMNS)
        basic_attributes[print_row][print_column] = attribute;
    if (++print_column >= 32) return print_newline();
    return BASIC_OK;
}

static int print_backspace(void) {
    if (print_column != 0) --print_column;
    else if (print_row != 0) { --print_row; print_column = 31; }
    return BASIC_OK;
}

static int print_tab(unsigned int target, const basic_print_style *style) {
    target &= 31u;
    if (target < print_column) {
        int error = print_newline();
        if (error != BASIC_OK) return error;
    }
    while (print_column < target) {
        int error = print_character(' ', style);
        if (error != BASIC_OK) return error;
    }
    return BASIC_OK;
}

static int print_comma(const basic_print_style *style) {
    /* ROM PO-COMMA/PO-FILL writes spaces, including their attributes. */
    unsigned int count = 16 - (print_column & 15u);
    while (count--) {
        int error = print_character(' ', style);
        if (error != BASIC_OK) return error;
    }
    return BASIC_OK;
}

static int print_contrast_color(int color) {
    static const unsigned char luminance[8] = {0, 29, 76, 105, 150, 179, 226, 255};
    return luminance[color & 7] >= 128 ? 0 : 7;
}

static void print_set_color(basic_print_style *style, int ink, int color) {
    /* Resolve transparent/contrast colors against each destination cell. */
    if (ink) style->ink = color;
    else style->paper = color;
}

static int print_string_bytes(const char *text, unsigned int length,
                              basic_print_style *style) {
    for (unsigned int i = 0; i < length; ++i) {
        unsigned char character = (unsigned char)text[i];
        int error = BASIC_OK;
        if (character == 6) error = print_comma(style);
        else if (character == 8) error = print_backspace();
        else if (character == 12) error = print_clear_screen();
        else if (character == 13) error = print_newline();
        else if (character >= 16 && character <= 21 && i + 1 < length) {
            int value = (unsigned char)text[++i];
            if (character == 16 && value <= 15) print_set_color(style, 1, value);
            else if (character == 17 && value <= 15) print_set_color(style, 0, value);
            else if (character == 18 && (value == 0 || value == 1 || value == 8))
                style->flash = value;
            else if (character == 19 && (value == 0 || value == 1 || value == 8))
                style->bright = value;
            else if (character == 20 && (value <= 1 || value == 8)) {
                if (value != 8) style->inverse = value;
            } else if (character == 21 && (value <= 1 || value == 8)) {
                if (value != 8) style->over = value;
            }
        } else if (character == 22 && i + 2 < length) {
            unsigned int row = (unsigned char)text[++i];
            unsigned int column = (unsigned char)text[++i];
            if (row >= BASIC_SPECTRUM_TEXT_ROWS || column >= 32)
                return BASIC_GRAPHICS_RANGE;
            print_row = row;
            print_column = column;
        } else if (character == 23 && i + 2 < length) {
            unsigned int target = (unsigned char)text[++i];
            target |= (unsigned int)(unsigned char)text[++i] << 8;
            error = print_tab(target, style);
        } else if (character < 32) {
            /* Undefined Spectrum control bytes have no printable glyph. */
        } else if (character >= 32) {
            error = print_character(character, style);
        }
        if (error != BASIC_OK) return error;
    }
    return BASIC_OK;
}

static int execute_print(const char *argument) {
    const char *stream_cursor = argument;
    while (*stream_cursor == ' ') ++stream_cursor;
    if (*stream_cursor == '#') {
        ++stream_cursor;
        long long stream;
        int stream_error = parse_expression_prefix(&stream_cursor, &stream);
        if (stream_error != BASIC_OK) return stream_error;
        stream = fixed_round(stream);
        while (*stream_cursor == ' ') ++stream_cursor;
        if (stream < 0 || stream > 3) return BASIC_ILLEGAL_ARGUMENT;
        if (*stream_cursor == ';' || *stream_cursor == ',')
            argument = stream_cursor + 1;
        else if (*stream_cursor == '\0')
            argument = stream_cursor;
        else
            return BASIC_SYNTAX_ERROR;
    }
    basic_print_style style = {graphics_ink, graphics_paper, graphics_bright,
                               graphics_inverse, graphics_over, graphics_flash};
    const char *part = argument;
    int quoted = 0, depth = 0;
    char final_separator = 0;
    for (const char *cursor = argument;; ++cursor) {
        if (*cursor == '"') quoted = !quoted;
        else if (!quoted && *cursor == '(') ++depth;
        else if (!quoted && *cursor == ')' && depth > 0) --depth;
        int at_coordinate_comma = 0;
        if (*cursor == ',' && !quoted && depth == 0) {
            const char *prefix = part;
            while (*prefix == ' ') ++prefix;
            if ((prefix[0] == 'A' || prefix[0] == 'a') &&
                (prefix[1] == 'T' || prefix[1] == 't') && prefix[2] == ' ') {
                at_coordinate_comma = 1;
                for (const char *scan = prefix + 3; scan < cursor; ++scan)
                    if (*scan == ',') at_coordinate_comma = 0;
            }
        }
        int delimiter = !quoted && depth == 0 && !at_coordinate_comma &&
            (*cursor == ',' || *cursor == ';' || *cursor == '\'');
        if (!delimiter && *cursor != '\0') continue;

        const char *start = part, *end = cursor;
        while (start < end && *start == ' ') ++start;
        while (end > start && end[-1] == ' ') --end;
        if (start < end) {
            final_separator = 0;
            char item[BASIC_LINE_TEXT];
            unsigned int item_length = (unsigned int)(end - start);
            if (item_length >= sizeof(item)) return BASIC_SYNTAX_ERROR;
            for (unsigned int i = 0; i < item_length; ++i) item[i] = start[i];
            item[item_length] = '\0';
            const char *control = command_argument(item, "AT");
            if (control != 0) {
                long long row, column;
                int error = parse_pair(control, &row, &column);
                if (error != BASIC_OK) return error;
                if (row < 0 || row >= BASIC_SPECTRUM_TEXT_ROWS ||
                    column < 0 || column >= 32)
                    return BASIC_GRAPHICS_RANGE;
                print_row = (unsigned int)row;
                print_column = (unsigned int)column;
            } else if ((control = command_argument(item, "TAB")) != 0) {
                long long target;
                int error = evaluate_expression(control, &target);
                if (error != BASIC_OK) return error;
                target = fixed_round(target);
                if (target < 0) target = 32 - ((-target) % 32);
                error = print_tab((unsigned int)target, &style);
                if (error != BASIC_OK) return error;
            } else if ((control = command_argument(item, "PAPER")) != 0 ||
                       (control = command_argument(item, "INK")) != 0) {
                long long color;
                int error = evaluate_expression(control, &color);
                if (error != BASIC_OK) return error;
                color = fixed_round(color);
                if (color < 0 || color > 15) return BASIC_GRAPHICS_RANGE;
                print_set_color(&style, item[0] != 'P' && item[0] != 'p', (int)color);
            } else if ((control = command_argument(item, "OVER")) != 0 ||
                       (control = command_argument(item, "FLASH")) != 0 ||
                       (control = command_argument(item, "BRIGHT")) != 0 ||
                       (control = command_argument(item, "INVERSE")) != 0) {
                long long value;
                int error = evaluate_expression(control, &value);
                if (error != BASIC_OK) return error;
                value = fixed_round(value);
                if (item[0] == 'O' || item[0] == 'o') {
                    if (value != 0 && value != 1 && value != 8)
                        return BASIC_SYNTAX_ERROR;
                    if (value != 8) style.over = (int)value;
                } else if (item[0] == 'F' || item[0] == 'f') {
                    if (value != 0 && value != 1 && value != 8) return BASIC_GRAPHICS_RANGE;
                    style.flash = (int)value;
                } else if (item[0] == 'B' || item[0] == 'b') {
                    if (value != 0 && value != 1 && value != 8) return BASIC_GRAPHICS_RANGE;
                    style.bright = (int)value;
                } else {
                    if (value != 0 && value != 1 && value != 8)
                        return BASIC_GRAPHICS_RANGE;
                    if (value != 8) style.inverse = (int)value;
                }
            } else {
                char text[BASIC_LINE_TEXT];
                unsigned int text_length;
                int numeric;
                int error = format_print_item(item, text, sizeof(text), &text_length,
                                              &numeric);
                if (error != BASIC_OK) return error;
                if (numeric) {
                    unsigned int padding = text[0] == '-' ? 1u : 2u;
                    if (text_length + padding + 1u > sizeof(text))
                        return BASIC_SYNTAX_ERROR;
                    if (text[0] != '-') {
                        for (unsigned int i = text_length; i > 0; --i)
                            text[i] = text[i - 1];
                        text[0] = ' ';
                        ++text_length;
                    }
                    text[text_length++] = ' ';
                    text[text_length] = '\0';
                }
                error = print_string_bytes(text, text_length, &style);
                if (error != BASIC_OK) return error;
            }
        }

        if (*cursor == '\0') break;
        if (delimiter && !at_coordinate_comma) {
            if (*cursor == ',') {
                int error = print_comma(&style);
                if (error != BASIC_OK) return error;
            } else if (*cursor == '\'') {
                int error = print_newline();
                if (error != BASIC_OK) return error;
            }
            final_separator = *cursor;
        }
        part = cursor + 1;
    }
    /* Inline PRINT attributes are temporary; standalone INK/PAPER persist. */
    if (graphics_enabled && (set_graphics_colors() != BASIC_OK ||
                             set_graphics_style() != BASIC_OK))
        return BASIC_GRAPHICS_RANGE;
    if (final_separator != ';' && final_separator != ',' && final_separator != '\'')
        return print_newline();
    return BASIC_OK;
}

static int parse_input_number(const char *text, long long *value) {
    int error = evaluate_expression(text, value);
    return error == BASIC_SYNTAX_ERROR ? BASIC_INVALID_NUMBER : error;
}

static int execute_input(const char *argument) {
    while (*argument == ' ') ++argument;
    char prompt[64] = "? ";
    /* Spectrum syntax is INPUT "prompt";variable. Accept the older local
     * spelling INPUT ;"prompt";variable as well. */
    if (*argument == ';' || *argument == '"') {
        if (*argument == ';') {
            ++argument;
            while (*argument == ' ') ++argument;
        }
        if (*argument++ != '"') return BASIC_SYNTAX_ERROR;
        unsigned int prompt_length = 0;
        while (*argument && *argument != '"') {
            if (prompt_length + 1 >= sizeof(prompt)) return BASIC_SYNTAX_ERROR;
            prompt[prompt_length++] = *argument++;
        }
        if (*argument++ != '"') return BASIC_SYNTAX_ERROR;
        prompt[prompt_length] = '\0';
        while (*argument == ' ') ++argument;
        if (*argument++ != ';') return BASIC_SYNTAX_ERROR;
        while (*argument == ' ') ++argument;
    }
    int parsed_variable = variable_index(&argument);
    if (parsed_variable < 0) return BASIC_SYNTAX_ERROR;
    unsigned int index = (unsigned int)parsed_variable;
    int string_type = *argument == '$';
    if (string_type) ++argument;
    int string_array_target = string_type &&
        string_array_set[index] != 0;
    unsigned int string_array_offset = 0, string_array_length = 0;
    if (string_array_target) {
        int error = parse_string_array_reference(&argument, index,
                                                 &string_array_offset,
                                                 &string_array_length);
        if (error != BASIC_OK) return error;
    }
    int array_target = 0;
    unsigned int array_index = 0;
    if (!string_type && *argument == '(') {
        int error = parse_numeric_array_index(&argument, index, &array_index);
        if (error != BASIC_OK) return error;
        array_target = 1;
    }
    while (*argument == ' ') ++argument;
    if (*argument != '\0') return BASIC_SYNTAX_ERROR;
    char input[sizeof(string_variables[index])];
    int length = zx_readline_prompt(prompt, input, sizeof(input));
    if (length == -3) return BASIC_BREAK;
    if (length < 0) return BASIC_INVALID_NUMBER;
    if (string_type) {
        if (string_array_target) {
            assign_fixed_string(&string_arrays[index][string_array_offset],
                                string_array_length, input);
            return BASIC_OK;
        }
        for (int i = 0; i <= length; ++i) string_variables[index][i] = input[i];
        string_variable_set[index] = 1;
        return BASIC_OK;
    }
    long long value;
    int error = parse_input_number(input, &value);
    if (error != BASIC_OK) return error;
    if (array_target) {
        numeric_arrays[index][array_index] = value;
        return BASIC_OK;
    }
    variables[index] = value;
    variable_set[index] = 1;
    return BASIC_OK;
}

static void restore_data(unsigned int target_line) {
    data_line = 0;
    data_offset = 0;
    while (data_line < execution_count && execution[data_line].number < target_line)
        ++data_line;
}

static int read_data_item(char *item, unsigned int capacity) {
    while (data_line < execution_count) {
        const char *argument = command_argument(execution[data_line].text, "DATA");
        if (argument == 0) {
            ++data_line;
            data_offset = 0;
            continue;
        }
        const char *start = argument + data_offset;
        while (*start == ' ') ++start;
        if (*start == '\0') {
            ++data_line;
            data_offset = 0;
            continue;
        }
        const char *end = start;
        int depth = 0, quoted = 0;
        while (*end) {
            if (*end == '"') quoted = !quoted;
            else if (!quoted && *end == '(') ++depth;
            else if (!quoted && *end == ')' && depth > 0) --depth;
            else if (!quoted && *end == ',' && depth == 0) break;
            ++end;
        }
        if (end == start) return BASIC_SYNTAX_ERROR;
        unsigned int length = (unsigned int)(end - start);
        while (length && start[length - 1] == ' ') --length;
        if (length == 0 || length >= capacity) return BASIC_SYNTAX_ERROR;
        for (unsigned int i = 0; i < length; ++i) item[i] = start[i];
        item[length] = '\0';
        if (*end == ',') data_offset = (unsigned int)(end + 1 - argument);
        else {
            ++data_line;
            data_offset = 0;
        }
        return BASIC_OK;
    }
    return BASIC_OUT_OF_DATA;
}

static int execute_read(const char *argument) {
    while (*argument == ' ') ++argument;
    if (*argument == '\0') return BASIC_SYNTAX_ERROR;
    for (;;) {
        int parsed_variable = variable_index(&argument);
        if (parsed_variable < 0) return BASIC_SYNTAX_ERROR;
        unsigned int index = (unsigned int)parsed_variable;
        int string_type = *argument == '$';
        if (string_type) ++argument;
        int string_array_target = string_type &&
            string_array_set[index] != 0;
        unsigned int string_array_offset = 0, string_array_length = 0;
        if (string_array_target) {
            int index_error = parse_string_array_reference(&argument, index,
                                                          &string_array_offset,
                                                          &string_array_length);
            if (index_error != BASIC_OK) return index_error;
        }
        int array_target = 0;
        unsigned int array_index = 0;
        if (!string_type && *argument == '(') {
            int index_error = parse_numeric_array_index(&argument, index, &array_index);
            if (index_error != BASIC_OK) return index_error;
            array_target = 1;
        }
        char item[BASIC_STRING_LENGTH];
        int error = read_data_item(item, sizeof(item));
        if (error != BASIC_OK) return error;
        if (string_type) {
            char value[sizeof(string_variables[index])];
            error = evaluate_string(item, value, sizeof(value));
            if (error != BASIC_OK) return error;
            if (string_array_target) {
                assign_fixed_string(&string_arrays[index][string_array_offset],
                                    string_array_length, value);
            } else {
                unsigned int i = 0;
                while (value[i]) {
                    string_variables[index][i] = value[i];
                    ++i;
                }
                string_variables[index][i] = '\0';
                string_variable_set[index] = 1;
            }
        } else {
            long long value;
            error = evaluate_expression(item, &value);
            if (error != BASIC_OK) return error;
            if (array_target) numeric_arrays[index][array_index] = value;
            else {
                variables[index] = value;
                variable_set[index] = 1;
            }
        }
        while (*argument == ' ') ++argument;
        if (*argument == '\0') return BASIC_OK;
        if (*argument++ != ',') return BASIC_SYNTAX_ERROR;
        while (*argument == ' ') ++argument;
    }
}

static int execute_restore(const char *argument) {
    while (*argument == ' ') ++argument;
    if (*argument == '\0') {
        restore_data(0);
        return BASIC_OK;
    }
    long long value;
    int error = evaluate_expression(argument, &value);
    if (error != BASIC_OK) return error;
    value = fixed_round(value);
    if (value < 0 || value > 9999) return BASIC_ILLEGAL_ARGUMENT;
    restore_data((unsigned int)value);
    return BASIC_OK;
}

static int execute_pause(const char *argument) {
    long long frames;
    int error = evaluate_expression(argument, &frames);
    if (error != BASIC_OK) return error;
    frames = fixed_round(frames);
    if (frames < 0 || frames > 65535) return BASIC_ILLEGAL_ARGUMENT;

    if (frames == 0) {
        for (;;) {
            if (zx_check_break()) return BASIC_BREAK;
            if (zx_get_key() != 0) break;
            __asm__ __volatile__("pause");
        }
        return BASIC_OK;
    }

    /* Spectrum PAUSE waits from the next frame interrupt.  Align to the next
       50 Hz frame boundary before counting frames. */
    unsigned long tick = zx_ticks();
    for (;;) {
        if (zx_check_break()) return BASIC_BREAK;
        if (zx_get_key() != 0) return BASIC_OK;
        if (zx_ticks() != tick) break;
        __asm__ __volatile__("pause");
    }
    for (;;) {
        if (zx_check_break()) return BASIC_BREAK;
        if (zx_get_key() != 0) return BASIC_OK;
        if ((zx_ticks() & 1u) == 0) break;
        __asm__ __volatile__("pause");
    }

    unsigned long start = zx_ticks() / 2;
    for (;;) {
        if (zx_check_break()) return BASIC_BREAK;
        if (zx_ticks() / 2 - start >= (unsigned long)frames) break;
        if (zx_get_key() != 0) break;
        __asm__ __volatile__("pause");
    }
    return BASIC_OK;
}

static int execute_beep(const char *argument) {
    long long duration, pitch;
    int error = parse_expression_prefix(&argument, &duration);
    if (error != BASIC_OK) return error;
    while (*argument == ' ') ++argument;
    if (*argument++ != ',') return BASIC_SYNTAX_ERROR;
    error = evaluate_expression(argument, &pitch);
    if (error != BASIC_OK) return error;
    pitch = fixed_round(pitch);
    if (duration < 0 || pitch < -60 || pitch > 69) return BASIC_ILLEGAL_ARGUMENT;
    if (duration > 600ll * BASIC_FIXED_ONE) return BASIC_ILLEGAL_ARGUMENT;
    unsigned long long microseconds =
        ((unsigned long long)duration * 1000000u + BASIC_FIXED_ONE / 2) /
        BASIC_FIXED_ONE;
    if (microseconds == 0) microseconds = 1;
    if (microseconds > 600000000u) return BASIC_ILLEGAL_ARGUMENT;
    unsigned int frequency = 131;
    while (pitch > 0) {
        frequency = (frequency * 69433u + 32768u) / 65536u;
        --pitch;
    }
    while (pitch < 0) {
        frequency = (frequency * 65536u + 34716u) / 69433u;
        ++pitch;
    }
    return zx_beep_us(frequency, (unsigned int)microseconds) < 0
        ? BASIC_ILLEGAL_ARGUMENT : BASIC_OK;
}

static int execute_poke(const char *argument) {
    long long address, value;
    int error = parse_pair(argument, &address, &value);
    if (error != BASIC_OK) return error;
    if (address < 0 || address > 65535 || value < 0 || value > 255)
        return BASIC_ILLEGAL_ARGUMENT;
    if (address < 16384) return BASIC_OK; /* ROM is read-only. */
    if (address < 22528) {
        if (zx_gfx_write_byte((unsigned int)address, (unsigned int)value) < 0)
            return BASIC_GRAPHICS_RANGE;
        return BASIC_OK;
    }
    if (address >= 22528 && address < 22528 + BASIC_SCREEN_ROWS * BASIC_SCREEN_COLUMNS) {
        if (zx_gfx_write_attribute((unsigned int)address, (unsigned int)value) < 0)
            return BASIC_GRAPHICS_RANGE;
        unsigned int cell = (unsigned int)(address - 22528);
        basic_attributes[cell / BASIC_SCREEN_COLUMNS][cell % BASIC_SCREEN_COLUMNS] =
            (unsigned char)value;
        return BASIC_OK;
    }
    if (address == 23693) {
        graphics_default_attribute = (unsigned char)value;
        graphics_ink = (int)value & 7;
        graphics_paper = ((int)value >> 3) & 7;
        graphics_bright = ((int)value >> 6) & 1;
        graphics_flash = ((int)value >> 7) & 1;
        if (set_graphics_colors() != BASIC_OK ||
            set_graphics_style() != BASIC_OK) return BASIC_GRAPHICS_RANGE;
        return BASIC_OK;
    }
    if (address < BASIC_UDG_BASE) {
        basic_ram[address] = (unsigned char)value;
        return BASIC_OK;
    }
    unsigned int offset = (unsigned int)address - BASIC_UDG_BASE;
    basic_udg[offset] = (unsigned char)value;
    unsigned int glyph = offset / 8;
    if (zx_gfx_set_udg(glyph, basic_udg + glyph * 8) < 0)
        return BASIC_GRAPHICS_RANGE;
    return BASIC_OK;
}

static int execute_def_fn(const char *argument) {
    if (!consume_word(&argument, "FN")) return BASIC_SYNTAX_ERROR;
    if (*argument < 'A' || *argument > 'Z') return BASIC_SYNTAX_ERROR;
    unsigned int function = (unsigned int)(*argument++ - 'A');
    while (*argument == ' ') ++argument;
    if (*argument++ != '(') return BASIC_SYNTAX_ERROR;

    unsigned char parameters[BASIC_FUNCTION_ARGUMENTS];
    unsigned int count = 0;
    while (*argument == ' ') ++argument;
    if (*argument != ')') {
        for (;;) {
            if (count == BASIC_FUNCTION_ARGUMENTS || *argument < 'A' || *argument > 'Z')
                return BASIC_SYNTAX_ERROR;
            unsigned int variable = (unsigned int)(*argument++ - 'A');
            for (unsigned int i = 0; i < count; ++i)
                if (parameters[i] == variable) return BASIC_SYNTAX_ERROR;
            parameters[count++] = (unsigned char)variable;
            while (*argument == ' ') ++argument;
            if (*argument != ',') break;
            ++argument;
            while (*argument == ' ') ++argument;
        }
    }
    if (*argument++ != ')') return BASIC_SYNTAX_ERROR;
    while (*argument == ' ') ++argument;
    if (*argument++ != '=') return BASIC_SYNTAX_ERROR;
    while (*argument == ' ') ++argument;
    unsigned int length = string_length(argument);
    if (length == 0 || length >= BASIC_LINE_TEXT) return BASIC_SYNTAX_ERROR;

    for (unsigned int i = 0; i < length; ++i)
        basic_function_expressions[function][i] = argument[i];
    basic_function_expressions[function][length] = '\0';
    for (unsigned int i = 0; i < count; ++i)
        basic_function_parameters[function][i] = parameters[i];
    basic_function_argument_counts[function] = (unsigned char)count;
    basic_function_set |= 1u << function;
    return BASIC_OK;
}

static int execute_array_file(const char *argument, int save);
static int execute_erase(const char *argument);
static int execute_cat(void);
static int execute_move(const char *argument);

static int execute_statement(const char *text, int *jump, unsigned int *target) {
    *jump = 0;
    if (text[0] == 'R' && text[1] == 'E' && text[2] == 'M' &&
        (text[3] == '\0' || text[3] == ' ')) return BASIC_OK;
    int graphics_matched;
    int graphics_error = execute_graphics_statement(text, &graphics_matched);
    if (graphics_matched) return graphics_error;
    const char *argument = command_argument(text, "DEF");
    if (argument != 0) return execute_def_fn(argument);
    argument = command_argument(text, "LET");
    if (argument != 0) return execute_let(argument);
    argument = command_argument(text, "DIM");
    if (argument != 0) return execute_dim(argument);
    argument = command_argument(text, "PRINT");
    if (argument != 0) return execute_print(argument);
    argument = command_argument(text, "LPRINT");
    if (argument != 0) return execute_print(argument);
    argument = command_argument(text, "INPUT");
    if (argument != 0) return execute_input(argument);
    argument = command_argument(text, "READ");
    if (argument != 0) return execute_read(argument);
    argument = command_argument(text, "RESTORE");
    if (argument != 0) return execute_restore(argument);
    argument = command_argument(text, "PAUSE");
    if (argument != 0) return execute_pause(argument);
    argument = command_argument(text, "BEEP");
    if (argument != 0) return execute_beep(argument);
    argument = command_argument(text, "POKE");
    if (argument != 0) return execute_poke(argument);
    argument = command_argument(text, "LOAD");
    if (argument != 0) return execute_array_file(argument, 0);
    argument = command_argument(text, "SAVE");
    if (argument != 0) return execute_array_file(argument, 1);
    argument = command_argument(text, "VERIFY");
    if (argument != 0) return execute_array_file(argument, 2);
    argument = command_argument(text, "ERASE");
    if (argument != 0) return execute_erase(argument);
    argument = command_argument(text, "CAT");
    if (argument != 0 && *argument == '\0') return execute_cat();
    argument = command_argument(text, "MOVE");
    if (argument != 0) return execute_move(argument);
    argument = command_argument(text, "RANDOMIZE");
    if (argument != 0) {
        long long seed = 0;
        if (*argument != '\0') {
            int error = evaluate_expression(argument, &seed);
            if (error != BASIC_OK) return error;
            seed = fixed_round(seed);
            if (seed < 0 || seed > 65535) return BASIC_ILLEGAL_ARGUMENT;
        }
        if (seed == 0) {
            basic_random_seed(zx_ticks());
        } else basic_random_seed((unsigned long long)seed);
        return BASIC_OK;
    }
    argument = command_argument(text, "ON");
    if (argument != 0) return parse_on_branch(argument, jump, target);
    if (command_argument(text, "DATA") != 0) return BASIC_OK;
    if (equal_text(text, "COPY")) return BASIC_OK;
    argument = command_argument(text, "GOTO");
    if (argument == 0) {
        const char *go = command_argument(text, "GO");
        if (go != 0 && consume_word(&go, "TO")) argument = go;
    }
    if (argument != 0) {
        int error = parse_line_target(argument, target);
        if (error == BASIC_OK) *jump = 1;
        return error;
    }
    argument = command_argument(text, "IF");
    if (argument != 0) {
        int taken = 0;
        int error = execute_if(argument, &taken, target);
        if (error == BASIC_OK) *jump = !taken ? 2 : (*target != 0 ? 1 : 0);
        return error;
    }
    return BASIC_SYNTAX_ERROR;
}

static const char *error_message(int error) {
    if (error == BASIC_UNDEFINED_VARIABLE) return "?UNDEFINED VARIABLE";
    if (error == BASIC_DIVISION_BY_ZERO) return "?DIVISION BY ZERO";
    if (error == BASIC_INTEGER_OVERFLOW) return "?INTEGER OVERFLOW";
    if (error == BASIC_NO_SUCH_LINE) return "?NO SUCH LINE";
    if (error == BASIC_STEP_LIMIT_EXCEEDED) return "?STEP LIMIT EXCEEDED";
    if (error == BASIC_INVALID_NUMBER) return "?INVALID NUMBER";
    if (error == BASIC_FOR_WITHOUT_NEXT) return "?FOR WITHOUT NEXT";
    if (error == BASIC_NEXT_WITHOUT_FOR) return "?NEXT WITHOUT FOR";
    if (error == BASIC_LOOP_MISMATCH) return "?NEXT VARIABLE MISMATCH";
    if (error == BASIC_LOOP_DEPTH_EXCEEDED) return "?LOOP DEPTH EXCEEDED";
    if (error == BASIC_FILE_ERROR) return "?FILE ERROR";
    if (error == BASIC_PROGRAM_FULL) return "?PROGRAM FULL";
    if (error == BASIC_RETURN_WITHOUT_GOSUB) return "?RETURN WITHOUT GOSUB";
    if (error == BASIC_GOSUB_STACK_FULL) return "?GOSUB STACK FULL";
    if (error == BASIC_GRAPHICS_RANGE) return "?GRAPHICS RANGE/DEVICE ERROR";
    if (error == BASIC_OUT_OF_DATA) return "?OUT OF DATA";
    if (error == BASIC_SUBSCRIPT_ERROR) return "?SUBSCRIPT OUT OF RANGE";
    if (error == BASIC_ILLEGAL_ARGUMENT) return "?ILLEGAL FUNCTION ARGUMENT";
    if (error == BASIC_CANT_CONTINUE) return "?CAN'T CONTINUE";
    if (error == BASIC_FUNCTION_STACK_FULL) return "?FUNCTION RECURSION LIMIT";
    if (error == BASIC_UNDEFINED_FUNCTION) return "?UNDEFINED FUNCTION";
    if (error == BASIC_BAD_FILE_FORMAT) return "?BAD BASIC FILE FORMAT";
    if (error == BASIC_INVALID_FILENAME) return "?INVALID BASIC FILE NAME";
    if (error == BASIC_TAPE_NAME_NOT_FOUND) return "?TAPE PROGRAM NAME NOT FOUND";
    if (error == BASIC_BREAK) return "?BREAK - CONTINUE IN LINE";
    return "?SYNTAX ERROR";
}

static void report_error(int error, int line_number) {
    const char *message = error_message(error);
    if (line_number < 0) {
        zx_write(message, (zx_size_t)string_length(message));
        return;
    }
    char output[64];
    unsigned int length = 0;
    while (message[length]) {
        output[length] = message[length];
        ++length;
    }
    const char *suffix = error == BASIC_BREAK ? " " : " IN LINE ";
    for (unsigned int i = 0; suffix[i]; ++i) output[length++] = suffix[i];
    unsigned int number = (unsigned int)line_number;
    char digits[10];
    unsigned int count = 0;
    do {
        digits[count++] = (char)('0' + number % 10);
        number /= 10;
    } while (number && count < sizeof(digits));
    while (count) output[length++] = digits[--count];
    zx_write(output, length);
}

static void report_stop(unsigned int line_number) {
    static const char message[] = "STOP - TYPE CONTINUE TO RESUME IN LINE ";
    char output[64];
    unsigned int length = 0;
    for (unsigned int i = 0; i < sizeof(message) - 1; ++i) output[length++] = message[i];
    append_number(output, &length, line_number);
    zx_write(output, length);
}

static void append_number(char *output, unsigned int *length, unsigned int value) {
    char digits[10];
    unsigned int count = 0;
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value && count < sizeof(digits));
    while (count) output[(*length)++] = digits[--count];
}

static int parse_numbered_line(const char *input, unsigned int *number,
                               const char **body) {
    while (*input == ' ') ++input;
    if (input[0] < '0' || input[0] > '9') return 0;
    unsigned int value = 0;
    unsigned int i = 0;
    while (input[i] >= '0' && input[i] <= '9') {
        unsigned int digit = (unsigned int)(input[i] - '0');
        if (value > (9999 - digit) / 10) return -1;
        value = value * 10 + digit;
        ++i;
    }
    if (value == 0 || (input[i] != '\0' && input[i] != ' ')) return -1;
    while (input[i] == ' ') ++i;
    *number = value;
    *body = input + i;
    return 1;
}

static int parse_basic_filename(const char *argument, char path[64]) {
    while (*argument == ' ') ++argument;
    int quoted = *argument == '"';
    if (quoted) {
        ++argument;
        /* Be forgiving of a blank immediately inside LOAD/SAVE quotes. */
        while (*argument == ' ') ++argument;
    }
    unsigned int length = 0;
    while (*argument && (quoted ? *argument != '"' : *argument != ' ')) {
        if (length + 1 >= 64 || *argument < '!' || *argument > '~') return 0;
        path[length++] = *argument++;
    }
    if (length == 0) return 0;
    if (quoted) {
        if (*argument++ != '"') return 0;
        while (*argument == ' ') ++argument;
    }
    if (*argument != '\0') return 0;
    path[length] = '\0';
    return 1;
}

static int parse_basic_load_spec(const char *argument, char path[64],
                                 char tape_name[11]) {
    while (*argument == ' ') ++argument;
    tape_name[0] = '\0';
    if (*argument != '"') return parse_basic_filename(argument, path);
    ++argument;
    unsigned int path_length = 0;
    while (*argument && *argument != '"') {
        if (path_length + 1 >= 64 || *argument < '!' || *argument > '~') return 0;
        path[path_length++] = *argument++;
    }
    if (path_length == 0 || *argument++ != '"') return 0;
    path[path_length] = '\0';
    while (*argument == ' ') ++argument;
    if (*argument == '\0') return 1;
    if (*argument++ != ';') return 0;
    while (*argument == ' ') ++argument;
    if (*argument++ != '"') return 0;
    unsigned int name_length = 0;
    while (*argument && *argument != '"') {
        if (name_length == 10 || *argument < ' ' || *argument > '~') return 0;
        char ch = *argument++;
        tape_name[name_length++] = ch >= 'a' && ch <= 'z'
            ? (char)(ch - 'a' + 'A') : ch;
    }
    if (*argument++ != '"' || name_length == 0) return 0;
    while (*argument == ' ') ++argument;
    if (*argument != '\0') return 0;
    while (name_length && tape_name[name_length - 1] == ' ')
        --name_length;
    tape_name[name_length] = '\0';
    return 1;
}

static int tap_header_name_matches(const unsigned char *header,
                                   const char *selected_name) {
    unsigned int length = string_length(selected_name);
    unsigned int header_length = 10;
    while (header_length && header[2 + header_length - 1] == ' ')
        --header_length;
    if (length != header_length) return 0;
    for (unsigned int i = 0; i < length; ++i) {
        unsigned char ch = header[2 + i];
        if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 'a' + 'A');
        if (ch != (unsigned char)selected_name[i]) return 0;
    }
    return 1;
}

static const char *spectrum_token(unsigned char token) {
    static const char *const tokens[91] = {
        [0x00] = "RND", [0x01] = "INKEY$", [0x02] = "PI",
        [0x03] = "FN", [0x04] = "POINT", [0x05] = "SCREEN$",
        [0x06] = "ATTR", [0x07] = "AT", [0x08] = "TAB",
        [0x09] = "VAL$", [0x0a] = "CODE", [0x0b] = "VAL",
        [0x0c] = "LEN", [0x0d] = "SIN", [0x0e] = "COS",
        [0x0f] = "TAN", [0x10] = "ASN", [0x11] = "ACS",
        [0x12] = "ATN", [0x13] = "LN", [0x14] = "EXP",
        [0x15] = "INT", [0x16] = "SQR", [0x17] = "SGN",
        [0x18] = "ABS", [0x19] = "PEEK", [0x1a] = "IN",
        [0x1b] = "USR", [0x1c] = "STR$", [0x1d] = "CHR$",
        [0x1e] = "NOT", [0x1f] = "BIN", [0x20] = "OR",
        [0x21] = "AND", [0x22] = "<=", [0x23] = ">=",
        [0x24] = "<>", [0x25] = "LINE", [0x26] = "THEN",
        [0x27] = "TO", [0x28] = "STEP", [0x29] = "DEF FN",
        [0x2a] = "CAT", [0x2b] = "FORMAT", [0x2c] = "MOVE",
        [0x2d] = "ERASE", [0x2e] = "OPEN #", [0x2f] = "CLOSE #",
        [0x30] = "MERGE", [0x31] = "VERIFY", [0x32] = "BEEP",
        [0x33] = "CIRCLE", [0x34] = "INK", [0x35] = "PAPER",
        [0x36] = "FLASH", [0x37] = "BRIGHT", [0x38] = "INVERSE",
        [0x39] = "OVER", [0x3a] = "OUT", [0x3b] = "LPRINT",
        [0x3c] = "LLIST", [0x3d] = "STOP", [0x3e] = "READ",
        [0x3f] = "DATA", [0x40] = "RESTORE", [0x41] = "NEW",
        [0x42] = "BORDER", [0x43] = "CONTINUE", [0x44] = "DIM",
        [0x45] = "REM", [0x46] = "FOR", [0x47] = "GO TO",
        [0x48] = "GO SUB", [0x49] = "INPUT", [0x4a] = "LOAD",
        [0x4b] = "LIST", [0x4c] = "LET", [0x4d] = "PAUSE",
        [0x4e] = "NEXT", [0x4f] = "POKE", [0x50] = "PRINT",
        [0x51] = "PLOT", [0x52] = "RUN", [0x53] = "SAVE",
        [0x54] = "RANDOMIZE", [0x55] = "IF", [0x56] = "CLS",
        [0x57] = "DRAW", [0x58] = "CLEAR", [0x59] = "RETURN",
        [0x5a] = "COPY"
    };
    return token >= 0xa5 ? tokens[token - 0xa5] : 0;
}

static int decode_spectrum_line(const unsigned char *source, unsigned int source_length,
                                char destination[BASIC_LINE_TEXT]) {
    unsigned int output = 0;
    int quoted = 0, remark = 0, data_literal = 0;
    for (unsigned int i = 0; i < source_length; ++i) {
        unsigned char ch = source[i];
        if (ch == 0x0d) return i + 1 == source_length ? (int)output : -1;
        /* Spectrum stores UDG A-U as 0x90-0xa4. The ZX Fusion text
         * renderer addresses the same glyphs as 0x80-0x94. */
        if (ch >= 0x90 && ch <= 0xa4) ch = (unsigned char)(ch - 0x10);
        /* Reserve the following 16 renderer codes for Spectrum's 2x2
         * block-graphics characters; these do not overlap ZX Fusion UDGs. */
        else if (ch >= 0x80 && ch <= 0x8f) ch = (unsigned char)(0x95 + ch - 0x80);
        if (!quoted && !remark && ch == 0x0e) {
            if (source_length - i < 6) return -1;
            i += 5; /* The preceding decimal spelling is executable text. */
            continue;
        }
        /* Some Spectrum tape writers preserve the one-byte colour control
         * codes (INK through OVER) in the tokenized line stream. They are
         * display attributes, not BASIC syntax; tolerate them outside
         * literals so a valid program can still be loaded. */
        if (!quoted && !remark && !data_literal && ch >= 0x10 && ch <= 0x17 &&
            i + 1 < source_length && source[i + 1] <= 7) {
            ++i;
            continue;
        }
        if (data_literal && ch == ':') data_literal = 0;
        /* Spectrum tokenized DATA can contain BIN as a real numeric prefix
         * (e.g. DATA "a",BIN000000011). Preserve it as executable numeric
         * syntax so READ can parse the following binary literal. */
        if (data_literal && ch == 0xc4) {
            static const char binary_prefix[] = "BIN ";
            if (output + sizeof(binary_prefix) >= BASIC_LINE_TEXT) return -1;
            for (unsigned int j = 0; j < sizeof(binary_prefix) - 1; ++j)
                destination[output++] = binary_prefix[j];
            continue;
        }
        const char *token = (!quoted && !remark && !data_literal)
            ? spectrum_token(ch) : 0;
        if (token) {
            unsigned int length = string_length(token);
            /* Spectrum tokenized lines do not require a space before THEN;
             * e.g. IF INKEY$=""THEN GO TO 100. Keep a lexical boundary in
             * the decoded text so the statement parser can find that token. */
            unsigned char previous = output ? (unsigned char)destination[output - 1] : 0;
            unsigned int separator = output != 0 && previous != ' ' &&
                (ch == 0xcb ||
                 (((previous >= 'A' && previous <= 'Z') ||
                   (previous >= '0' && previous <= '9') || previous == '$') &&
                  token[0] >= 'A' && token[0] <= 'Z'));
            if (output + separator + length + 1 >= BASIC_LINE_TEXT) return -1;
            if (separator) destination[output++] = ' ';
            for (unsigned int j = 0; j < length; ++j)
                destination[output++] = token[j];
            destination[output++] = ' ';
            if (ch == 0xea) remark = 1;
            if (ch == 0xe4) data_literal = 1;
            while (i + 1 < source_length && source[i + 1] == ' ') ++i;
            continue;
        }
        if (ch == 0 || output + 1 >= BASIC_LINE_TEXT) return -1;
        /* Spectrum BASIC is case-insensitive, while tokenized listings may
         * contain lowercase ASCII identifiers (for example LET j=...).
         * Normalize program text like interactive command input, preserving
         * quoted text, DATA payloads, and REM comments exactly. */
        if (!quoted && !remark && !data_literal && ch >= 'a' && ch <= 'z')
            ch = (unsigned char)(ch - 'a' + 'A');
        destination[output++] = (char)ch;
        if (ch == '"') quoted = !quoted;
    }
    return -1; /* A tokenized line must include Spectrum's ENTER byte. */
}

static int stage_program_line(unsigned int number, const char *body,
                              unsigned int *staged_count) {
    unsigned int position = 0;
    while (position < *staged_count && load_staging[position].number < number)
        ++position;
    int exists = position < *staged_count && load_staging[position].number == number;
    if (!exists) {
        if (*staged_count == BASIC_MAX_LINES) return BASIC_PROGRAM_FULL;
        for (unsigned int i = *staged_count; i > position; --i)
            load_staging[i] = load_staging[i - 1];
        ++*staged_count;
    }
    load_staging[position].number = number;
    unsigned int body_length = string_length(body);
    if (body_length == 0 || body_length >= BASIC_LINE_TEXT)
        return BASIC_BAD_FILE_FORMAT;
    for (unsigned int i = 0; i <= body_length; ++i)
        load_staging[position].text[i] = body[i];
    return BASIC_OK;
}

static int load_tokenized_program(const unsigned char *data, unsigned int size,
                                 unsigned int *staged_count) {
    unsigned int offset = 0;
    while (offset < size) {
        if (size - offset == 1 && data[offset] == 0x80 && *staged_count != 0)
            return BASIC_OK; /* Spectrum's end-of-program marker in TAP blocks. */
        if (size - offset >= 2 && data[offset] == 0 && data[offset + 1] == 0) {
            /* A saved line numbered 0 starts with the same two bytes as the
             * optional zero-filled end marker. Inspect the entire tail
             * before treating it as padding. */
            unsigned int end = offset + 2;
            while (end < size && data[end] == 0) ++end;
            if (end == size)
                return *staged_count != 0 ? BASIC_OK : BASIC_BAD_FILE_FORMAT;
        }
        if (size - offset < 4) return BASIC_BAD_FILE_FORMAT;
        unsigned int number = ((unsigned int)data[offset] << 8) | data[offset + 1];
        unsigned int length = data[offset + 2] | ((unsigned int)data[offset + 3] << 8);
        offset += 4;
        if (number > 9999 || length == 0 || length > size - offset)
            return BASIC_BAD_FILE_FORMAT;
        char decoded[BASIC_LINE_TEXT];
        int decoded_length = decode_spectrum_line(data + offset, length, decoded);
        if (decoded_length <= 0) return BASIC_BAD_FILE_FORMAT;
        decoded[decoded_length] = '\0';
        int error = stage_program_line(number, decoded, staged_count);
        if (error != BASIC_OK) return error;
        offset += length;
    }
    return *staged_count != 0 ? BASIC_OK : BASIC_BAD_FILE_FORMAT;
}

static unsigned short read_le_word(const unsigned char *data) {
    return (unsigned short)(data[0] | ((unsigned int)data[1] << 8));
}

static int spectrum_tap_checksum_valid(const unsigned char *block,
                                       unsigned int block_length) {
    unsigned char checksum = 0;
    for (unsigned int i = 0; i < block_length; ++i) checksum ^= block[i];
    return checksum == 0;
}

static int load_tap_program(unsigned int size, unsigned int *staged_count,
                            const char *selected_name) {
    unsigned int offset = 0;
    unsigned int data_length = 0, program_length = 0;
    int pending_program_header = 0, pending_program_selected = 0;
    while (offset < size) {
        if (size - offset < 2) return BASIC_BAD_FILE_FORMAT;
        unsigned int block_length = read_le_word(
            (const unsigned char *)basic_file_buffer + offset);
        offset += 2;
        if (block_length < 2 || block_length > size - offset)
            return BASIC_BAD_FILE_FORMAT;
        const unsigned char *block = (const unsigned char *)basic_file_buffer + offset;
        if (block[0] == 0 && block_length == 19 &&
            spectrum_tap_checksum_valid(block, block_length) && block[1] == 0) {
            data_length = read_le_word(block + 12);
            program_length = read_le_word(block + 16);
            pending_program_header = program_length != 0 &&
                                     program_length <= data_length;
            pending_program_selected = pending_program_header &&
                (!selected_name[0] || tap_header_name_matches(block, selected_name));
        } else if (block[0] == 0xff && pending_program_header &&
                   pending_program_selected) {
            pending_program_header = 0;
            if (!spectrum_tap_checksum_valid(block, block_length) ||
                block_length - 2 != data_length || program_length > data_length)
                return BASIC_BAD_FILE_FORMAT;
            return load_tokenized_program(block + 1, program_length, staged_count);
        } else {
            pending_program_header = 0;
            pending_program_selected = 0;
        }
        offset += block_length;
    }
    return selected_name[0] ? BASIC_TAPE_NAME_NOT_FOUND : BASIC_BAD_FILE_FORMAT;
}

static int load_program(const char *argument) {
    char path[64];
    char tape_name[11];
    if (!parse_basic_load_spec(argument, path, tape_name)) return BASIC_INVALID_FILENAME;
    int size = zx_read_file(path, basic_file_buffer, sizeof(basic_file_buffer));
    if (size < 0) return BASIC_FILE_ERROR;

    unsigned int staged_count = 0;
    unsigned int offset = 0;
    int has_utf8_bom = size >= 3 && (unsigned char)basic_file_buffer[0] == 0xef &&
                       (unsigned char)basic_file_buffer[1] == 0xbb &&
                       (unsigned char)basic_file_buffer[2] == 0xbf;
    unsigned int first_content = has_utf8_bom ? 3u : 0u;
    while (first_content < (unsigned int)size &&
           (basic_file_buffer[first_content] == ' ' ||
            basic_file_buffer[first_content] == '\t' ||
            basic_file_buffer[first_content] == '\r' ||
            basic_file_buffer[first_content] == '\n'))
        ++first_content;
    const unsigned char *file_bytes = (const unsigned char *)basic_file_buffer;
    int looks_like_tap = size >= 21 && read_le_word(file_bytes) == 19 &&
                         file_bytes[2] == 0 && file_bytes[3] == 0;
    if (looks_like_tap) {
        int error = load_tap_program((unsigned int)size, &staged_count, tape_name);
        if (error != BASIC_OK) return error;
        goto loaded_program;
    }
    if (first_content < (unsigned int)size &&
        (unsigned char)basic_file_buffer[first_content] < '0') {
        int error = load_tokenized_program(file_bytes, (unsigned int)size,
                                           &staged_count);
        if (error != BASIC_OK) return error;
        goto loaded_program;
    }
    /* Accept UTF-8 text files exported by common editors (with or without BOM). */
    if (size >= 3 && (unsigned char)basic_file_buffer[0] == 0xef &&
        (unsigned char)basic_file_buffer[1] == 0xbb &&
        (unsigned char)basic_file_buffer[2] == 0xbf)
        offset = 3;
    while (offset < (unsigned int)size && basic_file_buffer[offset] != '\0') {
        char line[BASIC_LINE_TEXT];
        unsigned int length = 0;
        while (offset < (unsigned int)size && basic_file_buffer[offset] != '\n' &&
               basic_file_buffer[offset] != '\r' && basic_file_buffer[offset] != '\0') {
            char ch = basic_file_buffer[offset++];
            if (length + 1 >= sizeof(line)) return BASIC_BAD_FILE_FORMAT;
            line[length++] = ch;
        }
        if (offset < (unsigned int)size && basic_file_buffer[offset] == '\r') ++offset;
        if (offset < (unsigned int)size && basic_file_buffer[offset] == '\n') ++offset;
        line[length] = '\0';
        if (length == 0) continue;
        uppercase(line);
        unsigned int number;
        const char *body;
        if (parse_numbered_line(line, &number, &body) != 1 || *body == '\0')
            return BASIC_BAD_FILE_FORMAT;
        int error = stage_program_line(number, body, &staged_count);
        if (error != BASIC_OK) return error;
    }
    if (staged_count == 0) return BASIC_BAD_FILE_FORMAT;
loaded_program:
    program_count = staged_count;
    for (unsigned int i = 0; i < staged_count; ++i) program[i] = load_staging[i];
    continuation_valid = 0;
    for (unsigned int i = 0; i < BASIC_VARIABLES; ++i) {
        variable_set[i] = string_variable_set[i] = 0;
        string_array_set[i] = numeric_array_set[i] = 0;
    }
    basic_function_set = 0;
    basic_function_depth = 0;
    return BASIC_OK;
}

static int save_program(const char *argument) {
    char path[64];
    if (!parse_basic_filename(argument, path) || program_count == 0)
        return BASIC_INVALID_FILENAME;
    for (unsigned int i = 0; i < sizeof(basic_file_buffer); ++i) basic_file_buffer[i] = '\0';
    unsigned int offset = 0;
    for (unsigned int line = 0; line < program_count; ++line) {
        char digits[10];
        unsigned int digits_length = 0;
        append_number(digits, &digits_length, program[line].number);
        unsigned int body_length = string_length(program[line].text);
        if (offset + digits_length + body_length + 2 > sizeof(basic_file_buffer))
            return BASIC_FILE_ERROR;
        for (unsigned int i = 0; i < digits_length; ++i) basic_file_buffer[offset++] = digits[i];
        basic_file_buffer[offset++] = ' ';
        for (unsigned int i = 0; i < body_length; ++i)
            basic_file_buffer[offset++] = program[line].text[i];
        basic_file_buffer[offset++] = '\n';
    }
    return zx_replace_file(path, basic_file_buffer, offset) < 0
        ? BASIC_FILE_ERROR : BASIC_OK;
}

static int parse_array_file_target(const char *argument, char path[64],
                                   unsigned int *variable) {
    while (*argument == ' ') ++argument;
    int quoted = *argument == '"';
    if (quoted) ++argument;
    char name[48];
    unsigned int length = 0;
    while (*argument && (quoted ? *argument != '"' : *argument != ' ')) {
        if (length + 1 >= sizeof(name) || *argument < '!' || *argument > '~')
            return BASIC_INVALID_FILENAME;
        name[length++] = *argument++;
    }
    if (length == 0 || (quoted && *argument++ != '"')) return BASIC_INVALID_FILENAME;
    name[length] = '\0';
    /* Keep the Spectrum example's long tape label portable on FAT16 8.3. */
    if (length == 10 && name[0] == 'G' && name[1] == 'O' && name[2] == 'L' &&
        name[3] == 'F' && name[4] == 'C' && name[5] == 'O' && name[6] == 'U' &&
        name[7] == 'R' && name[8] == 'S' && name[9] == 'E') {
        name[0] = 'G'; name[1] = 'O'; name[2] = 'L'; name[3] = 'F';
        name[4] = 'C'; name[5] = 'R'; name[6] = 'S'; name[7] = '\0';
        length = 7;
    }
    while (*argument == ' ') ++argument;
    if (argument[0] != 'D' || argument[1] != 'A' || argument[2] != 'T' ||
        argument[3] != 'A' || (argument[4] != ' ' && argument[4] != '\0'))
        return BASIC_SYNTAX_ERROR;
    argument += 4;
    while (*argument == ' ') ++argument;
    const char *cursor = argument;
    int parsed = variable_index(&cursor);
    if (parsed < 0 || *cursor++ != '(' || *cursor++ != ')') return BASIC_SYNTAX_ERROR;
    while (*cursor == ' ') ++cursor;
    if (*cursor != '\0') return BASIC_SYNTAX_ERROR;
    *variable = (unsigned int)parsed;

    /* BASIC DATA arrays live in the user's writable /HOME directory. */
    unsigned int out = 0;
    if (name[0] == '/') {
        for (unsigned int i = 0; name[i]; ++i) {
            if (out + 1 >= 64) return BASIC_INVALID_FILENAME;
            path[out++] = name[i];
        }
    } else {
        static const char prefix[] = "/HOME/";
        for (unsigned int i = 0; i < sizeof(prefix) - 1; ++i) path[out++] = prefix[i];
        for (unsigned int i = 0; name[i]; ++i) {
            if (out + 1 >= 64) return BASIC_INVALID_FILENAME;
            path[out++] = name[i];
        }
    }
    int has_dat_extension = out >= 4 && path[out - 4] == '.' &&
        path[out - 3] == 'D' && path[out - 2] == 'A' && path[out - 1] == 'T';
    if (!has_dat_extension) {
        if (out + 4 >= 64) return BASIC_INVALID_FILENAME;
        path[out++] = '.'; path[out++] = 'D'; path[out++] = 'A'; path[out++] = 'T';
    }
    path[out] = '\0';
    return BASIC_OK;
}

static int execute_array_file(const char *argument, int save) {
    char path[64];
    unsigned int variable;
    int error = parse_array_file_target(argument, path, &variable);
    if (error != BASIC_OK) return error;
    if (!numeric_array_set[variable]) return BASIC_UNDEFINED_VARIABLE;
    unsigned int dimensions = numeric_array_counts[variable];
    if (dimensions == 0 || dimensions > BASIC_ARRAY_DIMENSIONS) return BASIC_SUBSCRIPT_ERROR;

    if (save == 1) {
        for (unsigned int i = 0; i < sizeof(array_file_buffer); ++i) array_file_buffer[i] = 0;
        array_file_buffer[0] = 'Z'; array_file_buffer[1] = 'X';
        array_file_buffer[2] = 'D'; array_file_buffer[3] = 'A';
        array_file_buffer[4] = 2;
        array_file_buffer[5] = (unsigned char)dimensions;
        unsigned int elements = 1;
        for (unsigned int d = 0; d < dimensions; ++d) {
            unsigned int extent = numeric_array_extents[variable][d];
            if (extent == 0 || elements > BASIC_ARRAY_ELEMENTS / extent)
                return BASIC_SUBSCRIPT_ERROR;
            elements *= extent;
            array_file_buffer[6 + d * 2] = (unsigned char)extent;
            array_file_buffer[7 + d * 2] = (unsigned char)(extent >> 8);
        }
        unsigned int offset = 16;
        for (unsigned int i = 0; i < elements; ++i) {
            unsigned long long value = (unsigned long long)numeric_arrays[variable][i];
            for (unsigned int byte = 0; byte < 8; ++byte)
                array_file_buffer[offset++] = (unsigned char)(value >> (byte * 8));
        }
        return zx_replace_file(path, (const char *)array_file_buffer, offset) < 0
            ? BASIC_FILE_ERROR : BASIC_OK;
    }

    int size = zx_read_file(path, (char *)array_file_buffer, sizeof(array_file_buffer));
    unsigned int version = size >= 5 ? array_file_buffer[4] : 0;
    if (size < 16 || array_file_buffer[0] != 'Z' || array_file_buffer[1] != 'X' ||
        array_file_buffer[2] != 'D' || array_file_buffer[3] != 'A' ||
        (version != 1 && version != 2) || array_file_buffer[5] != dimensions)
        return BASIC_FILE_ERROR;
    unsigned int elements = 1;
    unsigned int stored_extents[BASIC_ARRAY_DIMENSIONS];
    for (unsigned int d = 0; d < dimensions; ++d) {
        unsigned int extent = array_file_buffer[6 + d * 2] |
            ((unsigned int)array_file_buffer[7 + d * 2] << 8);
        stored_extents[d] = extent;
        unsigned int expected = numeric_array_extents[variable][d];
        if (version == 1) ++extent;
        if (extent != expected || stored_extents[d] == 0 ||
            elements > BASIC_ARRAY_ELEMENTS / stored_extents[d])
            return BASIC_FILE_ERROR;
        elements *= stored_extents[d];
    }
    if (16 + elements * 8 > (unsigned int)size) return BASIC_FILE_ERROR;
    unsigned int offset = 16;
    unsigned int current_elements = 1;
    for (unsigned int d = 0; d < dimensions; ++d)
        current_elements *= numeric_array_extents[variable][d];
    if (version == 1 && save != 2) {
        for (unsigned int i = 0; i < current_elements; ++i)
            numeric_arrays[variable][i] = 0;
    }
    for (unsigned int i = 0; i < elements; ++i) {
        unsigned long long value = 0;
        for (unsigned int byte = 0; byte < 8; ++byte)
            value |= (unsigned long long)array_file_buffer[offset++] << (byte * 8);
        unsigned int target = i;
        if (version == 1) {
            unsigned int source = i;
            unsigned int coordinates[BASIC_ARRAY_DIMENSIONS];
            for (unsigned int d = dimensions; d > 0; --d) {
                unsigned int dimension = d - 1;
                coordinates[dimension] = source % stored_extents[dimension] + 1;
                source /= stored_extents[dimension];
            }
            target = 0;
            for (unsigned int d = 0; d < dimensions; ++d)
                target = target * numeric_array_extents[variable][d] + coordinates[d];
        }
        if (save == 2) {
            if ((unsigned long long)numeric_arrays[variable][target] != value)
                return BASIC_FILE_ERROR;
        } else {
            numeric_arrays[variable][target] = (long long)value;
        }
    }
    return BASIC_OK;
}

static int execute_erase(const char *argument) {
    char path[64];
    int error = evaluate_string(argument, path, sizeof(path));
    if (error != BASIC_OK) return error;
    if (path[0] == '\0') return BASIC_INVALID_FILENAME;
    return zx_delete_path(path) < 0 ? BASIC_FILE_ERROR : BASIC_OK;
}

static int execute_cat(void) {
    char path[64];
    if (zx_getcwd(path, sizeof(path)) < 0) return BASIC_FILE_ERROR;
    static zx_dir_entry entries[ZX_SYS_DIR_MAX];
    int count = zx_list_directory(path, entries, ZX_SYS_DIR_MAX);
    if (count < 0) return BASIC_FILE_ERROR;
    if (count == 0) {
        static const char empty[] = "DIRECTORY EMPTY\n";
        (void)zx_write(empty, sizeof(empty) - 1);
        return BASIC_OK;
    }
    for (int entry = 0; entry < count; ++entry) {
        char line[32];
        unsigned int length = 0;
        unsigned int name_length = string_length(entries[entry].name);
        if (name_length > 13) name_length = 13;
        for (unsigned int i = 0; i < name_length; ++i)
            line[length++] = entries[entry].name[i];
        while (length < 14) line[length++] = ' ';
        if (entries[entry].is_directory) {
            line[length++] = 'D';
            line[length++] = 'I';
            line[length++] = 'R';
        } else {
            append_number(line, &length, entries[entry].size);
            line[length++] = ' ';
            line[length++] = 'B';
        }
        line[length++] = '\n';
        (void)zx_write(line, length);
    }
    return BASIC_OK;
}

static int execute_move(const char *argument) {
    char source[64], destination[64];
    const char *cursor = argument;
    int error = parse_string_prefix(&cursor, source, sizeof(source));
    if (error != BASIC_OK) return error;
    if (!consume_word(&cursor, "TO")) return BASIC_SYNTAX_ERROR;
    error = evaluate_string(cursor, destination, sizeof(destination));
    if (error != BASIC_OK) return error;
    if (source[0] == '\0' || destination[0] == '\0')
        return BASIC_INVALID_FILENAME;
    return zx_move_file(source, destination) < 0 ? BASIC_FILE_ERROR : BASIC_OK;
}

static int find_line(unsigned int number) {
    unsigned int i = 0;
    while (i < program_count && program[i].number < number) ++i;
    return (int)i;
}

static int starts_basic_statement(const char *text) {
    static const char *const commands[] = {
        "DEF", "LET", "DIM", "PRINT", "LPRINT", "INPUT", "READ",
        "RESTORE", "PAUSE", "BEEP", "POKE", "LOAD", "SAVE", "VERIFY",
        "ERASE", "CAT", "MOVE", "RANDOMIZE", "DATA", "GOTO", "GOSUB", "GO", "IF", "ON",
        "INK", "PAPER", "BRIGHT", "INVERSE", "BORDER", "OVER", "FLASH",
        "PLOT", "CIRCLE", "DRAW", "FOR", "NEXT"
    };
    for (unsigned int i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i)
        if (command_argument(text, commands[i]) != 0) return 1;
    return equal_text(text, "CLS") || equal_text(text, "RETURN") ||
           equal_text(text, "STOP") || equal_text(text, "END") ||
           equal_text(text, "RUN") || equal_text(text, "COPY");
}

static int if_body_targets_line(const char *text) {
    const char *argument = command_argument(text, "GOTO");
    if (argument != 0) return 1;
    argument = command_argument(text, "GO");
    if (argument != 0 && consume_word(&argument, "TO")) return 1;
    return !starts_basic_statement(text) && looks_like_expression(text);
}

static int append_execution_sequence(unsigned int line_number, const char *text,
                                     unsigned int depth);

static int append_execution_statement(unsigned int line_number, const char *text,
                                      unsigned int length, unsigned int depth) {
    while (length && *text == ' ') { ++text; --length; }
    while (length && text[length - 1] == ' ') --length;
    if (length == 0) return BASIC_OK;
    if (depth > 8 || length >= BASIC_LINE_TEXT) return BASIC_SYNTAX_ERROR;

    char statement[BASIC_LINE_TEXT];
    for (unsigned int i = 0; i < length; ++i) statement[i] = text[i];
    statement[length] = '\0';

    if (command_argument(statement, "REM") == 0) {
        const char *argument = command_argument(statement, "IF");
        if (argument != 0) {
            const char *condition_end, *then_body;
            if (find_then(argument, &condition_end, &then_body)) {
                (void)condition_end;
                int is_line_target = if_body_targets_line(then_body);
                if (*then_body != '\0' && !is_line_target) {
                    unsigned int prefix_length = (unsigned int)(then_body - statement);
                    while (prefix_length && statement[prefix_length - 1] == ' ')
                        --prefix_length;
                    int error = append_execution_statement(line_number, statement,
                                                           prefix_length, depth + 1);
                    if (error != BASIC_OK) return error;
                    return append_execution_sequence(line_number, then_body, depth + 1);
                }
            }
        }
    }

    if (execution_count == BASIC_MAX_STATEMENTS) return BASIC_PROGRAM_FULL;
    basic_line *entry = &execution[execution_count++];
    entry->number = line_number;
    for (unsigned int i = 0; i <= length; ++i) entry->text[i] = statement[i];
    return BASIC_OK;
}

static int append_execution_sequence(unsigned int line_number, const char *text,
                                     unsigned int depth) {
    unsigned int start = 0;
    int quoted = 0;
    int remark = text[0] == 'R' && text[1] == 'E' && text[2] == 'M' &&
                 (text[3] == '\0' || text[3] == ' ');
    for (unsigned int i = 0;; ++i) {
        char ch = text[i];
        if (ch == '"') quoted = !quoted;
        if ((ch == ':' && !quoted && !remark) || ch == '\0') {
            int error = append_execution_statement(line_number, text + start,
                                                   i - start, depth);
            if (error != BASIC_OK) return error;
            start = i + 1;
        }
        if (ch == '\0') break;
    }
    return BASIC_OK;
}

static int build_execution(void) {
    execution_count = 0;
    for (unsigned int line = 0; line < program_count; ++line) {
        int error = append_execution_sequence(program[line].number,
                                             program[line].text, 0);
        if (error != BASIC_OK) return error;
    }
    return BASIC_OK;
}

static int find_execution_line(unsigned int number) {
    unsigned int i = 0;
    while (i < execution_count && execution[i].number < number) ++i;
    return (int)i;
}

static int find_matching_next(unsigned int for_pc, unsigned int variable,
                              unsigned int *next_pc) {
    unsigned int nested = 0;
    unsigned int fallback = 0;
    int found = 0;
    int have_fallback = 0;
    for (unsigned int i = for_pc + 1; i < execution_count; ++i) {
        if (command_argument(execution[i].text, "FOR") != 0) {
            if (nested == 0 && found) {
                *next_pc = fallback;
                return 1;
            }
            ++nested;
        } else if (command_argument(execution[i].text, "NEXT") != 0) {
            if (nested == 0) {
                unsigned int next_variable;
                if (parse_next(command_argument(execution[i].text, "NEXT"),
                               &next_variable) != BASIC_OK) continue;
                if (next_variable == variable || next_variable == BASIC_VARIABLES) {
                    fallback = i;
                    found = have_fallback = 1;
                } else if (found) {
                    *next_pc = fallback;
                    return 1;
                } else if (!have_fallback) {
                    fallback = i;
                    have_fallback = 1;
                }
            } else {
                --nested;
            }
        }
    }
    if (found || have_fallback) {
        *next_pc = fallback;
        return 1;
    }
    return 0;
}

static void enter_program_line(unsigned int number, const char *body) {
    continuation_valid = 0;
    int position = find_line(number);
    int exists = (unsigned int)position < program_count && program[position].number == number;
    if (*body == '\0') {
        if (exists) {
            for (unsigned int i = (unsigned int)position; i + 1 < program_count; ++i)
                program[i] = program[i + 1];
            --program_count;
        }
        return;
    }
    if (!exists) {
        if (program_count == BASIC_MAX_LINES) {
            static const char full[] = "PROGRAM FULL - 32 LINES MAX";
            zx_write(full, sizeof(full) - 1);
            return;
        }
        for (unsigned int i = program_count; i > (unsigned int)position; --i)
            program[i] = program[i - 1];
        ++program_count;
    }
    program[position].number = number;
    unsigned int i = 0;
    while (body[i] && i + 1 < BASIC_LINE_TEXT) {
        program[position].text[i] = body[i];
        ++i;
    }
    program[position].text[i] = '\0';
}

static void list_program(unsigned int first_line) {
    if (program_count == 0) {
        static const char empty[] = "NO PROGRAM";
        zx_write(empty, sizeof(empty) - 1);
        return;
    }
    for (unsigned int i = 0; i < program_count; ++i) {
        if (program[i].number < first_line) continue;
        char output[72];
        unsigned int length = 0;
        append_number(output, &length, program[i].number);
        output[length++] = ' ';
        unsigned int j = 0;
        while (program[i].text[j] && length < sizeof(output) - 1)
            output[length++] = program[i].text[j++];
        zx_write(output, length);
    }
}

static void continue_program(void) {
    if (!continuation_valid) {
        report_error(BASIC_CANT_CONTINUE, -1);
        return;
    }
    execute_program();
}

static void run_program(unsigned int first_line) {
    continuation_valid = 0;
    basic_function_set = 0;
    basic_function_depth = 0;
    if (program_count == 0) {
        static const char empty[] = "NO PROGRAM";
        zx_write(empty, sizeof(empty) - 1);
        return;
    }
    for (unsigned int i = 0; i < BASIC_VARIABLES; ++i) {
        variable_set[i] = string_variable_set[i] = 0;
        string_array_set[i] = numeric_array_set[i] = 0;
    }
    int build_error = build_execution();
    if (build_error != BASIC_OK) {
        report_error(build_error, -1);
        return;
    }
    /* Spectrum DEF FN declarations are available regardless of their line order. */
    for (unsigned int i = 0; i < execution_count; ++i) {
        const char *definition = command_argument(execution[i].text, "DEF");
        if (definition == 0) continue;
        int error = execute_def_fn(definition);
        if (error != BASIC_OK) {
            report_error(error, (int)execution[i].number);
            return;
        }
    }
    restore_data(0);
    unsigned int pc = first_line == 0 ? 0 : (unsigned int)find_execution_line(first_line);
    if (pc >= execution_count) {
        report_error(BASIC_NO_SUCH_LINE, -1);
        return;
    }
    int clear_error = print_clear_screen();
    if (clear_error != BASIC_OK) {
        report_error(clear_error, -1);
        return;
    }
    continuation_pc = pc;
    continuation_steps = 0;
    continuation_loop_depth = 0;
    continuation_return_depth = 0;
    continuation_valid = 0;
    execute_program();
}

static void execute_program(void) {
    unsigned int pc = continuation_pc;
    unsigned int steps = continuation_steps;
    basic_loop loops[BASIC_LOOP_DEPTH];
    unsigned int returns[16];
    unsigned int loop_depth = continuation_loop_depth;
    unsigned int return_depth = continuation_return_depth;
    for (unsigned int i = 0; i < loop_depth; ++i) loops[i] = continuation_loops[i];
    for (unsigned int i = 0; i < return_depth; ++i) returns[i] = continuation_returns[i];
    unsigned int return_loop_depths[16];
    for (unsigned int i = 0; i < return_depth; ++i)
        return_loop_depths[i] = continuation_return_loop_depths[i];
    continuation_valid = 0;
    while (pc < execution_count) {
        if (zx_check_break()) {
            continuation_pc = pc;
            continuation_steps = steps;
            continuation_loop_depth = loop_depth;
            continuation_return_depth = return_depth;
            for (unsigned int i = 0; i < loop_depth; ++i)
                continuation_loops[i] = loops[i];
            for (unsigned int i = 0; i < return_depth; ++i)
                continuation_returns[i] = returns[i];
            for (unsigned int i = 0; i < return_depth; ++i)
                continuation_return_loop_depths[i] = return_loop_depths[i];
            continuation_valid = 1;
            report_error(BASIC_BREAK, (int)execution[pc].number);
            return;
        }
        if (steps++ >= BASIC_STEP_LIMIT) {
            report_error(BASIC_STEP_LIMIT_EXCEEDED, (int)execution[pc].number);
            return;
        }
        const char *argument = command_argument(execution[pc].text, "FOR");
        if (argument != 0) {
            unsigned int variable, next_pc;
            long long start, limit, step;
            int error = parse_for(argument, &variable, &start, &limit, &step);
            if (error != BASIC_OK) {
                report_error(error, (int)execution[pc].number);
                return;
            }
            if (!find_matching_next(pc, variable, &next_pc)) {
                report_error(BASIC_FOR_WITHOUT_NEXT, (int)execution[pc].number);
                return;
            }
            int enters = step >= 0 ? start <= limit : start >= limit;
            if (!enters) {
                pc = next_pc + 1;
                continue;
            }
            if (loop_depth == BASIC_LOOP_DEPTH) {
                report_error(BASIC_LOOP_DEPTH_EXCEEDED, (int)execution[pc].number);
                return;
            }
            variables[variable] = start;
            variable_set[variable] = 1;
            loops[loop_depth].variable = variable;
            loops[loop_depth].for_pc = pc;
            loops[loop_depth].next_pc = next_pc;
            loops[loop_depth].limit = limit;
            loops[loop_depth].step = step;
            ++loop_depth;
            ++pc;
            continue;
        }
        argument = command_argument(execution[pc].text, "NEXT");
        if (argument != 0) {
            unsigned int variable;
            int error = parse_next(argument, &variable);
            if (error != BASIC_OK) {
                report_error(error, (int)execution[pc].number);
                return;
            }
            if (loop_depth == 0) {
                report_error(BASIC_NEXT_WITHOUT_FOR, (int)execution[pc].number);
                return;
            }
            basic_loop *loop = &loops[loop_depth - 1];
            if (variable == BASIC_VARIABLES) variable = loop->variable;
            if (loop->variable != variable) {
                report_error(BASIC_LOOP_MISMATCH, (int)execution[pc].number);
                return;
            }
            long long value;
            if (__builtin_add_overflow(variables[variable], loop->step, &value)) {
                report_error(BASIC_INTEGER_OVERFLOW, (int)execution[pc].number);
                return;
            }
            variables[variable] = value;
            int repeat = loop->step >= 0 ? value <= loop->limit : value >= loop->limit;
            if (repeat) {
                pc = loop->for_pc + 1;
            } else {
                --loop_depth;
                pc = pc == loop->next_pc ? pc + 1 : loop->next_pc + 1;
            }
            continue;
        }
        argument = command_argument(execution[pc].text, "GOSUB");
        if (argument == 0) {
            const char *go = command_argument(execution[pc].text, "GO");
            if (go != 0 && consume_word(&go, "SUB")) argument = go;
        }
        if (argument != 0) {
            long long target_value;
            int error = evaluate_expression(argument, &target_value);
            if (error == BASIC_OK) {
                target_value = fixed_round(target_value);
                if (target_value <= 0 || target_value > 9999)
                    error = BASIC_SYNTAX_ERROR;
            }
            unsigned int target = error == BASIC_OK ? (unsigned int)target_value : 0;
            int destination = error == BASIC_OK ? find_execution_line(target) : -1;
            if (error != BASIC_OK) {
                report_error(error, (int)execution[pc].number);
                return;
            }
            if (destination < 0 || (unsigned int)destination >= execution_count) {
                report_error(BASIC_NO_SUCH_LINE, (int)execution[pc].number);
                return;
            }
            if (return_depth == sizeof(returns) / sizeof(returns[0])) {
                report_error(BASIC_GOSUB_STACK_FULL, (int)execution[pc].number);
                return;
            }
            returns[return_depth++] = pc + 1;
            return_loop_depths[return_depth - 1] = loop_depth;
            pc = (unsigned int)destination;
            continue;
        }
        if (equal_text(execution[pc].text, "RETURN")) {
            if (return_depth == 0) {
                report_error(BASIC_RETURN_WITHOUT_GOSUB, (int)execution[pc].number);
                return;
            }
            --return_depth;
            pc = returns[return_depth];
            /* FOR loops opened by a subroutine must not leak into its caller;
             * loops already active at the GOSUB site remain intact. */
            loop_depth = return_loop_depths[return_depth];
            continue;
        }
        if (equal_text(execution[pc].text, "STOP")) {
            continuation_pc = pc + 1;
            continuation_steps = steps;
            continuation_loop_depth = loop_depth;
            continuation_return_depth = return_depth;
            for (unsigned int i = 0; i < loop_depth; ++i)
                continuation_loops[i] = loops[i];
            for (unsigned int i = 0; i < return_depth; ++i)
                continuation_returns[i] = returns[i];
            for (unsigned int i = 0; i < return_depth; ++i)
                continuation_return_loop_depths[i] = return_loop_depths[i];
            continuation_valid = 1;
            report_stop(execution[pc].number);
            return;
        }
        const char *run_argument = command_argument(execution[pc].text, "RUN");
        if (run_argument != 0) {
            unsigned int first_line = 0;
            if (*run_argument != '\0') {
                long long target_value;
                int target_error = evaluate_expression(run_argument, &target_value);
                if (target_error == BASIC_OK) {
                    target_value = fixed_round(target_value);
                    if (target_value < 0 || target_value > 9999)
                        target_error = BASIC_ILLEGAL_ARGUMENT;
                    else first_line = (unsigned int)target_value;
                }
                if (target_error != BASIC_OK) {
                    report_error(target_error, (int)execution[pc].number);
                    return;
                }
            }
            int restart_pc = first_line == 0 ? 0 : find_execution_line(first_line);
            if (restart_pc < 0 || (unsigned int)restart_pc >= execution_count) {
                report_error(BASIC_NO_SUCH_LINE, (int)execution[pc].number);
                return;
            }
            for (unsigned int i = 0; i < BASIC_VARIABLES; ++i) {
                variable_set[i] = string_variable_set[i] = 0;
                string_array_set[i] = numeric_array_set[i] = 0;
            }
            loop_depth = 0;
            return_depth = 0;
            steps = 0;
            restore_data(0);
            int clear_error = print_clear_screen();
            if (clear_error != BASIC_OK) {
                report_error(clear_error, (int)execution[pc].number);
                return;
            }
            pc = (unsigned int)restart_pc;
            continue;
        }
        if (equal_text(execution[pc].text, "END")) return;
        int jump;
        unsigned int target = 0;
        int error = execute_statement(execution[pc].text, &jump, &target);
        if (error != BASIC_OK) {
            if (error == BASIC_BREAK) {
                continuation_pc = pc;
                continuation_steps = steps;
                continuation_loop_depth = loop_depth;
                continuation_return_depth = return_depth;
                for (unsigned int i = 0; i < loop_depth; ++i)
                    continuation_loops[i] = loops[i];
                for (unsigned int i = 0; i < return_depth; ++i) {
                    continuation_returns[i] = returns[i];
                    continuation_return_loop_depths[i] = return_loop_depths[i];
                }
                continuation_valid = 1;
            }
            report_error(error, (int)execution[pc].number);
            return;
        }
        if (jump == 2) {
            unsigned int source_line = execution[pc].number;
            do { ++pc; } while (pc < execution_count && execution[pc].number == source_line);
            continue;
        }
        if (jump == 3) {
            int destination = find_execution_line(target);
            if ((unsigned int)destination >= execution_count) {
                report_error(BASIC_NO_SUCH_LINE, (int)execution[pc].number);
                return;
            }
            if (return_depth == sizeof(returns) / sizeof(returns[0])) {
                report_error(BASIC_GOSUB_STACK_FULL, (int)execution[pc].number);
                return;
            }
            returns[return_depth] = pc + 1;
            return_loop_depths[return_depth] = loop_depth;
            ++return_depth;
            pc = (unsigned int)destination;
            continue;
        }
        if (jump) {
            int destination = find_execution_line(target);
            /* GO TO beyond the final line is normal Spectrum termination. */
            if ((unsigned int)destination >= execution_count) return;
            unsigned int target_pc = (unsigned int)destination;
            while (loop_depth != 0) {
                basic_loop *loop = &loops[loop_depth - 1];
                if (target_pc > loop->for_pc && target_pc <= loop->next_pc) break;
                --loop_depth;
            }
            pc = target_pc;
        } else {
            ++pc;
        }
    }
}

void zx_main(void) {
    static const char banner[] = "ZX FUSION BASIC - HELP, LIST, RUN, CONTINUE, NEW, EXIT";
    static const char help1[] = "LET PRINT LPRINT INPUT IF GOTO GO TO GOSUB RETURN FOR NEXT STOP CONTINUE PAUSE";
    static const char help2[] = "BEEP RANDOMIZE DATA READ RESTORE DIM DEF FN LEN CODE CHR$ STR$ VAL RND";
    static const char help3[] = "IN INKEY$ LOAD SAVE ERASE CAT MOVE PWD BORDER INK PAPER FLASH OVER CLS AT PLOT DRAW";
    static const char help4[] = "BREAK: CTRL+C BRIGHT INVERSE CIRCLE POINT TAB LIST LLIST RUN NEW EXIT";
    static const char syntax[] = "SYNTAX ERROR - TYPE HELP";
    static const char deleted[] = "LINE DELETED";
    char line[64];
    zx_write(banner, sizeof(banner) - 1);
    char startup_path[64];
    if (zx_get_argv_string(1, startup_path, sizeof(startup_path)) > 0) {
        int error = load_program(startup_path);
        if (error == BASIC_OK) {
            static const char loaded[] = "PROGRAM LOADED - TYPE LIST OR RUN";
            zx_write(loaded, sizeof(loaded) - 1);
        } else {
            report_error(error, -1);
        }
    }
    for (;;) {
        int length = zx_readline_prompt("READY> ", line, sizeof(line));
        if (length == -2) return;
        if (length == -3) {
            report_error(BASIC_BREAK, -1);
            continue;
        }
        if (length <= 0) continue;
        uppercase(line);

        unsigned int number = 0;
        const char *body = 0;
        int numbered = parse_numbered_line(line, &number, &body);
        if (numbered == 1) {
            enter_program_line(number, body);
            if (*body == '\0') zx_write(deleted, sizeof(deleted) - 1);
            continue;
        }
        if (numbered < 0) {
            zx_write(syntax, sizeof(syntax) - 1);
            continue;
        }
        if (equal_text(line, "EXIT")) return;
        if (equal_text(line, "CONTINUE")) {
            continue_program();
            continue;
        }
        if (equal_text(line, "HELP")) {
            zx_write(help1, sizeof(help1) - 1);
            zx_write(help2, sizeof(help2) - 1);
            zx_write(help3, sizeof(help3) - 1);
            zx_write(help4, sizeof(help4) - 1);
        } else if (command_argument(line, "LIST") != 0 ||
                   command_argument(line, "LLIST") != 0) {
            const char *argument = command_argument(line, "LIST");
            if (argument == 0) argument = command_argument(line, "LLIST");
            unsigned int first_line = 0;
            if (*argument != '\0') {
                const char *end = argument;
                while (*end >= '0' && *end <= '9') ++end;
                char number[8];
                unsigned int length = (unsigned int)(end - argument);
                if (length == 0 || length >= sizeof(number) || (*end != '\0' && *end != ' ')) {
                    zx_write(syntax, sizeof(syntax) - 1);
                    continue;
                }
                for (unsigned int i = 0; i < length; ++i) number[i] = argument[i];
                number[length] = '\0';
                long long value;
                if (evaluate_expression(number, &value) != BASIC_OK) {
                    zx_write(syntax, sizeof(syntax) - 1);
                    continue;
                }
                value = fixed_round(value);
                if (value < 0 || value > 9999) {
                    zx_write(syntax, sizeof(syntax) - 1);
                    continue;
                }
                first_line = (unsigned int)value;
            }
            list_program(first_line);
        } else if (command_argument(line, "RUN") != 0) {
            const char *argument = command_argument(line, "RUN");
            unsigned int first_line = 0;
            if (*argument != '\0') {
                const char *end = argument;
                while (*end >= '0' && *end <= '9') ++end;
                char number[8];
                unsigned int length = (unsigned int)(end - argument);
                if (length == 0 || length >= sizeof(number) || (*end != '\0' && *end != ' ')) {
                    zx_write(syntax, sizeof(syntax) - 1);
                    continue;
                }
                for (unsigned int i = 0; i < length; ++i) number[i] = argument[i];
                number[length] = '\0';
                long long value;
                if (evaluate_expression(number, &value) != BASIC_OK) {
                    zx_write(syntax, sizeof(syntax) - 1);
                    continue;
                }
                value = fixed_round(value);
                if (value < 0 || value > 9999) {
                    zx_write(syntax, sizeof(syntax) - 1);
                    continue;
                }
                first_line = (unsigned int)value;
            }
            run_program(first_line);
        } else if (equal_text(line, "NEW")) {
            continuation_valid = 0;
            program_count = 0;
            for (unsigned int i = 0; i < BASIC_VARIABLES; ++i) {
                variable_set[i] = string_variable_set[i] = 0;
                string_array_set[i] = numeric_array_set[i] = 0;
            }
            basic_function_set = 0;
            basic_function_depth = 0;
        } else if (command_argument(line, "LOAD") != 0) {
            const char *argument = command_argument(line, "LOAD");
            int error = execute_array_file(argument, 0);
            if (error == BASIC_SYNTAX_ERROR) error = load_program(argument);
            if (error != BASIC_OK) report_error(error, -1);
        } else if (command_argument(line, "SAVE") != 0) {
            const char *argument = command_argument(line, "SAVE");
            int error = execute_array_file(argument, 1);
            if (error == BASIC_SYNTAX_ERROR) error = save_program(argument);
            if (error != BASIC_OK) report_error(error, -1);
        } else if (command_argument(line, "VERIFY") != 0) {
            const char *argument = command_argument(line, "VERIFY");
            int error = execute_array_file(argument, 2);
            if (error != BASIC_OK) report_error(error, -1);
        } else if (command_argument(line, "ERASE") != 0) {
            int error = execute_erase(command_argument(line, "ERASE"));
            if (error != BASIC_OK) report_error(error, -1);
        } else if (command_argument(line, "CAT") != 0 ||
                   command_argument(line, "MOVE") != 0) {
            int jump;
            unsigned int target;
            int error = execute_statement(line, &jump, &target);
            if (error != BASIC_OK) report_error(error, -1);
        } else if (equal_text(line, "PWD")) {
            char cwd[64];
            int length = zx_getcwd(cwd, sizeof(cwd));
            if (length < 0) zx_write("?CWD ERROR", 10);
            else zx_write(cwd, (unsigned int)length);
        } else if (command_argument(line, "LET") != 0) {
            int error = execute_let(command_argument(line, "LET"));
            if (error != BASIC_OK) report_error(error, -1);
        } else if (command_argument(line, "DIM") != 0) {
            int error = execute_dim(command_argument(line, "DIM"));
            if (error != BASIC_OK) report_error(error, -1);
        } else if (command_argument(line, "PRINT") != 0) {
            int error = execute_print(command_argument(line, "PRINT"));
            if (error != BASIC_OK) report_error(error, -1);
        } else if (command_argument(line, "LPRINT") != 0) {
            int error = execute_print(command_argument(line, "LPRINT"));
            if (error != BASIC_OK) report_error(error, -1);
        } else if (command_argument(line, "INPUT") != 0) {
            int error = execute_input(command_argument(line, "INPUT"));
            if (error != BASIC_OK) report_error(error, -1);
        } else if (command_argument(line, "RESTORE") != 0) {
            int error = execute_restore(command_argument(line, "RESTORE"));
            if (error != BASIC_OK) report_error(error, -1);
        } else if (command_argument(line, "PAUSE") != 0) {
            int error = execute_pause(command_argument(line, "PAUSE"));
            if (error != BASIC_OK) report_error(error, -1);
        } else if (command_argument(line, "RANDOMIZE") != 0) {
            int jump;
            unsigned int target;
            int error = execute_statement(line, &jump, &target);
            if (error != BASIC_OK) report_error(error, -1);
        } else if (command_argument(line, "DEF") != 0) {
            static const char syntax[] = "?SYNTAX ERROR - DEF FN IS PROGRAM ONLY";
            zx_write(syntax, sizeof(syntax) - 1);
        } else if (command_argument(line, "REM") != 0) {
            /* A direct-mode comment is intentionally ignored. */
        } else {
            int matched;
            int error = execute_graphics_statement(line, &matched);
            if (matched) {
                if (error != BASIC_OK) report_error(error, -1);
            } else zx_write(syntax, sizeof(syntax) - 1);
        }
    }
}
