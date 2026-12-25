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
    static const char exit7[] = "exit\0" "7\0";
    static const char exit9[] = "exit\0" "9\0";
    static const char sleep_args[] = "sleep\0";
    static const char app[] = "/USR/BIN/WAITTEST.ELF";
    zx_process_status status;

    int pid7 = zx_spawn_args(app, exit7, 0);
    int wait7 = pid7 > 0 ? zx_wait(pid7, &status) : -1;
    int exit7_ok = wait7 == pid7 &&
        status.kind == ZX_PROCESS_STATUS_EXITED && status.value == 7;

    int pid9 = zx_spawn_args(app, exit9, 0);
    int wait9 = pid9 > 0 ? zx_wait(0, &status) : -1;
    int any_ok = wait9 == pid9 &&
        status.kind == ZX_PROCESS_STATUS_EXITED && status.value == 9;

    int pid_sleep = zx_spawn_args(app, sleep_args, 0);
    if (pid_sleep > 0) (void)zx_sleep(20);
    int kill_ok = pid_sleep > 0 && zx_kill(pid_sleep) == 0;
    int wait_sleep = pid_sleep > 0 ? zx_wait(pid_sleep, &status) : -1;
    int kill_status_ok = wait_sleep == pid_sleep &&
        status.kind == ZX_PROCESS_STATUS_KILLED;
    int bad_wait_ok = zx_wait(0x7fffffff, &status) == -1;

    unsigned int used = 0;
    append_result(&used, "EXIT7", exit7_ok);
    append_result(&used, "ANY", any_ok);
    append_result(&used, "KILL", kill_ok);
    append_result(&used, "KILLSTATUS", kill_status_ok);
    append_result(&used, "BADWAIT", bad_wait_ok);
    (void)zx_replace_file("/HOME/WAIT.TXT", report, used);
    zx_exit();
}

void zx_main(void) {
    int length = zx_get_argv(arguments, sizeof(arguments));
    char *mode = 0;
    if (length > 0 &&
        argument_at(arguments, (unsigned int)length, 1, &mode)) {
        if (text_equal(mode, "exit")) {
            char *value = 0;
            if (argument_at(arguments, (unsigned int)length, 2, &value) &&
                value[0] >= '0' && value[0] <= '9')
                zx_exit_status(value[0] - '0');
            zx_exit_status(2);
        }
        if (text_equal(mode, "sleep")) {
            for (;;) (void)zx_sleep(1000);
        }
    }
    run_parent();
    zx_exit();
}
