#ifndef ZX_FUSION_SYSCALL_ABI_H
#define ZX_FUSION_SYSCALL_ABI_H

#define ZXOS_ABI_VERSION 2

#define ZX_SYS_WRITE 1
#define ZX_SYS_EXIT  2
#define ZX_SYS_GET_KEY 3
#define ZX_SYS_PUT_CHAR 4
#define ZX_SYS_READ_FILE 5
#define ZX_SYS_WRITE_FILE 6
#define ZX_SYS_GFX_MODE 7
#define ZX_SYS_GFX_CLEAR 8
#define ZX_SYS_GFX_PLOT 9
#define ZX_SYS_GFX_COLORS 10
#define ZX_SYS_GFX_CURSOR 11
#define ZX_SYS_GFX_POINT  12
#define ZX_SYS_TICKS      13
#define ZX_SYS_GFX_BORDER 14
#define ZX_SYS_LIST_DIR   15
#define ZX_SYS_CONSOLE_CLEAR 16
#define ZX_SYS_GET_CWD 17
#define ZX_SYS_BASIC_OPEN 18
#define ZX_SYS_COPY_FILE 20
#define ZX_SYS_MOVE_FILE 21
#define ZX_SYS_MAKE_DIRECTORY 22
#define ZX_SYS_CONSOLE_DRAW_AT 23
#define ZX_SYS_DELETE_PATH 24
#define ZX_SYS_GFX_TEXT_AT 25
#define ZX_SYS_BEEP 26
#define ZX_SYS_INKEY 27
#define ZX_SYS_CHECK_BREAK 28
#define ZX_SYS_GFX_SET_UDG 29
#define ZX_SYS_GFX_STYLE 30
#define ZX_SYS_FM_SAVE 31
#define ZX_SYS_FM_RESTORE 32
#define ZX_SYS_CONSOLE_SCROLL 33
#define ZX_SYS_GFX_SCROLL 34
#define ZX_SYS_CONSOLE_ROWS 35
#define ZX_SYS_RENAME_PATH 36

#define ZX_KEY_UP   0x100
#define ZX_KEY_DOWN 0x101
#define ZX_KEY_LEFT 0x102
#define ZX_KEY_RIGHT 0x103
#define ZX_KEY_ESCAPE 0x104
#define ZX_KEY_HOME 0x105
#define ZX_KEY_END 0x106
#define ZX_KEY_DELETE 0x107
#define ZX_KEY_F3 0x108
#define ZX_KEY_F4 0x109
#define ZX_KEY_F5 0x10a
#define ZX_KEY_F6 0x10b
#define ZX_KEY_F7 0x10c
#define ZX_KEY_F8 0x10d
#define ZX_KEY_BREAK 0x10e
#define ZX_KEY_F2 0x10f
#define ZX_KEY_F9 0x110
#define ZX_KEY_F10 0x114
#define ZX_KEY_SHIFT_UP 0x115
#define ZX_KEY_SHIFT_DOWN 0x116
#define ZX_KEY_SHIFT_LEFT 0x117
#define ZX_KEY_SHIFT_RIGHT 0x118
#define ZX_KEY_COPY 0x119
#define ZX_KEY_CUT 0x11a
#define ZX_KEY_PASTE 0x11b
#define ZX_KEY_PAGEUP 0x111
#define ZX_KEY_PAGEDOWN 0x112
#define ZX_KEY_INSERT 0x113
#define ZX_INPUT_START 0x200

#define ZX_SYS_WRITE_MAX 95
#define ZX_SYS_FILE_MAX 32768
#define ZX_SYS_READ_MAX 262144
#define ZX_SYS_READ_LARGE_MAX 2097152u
#define ZX_SYS_DIR_MAX 512
#define ZX_SYS_DISK_SPACE 37
#define ZX_SYS_YIELD 38
#define ZX_SYS_SLEEP 39
#define ZX_SYS_SPAWN 40
#define ZX_SYS_GET_PID 41
#define ZX_SYS_NET_POLL 42
#define ZX_SYS_NET_LISTEN 43
#define ZX_SYS_NET_ACCEPT 44
#define ZX_SYS_NET_RECEIVE 45
#define ZX_SYS_NET_SEND 46
#define ZX_SYS_NET_CLOSE 47
#define ZX_SYS_NET_ACCEPT_CONNECTION 48
#define ZX_SYS_NET_RECEIVE_CONNECTION 49
#define ZX_SYS_NET_SEND_CONNECTION 50
#define ZX_SYS_NET_CLOSE_CONNECTION 51
#define ZX_SYS_RANDOM 52
#define ZX_SYS_SSH_HOSTKEY 53
#define ZX_SYS_SSH_PASSWORD 54
#define ZX_SYS_SSH_AUTHORIZED_KEY 55
#define ZX_SYS_REPLACE_FILE 56
#define ZX_SYS_SET_FILE_METADATA 57
#define ZX_SYS_NET_CONNECT 58
#define ZX_SYS_NET_UNLISTEN 59
#define ZX_SYS_NET_ACCEPT_CONNECTION_ON 60
#define ZX_SYS_NET_LISTEN_DYNAMIC 61
#define ZX_SYS_DNS_RESOLVE 62
#define ZX_SYS_NET_PING 63
#define ZX_SYS_PTY_CREATE 64
#define ZX_SYS_SPAWN_PTY 65
#define ZX_SYS_PTY_WRITE 66
#define ZX_SYS_PTY_READ 67
#define ZX_SYS_PTY_CLOSE 68
#define ZX_SYS_PTY_KEY 69
#define ZX_SYS_GFX_READ_BYTE 70
#define ZX_SYS_GFX_WRITE_ATTRIBUTE 71
#define ZX_SYS_GFX_WRITE_BYTE 72
#define ZX_SYS_SPECTRUM_IN 73
#define ZX_SYS_GFX_LOAD_SCREEN 74
#define ZX_SYS_GAME_CONTROLS 75
#define ZX_SYS_KEYBOARD_STATE 76
#define ZX_SYS_TONE 77
#define ZX_SYS_SPECTRUM_OPEN 78
#define ZX_SYS_KEYBOARD_POLL 80
#define ZX_SYS_FILE_OPEN 81
#define ZX_SYS_FILE_READ 82
#define ZX_SYS_FILE_WRITE 83
#define ZX_SYS_FILE_SEEK 84
#define ZX_SYS_FILE_CLOSE 85
#define ZX_SYS_PCM_WRITE 86
#define ZX_SYS_PCM_PENDING 87
#define ZX_SYS_PCM_STOP 88
#define ZX_SYS_BEEP_US 114
#define ZX_SYS_PLAYWAV_OPEN 89
#define ZX_SYS_GFX_BORDER_RASTER 91
#define ZX_SYS_GFX_BORDER_RASTER_DETAIL 92
#define ZX_SYS_GFX_BORDER_RASTER_FULL 93
#define ZX_SYS_GFX_SCALE 94
#define ZX_SYS_COPY_FILE_OVERWRITE 95
#define ZX_SYS_MOVE_FILE_OVERWRITE 96
#define ZX_SYS_FILE_RESIZE 97
#define ZX_SYS_NET_CONFIG 98
#define ZX_SYS_GET_ARGS 99
#define ZX_SYS_GET_ENV 100
#define ZX_SYS_SPAWN_ARGS 101
#define ZX_SYS_SPAWN_PTY_ARGS 102
#define ZX_SYS_WAIT 103
#define ZX_SYS_KILL 104
#define ZX_SYS_SET_PRIORITY 105
#define ZX_SYS_GET_PRIORITY 106
#define ZX_SYS_ALLOC 107
#define ZX_SYS_FREE 108
#define ZX_SYS_CHANNEL_CREATE 109
#define ZX_SYS_CHANNEL_SEND 110
#define ZX_SYS_CHANNEL_RECEIVE 111
#define ZX_SYS_CHANNEL_CLOSE 112
#define ZX_SYS_CHANNEL_WAIT 113
#define ZX_CHANNEL_WAIT_FOREVER 0xffffffffffffffffULL
#define ZX_SYS_CHANNEL_SELECT 115
#define ZX_SYS_CHANNEL_WAIT_ANY 116
#define ZX_SYS_PIPE_CREATE 117
#define ZX_SYS_PIPE_READ 118
#define ZX_SYS_PIPE_WRITE 119
#define ZX_SYS_PIPE_CLOSE 120
#define ZX_PIPE_BUFFER_MAX 4096
#define ZX_SYS_PIPE_WAIT 121
#define ZX_PIPE_WAIT_FOREVER 0xffffffffffffffffULL
#define ZX_SYS_SHM_CREATE 122
#define ZX_SYS_SHM_MAP 123
#define ZX_SYS_SHM_UNMAP 124
#define ZX_SYS_SHM_CLOSE 125
#define ZX_SYS_GET_CAPABILITIES 126
#define ZX_SYS_DROP_CAPABILITY 127
#define ZX_SYS_SET_CHILD_CAPABILITIES 128
#define ZX_SYS_HANDLE_RESTRICT 129
#define ZX_SYS_CHANNEL_SEND_HANDLE 130
#define ZX_SYS_CHANNEL_RECEIVE_HANDLE 131
#define ZX_SYS_AUDIT_READ 132
#define ZX_SYS_TAKE_CHAIN 133
#define ZX_SYS_CHDIR 134

#define ZX_CHAIN_NONE 0
#define ZX_CHAIN_BASIC 1
#define ZX_CHAIN_SPECTRUM 2
#define ZX_CHAIN_PLAYWAV 3
#define ZX_CHAIN_FILE_MANAGER 4
#define ZX_AUDIT_CAPACITY 64u
#define ZX_AUDIT_PROCESS_SPAWN 1u
#define ZX_AUDIT_PROCESS_EXIT 2u
#define ZX_AUDIT_CAPABILITY_DROP 3u
#define ZX_AUDIT_CHILD_CAPABILITIES 4u
#define ZX_AUDIT_HANDLE_RESTRICT 5u
#define ZX_AUDIT_HANDLE_TRANSFER 6u
#define ZX_RIGHT_READ 0x01u
#define ZX_RIGHT_WRITE 0x02u
#define ZX_RIGHT_MAP 0x04u
#define ZX_RIGHT_WAIT 0x08u
#define ZX_RIGHT_SEND 0x10u
#define ZX_RIGHT_RECEIVE 0x20u
#define ZX_RIGHT_CHANNEL (ZX_RIGHT_SEND | ZX_RIGHT_RECEIVE | ZX_RIGHT_WAIT)
#define ZX_RIGHT_PIPE_READ (ZX_RIGHT_READ | ZX_RIGHT_WAIT)
#define ZX_RIGHT_PIPE_WRITE (ZX_RIGHT_WRITE | ZX_RIGHT_WAIT)
#define ZX_RIGHT_SHM (ZX_RIGHT_MAP | ZX_RIGHT_WRITE)
#define ZX_HANDLE_CHANNEL 1u
#define ZX_HANDLE_PIPE 2u
#define ZX_HANDLE_SHM 3u
#ifndef __ASSEMBLER__
typedef struct {
    unsigned int type;
    int handle;
    unsigned int rights;
} zx_handle_info;
typedef struct {
    unsigned long long sequence;
    unsigned long long tick;
    unsigned int pid;
    unsigned int type;
    unsigned long long value;
} zx_audit_entry;
#endif
#define ZX_CAP_FS 0x1u
#define ZX_CAP_NET 0x2u
#define ZX_CAP_PROC 0x4u
#define ZX_CAP_AUDIT 0x8u
#define ZX_CAP_ALL (ZX_CAP_FS | ZX_CAP_NET | ZX_CAP_PROC | ZX_CAP_AUDIT)
#define ZX_SHM_MAX_SIZE 262144
#define ZX_PRIORITY_MAX 7u
#define ZX_PROCESS_STATUS_EXITED 0u
#define ZX_PROCESS_STATUS_KILLED 1u
#define ZX_PROCESS_STATUS_FAULTED 2u
#define ZX_O_READ 1u
#define ZX_O_WRITE 2u
#define ZX_O_CREATE 4u
#define ZX_O_TRUNC 8u
#define ZX_O_APPEND 16u
#define ZX_SEEK_SET 0u
#define ZX_SEEK_CUR 1u
#define ZX_SEEK_END 2u
#define ZX_FILE_IO_MAX 65536u
#define ZX_KEYBOARD_STATE_BYTES 32
#define ZX_GAME_RIGHT 0x01u
#define ZX_GAME_LEFT 0x02u
#define ZX_GAME_DOWN 0x04u
#define ZX_GAME_UP 0x08u
#define ZX_GAME_FIRE 0x10u
#define ZX_SYS_PTY_BUFFER_MAX 4096
#define ZX_SYS_NET_BUFFER_MAX 512
#define ZX_SYS_RANDOM_MAX 256
#define ZX_SYS_PCM_MAX_SAMPLES 1024
#define ZX_BORDER_DETAIL_SAMPLES 24u
#define ZX_BORDER_SCAN_STRIDE 228u
#define ZX_BORDER_FULL_LINES 312u

#ifndef __ASSEMBLER__
typedef struct __attribute__((packed)) {
    unsigned int first_line;
    unsigned int total_lines;
    unsigned int line_len;
    unsigned char lines[ZX_BORDER_FULL_LINES];
    unsigned char right[192];
    unsigned char scan[ZX_BORDER_FULL_LINES * ZX_BORDER_SCAN_STRIDE];
} zx_border_full_frame;

typedef struct __attribute__((packed)) {
    unsigned char address[4];
    unsigned char netmask[4];
    unsigned char gateway[4];
    unsigned char dns[4];
    unsigned char mac[6];
    unsigned int prefix;
    unsigned int dhcp;
} zx_net_config;

typedef struct {
    unsigned int kind;
    unsigned int value;
} zx_process_status;
#endif

#endif
