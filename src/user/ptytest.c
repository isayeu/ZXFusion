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

static int contains(const char *buffer, unsigned int length,
                    const char *needle) {
    unsigned int needle_length = 0;
    while (needle[needle_length]) ++needle_length;
    if (!needle_length || length < needle_length) return 0;
    for (unsigned int i = 0; i + needle_length <= length; ++i) {
        unsigned int j = 0;
        while (j < needle_length && buffer[i + j] == needle[j]) ++j;
        if (j == needle_length) return 1;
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
    unsigned int terminal = 0;
    int created = zx_pty_create();
    if (created > 0) terminal = (unsigned int)created;

    static const char child_args[] = "child\0";
    static const char app[] = "/USR/BIN/PTYTEST.ELF";
    int pid = created > 0 ?
        zx_spawn_pty_args(app, terminal, child_args, 0) : -1;

    char output[128];
    unsigned int used = 0;
    int saw_ready = 0;
    for (unsigned int tries = 0; tries < 2000 && created > 0; ++tries) {
        unsigned char buffer[32];
        int count = zx_pty_read(terminal, buffer, sizeof(buffer));
        if (count > 0) {
            for (int i = 0; i < count && used + 1 < sizeof(output); ++i)
                output[used++] = (char)buffer[i];
            if (contains(output, used, "CHILD-READY")) {
                saw_ready = 1;
                break;
            }
        } else if (count == -2) {
            break;
        } else {
            (void)zx_sleep(1);
        }
    }
    int input_ok = saw_ready &&
        zx_pty_write(terminal, (const unsigned char *)"Q", 1) == 1;

    zx_process_status status;
    int waited = pid > 0 ? zx_wait(pid, &status) : -1;
    int wait_ok = waited == pid &&
        status.kind == ZX_PROCESS_STATUS_EXITED && status.value == 7;
    int closed = created > 0 && zx_pty_close(terminal) == 0;

    unsigned int report_length = 0;
    append_result(&report_length, "CREATE", created > 0);
    append_result(&report_length, "OUTPUT", saw_ready);
    append_result(&report_length, "INPUT", input_ok);
    append_result(&report_length, "WAIT", wait_ok);
    append_result(&report_length, "CLOSE", closed);
    (void)zx_replace_file("/HOME/PTY.TXT", report, report_length);
    zx_exit();
}

void zx_main(void) {
    int length = zx_get_argv(arguments, sizeof(arguments));
    char *mode = 0;
    if (length > 0 &&
        argument_at(arguments, (unsigned int)length, 1, &mode) &&
        text_equal(mode, "child")) {
        static const char ready[] = "CHILD-READY";
        (void)zx_write(ready, sizeof(ready) - 1);
        for (unsigned int tries = 0; tries < 2000; ++tries) {
            int key = zx_get_key();
            if (key == 'Q') zx_exit_status(7);
            if (key != 0) zx_exit_status(1);
            (void)zx_sleep(1);
        }
        zx_exit_status(2);
    }
    run_parent();
    zx_exit();
}
