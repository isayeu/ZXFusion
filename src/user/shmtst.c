#include "zxos.h"

#define ARG_MAX 128
#define REPORT_MAX 128

static char arguments[ARG_MAX];
static char report[REPORT_MAX];
static int arguments_length;

static int text_equal(const char *left, const char *right) {
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static char *argument_at(unsigned int wanted) {
    unsigned int offset = 0;
    while (offset + 1 < (unsigned int)arguments_length) {
        char *string = arguments + offset;
        if (wanted == 0) return string;
        --wanted;
        unsigned int length = 0;
        while (offset + length < (unsigned int)arguments_length &&
               string[length]) ++length;
        if (offset + length >= (unsigned int)arguments_length) break;
        offset += length + 1;
    }
    return 0;
}

static unsigned int append_text(unsigned int offset, const char *text) {
    while (*text && offset + 1 < sizeof(report))
        report[offset++] = *text++;
    return offset;
}

static unsigned int append_digit(unsigned int offset, int value) {
    if (offset + 1 < sizeof(report))
        report[offset++] = value ? '1' : '0';
    return offset;
}

static void append_result(unsigned int *offset, const char *name, int value) {
    *offset = append_text(*offset, name);
    *offset = append_text(*offset, "=");
    *offset = append_digit(*offset, value);
    *offset = append_text(*offset, "\n");
}

static void build_arguments(char *buffer, unsigned int *length,
                            const char *mode, int handle) {
    *length = 0;
    while (*mode) buffer[(*length)++] = *mode++;
    buffer[(*length)++] = '\0';
    buffer[(*length)++] = (char)('0' + handle);
    buffer[(*length)++] = '\0';
    buffer[(*length)++] = '\0';
}

static int starts_with_parent(const unsigned char *data) {
    return data[0] == 'p' && data[1] == 'a' && data[2] == 'r' &&
        data[3] == 'e' && data[4] == 'n' && data[5] == 't';
}

static void run_child(void) {
    char *handle_argument = argument_at(2);
    int handle = handle_argument && handle_argument[0] ?
        handle_argument[0] - '0' : 0;
    if (handle <= 0) zx_exit_status(1);
    unsigned char *mapping = (unsigned char *)zx_shm_map(handle);
    if (!mapping) zx_exit_status(2);
    if (!starts_with_parent(mapping) || mapping[4096] != 0x5A)
        zx_exit_status(3);
    mapping[0] = 'c';
    mapping[1] = 'h';
    mapping[2] = 'i';
    mapping[3] = 'l';
    mapping[4] = 'd';
    mapping[5] = '\0';
    mapping[4096] = 0xA5;
    zx_exit_status(0);
}

static void run_parent(void) {
    int handle = zx_shm_create(8192);
    int create_ok = handle > 0;
    unsigned char *mapping = create_ok ?
        (unsigned char *)zx_shm_map(handle) : 0;
    int map_ok = mapping != 0;
    int zero_ok = map_ok;
    if (map_ok) {
        for (unsigned int i = 0; i < 8192; ++i)
            if (mapping[i] != 0) zero_ok = 0;
    }
    int write_ok = map_ok && zero_ok;
    if (write_ok) {
        mapping[0] = 'p';
        mapping[1] = 'a';
        mapping[2] = 'r';
        mapping[3] = 'e';
        mapping[4] = 'n';
        mapping[5] = 't';
        mapping[4096] = 0x5A;
    }

    int inherit_ok = 0;
    int shared_ok = 0;
    if (write_ok) {
        char child_arguments[16];
        unsigned int child_length = 0;
        build_arguments(child_arguments, &child_length, "child", handle);
        int pid = zx_spawn_args("/USR/BIN/SHMTEST.ELF", child_arguments, 0);
        zx_process_status status = {0};
        int waited = pid > 0 ? zx_wait(pid, &status) : -1;
        inherit_ok = pid > 0 && waited == pid &&
            status.kind == ZX_PROCESS_STATUS_EXITED && status.value == 0;
        shared_ok = mapping[0] == 'c' && mapping[1] == 'h' &&
            mapping[2] == 'i' && mapping[3] == 'l' &&
            mapping[4] == 'd' && mapping[5] == '\0' &&
            mapping[4096] == 0xA5;
    }

    int unmap_ok = 0;
    int remap_ok = 0;
    if (map_ok) {
        unmap_ok = zx_shm_unmap(handle) == 0;
        unsigned char *remapped =
            unmap_ok ? (unsigned char *)zx_shm_map(handle) : 0;
        remap_ok = remapped != 0 && remapped[0] == 'c' &&
            remapped[1] == 'h' && remapped[2] == 'i' &&
            remapped[3] == 'l' && remapped[4] == 'd' &&
            remapped[4096] == 0xA5;
    }
    int close_ok = create_ok && zx_shm_close(handle) == 0;

    unsigned int used = 0;
    append_result(&used, "CREATE", create_ok);
    append_result(&used, "MAP", map_ok);
    append_result(&used, "ZERO", zero_ok);
    append_result(&used, "WRITE", write_ok);
    append_result(&used, "INHERIT", inherit_ok);
    append_result(&used, "SHARED", shared_ok);
    append_result(&used, "UNMAP", unmap_ok && remap_ok);
    append_result(&used, "CLOSE", close_ok);
    (void)zx_replace_file("/HOME/SHM.TXT", report, used);
    zx_exit();
}

void zx_main(void) {
    arguments_length = zx_get_argv(arguments, sizeof(arguments));
    char *mode = argument_at(1);
    if (mode && text_equal(mode, "child")) {
        run_child();
        zx_exit();
    }
    run_parent();
    zx_exit();
}
