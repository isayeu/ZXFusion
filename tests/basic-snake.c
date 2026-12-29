/* Optional integration test against the original, unmodified Snake10 TAP.
   Reuse the syscall display model, but run the complete loaded program. */
#define main basic_numeric_regressions
#include "basic-numeric.c"
#undef main

static unsigned int checks;
static int scenario;

static int snake_key(void) {
    if (scenario == 0) return -1;
    if (scenario == 1) return 'q';
    long long head = fixed_round(numeric_variables['H' - 'A'].fixed) - 22528;
    long long food_row = fixed_round(numeric_variables['P' - 'A'].fixed);
    long long food_column = fixed_round(numeric_variables['C' - 'A'].fixed);
    if (head / 32 != food_row) return head / 32 > food_row ? 'q' : 'a';
    return head % 32 > food_column ? 'o' : 'p';
}

static int snake_break(void) {
    return ++checks > 5000 ||
        (scenario == 2 && variable_set['S' - 'A'] &&
         fixed_round(numeric_variables['S' - 'A'].fixed) >= 10);
}

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "external/vdisk/SNAKE10.TAP";
    FILE *file = fopen(path, "rb");
    if (!file) { perror(path); return 1; }
    static unsigned char tape[4096];
    test_file_size = (unsigned int)fread(tape, 1, sizeof(tape), file);
    int extra = fgetc(file), failed = ferror(file);
    fclose(file);
    if (failed || extra != EOF || !test_file_size) return 1;
    test_file_data = tape;
    test_inkey_hook = snake_key;
    test_break_hook = snake_break;
    for (int mode = 0; mode < 2; ++mode) {
        for (scenario = 0; scenario < 3; ++scenario) {
            if (load_program("\"SNAKE10.TAP\"") != BASIC_OK) return 1;
            graphics_enabled = mode;
            graphics_ink = 0; graphics_paper = 7;
            graphics_bright = graphics_flash = graphics_over = graphics_inverse = 0;
            /* Repeat without resetting colors: the game leaves PAPER 8 set. */
            for (int repeat = 0; repeat < 2; ++repeat) {
                checks = test_output_length = 0;
                test_output[0] = '\0';
                basic_random_seed(1);
                run_program(0);
                long long head = fixed_round(numeric_variables['H' - 'A'].fixed);
                long long collision = fixed_round(numeric_variables['Z' - 'A'].fixed);
                long long score = fixed_round(numeric_variables['S' - 'A'].fixed);
                int ok = checks <= 5000;
                /* The board must keep its black cells and its surrounding
                   paper after RUN, including with PAPER 8 left permanent. */
                unsigned int black_cells = 0;
                for (unsigned int row = 2; row <= 20; ++row)
                    for (unsigned int column = 1; column <= 19; ++column)
                        black_cells += test_attributes[row * 32 + column] == 0;
                ok &= black_cells >= 300 && test_attributes[0 * 32 + 30] == 56;
                if (scenario < 2)
                    ok &= !test_output_length && collision == 56 &&
                        head == (scenario == 0 ? 22836 : 22570);
                else
                    ok &= score == 10 && strstr(test_output, "?BREAK") != NULL;
                if (!ok) {
                    fprintf(stderr, "Snake mode=%d scenario=%d repeat=%d: "
                        "H=%lld Z=%lld score=%lld checks=%u black=%u paper=%u output=%s\n",
                        mode, scenario, repeat, head, collision, score, checks,
                        black_cells, test_attributes[0 * 32 + 30], test_output);
                    return 1;
                }
            }
        }
    }
    puts("Original Snake10 TAP: walls, controls, food, repeated RUN; both display modes OK");
    return 0;
}
