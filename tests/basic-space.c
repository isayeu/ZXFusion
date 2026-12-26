/* Exercise the original SPACE10.TAP through its initialization and first
 * game loop. The host keyboard is idle; stop at a deterministic statement
 * budget before the source program's own later uninitialized-string path. */
#define main basic_numeric_regressions
#include "basic-numeric.c"
#undef main

static unsigned int checks;
static int space_break(void) { return ++checks > 700; }

int main(int argc, char **argv) {
    const char *path = argc > 1 ? argv[1] : "external/vdisk/SPACE10.TAP";
    FILE *file = fopen(path, "rb");
    if (!file) { perror(path); return 1; }
    static unsigned char tape[4096];
    test_file_size = (unsigned int)fread(tape, 1, sizeof(tape), file);
    int extra = fgetc(file), failed = ferror(file);
    fclose(file);
    if (failed || extra != EOF || !test_file_size) return 1;
    test_file_data = tape;
    test_break_hook = space_break;
    if (load_program("\"SPACE10.TAP\"") != BASIC_OK ||
        program_count != 10 || program[0].number != 0) {
        fputs("SPACE10 TAP import failed\n", stderr);
        return 1;
    }
    test_output_length = 0;
    test_output[0] = '\0';
    basic_random_seed(1);
    run_program(0);
    if (checks != 701 || strstr(test_output, "?BREAK") == NULL ||
        basic_ram[65024] != 65 || graphics_default_attribute != 6) {
        fprintf(stderr, "SPACE10 initialization/loop failed: checks=%u "
                "font=%u attr=%u output=%s\n", checks, basic_ram[65024],
                graphics_default_attribute, test_output);
        return 1;
    }
    puts("Original SPACE10 TAP: initialization and game loop reached");
    return 0;
}
