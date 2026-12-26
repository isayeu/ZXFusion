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

static void run_child(void) {
    char *handle_argument = argument_at(2);
    int handle = handle_argument && handle_argument[0] ?
        handle_argument[0] - '0' : 0;
    if (handle <= 0) zx_exit_status(1);
    unsigned char *mapping = (unsigned char *)zx_shm_map(handle);
    if (!mapping) zx_exit_status(2);
    if (mapping[0] != 's') zx_exit_status(3);
    mapping[0] = 'x';
    zx_exit_status(4);
}

static void run_parent(void) {
    int channel_ok = 0;
    int pipe_ok = 0;
    int map_ok = 0;
    int readonly_ok = 0;
    int deny_ok = 0;
    int close_ok = 1;

    int channel = zx_channel_create();
    if (channel > 0 && zx_channel_send(channel, "c", 1) == 0 &&
        zx_handle_restrict(ZX_HANDLE_CHANNEL, channel,
                           ZX_RIGHT_RECEIVE) == 0) {
        char data[4];
        int received = zx_channel_receive(channel, data, sizeof(data));
        int send_denied = zx_channel_send(channel, "x", 1) == -1;
        int wait_denied = zx_channel_wait(channel, 0) == -1;
        int regrant_denied =
            zx_handle_restrict(ZX_HANDLE_CHANNEL, channel,
                               ZX_RIGHT_CHANNEL) == -1;
        channel_ok = received == 1 && data[0] == 'c' &&
            send_denied && wait_denied && regrant_denied;
    }
    if (channel > 0)
        close_ok = close_ok && zx_channel_close(channel) == 0;

    int handles[2] = {0, 0};
    if (zx_pipe_create(handles) == 0) {
        int prewrite = zx_pipe_write(handles[1], "p", 1) == 1;
        int read_restricted =
            zx_handle_restrict(ZX_HANDLE_PIPE, handles[0],
                               ZX_RIGHT_READ) == 0;
        int write_restricted =
            zx_handle_restrict(ZX_HANDLE_PIPE, handles[1],
                               ZX_RIGHT_WRITE) == 0;
        int postwrite = zx_pipe_write(handles[1], "q", 1) == 1;
        char data[4];
        int received = zx_pipe_read(handles[0], data, sizeof(data));
        int wait_denied =
            zx_pipe_wait(handles[0], 0) == -1 &&
            zx_pipe_wait(handles[1], 0) == -1;
        pipe_ok = prewrite && read_restricted && write_restricted &&
            postwrite && received == 2 && data[0] == 'p' &&
            data[1] == 'q' && wait_denied;
    }
    if (handles[0] > 0)
        close_ok = close_ok && zx_pipe_close(handles[0]) == 0;
    if (handles[1] > 0)
        close_ok = close_ok && zx_pipe_close(handles[1]) == 0;

    int shm = zx_shm_create(4096);
    unsigned char *mapping = shm > 0 ?
        (unsigned char *)zx_shm_map(shm) : 0;
    int shm_setup = mapping != 0;
    if (mapping) mapping[0] = 's';
    if (shm > 0) close_ok = close_ok && zx_shm_unmap(shm) == 0;
    int restricted =
        shm > 0 &&
        zx_handle_restrict(ZX_HANDLE_SHM, shm, ZX_RIGHT_MAP) == 0;
    mapping = restricted ? (unsigned char *)zx_shm_map(shm) : 0;
    map_ok = shm_setup && restricted && mapping && mapping[0] == 's';

    int child_fault = 0;
    if (mapping) {
        char child_arguments[16];
        unsigned int child_length = 0;
        build_arguments(child_arguments, &child_length, "child", shm);
        int pid = zx_spawn_args("/USR/BIN/RTTEST.ELF", child_arguments, 0);
        zx_process_status status = {0};
        int waited = pid > 0 ? zx_wait(pid, &status) : -1;
        child_fault = pid > 0 && waited == pid &&
            status.kind == ZX_PROCESS_STATUS_FAULTED;
    }
    readonly_ok = map_ok && child_fault;

    int denied = zx_shm_create(4096);
    int denied_ok = denied > 0 &&
        zx_handle_restrict(ZX_HANDLE_SHM, denied, 0) == 0 &&
        zx_shm_map(denied) == 0;
    deny_ok = denied_ok;
    if (shm > 0) {
        close_ok = close_ok && zx_shm_unmap(shm) == 0;
        close_ok = close_ok && zx_shm_close(shm) == 0;
    }
    if (denied > 0)
        close_ok = close_ok && zx_shm_close(denied) == 0;

    unsigned int used = 0;
    append_result(&used, "CHANNEL", channel_ok);
    append_result(&used, "PIPE", pipe_ok);
    append_result(&used, "MAP", map_ok);
    append_result(&used, "RO", readonly_ok);
    append_result(&used, "DENY", deny_ok);
    append_result(&used, "CLOSE", close_ok);
    (void)zx_replace_file("/HOME/RIGHTS.TXT", report, used);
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
