#include "zxos.h"

#define ARG_MAX 256
#define REPORT_MAX 128

static char arguments[ARG_MAX];
static char report[REPORT_MAX];

static int text_equal(const char *left, const char *right) {
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static int argument_at(char *buffer, unsigned int length, unsigned int index,
                       char **result) {
    unsigned int offset = 0;
    while (offset + 1 < length) {
        char *string = buffer + offset;
        unsigned int string_length = 0;
        while (offset + string_length < length && string[string_length])
            ++string_length;
        if (!string_length) break;
        if (index == 0) {
            *result = string;
            return 1;
        }
        --index;
        offset += string_length + 1;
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

static void run_parent(void) {
    static const char report_args[] = "report\0";
    static const char sleep_args[] = "sleep-report\0";
    static const char app[] = "/USR/BIN/PRIOTEST.ELF";
    zx_process_status status;

    int default_ok = zx_get_priority(0) == 0;
    int self_ok = zx_set_priority(0, 4) == 0 && zx_get_priority(0) == 4;

    int pid_report = zx_spawn_args(app, report_args, 0);
    int wait_report = pid_report > 0 ? zx_wait(pid_report, &status) : -1;
    int inherit_ok = wait_report == pid_report &&
        status.kind == ZX_PROCESS_STATUS_EXITED && status.value == 4;

    int pid_child = zx_spawn_args(app, sleep_args, 0);
    int set_child = pid_child > 0 &&
        zx_set_priority(pid_child, 7) == 0;
    int get_child = pid_child > 0 && zx_get_priority(pid_child) == 7;
    int wait_child = pid_child > 0 ? zx_wait(pid_child, &status) : -1;
    int child_ok = wait_child == pid_child && set_child && get_child &&
        status.kind == ZX_PROCESS_STATUS_EXITED && status.value == 7;

    int invalid_ok = zx_set_priority(0, ZX_PRIORITY_MAX + 1) == -1 &&
        zx_set_priority(0, -1) == -1 &&
        zx_get_priority(0x7fffffff) == -1 &&
        zx_set_priority(0x7fffffff, 1) == -1;

    unsigned int used = 0;
    append_result(&used, "DEFAULT", default_ok);
    append_result(&used, "SELF", self_ok);
    append_result(&used, "INHERIT", inherit_ok);
    append_result(&used, "CHILD", child_ok);
    append_result(&used, "INVALID", invalid_ok);
    (void)zx_replace_file("/HOME/PRIO.TXT", report, used);
    zx_exit();
}

void zx_main(void) {
    int length = zx_get_argv(arguments, sizeof(arguments));
    char *mode = 0;
    if (length > 0 &&
        argument_at(arguments, (unsigned int)length, 1, &mode)) {
        if (text_equal(mode, "report"))
            zx_exit_status(zx_get_priority(0));
        if (text_equal(mode, "sleep-report")) {
            (void)zx_sleep(20);
            zx_exit_status(zx_get_priority(0));
        }
    }
    run_parent();
    zx_exit();
}
