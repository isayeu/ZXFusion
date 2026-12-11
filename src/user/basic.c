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
#define BASIC_UDG_BASE 65368
#define BASIC_UDG_BYTES 168
#define BASIC_ARRAY_FILE_SIZE 16384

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
static char basic_file_buffer[ZX_SYS_FILE_MAX];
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
static int graphics_ink = 7, graphics_paper;
static int graphics_x, graphics_y;
static int graphics_over, graphics_flash;
static unsigned int continuation_pc, continuation_steps;
static basic_loop continuation_loops[BASIC_LOOP_DEPTH];
static unsigned int continuation_loop_depth;
static unsigned int continuation_returns[16], continuation_return_depth;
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
static unsigned char array_file_buffer[BASIC_ARRAY_FILE_SIZE];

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
    graphics_x = graphics_y = 0;
    if (zx_gfx_colors(graphics_ink, graphics_paper) < 0 || zx_gfx_clear() < 0)
        return BASIC_GRAPHICS_RANGE;
    return BASIC_OK;
}

static int set_graphics_colors(void) {
    if (!graphics_enabled) return BASIC_OK;
    return zx_gfx_colors(graphics_ink, graphics_paper) < 0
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
        /* CLS is also a normal text-console command. Do not change video
         * modes just because a text-only BASIC program clears its screen. */
        if (!graphics_enabled) {
            if (zx_console_clear() < 0) return BASIC_GRAPHICS_RANGE;
            return BASIC_OK;
        }
        if (set_graphics_colors() != BASIC_OK || zx_gfx_clear() < 0)
            return BASIC_GRAPHICS_RANGE;
        graphics_x = graphics_y = 0;
        return BASIC_OK;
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
        long long x, y;
        int error = parse_pair(argument, &x, &y);
        if (error != BASIC_OK) return error;
        if (x < 0 || x >= 256 || y < 0 || y >= 192) return BASIC_GRAPHICS_RANGE;
        error = ensure_graphics();
        if (error != BASIC_OK || set_graphics_colors() != BASIC_OK) return BASIC_GRAPHICS_RANGE;
        /* Spectrum BASIC coordinates start at the lower-left corner. */
        if (zx_gfx_plot((int)x, 191 - (int)y) < 0) return BASIC_GRAPHICS_RANGE;
        graphics_x = (int)x;
        graphics_y = (int)y;
        return BASIC_OK;
    }
    argument = command_argument(text, "CIRCLE");
    if (argument != 0) {
        long long center_x, center_y, radius;
        int error = parse_expression_prefix(&argument, &center_x);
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
        if (error != BASIC_OK || set_graphics_colors() != BASIC_OK)
            return BASIC_GRAPHICS_RANGE;
        return draw_circle((int)center_x, (int)center_y, (int)radius);
    }
    argument = command_argument(text, "DRAW");
    if (argument != 0) {
        long long dx, dy;
        int error = parse_pair(argument, &dx, &dy);
        if (error != BASIC_OK) return error;
        if (dx < -255 || dx > 255 || dy < -191 || dy > 191 ||
            graphics_x + dx < 0 || graphics_x + dx >= 256 ||
            graphics_y + dy < 0 || graphics_y + dy >= 192)
            return BASIC_GRAPHICS_RANGE;
        error = ensure_graphics();
        if (error != BASIC_OK || set_graphics_colors() != BASIC_OK) return BASIC_GRAPHICS_RANGE;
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
    } else if (*cursor >= 'A' && *cursor <= 'Z' &&
               !(cursor[0] == 'C' && cursor[1] == 'H' && cursor[2] == 'R' &&
                 cursor[3] == '$' && cursor[4] == '(') &&
               !(cursor[0] == 'S' && cursor[1] == 'T' && cursor[2] == 'R' &&
                 cursor[3] == '$' && cursor[4] == '(') &&
               !(cursor[0] == 'I' && cursor[1] == 'N' && cursor[2] == 'K' &&
                 cursor[3] == 'E' && cursor[4] == 'Y' && cursor[5] == '$')) {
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
    } else if (cursor[0] == 'C' && cursor[1] == 'H' && cursor[2] == 'R' &&
               cursor[3] == '$' && cursor[4] == '(') {
        cursor += 5;
        long long value;
        int error = parse_expression_prefix(&cursor, &value);
        if (error != BASIC_OK) return error;
        value = fixed_round(value);
        if (*cursor++ != ')' || value < 32 || value > 126) return BASIC_SYNTAX_ERROR;
        if (capacity < 2) return BASIC_SYNTAX_ERROR;
        result[length++] = (char)value;
    } else if (cursor[0] == 'S' && cursor[1] == 'T' && cursor[2] == 'R' &&
               cursor[3] == '$' && cursor[4] == '(') {
        cursor += 5;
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
        if (key >= 32 && key <= 126) {
            if (capacity < 2) return BASIC_SYNTAX_ERROR;
            result[length++] = (char)key;
        }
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
            return BASIC_OK;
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
        if (subscript < 1 || (unsigned long long)subscript > extent)
            return BASIC_SUBSCRIPT_ERROR;
        offset = offset * extent + (unsigned int)(subscript - 1);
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
        if (subscript < 1 || (unsigned long long)subscript > extent)
            return BASIC_SUBSCRIPT_ERROR;
        row = row * extent + (unsigned int)(subscript - 1);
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
        int error = parse_string_prefix(&parser->cursor, character, sizeof(character));
        if (error != BASIC_OK) {
            parser->error = error;
            return 0;
        }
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
    static const char *const function_names[] = {
        "LEN", "CODE", "VAL", "ABS", "INT", "SGN", "SQR"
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
        if (parser->cursor[call_length] != '(') continue;
        function = name;
        prefix_length = call_length + 1;
        break;
    }
    if (function != 0) {
        parser->cursor += prefix_length;
        if (function[0] == 'A' || function[0] == 'I' || function[0] == 'S') {
            long long value = parse_sum(parser);
            skip_spaces(parser);
            if (parser->error) return 0;
            if (*parser->cursor != ')') {
                parser->error = BASIC_SYNTAX_ERROR;
                return 0;
            }
            ++parser->cursor;
            if (function[0] == 'A') {
                if (value == (-9223372036854775807LL - 1)) {
                    parser->error = BASIC_INTEGER_OVERFLOW;
                    return 0;
                }
                return value < 0 ? -value : value;
            }
            if (function[0] == 'I') {
                long long integer = value / BASIC_FIXED_ONE;
                if (value < 0 && value % BASIC_FIXED_ONE) --integer;
                return integer * BASIC_FIXED_ONE;
            }
            if (function[1] == 'G')
                return value < 0 ? -BASIC_FIXED_ONE : value > 0 ? BASIC_FIXED_ONE : 0;
            if (value < 0) {
                parser->error = BASIC_ILLEGAL_ARGUMENT;
                return 0;
            }
            unsigned long long target = (unsigned long long)value;
            unsigned long long low = 0, high = 3037000500ULL;
            while (low < high) {
                unsigned long long mid = low + (high - low + 1) / 2;
                if (mid <= target / BASIC_FIXED_ONE / mid) low = mid;
                else high = mid - 1;
            }
            if (low == 0) low = 1;
            long long root = (long long)low * BASIC_FIXED_ONE;
            for (unsigned int i = 0; i < 8; ++i) {
                long long quotient;
                if (fixed_divide(value, root, &quotient) != BASIC_OK) break;
                root = (root + quotient) / 2;
            }
            return root;
        }
        char text[BASIC_STRING_LENGTH];
        int error = parse_string_prefix(&parser->cursor, text, sizeof(text));
        if (error != BASIC_OK) {
            parser->error = error;
            return 0;
        }
        skip_spaces(parser);
        if (*parser->cursor != ')') {
            parser->error = BASIC_SYNTAX_ERROR;
            return 0;
        }
        ++parser->cursor;
        if (function[0] == 'L') return (long long)string_length(text) * BASIC_FIXED_ONE;
        if (function[0] == 'C') return text[0] ? (unsigned char)text[0] * BASIC_FIXED_ONE : 0;
        long long value;
        error = evaluate_expression(text, &value);
        if (error != BASIC_OK) parser->error = error;
        return value;
    }
    if ((*parser->cursor >= '0' && *parser->cursor <= '9') ||
        (*parser->cursor == '.' && parser->cursor[1] >= '0' && parser->cursor[1] <= '9')) {
        long long value = 0;
        int has_digits = 0;
        while (*parser->cursor >= '0' && *parser->cursor <= '9') {
            long long scaled;
            long long digit = *parser->cursor - '0';
            if (__builtin_mul_overflow(value, 10LL, &scaled) ||
                __builtin_add_overflow(scaled, digit, &value)) {
                parser->error = BASIC_INTEGER_OVERFLOW;
                return 0;
            }
            ++parser->cursor;
            has_digits = 1;
        }
        if (*parser->cursor == '.') {
            ++parser->cursor;
            unsigned int decimal_digits = 0;
            unsigned long long fraction = 0, denominator = 1;
            while (*parser->cursor >= '0' && *parser->cursor <= '9') {
                if (decimal_digits < 9) {
                    fraction = fraction * 10 + (unsigned int)(*parser->cursor - '0');
                    denominator *= 10;
                }
                ++decimal_digits;
                ++parser->cursor;
            }
            if (!has_digits && decimal_digits == 0) {
                parser->error = BASIC_SYNTAX_ERROR;
                return 0;
            }
            long long integer_part;
            if (fixed_from_integer(value, &integer_part) != BASIC_OK) {
                parser->error = BASIC_INTEGER_OVERFLOW;
                return 0;
            }
            unsigned long long fractional_part = denominator
                ? (fraction * BASIC_FIXED_ONE + denominator / 2) / denominator : 0;
            return integer_part + (long long)fractional_part;
        }
        if (fixed_from_integer(value, &value) != BASIC_OK) {
            parser->error = BASIC_INTEGER_OVERFLOW;
            return 0;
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
        parser->error = BASIC_ILLEGAL_ARGUMENT;
        return 0;
    }
    long long exponent = exponent_value / BASIC_FIXED_ONE;
    if (exponent < 0) {
        parser->error = BASIC_ILLEGAL_ARGUMENT;
        return 0;
    }
    unsigned long long remaining = (unsigned long long)exponent;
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
    int relation = parse_relation_operator(&parser->cursor);
    if (relation == REL_NONE) return left;
    long long right = parse_sum(parser);
    if (parser->error) return 0;
    return relation_result(relation, left < right ? -1 : left > right ? 1 : 0)
        ? BASIC_FIXED_ONE : 0;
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
    while (*text == ' ') ++text;
    if (*text < '0' || *text > '9') return BASIC_SYNTAX_ERROR;
    unsigned int value = 0;
    do {
        unsigned int digit = (unsigned int)(*text - '0');
        if (value > (9999 - digit) / 10) return BASIC_SYNTAX_ERROR;
        value = value * 10 + digit;
        ++text;
    } while (*text >= '0' && *text <= '9');
    while (*text == ' ') ++text;
    if (*text != '\0' || value == 0) return BASIC_SYNTAX_ERROR;
    *target = value;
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
    return *step == 0 ? BASIC_SYNTAX_ERROR : BASIC_OK;
}

static int parse_next(const char *argument, unsigned int *variable) {
    while (*argument == ' ') ++argument;
    int parsed_variable = variable_index(&argument);
    if (parsed_variable < 0) return BASIC_SYNTAX_ERROR;
    *variable = (unsigned int)parsed_variable;
    while (*argument == ' ') ++argument;
    return *argument == '\0' ? BASIC_OK : BASIC_SYNTAX_ERROR;
}

static int find_then(const char *text, const char **condition_end, const char **target_text) {
    for (const char *p = text; p[0] && p[1] && p[2] && p[3]; ++p) {
        if ((p == text || p[-1] == ' ') && p[0] == 'T' && p[1] == 'H' &&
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
        error = parse_line_target(target_text, target);
        if (error != BASIC_OK) return error;
    } else {
        *target = 0;
    }
    *taken = condition_value != 0;
    return BASIC_OK;
}

static int looks_like_expression(const char *text) {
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
    unsigned short extents[BASIC_ARRAY_DIMENSIONS];
    for (;;) {
        if (count == BASIC_ARRAY_DIMENSIONS) return BASIC_SYNTAX_ERROR;
        long long maximum;
        int error = parse_expression_prefix(&argument, &maximum);
        if (error != BASIC_OK) return error;
        maximum = fixed_round(maximum);
        if (maximum < 1 || (unsigned long long)maximum > BASIC_ARRAY_ELEMENTS)
            return BASIC_SUBSCRIPT_ERROR;
        unsigned int extent = (unsigned int)maximum;
        if (elements > BASIC_ARRAY_ELEMENTS / extent) return BASIC_SUBSCRIPT_ERROR;
        elements *= extent;
        extents[count++] = (unsigned short)extent;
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
        if (extents[count - 1] > 63) return BASIC_SUBSCRIPT_ERROR;
        for (unsigned int i = 0; i < BASIC_ARRAY_DIMENSIONS; ++i)
            string_array_extents[variable][i] = i < count ? extents[i] : 0;
        string_array_counts[variable] = (unsigned short)count;
        for (unsigned int i = 0; i < elements; ++i) string_arrays[variable][i] = ' ';
        string_array_set[variable] = 1;
        string_variable_set[variable] = 0;
        return BASIC_OK;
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
                             unsigned int *length) {
    *length = 0;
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
                static const char udg_fallback[] = "0123456789ABCDEFGHIJK";
                value[*length] = udg_fallback[item[source + 1] - 'a'];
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
            static const char udg_fallback[] = "0123456789ABCDEFGHIJK";
            output[(*length)++] = udg_fallback[value[source + 1] - 'a'];
            source += 2;
        } else output[(*length)++] = value[source++];
    }
    output[*length] = '\0';
    return BASIC_OK;
}

static int execute_print(const char *argument) {
    if (*argument == '\0') return BASIC_OK;
    char output[BASIC_LINE_TEXT];
    unsigned int output_length = 0;
    const char *part = argument;
    int first = 1, quoted = 0, depth = 0, positioned = 0;
    int over = graphics_over, flash = graphics_flash;
    unsigned int row = 0, column = 0;
    char previous_separator = 0;
    for (const char *cursor = argument;; ++cursor) {
        if (*cursor == '"') quoted = !quoted;
        else if (!quoted && *cursor == '(') ++depth;
        else if (!quoted && *cursor == ')' && depth > 0) --depth;
        int at_coordinate_comma = 0;
        if (*cursor == ',' && !quoted && depth == 0) {
            const char *prefix = part;
            while (*prefix == ' ') ++prefix;
            if (prefix[0] == 'A' && prefix[1] == 'T' && prefix[2] == ' ') {
                at_coordinate_comma = 1;
                for (const char *scan = prefix + 3; scan < cursor; ++scan)
                    if (*scan == ',') at_coordinate_comma = 0;
            }
        }
        if (at_coordinate_comma) continue;
        if (!(((*cursor == ',' || *cursor == ';') && !quoted && depth == 0) ||
              *cursor == '\0')) continue;
        const char *start = part, *end = cursor;
        while (start < end && *start == ' ') ++start;
        while (end > start && end[-1] == ' ') --end;
        if (start == end) return BASIC_SYNTAX_ERROR;
        char item[BASIC_LINE_TEXT];
        unsigned int item_length = (unsigned int)(end - start);
        if (item_length >= sizeof(item)) return BASIC_SYNTAX_ERROR;
        for (unsigned int i = 0; i < item_length; ++i) item[i] = start[i];
        item[item_length] = '\0';

        const char *control = command_argument(item, "AT");
        if (control != 0) {
            long long y, x;
            int error = parse_pair(control, &y, &x);
            if (error != BASIC_OK) return error;
            if (y < 0 || y >= 24 || x < 0 || x >= 32) return BASIC_GRAPHICS_RANGE;
            error = ensure_graphics();
            if (error != BASIC_OK || set_graphics_colors() != BASIC_OK)
                return BASIC_GRAPHICS_RANGE;
            row = (unsigned int)y;
            column = (unsigned int)x;
            positioned = 1;
        } else if ((control = command_argument(item, "PAPER")) != 0 ||
                   (control = command_argument(item, "INK")) != 0) {
            long long color;
            int error = evaluate_expression(control, &color);
            if (error != BASIC_OK) return error;
            color = fixed_round(color);
            if (color < 0 || color > 15) return BASIC_GRAPHICS_RANGE;
            if (item[0] == 'P') graphics_paper = (int)color;
            else graphics_ink = (int)color;
            error = set_graphics_colors();
            if (error != BASIC_OK) return error;
        } else if ((control = command_argument(item, "OVER")) != 0) {
            long long mode;
            int error = evaluate_expression(control, &mode);
            if (error != BASIC_OK) return error;
            mode = fixed_round(mode);
            if (mode < 0 || mode > 1) return BASIC_SYNTAX_ERROR;
            over = (int)mode;
        } else if ((control = command_argument(item, "FLASH")) != 0) {
            long long mode;
            int error = evaluate_expression(control, &mode);
            if (error != BASIC_OK) return error;
            mode = fixed_round(mode);
            if (mode < 0 || mode > 1) return BASIC_SYNTAX_ERROR;
            flash = (int)mode;
        } else {
            if (!first && previous_separator == ',' && positioned) {
                if (column < 32) ++column;
            } else if (!first && previous_separator == ',' &&
                       output_length < sizeof(output) - 1) output[output_length++] = ' ';
            first = 0;
            char text[BASIC_LINE_TEXT];
            unsigned int text_length;
            int error = format_print_item(item, text, sizeof(text), &text_length);
            if (error != BASIC_OK) return error;
            if (positioned) {
                if (text_length != 0 &&
                    zx_gfx_text_at(column, row, text, text_length,
                                   (unsigned int)(over | (flash << 1))) < 0)
                    return BASIC_GRAPHICS_RANGE;
                column += text_length;
            } else {
                for (unsigned int i = 0; i < text_length &&
                     output_length < sizeof(output) - 1; ++i)
                    output[output_length++] = text[i];
            }
        }
        if (*cursor == '\0') break;
        previous_separator = *cursor;
        part = cursor + 1;
    }
    if (output_length != 0) zx_write(output, output_length);
    return BASIC_OK;
}

static int parse_input_number(const char *text, long long *value) {
    int error = evaluate_expression(text, value);
    return error == BASIC_SYNTAX_ERROR ? BASIC_INVALID_NUMBER : error;
}

static int execute_input(const char *argument) {
    while (*argument == ' ') ++argument;
    char prompt[64] = "? ";
    if (*argument == ';') {
        ++argument;
        while (*argument == ' ') ++argument;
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
        char item[64];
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

    unsigned long start = zx_ticks() / 2;
    for (;;) {
        if (frames != 0 && zx_ticks() / 2 - start >= (unsigned long)frames) break;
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
    unsigned long long ticks = ((unsigned long long)duration * 100u +
                                BASIC_FIXED_ONE / 2) / BASIC_FIXED_ONE;
    if (ticks == 0) ticks = 1;
    if (ticks > 60000) return BASIC_ILLEGAL_ARGUMENT;
    unsigned int frequency = 131;
    while (pitch > 0) {
        frequency = (frequency * 69433u + 32768u) / 65536u;
        --pitch;
    }
    while (pitch < 0) {
        frequency = (frequency * 65536u + 34716u) / 69433u;
        ++pitch;
    }
    return zx_beep(frequency, (unsigned int)ticks) < 0
        ? BASIC_ILLEGAL_ARGUMENT : BASIC_OK;
}

static int execute_poke(const char *argument) {
    long long address, value;
    int error = parse_pair(argument, &address, &value);
    if (error != BASIC_OK) return error;
    if (address < BASIC_UDG_BASE ||
        address >= BASIC_UDG_BASE + BASIC_UDG_BYTES || value < 0 || value > 255)
        return BASIC_ILLEGAL_ARGUMENT;
    basic_udg[(unsigned int)address - BASIC_UDG_BASE] = (unsigned char)value;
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
    const char suffix[] = " IN LINE ";
    for (unsigned int i = 0; i < sizeof(suffix) - 1; ++i) output[length++] = suffix[i];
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

static int load_program(const char *argument) {
    char path[64];
    if (!parse_basic_filename(argument, path)) return BASIC_INVALID_FILENAME;
    int size = zx_read_file(path, basic_file_buffer, sizeof(basic_file_buffer));
    if (size < 0) return BASIC_FILE_ERROR;

    unsigned int staged_count = 0;
    unsigned int offset = 0;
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
        unsigned int position = 0;
        while (position < staged_count && load_staging[position].number < number) ++position;
        int exists = position < staged_count && load_staging[position].number == number;
        if (!exists) {
            if (staged_count == BASIC_MAX_LINES) return BASIC_PROGRAM_FULL;
            for (unsigned int i = staged_count; i > position; --i)
                load_staging[i] = load_staging[i - 1];
            ++staged_count;
        }
        load_staging[position].number = number;
        unsigned int body_length = string_length(body);
        if (body_length >= BASIC_LINE_TEXT) return BASIC_BAD_FILE_FORMAT;
        for (unsigned int i = 0; i <= body_length; ++i)
            load_staging[position].text[i] = body[i];
    }
    if (staged_count == 0) return BASIC_BAD_FILE_FORMAT;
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
    return zx_write_file(path, basic_file_buffer, sizeof(basic_file_buffer)) < 0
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

    /* BASIC DATA arrays live on the writable system disk under /APPS. */
    unsigned int out = 0;
    if (name[0] == '/') {
        for (unsigned int i = 0; name[i]; ++i) {
            if (out + 1 >= 64) return BASIC_INVALID_FILENAME;
            path[out++] = name[i];
        }
    } else {
        static const char prefix[] = "/APPS/";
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

    if (save) {
        for (unsigned int i = 0; i < sizeof(array_file_buffer); ++i) array_file_buffer[i] = 0;
        array_file_buffer[0] = 'Z'; array_file_buffer[1] = 'X';
        array_file_buffer[2] = 'D'; array_file_buffer[3] = 'A';
        array_file_buffer[4] = 1;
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
        return zx_write_file(path, (const char *)array_file_buffer,
                             sizeof(array_file_buffer)) < 0
            ? BASIC_FILE_ERROR : BASIC_OK;
    }

    int size = zx_read_file(path, (char *)array_file_buffer, sizeof(array_file_buffer));
    if (size < 16 || array_file_buffer[0] != 'Z' || array_file_buffer[1] != 'X' ||
        array_file_buffer[2] != 'D' || array_file_buffer[3] != 'A' ||
        array_file_buffer[4] != 1 || array_file_buffer[5] != dimensions)
        return BASIC_FILE_ERROR;
    unsigned int elements = 1;
    for (unsigned int d = 0; d < dimensions; ++d) {
        unsigned int extent = array_file_buffer[6 + d * 2] |
            ((unsigned int)array_file_buffer[7 + d * 2] << 8);
        if (extent != numeric_array_extents[variable][d] || extent == 0 ||
            elements > BASIC_ARRAY_ELEMENTS / extent) return BASIC_FILE_ERROR;
        elements *= extent;
    }
    if (16 + elements * 8 > (unsigned int)size) return BASIC_FILE_ERROR;
    unsigned int offset = 16;
    for (unsigned int i = 0; i < elements; ++i) {
        unsigned long long value = 0;
        for (unsigned int byte = 0; byte < 8; ++byte)
            value |= (unsigned long long)array_file_buffer[offset++] << (byte * 8);
        if (save == 2) {
            if ((unsigned long long)numeric_arrays[variable][i] != value)
                return BASIC_FILE_ERROR;
        } else {
            numeric_arrays[variable][i] = (long long)value;
        }
    }
    return BASIC_OK;
}

static int find_line(unsigned int number) {
    unsigned int i = 0;
    while (i < program_count && program[i].number < number) ++i;
    return (int)i;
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
                int is_line_target = *then_body >= '0' && *then_body <= '9';
                for (const char *p = then_body; is_line_target && *p; ++p)
                    if (*p < '0' || *p > '9') is_line_target = 0;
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
                if (next_variable == variable) {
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
            int enters = step > 0 ? start <= limit : start >= limit;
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
            int repeat = loop->step > 0 ? value <= loop->limit : value >= loop->limit;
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
            pc = (unsigned int)destination;
            continue;
        }
        if (equal_text(execution[pc].text, "RETURN")) {
            if (return_depth == 0) {
                report_error(BASIC_RETURN_WITHOUT_GOSUB, (int)execution[pc].number);
                return;
            }
            pc = returns[--return_depth];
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
            continuation_valid = 1;
            report_stop(execution[pc].number);
            return;
        }
        if (equal_text(execution[pc].text, "RUN")) {
            for (unsigned int i = 0; i < BASIC_VARIABLES; ++i) {
                variable_set[i] = string_variable_set[i] = 0;
                string_array_set[i] = numeric_array_set[i] = 0;
            }
            loop_depth = 0;
            return_depth = 0;
            steps = 0;
            restore_data(0);
            pc = 0;
            continue;
        }
        if (equal_text(execution[pc].text, "END")) return;
        int jump;
        unsigned int target = 0;
        int error = execute_statement(execution[pc].text, &jump, &target);
        if (error != BASIC_OK) {
            report_error(error, (int)execution[pc].number);
            return;
        }
        if (jump == 2) {
            unsigned int source_line = execution[pc].number;
            do { ++pc; } while (pc < execution_count && execution[pc].number == source_line);
            continue;
        }
        if (jump) {
            int destination = find_execution_line(target);
            if ((unsigned int)destination >= execution_count) {
                report_error(BASIC_NO_SUCH_LINE, (int)execution[pc].number);
                return;
            }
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
    static const char help1[] = "LET PRINT INPUT IF GOTO GO TO GOSUB RETURN FOR NEXT STOP CONTINUE PAUSE";
    static const char help2[] = "BEEP RANDOMIZE DATA READ RESTORE DIM DEF FN LEN CODE CHR$ STR$ VAL RND";
    static const char help3[] = "INKEY$ LOAD SAVE PWD BORDER INK PAPER FLASH OVER CLS AT PLOT DRAW";
    static const char help4[] = "BREAK: CTRL+C CIRCLE POINT LIST RUN NEW EXIT";
    static const char syntax[] = "SYNTAX ERROR - TYPE HELP";
    static const char deleted[] = "LINE DELETED";
    char line[64];
    zx_write(banner, sizeof(banner) - 1);
    char startup_path[64];
    if (zx_basic_take_path(startup_path, sizeof(startup_path)) > 0) {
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
        } else if (command_argument(line, "LIST") != 0) {
            const char *argument = command_argument(line, "LIST");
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
