#include "zxos.h"

#define ARG_MAX 256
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

static void run_child(const char *mode) {
    char *handle_argument = argument_at(2);
    int handle = handle_argument && handle_argument[0] ?
        handle_argument[0] - '0' : 0;
    if (handle <= 0) zx_exit_status(1);

    if (text_equal(mode, "sender")) {
        (void)zx_sleep(5);
        if (zx_channel_send(handle, "any", 3) == 0) zx_exit_status(0);
        zx_exit_status(7);
    }

    if (text_equal(mode, "timeout")) {
        if (zx_channel_wait(handle, 2) == 0) zx_exit_status(0);
        zx_exit_status(6);
    }

    if (zx_channel_wait(handle, ZX_CHANNEL_WAIT_FOREVER) != 1)
        zx_exit_status(5);

    for (unsigned int tries = 0; tries < 2000; ++tries) {
        char message[16];
        int received = zx_channel_receive(handle, message, sizeof(message));
        if (received == 4 && message[0] == 'p' && message[1] == 'i' &&
            message[2] == 'n' && message[3] == 'g') {
            if (zx_channel_send(handle, "pong", 4) == 0)
                zx_exit_status(0);
            zx_exit_status(2);
        }
        if (received < 0) zx_exit_status(3);
        if (received > 0) zx_exit_status(4);
        (void)zx_sleep(1);
    }
    zx_exit_status(5);
}

static void run_parent(void) {
    int channel = zx_channel_create();
    int send_ok = 0;
    int wait_ok = 0;
    int receive_ok = 0;
    int timeout_ok = 0;
    int select_ok = 0;
    int any_ok = 0;

    if (channel > 0) {
        char child_arguments[16];
        unsigned int child_length = 0;
        build_arguments(child_arguments, &child_length, "child", channel);
        int pid = zx_spawn_args("/USR/BIN/IPCTEST.ELF", child_arguments, 0);
        if (pid > 0) (void)zx_sleep(5);
        send_ok = pid > 0 && zx_channel_send(channel, "ping", 4) == 0;

        zx_process_status status = {0};
        int waited = pid > 0 ? zx_wait(pid, &status) : -1;
        wait_ok = pid > 0 && waited == pid &&
            status.kind == ZX_PROCESS_STATUS_EXITED && status.value == 0;

        char message[16];
        int received = zx_channel_receive(channel, message, sizeof(message));
        receive_ok = received == 4 && message[0] == 'p' &&
            message[1] == 'o' && message[2] == 'n' && message[3] == 'g';

        build_arguments(child_arguments, &child_length, "timeout", channel);
        int timeout_pid = zx_spawn_args("/USR/BIN/IPCTEST.ELF",
                                       child_arguments, 0);
        zx_process_status timeout_status = {0};
        int timeout_waited = timeout_pid > 0 ?
            zx_wait(timeout_pid, &timeout_status) : -1;
        timeout_ok = timeout_pid > 0 && timeout_waited == timeout_pid &&
            timeout_status.kind == ZX_PROCESS_STATUS_EXITED &&
            timeout_status.value == 0;

        int select_channel = zx_channel_create();
        if (select_channel > 0) {
            unsigned int main_bit = 1u << (unsigned int)(channel - 1);
            unsigned int select_bit = 1u << (unsigned int)(select_channel - 1);
            unsigned int both = main_bit | select_bit;
            unsigned int empty_ready =
                (unsigned int)zx_channel_select(both);
            int selected_send =
                zx_channel_send(select_channel, "self", 4) == 0;
            unsigned int ready = (unsigned int)zx_channel_select(both);
            char select_message[8];
            int selected_receive = zx_channel_receive(select_channel,
                                                      select_message,
                                                      sizeof(select_message));
            select_ok = empty_ready == 0 && selected_send &&
                ready == select_bit && selected_receive == 4;
            (void)zx_channel_close(select_channel);
        }

        int any_channel = zx_channel_create();
        if (any_channel > 0) {
            unsigned int main_bit = 1u << (unsigned int)(channel - 1);
            unsigned int any_bit = 1u << (unsigned int)(any_channel - 1);
            unsigned int both = main_bit | any_bit;
            int empty_any = zx_channel_wait_any(both, 0);
            int invalid_any = zx_channel_wait_any(0, 0) == -1 &&
                zx_channel_wait_any(0x100u, 0) == -1;
            char sender_arguments[16];
            unsigned int sender_length = 0;
            build_arguments(sender_arguments, &sender_length, "sender",
                            any_channel);
            int sender_pid = zx_spawn_args("/USR/BIN/IPCTEST.ELF",
                                           sender_arguments, 0);
            int ready = sender_pid > 0 ?
                zx_channel_wait_any(both, 100) : -2;
            char any_message[8];
            int any_received = zx_channel_receive(any_channel, any_message,
                                                  sizeof(any_message));
            zx_process_status sender_status = {0};
            int sender_waited = sender_pid > 0 ?
                zx_wait(sender_pid, &sender_status) : -1;
            int timed_out = zx_channel_wait_any(both, 2) == 0;
            any_ok = empty_any == 0 && invalid_any && sender_pid > 0 &&
                ready == (int)any_bit && any_received == 3 &&
                any_message[0] == 'a' && any_message[1] == 'n' &&
                any_message[2] == 'y' && sender_waited == sender_pid &&
                sender_status.kind == ZX_PROCESS_STATUS_EXITED &&
                sender_status.value == 0 && timed_out;
            (void)zx_channel_close(any_channel);
        }
    }

    int close_ok = channel > 0 && zx_channel_close(channel) == 0;

    unsigned int used = 0;
    append_result(&used, "CREATE", channel > 0);
    append_result(&used, "SEND", send_ok);
    append_result(&used, "RECEIVE", receive_ok);
    append_result(&used, "WAIT", wait_ok);
    append_result(&used, "TIMEOUT", timeout_ok);
    append_result(&used, "SELECT", select_ok);
    append_result(&used, "ANY", any_ok);
    append_result(&used, "CLOSE", close_ok);
    (void)zx_replace_file("/HOME/IPC.TXT", report, used);
    zx_exit();
}

void zx_main(void) {
    arguments_length = zx_get_argv(arguments, sizeof(arguments));
    char *mode = argument_at(1);
    if (mode && (text_equal(mode, "child") || text_equal(mode, "timeout") ||
                 text_equal(mode, "sender"))) {
        run_child(mode);
        zx_exit();
    }
    run_parent();
    zx_exit();
}
