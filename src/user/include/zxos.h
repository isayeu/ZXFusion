#ifndef ZXOS_H
#define ZXOS_H

#include <stdint.h>

#include "../../abi/syscall.h"

#define ZX_PATH_MAX 256u

#define ZX_CONSOLE_PRINT_OVER 0x0100u
#define ZX_CONSOLE_PRINT_FLASH 0x0200u

typedef unsigned long zx_size_t;

typedef struct {
    char name[16];
    unsigned int is_directory;
    unsigned int size;
} zx_dir_entry;

typedef struct {
    unsigned int free_bytes;
    unsigned int total_bytes;
} zx_disk_space;

/* Write one bounded text record to the ZX OS console. Returns 0 or -1. */
int zx_write(const char *text, zx_size_t length);

/* End the current application and return to the shell. */
__attribute__((noreturn)) void zx_exit(void);
__attribute__((noreturn)) void zx_exit_status(int status);

/* Cooperative scheduling and process creation. sleep uses 100 Hz PIT ticks. */
void zx_yield(void);
int zx_sleep(unsigned long ticks);
int zx_spawn(const char *path);
/* Spawn with an extra double-NUL-terminated argv/env vector. Pass 0 for an
 * empty vector; a null environment inherits the caller's environment. */
int zx_spawn_args(const char *path, const char *arguments,
                  const char *environment);
/* Consume a pending USHELL foreground-chain request. Returns one of the
 * ZX_CHAIN_* values, writing BASIC/ZX48/PLAYWAV's file path to PATH when the
 * request carries one. Returns 0 when no chain is pending, or -1 for a caller
 * that is not the active USHELL. */
int zx_take_chain_target(char *path, zx_size_t capacity);
/* Wait for a child (pid 0 means any child). Returns the child PID and fills
 * the status structure; blocks by polling until the child exits. */
int zx_wait(int pid, zx_process_status *status);
/* Terminate a direct child process. Returns 0 on success. */
int zx_kill(int pid);
/* Set or query a process priority (0..ZX_PRIORITY_MAX; higher runs first).
 * pid 0 selects the caller; a positive pid may name the caller or a direct
 * child. */
int zx_set_priority(int pid, int priority);
int zx_get_priority(int pid);
/* Page-granular anonymous heap in the reserved 11-12 MiB user region. */
void *zx_alloc(zx_size_t size);
int zx_free(void *pointer, zx_size_t size);
/* Process-owned message channels; handles are inherited by children. */
int zx_channel_create(void);
int zx_channel_send(int handle, const void *message, zx_size_t length);
int zx_channel_receive(int handle, void *message, zx_size_t capacity);
int zx_channel_close(int handle);
/* 0 polls, positive values block for that many ticks, FOREVER blocks until data. */
int zx_channel_wait(int handle, zx_size_t timeout_ticks);
/* Bits 0..7 map to local handles 1..8; returns the ready subset. */
int zx_channel_select(unsigned int handle_mask);
/* Block until any selected handle is ready; returns its bitmask, 0 on timeout. */
int zx_channel_wait_any(unsigned int handle_mask, zx_size_t timeout_ticks);
/* One-way byte stream: returns read/write handles in handles[0..1]. */
int zx_pipe_create(int handles[2]);
int zx_pipe_read(int handle, void *buffer, zx_size_t capacity);
int zx_pipe_write(int handle, const void *buffer, zx_size_t length);
int zx_pipe_close(int handle);
/* Readiness wait for a read or write endpoint; returns 1, 0 timeout or -1. */
int zx_pipe_wait(int handle, zx_size_t timeout_ticks);
/* Shared mappings in the 10.75-11 MiB window; create returns a handle. */
int zx_shm_create(zx_size_t size);
void *zx_shm_map(int handle);
int zx_shm_unmap(int handle);
int zx_shm_close(int handle);
/* Per-process capability mask and least-privilege delegation. */
unsigned int zx_capabilities(void);
int zx_drop_capability(unsigned int mask);
int zx_set_child_capabilities(unsigned int mask);
/* Reduce the rights on one local channel/pipe/shared-memory handle. */
int zx_handle_restrict(unsigned int type, int handle, unsigned int rights);
/* Send/receive a message with one attached capability handle. */
int zx_channel_send_handle(int channel, const void *message, zx_size_t length,
                           const zx_handle_info *info);
int zx_channel_receive_handle(int channel, void *message, zx_size_t capacity,
                              zx_handle_info *info);
/* Drain up to capacity kernel audit entries; requires ZX_CAP_AUDIT. */
int zx_audit_read(zx_audit_entry *entries, unsigned int capacity);
/* Process-owned text terminal: create a PTY, attach a child and exchange bytes. */
int zx_pty_create(void);
int zx_spawn_pty(const char *path, unsigned int terminal);
int zx_spawn_pty_args(const char *path, unsigned int terminal,
                      const char *arguments, const char *environment);
int zx_pty_write(unsigned int terminal, const unsigned char *data,
                 unsigned int length);
int zx_pty_read(unsigned int terminal, unsigned char *data,
                unsigned int capacity);
int zx_pty_close(unsigned int terminal);
int zx_pty_key(unsigned int terminal, int key);
int zx_get_pid(void);
/* Return the double-NUL-terminated argv (including argv[0]) or environment
 * vector for this process. Returns the byte count, or -1 on a short buffer. */
int zx_get_argv(char *buffer, zx_size_t capacity);
/* Copy one argv entry (including argv[0]); returns its length, 0 when absent,
 * or -1 for an invalid/short buffer. */
int zx_get_argv_string(unsigned int index, char *buffer, zx_size_t capacity);
int zx_get_env(char *buffer, zx_size_t capacity);

/* Process up to four queued network frames; call from cooperative app loops. */
int zx_net_poll(void);
/* Legacy single-connection calls. New servers should use the handle API. */
int zx_tcp_listen(unsigned short port);
/* Allocate an available unprivileged TCP port; returns its number or -1. */
int zx_tcp_listen_dynamic(void);
/* Stop listening on a port previously registered by this process. */
int zx_tcp_unlisten(unsigned short port);
/* Connect to an IPv4 peer and return a handle, or -1 on failure. */
int zx_tcp_connect(const unsigned char address[4], unsigned short port);
/* Resolve a DNS hostname to IPv4; names are length-delimited, max 253 bytes. */
int zx_dns_resolve(const unsigned char *hostname, unsigned int hostname_length,
                   unsigned char address[4]);
/* Send an ICMP echo request; return round-trip time in PIT ticks, or -1. */
int zx_ping(const unsigned char address[4]);
/* Read the active IPv4/mask/gateway/DNS configuration and DHCP source. */
int zx_net_get_config(zx_net_config *config);
int zx_tcp_accept(void); /* 1 when accepted, 0 while pending, -1 on error */
/* Returns 0 when empty, -2 at peer EOF, or a positive byte count. */
int zx_tcp_receive(unsigned char *buffer, unsigned int capacity);
/* Sends one segment: 1..512 bytes, 0 while a prior segment is unacknowledged. */
int zx_tcp_send(const unsigned char *buffer, unsigned int length);
int zx_tcp_close(void);
/* Handle-based TCP API: up to four simultaneous clients per listener. */
int zx_tcp_accept_connection(void); /* handle >0, 0 pending, -1 error */
int zx_tcp_accept_connection_on(unsigned short port); /* accept from one listener */
int zx_tcp_receive_connection(unsigned int handle, unsigned char *buffer,
                              unsigned int capacity);
int zx_tcp_send_connection(unsigned int handle, const unsigned char *buffer,
                           unsigned int length);
int zx_tcp_close_connection(unsigned int handle);
/* Fill up to ZX_SYS_RANDOM_MAX bytes from the CPU random-number source.
   Returns 0 on success and -1 when unavailable or invalid; never falls back. */
int zx_random(unsigned char *buffer, unsigned int length);
/* Kernel-managed persistent Ed25519 seed; only SSHD.ELF may call this. */
int zx_sshd_hostkey(unsigned char seed[32]);
/* Kernel-managed SSH password; only SSHD.ELF may call this. */
int zx_sshd_password(unsigned char password[32]);
/* Optional account key; returns nonzero when public-key auth is disabled. */
int zx_sshd_authorized_key(unsigned char public_key[32]);

/* Return ASCII, editing keys, an arrow/Esc key constant, or 0 when empty. */
int zx_get_key(void);
/* Return the currently held printable key, or 0 when no key is held. */
int zx_inkey(void);
/* Return nonzero when Ctrl+C was pressed since the last check. */
int zx_check_break(void);

/* Return the 100 Hz PIT tick counter. */
unsigned long zx_ticks(void);

/* Write one character or line-editor control key to the app console. */
int zx_put_char(int character);

/* Read a whole VFS file; the legacy write below replaces an equal-sized file. */
int zx_read_file(const char *path, char *buffer, zx_size_t capacity);
int zx_write_file(const char *path, const char *buffer, zx_size_t length);
/* Atomically create or replace up to ZX_SYS_READ_LARGE_MAX bytes in /HOME.
 * System applications have narrowly scoped additional paths (ZX48.LOG). */
int zx_replace_file(const char *path, const char *buffer, zx_size_t length);
int zx_set_file_metadata(const char *path, unsigned int flags,
                         unsigned int mode, const unsigned int times[2]);
int zx_getcwd(char *buffer, zx_size_t capacity);
/* Change the active console's current directory; children inherit it. */
int zx_chdir(const char *path);
/* Return free and total allocatable FAT16 data space for a volume path. */
int zx_get_disk_space(const char *path, zx_disk_space *space);
/* Ask the system to launch BASIC with this source as argv[1] after exit. */
int zx_basic_open(const char *path);
/* Launch ZX48 with this file as argv[1] after exit. */
int zx_spectrum_open(const char *path);
/* Ask the system to launch PLAYWAV with this audio file as argv[1] after exit. */
int zx_playwav_open(const char *path);
/* Preserve file-manager navigation across an opened BASIC or Spectrum file. */
int zx_file_manager_save(const void *state, zx_size_t length);
int zx_file_manager_restore(void *state, zx_size_t capacity);
int zx_copy_file(const char *source, const char *destination);
int zx_move_file(const char *source, const char *destination);
int zx_copy_file_overwrite(const char *source, const char *destination);
int zx_move_file_overwrite(const char *source, const char *destination);
int zx_rename_path(const char *source, const char *destination);
int zx_make_directory(const char *path);
int zx_delete_path(const char *path);
/* List directory entries in sorted order; names use the 8.3 display form. */
int zx_list_directory(const char *path, zx_dir_entry *entries, unsigned int capacity);

/* Clear the app console for a full-screen text interface. */
int zx_console_clear(void);
int zx_console_scroll(void);
/* Number of complete text rows available to a full-screen console app. */
int zx_console_rows(void);
/* Draw one styled text span (up to 100 chars) in 12x18 pixel console cells. */
int zx_console_draw_at(unsigned int column, unsigned int row, const char *text,
                       zx_size_t length, unsigned int attribute);

/* ZX bitmap graphics: 256x192 pixels, 32x24 8x8 color attributes. */
int zx_gfx_mode(int enabled);
int zx_gfx_clear(void);
int zx_gfx_scroll(void);
int zx_gfx_plot(int x, int y);
int zx_gfx_point(int x, int y);
/* Read a byte from the virtual Spectrum bitmap/attribute/UDG memory regions. */
int zx_gfx_read_byte(unsigned int address);
int zx_gfx_write_attribute(unsigned int address, unsigned int value);
int zx_gfx_write_byte(unsigned int address, unsigned int value);
/* Copy a 6912-byte ZX bitmap+attribute image and repaint changed cells. */
int zx_gfx_load_screen(const unsigned char screen[6912]);
/* Decode Spectrum keyboard and Kempston ports in the shared user-space module. */
int zx_spectrum_in(unsigned int port);
/* Cached input for emulators: refresh from one host snapshot, then decode
 * any number of guest IN instructions without entering the kernel. */
typedef struct {
    unsigned char columns[8];
    unsigned char controls;
} zx_spectrum_input;
enum {
    ZX_INPUT_CURSOR = 0,
    ZX_INPUT_ROM_CURSOR,
    ZX_INPUT_SINCLAIR_67890,
    ZX_INPUT_SINCLAIR_12345,
    ZX_INPUT_QAOP,
    ZX_INPUT_KEMPSTON,
    ZX_INPUT_MODE_COUNT
};
void zx_spectrum_input_update(zx_spectrum_input *input,
    const unsigned char state[ZX_KEYBOARD_STATE_BYTES], int mode);
int zx_spectrum_input_read(const zx_spectrum_input *input, unsigned int port);
/* Snapshot the held PC set-1 scan codes as a 256-bit map. */
int zx_keyboard_state(unsigned char state[ZX_KEYBOARD_STATE_BYTES]);
/* Held keys plus new presses drained during this poll, including short taps.
 * Returns 1 and consumes pending Ctrl+C, 0 otherwise, or -1 on failure. */
int zx_keyboard_poll(unsigned char state[ZX_KEYBOARD_STATE_BYTES]);
/* Process-owned file descriptors. Transfers are bounded by ZX_FILE_IO_MAX;
 * seek is restricted to [0, file size], writes and resize can extend at EOF. */
int zx_file_open(const char *path, unsigned int flags);
int zx_file_read(int fd, void *buffer, unsigned int length);
int zx_file_write(int fd, const void *buffer, unsigned int length);
long long zx_file_seek(int fd, long long offset, unsigned int whence);
int zx_file_resize(int fd, zx_size_t size);
int zx_file_close(int fd);
/* Current local game controls: ZX_GAME_RIGHT/LEFT/DOWN/UP/FIRE. */
int zx_game_controls(void);
int zx_gfx_colors(int ink, int paper);
int zx_gfx_border(int color);
/* Paint one border colour per Spectrum scanline. lines holds total_lines
 * entries starting at scanline 0; right holds the right-border colour of the
 * 192 visible lines starting at first_line. */
int zx_gfx_border_raster(const unsigned char *lines, const unsigned char *right,
                         unsigned int first_line, unsigned int total_lines);
/* Sub-scanline border detail: left_detail/right_detail hold 24 samples per
 * visible line. layout = first_line | (total_lines << 8) | (samples << 17);
 * total_lines occupies 9 bits. */
int zx_gfx_border_raster_detail(const unsigned char *lines,
                                const unsigned char *right,
                                const unsigned char *detail,
                                unsigned int layout);
int zx_gfx_border_raster_full(const zx_border_full_frame *frame);
/* 0 restores the automatic bitmap scale; nonzero requests a fixed scale. */
int zx_gfx_scale(unsigned int scale);
/* Draw ASCII or UDG text at 32x24 Spectrum character coordinates. flags bit 0 is OVER and bit 1 is FLASH. */
int zx_gfx_text_at(unsigned int column, unsigned int row, const char *text,
                   zx_size_t length, unsigned int flags);
/* Set one Spectrum UDG glyph (A-U) from its eight bitmap rows. */
int zx_gfx_set_udg(unsigned int index, const unsigned char rows[8]);
/* Set BRIGHT and INVERSE for subsequent graphics text. */
int zx_gfx_style(int bright, int inverse);
int zx_beep(unsigned int frequency_hz, unsigned int ticks);
/* Blocking PC-speaker beep with a rounded-up microsecond duration. */
int zx_beep_us(unsigned int frequency_hz, unsigned int microseconds);
/* Set a continuous PC-speaker tone without blocking; 0 silences this process's tone. */
int zx_tone(unsigned int frequency_hz);
/* Queue signed mono PCM samples for the system audio backend; the kernel
 * duplicates each sample into an AC'97 stereo frame. Returns the
 * number of samples accepted, 0 when the bounded ring is full, or -1. */
int zx_pcm_write(const int16_t *samples, unsigned int count);
/* Return nonzero while queued PCM is still being played. */
int zx_pcm_pending(void);
/* Stop PCM and clear all queued audio. */
int zx_pcm_stop(void);
/* Show a crosshair overlay; use x=y=-1 to hide it. */
int zx_gfx_cursor(int x, int y, int color);

/* Read an edited line after echoing a prompt on the same display row. */
static inline int zx_readline_prompt(const char *prompt, char *buffer, zx_size_t capacity) {
    if (buffer == 0 || capacity == 0) return -1;
    if (prompt != 0) {
        for (zx_size_t i = 0; prompt[i] != '\0'; ++i)
            if (prompt[i] >= 32 && prompt[i] <= 126) zx_put_char(prompt[i]);
    }
    if (zx_put_char(ZX_INPUT_START) != 0) return -1;
    zx_size_t length = 0;
    zx_size_t cursor = 0;
    buffer[0] = '\0';
    for (;;) {
        int key = zx_get_key();
        if (key == 0) {
            __asm__ __volatile__("pause");
            continue;
        }
        if (key == 3) return -3; /* PTY Ctrl+C / interrupt. */
        if (key == 4) return -2; /* PTY Ctrl+D / end of input. */
        if (key == '\n') {
            zx_put_char('\n');
            buffer[length] = '\0';
            return (int)length;
        }
        if (key == '\b') {
            if (cursor != 0 && zx_put_char('\b') == 0) {
                for (zx_size_t i = cursor - 1; i < length; ++i)
                    buffer[i] = buffer[i + 1];
                --cursor;
                --length;
                buffer[length] = '\0';
            }
            continue;
        }
        if (key == ZX_KEY_LEFT) {
            if (cursor != 0 && zx_put_char(key) == 0) --cursor;
            continue;
        }
        if (key == ZX_KEY_RIGHT) {
            if (cursor < length && zx_put_char(key) == 0) ++cursor;
            continue;
        }
        if (key == ZX_KEY_HOME) {
            if (zx_put_char(key) == 0) cursor = 0;
            continue;
        }
        if (key == ZX_KEY_END) {
            if (zx_put_char(key) == 0) cursor = length;
            continue;
        }
        if (key == ZX_KEY_DELETE) {
            if (cursor < length && zx_put_char(key) == 0) {
                for (zx_size_t i = cursor; i < length; ++i)
                    buffer[i] = buffer[i + 1];
                --length;
                buffer[length] = '\0';
            }
            continue;
        }
        if (key < 32 || key > 126 || length + 1 >= capacity) continue;
        if (zx_put_char(key) != 0) continue;
        for (zx_size_t i = length; i > cursor; --i) buffer[i] = buffer[i - 1];
        buffer[cursor++] = (char)key;
        ++length;
        buffer[length] = '\0';
    }
}

/* Read an edited line without a prompt. Enter is not included in the buffer. */
static inline int zx_readline(char *buffer, zx_size_t capacity) {
    return zx_readline_prompt(0, buffer, capacity);
}

#endif
