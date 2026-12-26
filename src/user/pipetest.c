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

static void run_reader(void) {
    char *handle_argument = argument_at(2);
    int handle = handle_argument && handle_argument[0] ?
        handle_argument[0] - '0' : 0;
    if (handle <= 0) zx_exit_status(1);
    char data[16];
    unsigned int total = 0;
    for (unsigned int tries = 0; tries < 1000 && total < 4; ++tries) {
        int received = zx_pipe_read(handle, data + total,
                                    sizeof(data) - total);
        if (received > 0) total += (unsigned int)received;
        else if (received == 0) (void)zx_sleep(1);
        else zx_exit_status(2);
    }
    if (total != 4 || data[0] != 'k' || data[1] != 'i' ||
        data[2] != 'd' || data[3] != '!')
        zx_exit_status(3);
    if (zx_pipe_read(handle, data, sizeof(data)) != -2)
        zx_exit_status(4);
    zx_exit_status(0);
}

static void run_writer(void) {
    char *handle_argument = argument_at(2);
    int handle = handle_argument && handle_argument[0] ?
        handle_argument[0] - '0' : 0;
    if (handle <= 0) zx_exit_status(1);
    (void)zx_sleep(5);
    if (zx_pipe_write(handle, "wake", 4) != 4) zx_exit_status(2);
    zx_exit_status(0);
}

static void run_parent(void) {
    int create_ok = 0;
    int write_ok = 0;
    int read_ok = 0;
    int eof_ok = 0;
    int inherit_ok = 0;
    int close_ok = 0;
    int wait_ok = 0;
    int handles[2] = {0, 0};

    if (zx_pipe_create(handles) == 0 && handles[0] > 0 &&
        handles[1] > 0) {
        create_ok = 1;
        write_ok = zx_pipe_write(handles[1], "pipe", 4) == 4;
        char data[16];
        int received = zx_pipe_read(handles[0], data, sizeof(data));
        read_ok = received == 4 && data[0] == 'p' && data[1] == 'i' &&
            data[2] == 'p' && data[3] == 'e';
        int closed_write = zx_pipe_close(handles[1]) == 0;
        eof_ok = closed_write &&
            zx_pipe_read(handles[0], data, sizeof(data)) == -2;
        close_ok = zx_pipe_close(handles[0]) == 0;

        int child_handles[2] = {0, 0};
        if (zx_pipe_create(child_handles) == 0) {
            int sent = zx_pipe_write(child_handles[1], "kid!", 4) == 4;
            int closed_child_write = zx_pipe_close(child_handles[1]) == 0;
            char child_arguments[16];
            unsigned int child_length = 0;
            build_arguments(child_arguments, &child_length, "reader",
                            child_handles[0]);
            int pid = zx_spawn_args("/USR/BIN/PIPETEST.ELF",
                                    child_arguments, 0);
            zx_process_status status = {0};
            int waited = pid > 0 ? zx_wait(pid, &status) : -1;
            inherit_ok = sent && closed_child_write && pid > 0 &&
                waited == pid &&
                status.kind == ZX_PROCESS_STATUS_EXITED &&
                status.value == 0;
            (void)zx_pipe_close(child_handles[0]);
        }
    }

    int wait_handles[2] = {0, 0};
    if (zx_pipe_create(wait_handles) == 0 && wait_handles[0] > 0 &&
        wait_handles[1] > 0) {
        int timeout_ok = zx_pipe_wait(wait_handles[0], 2) == 0;
        char wait_arguments[16];
        unsigned int wait_length = 0;
        build_arguments(wait_arguments, &wait_length, "writer",
                        wait_handles[1]);
        int pid = zx_spawn_args("/USR/BIN/PIPETEST.ELF",
                                wait_arguments, 0);
        int ready = pid > 0 ? zx_pipe_wait(wait_handles[0], 100) : -2;
        char data[16];
        int received = zx_pipe_read(wait_handles[0], data, sizeof(data));
        zx_process_status status = {0};
        int waited = pid > 0 ? zx_wait(pid, &status) : -1;
        wait_ok = timeout_ok && pid > 0 && ready == 1 && received == 4 &&
            data[0] == 'w' && data[1] == 'a' && data[2] == 'k' &&
            data[3] == 'e' && waited == pid &&
            status.kind == ZX_PROCESS_STATUS_EXITED && status.value == 0;
        close_ok = close_ok &&
            zx_pipe_close(wait_handles[1]) == 0 &&
            zx_pipe_close(wait_handles[0]) == 0;
    }

    unsigned int used = 0;
    append_result(&used, "CREATE", create_ok);
    append_result(&used, "WRITE", write_ok);
    append_result(&used, "READ", read_ok);
    append_result(&used, "EOF", eof_ok);
    append_result(&used, "INHERIT", inherit_ok);
    append_result(&used, "WAIT", wait_ok);
    append_result(&used, "CLOSE", close_ok);
    (void)zx_replace_file("/HOME/PIPE.TXT", report, used);
    zx_exit();
}

void zx_main(void) {
    arguments_length = zx_get_argv(arguments, sizeof(arguments));
    char *mode = argument_at(1);
    if (mode && (text_equal(mode, "reader") || text_equal(mode, "writer"))) {
        if (text_equal(mode, "reader")) run_reader();
        else run_writer();
        zx_exit();
    }
    run_parent();
    zx_exit();
}
