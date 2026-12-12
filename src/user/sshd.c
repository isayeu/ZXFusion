#include "include/zxos.h"

#define CLIENT_LIMIT 4
#define REQUEST_LINE_MAX 255
#define RESPONSE_BUFFER_SIZE 4096

static unsigned int text_length(const char *text) {
    unsigned int length = 0;
    while (text[length]) ++length;
    return length;
}

static void write_text(const char *text) {
    unsigned int length = text_length(text);
    if (length <= ZX_SYS_WRITE_MAX) (void)zx_write(text, length);
}

static int equal_word(const unsigned char *text, unsigned int length,
                      const char *word) {
    unsigned int word_length = text_length(word);
    if (length != word_length) return 0;
    for (unsigned int i = 0; i < length; ++i) {
        unsigned char ch = text[i];
        if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 'a' + 'A');
        if (ch != (unsigned char)word[i]) return 0;
    }
    return 1;
}

static int starts_with_echo(const unsigned char *text, unsigned int length) {
    static const char prefix[] = "ECHO ";
    if (length < sizeof(prefix) - 1) return 0;
    for (unsigned int i = 0; i < sizeof(prefix) - 1; ++i) {
        unsigned char ch = text[i];
        if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 'a' + 'A');
        if (ch != (unsigned char)prefix[i]) return 0;
    }
    return 1;
}

static void log_request(unsigned int slot, const unsigned char *line,
                        unsigned int length, int invalid, int too_long) {
    char message[ZX_SYS_WRITE_MAX];
    unsigned int position = 0;
    static const char prefix[] = "CLIENT ";
    for (unsigned int i = 0; i < sizeof(prefix) - 1; ++i)
        message[position++] = prefix[i];
    message[position++] = (char)('1' + slot);
    message[position++] = ' ';
    message[position++] = '>';
    message[position++] = ' ';
    if (too_long) {
        static const char label[] = "[request too long]";
        for (unsigned int i = 0; i < sizeof(label) - 1; ++i)
            message[position++] = label[i];
    } else if (invalid) {
        static const char label[] = "[non-text request]";
        for (unsigned int i = 0; i < sizeof(label) - 1; ++i)
            message[position++] = label[i];
    } else {
        unsigned int shown = length;
        if (shown > ZX_SYS_WRITE_MAX - position - 3)
            shown = ZX_SYS_WRITE_MAX - position - 3;
        for (unsigned int i = 0; i < shown; ++i)
            message[position++] = (char)line[i];
        if (shown < length) {
            message[position++] = '.';
            message[position++] = '.';
            message[position++] = '.';
        }
        if (!length) message[position++] = '[';
        if (!length) {
            message[position++] = 'e';
            message[position++] = 'm';
            message[position++] = 'p';
            message[position++] = 't';
            message[position++] = 'y';
            message[position++] = ']';
        }
    }
    (void)zx_write(message, position);
}

static int queue_bytes(unsigned char *output, unsigned int *output_length,
                       const unsigned char *data, unsigned int length) {
    if (length > RESPONSE_BUFFER_SIZE - *output_length) return 0;
    for (unsigned int i = 0; i < length; ++i)
        output[*output_length + i] = data[i];
    *output_length += length;
    return 1;
}

static int queue_text(unsigned char *output, unsigned int *output_length,
                      const char *text) {
    return queue_bytes(output, output_length,
                       (const unsigned char *)text, text_length(text));
}

static void process_request(unsigned int slot,
                            unsigned char request[CLIENT_LIMIT][REQUEST_LINE_MAX],
                            unsigned int *request_length,
                            unsigned char *invalid,
                            unsigned char *too_long,
                            unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
                            unsigned int *output_length,
                            unsigned char *close_after_send) {
    unsigned int length = request_length[slot];
    unsigned int start = 0;
    unsigned int end = length;

    log_request(slot, request[slot], length, invalid[slot], too_long[slot]);
    if (too_long[slot]) {
        (void)queue_text(output[slot], &output_length[slot], "ERR TOO LONG\n");
    } else if (invalid[slot]) {
        (void)queue_text(output[slot], &output_length[slot], "ERR TEXT ONLY\n");
    } else {
        while (start < end && request[slot][start] == ' ') ++start;
        while (end > start && request[slot][end - 1] == ' ') --end;
        unsigned int command_length = end - start;

        if (!command_length) {
            (void)queue_text(output[slot], &output_length[slot], "ERR\n");
        } else if (equal_word(request[slot] + start, command_length, "HELP")) {
            (void)queue_text(output[slot], &output_length[slot],
                             "HELP PING STATUS ECHO QUIT\n");
        } else if (equal_word(request[slot] + start, command_length, "PING")) {
            (void)queue_text(output[slot], &output_length[slot], "PONG\n");
        } else if (equal_word(request[slot] + start, command_length, "STATUS")) {
            (void)queue_text(output[slot], &output_length[slot], "ZXFUSION READY\n");
        } else if (starts_with_echo(request[slot] + start, command_length)) {
            unsigned int echo_start = start + 5;
            if (!queue_bytes(output[slot], &output_length[slot],
                             request[slot] + echo_start, end - echo_start) ||
                !queue_text(output[slot], &output_length[slot], "\n"))
                close_after_send[slot] = 1;
        } else if (equal_word(request[slot] + start, command_length, "QUIT")) {
            (void)queue_text(output[slot], &output_length[slot], "BYE\n");
            close_after_send[slot] = 1;
        } else {
            (void)queue_text(output[slot], &output_length[slot], "ERR\n");
        }
    }
    request_length[slot] = 0;
    invalid[slot] = 0;
    too_long[slot] = 0;
}

static void clear_client(unsigned int slot,
                         unsigned int handles[CLIENT_LIMIT],
                         unsigned int output_length[CLIENT_LIMIT],
                         unsigned int output_offset[CLIENT_LIMIT],
                         unsigned int request_length[CLIENT_LIMIT],
                         unsigned char close_after_send[CLIENT_LIMIT],
                         unsigned char invalid[CLIENT_LIMIT],
                         unsigned char too_long[CLIENT_LIMIT]) {
    (void)zx_tcp_close_connection(handles[slot]);
    handles[slot] = 0;
    output_length[slot] = 0;
    output_offset[slot] = 0;
    request_length[slot] = 0;
    close_after_send[slot] = 0;
    invalid[slot] = 0;
    too_long[slot] = 0;
    write_text("CLIENT DISCONNECTED");
}

void zx_main(void) {
    unsigned char receive_buffer[ZX_SYS_NET_BUFFER_MAX];
    unsigned char requests[CLIENT_LIMIT][REQUEST_LINE_MAX];
    unsigned char responses[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE];
    unsigned int handles[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned int request_length[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned int response_length[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned int response_offset[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned char close_after_send[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned char invalid[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned char too_long[CLIENT_LIMIT] = {0, 0, 0, 0};

    write_text("ZX FUSION SSHD PLACEHOLDER - PORT 2322");
    write_text("NOT AN SSH PROTOCOL SERVER YET");
    write_text("DEMO COMMANDS: HELP PING STATUS ECHO QUIT");
    write_text("Q: STOP SERVICE");

    if (zx_tcp_listen(2322) != 0) {
        write_text("TCP LISTEN FAILED");
        return;
    }
    write_text("WAITING FOR UP TO FOUR TCP CLIENTS...");

    for (;;) {
        (void)zx_net_poll();
        int key = zx_get_key();
        if (key == 'q' || key == 'Q' || key == ZX_KEY_ESCAPE) {
            write_text("STOPPING TCP SERVICE");
            return;
        }

        for (unsigned int accepted = 0; accepted < CLIENT_LIMIT; ++accepted) {
            int handle = zx_tcp_accept_connection();
            if (handle <= 0) break;
            unsigned int slot = CLIENT_LIMIT;
            for (unsigned int i = 0; i < CLIENT_LIMIT; ++i) {
                if (!handles[i]) { slot = i; break; }
            }
            if (slot == CLIENT_LIMIT) {
                (void)zx_tcp_close_connection((unsigned int)handle);
                write_text("CLIENT LIMIT REACHED");
            } else {
                handles[slot] = (unsigned int)handle;
                write_text(slot == 0 ? "CLIENT 1 CONNECTED" :
                           slot == 1 ? "CLIENT 2 CONNECTED" :
                           slot == 2 ? "CLIENT 3 CONNECTED" : "CLIENT 4 CONNECTED");
            }
        }

        for (unsigned int slot = 0; slot < CLIENT_LIMIT; ++slot) {
            if (!handles[slot]) continue;

            if (response_offset[slot] < response_length[slot]) {
                int sent = zx_tcp_send_connection(handles[slot],
                    responses[slot] + response_offset[slot],
                    response_length[slot] - response_offset[slot]);
                if (sent > 0) response_offset[slot] += (unsigned int)sent;
                else if (sent < 0) {
                    response_offset[slot] = response_length[slot];
                    close_after_send[slot] = 1;
                }
            }

            if (response_offset[slot] >= response_length[slot]) {
                response_offset[slot] = 0;
                response_length[slot] = 0;
            }

            if (response_offset[slot] >= response_length[slot] &&
                close_after_send[slot]) {
                clear_client(slot, handles, response_length, response_offset,
                             request_length, close_after_send, invalid, too_long);
                continue;
            }
            if (response_offset[slot] < response_length[slot] ||
                close_after_send[slot])
                continue;

            int received = zx_tcp_receive_connection(handles[slot], receive_buffer,
                                                     sizeof(receive_buffer));
            if (received == -2) {
                if (request_length[slot] || too_long[slot])
                    log_request(slot, requests[slot], request_length[slot],
                                invalid[slot], too_long[slot]);
                close_after_send[slot] = 1;
            } else if (received < 0) {
                close_after_send[slot] = 1;
            } else if (received > 0) {
                for (int i = 0; i < received; ++i) {
                    unsigned char ch = receive_buffer[i];
                    if (ch == '\r') continue;
                    if (ch == '\n') {
                        process_request(slot, requests, request_length, invalid,
                                        too_long, responses, response_length,
                                        close_after_send);
                        if (close_after_send[slot]) break;
                    } else if (ch < 32 || ch > 126) {
                        invalid[slot] = 1;
                    } else if (request_length[slot] < REQUEST_LINE_MAX) {
                        requests[slot][request_length[slot]++] = ch;
                    } else {
                        too_long[slot] = 1;
                    }
                }
            }
        }
        (void)zx_sleep(1);
    }
}
