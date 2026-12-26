#include "zxos.h"

#define REPORT_MAX 128

static char report[REPORT_MAX];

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

void zx_main(void) {
    int channel_ok = 0;
    int pipe_ok = 0;
    int shm_ok = 0;
    int rights_ok = 0;
    int cycle_ok = 0;
    int normal_ok = 0;
    int close_ok = 1;

    int channel1 = zx_channel_create();
    int channel2 = zx_channel_create();

    int pipe_handles[2] = {0, 0};
    if (channel1 > 0 && zx_pipe_create(pipe_handles) == 0) {
        int restrict_ok =
            zx_handle_restrict(ZX_HANDLE_PIPE, pipe_handles[1],
                               ZX_RIGHT_WRITE) == 0;
        zx_handle_info info;
        info.type = ZX_HANDLE_PIPE;
        info.handle = pipe_handles[1];
        info.rights = ZX_RIGHT_WRITE;
        int sent = zx_channel_send_handle(channel1, "p", 1, &info) == 0;
        char data[4];
        normal_ok = zx_channel_receive(channel1, data, sizeof(data)) == -1;
        int closed_source = zx_pipe_close(pipe_handles[1]) == 0;
        pipe_handles[1] = 0;
        zx_handle_info received = {0, 0, 0};
        int got = zx_channel_receive_handle(channel1, data,
                                            sizeof(data), &received);
        int info_ok = got == 1 && data[0] == 'p' &&
            received.type == ZX_HANDLE_PIPE && received.handle > 0 &&
            received.rights == ZX_RIGHT_WRITE;
        rights_ok = info_ok;
        int wrote = info_ok &&
            zx_pipe_write(received.handle, "q", 1) == 1;
        int read = zx_pipe_read(pipe_handles[0], data, sizeof(data));
        pipe_ok = restrict_ok && sent && normal_ok && closed_source &&
            info_ok && wrote && read == 1 && data[0] == 'q';
        if (received.handle > 0)
            close_ok = close_ok &&
                zx_pipe_close(received.handle) == 0;
    }
    if (pipe_handles[0] > 0)
        close_ok = close_ok && zx_pipe_close(pipe_handles[0]) == 0;

    if (channel1 > 0 && channel2 > 0) {
        zx_handle_info info;
        info.type = ZX_HANDLE_CHANNEL;
        info.handle = channel2;
        info.rights = 0;
        int sent = zx_channel_send_handle(channel1, "c", 1, &info) == 0;
        zx_handle_info cycle_info;
        cycle_info.type = ZX_HANDLE_CHANNEL;
        cycle_info.handle = channel1;
        cycle_info.rights = 0;
        cycle_ok = zx_channel_send_handle(channel2, "x", 1,
                                          &cycle_info) == -1;
        char data[4];
        zx_handle_info received = {0, 0, 0};
        int got = zx_channel_receive_handle(channel1, data,
                                            sizeof(data), &received);
        int info_ok = got == 1 && data[0] == 'c' &&
            received.type == ZX_HANDLE_CHANNEL && received.handle > 0 &&
            received.rights == ZX_RIGHT_CHANNEL;
        rights_ok = rights_ok && info_ok;
        int send_through = info_ok &&
            zx_channel_send(received.handle, "z", 1) == 0;
        char buffer[4];
        int receive_through = info_ok &&
            zx_channel_receive(channel2, buffer, sizeof(buffer)) == 1 &&
            buffer[0] == 'z';
        channel_ok = sent && cycle_ok && info_ok &&
            send_through && receive_through;
        if (received.handle > 0)
            close_ok = close_ok &&
                zx_channel_close(received.handle) == 0;
    }

    int shm = zx_shm_create(4096);
    unsigned char *mapping = shm > 0 ?
        (unsigned char *)zx_shm_map(shm) : 0;
    int shm_setup = mapping != 0;
    if (mapping) mapping[0] = 's';
    if (mapping) close_ok = close_ok && zx_shm_unmap(shm) == 0;
    int restricted = shm > 0 &&
        zx_handle_restrict(ZX_HANDLE_SHM, shm, ZX_RIGHT_MAP) == 0;
    if (channel1 > 0 && shm > 0 && shm_setup && restricted) {
        zx_handle_info info;
        info.type = ZX_HANDLE_SHM;
        info.handle = shm;
        info.rights = 0;
        int sent = zx_channel_send_handle(channel1, "m", 1, &info) == 0;
        int closed_source = zx_shm_close(shm) == 0;
        shm = 0;
        char data[4];
        zx_handle_info received = {0, 0, 0};
        int got = zx_channel_receive_handle(channel1, data,
                                            sizeof(data), &received);
        unsigned char *mapped = got == 1 &&
            received.type == ZX_HANDLE_SHM ?
            (unsigned char *)zx_shm_map(received.handle) : 0;
        int read_ok = mapped && mapped[0] == 's';
        int info_ok = got == 1 && data[0] == 'm' &&
            received.type == ZX_HANDLE_SHM && received.handle > 0 &&
            received.rights == ZX_RIGHT_MAP;
        rights_ok = rights_ok && info_ok;
        shm_ok = sent && closed_source && info_ok && read_ok;
        if (mapped)
            close_ok = close_ok &&
                zx_shm_unmap(received.handle) == 0;
        if (received.handle > 0)
            close_ok = close_ok &&
                zx_shm_close(received.handle) == 0;
    }
    if (shm > 0)
        close_ok = close_ok && zx_shm_close(shm) == 0;
    if (channel2 > 0)
        close_ok = close_ok && zx_channel_close(channel2) == 0;
    if (channel1 > 0)
        close_ok = close_ok && zx_channel_close(channel1) == 0;

    unsigned int used = 0;
    append_result(&used, "CHANNEL", channel_ok);
    append_result(&used, "PIPE", pipe_ok);
    append_result(&used, "SHM", shm_ok);
    append_result(&used, "RIGHTS", rights_ok);
    append_result(&used, "CYCLE", cycle_ok);
    append_result(&used, "NORMAL", normal_ok);
    append_result(&used, "CLOSE", close_ok);
    (void)zx_replace_file("/HOME/XFR.TXT", report, used);
    zx_exit();
}
