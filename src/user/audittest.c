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
                            const char *mode) {
    *length = 0;
    while (*mode) buffer[(*length)++] = *mode++;
    buffer[(*length)++] = '\0';
    buffer[(*length)++] = '\0';
}

static void run_child(void) {
    zx_audit_entry entry;
    if (zx_audit_read(&entry, 1) != -1) zx_exit_status(1);
    zx_exit_status(0);
}

static void run_parent(void) {
    int initial_ok = zx_capabilities() == ZX_CAP_ALL;
    int child_caps_ok =
        zx_set_child_capabilities(ZX_CAP_FS) == 0;

    int close_ok = 1;
    int channel = zx_channel_create();
    int pipe_handles[2] = {0, 0};
    if (channel > 0 && zx_pipe_create(pipe_handles) == 0) {
        int restricted =
            zx_handle_restrict(ZX_HANDLE_PIPE, pipe_handles[1],
                               ZX_RIGHT_WRITE) == 0;
        zx_handle_info info;
        info.type = ZX_HANDLE_PIPE;
        info.handle = pipe_handles[1];
        info.rights = ZX_RIGHT_WRITE;
        int sent = restricted &&
            zx_channel_send_handle(channel, "p", 1, &info) == 0;
        char data[4];
        zx_handle_info received = {0, 0, 0};
        int got = sent ?
            zx_channel_receive_handle(channel, data, sizeof(data),
                                      &received) : -1;
        if (received.handle > 0)
            close_ok = close_ok && zx_pipe_close(received.handle) == 0;
        if (pipe_handles[1] > 0)
            close_ok = close_ok && zx_pipe_close(pipe_handles[1]) == 0;
        if (pipe_handles[0] > 0)
            close_ok = close_ok && zx_pipe_close(pipe_handles[0]) == 0;
        (void)got;
    }
    if (channel > 0)
        close_ok = close_ok && zx_channel_close(channel) == 0;

    unsigned int parent_pid = (unsigned int)zx_get_pid();
    char child_arguments[16];
    unsigned int child_length = 0;
    build_arguments(child_arguments, &child_length, "child");
    int child_pid = zx_spawn_args("/USR/BIN/AUDTEST.ELF",
                                  child_arguments, 0);
    zx_process_status status = {0};
    int waited = child_pid > 0 ? zx_wait(child_pid, &status) : -1;
    int child_ok = child_pid > 0 && waited == child_pid &&
        status.kind == ZX_PROCESS_STATUS_EXITED && status.value == 0;
    int drop_ok = zx_drop_capability(ZX_CAP_NET) == 0 &&
        zx_capabilities() == (ZX_CAP_ALL & ~ZX_CAP_NET);

    static zx_audit_entry entries[ZX_AUDIT_CAPACITY];
    int read_count = zx_audit_read(entries, ZX_AUDIT_CAPACITY);
    int child_event = 0;
    int restrict_event = 0;
    int transfer_event = 0;
    int spawn_event = 0;
    int exit_event = 0;
    int drop_event = 0;
    for (int i = 0; i < read_count; ++i) {
        const zx_audit_entry *entry = &entries[i];
        if (entry->type == ZX_AUDIT_CHILD_CAPABILITIES &&
            entry->value == ZX_CAP_FS)
            child_event = 1;
        if (entry->type == ZX_AUDIT_HANDLE_RESTRICT &&
            (entry->value >> 32) == ZX_HANDLE_PIPE &&
            (entry->value & 0xffffULL) == ZX_RIGHT_WRITE)
            restrict_event = 1;
        if (entry->type == ZX_AUDIT_HANDLE_TRANSFER &&
            (entry->value >> 32) == ZX_HANDLE_PIPE &&
            (entry->value & 0xffffULL) == ZX_RIGHT_WRITE)
            transfer_event = 1;
        if (entry->type == ZX_AUDIT_PROCESS_SPAWN &&
            entry->pid == (unsigned int)child_pid &&
            entry->value == parent_pid)
            spawn_event = 1;
        if (entry->type == ZX_AUDIT_PROCESS_EXIT &&
            entry->pid == (unsigned int)child_pid &&
            (entry->value & 0xffffffffULL) == 0)
            exit_event = 1;
        if (entry->type == ZX_AUDIT_CAPABILITY_DROP &&
            entry->value == ZX_CAP_NET)
            drop_event = 1;
    }
    int read_ok = read_count > 0;
    int audit_ok = child_event && restrict_event && transfer_event &&
        spawn_event && exit_event && drop_event;
    (void)audit_ok;

    unsigned int used = 0;
    append_result(&used, "INIT", initial_ok);
    append_result(&used, "CHILD", child_caps_ok && child_ok);
    append_result(&used, "RESTRICT", restrict_event);
    append_result(&used, "TRANSFER", transfer_event);
    append_result(&used, "SPAWN", spawn_event);
    append_result(&used, "EXIT", exit_event);
    append_result(&used, "DROP", drop_ok && drop_event);
    append_result(&used, "READ", read_ok);
    append_result(&used, "CLOSE", close_ok);
    (void)zx_replace_file("/HOME/AUDIT.TXT", report, used);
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
