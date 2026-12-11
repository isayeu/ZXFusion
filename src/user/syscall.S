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
    movq $ZX_SYS_EXIT, %rax
    int $0x80
1:
    jmp 1b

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

.global zx_read_file
.type zx_read_file, @function
zx_read_file:
    movq $ZX_SYS_READ_FILE, %rax
    int $0x80
    ret

.global zx_write_file
.type zx_write_file, @function
zx_write_file:
    movq $ZX_SYS_WRITE_FILE, %rax
    int $0x80
    ret

.global zx_getcwd
.type zx_getcwd, @function
zx_getcwd:
    movq $ZX_SYS_GET_CWD, %rax
    int $0x80
    ret

.global zx_basic_open
.type zx_basic_open, @function
zx_basic_open:
    movq $ZX_SYS_BASIC_OPEN, %rax
    int $0x80
    ret

.global zx_basic_take_path
.type zx_basic_take_path, @function
zx_basic_take_path:
    movq $ZX_SYS_BASIC_TAKE_PATH, %rax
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

.global zx_console_draw_at
.type zx_console_draw_at, @function
zx_console_draw_at:
    andq $0xff, %rcx
    andq $0xff, %r8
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

.global zx_beep
.type zx_beep, @function
zx_beep:
    movq $ZX_SYS_BEEP, %rax
    int $0x80
    ret
