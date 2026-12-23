#include "zxos.h"

#define MC_MAX_ENTRIES ZX_SYS_DIR_MAX
#define MC_SCREEN_ROWS 27
#define MC_LINE_WIDTH 100
#define MC_PANEL_COLUMNS 50
#define MC_SEPARATOR_COLUMN 49

#define MC_BLACK 0
#define MC_BLUE 1
#define MC_CYAN 13
#define MC_YELLOW 14
#define MC_WHITE 15
#define MC_BRIGHT_BLUE 9
#define MC_ATTR(foreground, background) ((foreground) | ((background) << 4))
#define MC_STATE_MAGIC 0x5a58464du

typedef struct {
    char path[64];
    zx_dir_entry entries[MC_MAX_ENTRIES];
    int count;
    int selected;
    int first_visible;
} mc_panel;

typedef struct {
    unsigned int magic;
    int active_panel;
    int selected[2];
    unsigned char marked[2][MC_MAX_ENTRIES];
    char paths[2][64];
} mc_session_state;

static mc_panel panels[2];
static unsigned char marked[2][MC_MAX_ENTRIES];
static int active_panel;
static char status_line[64] = "ARROWS MOVE  TAB SWITCH  ENTER OPEN  F3 VIEW";
static char file_buffer[ZX_SYS_READ_MAX];
static unsigned int draw_row;

static int is_basic_file(const zx_dir_entry *entry);
static int is_tap_file(const zx_dir_entry *entry);
static int is_snapshot_file(const zx_dir_entry *entry);
static int is_screen_file(const zx_dir_entry *entry);
static int is_rom_file(const zx_dir_entry *entry);
static int is_audio_file(const zx_dir_entry *entry);
static int is_wav_file(const zx_dir_entry *entry);
static int is_ogg_file(const zx_dir_entry *entry);
static int is_key(int key, char upper, char lower);
static void copy_text(char *target, const char *source, unsigned int capacity);

static int save_session_state(void) {
    mc_session_state state;
    state.magic = MC_STATE_MAGIC;
    state.active_panel = active_panel;
    for (unsigned int panel = 0; panel < 2; ++panel) {
        state.selected[panel] = panels[panel].selected;
        for (unsigned int i = 0; i < MC_MAX_ENTRIES; ++i)
            state.marked[panel][i] = marked[panel][i];
        copy_text(state.paths[panel], panels[panel].path, sizeof(state.paths[panel]));
    }
    return zx_file_manager_save(&state, sizeof(state));
}

static unsigned int text_length(const char *text) {
    unsigned int length = 0;
    while (text[length]) ++length;
    return length;
}

static void copy_text(char *target, const char *source, unsigned int capacity) {
    unsigned int i = 0;
    while (source[i] && i + 1 < capacity) {
        target[i] = source[i];
        ++i;
    }
    target[i] = '\0';
}

static void set_status(const char *text) {
    copy_text(status_line, text, sizeof(status_line));
}

static void emit_line(const char *line, unsigned int length, int ink, int paper) {
    if (zx_console_draw_at(0, draw_row++, line, length,
                           (unsigned int)MC_ATTR(ink, paper)) < 0) zx_exit();
}

static void blank_line(char line[MC_LINE_WIDTH + 1]) {
    for (unsigned int i = 0; i < MC_LINE_WIDTH; ++i) line[i] = ' ';
    line[MC_LINE_WIDTH] = '\0';
    line[MC_SEPARATOR_COLUMN] = '|';
}

static void set_line_text(char line[MC_LINE_WIDTH + 1], unsigned int offset,
                          const char *text, unsigned int limit) {
    unsigned int i = 0;
    while (text[i] && i < limit && offset + i < MC_LINE_WIDTH) {
        line[offset + i] = text[i];
        ++i;
    }
}

static int reload_panel(mc_panel *panel) {
    panel->count = zx_list_directory(panel->path, panel->entries, MC_MAX_ENTRIES);
    if (panel->count < 0) {
        panel->count = 0;
        panel->selected = 0;
        panel->first_visible = 0;
        set_status("DIRECTORY READ FAILED");
        return 0;
    }
    if (panel->selected >= panel->count)
        panel->selected = panel->count == 0 ? 0 : panel->count - 1;
    panel->first_visible = panel->selected >= MC_SCREEN_ROWS
        ? panel->selected - MC_SCREEN_ROWS + 1 : 0;
    return 1;
}

static void clear_marks(mc_panel *panel) {
    unsigned int panel_index = panel == &panels[1] ? 1u : 0u;
    for (unsigned int i = 0; i < MC_MAX_ENTRIES; ++i) marked[panel_index][i] = 0;
}

static unsigned int marked_count(unsigned int panel_index) {
    unsigned int count = 0;
    for (int i = 0; i < panels[panel_index].count; ++i)
        if (marked[panel_index][i]) ++count;
    return count;
}

static void draw_mark_summary(char line[MC_LINE_WIDTH + 1]) {
    unsigned int left = marked_count(0), right = marked_count(1);
    blank_line(line);
    set_line_text(line, 0, "MARKS  L:", 9);
    line[9] = (char)('0' + ((left / 100) % 10));
    line[10] = (char)('0' + ((left / 10) % 10));
    line[11] = (char)('0' + (left % 10));
    set_line_text(line, 13, "R:", 2);
    line[15] = (char)('0' + ((right / 100) % 10));
    line[16] = (char)('0' + ((right / 10) % 10));
    line[17] = (char)('0' + (right % 10));
}

static void mark_current_file(int value) {
    mc_panel *panel = &panels[active_panel];
    if (panel->selected < 0 || panel->selected >= panel->count) {
        set_status("NO FILE SELECTED");
        return;
    }
    if (panel->entries[panel->selected].is_directory) {
        set_status("MARK FILES ONLY");
        return;
    }
    marked[active_panel][panel->selected] = (unsigned char)(value != 0);
    set_status(value ? "FILE MARKED" : "FILE UNMARKED");
}

static void mark_all_files(int invert) {
    mc_panel *panel = &panels[active_panel];
    for (int i = 0; i < panel->count; ++i) {
        if (panel->entries[i].is_directory) continue;
        marked[active_panel][i] = (unsigned char)(invert ? !marked[active_panel][i] : 1);
    }
    set_status(invert ? "FILE MARKS INVERTED" : "ALL FILES MARKED");
}

static void unmark_all_files(void) {
    clear_marks(&panels[active_panel]);
    set_status("FILE MARKS CLEARED");
}

static void draw_panel_path(char line[MC_LINE_WIDTH + 1], unsigned int offset,
                            const mc_panel *panel, unsigned int panel_number) {
    line[offset] = panel_number == 0 ? 'L' : 'R';
    line[offset + 1] = ':';
    set_line_text(line, offset + 2, panel->path, MC_PANEL_COLUMNS - 5);
}

static void draw_entry(char line[MC_LINE_WIDTH + 1], unsigned int offset,
                       const mc_panel *panel, unsigned int index, int active) {
    if (index >= (unsigned int)panel->count) return;
    const zx_dir_entry *entry = &panel->entries[index];
    unsigned int panel_index = panel == &panels[1] ? 1u : 0u;
    line[offset] = index == (unsigned int)panel->selected && active ? '>' :
        (marked[panel_index][index] ? '*' : ' ');
    line[offset + 1] = entry->is_directory ? '+' : ' ';
    unsigned int i = 0;
    while (entry->name[i] && i < 16) {
        line[offset + 2 + i] = entry->name[i];
        ++i;
    }
    const char *kind = entry->is_directory ? "DIR" :
        (is_basic_file(entry) ? "BASIC" :
         is_snapshot_file(entry) ? "SNAP" :
         is_screen_file(entry) ? "SCREEN" :
         is_rom_file(entry) ? "ROM" :
         is_audio_file(entry) ? "AUDIO" : "FILE");
    if (!entry->is_directory) {
        unsigned int name_length = text_length(entry->name);
        if (name_length >= 4 && entry->name[name_length - 1] == 'F' &&
            entry->name[name_length - 2] == 'L' && entry->name[name_length - 3] == 'E')
            kind = "APP";
    }
    set_line_text(line, offset + 34, kind, 6);
}

static void draw_screen(void) {
    char line[MC_LINE_WIDTH + 1];
    if (zx_console_clear() < 0) zx_exit();
    draw_row = 0;
    blank_line(line);
    set_line_text(line, 0, "ZXFM  FILE MANAGER", 18);
    set_line_text(line, 68, "FAT16  TWO PANELS", 20);
    emit_line(line, MC_LINE_WIDTH, MC_BLACK, MC_CYAN);

    blank_line(line);
    draw_panel_path(line, 0, &panels[0], 0);
    draw_panel_path(line, MC_PANEL_COLUMNS, &panels[1], 1);
    emit_line(line, MC_LINE_WIDTH, MC_WHITE, MC_BLUE);
    unsigned int path_row = draw_row - 1;
    unsigned int path_column = active_panel == 0 ? 0 : MC_PANEL_COLUMNS;
    const char *active_path = line + path_column;
    unsigned int active_length = 2 + text_length(panels[active_panel].path);
    if (active_length > MC_PANEL_COLUMNS - (active_panel == 0 ? 1u : 0u))
        active_length = MC_PANEL_COLUMNS - (active_panel == 0 ? 1u : 0u);
    if (zx_console_draw_at(path_column, path_row, active_path, active_length,
                           MC_ATTR(MC_BLACK, MC_YELLOW)) < 0) zx_exit();

    blank_line(line);
    set_line_text(line, 0, "NAME", 4);
    set_line_text(line, 34, "TYPE", 4);
    set_line_text(line, MC_PANEL_COLUMNS, "NAME", 4);
    set_line_text(line, MC_PANEL_COLUMNS + 34, "TYPE", 4);
    emit_line(line, MC_LINE_WIDTH, MC_CYAN, MC_BLUE);

    for (unsigned int row = 0; row < MC_SCREEN_ROWS; ++row) {
        blank_line(line);
        unsigned int left_index = (unsigned int)panels[0].first_visible + row;
        unsigned int right_index = (unsigned int)panels[1].first_visible + row;
        draw_entry(line, 0, &panels[0], left_index, active_panel == 0);
        draw_entry(line, MC_PANEL_COLUMNS, &panels[1], right_index, active_panel == 1);
        emit_line(line, MC_LINE_WIDTH, MC_WHITE, MC_BLUE);
        unsigned int screen_row = draw_row - 1;
        if (left_index < (unsigned int)panels[0].count &&
            panels[0].entries[left_index].is_directory) {
            const char *name = panels[0].entries[left_index].name;
            unsigned int length = text_length(name);
            if (length > 16) length = 16;
            if (zx_console_draw_at(2, screen_row, name, length,
                                   MC_ATTR(MC_CYAN, MC_BLUE)) < 0) zx_exit();
        }
        if (right_index < (unsigned int)panels[1].count &&
            panels[1].entries[right_index].is_directory) {
            const char *name = panels[1].entries[right_index].name;
            unsigned int length = text_length(name);
            if (length > 16) length = 16;
            if (zx_console_draw_at(MC_PANEL_COLUMNS + 2, screen_row, name, length,
                                   MC_ATTR(MC_CYAN, MC_BLUE)) < 0) zx_exit();
        }
        if (active_panel == 0 && left_index == (unsigned int)panels[0].selected) {
            if (zx_console_draw_at(0, screen_row, line, MC_SEPARATOR_COLUMN,
                                   MC_ATTR(MC_BLACK, MC_YELLOW)) < 0) zx_exit();
        } else if (active_panel == 1 && right_index == (unsigned int)panels[1].selected) {
            if (zx_console_draw_at(MC_PANEL_COLUMNS, screen_row,
                                   line + MC_PANEL_COLUMNS, MC_PANEL_COLUMNS,
                                   MC_ATTR(MC_BLACK, MC_YELLOW)) < 0) zx_exit();
        } else if (active_panel == 0 && right_index == (unsigned int)panels[1].selected) {
            if (zx_console_draw_at(MC_PANEL_COLUMNS, screen_row,
                                   line + MC_PANEL_COLUMNS, MC_PANEL_COLUMNS,
                                   MC_ATTR(MC_WHITE, MC_BRIGHT_BLUE)) < 0) zx_exit();
        } else if (active_panel == 1 && left_index == (unsigned int)panels[0].selected) {
            if (zx_console_draw_at(0, screen_row, line, MC_SEPARATOR_COLUMN,
                                   MC_ATTR(MC_WHITE, MC_BRIGHT_BLUE)) < 0) zx_exit();
        }
    }

    blank_line(line);
    set_line_text(line, 0, status_line, MC_LINE_WIDTH);
    emit_line(line, MC_LINE_WIDTH, MC_WHITE, MC_BRIGHT_BLUE);
    blank_line(line);
    draw_mark_summary(line);
    set_line_text(line, 20, "ITEMS:", 6);
    unsigned int count = panels[active_panel].count;
    line[27] = (char)('0' + ((count / 100) % 10));
    line[28] = (char)('0' + ((count / 10) % 10));
    line[29] = (char)('0' + (count % 10));
    emit_line(line, MC_LINE_WIDTH, MC_CYAN, MC_BLUE);
    blank_line(line);
    set_line_text(line, 0, "ARROWS MOVE  TAB PANEL  ENTER OPEN  BACKSPACE PARENT  R REFRESH", MC_LINE_WIDTH);
    emit_line(line, MC_LINE_WIDTH, MC_WHITE, MC_BLUE);
    blank_line(line);
    set_line_text(line, 0, "F2 REN  F3 VIEW  F4 EDIT  F5 COPY  F6 MOVE  F7 NEW  F8 DEL  F9 INFO  SPACE MARK  ESC QUIT", MC_LINE_WIDTH);
    emit_line(line, MC_LINE_WIDTH, MC_BLACK, MC_CYAN);
}

static void draw_modal_border(unsigned int row, int top) {
    char line[49];
    for (unsigned int i = 0; i < 48; ++i) line[i] = top ? '-' : ' ';
    line[0] = '+';
    line[47] = '+';
    line[48] = '\0';
    if (zx_console_draw_at(26, row, line, 48, MC_ATTR(MC_BLACK, MC_CYAN)) < 0)
        zx_exit();
}

static void draw_modal_row(unsigned int row, const char *text, int foreground,
                           int background) {
    char line[49];
    for (unsigned int i = 0; i < 48; ++i) line[i] = ' ';
    line[0] = '|';
    line[47] = '|';
    unsigned int i = 0;
    while (text[i] && i < 44) {
        line[i + 2] = text[i];
        ++i;
    }
    line[48] = '\0';
    if (zx_console_draw_at(26, row, line, 48,
                           MC_ATTR(foreground, background)) < 0) zx_exit();
}

static void draw_modal_input(const char *name, unsigned int length) {
    char line[49];
    for (unsigned int i = 0; i < 48; ++i) line[i] = ' ';
    line[0] = '|';
    line[47] = '|';
    const char label[] = "NAME: ";
    for (unsigned int i = 0; i < sizeof(label) - 1; ++i) line[i + 2] = label[i];
    for (unsigned int i = 0; i < length && i < 12; ++i) line[i + 8] = name[i];
    if (length < 12) line[length + 8] = '_';
    line[48] = '\0';
    if (zx_console_draw_at(26, 11, line, 48,
                           MC_ATTR(MC_WHITE, MC_BRIGHT_BLUE)) < 0) zx_exit();
}

static int read_item_name(const char *title, const char *action, char name[13]) {
    name[0] = '\0';
    draw_modal_border(8, 1);
    draw_modal_row(9, title, MC_WHITE, MC_BLUE);
    draw_modal_row(10, "", MC_WHITE, MC_BLUE);
    draw_modal_input(name, 0);
    draw_modal_row(12, action, MC_WHITE, MC_BLUE);
    draw_modal_border(13, 1);

    unsigned int length = 0;
    for (;;) {
        int key = zx_get_key();
        if (key == 0) {
            __asm__ __volatile__("pause");
            continue;
        }
        if (key == ZX_KEY_ESCAPE) return -1;
        if (key == '\n') {
            name[length] = '\0';
            return (int)length;
        }
        if (key == '\b') {
            if (length != 0) {
                name[--length] = '\0';
                draw_modal_input(name, length);
            }
            continue;
        }
        if (key < 32 || key > 126 || length >= 12) continue;
        char ch = (char)key;
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
        name[length++] = ch;
        name[length] = '\0';
        draw_modal_input(name, length);
    }
}

static int confirm_delete(const char *name) {
    draw_modal_border(8, 1);
    draw_modal_row(9, "DELETE SELECTED ITEM?", MC_WHITE, MC_BLUE);
    draw_modal_row(10, name, MC_YELLOW, MC_BLUE);
    draw_modal_row(11, "Y: DELETE", MC_WHITE, MC_BLUE);
    draw_modal_row(12, "N / ESC: CANCEL", MC_WHITE, MC_BLUE);
    draw_modal_border(13, 1);
    for (;;) {
        int key = zx_get_key();
        if (key == 0) {
            __asm__ __volatile__("pause");
            continue;
        }
        if (key == ZX_KEY_ESCAPE || is_key(key, 'N', 'n')) return 0;
        if (is_key(key, 'Y', 'y')) return 1;
    }
}

static void show_item_information(const mc_panel *panel) {
    if (panel->selected < 0 || panel->selected >= panel->count) {
        set_status("NO ITEM SELECTED");
        return;
    }
    const zx_dir_entry *entry = &panel->entries[panel->selected];
    const char *kind = entry->is_directory ? "DIRECTORY" :
                       is_basic_file(entry) ? "BASIC PROGRAM" :
                       is_snapshot_file(entry) ? "SPECTRUM SNAPSHOT" :
                       is_screen_file(entry) ? "SPECTRUM SCREEN" :
                       is_rom_file(entry) ? "SPECTRUM ROM" :
                       is_audio_file(entry) ? "PCM AUDIO FILE" : "FILE";
    if (!entry->is_directory) {
        unsigned int length = text_length(entry->name);
        if (length >= 4 && entry->name[length - 4] == '.' &&
            entry->name[length - 3] == 'E' && entry->name[length - 2] == 'L' &&
            entry->name[length - 1] == 'F') kind = "APPLICATION";
    }
    char size_text[32], reversed[12];
    unsigned int value = entry->size, digits = 0, length = 0;
    const char prefix[] = "SIZE: ";
    for (unsigned int i = 0; i < sizeof(prefix) - 1; ++i) size_text[length++] = prefix[i];
    do {
        reversed[digits++] = (char)('0' + value % 10);
        value /= 10;
    } while (value && digits < sizeof(reversed));
    while (digits) size_text[length++] = reversed[--digits];
    const char suffix[] = " BYTES";
    for (unsigned int i = 0; i < sizeof(suffix) - 1; ++i) size_text[length++] = suffix[i];
    size_text[length] = '\0';

    draw_modal_border(8, 1);
    draw_modal_row(9, "ITEM INFORMATION", MC_WHITE, MC_BLUE);
    draw_modal_row(10, entry->name, MC_YELLOW, MC_BLUE);
    char type_text[32] = "TYPE: ";
    unsigned int type_length = 6;
    for (unsigned int i = 0; kind[i] && type_length + 1 < sizeof(type_text); ++i)
        type_text[type_length++] = kind[i];
    type_text[type_length] = '\0';
    draw_modal_row(11, type_text, MC_WHITE, MC_BLUE);
    draw_modal_row(12, size_text, MC_WHITE, MC_BLUE);
    draw_modal_row(13, "ANY KEY TO CLOSE", MC_WHITE, MC_BLUE);
    draw_modal_border(14, 0);
    for (;;) {
        int key = zx_get_key();
        if (key != 0) break;
        __asm__ __volatile__("pause");
    }
}

static int make_child_path(char result[64], const char *parent, const char *name) {
    unsigned int length = text_length(parent);
    unsigned int name_length = text_length(name);
    while (name_length != 0 && name[name_length - 1] == '/') --name_length;
    if (length + name_length + (length > 1 ? 1u : 0u) >= 64) return 0;
    for (unsigned int i = 0; i < length; ++i) result[i] = parent[i];
    if (length > 1) result[length++] = '/';
    for (unsigned int i = 0; i < name_length; ++i) result[length++] = name[i];
    result[length] = '\0';
    return 1;
}

static void parent_directory(mc_panel *panel) {
    unsigned int length = text_length(panel->path);
    while (length > 1 && panel->path[length - 1] != '/') --length;
    if (length > 1) --length;
    panel->path[length] = '\0';
    panel->selected = panel->first_visible = 0;
    clear_marks(panel);
    (void)reload_panel(panel);
}

static void show_file(const mc_panel *panel) {
    if (panel->count <= 0 || panel->selected >= panel->count) return;
    const zx_dir_entry *entry = &panel->entries[panel->selected];
    if (entry->is_directory) return;
    char path[64];
    if (!make_child_path(path, panel->path, entry->name)) {
        set_status("PATH TOO LONG");
        return;
    }
    if (is_tap_file(entry) || is_snapshot_file(entry) ||
        is_screen_file(entry) || is_rom_file(entry) || is_audio_file(entry)) {
        const char *description = is_screen_file(entry) ?
            "BINARY ZX SPECTRUM 6912-BYTE SCREEN" :
            is_snapshot_file(entry) ? "BINARY ZX SPECTRUM SNA/Z80 SNAPSHOT" :
            is_rom_file(entry) ? "BINARY ZX SPECTRUM 48K/128K ROM" :
            is_audio_file(entry) ? "PCM AUDIO FILE (WAV/OGG)" :
            "BINARY ZX SPECTRUM CASSETTE IMAGE";
        const char *action = is_screen_file(entry) ?
            "ENTER IN FILE LIST DISPLAYS THIS SCREEN IN ZX48" :
            is_snapshot_file(entry) ? "ENTER IN FILE LIST RUNS THIS SNAPSHOT IN ZX48" :
            is_rom_file(entry) ? "ENTER IN FILE LIST BOOTS THIS ROM IN ZX48" :
            is_audio_file(entry) ? (is_wav_file(entry) ?
                "ENTER IN FILE LIST PLAYS THIS WAV IN PLAYWAV" :
                "ENTER IN FILE LIST PLAYS THIS OGG IN PLAYWAV") :
            "ENTER: ZX48 ROM LOADER; F4: NATIVE BASIC";
        static const char prompt[] = "PRESS ANY KEY TO RETURN";
        char line[MC_LINE_WIDTH + 1];
        if (zx_console_clear() < 0) zx_exit();
        draw_row = 0;
        blank_line(line);
        set_line_text(line, 0, entry->name, MC_LINE_WIDTH);
        emit_line(line, MC_LINE_WIDTH, MC_BLACK, MC_CYAN);
        blank_line(line);
        set_line_text(line, 0, description, MC_LINE_WIDTH);
        emit_line(line, MC_LINE_WIDTH, MC_WHITE, MC_BLUE);
        blank_line(line);
        set_line_text(line, 0, action, MC_LINE_WIDTH);
        emit_line(line, MC_LINE_WIDTH, MC_WHITE, MC_BLUE);
        blank_line(line);
        set_line_text(line, 0, prompt, MC_LINE_WIDTH);
        emit_line(line, MC_LINE_WIDTH, MC_WHITE, MC_BRIGHT_BLUE);
        while (zx_get_key() == 0) __asm__ __volatile__("pause");
        return;
    }
    int size = zx_read_file(path, file_buffer, sizeof(file_buffer));
    if (size < 0) {
        set_status("FILE READ FAILED");
        return;
    }

    static const char prompt[] = "FILE VIEW - PRESS ANY KEY";
    char line[MC_LINE_WIDTH + 1];
    if (zx_console_clear() < 0) zx_exit();
    draw_row = 0;
    blank_line(line);
    set_line_text(line, 0, entry->name, MC_LINE_WIDTH);
    emit_line(line, MC_LINE_WIDTH, MC_BLACK, MC_CYAN);
    blank_line(line);
    set_line_text(line, 0, prompt, MC_LINE_WIDTH);
    emit_line(line, MC_LINE_WIDTH, MC_WHITE, MC_BRIGHT_BLUE);

    unsigned int offset = 0;
    for (unsigned int rows = 0; rows < 19 && offset < (unsigned int)size; ++rows) {
        blank_line(line);
        unsigned int length = 0;
        while (offset < (unsigned int)size && file_buffer[offset] != '\n' &&
               length < MC_LINE_WIDTH - 1) {
            char ch = file_buffer[offset++];
            if (ch == '\r') continue;
            line[length++] = ch >= 32 && ch <= 126 ? ch : '.';
        }
        if (offset < (unsigned int)size && file_buffer[offset] == '\n') ++offset;
        emit_line(line, MC_LINE_WIDTH, MC_WHITE, MC_BLUE);
    }
    while (zx_get_key() == 0) __asm__ __volatile__("pause");
}

static void activate_selection(mc_panel *panel) {
    if (panel->count <= 0 || panel->selected >= panel->count) return;
    const zx_dir_entry *entry = &panel->entries[panel->selected];
    if (!entry->is_directory) {
        show_file(panel);
        return;
    }
    char child[64];
    if (!make_child_path(child, panel->path, entry->name)) {
        set_status("PATH TOO LONG");
        return;
    }
    copy_text(panel->path, child, sizeof(panel->path));
    panel->selected = panel->first_visible = 0;
    clear_marks(panel);
    (void)reload_panel(panel);
}

static int is_key(int key, char upper, char lower) {
    return key == upper || key == lower;
}

static int selected_path(char result[64], const mc_panel *panel) {
    if (panel->selected < 0 || panel->selected >= panel->count ||
        panel->entries[panel->selected].is_directory) return 0;
    return make_child_path(result, panel->path, panel->entries[panel->selected].name);
}

static unsigned int append_number(char *buffer, unsigned int offset, unsigned int value) {
    char digits[3];
    unsigned int count = 0;
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value && count < sizeof(digits));
    while (count) buffer[offset++] = digits[--count];
    return offset;
}

static void set_transfer_status(int move, unsigned int completed, unsigned int failed) {
    char text[64];
    unsigned int offset = 0;
    const char *prefix = move ? "MOVE " : "COPY ";
    while (*prefix) text[offset++] = *prefix++;
    offset = append_number(text, offset, completed);
    const char *middle = " OK, ";
    while (*middle) text[offset++] = *middle++;
    offset = append_number(text, offset, failed);
    const char *suffix = " FAILED";
    while (*suffix) text[offset++] = *suffix++;
    text[offset] = '\0';
    set_status(text);
}

static int is_basic_file(const zx_dir_entry *entry) {
    unsigned int length = text_length(entry->name);
    return length >= 4 && entry->name[length - 4] == '.' &&
           entry->name[length - 3] == 'B' && entry->name[length - 2] == 'A' &&
           entry->name[length - 1] == 'S';
}

static int is_tap_file(const zx_dir_entry *entry) {
    unsigned int length = text_length(entry->name);
    return length >= 4 && entry->name[length - 4] == '.' &&
           entry->name[length - 3] == 'T' && entry->name[length - 2] == 'A' &&
           entry->name[length - 1] == 'P';
}

static int is_snapshot_file(const zx_dir_entry *entry) {
    unsigned int length = text_length(entry->name);
    return length >= 4 && entry->name[length - 4] == '.' &&
        ((entry->name[length - 3] == 'S' && entry->name[length - 2] == 'N' &&
          entry->name[length - 1] == 'A') ||
         (entry->name[length - 3] == 'Z' && entry->name[length - 2] == '8' &&
          entry->name[length - 1] == '0'));
}

static int is_screen_file(const zx_dir_entry *entry) {
    unsigned int length = text_length(entry->name);
    return length >= 4 && entry->name[length - 4] == '.' &&
           entry->name[length - 3] == 'S' && entry->name[length - 2] == 'C' &&
           entry->name[length - 1] == 'R';
}

static int is_rom_file(const zx_dir_entry *entry) {
    unsigned int length = text_length(entry->name);
    return length >= 4 && entry->name[length - 4] == '.' &&
           entry->name[length - 3] == 'R' && entry->name[length - 2] == 'O' &&
           entry->name[length - 1] == 'M';
}

static int is_audio_file(const zx_dir_entry *entry) {
    unsigned int length = text_length(entry->name);
    if (length < 4 || entry->name[length - 4] != '.') return 0;
    return (entry->name[length - 3] == 'W' && entry->name[length - 2] == 'A' &&
            entry->name[length - 1] == 'V') ||
           (entry->name[length - 3] == 'O' && entry->name[length - 2] == 'G' &&
            entry->name[length - 1] == 'G');
}

static int is_wav_file(const zx_dir_entry *entry) {
    unsigned int length = text_length(entry->name);
    return length >= 4 && entry->name[length - 4] == '.' &&
           entry->name[length - 3] == 'W' && entry->name[length - 2] == 'A' &&
           entry->name[length - 1] == 'V';
}

static int is_ogg_file(const zx_dir_entry *entry) {
    unsigned int length = text_length(entry->name);
    return length >= 4 && entry->name[length - 4] == '.' &&
           entry->name[length - 3] == 'O' && entry->name[length - 2] == 'G' &&
           entry->name[length - 1] == 'G';
}

static int is_loadable_basic_file(const zx_dir_entry *entry) {
    return is_basic_file(entry) || is_tap_file(entry);
}

static void open_basic(const mc_panel *panel) {
    char path[64];
    if (panel->selected < 0 || panel->selected >= panel->count ||
        panel->entries[panel->selected].is_directory ||
        !is_loadable_basic_file(&panel->entries[panel->selected]) ||
        !selected_path(path, panel)) {
        set_status("SELECT A BAS OR TAP PROGRAM");
        return;
    }
    if (save_session_state() < 0) {
        set_status("CANNOT SAVE FILE MANAGER STATE");
        return;
    }
    if (zx_basic_open(path) < 0) {
        set_status("CANNOT OPEN BASIC FILE");
        return;
    }
    zx_exit();
}

static void open_spectrum_file(const mc_panel *panel) {
    char path[64];
    if (!selected_path(path, panel) ||
        (!is_snapshot_file(&panel->entries[panel->selected]) &&
         !is_screen_file(&panel->entries[panel->selected]) &&
         !is_tap_file(&panel->entries[panel->selected]) &&
         !is_rom_file(&panel->entries[panel->selected]))) {
        set_status("SELECT A TAP, SNA, Z80, SCR OR ROM FILE");
        return;
    }
    if (is_screen_file(&panel->entries[panel->selected]) &&
        panel->entries[panel->selected].size != 6912) {
        set_status("SCR SCREEN MUST BE EXACTLY 6912 BYTES");
        return;
    }
    if (is_rom_file(&panel->entries[panel->selected]) &&
        panel->entries[panel->selected].size != 16384 &&
        panel->entries[panel->selected].size != 32768) {
        set_status("ROM MUST BE 16384 OR 32768 BYTES");
        return;
    }
    if (!is_tap_file(&panel->entries[panel->selected]) &&
        panel->entries[panel->selected].size > ZX_SYS_READ_MAX) {
        set_status("SPECTRUM FILE EXCEEDS 256 KIB LIMIT");
        return;
    }
    if (save_session_state() < 0) {
        set_status("CANNOT SAVE FILE MANAGER STATE");
        return;
    }
    if (zx_spectrum_open(path) < 0) {
        set_status("CANNOT OPEN SPECTRUM FILE");
        return;
    }
    zx_exit();
}

static void open_playwav(const mc_panel *panel) {
    char path[64];
    if (panel->selected < 0 || panel->selected >= panel->count ||
        panel->entries[panel->selected].is_directory ||
        (!is_wav_file(&panel->entries[panel->selected]) &&
         !is_ogg_file(&panel->entries[panel->selected])) ||
        !selected_path(path, panel)) {
        set_status("SELECT A WAV OR OGG FILE");
        return;
    }
    if (save_session_state() < 0) {
        set_status("CANNOT SAVE FILE MANAGER STATE");
        return;
    }
    if (zx_playwav_open(path) < 0) {
        set_status("CANNOT OPEN AUDIO FILE");
        return;
    }
    zx_exit();
}

static void copy_or_move(int move) {
    mc_panel *source_panel = &panels[active_panel];
    mc_panel *target_panel = &panels[active_panel ^ 1];
    unsigned int marked_total = marked_count((unsigned int)active_panel);
    unsigned int completed = 0, failed = 0;
    if (marked_total != 0) {
        for (int i = 0; i < source_panel->count; ++i) {
            if (!marked[active_panel][i]) continue;
            char source[64], destination[64];
            if (source_panel->entries[i].is_directory ||
                !make_child_path(source, source_panel->path, source_panel->entries[i].name) ||
                !make_child_path(destination, target_panel->path, source_panel->entries[i].name)) {
                ++failed;
                continue;
            }
            int result = move ? zx_move_file(source, destination)
                             : zx_copy_file(source, destination);
            if (result < 0) ++failed;
            else ++completed;
        }
    } else {
        char source[64], destination[64];
        if (!selected_path(source, source_panel) ||
            !make_child_path(destination, target_panel->path,
                             source_panel->entries[source_panel->selected].name)) {
            set_status("SELECT A FILE AND DESTINATION PANEL");
            return;
        }
        int result = move ? zx_move_file(source, destination)
                          : zx_copy_file(source, destination);
        if (result < 0) failed = 1;
        else completed = 1;
    }
    if (completed == 0 && failed == 0) {
        set_status("NO FILES TO TRANSFER");
        return;
    }
    (void)reload_panel(target_panel);
    clear_marks(source_panel);
    clear_marks(target_panel);
    if (move && completed != 0) (void)reload_panel(source_panel);
    set_transfer_status(move, completed, failed);
}

static int panel_is_vdisk(const mc_panel *panel) {
    const char *path = panel->path;
    if (path[0] == '/' && (path[1] == 'M' || path[1] == 'm') &&
        (path[2] == 'N' || path[2] == 'n') && (path[3] == 'T' || path[3] == 't') &&
        path[4] == '/' && (path[5] == 'V' || path[5] == 'v') &&
        (path[6] == 'D' || path[6] == 'd') && (path[7] == 'I' || path[7] == 'i') &&
        (path[8] == 'S' || path[8] == 's') && (path[9] == 'K' || path[9] == 'k') &&
        (path[10] == '\0' || path[10] == '/')) return 1;
    char v = path[1], d = path[2], i = path[3], s = path[4], k = path[5];
    if (v >= 'a' && v <= 'z') v = (char)(v - 'a' + 'A');
    if (d >= 'a' && d <= 'z') d = (char)(d - 'a' + 'A');
    if (i >= 'a' && i <= 'z') i = (char)(i - 'a' + 'A');
    if (s >= 'a' && s <= 'z') s = (char)(s - 'a' + 'A');
    if (k >= 'a' && k <= 'z') k = (char)(k - 'a' + 'A');
    return path[0] == '/' && v == 'V' && d == 'D' && i == 'I' && s == 'S' && k == 'K' &&
           (path[6] == '\0' || path[6] == '/');
}

static void create_directory(mc_panel *panel) {
    char name[13], path[64];
    if (panel_is_vdisk(panel)) {
        set_status("VDISK IS READ ONLY");
        return;
    }
    int length = read_item_name("CREATE DIRECTORY", "8.3 NAME   ENTER CREATE   ESC CANCEL", name);
    if (length <= 0) {
        set_status("MKDIR CANCELLED");
        return;
    }
    if (!make_child_path(path, panel->path, name)) {
        set_status("DIRECTORY NAME TOO LONG");
        return;
    }
    if (zx_make_directory(path) < 0) {
        set_status("MKDIR FAILED - CHECK NAME OR SPACE");
        return;
    }
    clear_marks(panel);
    (void)reload_panel(panel);
    set_status("DIRECTORY CREATED");
}

static void rename_selection(mc_panel *panel) {
    if (panel->selected < 0 || panel->selected >= panel->count) {
        set_status("NO ITEM SELECTED");
        return;
    }
    if (panel_is_vdisk(panel)) {
        set_status("VDISK IS READ ONLY");
        return;
    }
    const zx_dir_entry *entry = &panel->entries[panel->selected];
    char source[64], destination[64], name[13];
    if (!make_child_path(source, panel->path, entry->name)) {
        set_status("PATH TOO LONG");
        return;
    }
    int length = read_item_name("RENAME ITEM", "8.3 NAME   ENTER RENAME   ESC CANCEL", name);
    if (length <= 0) {
        set_status("RENAME CANCELLED");
        return;
    }
    if (!make_child_path(destination, panel->path, name)) {
        set_status("PATH TOO LONG");
        return;
    }
    if (zx_rename_path(source, destination) < 0) {
        set_status("RENAME FAILED - NAME EXISTS OR INVALID");
        return;
    }
    clear_marks(panel);
    (void)reload_panel(panel);
    set_status("ITEM RENAMED");
}

static void delete_selection(mc_panel *panel) {
    if (panel->selected < 0 || panel->selected >= panel->count) {
        set_status("NO ITEM SELECTED");
        return;
    }
    if (panel_is_vdisk(panel)) {
        set_status("VDISK IS READ ONLY");
        return;
    }
    const zx_dir_entry *entry = &panel->entries[panel->selected];
    char path[64];
    if (!make_child_path(path, panel->path, entry->name)) {
        set_status("PATH TOO LONG");
        return;
    }
    if (!confirm_delete(entry->name)) {
        set_status("DELETE CANCELLED");
        return;
    }
    if (zx_delete_path(path) < 0) {
        set_status("DELETE FAILED - DIR NOT EMPTY OR READ ONLY");
        return;
    }
    clear_marks(panel);
    (void)reload_panel(panel);
    set_status("ITEM DELETED");
}

void zx_main(void) {
    mc_session_state state;
    int restored = zx_file_manager_restore(&state, sizeof(state));
    if (restored == (int)sizeof(state) && state.magic == MC_STATE_MAGIC &&
        (state.active_panel == 0 || state.active_panel == 1) &&
        state.paths[0][0] != '\0' && state.paths[1][0] != '\0') {
        active_panel = state.active_panel;
        for (unsigned int panel = 0; panel < 2; ++panel) {
            copy_text(panels[panel].path, state.paths[panel], sizeof(panels[panel].path));
            panels[panel].selected = state.selected[panel];
        }
        (void)reload_panel(&panels[0]);
        (void)reload_panel(&panels[1]);
        for (unsigned int panel = 0; panel < 2; ++panel)
            for (unsigned int i = 0; i < MC_MAX_ENTRIES; ++i)
                marked[panel][i] = state.marked[panel][i];
        set_status("RETURNED FROM PROGRAM");
    } else {
        if (zx_getcwd(panels[0].path, sizeof(panels[0].path)) < 0 ||
            (panels[0].path[0] == '/' && panels[0].path[1] == '\0'))
            copy_text(panels[0].path, "/HOME", sizeof(panels[0].path));
        copy_text(panels[1].path, "/MNT", sizeof(panels[1].path));
        (void)reload_panel(&panels[0]);
        (void)reload_panel(&panels[1]);
    }

    draw_screen();
    for (;;) {
        int key = zx_get_key();
        if (key == 0) {
            __asm__ __volatile__("pause");
            continue;
        }
        mc_panel *panel = &panels[active_panel];
        if (key == ZX_KEY_ESCAPE) zx_exit();
        if (key == '\t') {
            active_panel ^= 1;
            set_status("ACTIVE PANEL SWITCHED");
        } else if (key == ZX_KEY_UP) {
            if (panel->selected > 0) --panel->selected;
            if (panel->selected < panel->first_visible) --panel->first_visible;
        } else if (key == ZX_KEY_DOWN) {
            if (panel->selected + 1 < panel->count) ++panel->selected;
            if (panel->selected >= panel->first_visible + MC_SCREEN_ROWS)
                ++panel->first_visible;
        } else if (key == '\b') {
            parent_directory(panel);
        } else if (key == ' ') {
            mark_current_file(!marked[active_panel][panel->selected]);
        } else if (is_key(key, 'A', 'a')) {
            mark_all_files(0);
        } else if (is_key(key, 'I', 'i')) {
            mark_all_files(1);
        } else if (is_key(key, 'U', 'u')) {
            unmark_all_files();
        } else if (key == '\n') {
            if (panel->selected >= 0 && panel->selected < panel->count &&
                !panel->entries[panel->selected].is_directory &&
                is_basic_file(&panel->entries[panel->selected])) open_basic(panel);
            else if (panel->selected >= 0 && panel->selected < panel->count &&
                     !panel->entries[panel->selected].is_directory &&
                     (is_snapshot_file(&panel->entries[panel->selected]) ||
                      is_tap_file(&panel->entries[panel->selected]) ||
                      is_screen_file(&panel->entries[panel->selected]) ||
                      is_rom_file(&panel->entries[panel->selected])))
                open_spectrum_file(panel);
            else if (panel->selected >= 0 && panel->selected < panel->count &&
                     !panel->entries[panel->selected].is_directory &&
                     is_audio_file(&panel->entries[panel->selected])) {
                open_playwav(panel);
            }
            else activate_selection(panel);
        } else if (key == ZX_KEY_F3) {
            show_file(panel);
        } else if (key == ZX_KEY_F2) {
            rename_selection(panel);
        } else if (key == ZX_KEY_F4) {
            open_basic(panel);
        } else if (key == ZX_KEY_F5) {
            copy_or_move(0);
        } else if (key == ZX_KEY_F6) {
            copy_or_move(1);
        } else if (key == ZX_KEY_F7) {
            create_directory(panel);
        } else if (key == ZX_KEY_F8) {
            delete_selection(panel);
        } else if (key == ZX_KEY_F9) {
            show_item_information(panel);
        } else if (is_key(key, 'V', 'v')) {
            show_file(panel);
        } else if (is_key(key, 'R', 'r')) {
            clear_marks(panel);
            (void)reload_panel(panel);
            set_status("DIRECTORY REFRESHED");
        } else {
            continue;
        }
        draw_screen();
    }
}
