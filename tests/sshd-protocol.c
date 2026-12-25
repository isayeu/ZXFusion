#include <stdio.h>
#include <setjmp.h>
#include <string.h>

#include "zxos.h"
#include "ssh_packet.h"
#include "ssh_transport.h"
#include "hmac_drbg.h"

static unsigned char client_stream[1024];
static unsigned int client_stream_length;
static const unsigned char server_identification[] =
    "SSH-2.0-ZXFusion_0.2\r\n";

static unsigned int input_offset;
static unsigned int input_fragment;
static unsigned int loop_ticks;
static unsigned int accept_calls;
static unsigned int output_length;
static unsigned char output[4096];
static jmp_buf server_done;

static int list_has(const zx_ssh_name_list *list, const char *name)
{
    unsigned long name_length = (unsigned long)strlen(name);
    unsigned long start = 0;
    for (unsigned long i = 0; i <= list->length; ++i) {
        if (i == list->length || list->data[i] == ',') {
            if (i - start == name_length &&
                memcmp(list->data + start, name, name_length) == 0) return 1;
            start = i + 1;
        }
    }
    return 0;
}

void zx_main(void);

int zx_write(const char *text, zx_size_t length) {
    (void)text;
    (void)length;
    return 0;
}

int zx_tcp_listen(unsigned short port) { return port == 2322 ? 0 : -1; }
int zx_tcp_listen_dynamic(void) { return 30000; }
int zx_tcp_unlisten(unsigned short port) { (void)port; return 0; }
int zx_tcp_connect(const unsigned char address[4], unsigned short port) {
    (void)address; (void)port; return -1;
}
int zx_net_get_config(zx_net_config *config) {
    (void)config;
    return -1;
}

int zx_dns_resolve(const unsigned char *hostname, unsigned int length,
                   unsigned char address[4]) {
    (void)hostname; (void)length; (void)address; return -1;
}

int zx_tcp_accept_connection(void) {
    if (!accept_calls++) return 1;
    return 0;
}

int zx_tcp_accept_connection_on(unsigned short port) {
    (void)port;
    return 0;
}

int zx_tcp_receive_connection(unsigned int handle, unsigned char *buffer,
                              unsigned int capacity) {
    unsigned int length = client_stream_length - input_offset;
    (void)handle;
    if (!length) return 0;
    if (!input_fragment++) length = 4;
    if (length > capacity) length = capacity;
    memcpy(buffer, client_stream + input_offset, length);
    input_offset += length;
    return (int)length;
}

int zx_tcp_send_connection(unsigned int handle, const unsigned char *buffer,
                           unsigned int length) {
    (void)handle;
    if (length > sizeof(output) - output_length) return -1;
    memcpy(output + output_length, buffer, length);
    output_length += length;
    return (int)length;
}

int zx_tcp_close_connection(unsigned int handle) {
    (void)handle;
    return 0;
}

int zx_net_poll(void) { return 0; }

int zx_sleep(unsigned long ticks) {
    (void)ticks;
    if (++loop_ticks >= 8) longjmp(server_done, 1);
    return 0;
}

unsigned long zx_ticks(void) { return 1000u + loop_ticks; }

int zx_get_key(void) { return loop_ticks > 20 ? 'q' : 0; }

int zx_random(unsigned char *buffer, unsigned int length) {
    for (unsigned int i = 0; i < length; ++i)
        buffer[i] = (unsigned char)(i + 1);
    return 0;
}

int zx_sshd_hostkey(unsigned char seed[32]) {
    for (unsigned int i = 0; i < 32; ++i) seed[i] = (unsigned char)(0xa0 + i);
    return 0;
}

int zx_sshd_password(unsigned char password[32]) {
    memset(password, 0, 32);
    password[0] = 'z';
    password[1] = 'x';
    return 0;
}

int zx_sshd_authorized_key(unsigned char public_key[32]) {
    (void)public_key;
    return -1;
}

int zx_getcwd(char *buffer, zx_size_t capacity) {
    if (capacity < 2) return -1;
    buffer[0] = '/'; buffer[1] = 0;
    return 1;
}

int zx_list_directory(const char *path, zx_dir_entry *entries,
                      unsigned int capacity) {
    (void)path; (void)entries; (void)capacity;
    return 0;
}

int zx_read_file(const char *path, char *buffer, zx_size_t capacity) {
    (void)path; (void)buffer; (void)capacity;
    return -1;
}

int zx_replace_file(const char *path, const char *buffer, zx_size_t length) {
    (void)path; (void)buffer; (void)length;
    return -1;
}

int zx_file_open(const char *path, unsigned int flags) {
    (void)path; (void)flags;
    return -1;
}

int zx_file_read(int fd, void *buffer, unsigned int length) {
    (void)fd; (void)buffer; (void)length;
    return -1;
}

int zx_file_write(int fd, const void *buffer, unsigned int length) {
    (void)fd; (void)buffer; (void)length;
    return -1;
}

long long zx_file_seek(int fd, long long offset, unsigned int whence) {
    (void)fd; (void)offset; (void)whence;
    return -1;
}

int zx_file_resize(int fd, zx_size_t size) {
    (void)fd; (void)size;
    return -1;
}

int zx_file_close(int fd) {
    (void)fd;
    return -1;
}

int zx_set_file_metadata(const char *path, unsigned int flags,
                         unsigned int mode, const unsigned int times[2]) {
    (void)path; (void)flags; (void)mode;
    (void)times;
    return -1;
}

int zx_delete_path(const char *path) {
    (void)path;
    return -1;
}

int zx_make_directory(const char *path) {
    (void)path;
    return -1;
}

int zx_rename_path(const char *source, const char *destination) {
    (void)source; (void)destination;
    return -1;
}

int zx_move_file(const char *source, const char *destination) {
    (void)source; (void)destination;
    return -1;
}

int zx_move_file_overwrite(const char *source, const char *destination) {
    (void)source; (void)destination;
    return -1;
}

int zx_pty_create(void) { return -1; }
int zx_spawn_pty(const char *path, unsigned int terminal) {
    (void)path; (void)terminal;
    return -1;
}
int zx_spawn_pty_args(const char *path, unsigned int terminal,
                      const char *arguments, const char *environment) {
    (void)path; (void)terminal; (void)arguments; (void)environment;
    return -1;
}
int zx_pty_write(unsigned int terminal, const unsigned char *data,
                 unsigned int length) {
    (void)terminal; (void)data; (void)length;
    return -1;
}
int zx_pty_read(unsigned int terminal, unsigned char *data,
                unsigned int capacity) {
    (void)terminal; (void)data; (void)capacity;
    return 0;
}
int zx_pty_close(unsigned int terminal) { (void)terminal; return 0; }
int zx_pty_key(unsigned int terminal, int key) {
    (void)terminal; (void)key;
    return -1;
}
int zx_copy_file(const char *source, const char *destination) {
    (void)source; (void)destination;
    return -1;
}

int zx_copy_file_overwrite(const char *source, const char *destination) {
    (void)source; (void)destination;
    return -1;
}
int zx_get_disk_space(const char *path, zx_disk_space *space) {
    (void)path; (void)space;
    return -1;
}
int zx_ping(const unsigned char address[4]) { (void)address; return -1; }

static unsigned int read_u32(const unsigned char *bytes) {
    return ((unsigned int)bytes[0] << 24) |
           ((unsigned int)bytes[1] << 16) |
           ((unsigned int)bytes[2] << 8) | bytes[3];
}

int main(void) {
    unsigned char payload[1024];
    unsigned long payload_length = 0;
    unsigned long identification_length = sizeof(server_identification) - 1;
    unsigned int frame_length;
    static const unsigned char client_id[] = "SSH-2.0-OpenSSH_test\r\n";
    static const unsigned char kex[] =
        "curve25519-sha256,kex-strict-c-v00@openssh.com";
    static const unsigned char host[] = "ssh-ed25519";
    static const unsigned char cipher[] = "aes128-ctr";
    static const unsigned char mac[] = "hmac-sha2-256";
    static const unsigned char compression[] = "none";
    zx_ssh_name_list lists[ZX_SSH_KEXINIT_LIST_COUNT] = {
        {kex, sizeof(kex)-1}, {host, sizeof(host)-1},
        {cipher, sizeof(cipher)-1}, {cipher, sizeof(cipher)-1},
        {mac, sizeof(mac)-1}, {mac, sizeof(mac)-1},
        {compression, sizeof(compression)-1},
        {compression, sizeof(compression)-1}, {0, 0}, {0, 0}
    };
    zx_hmac_drbg_ctx random;
    unsigned char client_kex[512], client_frame[600], ecdh_payload[37];
    unsigned char ecdh_frame[64], newkeys_payload[1] = {21}, newkeys_frame[32];
    int client_kex_length, client_frame_length, ecdh_frame_length;
    int newkeys_frame_length;

    (void)zx_hmac_drbg_init(&random);
    client_kex_length = zx_ssh_kexinit_encode(lists, 0, &random,
                                               client_kex, sizeof(client_kex));
    client_frame_length = zx_ssh_packet_encode_clear(8, &random, client_kex,
        (unsigned long)client_kex_length, client_frame, sizeof(client_frame));
    ecdh_payload[0] = 30;
    ecdh_payload[1] = 0;
    ecdh_payload[2] = 0;
    ecdh_payload[3] = 0;
    ecdh_payload[4] = 32;
    ecdh_payload[5] = 9; /* X25519 base point encoding for harness peer. */
    memset(ecdh_payload + 6, 0, 31);
    ecdh_frame_length = zx_ssh_packet_encode_clear(8, &random, ecdh_payload,
        sizeof(ecdh_payload), ecdh_frame, sizeof(ecdh_frame));
    newkeys_frame_length = zx_ssh_packet_encode_clear(8, &random,
        newkeys_payload, sizeof(newkeys_payload), newkeys_frame,
        sizeof(newkeys_frame));
    if (client_kex_length < 0 || client_frame_length < 0 ||
        ecdh_frame_length < 0 || newkeys_frame_length < 0) return 4;
    memcpy(client_stream, client_id, sizeof(client_id)-1);
    memcpy(client_stream + sizeof(client_id)-1, client_frame,
           (unsigned int)client_frame_length);
    memcpy(client_stream + sizeof(client_id)-1 + (unsigned int)client_frame_length,
           ecdh_frame, (unsigned int)ecdh_frame_length);
    memcpy(client_stream + sizeof(client_id)-1 + (unsigned int)client_frame_length +
           (unsigned int)ecdh_frame_length, newkeys_frame,
           (unsigned int)newkeys_frame_length);
    client_stream_length = (unsigned int)(sizeof(client_id)-1) +
                           (unsigned int)client_frame_length +
                           (unsigned int)ecdh_frame_length +
                           (unsigned int)newkeys_frame_length;

    /* SSHD is a daemon; stop the harness after enough loop iterations to
       process the fragmented identification and KEX packets. */
    if (setjmp(server_done) == 0) zx_main();
    if (output_length < identification_length + 4 ||
        memcmp(output, server_identification, identification_length) != 0) {
        fputs("SSHD did not send its server identification\n", stderr);
        return 1;
    }

    frame_length = read_u32(output + identification_length);
    int clear_decoded = zx_ssh_packet_decode_clear(8,
        output + identification_length, frame_length + 4, payload,
        sizeof(payload), &payload_length);
    if (frame_length + 4 > output_length - identification_length ||
        clear_decoded < 0) {
        fprintf(stderr, "SSHD returned invalid clear packet: len=%u out=%u pad=%u rc=%d first=%02x%02x%02x%02x\n",
                frame_length, output_length,
                output[identification_length+4], clear_decoded,
                output[identification_length], output[identification_length+1],
                output[identification_length+2], output[identification_length+3]);
        return 2;
    }
    if (payload_length < 1 || payload[0] != ZX_SSH_MSG_KEXINIT) {
        fputs("SSHD did not send SSH_MSG_KEXINIT\n", stderr);
        return 3;
    }

    {
        zx_ssh_kexinit client, server;
        zx_ssh_kex_selection selected;
        if (zx_ssh_kexinit_decode(client_kex, (unsigned long)client_kex_length,
                                  &client) < 0 ||
            zx_ssh_kexinit_decode(payload, payload_length, &server) < 0 ||
            zx_ssh_kexinit_negotiate(&client, &server, 1, &selected) != 0) {
            fputs("SSHD KEXINIT algorithms do not negotiate\n", stderr);
            return 5;
        }
        if (!list_has(&server.lists[0], "kex-strict-s-v00@openssh.com") ||
            !list_has(&client.lists[0], "kex-strict-c-v00@openssh.com")) {
            fputs("SSHD did not advertise Strict KEX\n", stderr);
            return 5;
        }
    }

    {
        unsigned int offset = identification_length + frame_length + 4;
        unsigned int expected[] = {31, 21};
        for (unsigned int i = 0; i < 2; ++i) {
            unsigned long decoded_length = 0;
            if (offset + 4 > output_length) return 6;
            frame_length = read_u32(output + offset);
            if (frame_length + 4 > output_length - offset ||
                zx_ssh_packet_decode_clear(8, output + offset,
                    frame_length + 4, payload, sizeof(payload),
                    &decoded_length) < 0 || decoded_length < 1 ||
                payload[0] != expected[i]) {
                fputs("SSHD failed to produce its signed ECDH reply and NEWKEYS\n",
                      stderr);
                return 6;
            }
            if (i == 0) {
                /* Host key string and signature string must be present. */
                if (decoded_length < 100) return 7;
            }
            offset += frame_length + 4;
        }
    }

    puts("SSHD identification, KEXINIT negotiation, Ed25519-signed X25519 reply, and NEWKEYS OK");
    return 0;
}
