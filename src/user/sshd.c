#include "include/zxos.h"
#include "crypto/hmac_drbg.h"
#include "crypto/ssh_kex.h"
#include "crypto/ssh_packet.h"
#include "crypto/ssh_transport.h"
#include "crypto/ed25519.h"
#include "crypto/aes128.h"
#include "crypto/ssh_chachapoly.h"
#include "crypto/ssh_aesgcm.h"

#define CLIENT_LIMIT 4
#define CHANNELS_PER_CLIENT 4
#define CHANNEL_LIMIT (CLIENT_LIMIT * CHANNELS_PER_CLIENT)
enum { SSH_CIPHER_NONE, SSH_CIPHER_AES128_CTR, SSH_CIPHER_AES192_CTR,
       SSH_CIPHER_AES256_CTR, SSH_CIPHER_CHACHAPOLY, SSH_CIPHER_AES128_GCM,
       SSH_CIPHER_AES256_GCM };
enum { SSH_MAC_NONE, SSH_MAC_SHA256, SSH_MAC_SHA512,
       SSH_MAC_SHA256_ETM, SSH_MAC_SHA512_ETM };
#define REQUEST_LINE_MAX 255
#define RESPONSE_BUFFER_SIZE 4096
#define SSH_FRAME_BUFFER_SIZE (ZX_SSH_PACKET_MAX_FRAME + ZX_SSH_CHACHAPOLY_TAG_SIZE + 16)
#define SSH_CONTROL_FRAME_SIZE 1024
#define SSH_KEX_PAYLOAD_MAX 4096
#define SSH_SESSION_DIR_ENTRIES 32
#define SSH_SESSION_TEXT_MAX 1400
#define SSH_SESSION_ENV_LIMIT 8
#define SSH_SESSION_ENV_NAME_MAX 31
#define SSH_SESSION_ENV_VALUE_MAX 63
#define SSH_CHANNEL_PENDING_MAX 32768
#define SSH_CHANNEL_RX_WINDOW 65536u
#define SSH_CHANNEL_RX_MAX_PACKET 32768u
#define SSH_REKEY_INTERVAL_TICKS (60UL * 60UL * 100UL)
#define SSH_AUTHORIZED_KEY_LIMIT 16u
#define SSH_REMOTE_FORWARD_LIMIT 8u
#define SFTP_PACKET_MAX 65536u
#define SFTP_RESPONSE_MAX 4096u
#define SFTP_READ_MAX 3000u
#define SCP_MAX_DEPTH 16
#define SCP_DIR_ENTRIES 512

enum ssh_stage {
    SSH_STAGE_IDENTIFICATION = 0,
    SSH_STAGE_KEXINIT = 1,
    SSH_STAGE_KEY_EXCHANGE = 2,
    SSH_STAGE_WAIT_NEWKEYS = 3,
    SSH_STAGE_ENCRYPTED = 4
};

/* SSH transport/session state is static: each user task has a small stack. */
static unsigned char host_seed[32];
/* SSH transport state is per TCP client; channel state is allocated from a
   separate pool so a single authenticated transport can multiplex sessions. */
static unsigned int active_channel[CLIENT_LIMIT];
static unsigned int channel_owner[CHANNEL_LIMIT];
static unsigned char channel_open_pending[CHANNEL_LIMIT];
static unsigned int server_channel_id[CHANNEL_LIMIT];
static unsigned char session_id[CLIENT_LIMIT][32];
static unsigned char mac_c2s[CLIENT_LIMIT][64], mac_s2c[CLIENT_LIMIT][64];
static zx_aes128_ctr_ctx cipher_c2s[CLIENT_LIMIT], cipher_s2c[CLIENT_LIMIT];
static zx_aes128_ctr_ctx rekey_cipher_c2s[CLIENT_LIMIT], rekey_cipher_s2c[CLIENT_LIMIT];
static zx_ssh_chachapoly_ctx chacha_c2s[CLIENT_LIMIT], chacha_s2c[CLIENT_LIMIT];
static zx_ssh_chachapoly_ctx rekey_chacha_c2s[CLIENT_LIMIT], rekey_chacha_s2c[CLIENT_LIMIT];
static zx_ssh_aesgcm_ctx aesgcm_c2s[CLIENT_LIMIT], aesgcm_s2c[CLIENT_LIMIT];
static zx_ssh_aesgcm_ctx rekey_aesgcm_c2s[CLIENT_LIMIT], rekey_aesgcm_s2c[CLIENT_LIMIT];
static unsigned char rekey_mac_c2s[CLIENT_LIMIT][64], rekey_mac_s2c[CLIENT_LIMIT][64];
static unsigned char rekey_state[CLIENT_LIMIT];
static unsigned char strict_kex[CLIENT_LIMIT];
static unsigned int sequence_in[CLIENT_LIMIT], sequence_out[CLIENT_LIMIT];
static unsigned long rekey_started_tick[CLIENT_LIMIT];
static unsigned char encrypted_transport[CLIENT_LIMIT];
static unsigned char cipher_c2s_type[CLIENT_LIMIT], cipher_s2c_type[CLIENT_LIMIT];
static unsigned char pending_cipher_c2s_type[CLIENT_LIMIT];
static unsigned char pending_cipher_s2c_type[CLIENT_LIMIT];
static unsigned char mac_c2s_type[CLIENT_LIMIT], mac_s2c_type[CLIENT_LIMIT];
static unsigned char pending_mac_c2s_type[CLIENT_LIMIT];
static unsigned char pending_mac_s2c_type[CLIENT_LIMIT];
static unsigned char authenticated[CLIENT_LIMIT];
static unsigned char keyboard_interactive_pending[CLIENT_LIMIT];
static unsigned char channel_open[CHANNEL_LIMIT];
static unsigned char session_ready[CHANNEL_LIMIT];
static unsigned char channel_finish_pending[CHANNEL_LIMIT];
static unsigned char cat_stream_active[CHANNEL_LIMIT];
static unsigned char cat_stream_interactive[CHANNEL_LIMIT];
static int cat_stream_fd[CHANNEL_LIMIT];
enum {
    SCP_STATE_IDLE = 0,
    SCP_STATE_UPLOAD_HEADER,
    SCP_STATE_UPLOAD_DATA,
    SCP_STATE_UPLOAD_TRAILER,
    SCP_STATE_DOWNLOAD_INITIAL,
    SCP_STATE_DOWNLOAD_FILE_HEADER,
    SCP_STATE_DOWNLOAD_FILE_HEADER_ACK,
    SCP_STATE_DOWNLOAD_FILE_DATA,
    SCP_STATE_DOWNLOAD_FILE_TRAILER,
    SCP_STATE_DOWNLOAD_FILE_TRAILER_ACK,
    SCP_STATE_DOWNLOAD_DIR_HEADER,
    SCP_STATE_DOWNLOAD_DIR_HEADER_ACK,
    SCP_STATE_DOWNLOAD_DIR_ENTRIES,
    SCP_STATE_DOWNLOAD_DIR_TRAILER,
    SCP_STATE_DOWNLOAD_DIR_TRAILER_ACK
};
static unsigned char scp_active[CHANNEL_LIMIT];
static unsigned char scp_state[CHANNEL_LIMIT];
static unsigned char scp_is_source[CHANNEL_LIMIT];
static unsigned char scp_target_is_directory[CHANNEL_LIMIT];
static unsigned char scp_write_failed[CHANNEL_LIMIT];
static unsigned char scp_recursive[CHANNEL_LIMIT];
static unsigned int scp_dir_depth[CHANNEL_LIMIT];
static char scp_dir_stack[CHANNEL_LIMIT][SCP_MAX_DEPTH][64];
static unsigned int scp_dir_pos[CHANNEL_LIMIT][SCP_MAX_DEPTH];
static char scp_path[CHANNEL_LIMIT][64];
static char scp_name[CHANNEL_LIMIT][64];
static int scp_fd[CHANNEL_LIMIT];
static unsigned long long scp_size[CHANNEL_LIMIT];
static unsigned long long scp_remaining[CHANNEL_LIMIT];
static unsigned char scp_header[CHANNEL_LIMIT][256];
static unsigned int scp_header_length[CHANNEL_LIMIT];
static zx_dir_entry scp_listing[SCP_DIR_ENTRIES];
static unsigned int channel_finish_status[CHANNEL_LIMIT];
static unsigned char auth_failures[CLIENT_LIMIT];
static unsigned char channel_close_sent[CHANNEL_LIMIT];
static unsigned char pty_requested[CHANNEL_LIMIT], pty_echo[CHANNEL_LIMIT];
static unsigned char pty_icanon[CHANNEL_LIMIT], pty_isig[CHANNEL_LIMIT];
static unsigned char pty_last_cr[CHANNEL_LIMIT];
static unsigned char pty_escape_state[CHANNEL_LIMIT];
static unsigned int pty_terminal[CHANNEL_LIMIT];
static unsigned char pty_attached[CHANNEL_LIMIT], pty_exec_mode[CHANNEL_LIMIT];
static unsigned char sftp_active[CHANNEL_LIMIT];
static unsigned char sftp_rx[CHANNEL_LIMIT][SFTP_PACKET_MAX];
static unsigned int sftp_rx_length[CHANNEL_LIMIT];
static unsigned char sftp_file_open[CHANNEL_LIMIT], sftp_dir_open[CHANNEL_LIMIT];
static unsigned char sftp_file_readable[CHANNEL_LIMIT], sftp_file_writable[CHANNEL_LIMIT];
static unsigned char sftp_file_append[CHANNEL_LIMIT];
static int sftp_file_fd[CHANNEL_LIMIT];
static unsigned int sftp_file_flags[CHANNEL_LIMIT];
static unsigned char sftp_file_metadata_flags[CHANNEL_LIMIT];
static char sftp_file_path[CHANNEL_LIMIT][64];
static unsigned int sftp_file_size[CHANNEL_LIMIT], sftp_file_mode[CHANNEL_LIMIT];
static unsigned int sftp_file_atime[CHANNEL_LIMIT], sftp_file_mtime[CHANNEL_LIMIT];
static unsigned int sftp_dir_count[CHANNEL_LIMIT];
static unsigned int sftp_dir_offset[CHANNEL_LIMIT];
static zx_dir_entry sftp_directory[CHANNEL_LIMIT][ZX_SYS_DIR_MAX];
static unsigned char sftp_scratch[ZX_SYS_FILE_MAX];
/* A channel is either an SFTP subsystem or direct-tcpip stream. The receive
   buffer is shared between those mutually exclusive modes on that channel. */
static unsigned char direct_tcp_active[CHANNEL_LIMIT], direct_tcp_remote_eof[CHANNEL_LIMIT];
static unsigned char direct_tcp_eof_sent[CHANNEL_LIMIT];
static unsigned char direct_tcp_client_eof[CHANNEL_LIMIT];
static unsigned char direct_tcp_local_close_sent[CHANNEL_LIMIT];
static unsigned int direct_tcp_handle[CHANNEL_LIMIT];
static unsigned char direct_tcp_receive[CHANNEL_LIMIT][ZX_SYS_NET_BUFFER_MAX];
static unsigned char forwarded_tcpip[CHANNEL_LIMIT];
static unsigned short forwarded_port[CHANNEL_LIMIT];
typedef struct {
    unsigned char active;
    unsigned char slot;
    unsigned short port;
    unsigned char address_length;
    unsigned char address[64];
} ssh_remote_forward;
static ssh_remote_forward remote_forwards[SSH_REMOTE_FORWARD_LIMIT];
static unsigned int client_channel[CHANNEL_LIMIT];
static unsigned int channel_peer_window[CHANNEL_LIMIT];
static unsigned int channel_peer_max_packet[CHANNEL_LIMIT];
static unsigned int channel_rx_window[CHANNEL_LIMIT];
static unsigned char channel_pending[CHANNEL_LIMIT][SSH_CHANNEL_PENDING_MAX];
static unsigned int channel_pending_length[CHANNEL_LIMIT];
static unsigned int channel_pending_offset[CHANNEL_LIMIT];
static unsigned char auth_password[32];
static unsigned char auth_public_keys[SSH_AUTHORIZED_KEY_LIMIT][32];
static unsigned int auth_public_key_count;
static unsigned char command_line[CHANNEL_LIMIT][256];
static unsigned int command_length[CHANNEL_LIMIT];
static char session_cwd[CHANNEL_LIMIT][64];
static unsigned char session_file[CHANNEL_LIMIT][SSH_SESSION_TEXT_MAX];
static unsigned char session_env_count[CHANNEL_LIMIT];
static char session_env_name[CHANNEL_LIMIT][SSH_SESSION_ENV_LIMIT][SSH_SESSION_ENV_NAME_MAX + 1];
static char session_env_value[CHANNEL_LIMIT][SSH_SESSION_ENV_LIMIT][SSH_SESSION_ENV_VALUE_MAX + 1];
static const unsigned char server_identification[] = "SSH-2.0-ZXFusion_0.2\r\n";
static unsigned int text_length(const char *text);
static void write_text(const char *text);
static int queue_bytes(unsigned char *output, unsigned int *output_length,
                       const unsigned char *data, unsigned int length);
static int send_channel_data(unsigned int slot, const unsigned char *data,
    unsigned int length,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT]);
static void flush_channel_pending(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT]);
static int same_string(const unsigned char *value, unsigned int length,
                       const char *literal);
static int launch_session_program(unsigned int slot, const char *path,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT],
    int interactive);
static int resolve_session_program(const unsigned char *command, unsigned int length,
                                   char path[64]);

static unsigned int bounded_length(const char *text, unsigned int capacity)
{
    unsigned int length = 0;
    while (length < capacity && text[length]) ++length;
    return length;
}

static void secure_wipe(void *memory, unsigned long length)
{
    volatile unsigned char *bytes = (volatile unsigned char *)memory;
    while (length--) *bytes++ = 0;
}

static unsigned int channel_index(unsigned int slot)
{
    return active_channel[slot];
}

static unsigned char negotiated_cipher(const zx_ssh_name_list *name) {
    if (same_string(name->data, (unsigned int)name->length,
                    "chacha20-poly1305@openssh.com"))
        return SSH_CIPHER_CHACHAPOLY;
    if (same_string(name->data, (unsigned int)name->length,
                    "aes256-gcm@openssh.com"))
        return SSH_CIPHER_AES256_GCM;
    if (same_string(name->data, (unsigned int)name->length,
                    "aes128-gcm@openssh.com"))
        return SSH_CIPHER_AES128_GCM;
    if (same_string(name->data, (unsigned int)name->length, "aes128-ctr"))
        return SSH_CIPHER_AES128_CTR;
    if (same_string(name->data, (unsigned int)name->length, "aes192-ctr"))
        return SSH_CIPHER_AES192_CTR;
    if (same_string(name->data, (unsigned int)name->length, "aes256-ctr"))
        return SSH_CIPHER_AES256_CTR;
    return SSH_CIPHER_NONE;
}

static unsigned int cipher_key_length(unsigned char cipher_type) {
    if (cipher_type == SSH_CIPHER_AES128_CTR) return 16;
    if (cipher_type == SSH_CIPHER_AES192_CTR) return 24;
    if (cipher_type == SSH_CIPHER_AES256_CTR) return 32;
    if (cipher_type == SSH_CIPHER_CHACHAPOLY) return ZX_SSH_CHACHAPOLY_KEY_SIZE;
    if (cipher_type == SSH_CIPHER_AES128_GCM) return 16;
    if (cipher_type == SSH_CIPHER_AES256_GCM) return 32;
    return 0;
}

static int cipher_is_gcm(unsigned char cipher_type)
{
    return cipher_type == SSH_CIPHER_AES128_GCM ||
           cipher_type == SSH_CIPHER_AES256_GCM;
}

static int cipher_uses_aead(unsigned char cipher_type)
{
    return cipher_type == SSH_CIPHER_CHACHAPOLY || cipher_is_gcm(cipher_type);
}

static unsigned char negotiated_mac(const zx_ssh_name_list *name) {
    if (same_string(name->data, (unsigned int)name->length, "hmac-sha2-256"))
        return SSH_MAC_SHA256;
    if (same_string(name->data, (unsigned int)name->length, "hmac-sha2-512"))
        return SSH_MAC_SHA512;
    if (same_string(name->data, (unsigned int)name->length,
                    "hmac-sha2-256-etm@openssh.com"))
        return SSH_MAC_SHA256_ETM;
    if (same_string(name->data, (unsigned int)name->length,
                    "hmac-sha2-512-etm@openssh.com"))
        return SSH_MAC_SHA512_ETM;
    return SSH_MAC_NONE;
}

static unsigned int mac_key_length(unsigned char mac_type) {
    if (mac_type == SSH_MAC_SHA256 || mac_type == SSH_MAC_SHA256_ETM) return 32;
    if (mac_type == SSH_MAC_SHA512 || mac_type == SSH_MAC_SHA512_ETM) return 64;
    return 0;
}

static unsigned int packet_mac_type(unsigned char mac_type) {
    if (mac_type == SSH_MAC_SHA256) return ZX_SSH_MAC_SHA256;
    if (mac_type == SSH_MAC_SHA512) return ZX_SSH_MAC_SHA512;
    if (mac_type == SSH_MAC_SHA256_ETM) return ZX_SSH_MAC_SHA256_ETM;
    if (mac_type == SSH_MAC_SHA512_ETM) return ZX_SSH_MAC_SHA512_ETM;
    return 0;
}

static int name_list_contains(const zx_ssh_name_list *list, const char *name)
{
    unsigned long start = 0;
    unsigned long name_length = text_length(name);
    if (!list || !list->data || !name_length) return 0;
    for (unsigned long i = 0; i <= list->length; ++i) {
        if (i == list->length || list->data[i] == ',') {
            if (i - start == name_length) {
                unsigned long j;
                for (j = 0; j < name_length; ++j)
                    if (list->data[start + j] != (unsigned char)name[j]) break;
                if (j == name_length) return 1;
            }
            start = i + 1;
        }
    }
    return 0;
}

static int init_ssh_cipher(zx_aes128_ctr_ctx *cipher, unsigned char cipher_type,
                           const unsigned char key[32],
                           const unsigned char iv[16]) {
    if (cipher_type == SSH_CIPHER_AES128_CTR)
        return zx_aes128_ctr_init(cipher, key, iv);
    if (cipher_type == SSH_CIPHER_AES192_CTR)
        return zx_aes192_ctr_init(cipher, key, iv);
    if (cipher_type == SSH_CIPHER_AES256_CTR)
        return zx_aes256_ctr_init(cipher, key, iv);
    return -1;
}

static int init_transport_cipher(zx_aes128_ctr_ctx *aes,
                                 zx_ssh_chachapoly_ctx *chacha,
                                 zx_ssh_aesgcm_ctx *aesgcm,
                                 unsigned char type,
                                 const unsigned char *key,
                                 const unsigned char iv[16])
{
    if (type == SSH_CIPHER_CHACHAPOLY)
        return zx_ssh_chachapoly_init(chacha, key);
    if (cipher_is_gcm(type))
        return zx_ssh_aesgcm_init(aesgcm, key, cipher_key_length(type), iv);
    return init_ssh_cipher(aes, type, key, iv);
}

static int allocate_channel(unsigned int slot, unsigned int peer_id)
{
    unsigned int owned = 0;
    for (unsigned int i = 0; i < CHANNEL_LIMIT; ++i)
        if (channel_owner[i] == slot + 1) ++owned;
    if (owned >= CHANNELS_PER_CLIENT) return -1;
    for (unsigned int i = 0; i < CHANNEL_LIMIT; ++i) {
        if (channel_owner[i]) continue;
        channel_owner[i] = slot + 1;
        active_channel[slot] = i;
        server_channel_id[i] = i;
        client_channel[i] = peer_id;
        channel_open[i] = 0;
        channel_open_pending[i] = 0;
        session_ready[i] = 0;
        channel_finish_pending[i] = 0;
        channel_finish_status[i] = 0;
        cat_stream_active[i] = cat_stream_interactive[i] = 0;
        cat_stream_fd[i] = 0;
        scp_active[i] = scp_state[i] = scp_is_source[i] = 0;
        scp_target_is_directory[i] = scp_write_failed[i] = 0;
        scp_recursive[i] = 0;
        scp_dir_depth[i] = 0;
        for (unsigned int d = 0; d < SCP_MAX_DEPTH; ++d) {
            scp_dir_stack[i][d][0] = 0;
            scp_dir_pos[i][d] = 0;
        }
        scp_path[i][0] = scp_name[i][0] = 0;
        scp_fd[i] = 0;
        scp_size[i] = scp_remaining[i] = 0;
        scp_header_length[i] = 0;
        pty_terminal[i] = 0;
        pty_attached[i] = pty_exec_mode[i] = 0;
        channel_close_sent[i] = 0;
        channel_pending_length[i] = channel_pending_offset[i] = 0;
        command_length[i] = 0;
        sftp_rx_length[i] = 0;
        sftp_active[i] = 0;
        direct_tcp_active[i] = direct_tcp_remote_eof[i] = 0;
        direct_tcp_eof_sent[i] = direct_tcp_client_eof[i] = 0;
        direct_tcp_local_close_sent[i] = 0;
        direct_tcp_handle[i] = 0;
        forwarded_tcpip[i] = 0;
        forwarded_port[i] = 0;
        pty_requested[i] = pty_echo[i] = 0;
        pty_icanon[i] = pty_isig[i] = pty_last_cr[i] = 0;
        pty_escape_state[i] = 0;
        sftp_file_open[i] = sftp_dir_open[i] = 0;
        sftp_file_readable[i] = sftp_file_writable[i] = 0;
        sftp_file_append[i] = 0;
        sftp_file_fd[i] = 0;
        sftp_file_flags[i] = 0;
        sftp_file_metadata_flags[i] = 0;
        sftp_dir_count[i] = sftp_dir_offset[i] = 0;
        /* Start remote sessions in the conventional home directory while
           allowing the administrator to navigate the full system tree. */
        session_cwd[i][0] = '/';
        session_cwd[i][1] = 'H';
        session_cwd[i][2] = 'O';
        session_cwd[i][3] = 'M';
        session_cwd[i][4] = 'E';
        session_cwd[i][5] = 0;
        session_env_count[i] = 0;
        return (int)i;
    }
    return -1;
}

static int select_channel(unsigned int slot, unsigned int local_id)
{
    for (unsigned int i = 0; i < CHANNEL_LIMIT; ++i) {
        if (channel_owner[i] == slot + 1 && channel_open[i] &&
            server_channel_id[i] == local_id) {
            active_channel[slot] = i;
            return 1;
        }
    }
    return 0;
}

static void release_channel(unsigned int index)
{
    if (pty_terminal[index]) (void)zx_pty_close(pty_terminal[index]);
    pty_terminal[index] = 0;
    pty_attached[index] = pty_exec_mode[index] = 0;
    pty_escape_state[index] = pty_last_cr[index] = 0;
    if (direct_tcp_active[index] && direct_tcp_handle[index])
        (void)zx_tcp_close_connection(direct_tcp_handle[index]);
    direct_tcp_active[index] = direct_tcp_remote_eof[index] = 0;
    direct_tcp_eof_sent[index] = direct_tcp_client_eof[index] = 0;
    direct_tcp_local_close_sent[index] = 0;
    direct_tcp_handle[index] = 0;
    channel_open_pending[index] = 0;
    forwarded_tcpip[index] = 0;
    forwarded_port[index] = 0;
    channel_open[index] = session_ready[index] = 0;
    channel_finish_pending[index] = 0;
    if (cat_stream_active[index] && cat_stream_fd[index]) {
        (void)zx_file_close(cat_stream_fd[index]);
        cat_stream_fd[index] = 0;
    }
    cat_stream_active[index] = cat_stream_interactive[index] = 0;
    if (scp_fd[index]) {
        (void)zx_file_close(scp_fd[index]);
        scp_fd[index] = 0;
    }
    scp_active[index] = scp_state[index] = scp_is_source[index] = 0;
    scp_target_is_directory[index] = scp_write_failed[index] = 0;
    scp_recursive[index] = 0;
    scp_dir_depth[index] = 0;
    for (unsigned int d = 0; d < SCP_MAX_DEPTH; ++d) {
        scp_dir_stack[index][d][0] = 0;
        scp_dir_pos[index][d] = 0;
    }
    scp_path[index][0] = scp_name[index][0] = 0;
    scp_size[index] = scp_remaining[index] = 0;
    scp_header_length[index] = 0;
    pty_terminal[index] = 0;
    pty_attached[index] = pty_exec_mode[index] = 0;
    channel_pending_length[index] = channel_pending_offset[index] = 0;
    command_length[index] = 0;
    session_env_count[index] = 0;
    sftp_active[index] = 0;
    sftp_rx_length[index] = 0;
    if (sftp_file_fd[index]) {
        (void)zx_file_close(sftp_file_fd[index]);
        sftp_file_fd[index] = 0;
    }
    sftp_file_open[index] = sftp_dir_open[index] = 0;
    sftp_file_readable[index] = sftp_file_writable[index] = 0;
    sftp_file_append[index] = 0;
    sftp_file_flags[index] = 0;
    sftp_file_metadata_flags[index] = 0;
    secure_wipe(channel_pending[index], sizeof(channel_pending[index]));
    secure_wipe(command_line[index], sizeof(command_line[index]));
    secure_wipe(session_cwd[index], sizeof(session_cwd[index]));
    secure_wipe(session_file[index], sizeof(session_file[index]));
    secure_wipe(session_env_name[index], sizeof(session_env_name[index]));
    secure_wipe(session_env_value[index], sizeof(session_env_value[index]));
    secure_wipe(sftp_rx[index], sizeof(sftp_rx[index]));
    secure_wipe(sftp_file_path[index], sizeof(sftp_file_path[index]));
    secure_wipe(sftp_directory[index], sizeof(sftp_directory[index]));
    secure_wipe(direct_tcp_receive[index], sizeof(direct_tcp_receive[index]));
    secure_wipe(sftp_scratch, sizeof(sftp_scratch));
    channel_owner[index] = 0;
}

static int copy_path_part(char *output, unsigned int *length,
                          const char *input, unsigned int input_length)
{
    for (unsigned int i = 0; i < input_length; ++i) {
        if (*length >= 127) return 0;
        output[(*length)++] = input[i];
    }
    return 1;
}

static int session_path(unsigned int slot, const char *argument,
                        unsigned int argument_length, char result[64])
{
    char combined[128];
    unsigned int length = 0;
    while (argument_length && *argument == ' ') { ++argument; --argument_length; }
    if (argument_length >= 2 && argument[0] == '"' &&
        argument[argument_length - 1] == '"') {
        ++argument;
        argument_length -= 2;
    }
    if (argument_length && argument[0] == '/') {
        if (!copy_path_part(combined, &length, argument, argument_length)) return 0;
    } else {
        unsigned int cwd_length = bounded_length(session_cwd[channel_index(slot)], 64);
        if (!cwd_length || !copy_path_part(combined, &length,
                session_cwd[channel_index(slot)], cwd_length)) return 0;
        if (length > 1 && combined[length - 1] != '/') combined[length++] = '/';
        if (!copy_path_part(combined, &length, argument, argument_length)) return 0;
    }
    combined[length] = 0;
    unsigned int output_length = 1;
    result[0] = '/';
    for (unsigned int i = 0; i < length;) {
        while (combined[i] == '/') ++i;
        if (!combined[i]) break;
        unsigned int start = i;
        while (combined[i] && combined[i] != '/') ++i;
        unsigned int part_length = i - start;
        if (part_length == 1 && combined[start] == '.') continue;
        if (part_length == 2 && combined[start] == '.' && combined[start + 1] == '.') {
            if (output_length > 1) {
                --output_length;
                while (output_length > 1 && result[output_length - 1] != '/')
                    --output_length;
                if (output_length > 1) --output_length;
            }
            continue;
        }
        if (output_length > 1) {
            if (output_length >= 63) return 0;
            result[output_length++] = '/';
        }
        if (part_length > 63 - output_length) return 0;
        for (unsigned int j = 0; j < part_length; ++j)
            result[output_length++] = combined[start + j];
    }
    result[output_length] = 0;
    return 1;
}

static int shell_parse_command(const unsigned char *command, unsigned int length,
                               const char *name, char arguments[3][64],
                               unsigned int *argument_count)
{
    unsigned int offset = 0, name_length = text_length(name), count = 0;
    while (offset < length && command[offset] == ' ') ++offset;
    unsigned int start = offset;
    while (offset < length && command[offset] != ' ') ++offset;
    if (offset - start != name_length) return 0;
    for (unsigned int i = 0; i < name_length; ++i) {
        unsigned char ch = command[start + i];
        if (ch >= 'A' && ch <= 'Z') ch = (unsigned char)(ch + ('a' - 'A'));
        if (ch != (unsigned char)name[i]) return 0;
    }
    while (offset < length) {
        while (offset < length && command[offset] == ' ') ++offset;
        if (offset == length) break;
        if (count == 3) return -1;
        unsigned char quote = 0;
        if (command[offset] == '\'' || command[offset] == '"')
            quote = command[offset++];
        unsigned int out = 0;
        while (offset < length &&
               (quote ? command[offset] != quote : command[offset] != ' ')) {
            unsigned char ch = command[offset++];
            if (ch < 32 || ch == 127 || ch == 0 || out + 1 >= 64) return -1;
            arguments[count][out++] = (char)ch;
        }
        if (quote) {
            if (offset == length || command[offset++] != quote) return -1;
            if (offset < length && command[offset] != ' ') return -1;
        }
        if (!out) return -1;
        arguments[count][out] = 0;
        ++count;
    }
    *argument_count = count;
    return 1;
}

static unsigned int append_u32(char *buffer, unsigned int offset, unsigned int value)
{
    char digits[10];
    unsigned int count = 0;
    do { digits[count++] = (char)('0' + value % 10); value /= 10; }
    while (value && count < sizeof(digits));
    while (count) buffer[offset++] = digits[--count];
    return offset;
}

static unsigned int append_text_ascii(char *buffer, unsigned int offset,
                                       const char *text)
{
    while (*text) buffer[offset++] = *text++;
    return offset;
}

static unsigned int append_ipv4_ascii(char *buffer, unsigned int offset,
                                      const unsigned char address[4])
{
    for (unsigned int i = 0; i < 4; ++i) {
        if (i != 0) buffer[offset++] = '.';
        offset = append_u32(buffer, offset, address[i]);
    }
    return offset;
}

static unsigned int append_mac_ascii(char *buffer, unsigned int offset,
                                     const unsigned char mac[6])
{
    static const char hex[] = "0123456789abcdef";
    for (unsigned int i = 0; i < 6; ++i) {
        buffer[offset++] = hex[mac[i] >> 4];
        buffer[offset++] = hex[mac[i] & 15];
        if (i != 5) buffer[offset++] = ':';
    }
    return offset;
}

static int parse_ipv4(const char *text, unsigned char address[4])
{
    for (unsigned int part = 0; part < 4; ++part) {
        if (*text < '0' || *text > '9') return 0;
        unsigned int value = 0, digits = 0;
        while (*text >= '0' && *text <= '9') {
            value = value * 10u + (unsigned int)(*text++ - '0');
            if (value > 255 || ++digits > 3) return 0;
        }
        address[part] = (unsigned char)value;
        if (part != 3) {
            if (*text++ != '.') return 0;
        } else if (*text) return 0;
    }
    return 1;
}

static void send_bytes(unsigned int slot, const unsigned char *data,
                       unsigned int length,
                       unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
                       unsigned int output_length[CLIENT_LIMIT],
                       zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    if (channel_pending_offset[channel_index(slot)] == channel_pending_length[channel_index(slot)]) {
        channel_pending_offset[channel_index(slot)] = 0;
        channel_pending_length[channel_index(slot)] = 0;
    } else if (channel_pending_offset[channel_index(slot)]) {
        unsigned int remaining = channel_pending_length[channel_index(slot)] -
                                 channel_pending_offset[channel_index(slot)];
        for (unsigned int i = 0; i < remaining; ++i)
            channel_pending[channel_index(slot)][i] =
                channel_pending[channel_index(slot)][channel_pending_offset[channel_index(slot)] + i];
        channel_pending_offset[channel_index(slot)] = 0;
        channel_pending_length[channel_index(slot)] = remaining;
    }
    unsigned int queued = channel_pending_length[channel_index(slot)] - channel_pending_offset[channel_index(slot)];
    if (length > SSH_CHANNEL_PENDING_MAX - queued) return;
    for (unsigned int i = 0; i < length; ++i)
        channel_pending[channel_index(slot)][channel_pending_length[channel_index(slot)]++] = data[i];
    flush_channel_pending(slot, output, output_length, random);
}

static void put_u32(unsigned char *out, unsigned int value)
{
    out[0] = (unsigned char)(value >> 24);
    out[1] = (unsigned char)(value >> 16);
    out[2] = (unsigned char)(value >> 8);
    out[3] = (unsigned char)value;
}

static unsigned int put_string(unsigned char *out, const unsigned char *data,
                               unsigned int length)
{
    put_u32(out, length);
    for (unsigned int i = 0; i < length; ++i) out[4 + i] = data[i];
    return length + 4;
}

static unsigned int read_u32(const unsigned char *data)
{
    return ((unsigned int)data[0] << 24) | ((unsigned int)data[1] << 16) |
           ((unsigned int)data[2] << 8) | data[3];
}

static int take_string(const unsigned char *data, unsigned int length,
                       unsigned int *offset, const unsigned char **value,
                       unsigned int *value_length)
{
    if (*offset > length || length - *offset < 4) return 0;
    unsigned int size = read_u32(data + *offset);
    *offset += 4;
    if (size > length - *offset) return 0;
    *value = data + *offset;
    *value_length = size;
    *offset += size;
    return 1;
}

static int parse_pty_request(unsigned int slot, const unsigned char *payload,
                             unsigned int length, unsigned int offset)
{
    const unsigned char *term, *modes;
    unsigned int term_length, modes_length;
    if (!take_string(payload, length, &offset, &term, &term_length) ||
        term_length == 0 || length - offset < 16) return 0;
    (void)term;
    offset += 16; /* columns, rows, pixel width, pixel height */
    if (!take_string(payload, length, &offset, &modes, &modes_length) ||
        offset != length) return 0;
    pty_echo[channel_index(slot)] = 1;
    pty_icanon[channel_index(slot)] = 1;
    pty_isig[channel_index(slot)] = 1;
    for (unsigned int i = 0; i < modes_length;) {
        unsigned int opcode = modes[i++];
        if (opcode == 0) return i == modes_length;
        if (modes_length - i < 4) return 0;
        unsigned int value = read_u32(modes + i);
        i += 4;
        if (opcode == 53) pty_echo[channel_index(slot)] = value != 0; /* ECHO */
        else if (opcode == 51) pty_icanon[channel_index(slot)] = value != 0; /* ICANON */
        else if (opcode == 50) pty_isig[channel_index(slot)] = value != 0; /* ISIG */
    }
    return 0; /* RFC 4254 modes must end with TTY_OP_END. */
}

static int same_string(const unsigned char *value, unsigned int length,
                       const char *expected)
{
    unsigned int expected_length = text_length(expected);
    if (length != expected_length) return 0;
    for (unsigned int i = 0; i < length; ++i)
        if (value[i] != (unsigned char)expected[i]) return 0;
    return 1;
}

static int same_string_ci(const unsigned char *value, unsigned int length,
                          const char *expected)
{
    unsigned int expected_length = text_length(expected);
    if (length != expected_length) return 0;
    for (unsigned int i = 0; i < length; ++i) {
        unsigned char ch = value[i];
        if (ch >= 'A' && ch <= 'Z') ch = (unsigned char)(ch + ('a' - 'A'));
        if (ch != (unsigned char)expected[i]) return 0;
    }
    return 1;
}

static int ssh_env_allowed(const unsigned char *name, unsigned int length)
{
    if (same_string(name, length, "TERM") ||
        same_string(name, length, "LANG") ||
        same_string(name, length, "COLORTERM")) return 1;
    return length > 3 && name[0] == 'L' && name[1] == 'C' && name[2] == '_';
}

static int ssh_env_set(unsigned int channel, const unsigned char *name,
                       unsigned int name_length, const unsigned char *value,
                       unsigned int value_length)
{
    if (!ssh_env_allowed(name, name_length) || name_length == 0 ||
        name_length > SSH_SESSION_ENV_NAME_MAX ||
        value_length > SSH_SESSION_ENV_VALUE_MAX) return 0;
    for (unsigned int i = 0; i < name_length; ++i) {
        unsigned char ch = name[i];
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
              (ch >= '0' && ch <= '9') || ch == '_')) return 0;
    }
    for (unsigned int i = 0; i < value_length; ++i)
        if (value[i] < 32 || value[i] > 126) return 0;

    unsigned int index = session_env_count[channel];
    for (unsigned int i = 0; i < session_env_count[channel]; ++i) {
        if (same_string(name, name_length, session_env_name[channel][i])) {
            index = i;
            break;
        }
    }
    if (index == session_env_count[channel]) {
        if (index >= SSH_SESSION_ENV_LIMIT) return 0;
        ++session_env_count[channel];
    }
    for (unsigned int i = 0; i < name_length; ++i)
        session_env_name[channel][index][i] = (char)name[i];
    session_env_name[channel][index][name_length] = 0;
    for (unsigned int i = 0; i < value_length; ++i)
        session_env_value[channel][index][i] = (char)value[i];
    session_env_value[channel][index][value_length] = 0;
    return 1;
}

static int parse_ipv4_literal(const unsigned char *text, unsigned int length,
                              unsigned char address[4])
{
    unsigned int part = 0, value = 0, digits = 0;
    if (!text || !length) return 0;
    for (unsigned int i = 0; i <= length; ++i) {
        unsigned char ch = i == length ? '.' : text[i];
        if (ch >= '0' && ch <= '9') {
            value = value * 10 + (unsigned int)(ch - '0');
            if (value > 255 || ++digits > 3) return 0;
        } else if (ch == '.' && digits && part < 4) {
            address[part++] = (unsigned char)value;
            value = digits = 0;
        } else return 0;
    }
    return part == 4;
}

static int queue_encrypted(unsigned int slot, const unsigned char *payload,
    unsigned long payload_length,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    unsigned char frame[SSH_CONTROL_FRAME_SIZE];
    /* Packet encoding consumes CTR keystream and padding randomness. Build
       against copies so queue backpressure cannot advance crypto state for a
       packet that was never placed on the wire. */
    zx_hmac_drbg_ctx next_random = random[slot];
    int size;
    zx_aes128_ctr_ctx next_aes = cipher_s2c[slot];
    zx_ssh_chachapoly_ctx next_chacha = chacha_s2c[slot];
    zx_ssh_aesgcm_ctx next_aesgcm = aesgcm_s2c[slot];
    if (cipher_s2c_type[slot] == SSH_CIPHER_CHACHAPOLY) {
        size = zx_ssh_chachapoly_encode(sequence_out[slot], &next_chacha,
            &next_random, payload, payload_length, frame, sizeof(frame));
    } else if (cipher_is_gcm(cipher_s2c_type[slot])) {
        size = zx_ssh_aesgcm_encode(&next_aesgcm, &next_random,
            payload, payload_length, frame, sizeof(frame));
    } else {
        size = zx_ssh_packet_encode_aes_ctr(sequence_out[slot],
            &next_aes, packet_mac_type(mac_s2c_type[slot]), mac_s2c[slot],
            &next_random, payload, payload_length, frame, sizeof(frame));
    }
    if (size < 0) {
        write_text("SSH ENCRYPTED TX QUEUE FAILED");
        return 0;
    }
    if (!queue_bytes(output[slot], &output_length[slot], frame,
                     (unsigned int)size)) return 0;
    if (cipher_s2c_type[slot] == SSH_CIPHER_CHACHAPOLY)
        chacha_s2c[slot] = next_chacha;
    else if (cipher_is_gcm(cipher_s2c_type[slot]))
        aesgcm_s2c[slot] = next_aesgcm;
    else
        cipher_s2c[slot] = next_aes;
    random[slot] = next_random;
    ++sequence_out[slot];
    return 1;
}

static int send_channel_data(unsigned int slot, const unsigned char *data,
    unsigned int length,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    unsigned char payload[512];
    if (length > sizeof(payload) - 9 || length > channel_peer_max_packet[channel_index(slot)] ||
        length > channel_peer_window[channel_index(slot)]) return 0;
    payload[0] = 94;
    put_u32(payload + 1, client_channel[channel_index(slot)]);
    unsigned int size = put_string(payload + 5, data, length);
    if (!queue_encrypted(slot, payload, 5 + size, output, output_length, random))
        return 0;
    channel_peer_window[channel_index(slot)] -= length;
    return 1;
}

static void flush_channel_pending(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    while (channel_pending_offset[channel_index(slot)] < channel_pending_length[channel_index(slot)] &&
           channel_peer_window[channel_index(slot)] && channel_peer_max_packet[channel_index(slot)]) {
        unsigned int left = channel_pending_length[channel_index(slot)] - channel_pending_offset[channel_index(slot)];
        /* queue_encrypted() has a 512-byte temporary frame; 430 bytes of
           channel data keeps packet header, padding, and MAC within it. */
        unsigned int chunk = left > 430 ? 430 : left;
        if (chunk > channel_peer_max_packet[channel_index(slot)])
            chunk = channel_peer_max_packet[channel_index(slot)];
        if (chunk > channel_peer_window[channel_index(slot)]) chunk = channel_peer_window[channel_index(slot)];
        if (!chunk || !send_channel_data(slot,
                channel_pending[channel_index(slot)] + channel_pending_offset[channel_index(slot)], chunk,
                output, output_length, random))
            break;
        channel_pending_offset[channel_index(slot)] += chunk;
    }
    if (channel_pending_offset[channel_index(slot)] == channel_pending_length[channel_index(slot)]) {
        channel_pending_offset[channel_index(slot)] = 0;
        channel_pending_length[channel_index(slot)] = 0;
    }
}

static int send_channel_status(unsigned int slot, unsigned int status,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    unsigned char payload[25];
    payload[0] = 98;
    put_u32(payload + 1, client_channel[channel_index(slot)]);
    put_u32(payload + 5, 11);
    for (unsigned int i = 0; i < 11; ++i) payload[9 + i] = "exit-status"[i];
    payload[20] = 0;
    put_u32(payload + 21, status);
    return queue_encrypted(slot, payload, sizeof(payload), output,
                           output_length, random);
}

static int send_channel_close(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    if (channel_close_sent[channel_index(slot)]) return 1;
    unsigned char packet[5] = {96, 0, 0, 0, 0};
    put_u32(packet + 1, client_channel[channel_index(slot)]);
    if (!queue_encrypted(slot, packet, sizeof(packet), output, output_length, random))
        return 0;
    packet[0] = 97;
    if (!queue_encrypted(slot, packet, sizeof(packet), output, output_length, random))
        return 0;
    channel_close_sent[channel_index(slot)] = 1;
    return 1;
}

static void send_channel_open_failure(unsigned int slot, unsigned int peer_channel,
                                      unsigned int reason, const char *description,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    unsigned char packet[128];
    unsigned int offset = 0;
    packet[offset++] = 92;
    put_u32(packet + offset, peer_channel); offset += 4;
    put_u32(packet + offset, reason); offset += 4;
    unsigned int description_length = text_length(description);
    offset += put_string(packet + offset,
        (const unsigned char *)description, description_length);
    offset += put_string(packet + offset, (const unsigned char *)"", 0);
    (void)queue_encrypted(slot, packet, offset, output, output_length, random);
}

static int remote_forward_address_allowed(const unsigned char *address,
                                          unsigned int length) {
    return length == 0 ||
        same_string(address, length, "127.0.0.1") ||
        same_string(address, length, "localhost") ||
        same_string(address, length, "0.0.0.0");
}

static int handle_remote_forward_request(unsigned int slot,
    const unsigned char *name, unsigned int name_length,
    const unsigned char *payload, unsigned int length, unsigned int offset,
    int want_reply, unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT]) {
    int add = same_string(name, name_length, "tcpip-forward");
    int cancel = same_string(name, name_length, "cancel-tcpip-forward");
    if (!add && !cancel) return 0;
    const unsigned char *address;
    unsigned int address_length;
    int valid = take_string(payload, length, &offset, &address, &address_length) &&
                length - offset == 4 && address_length <= 63 &&
                remote_forward_address_allowed(address, address_length);
    unsigned int port = valid ? read_u32(payload + offset) : 0;
    valid = valid && port <= 65535 && (add || port > 0);
    int success = 0;
    int index = -1;
    unsigned short assigned_port = (unsigned short)port;
    if (valid && add) {
        for (unsigned int i = 0; i < SSH_REMOTE_FORWARD_LIMIT; ++i) {
            if (port && remote_forwards[i].active && remote_forwards[i].port == port) {
                index = -2;
                break;
            }
            if (!remote_forwards[i].active && index == -1) index = (int)i;
        }
        int listen_result = -1;
        if (index >= 0) {
            if (port == 0) {
                listen_result = zx_tcp_listen_dynamic();
                if (listen_result > 0 && listen_result <= 65535)
                    assigned_port = (unsigned short)listen_result;
                else
                    listen_result = -1;
            } else if (zx_tcp_listen((unsigned short)port) == 0) {
                listen_result = (int)port;
            }
        }
        if (index >= 0 && listen_result > 0) {
            ssh_remote_forward *forward = &remote_forwards[index];
            forward->active = 1;
            forward->slot = (unsigned char)slot;
            forward->port = assigned_port;
            forward->address_length = (unsigned char)address_length;
            for (unsigned int i = 0; i < address_length; ++i)
                forward->address[i] = address[i];
            success = 1;
            write_text("SSH REMOTE TCP FORWARD LISTENING");
        }
    } else if (valid && cancel) {
        for (unsigned int i = 0; i < SSH_REMOTE_FORWARD_LIMIT; ++i) {
            ssh_remote_forward *forward = &remote_forwards[i];
            if (forward->active && forward->slot == slot && forward->port == port &&
                forward->address_length == address_length) {
                unsigned int j = 0;
                while (j < address_length && forward->address[j] == address[j]) ++j;
                if (j != address_length) continue;
                success = zx_tcp_unlisten((unsigned short)port) == 0;
                forward->active = 0;
                forward->port = 0;
                break;
            }
        }
    }
    if (want_reply) {
        unsigned char reply[5] = { success ? 81 : 82, 0, 0, 0, 0 };
        unsigned int reply_length = 1;
        if (success && add && port == 0) {
            put_u32(reply + 1, assigned_port);
            reply_length = sizeof(reply);
        }
        if (!queue_encrypted(slot, reply, reply_length, output, output_length, random))
            return -1;
    }
    return 1;
}

static int send_forwarded_tcpip_open(unsigned int slot, unsigned int channel,
    const ssh_remote_forward *forward, unsigned int handle,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT]) {
    static const unsigned char type[] = "forwarded-tcpip";
    static const unsigned char default_address[] = "127.0.0.1";
    static const unsigned char originator[] = "0.0.0.0";
    unsigned char packet[160];
    unsigned int offset = 0;
    packet[offset++] = 90;
    offset += put_string(packet + offset, type, sizeof(type) - 1);
    put_u32(packet + offset, server_channel_id[channel]); offset += 4;
    put_u32(packet + offset, SSH_CHANNEL_RX_WINDOW); offset += 4;
    put_u32(packet + offset, SSH_CHANNEL_RX_MAX_PACKET); offset += 4;
    const unsigned char *bind_address = forward->address_length
        ? forward->address : default_address;
    unsigned int bind_length = forward->address_length
        ? forward->address_length : sizeof(default_address) - 1;
    offset += put_string(packet + offset, bind_address, bind_length);
    put_u32(packet + offset, forward->port); offset += 4;
    offset += put_string(packet + offset, originator, sizeof(originator) - 1);
    put_u32(packet + offset, 0); offset += 4;
    channel_open_pending[channel] = 1;
    channel_open[channel] = 0;
    channel_rx_window[channel] = SSH_CHANNEL_RX_WINDOW;
    channel_peer_window[channel] = 0;
    channel_peer_max_packet[channel] = 0;
    forwarded_tcpip[channel] = 1;
    forwarded_port[channel] = forward->port;
    direct_tcp_active[channel] = 1;
    direct_tcp_handle[channel] = handle;
    session_ready[channel] = 1;
    channel_pending_length[channel] = channel_pending_offset[channel] = 0;
    if (!queue_encrypted(slot, packet, offset, output, output_length, random)) {
        release_channel(channel);
        return 0;
    }
    return 1;
}

static void accept_remote_forwarded_connections(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT]) {
    for (unsigned int i = 0; i < SSH_REMOTE_FORWARD_LIMIT; ++i) {
        ssh_remote_forward *forward = &remote_forwards[i];
        if (!forward->active || forward->slot != slot) continue;
        int handle = zx_tcp_accept_connection_on(forward->port);
        if (handle <= 0) continue;
        int allocated = allocate_channel(slot, 0);
        if (allocated < 0) {
            (void)zx_tcp_close_connection((unsigned int)handle);
            continue;
        }
        unsigned int channel = (unsigned int)allocated;
        if (!send_forwarded_tcpip_open(slot, channel, forward,
                                       (unsigned int)handle, output,
                                       output_length, random))
            write_text("SSH REMOTE TCP FORWARD CHANNEL OPEN FAILED");
    }
}

static int send_channel_eof(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    unsigned char packet[5] = {96, 0, 0, 0, 0};
    put_u32(packet + 1, client_channel[channel_index(slot)]);
    return queue_encrypted(slot, packet, sizeof(packet), output,
                           output_length, random);
}

static void service_direct_tcp(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT],
    unsigned char close_after_send[CLIENT_LIMIT])
{
    if (!direct_tcp_active[channel_index(slot)]) return;
    if (sftp_rx_length[channel_index(slot)]) {
        unsigned int count = sftp_rx_length[channel_index(slot)];
        if (count > ZX_SYS_NET_BUFFER_MAX) count = ZX_SYS_NET_BUFFER_MAX;
        int sent = zx_tcp_send_connection(direct_tcp_handle[channel_index(slot)],
                                          sftp_rx[channel_index(slot)], count);
        if (sent > 0) {
            unsigned int remaining = sftp_rx_length[channel_index(slot)] - (unsigned int)sent;
            for (unsigned int i = 0; i < remaining; ++i)
                sftp_rx[channel_index(slot)][i] = sftp_rx[channel_index(slot)][(unsigned int)sent + i];
            sftp_rx_length[channel_index(slot)] = remaining;
            unsigned char adjust[9] = {93, 0, 0, 0, 0, 0, 0, 0, 0};
            put_u32(adjust + 1, server_channel_id[channel_index(slot)]);
            put_u32(adjust + 5, (unsigned int)sent);
            if (queue_encrypted(slot, adjust, sizeof(adjust), output,
                                output_length, random))
                channel_rx_window[channel_index(slot)] += (unsigned int)sent;
            else close_after_send[slot] = 1;
        } else if (sent < 0) {
            direct_tcp_remote_eof[channel_index(slot)] = 1;
        }
    }
    if (direct_tcp_client_eof[channel_index(slot)] &&
        !sftp_rx_length[channel_index(slot)] &&
        !direct_tcp_local_close_sent[channel_index(slot)]) {
        (void)zx_tcp_close_connection(direct_tcp_handle[channel_index(slot)]);
        direct_tcp_local_close_sent[channel_index(slot)] = 1;
    }
    if (!direct_tcp_remote_eof[channel_index(slot)]) {
        int received = zx_tcp_receive_connection(direct_tcp_handle[channel_index(slot)],
            direct_tcp_receive[channel_index(slot)], sizeof(direct_tcp_receive[channel_index(slot)]));
        if (received > 0) {
            send_bytes(slot, direct_tcp_receive[channel_index(slot)], (unsigned int)received,
                       output, output_length, random);
        } else if (received == -2 || received < 0) {
            direct_tcp_remote_eof[channel_index(slot)] = 1;
        }
    }
    /* Preserve byte order: the SSH EOF must follow data that is still waiting
       for the peer's channel window or for room in the encrypted TX queue. */
    if (direct_tcp_remote_eof[channel_index(slot)] && !direct_tcp_eof_sent[channel_index(slot)] &&
        channel_pending_offset[channel_index(slot)] == channel_pending_length[channel_index(slot)]) {
        if (send_channel_eof(slot, output, output_length, random))
            direct_tcp_eof_sent[channel_index(slot)] = 1;
        /* A full encrypted TX buffer is ordinary backpressure. Keep the EOF
           pending and retry after the caller drains queued bytes. */
    }
}

static int sftp_put_string(unsigned char *out, unsigned int *offset,
                           unsigned int capacity, const void *value,
                           unsigned int length)
{
    if (*offset > capacity || capacity - *offset < length + 4) return 0;
    put_u32(out + *offset, length);
    *offset += 4;
    const unsigned char *bytes = value;
    for (unsigned int i = 0; i < length; ++i) out[(*offset)++] = bytes[i];
    return 1;
}

static int sftp_send_packet(unsigned int slot, const unsigned char *body,
                            unsigned int body_length,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    unsigned char packet[SFTP_RESPONSE_MAX];
    if (!body_length || body_length > sizeof(packet) - 4) return 0;
    put_u32(packet, body_length);
    for (unsigned int i = 0; i < body_length; ++i) packet[4 + i] = body[i];
    send_bytes(slot, packet, body_length + 4, output, output_length, random);
    return 1;
}

static void sftp_send_status(unsigned int slot, unsigned int id,
                             unsigned int status, const char *message,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    unsigned char packet[256];
    unsigned int offset = 0;
    packet[offset++] = 101;
    put_u32(packet + offset, id); offset += 4;
    put_u32(packet + offset, status); offset += 4;
    unsigned int message_length = text_length(message);
    (void)sftp_put_string(packet, &offset, sizeof(packet), message, message_length);
    (void)sftp_put_string(packet, &offset, sizeof(packet), "", 0);
    (void)sftp_send_packet(slot, packet, offset, output, output_length, random);
}

static int sftp_send_attributes(unsigned char *packet, unsigned int *offset,
                                unsigned int capacity, unsigned int size,
                                int is_directory)
{
    if (*offset > capacity || capacity - *offset < 17) return 0;
    put_u32(packet + *offset, 5); *offset += 4; /* SIZE | PERMISSIONS */
    put_u32(packet + *offset, 0); *offset += 4;
    put_u32(packet + *offset, size); *offset += 4;
    put_u32(packet + *offset, is_directory ? 0x41ed : 0x81a4); *offset += 4;
    return 1;
}

static int sftp_send_name(unsigned int slot, unsigned int id, const char *name,
                          unsigned int name_length, unsigned int size,
                          int is_directory,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    unsigned char packet[256];
    unsigned int offset = 0;
    packet[offset++] = 104;
    put_u32(packet + offset, id); offset += 4;
    put_u32(packet + offset, 1); offset += 4;
    if (!sftp_put_string(packet, &offset, sizeof(packet), name, name_length) ||
        !sftp_put_string(packet, &offset, sizeof(packet), name, name_length) ||
        !sftp_send_attributes(packet, &offset, sizeof(packet), size, is_directory))
        return 0;
    return sftp_send_packet(slot, packet, offset, output, output_length, random);
}

static int sftp_resolve_path(unsigned int slot, const unsigned char *data,
                             unsigned int length, char path[64])
{
    char argument[128];
    if (length >= sizeof(argument)) return 0;
    for (unsigned int i = 0; i < length; ++i) {
        if (!data[i]) return 0;
        argument[i] = (char)data[i];
    }
    return session_path(slot, argument, length, path);
}

static int sftp_path_is_mutable(const char *path)
{
    /* A logged-in zx account has administrator access. The namespace root
       itself is never a valid file/directory operation target. */
    return path && path[0] == '/' && path[1] != 0;
}

static int sftp_skip_attributes(const unsigned char *packet,
                                unsigned int length, unsigned int *offset)
{
    if (*offset > length || length - *offset < 4) return 0;
    unsigned int flags = read_u32(packet + *offset);
    *offset += 4;
    if (flags & ~0x8000000fu) return 0;
    if (flags & 1u) { if (length - *offset < 8) return 0; *offset += 8; }
    if (flags & 2u) { if (length - *offset < 8) return 0; *offset += 8; }
    if (flags & 4u) { if (length - *offset < 4) return 0; *offset += 4; }
    if (flags & 8u) { if (length - *offset < 8) return 0; *offset += 8; }
    if (flags & 0x80000000u) {
        if (length - *offset < 4) return 0;
        unsigned int count = read_u32(packet + *offset);
        *offset += 4;
        if (count > 32) return 0;
        while (count--) {
            const unsigned char *ignored;
            unsigned int ignored_length;
            if (!take_string(packet, length, offset, &ignored, &ignored_length) ||
                !take_string(packet, length, offset, &ignored, &ignored_length)) return 0;
        }
    }
    return 1;
}

static int sftp_get_attributes(const char *path,
                               unsigned int *size,
                               int *is_directory)
{
    int fd = zx_file_open(path, ZX_O_READ);
    if (fd >= 0) {
        long long file_size = zx_file_seek(fd, 0, ZX_SEEK_END);
        (void)zx_file_close(fd);
        if (file_size >= 0 && (unsigned long long)file_size <= 0xffffffffULL) {
            *size = (unsigned int)file_size;
            *is_directory = 0;
            return 1;
        }
    }
    zx_dir_entry entry;
    if (zx_list_directory(path, &entry, 1) >= 0) {
        *size = 0;
        *is_directory = 1;
        return 1;
    }
    return 0;
}

static int sftp_write_all(int fd, const unsigned char *data,
                          unsigned int length)
{
    unsigned int done = 0;
    while (done < length) {
        int written = zx_file_write(fd, data + done, length - done);
        if (written <= 0) return 0;
        done += (unsigned int)written;
    }
    return 1;
}

static int sftp_write_zeros(int fd, unsigned int length)
{
    static const unsigned char zeros[512] = {0};
    while (length) {
        unsigned int chunk = length < sizeof(zeros) ? length : (unsigned int)sizeof(zeros);
        if (!sftp_write_all(fd, zeros, chunk)) return 0;
        length -= chunk;
    }
    return 1;
}

static void sftp_handle_request(unsigned int slot, const unsigned char *packet,
                                unsigned int length,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    if (!length) return;
    unsigned char response[SFTP_RESPONSE_MAX];
    unsigned int offset = 1, response_length = 0;
    unsigned int type = packet[0];
    if (type == 1) { /* SSH_FXP_INIT */
        if (length != 5) { sftp_active[channel_index(slot)] = 0; return; }
        response[0] = 2; /* SSH_FXP_VERSION */
        put_u32(response + 1, 3);
        /* SFTP v3 VERSION has no extension count: extensions, when present,
           are encoded as name/data string pairs until the packet ends. */
        (void)sftp_send_packet(slot, response, 5, output, output_length, random);
        return;
    }
    if (length < 5) { sftp_active[channel_index(slot)] = 0; return; }
    unsigned int id = read_u32(packet + 1);
    offset = 5;
    const unsigned char *value;
    unsigned int value_length;
    char path[64] = {0};

    if (type == 16 || type == 17 || type == 7 || type == 11) {
        if (!take_string(packet, length, &offset, &value, &value_length) ||
            offset != length || !sftp_resolve_path(slot, value, value_length, path) ||
            !(path[0] == '/')) {
            sftp_send_status(slot, id, 2, "Invalid or missing path", output,
                             output_length, random);
            return;
        }
        unsigned int size;
        int is_directory;
        int exists = sftp_get_attributes(path, &size, &is_directory);
        if (!exists) {
            sftp_send_status(slot, id, 2, "No such file or directory", output,
                             output_length, random);
            return;
        }
        if (type == 11) { /* SSH_FXP_OPENDIR */
            int count = zx_list_directory(path, sftp_directory[channel_index(slot)], ZX_SYS_DIR_MAX);
            if (count < 0) {
                sftp_send_status(slot, id, 2, "Not a directory", output,
                                 output_length, random);
                return;
            }
            sftp_dir_open[channel_index(slot)] = 1;
            sftp_dir_count[channel_index(slot)] = (unsigned int)count;
            sftp_dir_offset[channel_index(slot)] = 0;
            unsigned char handle[4] = {0, 0, 0, 2};
            response[0] = 102; put_u32(response + 1, id);
            response_length = 5;
            if (!sftp_put_string(response, &response_length, sizeof(response),
                                 handle, sizeof(handle))) return;
            (void)sftp_send_packet(slot, response, response_length,
                                   output, output_length, random);
            return;
        }
        if (type == 17 || type == 7) { /* STAT / LSTAT */
            response[0] = 105; put_u32(response + 1, id); response_length = 5;
            if (sftp_send_attributes(response, &response_length, sizeof(response),
                                     size, is_directory))
                (void)sftp_send_packet(slot, response, response_length,
                                       output, output_length, random);
            return;
        }
        /* REALPATH: return the normalized absolute path. */
        unsigned int canonical_length = bounded_length(path, sizeof(path));
        (void)sftp_send_name(slot, id, path, canonical_length, size, is_directory,
                             output, output_length, random);
        return;
    }

    if (type == 3) { /* SSH_FXP_OPEN */
        unsigned int flags;
        if (!take_string(packet, length, &offset, &value, &value_length) ||
            !sftp_resolve_path(slot, value, value_length, path) ||
            length - offset < 4) {
            sftp_send_status(slot, id, 2, "Invalid path", output,
                             output_length, random);
            return;
        }
        flags = read_u32(packet + offset); offset += 4;
        if (!sftp_skip_attributes(packet, length, &offset) || offset != length ||
            !flags || (flags & ~0x3fu) ||
            ((flags & 4u) && !(flags & 2u)) ||
            ((flags & 16u) && !(flags & 2u))) {
            sftp_send_status(slot, id, 5, "Malformed open request", output,
                             output_length, random);
            return;
        }
        int want_read = (flags & 1u) != 0;
        int want_write = (flags & 2u) != 0;
        int can_create = (flags & 8u) != 0;
        int exclusive = (flags & 32u) != 0;
        if (sftp_file_open[channel_index(slot)] || !(path[0] == '/') ||
            (want_write && !sftp_path_is_mutable(path))) {
            sftp_send_status(slot, id, 3, "Permission denied", output,
                             output_length, random);
            return;
        }
        int probe = zx_file_open(path, ZX_O_READ);
        int exists = probe >= 0;
        if (probe >= 0) (void)zx_file_close(probe);
        if (exists && exclusive) {
            sftp_send_status(slot, id, 4, "File already exists", output,
                             output_length, random);
            return;
        }
        if (!exists && !can_create) {
            sftp_send_status(slot, id, 2, "No such file", output,
                             output_length, random);
            return;
        }
        unsigned int open_flags = 0;
        if (want_read) open_flags |= ZX_O_READ;
        if (want_write) open_flags |= ZX_O_WRITE;
        if (can_create) open_flags |= ZX_O_CREATE;
        if (flags & 16u) open_flags |= ZX_O_TRUNC;
        if (flags & 4u) open_flags |= ZX_O_APPEND;
        int fd = zx_file_open(path, open_flags);
        if (fd < 0) {
            sftp_send_status(slot, id, exists ? 3 : 2,
                             exists ? "Permission denied" : "No such file",
                             output, output_length, random);
            return;
        }
        long long opened_size = zx_file_seek(fd, 0, ZX_SEEK_END);
        if (opened_size < 0 || (unsigned long long)opened_size > 0xffffffffULL) {
            (void)zx_file_close(fd);
            sftp_send_status(slot, id, 4, "Could not determine file size",
                             output, output_length, random);
            return;
        }
        unsigned int channel = channel_index(slot);
        sftp_file_fd[channel] = fd;
        sftp_file_flags[channel] = open_flags &
            (unsigned int)(ZX_O_READ | ZX_O_WRITE | ZX_O_APPEND);
        sftp_file_metadata_flags[channel] = 0;
        sftp_file_mode[channel] = sftp_file_atime[channel] = sftp_file_mtime[channel] = 0;
        sftp_file_open[channel] = 1;
        sftp_file_readable[channel] = (unsigned char)want_read;
        sftp_file_writable[channel] = (unsigned char)want_write;
        sftp_file_append[channel] = (unsigned char)((flags & 4u) != 0);
        sftp_file_size[channel] = (unsigned int)opened_size;
        unsigned int path_length = bounded_length(path, sizeof(path));
        for (unsigned int i = 0; i <= path_length; ++i)
            sftp_file_path[channel][i] = path[i];
        unsigned char handle[4] = {0, 0, 0, 1};
        response[0] = 102; put_u32(response + 1, id); response_length = 5;
        if (sftp_put_string(response, &response_length, sizeof(response),
                            handle, sizeof(handle)))
            (void)sftp_send_packet(slot, response, response_length,
                                   output, output_length, random);
        return;
    }

    if (type == 12) { /* SSH_FXP_READDIR */
        if (!take_string(packet, length, &offset, &value, &value_length) ||
            offset != length || value_length != 4 || value[3] != 2 ||
            !sftp_dir_open[channel_index(slot)]) {
            sftp_send_status(slot, id, 4, "Invalid directory handle", output,
                             output_length, random);
            return;
        }
        if (sftp_dir_offset[channel_index(slot)] >= sftp_dir_count[channel_index(slot)]) {
            sftp_send_status(slot, id, 1, "End of directory", output,
                             output_length, random);
            return;
        }
        response[0] = 104; put_u32(response + 1, id); response_length = 9;
        unsigned int count_position = response_length - 4;
        unsigned int count = 0;
        while (count < 16 && sftp_dir_offset[channel_index(slot)] < sftp_dir_count[channel_index(slot)]) {
            zx_dir_entry *entry = &sftp_directory[channel_index(slot)][sftp_dir_offset[channel_index(slot)]++];
            unsigned int name_length = bounded_length(entry->name, sizeof(entry->name));
            if (!sftp_put_string(response, &response_length, sizeof(response),
                                 entry->name, name_length) ||
                !sftp_put_string(response, &response_length, sizeof(response),
                                 entry->name, name_length) ||
                !sftp_send_attributes(response, &response_length, sizeof(response),
                    entry->size, entry->is_directory != 0)) {
                sftp_active[channel_index(slot)] = 0;
                return;
            }
            ++count;
        }
        put_u32(response + count_position, count);
        (void)sftp_send_packet(slot, response, response_length,
                               output, output_length, random);
        return;
    }

    if (type == 6) { /* SSH_FXP_WRITE */
        unsigned long long file_offset;
        if (!take_string(packet, length, &offset, &value, &value_length) ||
            value_length != 4 || value[3] != 1 || !sftp_file_open[channel_index(slot)] ||
            !sftp_file_writable[channel_index(slot)] || length - offset < 8) {
            sftp_send_status(slot, id, 3, "Invalid or read-only file handle",
                             output, output_length, random);
            return;
        }
        file_offset = ((unsigned long long)read_u32(packet + offset) << 32) |
                      read_u32(packet + offset + 4);
        offset += 8;
        if (!take_string(packet, length, &offset, &value, &value_length) ||
            offset != length) {
            sftp_send_status(slot, id, 5, "Malformed write request", output,
                             output_length, random);
            return;
        }
        unsigned int channel = channel_index(slot);
        if (sftp_file_append[channel]) file_offset = sftp_file_size[channel];
        if (file_offset > 0xffffffffULL ||
            value_length > 0xffffffffULL - file_offset) {
            sftp_send_status(slot, id, 4, "File too large", output,
                             output_length, random);
            return;
        }
        unsigned int write_offset = (unsigned int)file_offset;
        int fd = sftp_file_fd[channel];
        if (!fd) {
            sftp_send_status(slot, id, 3, "Invalid file handle", output,
                             output_length, random);
            return;
        }
        if (write_offset > sftp_file_size[channel]) {
            unsigned int fill = write_offset - sftp_file_size[channel];
            if (zx_file_seek(fd, (long long)sftp_file_size[channel],
                             ZX_SEEK_SET) < 0 ||
                !sftp_write_zeros(fd, fill)) {
                sftp_send_status(slot, id, 4, "Could not extend file", output,
                                 output_length, random);
                return;
            }
            sftp_file_size[channel] = write_offset;
        }
        if (zx_file_seek(fd, (long long)write_offset, ZX_SEEK_SET) < 0 ||
            !sftp_write_all(fd, value, value_length)) {
            sftp_send_status(slot, id, 4, "Could not write file", output,
                             output_length, random);
            return;
        }
        unsigned int new_size = write_offset + value_length;
        if (new_size > sftp_file_size[channel]) sftp_file_size[channel] = new_size;
        sftp_send_status(slot, id, 0, "", output, output_length, random);
        return;
    }

    if (type == 10) { /* SSH_FXP_FSETSTAT */
        unsigned int flags, metadata_flags = 0, mode = 0, atime = 0, mtime = 0;
        if (!take_string(packet, length, &offset, &value, &value_length) ||
            value_length != 4 || value[3] != 1 || offset > length ||
            length - offset < 4 || !sftp_file_open[channel_index(slot)] ||
            !sftp_file_writable[channel_index(slot)]) {
            sftp_send_status(slot, id, 3, "Invalid or read-only file handle",
                             output, output_length, random);
            return;
        }
        flags = read_u32(packet + offset); offset += 4;
        if (flags & ~0x8000000fu) {
            sftp_send_status(slot, id, 8, "Unsupported file attributes",
                             output, output_length, random);
            return;
        }
        if (flags & 1u) {
            if (length - offset < 8) goto malformed_fsetstat;
            unsigned long long new_size =
                ((unsigned long long)read_u32(packet + offset) << 32) |
                read_u32(packet + offset + 4);
            offset += 8;
            unsigned int channel = channel_index(slot);
            if (new_size != sftp_file_size[channel]) {
                if (new_size > 0xffffffffu ||
                    zx_file_resize(sftp_file_fd[channel], (zx_size_t)new_size) != 0) {
                    sftp_send_status(slot, id, 4, "Could not resize file",
                                     output, output_length, random);
                    return;
                }
                sftp_file_size[channel] = (unsigned int)new_size;
            }
        }
        if (flags & 2u) {
            if (length - offset < 8) goto malformed_fsetstat;
            offset += 8; /* uid/gid have no meaning in the single-user OS yet */
        }
        if (flags & 4u) {
            if (length - offset < 4) goto malformed_fsetstat;
            mode = read_u32(packet + offset); offset += 4;
            metadata_flags |= 4u;
        }
        if (flags & 8u) {
            if (length - offset < 8) goto malformed_fsetstat;
            atime = read_u32(packet + offset);
            mtime = read_u32(packet + offset + 4);
            offset += 8;
            metadata_flags |= 8u;
        }
        if (flags & 0x80000000u) {
            if (length - offset < 4) goto malformed_fsetstat;
            unsigned int count = read_u32(packet + offset); offset += 4;
            if (count > 32) goto malformed_fsetstat;
            while (count--) {
                const unsigned char *ignored;
                unsigned int ignored_length;
                if (!take_string(packet, length, &offset, &ignored, &ignored_length) ||
                    !take_string(packet, length, &offset, &ignored, &ignored_length))
                    goto malformed_fsetstat;
            }
        }
        if (offset != length) goto malformed_fsetstat;
        sftp_file_metadata_flags[channel_index(slot)] |= (unsigned char)metadata_flags;
        if (metadata_flags & 4u) sftp_file_mode[channel_index(slot)] = mode;
        if (metadata_flags & 8u) {
            sftp_file_atime[channel_index(slot)] = atime;
            sftp_file_mtime[channel_index(slot)] = mtime;
        }
        sftp_send_status(slot, id, 0, "", output, output_length, random);
        return;

malformed_fsetstat:
        sftp_send_status(slot, id, 5, "Malformed FSETSTAT request",
                         output, output_length, random);
        return;
    }

    if (type == 5) { /* SSH_FXP_READ */
        unsigned long long file_offset;
        unsigned int requested;
        if (!take_string(packet, length, &offset, &value, &value_length) ||
            value_length != 4 || value[3] != 1 || !sftp_file_open[channel_index(slot)] ||
            !sftp_file_readable[channel_index(slot)] ||
            length - offset < 12) {
            sftp_send_status(slot, id, 4, "Invalid file handle", output,
                             output_length, random);
            return;
        }
        file_offset = ((unsigned long long)read_u32(packet + offset) << 32) |
                      read_u32(packet + offset + 4);
        requested = read_u32(packet + offset + 8); offset += 12;
        if (offset != length || file_offset >= sftp_file_size[channel_index(slot)]) {
            sftp_send_status(slot, id, 1, "End of file", output,
                             output_length, random);
            return;
        }
        unsigned int channel = channel_index(slot);
        unsigned int available = sftp_file_size[channel] - (unsigned int)file_offset;
        unsigned int data_length = requested;
        if (data_length > available) data_length = available;
        if (data_length > SFTP_READ_MAX) data_length = SFTP_READ_MAX;
        if (!data_length) {
            sftp_send_status(slot, id, 1, "End of file", output,
                             output_length, random);
            return;
        }
        int fd = sftp_file_fd[channel];
        if (!fd || zx_file_seek(fd, (long long)file_offset, ZX_SEEK_SET) < 0) {
            sftp_send_status(slot, id, 4, "Could not read file", output,
                             output_length, random);
            return;
        }
        unsigned int got = 0;
        while (got < data_length) {
            int count = zx_file_read(fd, sftp_scratch + got, data_length - got);
            if (count <= 0) break;
            got += (unsigned int)count;
        }
        if (!got) {
            sftp_send_status(slot, id, 1, "End of file", output,
                             output_length, random);
            return;
        }
        response[0] = 103; put_u32(response + 1, id); response_length = 5;
        if (!sftp_put_string(response, &response_length, sizeof(response),
                             sftp_scratch, got)) return;
        (void)sftp_send_packet(slot, response, response_length,
                               output, output_length, random);
        return;
    }

    if (type == 4) { /* SSH_FXP_CLOSE */
        if (!take_string(packet, length, &offset, &value, &value_length) ||
            offset != length || value_length != 4) {
            sftp_send_status(slot, id, 4, "Invalid handle", output,
                             output_length, random);
            return;
        }
        if (value[3] == 1 && sftp_file_open[channel_index(slot)]) {
            unsigned int channel = channel_index(slot);
            int failed = 0;
            if (sftp_file_fd[channel] &&
                zx_file_close(sftp_file_fd[channel]) != 0) failed = 1;
            sftp_file_fd[channel] = 0;
            unsigned int times[2] = {sftp_file_atime[channel], sftp_file_mtime[channel]};
            if (sftp_file_metadata_flags[channel] &&
                zx_set_file_metadata(sftp_file_path[channel],
                    sftp_file_metadata_flags[channel], sftp_file_mode[channel],
                    times) != 0) failed = 1;
            sftp_file_open[channel] = 0;
            sftp_file_readable[channel] = sftp_file_writable[channel] = 0;
            sftp_file_append[channel] = 0;
            sftp_file_flags[channel] = 0;
            sftp_file_metadata_flags[channel] = 0;
            if (failed) {
                sftp_send_status(slot, id, 4, "Could not finish file", output,
                                 output_length, random);
                return;
            }
        } else if (value[3] == 2 && sftp_dir_open[channel_index(slot)]) sftp_dir_open[channel_index(slot)] = 0;
        else {
            sftp_send_status(slot, id, 4, "Unknown handle", output,
                             output_length, random);
            return;
        }
        sftp_send_status(slot, id, 0, "", output, output_length, random);
        return;
    }

    if (type == 8) { /* SSH_FXP_FSTAT */
        if (!take_string(packet, length, &offset, &value, &value_length) ||
            offset != length || value_length != 4 || value[3] != 1 ||
            !sftp_file_open[channel_index(slot)]) {
            sftp_send_status(slot, id, 4, "Invalid file handle", output,
                             output_length, random);
            return;
        }
        response[0] = 105; put_u32(response + 1, id); response_length = 5;
        if (sftp_send_attributes(response, &response_length, sizeof(response),
                                 sftp_file_size[channel_index(slot)], 0))
            (void)sftp_send_packet(slot, response, response_length,
                                   output, output_length, random);
        return;
    }

    if (type == 13 || type == 14 || type == 15) { /* REMOVE / MKDIR / RMDIR */
        if (!take_string(packet, length, &offset, &value, &value_length) ||
            !sftp_resolve_path(slot, value, value_length, path) ||
            !sftp_path_is_mutable(path)) {
            sftp_send_status(slot, id, 3, "Permission denied", output,
                             output_length, random);
            return;
        }
        int valid = type == 14 ? sftp_skip_attributes(packet, length, &offset) : 1;
        if (!valid || offset != length) {
            sftp_send_status(slot, id, 5, "Malformed path request", output,
                             output_length, random);
            return;
        }
        int changed = type == 14 ? zx_make_directory(path) == 0 :
                      zx_delete_path(path) == 0;
        sftp_send_status(slot, id, changed ? 0 : 4,
                         changed ? "" : "Filesystem operation failed",
                         output, output_length, random);
        return;
    }

    if (type == 18) { /* SSH_FXP_RENAME */
        const unsigned char *destination;
        unsigned int destination_length;
        char destination_path[64];
        if (!take_string(packet, length, &offset, &value, &value_length) ||
            !sftp_resolve_path(slot, value, value_length, path) ||
            !take_string(packet, length, &offset, &destination,
                         &destination_length) || offset != length ||
            !sftp_resolve_path(slot, destination, destination_length,
                               destination_path) || !(path[0] == '/') ||
            !sftp_path_is_mutable(path) ||
            !sftp_path_is_mutable(destination_path)) {
            sftp_send_status(slot, id, 3, "Permission denied", output,
                             output_length, random);
            return;
        }
        /* FAT16 rename handles an in-directory rename; move also supports
           transferring regular files between directories. */
        int renamed = zx_rename_path(path, destination_path) == 0;
        if (!renamed) renamed = zx_move_file(path, destination_path) == 0;
        sftp_send_status(slot, id, renamed ? 0 : 4,
                         renamed ? "" : "Rename failed", output,
                         output_length, random);
        return;
    }

    sftp_send_status(slot, id, 8, "Operation unsupported", output,
                     output_length, random);
}

static void sftp_handle_stream(unsigned int slot, const unsigned char *data,
                               unsigned int length,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    for (unsigned int i = 0; i < length && sftp_active[channel_index(slot)]; ++i) {
        if (sftp_rx_length[channel_index(slot)] >= sizeof(sftp_rx[channel_index(slot)])) {
            sftp_active[channel_index(slot)] = 0;
            return;
        }
        sftp_rx[channel_index(slot)][sftp_rx_length[channel_index(slot)]++] = data[i];
        if (sftp_rx_length[channel_index(slot)] < 4) continue;
        unsigned int packet_length = read_u32(sftp_rx[channel_index(slot)]);
        if (packet_length == 0 || packet_length > SFTP_PACKET_MAX - 4) {
            sftp_active[channel_index(slot)] = 0;
            return;
        }
        if (sftp_rx_length[channel_index(slot)] == packet_length + 4) {
            sftp_handle_request(slot, sftp_rx[channel_index(slot)] + 4, packet_length,
                                output, output_length, random);
            sftp_rx_length[channel_index(slot)] = 0;
        }
    }
}

static void scp_send_error(unsigned int slot, const char *message,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    unsigned char line[128];
    unsigned int used = 0;
    line[used++] = 1;
    for (const char *text = "scp: "; *text && used + 1 < sizeof(line); ++text)
        line[used++] = (unsigned char)*text;
    for (const char *text = message; *text && used + 1 < sizeof(line); ++text)
        line[used++] = (unsigned char)*text;
    line[used++] = '\n';
    send_bytes(slot, line, used, output, output_length, random);
}

static void scp_close_file(unsigned int channel)
{
    if (scp_fd[channel]) {
        (void)zx_file_close(scp_fd[channel]);
        scp_fd[channel] = 0;
    }
}

static void scp_finish(unsigned int channel, unsigned int status)
{
    if (!scp_active[channel]) return;
    scp_close_file(channel);
    scp_active[channel] = 0;
    scp_state[channel] = SCP_STATE_IDLE;
    scp_is_source[channel] = 0;
    scp_target_is_directory[channel] = 0;
    scp_write_failed[channel] = 0;
    scp_recursive[channel] = 0;
    scp_dir_depth[channel] = 0;
    scp_remaining[channel] = 0;
    scp_header_length[channel] = 0;
    session_ready[channel] = 0;
    channel_finish_pending[channel] = 1;
    channel_finish_status[channel] = status;
}

static int scp_next_token(const unsigned char *command, unsigned int length,
                          unsigned int *offset, char token[64])
{
    while (*offset < length && command[*offset] == ' ') ++*offset;
    if (*offset >= length) return 0;
    unsigned char quote = 0;
    if (command[*offset] == '\'' || command[*offset] == '"')
        quote = command[(*offset)++];
    unsigned int used = 0;
    while (*offset < length) {
        unsigned char ch = command[*offset];
        if (quote ? ch == quote : ch == ' ') break;
        if (ch < 32 || ch == 127 || ch == 0 || used + 1 >= 64) return -1;
        token[used++] = (char)ch;
        ++*offset;
    }
    if (quote) {
        if (*offset >= length || command[(*offset)++] != quote) return -1;
    }
    if (!used) return -1;
    token[used] = 0;
    return 1;
}

static int scp_parse_record_header(const unsigned char *line, unsigned int length,
                                   unsigned char kind,
                                   unsigned long long *size, char name[64])
{
    if (length < 7 || line[0] != kind) return 0;
    for (unsigned int i = 1; i <= 4; ++i)
        if (line[i] < '0' || line[i] > '7') return 0;
    if (line[5] != ' ') return 0;
    unsigned int offset = 6;
    if (offset >= length || line[offset] < '0' || line[offset] > '9')
        return 0;
    unsigned long long value = 0;
    while (offset < length && line[offset] != ' ') {
        if (line[offset] < '0' || line[offset] > '9') return 0;
        value = value * 10u + (unsigned long long)(line[offset] - '0');
        if (value > 0xffffffffULL) return 0;
        ++offset;
    }
    if (offset >= length || line[offset] != ' ') return 0;
    ++offset;
    if (offset >= length) return 0;
    unsigned int name_length = length - offset;
    if (line[length - 1] == '\r') {
        --name_length;
        if (!name_length) return 0;
    }
    if (name_length >= 64) return 0;
    for (unsigned int i = 0; i < name_length; ++i) {
        unsigned char ch = line[offset + i];
        if (ch == '/' || ch == '\\' || ch < 32 || ch == 127) return 0;
    }
    if ((name_length == 1 && line[offset] == '.') ||
        (name_length == 2 && line[offset] == '.' &&
         line[offset + 1] == '.')) return 0;
    for (unsigned int i = 0; i < name_length; ++i)
        name[i] = (char)line[offset + i];
    name[name_length] = 0;
    *size = value;
    return 1;
}

static int scp_join_path(char result[64], const char *base, const char *name)
{
    unsigned int base_length = bounded_length(base, 64);
    unsigned int name_length = text_length(name);
    int separator = base_length > 1 && base[base_length - 1] != '/';
    if (base_length + (separator ? 1u : 0u) + name_length + 1u > 64u)
        return 0;
    unsigned int used = 0;
    for (unsigned int i = 0; i < base_length; ++i) result[used++] = base[i];
    if (separator) result[used++] = '/';
    for (unsigned int i = 0; i < name_length; ++i) result[used++] = name[i];
    result[used] = 0;
    return 1;
}

static int scp_start(unsigned int slot, const unsigned char *command,
    unsigned int length,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    unsigned int offset = 0;
    char token[64];
    int status = scp_next_token(command, length, &offset, token);
    if (status <= 0) return 0;
    if (!same_string_ci((const unsigned char *)token, text_length(token), "scp"))
        return 0;
    int to_sink = 0, from_source = 0, target_should_be_directory = 0;
    int recursive = 0;
    char raw_path[64];
    int have_path = 0;
    for (;;) {
        status = scp_next_token(command, length, &offset, token);
        if (status == 0) break;
        if (status < 0) return 0;
        if (same_string((const unsigned char *)token, text_length(token), "--"))
            continue;
        if (token[0] == '-' && token[1]) {
            for (unsigned int i = 1; token[i]; ++i) {
                if (token[i] == 't') to_sink = 1;
                else if (token[i] == 'f') from_source = 1;
                else if (token[i] == 'd') target_should_be_directory = 1;
                else if (token[i] == 'r') recursive = 1;
                /* -p, -v and other client flags are accepted. */
            }
        } else {
            if (have_path) return 0;
            unsigned int used = text_length(token);
            if (used >= sizeof(raw_path)) return 0;
            for (unsigned int i = 0; i <= used; ++i) raw_path[i] = token[i];
            have_path = 1;
        }
    }
    if (!have_path || to_sink == from_source) return 0;
    char path[64];
    if (!session_path(slot, raw_path, text_length(raw_path), path)) {
        scp_send_error(slot, "invalid path", output, output_length, random);
        return 1;
    }
    zx_dir_entry probe[1];
    int is_directory = zx_list_directory(path, probe, 1) >= 0;
    unsigned int raw_length = text_length(raw_path);
    int trailing_slash = raw_length > 0 && raw_path[raw_length - 1] == '/';
    unsigned int channel = channel_index(slot);
    if (scp_active[channel]) return 0;
    scp_recursive[channel] = (unsigned char)recursive;
    scp_dir_depth[channel] = 0;
    for (unsigned int d = 0; d < SCP_MAX_DEPTH; ++d) {
        scp_dir_stack[channel][d][0] = 0;
        scp_dir_pos[channel][d] = 0;
    }
    if (to_sink) {
        if (target_should_be_directory && !is_directory) {
            scp_send_error(slot, "target is not a directory",
                           output, output_length, random);
            return 1;
        }
        if (trailing_slash && !is_directory) {
            scp_send_error(slot, "target directory does not exist",
                           output, output_length, random);
            return 1;
        }
        scp_active[channel] = 1;
        scp_state[channel] = SCP_STATE_UPLOAD_HEADER;
        scp_is_source[channel] = 0;
        scp_target_is_directory[channel] = (unsigned char)is_directory;
        scp_write_failed[channel] = 0;
        scp_fd[channel] = 0;
        scp_size[channel] = scp_remaining[channel] = 0;
        scp_header_length[channel] = 0;
        scp_name[channel][0] = 0;
        unsigned int path_length = bounded_length(path, 64);
        for (unsigned int i = 0; i <= path_length; ++i)
            scp_path[channel][i] = path[i];
        unsigned char zero = 0;
        send_bytes(slot, &zero, 1, output, output_length, random);
        return -3;
    }
    unsigned int path_length = text_length(path);
    unsigned int name_start = 0;
    for (unsigned int i = 0; i < path_length; ++i)
        if (path[i] == '/') name_start = i + 1;
    unsigned int name_length = path_length - name_start;
    if (!name_length || name_length >= 64) {
        scp_send_error(slot, "source name is too long",
                       output, output_length, random);
        return 1;
    }
    if (is_directory && !recursive) {
        scp_send_error(slot, "source is a directory (use -r for recursive scp)",
                       output, output_length, random);
        return 1;
    }
    if (is_directory) {
        scp_active[channel] = 1;
        scp_state[channel] = SCP_STATE_DOWNLOAD_INITIAL;
        scp_is_source[channel] = 1;
        scp_target_is_directory[channel] = 0;
        scp_write_failed[channel] = 0;
        scp_fd[channel] = 0;
        scp_size[channel] = scp_remaining[channel] = 0;
        scp_header_length[channel] = 0;
        scp_dir_depth[channel] = 1;
        scp_dir_pos[channel][0] = 0;
        for (unsigned int i = 0; i <= path_length; ++i)
            scp_dir_stack[channel][0][i] = path[i];
        for (unsigned int i = 0; i <= name_length; ++i)
            scp_name[channel][i] = path[name_start + i];
        return -3;
    }
    int fd = zx_file_open(path, ZX_O_READ);
    if (fd < 0) {
        scp_send_error(slot, "cannot open source file",
                       output, output_length, random);
        return 1;
    }
    long long file_size = zx_file_seek(fd, 0, ZX_SEEK_END);
    if (file_size < 0 || (unsigned long long)file_size > 0xffffffffULL ||
        zx_file_seek(fd, 0, ZX_SEEK_SET) < 0) {
        (void)zx_file_close(fd);
        scp_send_error(slot, "cannot determine source size",
                       output, output_length, random);
        return 1;
    }
    scp_active[channel] = 1;
    scp_state[channel] = SCP_STATE_DOWNLOAD_INITIAL;
    scp_is_source[channel] = 1;
    scp_target_is_directory[channel] = 0;
    scp_write_failed[channel] = 0;
    scp_fd[channel] = fd;
    scp_size[channel] = scp_remaining[channel] = (unsigned long long)file_size;
    scp_header_length[channel] = 0;
    scp_dir_depth[channel] = 0;
    for (unsigned int i = 0; i <= name_length; ++i)
        scp_name[channel][i] = path[name_start + i];
    return -3;
}

static void scp_upload_input(unsigned int slot, unsigned int channel,
    const unsigned char *data, unsigned int length,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    while (length) {
        if (scp_state[channel] == SCP_STATE_UPLOAD_HEADER) {
            unsigned char ch = data[0];
            if (!scp_header_length[channel] && ch == 0) {
                if (scp_dir_depth[channel]) {
                    scp_send_error(slot, "unexpected end of directory",
                                   output, output_length, random);
                    scp_finish(channel, 1);
                    return;
                }
                unsigned char zero = 0;
                send_bytes(slot, &zero, 1, output, output_length, random);
                scp_finish(channel, 0);
                return;
            }
            if (ch == '\n') {
                unsigned int header_length = scp_header_length[channel];
                scp_header_length[channel] = 0;
                ++data;
                --length;
                if (!header_length) {
                    scp_send_error(slot, "empty control record",
                                   output, output_length, random);
                    scp_finish(channel, 1);
                    return;
                }
                if (scp_header[channel][0] == 'T') {
                    unsigned char zero = 0;
                    send_bytes(slot, &zero, 1, output, output_length, random);
                    continue;
                }
                unsigned char kind = scp_header[channel][0];
                if (kind == 'D' || kind == 'E') {
                    if (!scp_recursive[channel]) {
                        scp_send_error(slot, "recursive scp is not enabled",
                                       output, output_length, random);
                        scp_finish(channel, 1);
                        return;
                    }
                    if (kind == 'E') {
                        if (!scp_dir_depth[channel]) {
                            scp_send_error(slot, "unexpected E control record",
                                           output, output_length, random);
                            scp_finish(channel, 1);
                            return;
                        }
                        --scp_dir_depth[channel];
                        unsigned char zero = 0;
                        send_bytes(slot, &zero, 1, output, output_length, random);
                        continue;
                    }
                    unsigned long long directory_size = 0;
                    char directory_name[64];
                    if (!scp_parse_record_header(scp_header[channel], header_length,
                                                 'D', &directory_size,
                                                 directory_name)) {
                        scp_send_error(slot, "invalid D control record",
                                       output, output_length, random);
                        scp_finish(channel, 1);
                        return;
                    }
                    if (scp_dir_depth[channel] >= SCP_MAX_DEPTH) {
                        scp_send_error(slot, "directory nesting is too deep",
                                       output, output_length, random);
                        scp_finish(channel, 1);
                        return;
                    }
                    char final_path[64];
                    if (scp_dir_depth[channel]) {
                        if (!scp_join_path(final_path,
                                scp_dir_stack[channel][scp_dir_depth[channel] - 1],
                                directory_name)) {
                            scp_send_error(slot, "directory name is too long",
                                           output, output_length, random);
                            scp_finish(channel, 1);
                            return;
                        }
                    } else if (scp_target_is_directory[channel]) {
                        if (!scp_join_path(final_path, scp_path[channel],
                                           directory_name)) {
                            scp_send_error(slot, "directory name is too long",
                                           output, output_length, random);
                            scp_finish(channel, 1);
                            return;
                        }
                    } else {
                        unsigned int path_length = bounded_length(scp_path[channel], 64);
                        for (unsigned int i = 0; i <= path_length; ++i)
                            final_path[i] = scp_path[channel][i];
                    }
                    zx_dir_entry probe[1];
                    if (zx_list_directory(final_path, probe, 1) < 0 &&
                        zx_make_directory(final_path) != 0) {
                        scp_send_error(slot, "cannot create destination directory",
                                       output, output_length, random);
                        scp_finish(channel, 1);
                        return;
                    }
                    unsigned int directory_length = bounded_length(final_path, 64);
                    for (unsigned int i = 0; i <= directory_length; ++i)
                        scp_dir_stack[channel][scp_dir_depth[channel]][i] = final_path[i];
                    scp_dir_pos[channel][scp_dir_depth[channel]] = 0;
                    ++scp_dir_depth[channel];
                    unsigned char zero = 0;
                    send_bytes(slot, &zero, 1, output, output_length, random);
                    continue;
                }
                if (kind != 'C') {
                    scp_send_error(slot, "unsupported control record",
                                   output, output_length, random);
                    scp_finish(channel, 1);
                    return;
                }
                unsigned long long file_size = 0;
                char name[64];
                if (!scp_parse_record_header(scp_header[channel], header_length,
                                             'C', &file_size, name)) {
                    scp_send_error(slot, "invalid C control record",
                                   output, output_length, random);
                    scp_finish(channel, 1);
                    return;
                }
                char final_path[64];
                if (scp_dir_depth[channel]) {
                    if (!scp_join_path(final_path,
                            scp_dir_stack[channel][scp_dir_depth[channel] - 1],
                            name)) {
                        scp_send_error(slot, "file name is too long",
                                       output, output_length, random);
                        scp_finish(channel, 1);
                        return;
                    }
                } else if (scp_target_is_directory[channel]) {
                    if (!scp_join_path(final_path, scp_path[channel], name)) {
                        scp_send_error(slot, "file name is too long",
                                       output, output_length, random);
                        scp_finish(channel, 1);
                        return;
                    }
                } else {
                    unsigned int path_length = bounded_length(scp_path[channel], 64);
                    for (unsigned int i = 0; i <= path_length; ++i)
                        final_path[i] = scp_path[channel][i];
                }
                int fd = zx_file_open(final_path,
                    ZX_O_WRITE | ZX_O_CREATE | ZX_O_TRUNC);
                if (fd < 0) {
                    scp_send_error(slot, "cannot create destination file",
                                   output, output_length, random);
                    scp_finish(channel, 1);
                    return;
                }
                scp_fd[channel] = fd;
                scp_size[channel] = file_size;
                scp_remaining[channel] = file_size;
                scp_write_failed[channel] = 0;
                unsigned char zero = 0;
                send_bytes(slot, &zero, 1, output, output_length, random);
                scp_state[channel] = file_size ? SCP_STATE_UPLOAD_DATA :
                                                 SCP_STATE_UPLOAD_TRAILER;
                continue;
            }
            if (scp_header_length[channel] + 1 >= sizeof(scp_header[channel])) {
                scp_send_error(slot, "control record too long",
                               output, output_length, random);
                scp_finish(channel, 1);
                return;
            }
            scp_header[channel][scp_header_length[channel]++] = ch;
            ++data;
            --length;
            continue;
        }
        if (scp_state[channel] == SCP_STATE_UPLOAD_DATA) {
            if (!scp_remaining[channel]) {
                scp_state[channel] = SCP_STATE_UPLOAD_TRAILER;
                continue;
            }
            unsigned int take = length;
            if ((unsigned long long)take > scp_remaining[channel])
                take = (unsigned int)scp_remaining[channel];
            if (!scp_write_failed[channel]) {
                unsigned int written = 0;
                while (written < take) {
                    int amount = zx_file_write(scp_fd[channel], data + written,
                                               take - written);
                    if (amount <= 0) {
                        scp_write_failed[channel] = 1;
                        break;
                    }
                    written += (unsigned int)amount;
                }
                if (scp_write_failed[channel]) scp_close_file(channel);
            }
            scp_remaining[channel] -= take;
            data += take;
            length -= take;
            if (!scp_remaining[channel])
                scp_state[channel] = SCP_STATE_UPLOAD_TRAILER;
            continue;
        }
        if (scp_state[channel] == SCP_STATE_UPLOAD_TRAILER) {
            unsigned char ch = data[0];
            if (ch != 0) {
                scp_send_error(slot, "file data terminator is not zero",
                               output, output_length, random);
                scp_finish(channel, 1);
                return;
            }
            ++data;
            --length;
            if (scp_write_failed[channel]) {
                scp_send_error(slot, "write error",
                               output, output_length, random);
                scp_finish(channel, 1);
                return;
            }
            scp_close_file(channel);
            unsigned char zero = 0;
            send_bytes(slot, &zero, 1, output, output_length, random);
            scp_state[channel] = SCP_STATE_UPLOAD_HEADER;
            continue;
        }
        scp_send_error(slot, "protocol state error",
                       output, output_length, random);
        scp_finish(channel, 1);
        return;
    }
}

static void scp_download_input(unsigned int slot, unsigned int channel,
    const unsigned char *data, unsigned int length,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    if (!length) return;
    if (data[0] != 0) {
        scp_send_error(slot, "protocol error", output, output_length, random);
        scp_finish(channel, 1);
        return;
    }
    if (scp_state[channel] == SCP_STATE_DOWNLOAD_INITIAL) {
        scp_state[channel] = scp_dir_depth[channel] ?
            SCP_STATE_DOWNLOAD_DIR_HEADER : SCP_STATE_DOWNLOAD_FILE_HEADER;
    } else if (scp_state[channel] == SCP_STATE_DOWNLOAD_FILE_HEADER_ACK) {
        scp_state[channel] = SCP_STATE_DOWNLOAD_FILE_DATA;
    } else if (scp_state[channel] == SCP_STATE_DOWNLOAD_FILE_TRAILER_ACK) {
        scp_close_file(channel);
        if (scp_dir_depth[channel]) {
            scp_state[channel] = SCP_STATE_DOWNLOAD_DIR_ENTRIES;
        } else {
            scp_finish(channel, 0);
            return;
        }
    } else if (scp_state[channel] == SCP_STATE_DOWNLOAD_DIR_HEADER_ACK) {
        scp_state[channel] = SCP_STATE_DOWNLOAD_DIR_ENTRIES;
    } else if (scp_state[channel] == SCP_STATE_DOWNLOAD_DIR_TRAILER_ACK) {
        if (!scp_dir_depth[channel]) {
            scp_send_error(slot, "unexpected directory end",
                           output, output_length, random);
            scp_finish(channel, 1);
            return;
        }
        --scp_dir_depth[channel];
        if (!scp_dir_depth[channel]) {
            scp_finish(channel, 0);
            return;
        }
        scp_state[channel] = SCP_STATE_DOWNLOAD_DIR_ENTRIES;
    } else {
        scp_send_error(slot, "unexpected input", output, output_length, random);
        scp_finish(channel, 1);
        return;
    }
    if (length > 1) {
        scp_send_error(slot, "unexpected trailing input",
                       output, output_length, random);
        scp_finish(channel, 1);
    }
}

static void scp_handle_data(unsigned int slot, const unsigned char *data,
    unsigned int length,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    unsigned int channel = channel_index(slot);
    if (!scp_active[channel]) return;
    if (scp_is_source[channel])
        scp_download_input(slot, channel, data, length,
                           output, output_length, random);
    else
        scp_upload_input(slot, channel, data, length,
                         output, output_length, random);
}

static void scp_handle_eof(unsigned int slot, unsigned int channel,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    if (!scp_active[channel]) return;
    if (!scp_is_source[channel] &&
        scp_state[channel] == SCP_STATE_UPLOAD_HEADER &&
        !scp_header_length[channel] && !scp_dir_depth[channel]) {
        scp_finish(channel, 0);
        return;
    }
    scp_send_error(slot, "unexpected end of file",
                   output, output_length, random);
    scp_finish(channel, 1);
}

static void service_scp_streams(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    for (unsigned int channel = 0; channel < CHANNEL_LIMIT; ++channel) {
        if (channel_owner[channel] != slot + 1 || !channel_open[channel] ||
            !scp_active[channel] || !scp_is_source[channel]) continue;
        if (output_length[slot] > RESPONSE_BUFFER_SIZE - 1024u) continue;
        active_channel[slot] = channel;
        if (scp_state[channel] == SCP_STATE_DOWNLOAD_FILE_HEADER) {
            char header[128];
            unsigned int used = 0;
            header[used++] = 'C';
            header[used++] = '0';
            header[used++] = '6';
            header[used++] = '4';
            header[used++] = '4';
            header[used++] = ' ';
            used = append_u32(header, used, (unsigned int)scp_size[channel]);
            header[used++] = ' ';
            unsigned int name_length = bounded_length(scp_name[channel], 64);
            for (unsigned int i = 0; i < name_length; ++i)
                header[used++] = (unsigned char)scp_name[channel][i];
            header[used++] = '\n';
            send_bytes(slot, (const unsigned char *)header, used,
                       output, output_length, random);
            scp_state[channel] = SCP_STATE_DOWNLOAD_FILE_HEADER_ACK;
            continue;
        }
        if (scp_state[channel] == SCP_STATE_DOWNLOAD_FILE_DATA) {
            unsigned char input[1024];
            for (;;) {
                unsigned int queued = channel_pending_length[channel] -
                                      channel_pending_offset[channel];
                if (queued > SSH_CHANNEL_PENDING_MAX - 1024u) break;
                if (!scp_remaining[channel]) {
                    scp_state[channel] = SCP_STATE_DOWNLOAD_FILE_TRAILER;
                    break;
                }
                unsigned int amount = sizeof(input);
                if ((unsigned long long)amount > scp_remaining[channel])
                    amount = (unsigned int)scp_remaining[channel];
                int got = zx_file_read(scp_fd[channel], input, amount);
                if (got <= 0) {
                    scp_send_error(slot, "source read error",
                                   output, output_length, random);
                    scp_finish(channel, 1);
                    break;
                }
                send_bytes(slot, input, (unsigned int)got,
                           output, output_length, random);
                scp_remaining[channel] -= (unsigned long long)got;
                if (!scp_remaining[channel]) {
                    scp_state[channel] = SCP_STATE_DOWNLOAD_FILE_TRAILER;
                    break;
                }
            }
            if (!scp_active[channel]) continue;
        }
        if (scp_state[channel] == SCP_STATE_DOWNLOAD_FILE_TRAILER) {
            unsigned int queued = channel_pending_length[channel] -
                                  channel_pending_offset[channel];
            if (queued < SSH_CHANNEL_PENDING_MAX) {
                unsigned char zero = 0;
                send_bytes(slot, &zero, 1, output, output_length, random);
                scp_state[channel] = SCP_STATE_DOWNLOAD_FILE_TRAILER_ACK;
            }
            continue;
        }
        if (scp_state[channel] == SCP_STATE_DOWNLOAD_DIR_HEADER) {
            char header[128];
            unsigned int used = 0;
            header[used++] = 'D';
            header[used++] = '0';
            header[used++] = '7';
            header[used++] = '5';
            header[used++] = '5';
            header[used++] = ' ';
            header[used++] = '0';
            header[used++] = ' ';
            unsigned int name_length = bounded_length(scp_name[channel], 64);
            for (unsigned int i = 0; i < name_length; ++i)
                header[used++] = (unsigned char)scp_name[channel][i];
            header[used++] = '\n';
            send_bytes(slot, (const unsigned char *)header, used,
                       output, output_length, random);
            scp_state[channel] = SCP_STATE_DOWNLOAD_DIR_HEADER_ACK;
            continue;
        }
        if (scp_state[channel] == SCP_STATE_DOWNLOAD_DIR_ENTRIES) {
            if (!scp_dir_depth[channel]) {
                scp_send_error(slot, "directory stack underflow",
                               output, output_length, random);
                scp_finish(channel, 1);
                continue;
            }
            int count = zx_list_directory(
                scp_dir_stack[channel][scp_dir_depth[channel] - 1],
                scp_listing, SCP_DIR_ENTRIES);
            if (count < 0) {
                scp_send_error(slot, "cannot list source directory",
                               output, output_length, random);
                scp_finish(channel, 1);
                continue;
            }
            if (count == SCP_DIR_ENTRIES) {
                scp_send_error(slot, "source directory is too large",
                               output, output_length, random);
                scp_finish(channel, 1);
                continue;
            }
            unsigned int position = scp_dir_pos[channel][scp_dir_depth[channel] - 1];
            while (position < (unsigned int)count) {
                unsigned int entry_name = bounded_length(
                    scp_listing[position].name, 16);
                if (!entry_name) {
                    ++position;
                    continue;
                }
                if (same_string((const unsigned char *)scp_listing[position].name,
                                entry_name, ".") ||
                    same_string((const unsigned char *)scp_listing[position].name,
                                entry_name, "..")) {
                    ++position;
                    continue;
                }
                break;
            }
            if (position >= (unsigned int)count) {
                scp_dir_pos[channel][scp_dir_depth[channel] - 1] = position;
                scp_state[channel] = SCP_STATE_DOWNLOAD_DIR_TRAILER;
                continue;
            }
            scp_dir_pos[channel][scp_dir_depth[channel] - 1] = position + 1;
            zx_dir_entry *entry = &scp_listing[position];
            unsigned int entry_name_length = bounded_length(entry->name, 64);
            if (entry_name_length && entry->name[entry_name_length - 1] == '/')
                --entry_name_length;
            if (!entry_name_length) continue;
            char entry_name[64];
            for (unsigned int i = 0; i < entry_name_length; ++i)
                entry_name[i] = entry->name[i];
            entry_name[entry_name_length] = 0;
            char child_path[64];
            if (!scp_join_path(child_path,
                    scp_dir_stack[channel][scp_dir_depth[channel] - 1],
                    entry_name)) {
                scp_send_error(slot, "source name is too long",
                               output, output_length, random);
                scp_finish(channel, 1);
                continue;
            }
            if (entry->is_directory) {
                if (scp_dir_depth[channel] >= SCP_MAX_DEPTH) {
                    scp_send_error(slot, "source directory is too deep",
                                   output, output_length, random);
                    scp_finish(channel, 1);
                    continue;
                }
                for (unsigned int i = 0; i <= entry_name_length; ++i)
                    scp_name[channel][i] = entry_name[i];
                unsigned int child_length = bounded_length(child_path, 64);
                for (unsigned int i = 0; i <= child_length; ++i)
                    scp_dir_stack[channel][scp_dir_depth[channel]][i] = child_path[i];
                scp_dir_pos[channel][scp_dir_depth[channel]] = 0;
                ++scp_dir_depth[channel];
                scp_state[channel] = SCP_STATE_DOWNLOAD_DIR_HEADER;
                continue;
            }
            int fd = zx_file_open(child_path, ZX_O_READ);
            if (fd < 0) {
                scp_send_error(slot, "cannot open source file",
                               output, output_length, random);
                scp_finish(channel, 1);
                continue;
            }
            long long file_size = zx_file_seek(fd, 0, ZX_SEEK_END);
            if (file_size < 0 || (unsigned long long)file_size > 0xffffffffULL ||
                zx_file_seek(fd, 0, ZX_SEEK_SET) < 0) {
                (void)zx_file_close(fd);
                scp_send_error(slot, "cannot determine source size",
                               output, output_length, random);
                scp_finish(channel, 1);
                continue;
            }
            scp_fd[channel] = fd;
            scp_size[channel] = scp_remaining[channel] =
                (unsigned long long)file_size;
            for (unsigned int i = 0; i <= entry_name_length; ++i)
                scp_name[channel][i] = entry_name[i];
            scp_state[channel] = SCP_STATE_DOWNLOAD_FILE_HEADER;
            continue;
        }
        if (scp_state[channel] == SCP_STATE_DOWNLOAD_DIR_TRAILER) {
            static const unsigned char end_record[] = "E\n";
            send_bytes(slot, end_record, 2, output, output_length, random);
            scp_state[channel] = SCP_STATE_DOWNLOAD_DIR_TRAILER_ACK;
        }
    }
}

static int execute_command(unsigned int slot, const unsigned char *command,
    unsigned int length,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT],
    int interactive)
{
    static const unsigned char help[] =
        "ZX Fusion system shell (zx administrator)\n"
        "help clear pwd ls [PATH] cd [PATH] cat FILE mkdir PATH rm PATH\n"
        "cp SOURCE DEST mv SOURCE DEST df [PATH] hostname uptime\n"
        "basic run ELF status ip [-c] a|l|r ping HOST|IPv4 echo TEXT env exit\n"
        "ELF applications in /USR/BIN can also be started by name (no arguments)\r\n";
    static const unsigned char status[] = "ZX Fusion SSH session active\n";
    static const unsigned char unknown[] = "command not found\n";
    unsigned int exit_status = 0;
    /* A streamed cat is owned by the main loop until its prompt/status is
       queued. Do not start another command before that completes. */
    if (cat_stream_active[channel_index(slot)]) return 0;
    while (length && (command[length - 1] == '\r' || command[length - 1] == '\n'))
        --length;
    while (length && *command == ' ') { ++command; --length; }
    if (!interactive) {
        int scp_result = scp_start(slot, command, length,
                                   output, output_length, random);
        if (scp_result) return scp_result;
    }
    int exit_command = same_string(command, length, "exit") ||
                       same_string(command, length, "quit");
    if (same_string(command, length, "help"))
        send_bytes(slot, help, sizeof(help) - 1, output, output_length, random);
    else if (same_string(command, length, "pwd") ||
             (length > 4 && command[0] == 'p' && command[1] == 'w' &&
              command[2] == 'd' && command[3] == ' ')) {
        unsigned char line[66];
        unsigned int cwd_length = bounded_length(session_cwd[channel_index(slot)], 64);
        for (unsigned int i = 0; i < cwd_length; ++i) line[i] = session_cwd[channel_index(slot)][i];
        line[cwd_length] = '\r'; line[cwd_length + 1] = '\n';
        send_bytes(slot, line, cwd_length + 2, output, output_length, random);
    }
    else if (same_string(command, length, "ls") ||
             (length > 3 && command[0] == 'l' && command[1] == 's' && command[2] == ' ')) {
        unsigned int argument_start = length > 2 ? 3 : 2;
        char path[64];
        zx_dir_entry entries[SSH_SESSION_DIR_ENTRIES];
        if (!session_path(slot, (const char *)command + argument_start,
                          length - argument_start, path)) {
            static const unsigned char bad_path[] = "invalid path\r\n";
            send_bytes(slot, bad_path, sizeof(bad_path) - 1, output, output_length, random);
            exit_status = 1;
        } else {
            int count = zx_list_directory(path, entries, SSH_SESSION_DIR_ENTRIES);
            if (count < 0) {
                static const unsigned char missing[] = "directory not found\r\n";
                send_bytes(slot, missing, sizeof(missing) - 1, output, output_length, random);
                exit_status = 1;
            } else if (count == 0) {
                static const unsigned char empty[] = "(empty)\r\n";
                send_bytes(slot, empty, sizeof(empty) - 1, output, output_length, random);
            } else {
                for (int i = 0; i < count; ++i) {
                    unsigned int name_length = bounded_length(entries[i].name,
                                                               sizeof(entries[i].name));
                    unsigned char line[20];
                    for (unsigned int j = 0; j < name_length; ++j)
                        line[j] = (unsigned char)entries[i].name[j];
                    if (entries[i].is_directory) line[name_length++] = '/';
                    line[name_length++] = '\r'; line[name_length++] = '\n';
                    send_bytes(slot, line, name_length, output, output_length, random);
                }
                if (count == SSH_SESSION_DIR_ENTRIES) {
                    static const unsigned char truncated[] = "...\r\n";
                    send_bytes(slot, truncated, sizeof(truncated) - 1,
                               output, output_length, random);
                }
            }
        }
    }
    else if ((length == 2 && command[0] == 'c' && command[1] == 'd') ||
             (length > 3 && command[0] == 'c' && command[1] == 'd' && command[2] == ' ')) {
        const char *argument = length > 2 ? (const char *)command + 3 : "/HOME";
        unsigned int argument_length = length > 2 ? length - 3 : 5;
        char path[64];
        zx_dir_entry first_entry[1];
        if (!session_path(slot, argument, argument_length, path) ||
            zx_list_directory(path, first_entry, 1) < 0) {
            static const unsigned char missing[] = "cd: directory not found\r\n";
            send_bytes(slot, missing, sizeof(missing) - 1, output, output_length, random);
            exit_status = 1;
        } else {
            unsigned int path_length = bounded_length(path, sizeof(path));
            for (unsigned int i = 0; i <= path_length; ++i) session_cwd[channel_index(slot)][i] = path[i];
        }
    }
    else if (length > 4 && command[0] == 'c' && command[1] == 'a' &&
             command[2] == 't' && command[3] == ' ') {
        char path[64];
        unsigned int argument_start = 4;
        if (!session_path(slot, (const char *)command + argument_start,
                          length - argument_start, path)) {
            static const unsigned char bad_path[] = "cat: invalid path\r\n";
            send_bytes(slot, bad_path, sizeof(bad_path) - 1, output, output_length, random);
            exit_status = 1;
        } else {
            int fd = zx_file_open(path, ZX_O_READ);
            if (fd < 0) {
                static const unsigned char failed[] = "cat: file missing or binary\r\n";
                send_bytes(slot, failed, sizeof(failed) - 1, output, output_length, random);
                exit_status = 1;
            } else {
                unsigned char input[512];
                int text_file = 1;
                int read_failed = 0;
                for (;;) {
                    int amount = zx_file_read(fd, input, sizeof(input));
                    if (amount < 0) { read_failed = 1; break; }
                    if (amount == 0) break;
                    for (int i = 0; i < amount; ++i) {
                        unsigned char ch = input[i];
                        if (!ch || (ch < 32 && ch != '\r' && ch != '\n' && ch != '\t')) {
                            text_file = 0;
                            break;
                        }
                    }
                    if (!text_file) break;
                }
                if (read_failed || !text_file) {
                    (void)zx_file_close(fd);
                    if (read_failed) {
                        static const unsigned char error[] = "cat: read error\r\n";
                        send_bytes(slot, error, sizeof(error) - 1,
                                   output, output_length, random);
                    } else {
                        static const unsigned char binary[] = "cat: file missing or binary\r\n";
                        send_bytes(slot, binary, sizeof(binary) - 1,
                                   output, output_length, random);
                    }
                    exit_status = 1;
                } else {
                    long long file_size = zx_file_seek(fd, 0, ZX_SEEK_END);
                    if (file_size < 0 || zx_file_seek(fd, 0, ZX_SEEK_SET) < 0) {
                        (void)zx_file_close(fd);
                        static const unsigned char failed[] = "cat: file missing or binary\r\n";
                        send_bytes(slot, failed, sizeof(failed) - 1,
                                   output, output_length, random);
                        exit_status = 1;
                    } else {
                        unsigned int channel = channel_index(slot);
                        unsigned int queued = channel_pending_length[channel] -
                                              channel_pending_offset[channel];
                        unsigned int available = queued >= SSH_CHANNEL_PENDING_MAX ?
                            0u : SSH_CHANNEL_PENDING_MAX - queued;
                        if ((unsigned long long)file_size <= available / 2u) {
                            for (;;) {
                                int amount = zx_file_read(fd, input, sizeof(input));
                                if (amount < 0) {
                                    static const unsigned char error[] = "cat: read error\r\n";
                                    send_bytes(slot, error, sizeof(error) - 1,
                                               output, output_length, random);
                                    exit_status = 1;
                                    break;
                                }
                                if (amount == 0) break;
                                unsigned char line[1024];
                                unsigned int line_length = 0;
                                for (int i = 0; i < amount; ++i) {
                                    unsigned char ch = input[i];
                                    if (ch == '\r') continue;
                                    if (ch == '\n') line[line_length++] = '\r';
                                    line[line_length++] = ch;
                                }
                                send_bytes(slot, line, line_length,
                                           output, output_length, random);
                            }
                            (void)zx_file_close(fd);
                        } else {
                            cat_stream_active[channel] = 1;
                            cat_stream_interactive[channel] = interactive ? 1 : 0;
                            cat_stream_fd[channel] = fd;
                            return -3;
                        }
                    }
                }
            }
        }
    }
    else if (shell_parse_command(command, length, "mkdir", (char[3][64]){{0}},
                                 &(unsigned int){0}) != 0 ||
             shell_parse_command(command, length, "rm", (char[3][64]){{0}},
                                 &(unsigned int){0}) != 0 ||
             shell_parse_command(command, length, "cp", (char[3][64]){{0}},
                                 &(unsigned int){0}) != 0 ||
             shell_parse_command(command, length, "mv", (char[3][64]){{0}},
                                 &(unsigned int){0}) != 0) {
        char arguments[3][64];
        unsigned int argument_count = 0;
        int is_mkdir = shell_parse_command(command, length, "mkdir", arguments,
                                           &argument_count);
        int is_rm = shell_parse_command(command, length, "rm", arguments,
                                        &argument_count);
        int is_cp = shell_parse_command(command, length, "cp", arguments,
                                        &argument_count);
        int is_mv = shell_parse_command(command, length, "mv", arguments,
                                        &argument_count);
        int parsed = is_mkdir ? is_mkdir : is_rm ? is_rm : is_cp ? is_cp : is_mv;
        unsigned int expected = (is_cp || is_mv) ? 2u : 1u;
        if (parsed < 0 || argument_count != expected) {
            static const unsigned char usage[] =
                "usage: mkdir PATH | rm PATH | cp SOURCE DEST | mv SOURCE DEST\r\n";
            send_bytes(slot, usage, sizeof(usage) - 1, output,
                       output_length, random);
            exit_status = 2;
        } else {
            char source[64], destination[64];
            int valid = session_path(slot, arguments[0],
                                     bounded_length(arguments[0], 64), source);
            if (valid && expected == 2)
                valid = session_path(slot, arguments[1],
                                     bounded_length(arguments[1], 64), destination);
            int success = 0;
            if (valid) success = is_mkdir ? zx_make_directory(source) == 0 :
                is_rm ? zx_delete_path(source) == 0 :
                is_cp ? zx_copy_file_overwrite(source, destination) == 0 :
                        zx_move_file_overwrite(source, destination) == 0;
            if (!valid || !success) {
                static const unsigned char failed[] = "filesystem operation failed\r\n";
                send_bytes(slot, failed, sizeof(failed) - 1, output,
                           output_length, random);
                exit_status = 1;
            } else {
                static const unsigned char done[] = "done\r\n";
                send_bytes(slot, done, sizeof(done) - 1, output,
                           output_length, random);
            }
        }
    }
    else if (shell_parse_command(command, length, "df", (char[3][64]){{0}},
                                 &(unsigned int){0}) != 0) {
        char arguments[3][64];
        unsigned int argument_count = 0;
        int parsed = shell_parse_command(command, length, "df", arguments,
                                         &argument_count);
        char path[64];
        zx_disk_space space;
        int valid = parsed > 0 && argument_count <= 1 &&
            (argument_count == 0 ?
                session_path(slot, ".", 1, path) :
                session_path(slot, arguments[0],
                             bounded_length(arguments[0], 64), path));
        if (!valid || zx_get_disk_space(path, &space) != 0) {
            static const unsigned char failed[] = "df: cannot read volume\r\n";
            send_bytes(slot, failed, sizeof(failed) - 1, output,
                       output_length, random);
            exit_status = 1;
        } else {
            char line[96] = "free bytes: ";
            unsigned int used = append_u32(line, 12, space.free_bytes);
            static const char middle[] = " / total: ";
            for (unsigned int i = 0; i < sizeof(middle) - 1; ++i)
                line[used++] = middle[i];
            used = append_u32(line, used, space.total_bytes);
            line[used++] = '\r'; line[used++] = '\n';
            send_bytes(slot, (const unsigned char *)line, used,
                       output, output_length, random);
        }
    }
    else if (shell_parse_command(command, length, "uptime", (char[3][64]){{0}},
                                 &(unsigned int){0}) != 0) {
        char line[48] = "uptime seconds: ";
        unsigned int used = append_u32(line, 16, (unsigned int)(zx_ticks() / 100));
        line[used++] = '\r'; line[used++] = '\n';
        send_bytes(slot, (const unsigned char *)line, used,
                   output, output_length, random);
    }
    else if (shell_parse_command(command, length, "hostname", (char[3][64]){{0}},
                                 &(unsigned int){0}) != 0) {
        int size = zx_read_file("/ETC/HOSTNAME",
            (char *)session_file[channel_index(slot)], SSH_SESSION_TEXT_MAX);
        if (size < 0) {
            static const unsigned char missing[] = "hostname: unavailable\r\n";
            send_bytes(slot, missing, sizeof(missing) - 1, output,
                       output_length, random);
            exit_status = 1;
        } else {
            while (size && (session_file[channel_index(slot)][size - 1] == '\n' ||
                            session_file[channel_index(slot)][size - 1] == '\r')) --size;
            session_file[channel_index(slot)][size++] = '\r';
            session_file[channel_index(slot)][size++] = '\n';
            send_bytes(slot, session_file[channel_index(slot)],
                       (unsigned int)size, output, output_length, random);
        }
    }
    else if (shell_parse_command(command, length, "clear", (char[3][64]){{0}},
                                 &(unsigned int){0}) != 0) {
        static const unsigned char clear_sequence[] = "\033[2J\033[H";
        send_bytes(slot, clear_sequence, sizeof(clear_sequence) - 1,
                   output, output_length, random);
    }
    else if (shell_parse_command(command, length, "basic", (char[3][64]){{0}},
                                 &(unsigned int){0}) != 0 ||
             shell_parse_command(command, length, "run", (char[3][64]){{0}},
                                 &(unsigned int){0}) != 0) {
        char arguments[3][64];
        unsigned int argument_count = 0;
        int is_basic = shell_parse_command(command, length, "basic", arguments,
                                           &argument_count);
        int is_run = shell_parse_command(command, length, "run", arguments,
                                         &argument_count);
        int parsed = is_basic ? is_basic : is_run;
        char path[64];
        int valid = parsed > 0 &&
            (is_basic ? argument_count == 0 : argument_count >= 1);
        if (valid && is_basic) {
            valid = session_path(slot, "/USR/BIN/BASIC.ELF", 18, path);
        } else if (valid) {
            valid = session_path(slot, arguments[0],
                                 bounded_length(arguments[0], 64), path);
            unsigned int has_slash = 0;
            for (unsigned int i = 0; arguments[0][i]; ++i)
                if (arguments[0][i] == '/') has_slash = 1;
            if (valid && !has_slash) {
                zx_dir_entry entry;
                if (zx_list_directory(path, &entry, 1) < 0) {
                    static const char prefix[] = "/USR/BIN/";
                    unsigned int used = sizeof(prefix) - 1;
                    for (unsigned int i = 0; i < used; ++i) path[i] = prefix[i];
                    unsigned int i = 0;
                    while (arguments[0][i] && used + i + 1 < sizeof(path)) {
                        path[used + i] = arguments[0][i]; ++i;
                    }
                    if (arguments[0][i]) valid = 0;
                    else path[used + i] = 0;
                }
            }
        }
        char app_arguments[3 * 64];
        unsigned int app_arguments_length = 0;
        if (valid && is_run) {
            for (unsigned int i = 1; i < argument_count; ++i) {
                unsigned int token_length = bounded_length(arguments[i], 64);
                if (app_arguments_length + token_length + 2 >
                    sizeof(app_arguments)) {
                    valid = 0;
                    break;
                }
                for (unsigned int j = 0; j < token_length; ++j)
                    app_arguments[app_arguments_length++] = arguments[i][j];
                app_arguments[app_arguments_length++] = 0;
            }
            if (valid && app_arguments_length)
                app_arguments[app_arguments_length++] = 0;
        }
        unsigned int terminal = 0;
        int pid = -1;
        if (valid) {
            int allocated = zx_pty_create();
            if (allocated > 0) {
                terminal = (unsigned int)allocated;
                if (is_run && app_arguments_length)
                    pid = zx_spawn_pty_args(path, terminal, app_arguments, 0);
                else
                    pid = zx_spawn_pty(path, terminal);
                if (pid < 0) (void)zx_pty_close(terminal);
            }
        }
        if (pid < 0) {
            static const unsigned char failed[] = "run: launch failed (try an ELF path)\r\n";
            send_bytes(slot, failed, sizeof(failed) - 1, output,
                       output_length, random);
            exit_status = 1;
        } else {
            unsigned int channel = channel_index(slot);
            pty_terminal[channel] = terminal;
            pty_attached[channel] = 1;
            pty_exec_mode[channel] = interactive ? 0 : 1;
            static const unsigned char started[] = "\r\n";
            send_bytes(slot, started, sizeof(started) - 1,
                       output, output_length, random);
            return -3;
        }
    }
    else if (same_string(command, length, "env")) {
        for (unsigned int i = 0; i < session_env_count[channel_index(slot)]; ++i) {
            unsigned char line[SSH_SESSION_ENV_NAME_MAX +
                               SSH_SESSION_ENV_VALUE_MAX + 4];
            unsigned int pos = 0;
            for (unsigned int j = 0; session_env_name[channel_index(slot)][i][j]; ++j)
                line[pos++] = (unsigned char)session_env_name[channel_index(slot)][i][j];
            line[pos++] = '=';
            for (unsigned int j = 0; session_env_value[channel_index(slot)][i][j]; ++j)
                line[pos++] = (unsigned char)session_env_value[channel_index(slot)][i][j];
            line[pos++] = '\r';
            line[pos++] = '\n';
            send_bytes(slot, line, pos, output, output_length, random);
        }
    }
    else if (same_string(command, length, "status"))
        send_bytes(slot, status, sizeof(status) - 1, output, output_length, random);
    else if (shell_parse_command(command, length, "ip", (char[3][64]){{0}},
                                 &(unsigned int){0}) != 0) {
        char arguments[3][64];
        unsigned int argument_count = 0;
        int parsed = shell_parse_command(command, length, "ip", arguments,
                                         &argument_count);
        const char *object = 0;
        if (parsed >= 0) {
            for (unsigned int i = 0; i < argument_count; ++i) {
                if (arguments[i][0] != '-') {
                    object = arguments[i];
                    break;
                }
            }
        }
        zx_net_config config;
        int config_ok = object != 0 && zx_net_get_config(&config) == 0;
        int show_address = object && (same_string_ci((const unsigned char *)object,
                                            text_length(object), "a") ||
                                     same_string_ci((const unsigned char *)object,
                                            text_length(object), "addr") ||
                                     same_string_ci((const unsigned char *)object,
                                            text_length(object), "address"));
        int show_link = object && (same_string_ci((const unsigned char *)object,
                                         text_length(object), "l") ||
                                  same_string_ci((const unsigned char *)object,
                                         text_length(object), "link"));
        int show_route = object && (same_string_ci((const unsigned char *)object,
                                          text_length(object), "r") ||
                                   same_string_ci((const unsigned char *)object,
                                          text_length(object), "route") ||
                                   same_string_ci((const unsigned char *)object,
                                          text_length(object), "ro"));
        int show_help = object && (same_string_ci((const unsigned char *)object,
                                         text_length(object), "help") ||
                                  same_string_ci((const unsigned char *)object,
                                         text_length(object), "?"));
        if (parsed < 0 || !object || show_help) {
            static const unsigned char usage[] =
                "usage: ip [-c] [a|addr|address|l|link|r|route]\r\n";
            send_bytes(slot, usage, sizeof(usage) - 1, output,
                       output_length, random);
            if (parsed < 0 || !object) exit_status = 2;
        } else if (!show_address && !show_link && !show_route) {
            static const unsigned char usage[] =
                "usage: ip [-c] [a|addr|address|l|link|r|route]\r\n";
            send_bytes(slot, usage, sizeof(usage) - 1, output,
                       output_length, random);
            exit_status = 2;
        } else if (!config_ok) {
            static const unsigned char unavailable[] = "ip: network unavailable\r\n";
            send_bytes(slot, unavailable, sizeof(unavailable) - 1, output,
                       output_length, random);
            exit_status = 1;
        } else {
            char line[200];
            unsigned int used;
            if (show_address || show_link) {
                static const unsigned char first[] =
                    "1: eth0: <BROADCAST,MULTICAST,UP> mtu 1500\r\n";
                send_bytes(slot, first, sizeof(first) - 1, output,
                           output_length, random);
                used = append_text_ascii(line, 0, "    link/ether ");
                used = append_mac_ascii(line, used, config.mac);
                used = append_text_ascii(line, used, " brd ff:ff:ff:ff:ff:ff\r\n");
                send_bytes(slot, (const unsigned char *)line, used, output,
                           output_length, random);
            }
            if (show_address) {
                unsigned char broadcast[4];
                for (unsigned int i = 0; i < 4; ++i)
                    broadcast[i] = (unsigned char)(config.address[i] |
                                                  (unsigned char)~config.netmask[i]);
                used = append_text_ascii(line, 0, "    inet ");
                used = append_ipv4_ascii(line, used, config.address);
                line[used++] = '/';
                used = append_u32(line, used, config.prefix);
                used = append_text_ascii(line, used, " brd ");
                used = append_ipv4_ascii(line, used, broadcast);
                used = append_text_ascii(line, used, " scope global");
                if (config.dhcp)
                    used = append_text_ascii(line, used, " dynamic");
                used = append_text_ascii(line, used, " eth0\r\n");
                send_bytes(slot, (const unsigned char *)line, used, output,
                           output_length, random);
            }
            if (show_route) {
                int gateway_present = 0;
                for (unsigned int i = 0; i < 4; ++i)
                    if (config.gateway[i]) gateway_present = 1;
                if (gateway_present) {
                    used = append_text_ascii(line, 0, "default via ");
                    used = append_ipv4_ascii(line, used, config.gateway);
                    used = append_text_ascii(line, used, " dev eth0\r\n");
                    send_bytes(slot, (const unsigned char *)line, used, output,
                               output_length, random);
                }
                unsigned char network[4];
                for (unsigned int i = 0; i < 4; ++i)
                    network[i] = (unsigned char)(config.address[i] &
                                                  config.netmask[i]);
                used = append_ipv4_ascii(line, 0, network);
                line[used++] = '/';
                used = append_u32(line, used, config.prefix);
                used = append_text_ascii(line, used, " dev eth0 proto kernel scope link src ");
                used = append_ipv4_ascii(line, used, config.address);
                used = append_text_ascii(line, used, "\r\n");
                send_bytes(slot, (const unsigned char *)line, used, output,
                           output_length, random);
            }
        }
    }
    else if (shell_parse_command(command, length, "ping", (char[3][64]){{0}},
                                 &(unsigned int){0}) != 0) {
        char arguments[3][64];
        unsigned int argument_count = 0;
        int parsed = shell_parse_command(command, length, "ping", arguments,
                                         &argument_count);
        unsigned char address[4];
        int resolved = 0;
        if (parsed >= 0 && argument_count == 1) {
            if (parse_ipv4(arguments[0], address)) resolved = 1;
            else if (text_length(arguments[0]) <= 253 &&
                     zx_dns_resolve((const unsigned char *)arguments[0],
                                    text_length(arguments[0]), address) == 0)
                resolved = 1;
        }
        if (parsed < 0 || argument_count != 1) {
            static const unsigned char usage[] = "usage: ping HOST|A.B.C.D\r\n";
            send_bytes(slot, usage, sizeof(usage) - 1, output,
                       output_length, random);
            exit_status = 2;
        } else if (!resolved) {
            static const unsigned char unresolved[] = "ping: cannot resolve host\r\n";
            send_bytes(slot, unresolved, sizeof(unresolved) - 1, output,
                       output_length, random);
            exit_status = 1;
        } else {
            char line[128];
            unsigned int used = append_text_ascii(line, 0, "PING ");
            used = append_text_ascii(line, used, arguments[0]);
            used = append_text_ascii(line, used, " (");
            used = append_ipv4_ascii(line, used, address);
            used = append_text_ascii(line, used, ")\r\n");
            send_bytes(slot, (const unsigned char *)line, used, output,
                       output_length, random);
            int elapsed = zx_ping(address);
            if (elapsed < 0) {
                static const unsigned char failed[] = "ping: no reply\r\n";
                send_bytes(slot, failed, sizeof(failed) - 1, output,
                           output_length, random);
                exit_status = 1;
            } else {
                char reply[64] = "PING REPLY RTT MS: ";
                unsigned int reply_used = append_u32(reply, 19,
                                                     (unsigned int)elapsed * 10u);
                reply[reply_used++] = '\r'; reply[reply_used++] = '\n';
                send_bytes(slot, (const unsigned char *)reply, reply_used,
                           output, output_length, random);
            }
        }
    }
    else if (length >= 5 && command[0] == 'e' && command[1] == 'c' &&
             command[2] == 'h' && command[3] == 'o' && command[4] == ' ')
        send_bytes(slot, command + 5, length - 5, output, output_length, random);
    else if (exit_command) {
        if (!interactive) return 0;
        channel_finish_pending[channel_index(slot)] = 1;
        channel_finish_status[channel_index(slot)] = 0;
        session_ready[channel_index(slot)] = 0;
        return 1;
    } else if (length) {
        char path[64];
        unsigned int token_length = 0;
        while (token_length < length && command[token_length] != ' ') ++token_length;
        int resolved = resolve_session_program(command, length, path);
        int has_slash = 0;
        for (unsigned int i = 0; i < token_length; ++i)
            if (command[i] == '/') has_slash = 1;
        if (resolved && has_slash)
            resolved = session_path(slot, (const char *)command, token_length, path);
        if (resolved && token_length == length &&
            launch_session_program(slot, path, output, output_length, random,
                                   interactive))
            return -3;
        if (resolved && token_length < length) {
            static const unsigned char arguments[] =
                "application arguments are not supported yet\r\n";
            send_bytes(slot, arguments, sizeof(arguments) - 1,
                       output, output_length, random);
            exit_status = 2;
        } else {
            send_bytes(slot, unknown, sizeof(unknown) - 1, output, output_length, random);
            exit_status = 127;
        }
    }
    if (!interactive) {
        return (int)exit_status;
    }
    static const unsigned char prompt[] = "zx> ";
    send_bytes(slot, prompt, sizeof(prompt) - 1, output, output_length, random);
    return 0;
}

static int terminal_send_input(unsigned int terminal, const unsigned char *data,
                               unsigned int length)
{
    unsigned int offset = 0;
    while (offset < length) {
        unsigned int chunk = length - offset;
        if (chunk > ZX_SYS_PTY_BUFFER_MAX) chunk = ZX_SYS_PTY_BUFFER_MAX;
        int accepted = zx_pty_write(terminal, data + offset, chunk);
        if (accepted <= 0) return 0;
        offset += (unsigned int)accepted;
    }
    return 1;
}

static int launch_session_program(unsigned int slot, const char *path,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT],
    int interactive)
{
    unsigned int terminal = 0;
    int pid = -1;
    int allocated = zx_pty_create();
    if (allocated > 0) {
        terminal = (unsigned int)allocated;
        pid = zx_spawn_pty(path, terminal);
        if (pid < 0) (void)zx_pty_close(terminal);
    }
    if (pid < 0) return 0;

    unsigned int channel = channel_index(slot);
    pty_terminal[channel] = terminal;
    pty_attached[channel] = 1;
    pty_exec_mode[channel] = interactive ? 0 : 1;
    static const unsigned char started[] = "\r\n";
    send_bytes(slot, started, sizeof(started) - 1,
               output, output_length, random);
    return 1;
}

/* Resolve a command name through the system application directory. This is
   the ZX shell's small PATH lookup; the run command forwards argv and the
   interactive stdio is a real SSH PTY. */
static int resolve_session_program(const unsigned char *command, unsigned int length,
                                   char path[64])
{
    unsigned int end = 0;
    while (end < length && command[end] != ' ') ++end;
    if (!end || end >= 48) return 0;
    unsigned char has_slash = 0, has_extension = 0;
    for (unsigned int i = 0; i < end; ++i) {
        if (command[i] == '/') has_slash = 1;
        if (command[i] == '.') has_extension = 1;
        if (command[i] < 32 || command[i] == 127) return 0;
    }
    unsigned int out = 0;
    if (!has_slash) {
        static const char prefix[] = "/USR/BIN/";
        for (unsigned int i = 0; i < sizeof(prefix) - 1; ++i) path[out++] = prefix[i];
    }
    for (unsigned int i = 0; i < end; ++i) {
        unsigned char ch = command[i];
        if (ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - ('a' - 'A'));
        path[out++] = (char)ch;
    }
    if (!has_extension) {
        static const char suffix[] = ".ELF";
        for (unsigned int i = 0; i < sizeof(suffix) - 1; ++i) path[out++] = suffix[i];
    }
    path[out] = 0;
    return 1;
}

static void service_terminal(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    unsigned char data[ZX_SYS_PTY_BUFFER_MAX];
    for (unsigned int channel = 0; channel < CHANNEL_LIMIT; ++channel) {
        if (channel_owner[channel] != slot + 1 || !channel_open[channel] ||
            !pty_attached[channel] || !pty_terminal[channel]) continue;
        active_channel[slot] = channel;
        for (unsigned int pass = 0; pass < 4; ++pass) {
            unsigned int queued = channel_pending_length[channel] -
                                  channel_pending_offset[channel];
            if (queued >= SSH_CHANNEL_PENDING_MAX) break;
            unsigned int capacity = SSH_CHANNEL_PENDING_MAX - queued;
            if (capacity > sizeof(data)) capacity = sizeof(data);
            int amount = zx_pty_read(pty_terminal[channel], data, capacity);
            if (amount > 0) {
                send_bytes(slot, data, (unsigned int)amount,
                           output, output_length, random);
                continue;
            }
            if (amount == -2) {
                unsigned int terminal = pty_terminal[channel];
                pty_terminal[channel] = 0;
                pty_attached[channel] = 0;
                (void)zx_pty_close(terminal);
                if (pty_exec_mode[channel]) {
                    channel_finish_pending[channel] = 1;
                    channel_finish_status[channel] = 0;
                    session_ready[channel] = 0;
                } else {
                    static const unsigned char prompt[] = "\r\nzx> ";
                    pty_exec_mode[channel] = 0;
                    send_bytes(slot, prompt, sizeof(prompt) - 1,
                               output, output_length, random);
                }
            }
            break;
        }
    }
}

static void service_cat_streams(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT])
{
    for (unsigned int channel = 0; channel < CHANNEL_LIMIT; ++channel) {
        if (channel_owner[channel] != slot + 1 || !channel_open[channel] ||
            !cat_stream_active[channel]) continue;
        active_channel[slot] = channel;
        unsigned char input[512];
        for (;;) {
            unsigned int queued = channel_pending_length[channel] -
                                  channel_pending_offset[channel];
            if (queued > SSH_CHANNEL_PENDING_MAX - 1024u) break;
            int amount = zx_file_read(cat_stream_fd[channel], input, sizeof(input));
            if (amount <= 0) {
                int status = amount < 0 ? 1u : 0u;
                (void)zx_file_close(cat_stream_fd[channel]);
                cat_stream_fd[channel] = 0;
                cat_stream_active[channel] = 0;
                if (amount < 0) {
                    static const unsigned char error[] = "cat: read error\r\n";
                    send_bytes(slot, error, sizeof(error) - 1,
                               output, output_length, random);
                }
                if (cat_stream_interactive[channel]) {
                    static const unsigned char prompt[] = "zx> ";
                    send_bytes(slot, prompt, sizeof(prompt) - 1,
                               output, output_length, random);
                } else {
                    channel_finish_pending[channel] = 1;
                    channel_finish_status[channel] = (unsigned int)status;
                    session_ready[channel] = 0;
                }
                cat_stream_interactive[channel] = 0;
                break;
            }
            unsigned char line[1024];
            unsigned int line_length = 0;
            for (int i = 0; i < amount; ++i) {
                unsigned char ch = input[i];
                if (ch == '\r') continue;
                if (ch == '\n') line[line_length++] = '\r';
                line[line_length++] = ch;
            }
            send_bytes(slot, line, line_length, output, output_length, random);
        }
    }
}

static void send_auth_failure(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT],
    unsigned char close_after_send[CLIENT_LIMIT])
{
    static const unsigned char publickey_methods[] =
        "publickey,password,keyboard-interactive";
    static const unsigned char password_methods[] = "password,keyboard-interactive";
    unsigned char failure[64];
    const unsigned char *methods = auth_public_key_count ?
        publickey_methods : password_methods;
    unsigned int methods_length = auth_public_key_count ?
        sizeof(publickey_methods) - 1 : sizeof(password_methods) - 1;
    failure[0] = 51;
    unsigned int size = put_string(failure + 1, methods, methods_length);
    failure[1 + size] = 0;
    if (!queue_encrypted(slot, failure, 1 + size + 1, output,
                         output_length, random)) close_after_send[slot] = 1;
    else {
        keyboard_interactive_pending[slot] = 0;
        if (++auth_failures[slot] >= 5) close_after_send[slot] = 1;
    }
}

static void send_auth_success(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT],
    unsigned char close_after_send[CLIENT_LIMIT])
{
    unsigned char success = 52;
    authenticated[slot] = 1;
    keyboard_interactive_pending[slot] = 0;
    write_text("SSH USER ZX AUTHENTICATED");
    if (!queue_encrypted(slot, &success, 1, output, output_length, random))
        close_after_send[slot] = 1;
}

static int password_matches(const unsigned char *password,
                            unsigned int password_length) {
    unsigned int expected_length = 0;
    while (expected_length < sizeof(auth_password) && auth_password[expected_length])
        ++expected_length;

    unsigned int difference = password_length ^ expected_length;
    for (unsigned int i = 0; i < sizeof(auth_password); ++i) {
        unsigned char supplied = password != 0 && i < password_length ? password[i] : 0;
        unsigned char expected = i < expected_length ? auth_password[i] : 0;
        difference |= supplied ^ expected;
    }
    return difference == 0;
}

static int handle_publickey_auth(unsigned int slot,
    const unsigned char *payload, unsigned int length,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT], zx_hmac_drbg_ctx random[CLIENT_LIMIT],
    unsigned char close_after_send[CLIENT_LIMIT])
{
    write_text("SSH PUBLICKEY AUTH REQUEST");
    unsigned int offset = 1, user_length, service_length, method_length;
    unsigned int algorithm_length, key_blob_length, signature_blob_length = 0;
    const unsigned char *user, *service, *method, *algorithm, *key_blob;
    const unsigned char *signature_blob = 0;
    const unsigned char *key_algorithm, *key_data;
    const unsigned char *matching_key = 0;
    unsigned int key_algorithm_length, key_data_length, key_offset = 0;
    unsigned int difference = 0;
    int valid = take_string(payload, length, &offset, &user, &user_length) &&
                take_string(payload, length, &offset, &service, &service_length) &&
                take_string(payload, length, &offset, &method, &method_length) &&
                offset < length;
    if (!valid || !same_string(user, user_length, "zx") ||
        !same_string(service, service_length, "ssh-connection") ||
        !same_string(method, method_length, "publickey")) {
        send_auth_failure(slot, output, output_length, random, close_after_send);
        return 1;
    }
    unsigned int has_signature = payload[offset++];
    valid = has_signature <= 1 &&
            take_string(payload, length, &offset, &algorithm, &algorithm_length) &&
            take_string(payload, length, &offset, &key_blob, &key_blob_length) &&
            same_string(algorithm, algorithm_length, "ssh-ed25519") &&
            take_string(key_blob, key_blob_length, &key_offset, &key_algorithm,
                        &key_algorithm_length) &&
            take_string(key_blob, key_blob_length, &key_offset, &key_data,
                        &key_data_length) && key_offset == key_blob_length &&
            same_string(key_algorithm, key_algorithm_length, "ssh-ed25519") &&
            key_data_length == 32 && auth_public_key_count != 0;
    if (valid) {
        for (unsigned int key_index = 0;
             key_index < auth_public_key_count; ++key_index) {
            difference = 0;
            for (unsigned int i = 0; i < 32; ++i)
                difference |= key_data[i] ^ auth_public_keys[key_index][i];
            if (difference == 0) matching_key = auth_public_keys[key_index];
        }
        valid = matching_key != 0;
    }
    if (!valid) {
        write_text("SSH PUBLICKEY KEY REJECTED OR DISABLED");
        send_auth_failure(slot, output, output_length, random, close_after_send);
        return 1;
    }
    if (!has_signature) {
        unsigned char accepted[96];
        accepted[0] = 60;
        unsigned int size = put_string(accepted + 1, algorithm, algorithm_length);
        size += put_string(accepted + 1 + size, key_blob, key_blob_length);
        if (offset != length ||
            !queue_encrypted(slot, accepted, 1 + size, output, output_length, random))
            close_after_send[slot] = 1;
        return 1;
    }
    if (!take_string(payload, length, &offset, &signature_blob,
                     &signature_blob_length) || offset != length) {
        write_text("SSH PUBLICKEY SIGNATURE FIELD INVALID");
        send_auth_failure(slot, output, output_length, random, close_after_send);
        return 1;
    }
    unsigned int signature_offset = 0, signature_algorithm_length, signature_length;
    const unsigned char *signature_algorithm, *signature;
    if (!take_string(signature_blob, signature_blob_length, &signature_offset,
                     &signature_algorithm, &signature_algorithm_length) ||
        !take_string(signature_blob, signature_blob_length, &signature_offset,
                     &signature, &signature_length) ||
        signature_offset != signature_blob_length || signature_length != 64 ||
        !same_string(signature_algorithm, signature_algorithm_length, "ssh-ed25519")) {
        send_auth_failure(slot, output, output_length, random, close_after_send);
        return 1;
    }
    unsigned char signed_data[512];
    unsigned int signed_length = put_string(signed_data, session_id[slot], 32);
    signed_data[signed_length++] = 50;
    signed_length += put_string(signed_data + signed_length, user, user_length);
    signed_length += put_string(signed_data + signed_length, service, service_length);
    signed_length += put_string(signed_data + signed_length, method, method_length);
    signed_data[signed_length++] = 1;
    signed_length += put_string(signed_data + signed_length, algorithm, algorithm_length);
    signed_length += put_string(signed_data + signed_length, key_blob, key_blob_length);
    if (zx_ed25519_verify(matching_key, signed_data, signed_length, signature) != 0) {
        write_text("SSH PUBLICKEY SIGNATURE REJECTED");
        send_auth_failure(slot, output, output_length, random, close_after_send);
        return 1;
    }
    authenticated[slot] = 1;
    static const unsigned char success[] = {52};
    if (!queue_encrypted(slot, success, sizeof(success), output, output_length, random))
        close_after_send[slot] = 1;
    else write_text("SSH USER ZX ED25519 KEY AUTHENTICATED");
    return 1;
}

static int queue_server_rekey(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT],
    unsigned char server_kex[CLIENT_LIMIT][1024],
    unsigned int server_kex_length[CLIENT_LIMIT],
    zx_hmac_drbg_ctx random[CLIENT_LIMIT]);
static int build_kex_reply(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT],
    unsigned char server_kex[CLIENT_LIMIT][1024],
    unsigned int server_kex_length[CLIENT_LIMIT],
    unsigned char client_kex[CLIENT_LIMIT][SSH_KEX_PAYLOAD_MAX],
    unsigned int client_kex_length[CLIENT_LIMIT],
    unsigned char client_ident[CLIENT_LIMIT][ZX_SSH_IDENT_MAX_LINE],
    unsigned int client_ident_length[CLIENT_LIMIT],
    const unsigned char client_ephemeral[32],
    const unsigned char server_ephemeral[32],
    const unsigned char shared_secret[32], zx_hmac_drbg_ctx random[CLIENT_LIMIT],
    int rekey);

static void handle_encrypted_payload(unsigned int slot,
    const unsigned char *payload, unsigned int length,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT],
    unsigned char close_after_send[CLIENT_LIMIT],
    zx_hmac_drbg_ctx random[CLIENT_LIMIT],
    unsigned char server_kex[CLIENT_LIMIT][1024],
    unsigned int server_kex_length[CLIENT_LIMIT],
    unsigned char client_kex[CLIENT_LIMIT][SSH_KEX_PAYLOAD_MAX],
    unsigned int client_kex_length[CLIENT_LIMIT],
    unsigned char client_ident[CLIENT_LIMIT][ZX_SSH_IDENT_MAX_LINE],
    unsigned int client_ident_length[CLIENT_LIMIT])
{
    unsigned char response[64];
    if (!length) { close_after_send[slot] = 1; return; }
    if (payload[0] == ZX_SSH_MSG_KEXINIT) {
        zx_ssh_kexinit client, server;
        zx_ssh_kex_selection selection;
        if (rekey_state[slot] == 0 &&
            !queue_server_rekey(slot, output, output_length, server_kex,
                                server_kex_length, random)) {
            close_after_send[slot] = 1;
            return;
        }
        if (rekey_state[slot] != 1 || length > SSH_KEX_PAYLOAD_MAX) {
            close_after_send[slot] = 1;
            return;
        }
        for (unsigned int i = 0; i < length; ++i) client_kex[slot][i] = payload[i];
        client_kex_length[slot] = length;
        if (zx_ssh_kexinit_decode(payload, length, &client) < 0 ||
            zx_ssh_kexinit_decode(server_kex[slot], server_kex_length[slot],
                                  &server) < 0 ||
            zx_ssh_kexinit_negotiate(&client, &server, 1, &selection) != 0) {
            close_after_send[slot] = 1;
            return;
        }
        pending_cipher_c2s_type[slot] = negotiated_cipher(&selection.algorithms[2]);
        pending_cipher_s2c_type[slot] = negotiated_cipher(&selection.algorithms[3]);
        pending_mac_c2s_type[slot] = cipher_uses_aead(pending_cipher_c2s_type[slot]) ?
            SSH_MAC_NONE : negotiated_mac(&selection.algorithms[4]);
        pending_mac_s2c_type[slot] = cipher_uses_aead(pending_cipher_s2c_type[slot]) ?
            SSH_MAC_NONE : negotiated_mac(&selection.algorithms[5]);
        if (!pending_cipher_c2s_type[slot] || !pending_cipher_s2c_type[slot] ||
            (!cipher_uses_aead(pending_cipher_c2s_type[slot]) &&
             !pending_mac_c2s_type[slot]) ||
            (!cipher_uses_aead(pending_cipher_s2c_type[slot]) &&
             !pending_mac_s2c_type[slot])) {
            close_after_send[slot] = 1;
            return;
        }
        rekey_state[slot] = 2;
        write_text("SSH REKEY ALGORITHMS AGREED");
        return;
    }
    if (rekey_state[slot] == 2 && payload[0] == 30) {
        unsigned char private_key[32], server_public[32], shared_secret[32];
        int exchange_ok = length == 37 && payload[1] == 0 && payload[2] == 0 &&
            payload[3] == 0 && payload[4] == 32 &&
            zx_ssh_curve25519_keypair(&random[slot], private_key,
                                     server_public) == 0 &&
            zx_ssh_curve25519_shared(shared_secret, private_key,
                                     payload + 5) == 0 &&
            build_kex_reply(slot, output, output_length, server_kex,
                server_kex_length, client_kex, client_kex_length,
                client_ident, client_ident_length, payload + 5, server_public,
                shared_secret, random, 1);
        volatile unsigned char *secret = private_key;
        for (unsigned int i = 0; i < 32; ++i) secret[i] = 0;
        secret = shared_secret;
        for (unsigned int i = 0; i < 32; ++i) secret[i] = 0;
        for (unsigned int i = 0; i < 32; ++i) server_public[i] = 0;
        if (!exchange_ok) close_after_send[slot] = 1;
        else write_text("SSH REKEY NEWKEYS SENT");
        return;
    }
    if (rekey_state[slot] == 3 && payload[0] == 21 && length == 1) {
        cipher_c2s[slot] = rekey_cipher_c2s[slot];
        chacha_c2s[slot] = rekey_chacha_c2s[slot];
        aesgcm_c2s[slot] = rekey_aesgcm_c2s[slot];
        for (unsigned int i = 0; i < mac_key_length(pending_mac_c2s_type[slot]); ++i)
            mac_c2s[slot][i] = rekey_mac_c2s[slot][i];
        mac_c2s_type[slot] = pending_mac_c2s_type[slot];
        mac_s2c_type[slot] = pending_mac_s2c_type[slot];
        cipher_c2s_type[slot] = pending_cipher_c2s_type[slot];
        cipher_s2c_type[slot] = pending_cipher_s2c_type[slot];
        rekey_state[slot] = 0;
        if (strict_kex[slot]) sequence_in[slot] = 0;
        rekey_started_tick[slot] = zx_ticks();
        write_text("SSH REKEY COMPLETE");
        return;
    }
    if (payload[0] == 1) { /* SSH_MSG_DISCONNECT */
        unsigned int offset = 5, description_length, language_length;
        const unsigned char *description, *language;
        if (length < 5 ||
            !take_string(payload, length, &offset, &description,
                         &description_length) ||
            !take_string(payload, length, &offset, &language, &language_length) ||
            offset != length) {
            close_after_send[slot] = 1;
            return;
        }
        (void)description;
        (void)description_length;
        (void)language;
        (void)language_length;
        close_after_send[slot] = 1;
        return;
    }
    if (payload[0] == 7) { /* RFC 8308 SSH_MSG_EXT_INFO */
        unsigned int offset = 5;
        if (length < 5) { close_after_send[slot] = 1; return; }
        unsigned int extension_count = read_u32(payload + 1);
        for (unsigned int i = 0; i < extension_count; ++i) {
            unsigned int name_length, value_length;
            const unsigned char *name, *value;
            if (!take_string(payload, length, &offset, &name, &name_length) ||
                !take_string(payload, length, &offset, &value, &value_length)) {
                close_after_send[slot] = 1;
                return;
            }
            (void)name;
            (void)name_length;
            (void)value;
            (void)value_length;
        }
        if (offset != length) close_after_send[slot] = 1;
        return;
    }
    /* These connection-level packets are valid both before and after the
       userauth transition. An unsupported global request must be refused,
       not treated as a fatal protocol error (OpenSSH uses keepalives). */
    if (payload[0] == 2) { /* SSH_MSG_IGNORE */
        unsigned int offset = 1, ignored_length;
        const unsigned char *ignored;
        if (take_string(payload, length, &offset, &ignored, &ignored_length) &&
            offset == length) return;
        close_after_send[slot] = 1;
        return;
    }
    if (payload[0] == 4) { /* SSH_MSG_DEBUG */
        unsigned int offset = 2, message_length, language_length;
        const unsigned char *message, *language;
        if (length >= 2 &&
            take_string(payload, length, &offset, &message, &message_length) &&
            take_string(payload, length, &offset, &language, &language_length) &&
            offset == length) return;
        close_after_send[slot] = 1;
        return;
    }
    if (payload[0] == 3) { /* SSH_MSG_UNIMPLEMENTED */
        if (length == 5) return;
        close_after_send[slot] = 1;
        return;
    }
    if (payload[0] == 80) { /* SSH_MSG_GLOBAL_REQUEST */
        unsigned int offset = 1, name_length;
        const unsigned char *name;
        if (!take_string(payload, length, &offset, &name, &name_length) ||
            offset >= length || payload[offset] > 1) {
            close_after_send[slot] = 1;
            return;
        }
        int want_reply = payload[offset++] != 0;
        int forward_result = authenticated[slot]
            ? handle_remote_forward_request(slot, name, name_length, payload,
                length, offset, want_reply, output, output_length, random)
            : 0;
        if (forward_result < 0) {
            close_after_send[slot] = 1;
        } else if (forward_result > 0) {
            return;
        } else if (want_reply) {
            const unsigned char failure[] = {82}; /* REQUEST_FAILURE */
            if (!queue_encrypted(slot, failure, sizeof(failure), output,
                                 output_length, random))
                close_after_send[slot] = 1;
        }
        return;
    }
    if (payload[0] == 81 || payload[0] == 82) return;
    if (payload[0] == 61 && !authenticated[slot]) {
        unsigned int offset = 1, response_count = 0, password_length = 0;
        const unsigned char *password = 0;
        int valid = keyboard_interactive_pending[slot] && length >= 5;
        if (valid) {
            response_count = read_u32(payload + offset);
            offset += 4;
            valid = response_count == 1 &&
                    take_string(payload, length, &offset, &password,
                                &password_length) && offset == length;
        }
        if (valid && password_length <= sizeof(auth_password) &&
            password_matches(password, password_length))
            send_auth_success(slot, output, output_length, random,
                              close_after_send);
        else
            send_auth_failure(slot, output, output_length, random,
                              close_after_send);
        return;
    }
    if (payload[0] == 5 && !authenticated[slot]) {
        unsigned int offset = 1, service_length;
        const unsigned char *service;
        static const unsigned char accept[] = {
            6, 0, 0, 0, 12, 's','s','h','-','u','s','e','r','a','u','t','h'
        };
        if (take_string(payload, length, &offset, &service, &service_length) &&
            offset == length && same_string(service, service_length, "ssh-userauth")) {
            if (!queue_encrypted(slot, accept, sizeof(accept), output,
                                 output_length, random)) close_after_send[slot] = 1;
            else write_text("SSH USERAUTH SERVICE ACCEPTED");
        } else close_after_send[slot] = 1;
        return;
    }
    if (payload[0] == 50 && !authenticated[slot]) {
        /* Dispatch publickey separately; password keeps its constant-time check. */
        unsigned int method_offset = 1, ignored_length;
        const unsigned char *ignored;
        if (take_string(payload, length, &method_offset, &ignored, &ignored_length) &&
            take_string(payload, length, &method_offset, &ignored, &ignored_length) &&
            take_string(payload, length, &method_offset, &ignored, &ignored_length) &&
            same_string(ignored, ignored_length, "publickey")) {
            (void)handle_publickey_auth(slot, payload, length, output,
                                        output_length, random, close_after_send);
            return;
        }
        method_offset = 1;
        const unsigned char *method_user, *method_service, *method_name;
        unsigned int method_user_length, method_service_length, method_name_length;
        if (take_string(payload, length, &method_offset, &method_user,
                        &method_user_length) &&
            take_string(payload, length, &method_offset, &method_service,
                        &method_service_length) &&
            take_string(payload, length, &method_offset, &method_name,
                        &method_name_length) &&
            same_string(method_name, method_name_length, "keyboard-interactive")) {
            const unsigned char *language, *submethods;
            unsigned int language_length, submethods_length;
            int valid = same_string(method_user, method_user_length, "zx") &&
                same_string(method_service, method_service_length, "ssh-connection") &&
                take_string(payload, length, &method_offset, &language,
                            &language_length) &&
                take_string(payload, length, &method_offset, &submethods,
                            &submethods_length) && method_offset == length;
            (void)language;
            (void)language_length;
            (void)submethods;
            (void)submethods_length;
            if (!valid || keyboard_interactive_pending[slot]) {
                send_auth_failure(slot, output, output_length, random,
                                  close_after_send);
                return;
            }
            static const unsigned char prompt[] = "Password: ";
            static const unsigned char name[] = "ZX Fusion";
            unsigned char challenge[96];
            unsigned int challenge_length = 0;
            challenge[challenge_length++] = 60;
            challenge_length += put_string(challenge + challenge_length,
                name, sizeof(name) - 1);
            challenge_length += put_string(challenge + challenge_length,
                (const unsigned char *)"", 0);
            challenge_length += put_string(challenge + challenge_length,
                (const unsigned char *)"", 0);
            put_u32(challenge + challenge_length, 1);
            challenge_length += 4;
            challenge_length += put_string(challenge + challenge_length,
                prompt, sizeof(prompt) - 1);
            challenge[challenge_length++] = 0;
            if (!queue_encrypted(slot, challenge, challenge_length, output,
                                 output_length, random))
                close_after_send[slot] = 1;
            else keyboard_interactive_pending[slot] = 1;
            return;
        }
        unsigned int offset = 1, user_length, service_length, method_length;
        const unsigned char *user = 0, *service = 0, *method = 0, *password = 0;
        unsigned int password_length = 0;
        int valid = take_string(payload, length, &offset, &user, &user_length) &&
                    take_string(payload, length, &offset, &service, &service_length) &&
                    take_string(payload, length, &offset, &method, &method_length);
        if (valid && same_string(method, method_length, "password") && offset < length) {
            unsigned char change_request = payload[offset++];
            if (change_request != 0) {
                send_auth_failure(slot, output, output_length, random,
                                  close_after_send);
                return;
            }
            valid = take_string(payload, length, &offset, &password,
                                &password_length);
        } else valid = 0;
        int accepted = valid && same_string(user, user_length, "zx") &&
            same_string(service, service_length, "ssh-connection") &&
            offset == length && password_length <= sizeof(auth_password) &&
            password_matches(password, password_length);
        if (accepted) {
            send_auth_success(slot, output, output_length, random,
                              close_after_send);
        } else {
            send_auth_failure(slot, output, output_length, random, close_after_send);
        }
        return;
    }
    if (!authenticated[slot]) { close_after_send[slot] = 1; return; }
    if ((payload[0] == 91 || payload[0] == 92) && length >= 5) {
        unsigned int local_channel = read_u32(payload + 1);
        unsigned int ci;
        for (ci = 0; ci < CHANNEL_LIMIT; ++ci)
            if (channel_owner[ci] == slot + 1 &&
                server_channel_id[ci] == local_channel &&
                channel_open_pending[ci]) break;
        if (ci == CHANNEL_LIMIT) return;
        if (payload[0] == 91 && length == 17) {
            unsigned int peer_id = read_u32(payload + 5);
            unsigned int peer_window = read_u32(payload + 9);
            unsigned int peer_max_packet = read_u32(payload + 13);
            if (!peer_max_packet) {
                close_after_send[slot] = 1;
                return;
            }
            client_channel[ci] = peer_id;
            channel_peer_window[ci] = peer_window;
            channel_peer_max_packet[ci] = peer_max_packet;
            channel_open[ci] = 1;
            channel_open_pending[ci] = 0;
            active_channel[slot] = ci;
            write_text("SSH REMOTE TCP FORWARD CHANNEL OPENED");
        } else if (payload[0] == 92 && length >= 13) {
            release_channel(ci);
            write_text("SSH REMOTE TCP FORWARD CHANNEL REFUSED");
        } else {
            close_after_send[slot] = 1;
        }
        return;
    }
    /* Channel messages name the server's local channel id. Select the matching
       channel before touching its independent shell/SFTP/window state. */
    if ((payload[0] == 98 || payload[0] == 94 || payload[0] == 96 ||
         payload[0] == 97 || payload[0] == 93) && length >= 5) {
        if (!select_channel(slot, read_u32(payload + 1))) return;
    }
    if (payload[0] == 90) {
        unsigned int offset = 1, kind_length;
        const unsigned char *kind;
        if (!take_string(payload, length, &offset, &kind, &kind_length) ||
            length - offset < 12) {
            close_after_send[slot] = 1; return;
        }
        unsigned int peer_id = read_u32(payload + offset);
        unsigned int peer_window = read_u32(payload + offset + 4);
        unsigned int peer_max_packet = read_u32(payload + offset + 8);
        if (!peer_max_packet) {
            close_after_send[slot] = 1; return;
        }
        offset += 12;
        int allocated = allocate_channel(slot, peer_id);
        if (allocated < 0) {
            send_channel_open_failure(slot, peer_id, 4,
                "No free channel slots", output, output_length, random);
            return;
        }
        unsigned int ci = (unsigned int)allocated;
        channel_peer_window[ci] = peer_window;
        channel_peer_max_packet[ci] = peer_max_packet;
        direct_tcp_active[channel_index(slot)] = direct_tcp_remote_eof[channel_index(slot)] = 0;
        direct_tcp_eof_sent[channel_index(slot)] = 0;
        direct_tcp_client_eof[channel_index(slot)] = 0;
        direct_tcp_handle[channel_index(slot)] = 0;
        sftp_rx_length[channel_index(slot)] = 0;
        channel_close_sent[channel_index(slot)] = 0;
        channel_finish_pending[channel_index(slot)] = 0;
        channel_finish_status[channel_index(slot)] = 0;
        if (same_string(kind, kind_length, "direct-tcpip")) {
            const unsigned char *host, *originator;
            unsigned int host_length, originator_length;
            unsigned char address[4];
            if (!take_string(payload, length, &offset, &host, &host_length) ||
                length - offset < 4) {
                release_channel(ci);
                close_after_send[slot] = 1; return;
            }
            unsigned int port = read_u32(payload + offset); offset += 4;
            if (!take_string(payload, length, &offset, &originator,
                             &originator_length) || length - offset != 4 ||
                port == 0 || port > 65535) {
                send_channel_open_failure(slot, client_channel[ci], 2,
                    "Invalid TCP forwarding request", output,
                    output_length, random);
                release_channel(ci);
                return;
            }
            int resolved = parse_ipv4_literal(host, host_length, address);
            if (!resolved)
                resolved = zx_dns_resolve(host, host_length, address) == 0;
            if (!resolved) {
                send_channel_open_failure(slot, client_channel[ci], 2,
                    "DNS lookup failed", output, output_length, random);
                release_channel(ci);
                return;
            }
            (void)originator;
            (void)originator_length;
            int forwarded = zx_tcp_connect(address, (unsigned short)port);
            if (forwarded <= 0) {
                send_channel_open_failure(slot, client_channel[ci], 2,
                    "TCP connection failed", output, output_length, random);
                release_channel(ci);
                return;
            }
            direct_tcp_active[channel_index(slot)] = 1;
            direct_tcp_handle[channel_index(slot)] = (unsigned int)forwarded;
            session_ready[channel_index(slot)] = 1;
            channel_rx_window[ci] = SSH_CHANNEL_PENDING_MAX;
            write_text("SSH DIRECT-TCPIP CHANNEL OPENED");
        } else if (same_string(kind, kind_length, "session") &&
                   offset == length) {
            channel_rx_window[ci] = SSH_CHANNEL_RX_WINDOW;
            write_text("SSH SESSION CHANNEL OPEN REQUESTED");
        } else {
            send_channel_open_failure(slot, client_channel[channel_index(slot)], 3,
                "Unsupported channel type", output, output_length, random);
            release_channel(ci);
            return;
        }
        response[0] = 91;
        put_u32(response + 1, client_channel[ci]);
        put_u32(response + 5, server_channel_id[ci]);
        put_u32(response + 9, channel_rx_window[ci]);
        put_u32(response + 13, SSH_CHANNEL_RX_MAX_PACKET);
        channel_open[ci] = 1;
        if (!queue_encrypted(slot, response, 17, output, output_length, random))
            close_after_send[slot] = 1;
        return;
    }
    if (payload[0] == 98 && channel_open[channel_index(slot)]) {
        unsigned int offset = 5, request_length;
        const unsigned char *request;
        if (length < 10 || !take_string(payload, length, &offset, &request,
                                        &request_length) || offset >= length) {
            close_after_send[slot] = 1; return;
        }
        unsigned int want_reply = payload[offset++];
        int accepted = 0, exec_requested = 0;
        const unsigned char *exec_command = 0;
        unsigned int exec_command_size = 0;
        if (same_string(request, request_length, "pty-req")) {
            accepted = parse_pty_request(slot, payload, length, offset);
            if (accepted) pty_requested[channel_index(slot)] = 1;
        } else if (same_string(request, request_length, "window-change")) {
            /* Remote resize is acknowledged when requested but does not yet
               change the fixed-width ZX text console. */
            accepted = length - offset == 16;
        } else if (same_string(request, request_length, "env")) {
            const unsigned char *name, *value;
            unsigned int name_length, value_length;
            accepted = take_string(payload, length, &offset, &name,
                                   &name_length) &&
                       take_string(payload, length, &offset, &value,
                                   &value_length) && offset == length &&
                       ssh_env_set(channel_index(slot), name, name_length,
                                   value, value_length);
        } else if (same_string(request, request_length, "signal")) {
            const unsigned char *signal_name;
            unsigned int signal_length;
            if (take_string(payload, length, &offset, &signal_name, &signal_length) &&
                offset == length && same_string(signal_name, signal_length, "INT")) {
                if (pty_attached[channel_index(slot)]) {
                    (void)zx_pty_key(pty_terminal[channel_index(slot)], 3);
                } else {
                    command_length[channel_index(slot)] = 0;
                    static const unsigned char interrupt[] = "^C\r\nzx> ";
                    send_bytes(slot, interrupt, sizeof(interrupt) - 1,
                               output, output_length, random);
                }
                accepted = 1;
            }
        }
        else if (same_string(request, request_length, "shell")) {
            accepted = 1; session_ready[channel_index(slot)] = 1;
            write_text("SSH INTERACTIVE SHELL REQUESTED");
        } else if (same_string(request, request_length, "subsystem")) {
            const unsigned char *subsystem;
            unsigned int subsystem_length;
            if (take_string(payload, length, &offset, &subsystem,
                            &subsystem_length) && offset == length &&
                same_string(subsystem, subsystem_length, "sftp")) {
                accepted = 1;
                session_ready[channel_index(slot)] = 1;
                sftp_active[channel_index(slot)] = 1;
                sftp_rx_length[channel_index(slot)] = 0;
                sftp_file_open[channel_index(slot)] = sftp_dir_open[channel_index(slot)] = 0;
                sftp_file_readable[channel_index(slot)] = sftp_file_writable[channel_index(slot)] = 0;
                sftp_file_append[channel_index(slot)] = 0;
                sftp_file_fd[channel_index(slot)] = 0;
                sftp_file_flags[channel_index(slot)] = 0;
                sftp_file_metadata_flags[channel_index(slot)] = 0;
                sftp_dir_count[channel_index(slot)] = sftp_dir_offset[channel_index(slot)] = 0;
                write_text("SSH SFTP SUBSYSTEM REQUESTED");
            }
        } else if (same_string(request, request_length, "exec")) {
            if (take_string(payload, length, &offset, &exec_command,
                            &exec_command_size)) {
                accepted = 1; session_ready[channel_index(slot)] = 1;
                exec_requested = 1;
                write_text("SSH EXEC REQUEST RECEIVED");
            }
        }
        if (want_reply) {
            response[0] = accepted ? 99 : 100;
            put_u32(response + 1, client_channel[channel_index(slot)]);
            if (!queue_encrypted(slot, response, 5, output, output_length, random))
                close_after_send[slot] = 1;
        }
        if (exec_requested) {
            int command_status = execute_command(slot, exec_command,
                exec_command_size, output, output_length, random, 0);
            if (command_status != -3) {
                channel_finish_pending[channel_index(slot)] = 1;
                channel_finish_status[channel_index(slot)] = (unsigned int)command_status;
                session_ready[channel_index(slot)] = 0;
            }
            write_text("SSH EXEC RESPONSE QUEUED");
        }
        if (same_string(request, request_length, "shell")) {
            static const unsigned char banner[] = "ZX Fusion remote shell\nzx> ";
            send_bytes(slot, banner, sizeof(banner) - 1, output,
                       output_length, random);
        }
        return;
    }
    if (payload[0] == 94 && session_ready[channel_index(slot)]) {
        unsigned int offset = 5, data_length;
        const unsigned char *data;
        unsigned char echo_buffer[SSH_CONTROL_FRAME_SIZE];
        unsigned int echo_length = 0;
        if (length < 9 || read_u32(payload + 1) != server_channel_id[channel_index(slot)] ||
            !take_string(payload, length, &offset, &data, &data_length) ||
            offset != length || data_length > SSH_CHANNEL_RX_MAX_PACKET ||
            data_length > channel_rx_window[channel_index(slot)]) {
            close_after_send[slot] = 1; return;
        }
        channel_rx_window[channel_index(slot)] -= data_length;
        if (direct_tcp_active[channel_index(slot)]) {
            if (data_length > sizeof(sftp_rx[channel_index(slot)]) - sftp_rx_length[channel_index(slot)]) {
                close_after_send[slot] = 1;
                return;
            }
            for (unsigned int i = 0; i < data_length; ++i)
                sftp_rx[channel_index(slot)][sftp_rx_length[channel_index(slot)] + i] = data[i];
            sftp_rx_length[channel_index(slot)] += data_length;
            return;
        }
        if (sftp_active[channel_index(slot)]) {
            sftp_handle_stream(slot, data, data_length, output,
                               output_length, random);
            if (session_ready[channel_index(slot)] &&
                channel_rx_window[channel_index(slot)] < SSH_CHANNEL_RX_WINDOW / 2) {
                unsigned int replenish = SSH_CHANNEL_RX_WINDOW -
                                         channel_rx_window[channel_index(slot)];
                unsigned char adjust[9] = {93, 0, 0, 0, 0, 0, 0, 0, 0};
                put_u32(adjust + 1, client_channel[channel_index(slot)]);
                put_u32(adjust + 5, replenish);
                if (queue_encrypted(slot, adjust, sizeof(adjust), output,
                                    output_length, random))
                    channel_rx_window[channel_index(slot)] += replenish;
                else close_after_send[slot] = 1;
            }
            return;
        }
        if (scp_active[channel_index(slot)]) {
            scp_handle_data(slot, data, data_length,
                            output, output_length, random);
            if (session_ready[channel_index(slot)] &&
                channel_rx_window[channel_index(slot)] < SSH_CHANNEL_RX_WINDOW / 2) {
                unsigned int replenish = SSH_CHANNEL_RX_WINDOW -
                                         channel_rx_window[channel_index(slot)];
                unsigned char adjust[9] = {93, 0, 0, 0, 0, 0, 0, 0, 0};
                put_u32(adjust + 1, client_channel[channel_index(slot)]);
                put_u32(adjust + 5, replenish);
                if (queue_encrypted(slot, adjust, sizeof(adjust), output,
                                    output_length, random))
                    channel_rx_window[channel_index(slot)] += replenish;
                else close_after_send[slot] = 1;
            }
            return;
        }
        if (pty_attached[channel_index(slot)]) {
            unsigned char input[ZX_SYS_PTY_BUFFER_MAX];
            unsigned int input_length = 0;
            int overflow = 0;
            for (unsigned int i = 0; i < data_length; ++i) {
                unsigned char ch = data[i];
                unsigned char state = pty_escape_state[channel_index(slot)];
                if (state == 1) {
                    if (ch == '[') { pty_escape_state[channel_index(slot)] = 2; continue; }
                    if (!terminal_send_input(pty_terminal[channel_index(slot)], input,
                                             input_length) ||
                        zx_pty_key(pty_terminal[channel_index(slot)], ZX_KEY_ESCAPE) != 0)
                        overflow = 1;
                    input_length = 0;
                    pty_escape_state[channel_index(slot)] = 0;
                } else if (state == 2 || state == 3) {
                    int key = 0;
                    if (state == 3 && ch == '~') key = ZX_KEY_DELETE;
                    else if (state == 2) {
                        if (ch == 'A') key = ZX_KEY_UP;
                        else if (ch == 'B') key = ZX_KEY_DOWN;
                        else if (ch == 'C') key = ZX_KEY_RIGHT;
                        else if (ch == 'D') key = ZX_KEY_LEFT;
                        else if (ch == 'H') key = ZX_KEY_HOME;
                        else if (ch == 'F') key = ZX_KEY_END;
                        else if (ch == '3') {
                            pty_escape_state[channel_index(slot)] = 3;
                            continue;
                        }
                    }
                    pty_escape_state[channel_index(slot)] = 0;
                    if (key) {
                        if (!terminal_send_input(pty_terminal[channel_index(slot)], input,
                                                 input_length) ||
                            zx_pty_key(pty_terminal[channel_index(slot)], key) != 0)
                            overflow = 1;
                        input_length = 0;
                        continue;
                    }
                    continue;
                }
                if (ch == 0x1b) {
                    pty_escape_state[channel_index(slot)] = 1;
                    continue;
                }
                if (pty_last_cr[channel_index(slot)] && ch == '\n') {
                    pty_last_cr[channel_index(slot)] = 0;
                    continue;
                }
                pty_last_cr[channel_index(slot)] = 0;
                if (ch == '\r') {
                    pty_last_cr[channel_index(slot)] = 1;
                    ch = '\n';
                } else if (ch == 127) ch = '\b';
                if (input_length < sizeof(input)) input[input_length++] = ch;
                else overflow = 1;
            }
            if (!terminal_send_input(pty_terminal[channel_index(slot)], input,
                                     input_length)) overflow = 1;
            if (overflow) {
                static const unsigned char overflow[] = "\r\nPTY input queue full\r\n";
                send_bytes(slot, overflow, sizeof(overflow) - 1,
                           output, output_length, random);
                close_after_send[slot] = 1;
                return;
            }
            if (session_ready[channel_index(slot)] &&
                channel_rx_window[channel_index(slot)] < SSH_CHANNEL_RX_WINDOW / 2) {
                unsigned int replenish = SSH_CHANNEL_RX_WINDOW -
                                         channel_rx_window[channel_index(slot)];
                unsigned char adjust[9] = {93, 0, 0, 0, 0, 0, 0, 0, 0};
                put_u32(adjust + 1, client_channel[channel_index(slot)]);
                put_u32(adjust + 5, replenish);
                if (queue_encrypted(slot, adjust, sizeof(adjust), output,
                                    output_length, random))
                    channel_rx_window[channel_index(slot)] += replenish;
                else close_after_send[slot] = 1;
            }
            return;
        }
        for (unsigned int i = 0; i < data_length; ++i) {
            unsigned char ch = data[i];
            if (pty_last_cr[channel_index(slot)] && ch == '\n') {
                pty_last_cr[channel_index(slot)] = 0;
                continue;
            }
            pty_last_cr[channel_index(slot)] = 0;
            if (ch == '\r') {
                pty_last_cr[channel_index(slot)] = 1;
                ch = '\n';
            }
            if (ch == '\n') {
                if (!pty_requested[channel_index(slot)])
                    send_bytes(slot, command_line[channel_index(slot)], command_length[channel_index(slot)],
                               output, output_length, random);
                else if (pty_echo[channel_index(slot)]) {
                    if (sizeof(echo_buffer) - echo_length < 2) {
                        send_bytes(slot, echo_buffer, echo_length, output,
                                   output_length, random);
                        echo_length = 0;
                    }
                    echo_buffer[echo_length++] = '\r';
                    echo_buffer[echo_length++] = '\n';
                    send_bytes(slot, echo_buffer, echo_length, output,
                               output_length, random);
                    echo_length = 0;
                }
                if (!pty_requested[channel_index(slot)])
                    send_bytes(slot, (const unsigned char *)"\r\n", 2,
                               output, output_length, random);
                (void)execute_command(slot, command_line[channel_index(slot)], command_length[channel_index(slot)],
                                      output, output_length, random, 1);
                command_length[channel_index(slot)] = 0;
            } else if (ch == 3 && pty_requested[channel_index(slot)] && pty_isig[channel_index(slot)]) {
                command_length[channel_index(slot)] = 0;
                static const unsigned char interrupt[] = "^C\r\nzx> ";
                if (echo_length) {
                    send_bytes(slot, echo_buffer, echo_length, output,
                               output_length, random);
                    echo_length = 0;
                }
                send_bytes(slot, interrupt, sizeof(interrupt) - 1,
                           output, output_length, random);
            } else if (ch == 4 && pty_requested[channel_index(slot)] && !command_length[channel_index(slot)]) {
                (void)send_channel_status(slot, 0, output, output_length, random);
                (void)send_channel_close(slot, output, output_length, random);
                session_ready[channel_index(slot)] = 0;
            } else if ((ch == 8 || ch == 127) && pty_requested[channel_index(slot)] &&
                       pty_icanon[channel_index(slot)]) {
                if (command_length[channel_index(slot)]) {
                    --command_length[channel_index(slot)];
                    if (pty_echo[channel_index(slot)]) {
                        static const unsigned char erase[] = "\b \b";
                        if (sizeof(echo_buffer) - echo_length < sizeof(erase) - 1) {
                            send_bytes(slot, echo_buffer, echo_length, output,
                                       output_length, random);
                            echo_length = 0;
                        }
                        for (unsigned int j = 0; j < sizeof(erase) - 1; ++j)
                            echo_buffer[echo_length++] = erase[j];
                    }
                }
            } else if (ch >= 32 && ch <= 126 && command_length[channel_index(slot)] < 255) {
                command_line[channel_index(slot)][command_length[channel_index(slot)]++] = ch;
                if (pty_requested[channel_index(slot)] && pty_echo[channel_index(slot)]) {
                    if (echo_length == sizeof(echo_buffer)) {
                        send_bytes(slot, echo_buffer, echo_length, output,
                                   output_length, random);
                        echo_length = 0;
                    }
                    echo_buffer[echo_length++] = ch;
                }
            }
        }
        if (echo_length)
            send_bytes(slot, echo_buffer, echo_length, output,
                       output_length, random);
        if (session_ready[channel_index(slot)] && channel_rx_window[channel_index(slot)] < SSH_CHANNEL_RX_WINDOW / 2) {
            unsigned int replenish = SSH_CHANNEL_RX_WINDOW - channel_rx_window[channel_index(slot)];
            unsigned char adjust[9] = {93, 0, 0, 0, 0, 0, 0, 0, 0};
            put_u32(adjust + 1, client_channel[channel_index(slot)]);
            put_u32(adjust + 5, replenish);
            if (queue_encrypted(slot, adjust, sizeof(adjust), output,
                                output_length, random))
                channel_rx_window[channel_index(slot)] += replenish;
            else close_after_send[slot] = 1;
        }
        return;
    }
    if (payload[0] == 96 || payload[0] == 97) {
        if (direct_tcp_active[channel_index(slot)]) {
            if (payload[0] == 96) {
                if (!direct_tcp_client_eof[channel_index(slot)])
                    direct_tcp_client_eof[channel_index(slot)] = 1;
            } else {
                unsigned char close_packet[5] = {97, 0, 0, 0, 0};
                put_u32(close_packet + 1, client_channel[channel_index(slot)]);
                (void)queue_encrypted(slot, close_packet, sizeof(close_packet),
                                      output, output_length, random);
                release_channel(channel_index(slot));
            }
            return;
        }
        if (payload[0] == 97) {
            /* A channel close terminates only this logical stream. */
            if (!channel_close_sent[channel_index(slot)]) {
                unsigned char reply[5] = {97, 0, 0, 0, 0};
                put_u32(reply + 1, client_channel[channel_index(slot)]);
                (void)queue_encrypted(slot, reply, sizeof(reply), output,
                                      output_length, random);
            }
            release_channel(channel_index(slot));
            return;
        }
        session_ready[channel_index(slot)] = 0;
        if (payload[0] == 96) {
            /* A streamed cat owns the channel until the file reaches EOF and
               reports its own status. OpenSSH sends stdin EOF immediately
               after an exec request, before any output can be streamed. */
            if (cat_stream_active[channel_index(slot)]) return;
            if (scp_active[channel_index(slot)]) {
                scp_handle_eof(slot, channel_index(slot),
                               output, output_length, random);
                return;
            }
            if (pty_attached[channel_index(slot)]) {
                static const unsigned char eof = 4;
                (void)zx_pty_write(pty_terminal[channel_index(slot)], &eof, 1);
                return;
            }
            /* OpenSSH normally half-closes stdin immediately after sending an
               exec request. The command's own deferred status must win over
               the shell's default successful EOF completion. */
            if (channel_finish_pending[channel_index(slot)]) return;
            /* EOF is the orderly end of input for one-shot subsystems such as
               SFTP. Report success before closing so OpenSSH scp can observe
               the remote subsystem's exit status. */
            (void)send_channel_status(slot, 0, output, output_length, random);
            (void)send_channel_close(slot, output, output_length, random);
        }
        else close_after_send[slot] = 1;
        return;
    }
    if (payload[0] == 93) {
        if (length != 9 || read_u32(payload + 1) != server_channel_id[channel_index(slot)]) {
            close_after_send[slot] = 1;
            return;
        }
        unsigned int adjustment = read_u32(payload + 5);
        if (!adjustment) return;
        if (channel_peer_window[channel_index(slot)] > 0xffffffffu - adjustment)
            channel_peer_window[channel_index(slot)] = 0xffffffffu;
        else channel_peer_window[channel_index(slot)] += adjustment;
        flush_channel_pending(slot, output, output_length, random);
        return;
    }
    {
        char message[] = "SSH UNHANDLED MSG 000";
        unsigned int value = payload[0];
        message[17] = (char)('0' + (value / 100) % 10);
        message[18] = (char)('0' + (value / 10) % 10);
        message[19] = (char)('0' + value % 10);
        write_text(message);
    }
    write_text("SSH UNHANDLED ENCRYPTED MESSAGE");
    close_after_send[slot] = 1;
}

static int build_kex_reply(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT],
    unsigned char server_kex[CLIENT_LIMIT][1024],
    unsigned int server_kex_length[CLIENT_LIMIT],
    unsigned char client_kex[CLIENT_LIMIT][SSH_KEX_PAYLOAD_MAX],
    unsigned int client_kex_length[CLIENT_LIMIT],
    unsigned char client_ident[CLIENT_LIMIT][ZX_SSH_IDENT_MAX_LINE],
    unsigned int client_ident_length[CLIENT_LIMIT],
    const unsigned char client_ephemeral[32],
    const unsigned char server_ephemeral[32],
    const unsigned char shared_secret[32], zx_hmac_drbg_ctx random[CLIENT_LIMIT],
    int rekey)
{
    static const unsigned char host_algorithm[] = "ssh-ed25519";
    unsigned char host_public[32], signature[64], host_blob[64];
    unsigned char signature_blob[96], hash[32], payload[256], frame[512];
    unsigned char iv_c2s[16], iv_s2c[16];
    unsigned char key_c2s[ZX_SSH_CHACHAPOLY_KEY_SIZE];
    unsigned char key_s2c[ZX_SSH_CHACHAPOLY_KEY_SIZE];
    unsigned int host_blob_length, signature_blob_length, pos = 0;
    unsigned int key_length_c2s = cipher_key_length(pending_cipher_c2s_type[slot]);
    unsigned int key_length_s2c = cipher_key_length(pending_cipher_s2c_type[slot]);
    unsigned int mac_length_c2s = mac_key_length(pending_mac_c2s_type[slot]);
    unsigned int mac_length_s2c = mac_key_length(pending_mac_s2c_type[slot]);
    int frame_length;

    if (!key_length_c2s || !key_length_s2c ||
        (!cipher_uses_aead(pending_cipher_c2s_type[slot]) && !mac_length_c2s) ||
        (!cipher_uses_aead(pending_cipher_s2c_type[slot]) && !mac_length_s2c)) return 0;

    if (zx_ed25519_public_from_seed(host_seed, host_public) != 0) return 0;
    host_blob_length = put_string(host_blob, host_algorithm,
                                 sizeof(host_algorithm) - 1);
    host_blob_length += put_string(host_blob + host_blob_length, host_public, 32);
    if (zx_ssh_curve25519_exchange_hash(hash,
            client_ident[slot], client_ident_length[slot],
            server_identification, sizeof(server_identification) - 3,
            client_kex[slot], client_kex_length[slot],
            server_kex[slot], server_kex_length[slot], host_blob,
            host_blob_length, client_ephemeral, server_ephemeral,
            shared_secret) != 0 ||
        zx_ed25519_sign(host_seed, hash, sizeof(hash), host_public,
                        signature) != 0) return 0;
    signature_blob_length = put_string(signature_blob, host_algorithm,
                                       sizeof(host_algorithm) - 1);
    signature_blob_length += put_string(signature_blob + signature_blob_length,
                                        signature, sizeof(signature));

    payload[pos++] = 31; /* SSH_MSG_KEX_ECDH_REPLY */
    pos += put_string(payload + pos, host_blob, host_blob_length);
    pos += put_string(payload + pos, server_ephemeral, 32);
    pos += put_string(payload + pos, signature_blob, signature_blob_length);
    if (rekey) {
        if (!queue_encrypted(slot, payload, pos,
                             output, output_length, random)) return 0;
    } else {
        frame_length = zx_ssh_packet_encode_clear(8, &random[slot], payload, pos,
                                                  frame, sizeof(frame));
        if (frame_length < 0 || !queue_bytes(output[slot], &output_length[slot], frame,
                                              (unsigned int)frame_length)) return 0;
        ++sequence_out[slot];
    }
    payload[0] = 21; /* SSH_MSG_NEWKEYS */
    if (rekey) {
        if (!queue_encrypted(slot, payload, 1,
                             output, output_length, random)) return 0;
    } else {
        frame_length = zx_ssh_packet_encode_clear(8, &random[slot], payload, 1,
                                                  frame, sizeof(frame));
        if (frame_length < 0 || !queue_bytes(output[slot], &output_length[slot], frame,
                                              (unsigned int)frame_length)) return 0;
        ++sequence_out[slot];
    }
    if (strict_kex[slot]) sequence_out[slot] = 0;

    const unsigned char *derive_session_id = rekey ? session_id[slot] : hash;
    unsigned char *next_mac_c2s = rekey ? rekey_mac_c2s[slot] : mac_c2s[slot];
    unsigned char *next_mac_s2c = rekey ? rekey_mac_s2c[slot] : mac_s2c[slot];
    if (zx_ssh_derive_key(iv_c2s, 16, 'A', shared_secret,
                          hash, derive_session_id) != 0 ||
        zx_ssh_derive_key(iv_s2c, 16, 'B', shared_secret,
                          hash, derive_session_id) != 0 ||
        zx_ssh_derive_key(key_c2s, key_length_c2s, 'C', shared_secret,
                          hash, derive_session_id) != 0 ||
        zx_ssh_derive_key(key_s2c, key_length_s2c, 'D', shared_secret,
                          hash, derive_session_id) != 0 ||
        (mac_length_c2s && zx_ssh_derive_key(next_mac_c2s, mac_length_c2s, 'E',
                          shared_secret, hash, derive_session_id) != 0) ||
        (mac_length_s2c && zx_ssh_derive_key(next_mac_s2c, mac_length_s2c, 'F',
                          shared_secret, hash, derive_session_id) != 0))
        return 0;
    if (rekey) {
        if (init_transport_cipher(&rekey_cipher_c2s[slot],
                            &rekey_chacha_c2s[slot],
                            &rekey_aesgcm_c2s[slot],
                            pending_cipher_c2s_type[slot], key_c2s, iv_c2s) != 0 ||
            init_transport_cipher(&rekey_cipher_s2c[slot],
                            &rekey_chacha_s2c[slot],
                            &rekey_aesgcm_s2c[slot],
                            pending_cipher_s2c_type[slot], key_s2c, iv_s2c) != 0)
            return 0;
        /* Our outbound direction switches after sending our NEWKEYS. The
           inbound direction remains old until the peer's NEWKEYS arrives. */
        cipher_s2c[slot] = rekey_cipher_s2c[slot];
        chacha_s2c[slot] = rekey_chacha_s2c[slot];
        aesgcm_s2c[slot] = rekey_aesgcm_s2c[slot];
        for (unsigned int i = 0; i < mac_length_s2c; ++i)
            mac_s2c[slot][i] = rekey_mac_s2c[slot][i];
        mac_s2c_type[slot] = pending_mac_s2c_type[slot];
        cipher_s2c_type[slot] = pending_cipher_s2c_type[slot];
        rekey_state[slot] = 3;
    } else {
        for (unsigned int i = 0; i < 32; ++i) session_id[slot][i] = hash[i];
        cipher_c2s_type[slot] = pending_cipher_c2s_type[slot];
        cipher_s2c_type[slot] = pending_cipher_s2c_type[slot];
        mac_c2s_type[slot] = pending_mac_c2s_type[slot];
        mac_s2c_type[slot] = pending_mac_s2c_type[slot];
        if (init_transport_cipher(&cipher_c2s[slot], &chacha_c2s[slot],
                            &aesgcm_c2s[slot],
                            cipher_c2s_type[slot], key_c2s, iv_c2s) != 0 ||
            init_transport_cipher(&cipher_s2c[slot], &chacha_s2c[slot],
                            &aesgcm_s2c[slot],
                            cipher_s2c_type[slot], key_s2c, iv_s2c) != 0)
            return 0;
        /* RFC 8308: advertise the public-key signature algorithms immediately
           after the first NEWKEYS so clients can choose a supported key type. */
        static const unsigned char extension_name[] = "server-sig-algs";
        static const unsigned char signature_algorithms[] = "ssh-ed25519";
        unsigned char extension[64];
        extension[0] = 7; /* SSH_MSG_EXT_INFO */
        put_u32(extension + 1, 1);
        unsigned int extension_length = 5;
        extension_length += put_string(extension + extension_length,
            extension_name, sizeof(extension_name) - 1);
        extension_length += put_string(extension + extension_length,
            signature_algorithms, sizeof(signature_algorithms) - 1);
        if (!queue_encrypted(slot, extension, extension_length, output,
                             output_length, random))
            return 0;
    }
    for (unsigned int i = 0; i < 16; ++i) iv_c2s[i] = iv_s2c[i] = 0;
    for (unsigned int i = 0; i < sizeof(key_c2s); ++i)
        key_c2s[i] = key_s2c[i] = 0;
    return 1;
}

enum client_protocol {
    CLIENT_PROTOCOL_PROBE = 0,
    CLIENT_PROTOCOL_COMMAND = 1,
    CLIENT_PROTOCOL_SSH = 2
};

static const unsigned char ssh_probe_prefix[] = {'S', 'S', 'H', '-'};
static int build_server_kexinit(unsigned int slot,
    unsigned char server_kex[CLIENT_LIMIT][1024],
    unsigned int server_kex_length[CLIENT_LIMIT],
    zx_hmac_drbg_ctx random[CLIENT_LIMIT], int initial_exchange) {
static const unsigned char initial_kex[] =
        "curve25519-sha256,curve25519-sha256@libssh.org,ext-info-s,"
        "kex-strict-s-v00@openssh.com";
    static const unsigned char rekey_kex[] =
        "curve25519-sha256,curve25519-sha256@libssh.org";
    static const unsigned char host[] = "ssh-ed25519";
    static const unsigned char cipher[] =
        "chacha20-poly1305@openssh.com,aes256-gcm@openssh.com,"
        "aes128-gcm@openssh.com,aes256-ctr,aes192-ctr,aes128-ctr";
    static const unsigned char mac[] =
        "hmac-sha2-512-etm@openssh.com,hmac-sha2-256-etm@openssh.com,"
        "hmac-sha2-512,hmac-sha2-256";
    static const unsigned char compression[] = "none";
    zx_ssh_name_list lists[ZX_SSH_KEXINIT_LIST_COUNT] = {
        {initial_exchange ? initial_kex : rekey_kex,
         initial_exchange ? sizeof(initial_kex) - 1 : sizeof(rekey_kex) - 1},
        {host, sizeof(host) - 1},
        {cipher, sizeof(cipher) - 1}, {cipher, sizeof(cipher) - 1},
        {mac, sizeof(mac) - 1}, {mac, sizeof(mac) - 1},
        {compression, sizeof(compression) - 1},
        {compression, sizeof(compression) - 1}, {0, 0}, {0, 0}
    };
    int payload_length = zx_ssh_kexinit_encode(
        lists, 0, &random[slot], server_kex[slot], sizeof(server_kex[slot]));
    if (payload_length < 0) return 0;
    server_kex_length[slot] = (unsigned int)payload_length;
    return 1;
}

static int queue_server_kexinit(
    unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT],
    unsigned char server_kex[CLIENT_LIMIT][1024],
    unsigned int server_kex_length[CLIENT_LIMIT],
    zx_hmac_drbg_ctx random[CLIENT_LIMIT]) {
    unsigned char frame[SSH_CONTROL_FRAME_SIZE];
    if (!build_server_kexinit(slot, server_kex, server_kex_length, random, 1))
        return 0;
    int frame_length = zx_ssh_packet_encode_clear(8, &random[slot],
        server_kex[slot], server_kex_length[slot], frame, sizeof(frame));
    if (frame_length <= 0 || !queue_bytes(output[slot], &output_length[slot],
                                           frame, (unsigned int)frame_length))
        return 0;
    sequence_out[slot] = 1;
    return 1;
}

static int queue_server_rekey(unsigned int slot,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT],
    unsigned char server_kex[CLIENT_LIMIT][1024],
    unsigned int server_kex_length[CLIENT_LIMIT],
    zx_hmac_drbg_ctx random[CLIENT_LIMIT]) {
    if (!build_server_kexinit(slot, server_kex, server_kex_length, random, 0))
        return 0;
    if (!queue_encrypted(slot, server_kex[slot], server_kex_length[slot],
                         output, output_length, random)) return 0;
    rekey_state[slot] = 1;
    return 1;
}

static void process_request(
    unsigned int slot,
    unsigned char request[CLIENT_LIMIT][REQUEST_LINE_MAX],
    unsigned int *request_length, unsigned char *invalid,
    unsigned char *too_long,
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int *output_length,
    unsigned char *close_after_send);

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

static int queue_ssh_disconnect(
    unsigned char *output, unsigned int *output_length,
    unsigned char *close_after_send, unsigned int slot,
    zx_hmac_drbg_ctx random[CLIENT_LIMIT], unsigned int reason,
    const char *description) {
    unsigned char payload[256];
    unsigned char frame[SSH_CONTROL_FRAME_SIZE];
    unsigned int pos = 0;
    unsigned int description_length = text_length(description);
    static const char language[] = "en";

    if (description_length > sizeof(payload) - 16)
        return 0;
    close_after_send[slot] = 1;
    if (!random[slot].ready)
        return 1;

    payload[pos++] = 1; /* SSH_MSG_DISCONNECT */
    payload[pos++] = 0;
    payload[pos++] = 0;
    payload[pos++] = 0;
    payload[pos++] = (unsigned char)reason;
    payload[pos++] = (unsigned char)(description_length >> 24);
    payload[pos++] = (unsigned char)(description_length >> 16);
    payload[pos++] = (unsigned char)(description_length >> 8);
    payload[pos++] = (unsigned char)description_length;
    for (unsigned int i = 0; i < description_length; ++i)
        payload[pos++] = (unsigned char)description[i];
    payload[pos++] = 0;
    payload[pos++] = 0;
    payload[pos++] = 0;
    payload[pos++] = sizeof(language) - 1;
    for (unsigned int i = 0; i < sizeof(language) - 1; ++i)
        payload[pos++] = (unsigned char)language[i];

    int frame_length = zx_ssh_packet_encode_clear(8, &random[slot], payload,
                                                   pos, frame, sizeof(frame));
    if (frame_length < 0 ||
        !queue_bytes(output, output_length, frame, (unsigned int)frame_length))
        return 0;
    return 1;
}

static void handle_ssh_identification(
    unsigned int slot, unsigned char line[CLIENT_LIMIT][REQUEST_LINE_MAX],
    unsigned int line_length[CLIENT_LIMIT],
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT],
    unsigned char close_after_send[CLIENT_LIMIT],
    unsigned char ssh_stage[CLIENT_LIMIT],
    unsigned char server_kex[CLIENT_LIMIT][1024],
    unsigned int server_kex_length[CLIENT_LIMIT],
    zx_hmac_drbg_ctx random[CLIENT_LIMIT]) {
    unsigned char framed_line[REQUEST_LINE_MAX + 2];
    for (unsigned int i = 0; i < line_length[slot]; ++i)
        framed_line[i] = line[slot][i];
    framed_line[line_length[slot]] = '\r';
    framed_line[line_length[slot] + 1] = '\n';
    unsigned long consumed = 0;
    unsigned long identification_length = 0;
    int result = zx_ssh_ident_decode_line(framed_line,
                                           line_length[slot] + 2,
                                           &consumed,
                                           &identification_length);
    (void)consumed;
    line_length[slot] = 0;

    if (result == ZX_SSH_IDENT_INCOMPLETE)
        return;
    if (result == ZX_SSH_IDENT_BANNER) {
        write_text("SSH CLIENT PRE-IDENTIFICATION BANNER");
        return;
    }
    if (result != ZX_SSH_IDENT_VERSION_2) {
        write_text("SSH CLIENT VERSION REJECTED");
        (void)queue_ssh_disconnect(output[slot], &output_length[slot],
                                   close_after_send, slot, random, 8,
                                   "SSH protocol version not supported");
        return;
    }

    if (identification_length > ZX_SSH_IDENT_MAX_LINE) {
        close_after_send[slot] = 1;
        return;
    }
    write_text("SSH-2.0 CLIENT IDENTIFICATION RECEIVED");
    if (!queue_server_kexinit(slot, output, output_length, server_kex,
                              server_kex_length, random)) {
        if (!queue_ssh_disconnect(output[slot], &output_length[slot],
                                  close_after_send, slot, random, 3,
                                  "SSH KEXINIT setup failed"))
            close_after_send[slot] = 1;
    } else {
        ssh_stage[slot] = SSH_STAGE_KEXINIT;
        write_text("SSH SERVER KEXINIT SENT");
    }
    (void)identification_length;
}

static void handle_legacy_request_byte(
    unsigned int slot, unsigned char ch,
    unsigned char request[CLIENT_LIMIT][REQUEST_LINE_MAX],
    unsigned int request_length[CLIENT_LIMIT],
    unsigned char invalid[CLIENT_LIMIT],
    unsigned char too_long[CLIENT_LIMIT],
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT],
    unsigned char close_after_send[CLIENT_LIMIT]) {
    if (ch == '\r') return;
    if (ch == '\n') {
        process_request(slot, request, request_length, invalid, too_long,
                        output, output_length, close_after_send);
    } else if (ch < 32 || ch > 126) {
        invalid[slot] = 1;
    } else if (request_length[slot] < REQUEST_LINE_MAX) {
        request[slot][request_length[slot]++] = ch;
    } else {
        too_long[slot] = 1;
    }
}

static void handle_client_byte(
    unsigned int slot, unsigned char ch,
    unsigned char protocol[CLIENT_LIMIT],
    unsigned char probe[CLIENT_LIMIT][4], unsigned int probe_length[CLIENT_LIMIT],
    unsigned char request[CLIENT_LIMIT][REQUEST_LINE_MAX],
    unsigned int request_length[CLIENT_LIMIT],
    unsigned char invalid[CLIENT_LIMIT], unsigned char too_long[CLIENT_LIMIT],
    unsigned char output[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
    unsigned int output_length[CLIENT_LIMIT],
    unsigned char close_after_send[CLIENT_LIMIT],
    unsigned char ssh_stage[CLIENT_LIMIT],
    unsigned char ssh_frame[CLIENT_LIMIT][SSH_FRAME_BUFFER_SIZE],
    unsigned int ssh_frame_length[CLIENT_LIMIT],
    unsigned char server_kex[CLIENT_LIMIT][1024],
    unsigned int server_kex_length[CLIENT_LIMIT],
    unsigned char client_kex[CLIENT_LIMIT][SSH_KEX_PAYLOAD_MAX],
    unsigned int client_kex_length[CLIENT_LIMIT],
    unsigned char client_ident[CLIENT_LIMIT][ZX_SSH_IDENT_MAX_LINE],
    unsigned int client_ident_length[CLIENT_LIMIT],
    zx_hmac_drbg_ctx random[CLIENT_LIMIT]) {
    if (protocol[slot] == CLIENT_PROTOCOL_PROBE) {
        if (probe_length[slot] < sizeof(ssh_probe_prefix) &&
            ch == ssh_probe_prefix[probe_length[slot]]) {
            probe[slot][probe_length[slot]++] = ch;
            if (probe_length[slot] == sizeof(ssh_probe_prefix)) {
                protocol[slot] = CLIENT_PROTOCOL_SSH;
                for (unsigned int i = 0; i < sizeof(ssh_probe_prefix); ++i)
                    request[slot][request_length[slot]++] = probe[slot][i];
                (void)zx_hmac_drbg_init(&random[slot]);
                if (!queue_bytes(output[slot], &output_length[slot],
                                 server_identification,
                                 sizeof(server_identification) - 1))
                    close_after_send[slot] = 1;
            }
            return;
        }

        protocol[slot] = CLIENT_PROTOCOL_COMMAND;
        for (unsigned int i = 0; i < probe_length[slot]; ++i)
            handle_legacy_request_byte(slot, probe[slot][i], request,
                request_length, invalid, too_long, output, output_length,
                close_after_send);
        probe_length[slot] = 0;
    }

    if (protocol[slot] == CLIENT_PROTOCOL_SSH) {
        if (ssh_stage[slot] == SSH_STAGE_ENCRYPTED) {
            static unsigned char payload[SSH_FRAME_BUFFER_SIZE];
            unsigned long payload_length = 0;
            int complete_length;
            if (ssh_frame_length[slot] >= SSH_FRAME_BUFFER_SIZE) {
                close_after_send[slot] = 1;
                return;
            }
            ssh_frame[slot][ssh_frame_length[slot]++] = ch;
            if (cipher_c2s_type[slot] == SSH_CIPHER_CHACHAPOLY) {
                complete_length = zx_ssh_chachapoly_frame_size(
                    &chacha_c2s[slot], sequence_in[slot],
                    ssh_frame[slot], ssh_frame_length[slot]);
            } else if (cipher_is_gcm(cipher_c2s_type[slot])) {
                complete_length = zx_ssh_aesgcm_frame_size(
                    &aesgcm_c2s[slot], ssh_frame[slot],
                    ssh_frame_length[slot]);
            } else {
                complete_length = zx_ssh_packet_aes_ctr_frame_size(
                    &cipher_c2s[slot], packet_mac_type(mac_c2s_type[slot]),
                    ssh_frame[slot], ssh_frame_length[slot]);
            }
                if (complete_length < 0 ||
                    (complete_length > 0 &&
                     (unsigned int)complete_length > SSH_FRAME_BUFFER_SIZE)) {
                    write_text("SSH ENCRYPTED PACKET LENGTH INVALID");
                    close_after_send[slot] = 1;
                    return;
                }
            if (complete_length == 0 ||
                ssh_frame_length[slot] < (unsigned int)complete_length)
                return;
            if (ssh_frame_length[slot] != (unsigned int)complete_length) {
                close_after_send[slot] = 1;
                return;
            }
            int decoded;
            if (cipher_c2s_type[slot] == SSH_CIPHER_CHACHAPOLY) {
                decoded = zx_ssh_chachapoly_decode(sequence_in[slot],
                    &chacha_c2s[slot], ssh_frame[slot],
                    ssh_frame_length[slot], payload, sizeof(payload),
                    &payload_length);
            } else if (cipher_is_gcm(cipher_c2s_type[slot])) {
                decoded = zx_ssh_aesgcm_decode(&aesgcm_c2s[slot],
                    ssh_frame[slot], ssh_frame_length[slot], payload,
                    sizeof(payload), &payload_length);
            } else {
                decoded = zx_ssh_packet_decode_aes_ctr(sequence_in[slot],
                    &cipher_c2s[slot], packet_mac_type(mac_c2s_type[slot]),
                    mac_c2s[slot], ssh_frame[slot],
                    ssh_frame_length[slot], payload, sizeof(payload),
                    &payload_length);
            }
            ssh_frame_length[slot] = 0;
            if (decoded < 0 || (unsigned int)decoded !=
                               (unsigned int)complete_length) {
                write_text("SSH ENCRYPTED PACKET MAC/DECODE FAILED");
                close_after_send[slot] = 1;
                return;
            }
            ++sequence_in[slot];
            handle_encrypted_payload(slot, payload, (unsigned int)payload_length,
                output, output_length, close_after_send, random, server_kex,
                server_kex_length, client_kex, client_kex_length, client_ident,
                client_ident_length);
            return;
        }
        if (ssh_stage[slot] != SSH_STAGE_IDENTIFICATION) {
            unsigned long payload_length = 0;
            static unsigned char payload[SSH_FRAME_BUFFER_SIZE];
            if (ssh_frame_length[slot] >= SSH_FRAME_BUFFER_SIZE) {
                close_after_send[slot] = 1;
                return;
            }
            ssh_frame[slot][ssh_frame_length[slot]++] = ch;
            if (ssh_frame_length[slot] >= 4) {
                unsigned long packet_length =
                    ((unsigned long)ssh_frame[slot][0] << 24) |
                    ((unsigned long)ssh_frame[slot][1] << 16) |
                    ((unsigned long)ssh_frame[slot][2] << 8) |
                    (unsigned long)ssh_frame[slot][3];
                unsigned long complete_length = packet_length + 4;
                if (packet_length < 5 || complete_length > SSH_FRAME_BUFFER_SIZE) {
                    close_after_send[slot] = 1;
                    return;
                }
                if (ssh_frame_length[slot] == complete_length) {
                    int decoded = zx_ssh_packet_decode_clear(
                        8, ssh_frame[slot], ssh_frame_length[slot], payload,
                        sizeof(payload), &payload_length);
                    ssh_frame_length[slot] = 0;
                    if (decoded < 0 || (unsigned long)decoded != complete_length) {
                        close_after_send[slot] = 1;
                        return;
                    }
                    ++sequence_in[slot];
                    if (ssh_stage[slot] == SSH_STAGE_KEXINIT &&
                        payload[0] == ZX_SSH_MSG_KEXINIT &&
                        payload_length <= SSH_KEX_PAYLOAD_MAX) {
                        zx_ssh_kexinit client, server;
                        zx_ssh_kex_selection selection;
                        for (unsigned long i = 0; i < payload_length; ++i)
                            client_kex[slot][i] = payload[i];
                        client_kex_length[slot] = (unsigned int)payload_length;
                        if (zx_ssh_kexinit_decode(payload, payload_length,
                                                  &client) < 0 ||
                            zx_ssh_kexinit_decode(server_kex[slot],
                                server_kex_length[slot], &server) < 0 ||
                            zx_ssh_kexinit_negotiate(&client, &server, 1,
                                                     &selection) != 0) {
                            (void)queue_ssh_disconnect(output[slot],
                                &output_length[slot], close_after_send, slot,
                                random, 3, "No matching SSH algorithms");
                        } else {
                            strict_kex[slot] = name_list_contains(
                                &client.lists[0],
                                "kex-strict-c-v00@openssh.com");
                            pending_cipher_c2s_type[slot] =
                                negotiated_cipher(&selection.algorithms[2]);
                            pending_cipher_s2c_type[slot] =
                                negotiated_cipher(&selection.algorithms[3]);
                            pending_mac_c2s_type[slot] = cipher_uses_aead(
                                pending_cipher_c2s_type[slot]) ? SSH_MAC_NONE :
                                negotiated_mac(&selection.algorithms[4]);
                            pending_mac_s2c_type[slot] = cipher_uses_aead(
                                pending_cipher_s2c_type[slot]) ? SSH_MAC_NONE :
                                negotiated_mac(&selection.algorithms[5]);
                            if (!pending_cipher_c2s_type[slot] ||
                                !pending_cipher_s2c_type[slot] ||
                                (!cipher_uses_aead(pending_cipher_c2s_type[slot]) &&
                                 !pending_mac_c2s_type[slot]) ||
                                (!cipher_uses_aead(pending_cipher_s2c_type[slot]) &&
                                 !pending_mac_s2c_type[slot])) {
                                (void)queue_ssh_disconnect(output[slot],
                                    &output_length[slot], close_after_send, slot,
                                    random, 3, "No supported SSH cipher");
                                return;
                            }
                            ssh_stage[slot] = SSH_STAGE_KEY_EXCHANGE;
                            write_text("SSH KEXINIT ALGORITHMS AGREED");
                        }
                    } else if (ssh_stage[slot] == SSH_STAGE_KEY_EXCHANGE &&
                               payload[0] == 30 && payload_length == 37 &&
                               payload[1] == 0 && payload[2] == 0 &&
                               payload[3] == 0 && payload[4] == 32) {
                        unsigned char private_key[32];
                        unsigned char server_public[32];
                        unsigned char shared_secret[32];
                        int exchange_ok =
                            zx_ssh_curve25519_keypair(&random[slot],
                                private_key, server_public) == 0 &&
                            zx_ssh_curve25519_shared(shared_secret, private_key,
                                                     payload + 5) == 0;
                        if (exchange_ok)
                            exchange_ok = build_kex_reply(slot, output,
                                output_length, server_kex,
                                server_kex_length, client_kex,
                                client_kex_length, client_ident,
                                client_ident_length, payload + 5,
                                server_public, shared_secret, random, 0);
                        volatile unsigned char *secret = private_key;
                        for (unsigned int i = 0; i < 32; ++i) secret[i] = 0;
                        secret = shared_secret;
                        for (unsigned int i = 0; i < 32; ++i) secret[i] = 0;
                        for (unsigned int i = 0; i < 32; ++i) server_public[i] = 0;
                        if (exchange_ok) {
                            ssh_stage[slot] = SSH_STAGE_WAIT_NEWKEYS;
                            write_text("SSH ECDH REPLY SIGNED; NEWKEYS SENT");
                        } else {
                            (void)queue_ssh_disconnect(output[slot],
                                &output_length[slot], close_after_send, slot,
                                random, 3,
                                "Invalid Curve25519 exchange value");
                        }
                    } else if (ssh_stage[slot] == SSH_STAGE_WAIT_NEWKEYS &&
                               payload[0] == 21 && payload_length == 1) {
                        ssh_stage[slot] = SSH_STAGE_ENCRYPTED;
                        encrypted_transport[slot] = 1;
                        if (strict_kex[slot]) sequence_in[slot] = 0;
                        rekey_started_tick[slot] = zx_ticks();
                        write_text("SSH TRANSPORT ENCRYPTION ACTIVE");
                    } else {
                        (void)queue_ssh_disconnect(output[slot],
                            &output_length[slot], close_after_send, slot,
                            random, 3,
                            "Host-key signing is not implemented yet");
                    }
                } else if (ssh_frame_length[slot] > complete_length) {
                    close_after_send[slot] = 1;
                }
            }
            return;
        }
        if (ch == '\r') return;
        if (ch == '\n') {
            unsigned int received_ident_length = request_length[slot];
            handle_ssh_identification(slot, request, request_length, output,
                output_length, close_after_send, ssh_stage, server_kex,
                server_kex_length, random);
            if (ssh_stage[slot] == SSH_STAGE_KEXINIT &&
                received_ident_length <= ZX_SSH_IDENT_MAX_LINE) {
                for (unsigned int i = 0; i < received_ident_length; ++i)
                    client_ident[slot][i] = request[slot][i];
                client_ident_length[slot] = received_ident_length;
            }
        } else if (ch < 32 || ch > 126 ||
                   request_length[slot] >= REQUEST_LINE_MAX) {
            write_text("SSH IDENTIFICATION LINE INVALID");
            close_after_send[slot] = 1;
        } else {
            request[slot][request_length[slot]++] = ch;
        }
        return;
    }

    handle_legacy_request_byte(slot, ch, request, request_length, invalid,
                               too_long, output, output_length,
                               close_after_send);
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
                         unsigned char too_long[CLIENT_LIMIT],
                         unsigned char protocol[CLIENT_LIMIT],
                         unsigned int probe_length[CLIENT_LIMIT],
                         unsigned char ssh_stage[CLIENT_LIMIT],
                         unsigned int ssh_frame_length[CLIENT_LIMIT],
                         unsigned int server_kex_length[CLIENT_LIMIT],
                         unsigned int client_kex_length[CLIENT_LIMIT],
                         unsigned int client_ident_length[CLIENT_LIMIT],
                         zx_hmac_drbg_ctx random[CLIENT_LIMIT],
                         unsigned char requests[CLIENT_LIMIT][REQUEST_LINE_MAX],
                         unsigned char responses[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE],
                         unsigned char probe[CLIENT_LIMIT][4],
                         unsigned char ssh_frames[CLIENT_LIMIT][SSH_FRAME_BUFFER_SIZE],
                         unsigned char server_kex[CLIENT_LIMIT][1024],
                         unsigned char client_kex[CLIENT_LIMIT][SSH_KEX_PAYLOAD_MAX],
                         unsigned char client_ident[CLIENT_LIMIT][ZX_SSH_IDENT_MAX_LINE]) {
    for (unsigned int ci = 0; ci < CHANNEL_LIMIT; ++ci)
        if (channel_owner[ci] == slot + 1) release_channel(ci);
    for (unsigned int fi = 0; fi < SSH_REMOTE_FORWARD_LIMIT; ++fi) {
        ssh_remote_forward *forward = &remote_forwards[fi];
        if (forward->active && forward->slot == slot) {
            (void)zx_tcp_unlisten(forward->port);
            forward->active = 0;
            forward->port = 0;
        }
    }
    (void)zx_tcp_close_connection(handles[slot]);
    handles[slot] = 0;
    output_length[slot] = 0;
    output_offset[slot] = 0;
    request_length[slot] = 0;
    close_after_send[slot] = 0;
    invalid[slot] = 0;
    too_long[slot] = 0;
    protocol[slot] = CLIENT_PROTOCOL_PROBE;
    probe_length[slot] = 0;
    ssh_stage[slot] = SSH_STAGE_IDENTIFICATION;
    ssh_frame_length[slot] = 0;
    server_kex_length[slot] = 0;
    client_kex_length[slot] = 0;
    client_ident_length[slot] = 0;
    sequence_in[slot] = sequence_out[slot] = 0;
    encrypted_transport[slot] = 0;
    rekey_state[slot] = 0;
    strict_kex[slot] = 0;
    cipher_c2s_type[slot] = cipher_s2c_type[slot] = 0;
    pending_cipher_c2s_type[slot] = pending_cipher_s2c_type[slot] = 0;
    mac_c2s_type[slot] = mac_s2c_type[slot] = 0;
    pending_mac_c2s_type[slot] = pending_mac_s2c_type[slot] = 0;
    for (unsigned int i = 0; i < 64; ++i) {
        mac_c2s[slot][i] = mac_s2c[slot][i] = 0;
        rekey_mac_c2s[slot][i] = rekey_mac_s2c[slot][i] = 0;
    }
    secure_wipe(session_id[slot], sizeof(session_id[slot]));
    secure_wipe(requests[slot], sizeof(requests[slot]));
    secure_wipe(responses[slot], sizeof(responses[slot]));
    secure_wipe(probe[slot], sizeof(probe[slot]));
    secure_wipe(ssh_frames[slot], sizeof(ssh_frames[slot]));
    secure_wipe(server_kex[slot], sizeof(server_kex[slot]));
    secure_wipe(client_kex[slot], sizeof(client_kex[slot]));
    secure_wipe(client_ident[slot], sizeof(client_ident[slot]));
    rekey_started_tick[slot] = 0;
    authenticated[slot] = 0;
    keyboard_interactive_pending[slot] = 0;
    auth_failures[slot] = 0;
    active_channel[slot] = 0;
    zx_aes128_ctr_clear(&cipher_c2s[slot]);
    zx_aes128_ctr_clear(&cipher_s2c[slot]);
    zx_aes128_ctr_clear(&rekey_cipher_c2s[slot]);
    zx_aes128_ctr_clear(&rekey_cipher_s2c[slot]);
    zx_ssh_chachapoly_clear(&chacha_c2s[slot]);
    zx_ssh_chachapoly_clear(&chacha_s2c[slot]);
    zx_ssh_chachapoly_clear(&rekey_chacha_c2s[slot]);
    zx_ssh_chachapoly_clear(&rekey_chacha_s2c[slot]);
    zx_ssh_aesgcm_clear(&aesgcm_c2s[slot]);
    zx_ssh_aesgcm_clear(&aesgcm_s2c[slot]);
    zx_ssh_aesgcm_clear(&rekey_aesgcm_c2s[slot]);
    zx_ssh_aesgcm_clear(&rekey_aesgcm_s2c[slot]);
    zx_hmac_drbg_clear(&random[slot]);
    write_text("CLIENT DISCONNECTED");
}

void zx_main(void) {
    static unsigned char receive_buffer[ZX_SYS_NET_BUFFER_MAX];
    static unsigned char requests[CLIENT_LIMIT][REQUEST_LINE_MAX];
    static unsigned char responses[CLIENT_LIMIT][RESPONSE_BUFFER_SIZE];
    unsigned int handles[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned int request_length[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned int response_length[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned int response_offset[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned char close_after_send[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned char invalid[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned char too_long[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned char protocol[CLIENT_LIMIT] = {0, 0, 0, 0};
    static unsigned char probe[CLIENT_LIMIT][4];
    unsigned int probe_length[CLIENT_LIMIT] = {0, 0, 0, 0};
    unsigned char ssh_stage[CLIENT_LIMIT] = {0, 0, 0, 0};
    static unsigned char ssh_frames[CLIENT_LIMIT][SSH_FRAME_BUFFER_SIZE];
    unsigned int ssh_frame_length[CLIENT_LIMIT] = {0, 0, 0, 0};
    static unsigned char server_kex[CLIENT_LIMIT][1024];
    unsigned int server_kex_length[CLIENT_LIMIT] = {0, 0, 0, 0};
    static unsigned char client_kex[CLIENT_LIMIT][SSH_KEX_PAYLOAD_MAX];
    unsigned int client_kex_length[CLIENT_LIMIT] = {0, 0, 0, 0};
    static unsigned char client_ident[CLIENT_LIMIT][ZX_SSH_IDENT_MAX_LINE];
    unsigned int client_ident_length[CLIENT_LIMIT] = {0, 0, 0, 0};
    zx_hmac_drbg_ctx random[CLIENT_LIMIT];

    for (unsigned int i = 0; i < CLIENT_LIMIT; ++i)
        random[i].ready = 0;

    if (zx_sshd_hostkey(host_seed) != 0 || zx_sshd_password(auth_password) != 0) {
        write_text("SSHD HOST CREDENTIALS UNAVAILABLE");
        return;
    }
    {
        int key_bytes = zx_read_file("/ETC/SSH/AUTHKEYS",
            (char *)auth_public_keys, sizeof(auth_public_keys));
        if (key_bytes > 0 && (unsigned int)key_bytes <= sizeof(auth_public_keys) &&
            key_bytes % 32 == 0) {
            auth_public_key_count = (unsigned int)key_bytes / 32;
        } else if (key_bytes < 0 &&
                   zx_sshd_authorized_key(auth_public_keys[0]) == 0) {
            /* Older images have a kernel-protected single-key file. */
            auth_public_key_count = 1;
        } else {
            auth_public_key_count = 0;
        }
    }
    if (auth_public_key_count) write_text("SSH ED25519 PUBLIC KEY AUTH ENABLED");

    write_text("ZX FUSION SSH SERVICE - PORT 2322");
    write_text(auth_public_key_count ?
        "SSH2: X25519, ED25519, AES-CTR, PUBLICKEY, PASSWORD, SHELL" :
        "SSH2: X25519, ED25519, AES-CTR, PASSWORD, SHELL");
    write_text("DIAGNOSTIC COMMANDS: HELP PING STATUS ECHO QUIT");
    write_text("MANAGE SERVICE WITH THE LOCAL SSHD COMMAND");

    if (zx_tcp_listen(2322) != 0) {
        write_text("TCP LISTEN FAILED");
        return;
    }
    write_text("WAITING FOR UP TO FOUR TCP CLIENTS...");

    for (;;) {
        (void)zx_net_poll();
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
                protocol[slot] = CLIENT_PROTOCOL_PROBE;
                probe_length[slot] = 0;
                request_length[slot] = 0;
                ssh_stage[slot] = SSH_STAGE_IDENTIFICATION;
                ssh_frame_length[slot] = 0;
                server_kex_length[slot] = 0;
                client_kex_length[slot] = 0;
                client_ident_length[slot] = 0;
                sequence_in[slot] = sequence_out[slot] = 0;
                encrypted_transport[slot] = 0;
                rekey_state[slot] = 0;
                rekey_started_tick[slot] = 0;
                authenticated[slot] = 0;
                keyboard_interactive_pending[slot] = 0;
                auth_failures[slot] = 0;
                active_channel[slot] = 0;
                response_length[slot] = 0;
                response_offset[slot] = 0;
                close_after_send[slot] = 0;
                invalid[slot] = 0;
                too_long[slot] = 0;
                random[slot].ready = 0;
                write_text(slot == 0 ? "CLIENT 1 CONNECTED" :
                           slot == 1 ? "CLIENT 2 CONNECTED" :
                           slot == 2 ? "CLIENT 3 CONNECTED" : "CLIENT 4 CONNECTED");
            }
        }

        for (unsigned int slot = 0; slot < CLIENT_LIMIT; ++slot) {
            if (!handles[slot]) continue;

            if (protocol[slot] == CLIENT_PROTOCOL_SSH && authenticated[slot] &&
                ssh_stage[slot] == SSH_STAGE_ENCRYPTED &&
                response_length[slot] < RESPONSE_BUFFER_SIZE - 256u)
                accept_remote_forwarded_connections(slot, responses,
                    response_length, random);

            for (unsigned int ci = 0; ci < CHANNEL_LIMIT; ++ci) {
                if (channel_owner[ci] != slot + 1 || !channel_open[ci]) continue;
                active_channel[slot] = ci;
                service_direct_tcp(slot, responses, response_length, random,
                                   close_after_send);
            }
            if (response_length[slot] < RESPONSE_BUFFER_SIZE - 512u) {
                service_terminal(slot, responses, response_length, random);
                service_cat_streams(slot, responses, response_length, random);
                service_scp_streams(slot, responses, response_length, random);
            }

            if (response_offset[slot] < response_length[slot]) {
                unsigned int pending = response_length[slot] - response_offset[slot];
                if (pending > ZX_SYS_NET_BUFFER_MAX)
                    pending = ZX_SYS_NET_BUFFER_MAX;
                int sent = zx_tcp_send_connection(handles[slot],
                    responses[slot] + response_offset[slot],
                    pending);
                if (sent > 0) {
                    response_offset[slot] += (unsigned int)sent;
                }
                else if (sent < 0) {
                    response_offset[slot] = response_length[slot];
                    close_after_send[slot] = 1;
                }
            }

            if (response_offset[slot] >= response_length[slot]) {
                response_offset[slot] = 0;
                response_length[slot] = 0;
            } else if (response_offset[slot] > 0) {
                unsigned int remaining = response_length[slot] - response_offset[slot];
                for (unsigned int i = 0; i < remaining; ++i)
                    responses[slot][i] = responses[slot][response_offset[slot] + i];
                response_offset[slot] = 0;
                response_length[slot] = remaining;
            }

            /* A full TCP output buffer may have deferred encrypted channel
               packets. Retry the bounded channel queue after it drains. */
            for (unsigned int ci = 0; ci < CHANNEL_LIMIT; ++ci) {
                if (channel_owner[ci] != slot + 1 || !channel_open[ci]) continue;
                active_channel[slot] = ci;
                flush_channel_pending(slot, responses, response_length, random);
            }

            /* Keep command output ahead of EXIT_STATUS, EOF, and CLOSE. The
               reserve leaves room to enqueue the complete terminal sequence
               atomically with respect to the bounded encrypted TX queue. */
            for (unsigned int ci = 0; ci < CHANNEL_LIMIT; ++ci) {
                if (channel_owner[ci] != slot + 1 || !channel_open[ci]) continue;
                active_channel[slot] = ci;
                if (channel_finish_pending[ci] &&
                    channel_pending_offset[ci] == channel_pending_length[ci] &&
                    RESPONSE_BUFFER_SIZE - response_length[slot] >= 256u) {
                    if (send_channel_status(slot, channel_finish_status[ci],
                            responses, response_length, random) &&
                        send_channel_close(slot, responses, response_length, random))
                        channel_finish_pending[ci] = 0;
                }
            }

            /* Refresh keys on long-lived authenticated sessions. Wait until
               queued output drains so packet order remains unambiguous. */
            if (protocol[slot] == CLIENT_PROTOCOL_SSH &&
                ssh_stage[slot] == SSH_STAGE_ENCRYPTED &&
                encrypted_transport[slot] && authenticated[slot] &&
                rekey_state[slot] == 0 && rekey_started_tick[slot] != 0 &&
                response_length[slot] == 0 &&
                zx_ticks() - rekey_started_tick[slot] >=
                    SSH_REKEY_INTERVAL_TICKS) {
                if (!queue_server_rekey(slot, responses, response_length,
                        server_kex, server_kex_length, random))
                    close_after_send[slot] = 1;
            }

            if (response_offset[slot] >= response_length[slot] &&
                close_after_send[slot]) {
                clear_client(slot, handles, response_length, response_offset,
                             request_length, close_after_send, invalid, too_long,
                             protocol, probe_length, ssh_stage,
                             ssh_frame_length, server_kex_length,
                             client_kex_length, client_ident_length, random,
                             requests, responses, probe, ssh_frames,
                             server_kex, client_kex, client_ident);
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
                    handle_client_byte(slot, ch, protocol, probe,
                        probe_length, requests, request_length, invalid,
                        too_long, responses, response_length, close_after_send,
                        ssh_stage, ssh_frames, ssh_frame_length, server_kex,
                        server_kex_length, client_kex, client_kex_length,
                        client_ident, client_ident_length, random);
                    if (close_after_send[slot]) break;
                }
                secure_wipe(receive_buffer, (unsigned int)received);
            }
        }
        (void)zx_sleep(1);
    }
}
