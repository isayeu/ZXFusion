#include "zxos.h"

#define ARG_MAX 256
#define REPORT_MAX 128
#define CHILD_COUNT 8
#define STACK_PAGE_MIN 0x00bf1000u
#define STACK_PAGE_LIMIT 0x00c00000u
#define STACK_GUARD_PAGE 0x00bf0000u
#define HEAP_PAGE_MIN 0x00b00000u
#define HEAP_PAGE_LIMIT 0x00bf0000u
#define IMAGE_PAGE_MIN 0x00800000u
#define IMAGE_PAGE_LIMIT 0x00ac0000u

typedef struct {
    zx_size_t stack_page;
    zx_size_t heap_page;
    zx_size_t image_page;
} aslr_report;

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
    if (handle > 0) {
        buffer[(*length)++] = (char)('0' + handle);
        buffer[(*length)++] = '\0';
    }
    buffer[(*length)++] = '\0';
}

static void run_child(const char *mode) {
    if (text_equal(mode, "fault")) {
        volatile unsigned char *guard =
            (volatile unsigned char *)STACK_GUARD_PAGE;
        *guard = 0x5a;
        zx_exit_status(3);
    }
    char *handle_argument = argument_at(2);
    int handle = handle_argument && handle_argument[0] ?
        handle_argument[0] - '0' : 0;
    if (handle <= 0) zx_exit_status(1);
    volatile unsigned char stack_marker = 0;
    unsigned char *heap_page = (unsigned char *)zx_alloc(4096);
    if (!heap_page) zx_exit_status(4);
    aslr_report report;
    report.stack_page = (zx_size_t)&stack_marker;
    report.heap_page = (zx_size_t)heap_page;
    report.image_page = (zx_size_t)&run_child;
    if (zx_channel_send(handle, &report, sizeof(report)) != 0)
        zx_exit_status(2);
    zx_exit();
}

static void run_parent(void) {
    int channel = zx_channel_create();
    int channel_ok = channel > 0;
    int messages_ok = channel_ok;
    aslr_report reports[CHILD_COUNT];
    for (unsigned int i = 0; i < CHILD_COUNT; ++i)
        reports[i].stack_page = reports[i].heap_page =
            reports[i].image_page = 0;

    for (unsigned int i = 0; i < CHILD_COUNT && channel_ok; ++i) {
        char child_arguments[16];
        unsigned int child_length = 0;
        build_arguments(child_arguments, &child_length, "child", channel);
        int pid = zx_spawn_args("/USR/BIN/ASLRTEST.ELF",
                                child_arguments, 0);
        zx_process_status status = {0};
        int waited = pid > 0 ? zx_wait(pid, &status) : -1;
        aslr_report report = {0, 0, 0};
        int received = -1;
        if (pid > 0)
            received = zx_channel_receive(channel, &report, sizeof(report));
        if (pid <= 0 || waited != pid ||
            status.kind != ZX_PROCESS_STATUS_EXITED ||
            status.value != 0 || received != (int)sizeof(report)) {
            messages_ok = 0;
            break;
        }
        reports[i] = report;
    }

    int guard_ok = 0;
    if (channel_ok) {
        char fault_arguments[16];
        unsigned int fault_length = 0;
        build_arguments(fault_arguments, &fault_length, "fault", 0);
        int pid = zx_spawn_args("/USR/BIN/ASLRTEST.ELF",
                                fault_arguments, 0);
        zx_process_status status = {0};
        int waited = pid > 0 ? zx_wait(pid, &status) : -1;
        guard_ok = pid > 0 && waited == pid &&
            status.kind == ZX_PROCESS_STATUS_FAULTED;
    }

    int window_ok = messages_ok;
    unsigned int distinct = 0;
    int heap_window_ok = messages_ok;
    unsigned int heap_distinct = 0;
    int image_window_ok = messages_ok;
    unsigned int image_distinct = 0;
    if (messages_ok) {
        for (unsigned int i = 0; i < CHILD_COUNT; ++i) {
            zx_size_t page = reports[i].stack_page & ~0xfffULL;
            if (page < STACK_PAGE_MIN || page >= STACK_PAGE_LIMIT)
                window_ok = 0;
            int seen = 0;
            for (unsigned int j = 0; j < i; ++j)
                if ((reports[j].stack_page & ~0xfffULL) == page) seen = 1;
            if (!seen) ++distinct;

            zx_size_t heap_page = reports[i].heap_page & ~0xfffULL;
            if (heap_page < HEAP_PAGE_MIN || heap_page >= HEAP_PAGE_LIMIT ||
                (reports[i].heap_page & 0xfffULL) != 0)
                heap_window_ok = 0;
            int heap_seen = 0;
            for (unsigned int j = 0; j < i; ++j)
                if ((reports[j].heap_page & ~0xfffULL) == heap_page)
                    heap_seen = 1;
            if (!heap_seen) ++heap_distinct;

            zx_size_t image_page = reports[i].image_page & ~0xfffULL;
            if (image_page < IMAGE_PAGE_MIN || image_page >= IMAGE_PAGE_LIMIT)
                image_window_ok = 0;
            int image_seen = 0;
            for (unsigned int j = 0; j < i; ++j)
                if ((reports[j].image_page & ~0xfffULL) == image_page)
                    image_seen = 1;
            if (!image_seen) ++image_distinct;
        }
    }
    int aslr_ok = messages_ok && distinct > 1;
    int heap_ok = messages_ok && heap_window_ok && heap_distinct > 1;
    int image_ok = messages_ok && image_window_ok && image_distinct > 1;
    int close_ok = channel_ok && zx_channel_close(channel) == 0;

    unsigned int used = 0;
    append_result(&used, "CHANNEL", messages_ok);
    append_result(&used, "ASLR", aslr_ok);
    append_result(&used, "WINDOW", window_ok);
    append_result(&used, "HEAP", heap_ok);
    append_result(&used, "IMAGE", image_ok);
    append_result(&used, "GUARD", guard_ok);
    append_result(&used, "CLOSE", close_ok);
    (void)zx_replace_file("/HOME/STACK.TXT", report, used);
    zx_exit();
}

void zx_main(void) {
    arguments_length = zx_get_argv(arguments, sizeof(arguments));
    char *mode = argument_at(1);
    if (mode && (text_equal(mode, "child") || text_equal(mode, "fault"))) {
        run_child(mode);
        zx_exit();
    }
    run_parent();
    zx_exit();
}
