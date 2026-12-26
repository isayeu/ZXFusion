#include "zxos.h"

#define ARG_MAX 128
#define REPORT_MAX 128

typedef struct {
    unsigned int caps;
    int net_denied;
    int proc_denied;
    int fs_allowed;
    int app_denied;
} cap_result;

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
    int channel = handle_argument && handle_argument[0] ?
        handle_argument[0] - '0' : 0;
    if (channel <= 0) zx_exit_status(1);
    cap_result result;
    result.caps = zx_capabilities();
    result.net_denied = zx_net_poll() == -1;
    result.proc_denied =
        zx_spawn_args("/USR/BIN/HELLO.ELF", 0, 0) == -1;
    result.app_denied = zx_basic_open("/HOME/PROGRAM.BAS") == -1;
    zx_dir_entry entry;
    result.fs_allowed =
        zx_list_directory("/USR/BIN", &entry, 1) > 0;
    if (zx_channel_send(channel, &result, sizeof(result)) != 0)
        zx_exit_status(2);
    zx_exit_status(0);
}

static void run_parent(void) {
    int channel = zx_channel_create();
    int init_ok = channel > 0 && zx_capabilities() == ZX_CAP_ALL;
    int setchild_ok =
        init_ok && zx_set_child_capabilities(ZX_CAP_FS) == 0;
    int child_ok = 0;
    cap_result result = {0, 0, 0, 0, 0};
    if (setchild_ok) {
        char child_arguments[16];
        unsigned int child_length = 0;
        build_arguments(child_arguments, &child_length, "child", channel);
        int pid = zx_spawn_args("/USR/BIN/CAPTEST.ELF",
                                child_arguments, 0);
        zx_process_status status = {0};
        int waited = pid > 0 ? zx_wait(pid, &status) : -1;
        int received = pid > 0 ?
            zx_channel_receive(channel, &result, sizeof(result)) : -1;
        child_ok = pid > 0 && waited == pid &&
            status.kind == ZX_PROCESS_STATUS_EXITED &&
            status.value == 0 && received == (int)sizeof(result);
    }
    int caps_ok = child_ok && result.caps == ZX_CAP_FS;
    int denied_ok = child_ok && result.net_denied && result.proc_denied;
    int fs_ok = child_ok && result.fs_allowed;
    int app_ok = child_ok && result.app_denied;
    int parent_ok = init_ok && zx_capabilities() == ZX_CAP_ALL;
    int drop_ok = init_ok &&
        zx_drop_capability(ZX_CAP_NET) == 0 &&
        zx_capabilities() == (ZX_CAP_ALL & ~ZX_CAP_NET) &&
        zx_net_poll() == -1;
    int close_ok = channel > 0 && zx_channel_close(channel) == 0;

    unsigned int used = 0;
    append_result(&used, "INIT", init_ok);
    append_result(&used, "SETCHILD", setchild_ok);
    append_result(&used, "CHILD", child_ok);
    append_result(&used, "CAPS", caps_ok);
    append_result(&used, "DENIED", denied_ok);
    append_result(&used, "APP", app_ok);
    append_result(&used, "FS", fs_ok);
    append_result(&used, "PARENT", parent_ok);
    append_result(&used, "DROP", drop_ok);
    append_result(&used, "CLOSE", close_ok);
    (void)zx_replace_file("/HOME/CAP.TXT", report, used);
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
