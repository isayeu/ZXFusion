#ifndef ZX_FUSION_TTY_H
#define ZX_FUSION_TTY_H

#include "../abi/syscall.h"

#define ZX_TTY_LINE_MAX 96
#define ZX_TTY_BUFFER_MAX ZX_SYS_PTY_BUFFER_MAX

typedef struct {
    char line[ZX_TTY_LINE_MAX];
    unsigned int length;
    unsigned int cursor;
    unsigned char active;
} zx_tty_editor;

typedef struct {
    zx_tty_editor editor;
    unsigned short input[ZX_TTY_BUFFER_MAX];
    unsigned char output[ZX_TTY_BUFFER_MAX];
    unsigned int input_head;
    unsigned int input_count;
    unsigned int output_head;
    unsigned int output_count;
    unsigned char input_closed;
    unsigned char last_output_cr;
} zx_tty;

void zx_tty_editor_reset(zx_tty_editor *editor);
void zx_tty_editor_clear(zx_tty_editor *editor);
void zx_tty_editor_set(zx_tty_editor *editor, const char *text);
int zx_tty_editor_insert(zx_tty_editor *editor, unsigned char ch);
int zx_tty_editor_backspace(zx_tty_editor *editor);
int zx_tty_editor_delete(zx_tty_editor *editor);
int zx_tty_editor_left(zx_tty_editor *editor);
int zx_tty_editor_right(zx_tty_editor *editor);
int zx_tty_editor_home(zx_tty_editor *editor);
int zx_tty_editor_end(zx_tty_editor *editor);

void zx_tty_init(zx_tty *tty);
int zx_tty_input_put(zx_tty *tty, unsigned short key);
int zx_tty_input_get(zx_tty *tty);
int zx_tty_output_write(zx_tty *tty, const unsigned char *data,
                        unsigned int length);
int zx_tty_output_get(zx_tty *tty);
int zx_tty_line_key(zx_tty *tty, int ch);

#endif
