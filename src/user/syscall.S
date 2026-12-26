#include "../abi/syscall.h"

.section .text
.global zx_write
.type zx_write, @function
zx_write:
    movq $ZX_SYS_WRITE, %rax
    int $0x80
    ret

.global zx_exit
.type zx_exit, @function
zx_exit:
    xorl %edi, %edi
    movq $ZX_SYS_EXIT, %rax
    int $0x80
1:
    jmp 1b

.global zx_exit_status
.type zx_exit_status, @function
zx_exit_status:
    movq $ZX_SYS_EXIT, %rax
    int $0x80
1:
    jmp 1b

.global zx_yield
.type zx_yield, @function
zx_yield:
    movq $ZX_SYS_YIELD, %rax
    int $0x80
    ret

.global zx_sleep
.type zx_sleep, @function
zx_sleep:
    movq $ZX_SYS_SLEEP, %rax
    int $0x80
    ret

.global zx_spawn
.type zx_spawn, @function
zx_spawn:
    movq $ZX_SYS_SPAWN, %rax
    int $0x80
    ret

.global zx_spawn_args
.type zx_spawn_args, @function
zx_spawn_args:
    movq $ZX_SYS_SPAWN_ARGS, %rax
    int $0x80
    ret

.global zx_take_chain_target
.type zx_take_chain_target, @function
zx_take_chain_target:
    movq $ZX_SYS_TAKE_CHAIN, %rax
    int $0x80
    ret

.global zx_wait_once
.type zx_wait_once, @function
zx_wait_once:
    movq $ZX_SYS_WAIT, %rax
    int $0x80
    ret

.global zx_kill
.type zx_kill, @function
zx_kill:
    movq $ZX_SYS_KILL, %rax
    int $0x80
    ret

.global zx_set_priority
.type zx_set_priority, @function
zx_set_priority:
    movq $ZX_SYS_SET_PRIORITY, %rax
    int $0x80
    ret

.global zx_get_priority
.type zx_get_priority, @function
zx_get_priority:
    movq $ZX_SYS_GET_PRIORITY, %rax
    int $0x80
    ret

.global zx_alloc
.type zx_alloc, @function
zx_alloc:
    movq $ZX_SYS_ALLOC, %rax
    int $0x80
    ret

.global zx_free
.type zx_free, @function
zx_free:
    movq $ZX_SYS_FREE, %rax
    int $0x80
    ret

.global zx_channel_create
.type zx_channel_create, @function
zx_channel_create:
    movq $ZX_SYS_CHANNEL_CREATE, %rax
    int $0x80
    ret

.global zx_channel_send
.type zx_channel_send, @function
zx_channel_send:
    movq $ZX_SYS_CHANNEL_SEND, %rax
    int $0x80
    ret

.global zx_channel_receive
.type zx_channel_receive, @function
zx_channel_receive:
    movq $ZX_SYS_CHANNEL_RECEIVE, %rax
    int $0x80
    ret

.global zx_channel_close
.type zx_channel_close, @function
zx_channel_close:
    movq $ZX_SYS_CHANNEL_CLOSE, %rax
    int $0x80
    ret

.global zx_channel_wait
.type zx_channel_wait, @function
zx_channel_wait:
    movq $ZX_SYS_CHANNEL_WAIT, %rax
    int $0x80
    ret

.global zx_channel_select
.type zx_channel_select, @function
zx_channel_select:
    movq $ZX_SYS_CHANNEL_SELECT, %rax
    int $0x80
    ret

.global zx_channel_wait_any
.type zx_channel_wait_any, @function
zx_channel_wait_any:
    movq $ZX_SYS_CHANNEL_WAIT_ANY, %rax
    int $0x80
    ret

.global zx_pipe_create
.type zx_pipe_create, @function
zx_pipe_create:
    movq $ZX_SYS_PIPE_CREATE, %rax
    int $0x80
    ret

.global zx_pipe_read
.type zx_pipe_read, @function
zx_pipe_read:
    movq $ZX_SYS_PIPE_READ, %rax
    int $0x80
    ret

.global zx_pipe_write
.type zx_pipe_write, @function
zx_pipe_write:
    movq $ZX_SYS_PIPE_WRITE, %rax
    int $0x80
    ret

.global zx_pipe_close
.type zx_pipe_close, @function
zx_pipe_close:
    movq $ZX_SYS_PIPE_CLOSE, %rax
    int $0x80
    ret

.global zx_pipe_wait
.type zx_pipe_wait, @function
zx_pipe_wait:
    movq $ZX_SYS_PIPE_WAIT, %rax
    int $0x80
    ret

.global zx_shm_create
.type zx_shm_create, @function
zx_shm_create:
    movq $ZX_SYS_SHM_CREATE, %rax
    int $0x80
    ret

.global zx_shm_map
.type zx_shm_map, @function
zx_shm_map:
    movq $ZX_SYS_SHM_MAP, %rax
    int $0x80
    ret

.global zx_shm_unmap
.type zx_shm_unmap, @function
zx_shm_unmap:
    movq $ZX_SYS_SHM_UNMAP, %rax
    int $0x80
    ret

.global zx_shm_close
.type zx_shm_close, @function
zx_shm_close:
    movq $ZX_SYS_SHM_CLOSE, %rax
    int $0x80
    ret

.global zx_capabilities
.type zx_capabilities, @function
zx_capabilities:
    movq $ZX_SYS_GET_CAPABILITIES, %rax
    int $0x80
    ret

.global zx_drop_capability
.type zx_drop_capability, @function
zx_drop_capability:
    movq $ZX_SYS_DROP_CAPABILITY, %rax
    int $0x80
    ret

.global zx_set_child_capabilities
.type zx_set_child_capabilities, @function
zx_set_child_capabilities:
    movq $ZX_SYS_SET_CHILD_CAPABILITIES, %rax
    int $0x80
    ret

.global zx_handle_restrict
.type zx_handle_restrict, @function
zx_handle_restrict:
    movq $ZX_SYS_HANDLE_RESTRICT, %rax
    int $0x80
    ret

.global zx_channel_send_handle
.type zx_channel_send_handle, @function
zx_channel_send_handle:
    movq $ZX_SYS_CHANNEL_SEND_HANDLE, %rax
    int $0x80
    ret

.global zx_channel_receive_handle
.type zx_channel_receive_handle, @function
zx_channel_receive_handle:
    movq $ZX_SYS_CHANNEL_RECEIVE_HANDLE, %rax
    int $0x80
    ret

.global zx_audit_read
.type zx_audit_read, @function
zx_audit_read:
    movq $ZX_SYS_AUDIT_READ, %rax
    int $0x80
    ret

.global zx_pty_create
.type zx_pty_create, @function
zx_pty_create:
    movq $ZX_SYS_PTY_CREATE, %rax
    int $0x80
    ret

.global zx_spawn_pty
.type zx_spawn_pty, @function
zx_spawn_pty:
    movq $ZX_SYS_SPAWN_PTY, %rax
    int $0x80
    ret

.global zx_spawn_pty_args
.type zx_spawn_pty_args, @function
zx_spawn_pty_args:
    movq $ZX_SYS_SPAWN_PTY_ARGS, %rax
    int $0x80
    ret

.global zx_pty_write
.type zx_pty_write, @function
zx_pty_write:
    movq $ZX_SYS_PTY_WRITE, %rax
    int $0x80
    ret

.global zx_pty_read
.type zx_pty_read, @function
zx_pty_read:
    movq $ZX_SYS_PTY_READ, %rax
    int $0x80
    ret

.global zx_pty_close
.type zx_pty_close, @function
zx_pty_close:
    movq $ZX_SYS_PTY_CLOSE, %rax
    int $0x80
    ret

.global zx_pty_key
.type zx_pty_key, @function
zx_pty_key:
    movq $ZX_SYS_PTY_KEY, %rax
    int $0x80
    ret

.global zx_get_pid
.type zx_get_pid, @function
zx_get_pid:
    movq $ZX_SYS_GET_PID, %rax
    int $0x80
    ret

.global zx_get_argv
.type zx_get_argv, @function
zx_get_argv:
    movq $ZX_SYS_GET_ARGS, %rax
    int $0x80
    ret

.global zx_get_env
.type zx_get_env, @function
zx_get_env:
    movq $ZX_SYS_GET_ENV, %rax
    int $0x80
    ret

.global zx_net_poll
.type zx_net_poll, @function
zx_net_poll:
    movq $ZX_SYS_NET_POLL, %rax
    int $0x80
    ret

.global zx_tcp_listen
.type zx_tcp_listen, @function
zx_tcp_listen:
    movq $ZX_SYS_NET_LISTEN, %rax
    int $0x80
    ret

.global zx_tcp_listen_dynamic
.type zx_tcp_listen_dynamic, @function
zx_tcp_listen_dynamic:
    movq $ZX_SYS_NET_LISTEN_DYNAMIC, %rax
    int $0x80
    ret

.global zx_tcp_unlisten
.type zx_tcp_unlisten, @function
zx_tcp_unlisten:
    movq $ZX_SYS_NET_UNLISTEN, %rax
    int $0x80
    ret

.global zx_tcp_connect
.type zx_tcp_connect, @function
zx_tcp_connect:
    movq $ZX_SYS_NET_CONNECT, %rax
    int $0x80
    ret

.global zx_dns_resolve
.type zx_dns_resolve, @function
zx_dns_resolve:
    movq $ZX_SYS_DNS_RESOLVE, %rax
    int $0x80
    ret

.global zx_ping
.type zx_ping, @function
zx_ping:
    movq $ZX_SYS_NET_PING, %rax
    int $0x80
    ret

.global zx_net_get_config
.type zx_net_get_config, @function
zx_net_get_config:
    movq $ZX_SYS_NET_CONFIG, %rax
    int $0x80
    ret

.global zx_tcp_accept
.type zx_tcp_accept, @function
zx_tcp_accept:
    movq $ZX_SYS_NET_ACCEPT, %rax
    int $0x80
    ret

.global zx_tcp_receive
.type zx_tcp_receive, @function
zx_tcp_receive:
    movq $ZX_SYS_NET_RECEIVE, %rax
    int $0x80
    ret

.global zx_tcp_send
.type zx_tcp_send, @function
zx_tcp_send:
    movq $ZX_SYS_NET_SEND, %rax
    int $0x80
    ret

.global zx_tcp_close
.type zx_tcp_close, @function
zx_tcp_close:
    movq $ZX_SYS_NET_CLOSE, %rax
    int $0x80
    ret

.global zx_tcp_accept_connection
.type zx_tcp_accept_connection, @function
zx_tcp_accept_connection:
    movq $ZX_SYS_NET_ACCEPT_CONNECTION, %rax
    int $0x80
    ret

.global zx_tcp_accept_connection_on
.type zx_tcp_accept_connection_on, @function
zx_tcp_accept_connection_on:
    movq $ZX_SYS_NET_ACCEPT_CONNECTION_ON, %rax
    int $0x80
    ret

.global zx_tcp_receive_connection
.type zx_tcp_receive_connection, @function
zx_tcp_receive_connection:
    movq $ZX_SYS_NET_RECEIVE_CONNECTION, %rax
    int $0x80
    ret

.global zx_tcp_send_connection
.type zx_tcp_send_connection, @function
zx_tcp_send_connection:
    movq $ZX_SYS_NET_SEND_CONNECTION, %rax
    int $0x80
    ret

.global zx_tcp_close_connection
.type zx_tcp_close_connection, @function
zx_tcp_close_connection:
    movq $ZX_SYS_NET_CLOSE_CONNECTION, %rax
    int $0x80
    ret

.global zx_random
.type zx_random, @function
zx_random:
    movq $ZX_SYS_RANDOM, %rax
    int $0x80
    ret

.global zx_sshd_hostkey
.type zx_sshd_hostkey, @function
zx_sshd_hostkey:
    movq $ZX_SYS_SSH_HOSTKEY, %rax
    int $0x80
    ret

.global zx_sshd_password
.type zx_sshd_password, @function
zx_sshd_password:
    movq $ZX_SYS_SSH_PASSWORD, %rax
    int $0x80
    ret

.global zx_sshd_authorized_key
.type zx_sshd_authorized_key, @function
zx_sshd_authorized_key:
    movq $ZX_SYS_SSH_AUTHORIZED_KEY, %rax
    int $0x80
    ret

.global zx_get_key
.type zx_get_key, @function
zx_get_key:
    movq $ZX_SYS_GET_KEY, %rax
    int $0x80
    ret

.global zx_inkey
.type zx_inkey, @function
zx_inkey:
    movq $ZX_SYS_INKEY, %rax
    int $0x80
    ret

.global zx_check_break
.type zx_check_break, @function
zx_check_break:
    movq $ZX_SYS_CHECK_BREAK, %rax
    int $0x80
    ret

.global zx_ticks
.type zx_ticks, @function
zx_ticks:
    movq $ZX_SYS_TICKS, %rax
    int $0x80
    ret

.global zx_put_char
.type zx_put_char, @function
zx_put_char:
    movq $ZX_SYS_PUT_CHAR, %rax
    int $0x80
    ret

.global zx_read_file_legacy
.type zx_read_file_legacy, @function
zx_read_file_legacy:
    movq $ZX_SYS_READ_FILE, %rax
    int $0x80
    ret

.global zx_write_file
.type zx_write_file, @function
zx_write_file:
    movq $ZX_SYS_WRITE_FILE, %rax
    int $0x80
    ret

.global zx_replace_file
.type zx_replace_file, @function
zx_replace_file:
    movq $ZX_SYS_REPLACE_FILE, %rax
    int $0x80
    ret

.global zx_set_file_metadata
.type zx_set_file_metadata, @function
zx_set_file_metadata:
    movq $ZX_SYS_SET_FILE_METADATA, %rax
    int $0x80
    ret

.global zx_getcwd
.type zx_getcwd, @function
zx_getcwd:
    movq $ZX_SYS_GET_CWD, %rax
    int $0x80
    ret

.global zx_chdir
.type zx_chdir, @function
zx_chdir:
    movq $ZX_SYS_CHDIR, %rax
    int $0x80
    ret

.global zx_get_disk_space
.type zx_get_disk_space, @function
zx_get_disk_space:
    movq $ZX_SYS_DISK_SPACE, %rax
    int $0x80
    ret

.global zx_basic_open
.type zx_basic_open, @function
zx_basic_open:
    movq $ZX_SYS_BASIC_OPEN, %rax
    int $0x80
    ret

.global zx_spectrum_open
.type zx_spectrum_open, @function
zx_spectrum_open:
    movq $ZX_SYS_SPECTRUM_OPEN, %rax
    int $0x80
    ret

.global zx_playwav_open
.type zx_playwav_open, @function
zx_playwav_open:
    movq $ZX_SYS_PLAYWAV_OPEN, %rax
    int $0x80
    ret

.global zx_file_manager_save
.type zx_file_manager_save, @function
zx_file_manager_save:
    movq $ZX_SYS_FM_SAVE, %rax
    int $0x80
    ret

.global zx_file_manager_restore
.type zx_file_manager_restore, @function
zx_file_manager_restore:
    movq $ZX_SYS_FM_RESTORE, %rax
    int $0x80
    ret

.global zx_copy_file
.type zx_copy_file, @function
zx_copy_file:
    movq $ZX_SYS_COPY_FILE, %rax
    int $0x80
    ret

.global zx_move_file
.type zx_move_file, @function
zx_move_file:
    movq $ZX_SYS_MOVE_FILE, %rax
    int $0x80
    ret


.global zx_copy_file_overwrite
.type zx_copy_file_overwrite, @function
zx_copy_file_overwrite:
    movq $ZX_SYS_COPY_FILE_OVERWRITE, %rax
    int $0x80
    ret

.global zx_move_file_overwrite
.type zx_move_file_overwrite, @function
zx_move_file_overwrite:
    movq $ZX_SYS_MOVE_FILE_OVERWRITE, %rax
    int $0x80
    ret

.global zx_rename_path
.type zx_rename_path, @function
zx_rename_path:
    movq $ZX_SYS_RENAME_PATH, %rax
    int $0x80
    ret

.global zx_make_directory
.type zx_make_directory, @function
zx_make_directory:
    movq $ZX_SYS_MAKE_DIRECTORY, %rax
    int $0x80
    ret

.global zx_delete_path
.type zx_delete_path, @function
zx_delete_path:
    movq $ZX_SYS_DELETE_PATH, %rax
    int $0x80
    ret

.global zx_list_directory
.type zx_list_directory, @function
zx_list_directory:
    movq $ZX_SYS_LIST_DIR, %rax
    int $0x80
    ret

.global zx_console_clear
.type zx_console_clear, @function
zx_console_clear:
    movq $ZX_SYS_CONSOLE_CLEAR, %rax
    int $0x80
    ret

.global zx_console_scroll
.type zx_console_scroll, @function
zx_console_scroll:
    movq $ZX_SYS_CONSOLE_SCROLL, %rax
    int $0x80
    ret

.global zx_console_rows
.type zx_console_rows, @function
zx_console_rows:
    movq $ZX_SYS_CONSOLE_ROWS, %rax
    int $0x80
    ret

.global zx_console_draw_at
.type zx_console_draw_at, @function
zx_console_draw_at:
    andq $0xff, %rcx
    andq $0xffff, %r8
    shlq $8, %r8
    orq %r8, %rcx
    movq $ZX_SYS_CONSOLE_DRAW_AT, %rax
    int $0x80
    ret

.global zx_gfx_mode
.type zx_gfx_mode, @function
zx_gfx_mode:
    movq $ZX_SYS_GFX_MODE, %rax
    int $0x80
    ret

.global zx_gfx_clear
.type zx_gfx_clear, @function
zx_gfx_clear:
    movq $ZX_SYS_GFX_CLEAR, %rax
    int $0x80
    ret

.global zx_gfx_scroll
.type zx_gfx_scroll, @function
zx_gfx_scroll:
    movq $ZX_SYS_GFX_SCROLL, %rax
    int $0x80
    ret

.global zx_gfx_plot
.type zx_gfx_plot, @function
zx_gfx_plot:
    movq $ZX_SYS_GFX_PLOT, %rax
    int $0x80
    ret

.global zx_gfx_point
.type zx_gfx_point, @function
zx_gfx_point:
    movq $ZX_SYS_GFX_POINT, %rax
    int $0x80
    ret

.global zx_gfx_read_byte
.type zx_gfx_read_byte, @function
zx_gfx_read_byte:
    movq $ZX_SYS_GFX_READ_BYTE, %rax
    int $0x80
    ret

.global zx_gfx_write_attribute
.type zx_gfx_write_attribute, @function
zx_gfx_write_attribute:
    movq $ZX_SYS_GFX_WRITE_ATTRIBUTE, %rax
    int $0x80
    ret

.global zx_gfx_write_byte
.type zx_gfx_write_byte, @function
zx_gfx_write_byte:
    movq $ZX_SYS_GFX_WRITE_BYTE, %rax
    int $0x80
    ret

.global zx_keyboard_state
.type zx_keyboard_state, @function
zx_keyboard_state:
    movq $ZX_SYS_KEYBOARD_STATE, %rax
    int $0x80
    ret

.global zx_keyboard_poll
.type zx_keyboard_poll, @function
zx_keyboard_poll:
    movq $ZX_SYS_KEYBOARD_POLL, %rax
    int $0x80
    ret

.global zx_game_controls
.type zx_game_controls, @function
zx_game_controls:
    movq $ZX_SYS_GAME_CONTROLS, %rax
    int $0x80
    ret

.global zx_gfx_load_screen
.type zx_gfx_load_screen, @function
zx_gfx_load_screen:
    movq $ZX_SYS_GFX_LOAD_SCREEN, %rax
    int $0x80
    ret

.global zx_gfx_colors
.type zx_gfx_colors, @function
zx_gfx_colors:
    movq $ZX_SYS_GFX_COLORS, %rax
    int $0x80
    ret

.global zx_gfx_border
.type zx_gfx_border, @function
zx_gfx_border:
    movq $ZX_SYS_GFX_BORDER, %rax
    int $0x80
    ret

.global zx_gfx_border_raster
.type zx_gfx_border_raster, @function
zx_gfx_border_raster:
    movq $ZX_SYS_GFX_BORDER_RASTER, %rax
    int $0x80
    ret

.global zx_gfx_border_raster_detail
.type zx_gfx_border_raster_detail, @function
zx_gfx_border_raster_detail:
    movq $ZX_SYS_GFX_BORDER_RASTER_DETAIL, %rax
    int $0x80
    ret

.global zx_gfx_border_raster_full
.type zx_gfx_border_raster_full, @function
zx_gfx_border_raster_full:
    movq $ZX_SYS_GFX_BORDER_RASTER_FULL, %rax
    int $0x80
    ret

.global zx_gfx_scale
.type zx_gfx_scale, @function
zx_gfx_scale:
    movq $ZX_SYS_GFX_SCALE, %rax
    int $0x80
    ret

.global zx_gfx_cursor
.type zx_gfx_cursor, @function
zx_gfx_cursor:
    movq $ZX_SYS_GFX_CURSOR, %rax
    int $0x80
    ret

.global zx_gfx_text_at
.type zx_gfx_text_at, @function
zx_gfx_text_at:
    andq $0xff, %rcx
    andq $0xff, %r8
    shlq $8, %r8
    orq %r8, %rcx
    movq $ZX_SYS_GFX_TEXT_AT, %rax
    int $0x80
    ret

.global zx_gfx_set_udg
.type zx_gfx_set_udg, @function
zx_gfx_set_udg:
    movq $ZX_SYS_GFX_SET_UDG, %rax
    int $0x80
    ret

.global zx_gfx_style
.type zx_gfx_style, @function
zx_gfx_style:
    movq $ZX_SYS_GFX_STYLE, %rax
    int $0x80
    ret

.global zx_beep
.type zx_beep, @function
zx_beep:
    movq $ZX_SYS_BEEP, %rax
    int $0x80
    ret

.global zx_beep_us
.type zx_beep_us, @function
zx_beep_us:
    movq $ZX_SYS_BEEP_US, %rax
    int $0x80
    ret

.global zx_tone
.type zx_tone, @function
zx_tone:
    movq $ZX_SYS_TONE, %rax
    int $0x80
    ret

.global zx_pcm_write
.type zx_pcm_write, @function
zx_pcm_write:
    movq $ZX_SYS_PCM_WRITE, %rax
    int $0x80
    ret

.global zx_pcm_pending
.type zx_pcm_pending, @function
zx_pcm_pending:
    movq $ZX_SYS_PCM_PENDING, %rax
    int $0x80
    ret

.global zx_pcm_stop
.type zx_pcm_stop, @function
zx_pcm_stop:
    movq $ZX_SYS_PCM_STOP, %rax
    int $0x80
    ret

.global zx_file_open
.type zx_file_open, @function
zx_file_open:
    movq $ZX_SYS_FILE_OPEN, %rax
    int $0x80
    ret

.global zx_file_read
.type zx_file_read, @function
zx_file_read:
    movq $ZX_SYS_FILE_READ, %rax
    int $0x80
    ret

.global zx_file_write
.type zx_file_write, @function
zx_file_write:
    movq $ZX_SYS_FILE_WRITE, %rax
    int $0x80
    ret

.global zx_file_seek
.type zx_file_seek, @function
zx_file_seek:
    movq $ZX_SYS_FILE_SEEK, %rax
    int $0x80
    ret

.global zx_file_resize
.type zx_file_resize, @function
zx_file_resize:
    movq $ZX_SYS_FILE_RESIZE, %rax
    int $0x80
    ret

.global zx_file_close
.type zx_file_close, @function
zx_file_close:
    movq $ZX_SYS_FILE_CLOSE, %rax
    int $0x80
    ret
