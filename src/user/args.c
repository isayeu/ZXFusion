#include "zxos.h"

#define ARGS_BUFFER_MAX 256
#define ARGS_OUTPUT_MAX 1024

static char argument_buffer[ARGS_BUFFER_MAX];
static char environment_buffer[ARGS_BUFFER_MAX];
static char output[ARGS_OUTPUT_MAX];
static unsigned int output_length;

static void append_text(const char *text) {
    while (*text && output_length + 1 < ARGS_OUTPUT_MAX)
        output[output_length++] = *text++;
}

static void append_vector(const char *buffer, unsigned int length,
                          const char *heading) {
    append_text(heading);
    append_text("\n");
    unsigned int offset = 0;
    while (offset + 1 < length) {
        const char *string = buffer + offset;
        unsigned int string_length = 0;
        while (offset + string_length < length && string[string_length])
            ++string_length;
        if (!string_length) break;
        for (unsigned int i = 0; i < string_length; ++i) {
            if (output_length + 1 >= ARGS_OUTPUT_MAX) break;
            output[output_length++] = string[i];
        }
        if (output_length + 1 < ARGS_OUTPUT_MAX)
            output[output_length++] = '\n';
        offset += string_length + 1;
    }
}

void zx_main(void) {
    int argument_length = zx_get_argv(argument_buffer, sizeof(argument_buffer));
    int environment_length = zx_get_env(environment_buffer,
                                         sizeof(environment_buffer));
    if (argument_length < 0 || environment_length < 0) {
        static const char error[] = "ARGS.ELF: ARGV/ENV FAILED\n";
        zx_write(error, sizeof(error) - 1);
        return;
    }
    output_length = 0;
    append_vector(argument_buffer, (unsigned int)argument_length, "ARGV:");
    append_vector(environment_buffer, (unsigned int)environment_length, "ENV:");
    if (zx_replace_file("/HOME/ARGS.TXT", output, output_length) < 0) {
        static const char error[] = "ARGS.ELF: WRITE FAILED\n";
        zx_write(error, sizeof(error) - 1);
        return;
    }
    static const char ok[] = "ARGS.ELF: ARGS.TXT WRITTEN\n";
    zx_write(ok, sizeof(ok) - 1);
}
