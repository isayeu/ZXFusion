#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../src/kernel/tty.h"

static void expect_text(const zx_tty_editor *editor, const char *expected) {
    assert(strcmp(editor->line, expected) == 0);
    assert(editor->length == (unsigned int)strlen(expected));
}

int main(void) {
    zx_tty_editor editor;
    zx_tty_editor_reset(&editor);
    assert(editor.length == 0 && editor.cursor == 0 && !editor.active);

    assert(zx_tty_editor_insert(&editor, 'a'));
    assert(zx_tty_editor_insert(&editor, 'b'));
    assert(zx_tty_editor_insert(&editor, 'c'));
    expect_text(&editor, "abc");

    assert(zx_tty_editor_left(&editor));
    assert(editor.cursor == 2);
    assert(zx_tty_editor_insert(&editor, 'x'));
    expect_text(&editor, "abxc");
    assert(editor.cursor == 3);

    assert(zx_tty_editor_backspace(&editor));
    expect_text(&editor, "abc");
    assert(editor.cursor == 2);
    assert(zx_tty_editor_delete(&editor));
    expect_text(&editor, "ab");
    assert(editor.cursor == 2);

    assert(zx_tty_editor_home(&editor));
    assert(editor.cursor == 0);
    assert(!zx_tty_editor_left(&editor));
    assert(zx_tty_editor_end(&editor));
    assert(editor.cursor == 2);
    assert(!zx_tty_editor_right(&editor));

    zx_tty_editor_clear(&editor);
    for (unsigned int i = 0; i < ZX_TTY_LINE_MAX - 1; ++i)
        assert(zx_tty_editor_insert(&editor, 'a'));
    assert(editor.length == ZX_TTY_LINE_MAX - 1);
    assert(!zx_tty_editor_insert(&editor, 'a'));
    zx_tty_editor_set(&editor, "history");
    expect_text(&editor, "history");
    assert(editor.cursor == editor.length);

    zx_tty tty;
    zx_tty_init(&tty);
    assert(zx_tty_input_put(&tty, 'Q'));
    assert(zx_tty_input_get(&tty) == 'Q');
    assert(zx_tty_input_get(&tty) == -1);

    assert(zx_tty_output_write(&tty, (const unsigned char *)"x\ny", 3));
    assert(zx_tty_output_get(&tty) == 'x');
    assert(zx_tty_output_get(&tty) == '\r');
    assert(zx_tty_output_get(&tty) == '\n');
    assert(zx_tty_output_get(&tty) == 'y');
    assert(zx_tty_output_get(&tty) == -1);

    zx_tty_init(&tty);
    assert(zx_tty_line_key(&tty, ZX_INPUT_START));
    assert(zx_tty_line_key(&tty, 'a'));
    assert(zx_tty_line_key(&tty, 'b'));
    assert(tty.editor.length == 2);
    assert(zx_tty_output_get(&tty) == 'a');
    assert(zx_tty_output_get(&tty) == 'b');
    assert(zx_tty_line_key(&tty, '\b'));
    assert(tty.editor.length == 1);
    assert(zx_tty_output_get(&tty) == '\b');
    assert(zx_tty_output_get(&tty) == ' ');
    assert(zx_tty_output_get(&tty) == '\b');
    assert(zx_tty_line_key(&tty, '\n'));
    assert(!tty.editor.active);
    assert(zx_tty_output_get(&tty) == '\r');
    assert(zx_tty_output_get(&tty) == '\n');

    tty.input_closed = 1;
    assert(!zx_tty_input_put(&tty, 'z'));
    assert(!zx_tty_output_write(&tty, (const unsigned char *)"z", 1));
    puts("TTY editor/queues: insert, edit, queues and echo passed");
    return 0;
}
