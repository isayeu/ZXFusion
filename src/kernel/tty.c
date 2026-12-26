#include "tty.h"

void zx_tty_editor_reset(zx_tty_editor *editor) {
    if (!editor) return;
    editor->line[0] = '\0';
    editor->length = 0;
    editor->cursor = 0;
    editor->active = 0;
}

void zx_tty_editor_clear(zx_tty_editor *editor) {
    if (!editor) return;
    editor->line[0] = '\0';
    editor->length = 0;
    editor->cursor = 0;
}

void zx_tty_editor_set(zx_tty_editor *editor, const char *text) {
    if (!editor) return;
    unsigned int length = 0;
    if (text) {
        while (length + 1 < ZX_TTY_LINE_MAX && text[length]) {
            editor->line[length] = text[length];
            ++length;
        }
    }
    editor->line[length] = '\0';
    editor->length = length;
    editor->cursor = length;
}

int zx_tty_editor_insert(zx_tty_editor *editor, unsigned char ch) {
    if (!editor || ch < 32 || ch > 126 ||
        editor->length + 1 >= ZX_TTY_LINE_MAX) return 0;
    for (unsigned int i = editor->length; i > editor->cursor; --i)
        editor->line[i] = editor->line[i - 1];
    editor->line[editor->cursor++] = (char)ch;
    ++editor->length;
    editor->line[editor->length] = '\0';
    return 1;
}

int zx_tty_editor_backspace(zx_tty_editor *editor) {
    if (!editor || editor->cursor == 0) return 0;
    for (unsigned int i = editor->cursor - 1; i + 1 < editor->length; ++i)
        editor->line[i] = editor->line[i + 1];
    --editor->cursor;
    --editor->length;
    editor->line[editor->length] = '\0';
    return 1;
}

int zx_tty_editor_delete(zx_tty_editor *editor) {
    if (!editor || editor->cursor >= editor->length) return 0;
    for (unsigned int i = editor->cursor; i + 1 < editor->length; ++i)
        editor->line[i] = editor->line[i + 1];
    --editor->length;
    editor->line[editor->length] = '\0';
    return 1;
}

int zx_tty_editor_left(zx_tty_editor *editor) {
    if (!editor || editor->cursor == 0) return 0;
    --editor->cursor;
    return 1;
}

int zx_tty_editor_right(zx_tty_editor *editor) {
    if (!editor || editor->cursor >= editor->length) return 0;
    ++editor->cursor;
    return 1;
}

int zx_tty_editor_home(zx_tty_editor *editor) {
    if (!editor || editor->cursor == 0) return 0;
    editor->cursor = 0;
    return 1;
}

int zx_tty_editor_end(zx_tty_editor *editor) {
    if (!editor || editor->cursor >= editor->length) return 0;
    editor->cursor = editor->length;
    return 1;
}

void zx_tty_init(zx_tty *tty) {
    if (!tty) return;
    zx_tty_editor_reset(&tty->editor);
    tty->input_head = 0;
    tty->input_count = 0;
    tty->output_head = 0;
    tty->output_count = 0;
    tty->input_closed = 0;
    tty->last_output_cr = 0;
}

static int zx_tty_put(unsigned char *buffer, unsigned int *head,
                      unsigned int *count, unsigned char byte) {
    if (*count >= ZX_TTY_BUFFER_MAX) return 0;
    unsigned int tail = (*head + *count) % ZX_TTY_BUFFER_MAX;
    buffer[tail] = byte;
    ++*count;
    return 1;
}

int zx_tty_input_put(zx_tty *tty, unsigned short key) {
    if (!tty || tty->input_closed ||
        tty->input_count >= ZX_TTY_BUFFER_MAX) return 0;
    unsigned int tail = (tty->input_head + tty->input_count) %
                        ZX_TTY_BUFFER_MAX;
    tty->input[tail] = key;
    ++tty->input_count;
    return 1;
}

int zx_tty_input_get(zx_tty *tty) {
    if (!tty || !tty->input_count) return -1;
    unsigned short key = tty->input[tty->input_head];
    tty->input_head = (tty->input_head + 1) % ZX_TTY_BUFFER_MAX;
    --tty->input_count;
    return key;
}

int zx_tty_output_write(zx_tty *tty, const unsigned char *data,
                        unsigned int length) {
    if (!tty || tty->input_closed) return 0;
    for (unsigned int i = 0; i < length; ++i) {
        unsigned char ch = data[i];
        if (ch == '\n' && !tty->last_output_cr &&
            !zx_tty_put(tty->output, &tty->output_head,
                        &tty->output_count, '\r')) return 0;
        if (!zx_tty_put(tty->output, &tty->output_head,
                        &tty->output_count, ch)) return 0;
        tty->last_output_cr = ch == '\r';
    }
    return 1;
}

int zx_tty_output_get(zx_tty *tty) {
    if (!tty || !tty->output_count) return -1;
    unsigned char byte = tty->output[tty->output_head];
    tty->output_head = (tty->output_head + 1) % ZX_TTY_BUFFER_MAX;
    --tty->output_count;
    return byte;
}

int zx_tty_line_key(zx_tty *tty, int ch) {
    if (!tty) return 0;
    zx_tty_editor *editor = &tty->editor;
    if (ch == ZX_INPUT_START) {
        editor->active = 1;
        editor->length = 0;
        editor->cursor = 0;
        editor->line[0] = '\0';
        return 1;
    }
    if (!editor->active) {
        if (ch == ZX_KEY_LEFT) return zx_tty_output_write(
            tty, (const unsigned char *)"\033[D", 3);
        if (ch == ZX_KEY_RIGHT) return zx_tty_output_write(
            tty, (const unsigned char *)"\033[C", 3);
        if (ch == ZX_KEY_HOME) return zx_tty_output_write(
            tty, (const unsigned char *)"\033[H", 3);
        if (ch == ZX_KEY_END) return zx_tty_output_write(
            tty, (const unsigned char *)"\033[F", 3);
        if (ch == ZX_KEY_DELETE) return zx_tty_output_write(
            tty, (const unsigned char *)"\033[P", 3);
        if (ch < 0 || ch > 255) return 0;
        unsigned char byte = (unsigned char)ch;
        return zx_tty_output_write(tty, &byte, 1);
    }
    unsigned char echo[512];
    unsigned int used = 0;
    if (ch == '\n') {
        editor->active = 0;
        return zx_tty_output_write(tty, (const unsigned char *)"\r\n", 2);
    }
    if (ch == '\b' && editor->cursor) {
        (void)zx_tty_editor_backspace(editor);
        echo[used++] = '\b';
        for (unsigned int i = editor->cursor; i < editor->length; ++i)
            echo[used++] = (unsigned char)editor->line[i];
        echo[used++] = ' ';
        for (unsigned int i = editor->cursor; i <= editor->length; ++i)
            echo[used++] = '\b';
    } else if (ch == ZX_KEY_LEFT) {
        if (zx_tty_editor_left(editor)) echo[used++] = '\b';
    } else if (ch == ZX_KEY_RIGHT) {
        if (zx_tty_editor_right(editor)) {
            echo[used++] = 0x1b;
            echo[used++] = '[';
            echo[used++] = 'C';
        }
    } else if (ch == ZX_KEY_HOME) {
        unsigned int before = editor->cursor;
        if (zx_tty_editor_home(editor))
            for (unsigned int i = 0; i < before; ++i) echo[used++] = '\b';
    } else if (ch == ZX_KEY_END) {
        unsigned int before = editor->cursor;
        if (zx_tty_editor_end(editor))
            for (unsigned int i = before; i < editor->length; ++i) {
                echo[used++] = 0x1b;
                echo[used++] = '[';
                echo[used++] = 'C';
            }
    } else if (ch == ZX_KEY_DELETE && editor->cursor < editor->length) {
        if (zx_tty_editor_delete(editor)) {
            for (unsigned int i = editor->cursor; i < editor->length; ++i)
                echo[used++] = (unsigned char)editor->line[i];
            echo[used++] = ' ';
            for (unsigned int i = editor->cursor; i <= editor->length; ++i)
                echo[used++] = '\b';
        }
    } else if (ch >= 32 && ch <= 126) {
        if (zx_tty_editor_insert(editor, (unsigned char)ch)) {
            echo[used++] = (unsigned char)ch;
            for (unsigned int i = editor->cursor; i < editor->length; ++i)
                echo[used++] = (unsigned char)editor->line[i];
            for (unsigned int i = editor->cursor; i < editor->length; ++i)
                echo[used++] = '\b';
        }
    }
    return used == 0 || zx_tty_output_write(tty, echo, used);
}
