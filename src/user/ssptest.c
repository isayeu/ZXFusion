#include "zxos.h"

#define ARG_MAX 256
#define REPORT_MAX 64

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

__attribute__((noinline))
static void overflow_stack(void) {
    volatile unsigned char buffer[32];
    volatile unsigned int count = 41;
    for (unsigned int i = 0; i < count; ++i)
        buffer[i] = (unsigned char)(i * 7);
}

static void run_child(void) {
    overflow_stack();
    zx_exit_status(2);
}

void zx_main(void) {
    arguments_length = zx_get_argv(arguments, sizeof(arguments));
    char *mode = argument_at(1);
    if (mode && text_equal(mode, "child")) {
        run_child();
        zx_exit();
    }

    static const char child_args[] = "child\0\0";
    int pid = zx_spawn_args("/USR/BIN/SSPTEST.ELF", child_args, 0);
    zx_process_status status = {0};
    int waited = pid > 0 ? zx_wait(pid, &status) : -1;
    int canary_ok = pid > 0 && waited == pid &&
        status.kind == ZX_PROCESS_STATUS_EXITED && status.value == 1;

    static const char prefix[] = "CANARY=";
    unsigned int used = 0;
    for (unsigned int i = 0; prefix[i]; ++i) report[used++] = prefix[i];
    report[used++] = canary_ok ? '1' : '0';
    report[used++] = '\n';
    (void)zx_replace_file("/HOME/SSP.TXT", report, used);
    zx_exit();
}
