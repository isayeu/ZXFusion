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
#define MC_GREEN 4
#define MC_ATTR(foreground, background) ((foreground) | ((background) << 4))
#define MC_STATE_MAGIC 0x5a58464du
#define MC_DISK_STATE_PATH "/HOME/ZXFM.STA"
#define MC_DISK_STATE_MAGIC 0x5a584644u
#define MC_DISK_STATE_VERSION 1u

typedef struct {
    char path[256];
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

typedef struct {
    unsigned int magic;
    unsigned int version;
    int active_panel;
    char paths[2][64];
    char selected_names[2][16];
    unsigned int marked_count[2];
    char marked_names[2][MC_MAX_ENTRIES][16];
} mc_disk_state;

static mc_panel panels[2];
static unsigned char marked[2][MC_MAX_ENTRIES];
static mc_disk_state disk_state;
static int active_panel;
static char status_line[64] = "ARROWS MOVE  TAB SWITCH  ENTER OPEN  F3 VIEW";
static char file_buffer[ZX_SYS_READ_LARGE_MAX];
static unsigned int draw_row;

static int is_basic_file(const zx_dir_entry *entry);
static int is_tap_file(const zx_dir_entry *entry);
static int is_snapshot_file(const zx_dir_entry *entry);
static int is_screen_file(const zx_dir_entry *entry);
static int is_rom_file(const zx_dir_entry *entry);
static int is_disk_file(const zx_dir_entry *entry);
static int is_audio_file(const zx_dir_entry *entry);
static int is_stc_file(const zx_dir_entry *entry);
static int is_wav_file(const zx_dir_entry *entry);
static int is_ogg_file(const zx_dir_entry *entry);
static int is_elf_file(const zx_dir_entry *entry);
static int is_key(int key, char upper, char lower);
static void copy_text(char *target, const char *source, unsigned int capacity);
static int make_child_path(char result[64], const char *parent, const char *name);
static int panel_is_vdisk(const mc_panel *panel);
static int save_disk_state(void);
static int load_disk_state(void);
static void run_elf(const mc_panel *panel);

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
    int saved = zx_file_manager_save(&state, sizeof(state));
    (void)save_disk_state();
    return saved;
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

static int text_equal_ci(const char *left, const char *right) {
    unsigned int i = 0;
    while (left[i] && right[i]) {
        char a = left[i], b = right[i];
        if (a >= 'a' && a <= 'z') a = (char)(a - ('a' - 'A'));
        if (b >= 'a' && b <= 'z') b = (char)(b - ('a' - 'A'));
        if (a != b) return 0;
        ++i;
    }
    return left[i] == right[i];
}

static int path_is_home(const char *path) {
    return text_equal_ci(path, "/HOME");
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
    if (path_is_home(panel->path)) {
        int out = 0;
        for (int i = 0; i < panel->count; ++i) {
            if (!panel->entries[i].is_directory &&
                text_equal_ci(panel->entries[i].name, "ZXFM.STA")) continue;
            if (out != i) panel->entries[out] = panel->entries[i];
            ++out;
        }
        panel->count = out;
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

static int disk_text_valid(const char *text, unsigned int capacity) {
    for (unsigned int i = 0; i < capacity; ++i)
        if (!text[i]) return 1;
    return 0;
}

static int disk_name_equals(const char *left, const char *right) {
    unsigned int i = 0;
    while (left[i] && right[i]) {
        if (left[i] != right[i]) return 0;
        ++i;
    }
    return left[i] == right[i];
}

static int save_disk_state(void) {
    for (unsigned int i = 0; i < sizeof(disk_state); ++i)
        ((unsigned char *)&disk_state)[i] = 0;
    disk_state.magic = MC_DISK_STATE_MAGIC;
    disk_state.version = MC_DISK_STATE_VERSION;
    disk_state.active_panel = active_panel;
    for (unsigned int panel = 0; panel < 2; ++panel) {
        copy_text(disk_state.paths[panel], panels[panel].path,
                  sizeof(disk_state.paths[panel]));
        if (panels[panel].selected >= 0 &&
            panels[panel].selected < panels[panel].count) {
            copy_text(disk_state.selected_names[panel],
                      panels[panel].entries[panels[panel].selected].name,
                      sizeof(disk_state.selected_names[panel]));
        }
        unsigned int count = 0;
        for (int index = 0; index < panels[panel].count &&
                            count < MC_MAX_ENTRIES; ++index) {
            if (!marked[panel][index] ||
                panels[panel].entries[index].is_directory) continue;
            copy_text(disk_state.marked_names[panel][count],
                      panels[panel].entries[index].name,
                      sizeof(disk_state.marked_names[panel][count]));
            ++count;
        }
        disk_state.marked_count[panel] = count;
    }
    int fd = zx_file_open(MC_DISK_STATE_PATH,
        ZX_O_WRITE | ZX_O_CREATE | ZX_O_TRUNC);
    if (fd < 0) return 0;
    int written = zx_file_write(fd, &disk_state,
                                (unsigned int)sizeof(disk_state));
    (void)zx_file_close(fd);
    return written == (int)sizeof(disk_state);
}

static int load_disk_state(void) {
    int fd = zx_file_open(MC_DISK_STATE_PATH, ZX_O_READ);
    if (fd < 0) return 0;
    int amount = zx_file_read(fd, &disk_state,
                              (unsigned int)sizeof(disk_state));
    (void)zx_file_close(fd);
    if (amount != (int)sizeof(disk_state)) return 0;
    if (disk_state.magic != MC_DISK_STATE_MAGIC ||
        disk_state.version != MC_DISK_STATE_VERSION ||
        (disk_state.active_panel != 0 && disk_state.active_panel != 1))
        return 0;
    zx_dir_entry probe[1];
    for (unsigned int panel = 0; panel < 2; ++panel) {
        if (!disk_text_valid(disk_state.paths[panel],
                             sizeof(disk_state.paths[panel])) ||
            disk_state.paths[panel][0] != '/' ||
            zx_list_directory(disk_state.paths[panel], probe, 1) < 0)
            return 0;
        if (!disk_text_valid(disk_state.selected_names[panel],
                             sizeof(disk_state.selected_names[panel])))
            return 0;
        if (disk_state.marked_count[panel] > MC_MAX_ENTRIES) return 0;
        for (unsigned int mark = 0;
             mark < disk_state.marked_count[panel]; ++mark) {
            if (!disk_text_valid(disk_state.marked_names[panel][mark],
                                 sizeof(disk_state.marked_names[panel][mark])) ||
                !disk_state.marked_names[panel][mark][0])
                return 0;
        }
    }
    active_panel = disk_state.active_panel;
    for (unsigned int panel = 0; panel < 2; ++panel) {
        copy_text(panels[panel].path, disk_state.paths[panel],
                  sizeof(panels[panel].path));
        panels[panel].selected = 0;
        panels[panel].first_visible = 0;
        clear_marks(&panels[panel]);
    }
    if (!reload_panel(&panels[0]) || !reload_panel(&panels[1])) return 0;
    for (unsigned int panel = 0; panel < 2; ++panel) {
        unsigned int selected = 0;
        if (disk_state.selected_names[panel][0]) {
            for (int index = 0; index < panels[panel].count; ++index) {
                if (disk_name_equals(panels[panel].entries[index].name,
                                     disk_state.selected_names[panel])) {
                    selected = (unsigned int)index;
                    break;
                }
            }
        }
        panels[panel].selected = (int)selected;
        panels[panel].first_visible = selected >= MC_SCREEN_ROWS ?
            (int)(selected - MC_SCREEN_ROWS + 1) : 0;
        for (int index = 0; index < panels[panel].count; ++index) {
            if (panels[panel].entries[index].is_directory) continue;
            for (unsigned int mark = 0;
                 mark < disk_state.marked_count[panel]; ++mark) {
                if (disk_name_equals(panels[panel].entries[index].name,
                                     disk_state.marked_names[panel][mark])) {
                    marked[panel][index] = 1;
                    break;
                }
            }
        }
    }
    return 1;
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
         is_disk_file(entry) ? "DISK" :
         is_audio_file(entry) ? "AUDIO" :
         is_stc_file(entry) ? "STC" : "FILE");
    if (!entry->is_directory && is_elf_file(entry)) kind = "APP";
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
    set_line_text(line, 0, "F2 REN F3 VIEW F4 EDIT F5 COPY F6 MOVE F7 NEW F8 DEL F9 INFO F10 MENU SPACE MARK ESC QUIT", MC_LINE_WIDTH);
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

static int confirm_delete(const char *name, int directory) {
    draw_modal_border(8, 1);
    draw_modal_row(9, directory ? "DELETE DIRECTORY AND CONTENTS?" :
                                  "DELETE SELECTED ITEM?", MC_WHITE, MC_BLUE);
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

static int confirm_overwrite(const char *name) {
    draw_modal_border(8, 1);
    draw_modal_row(9, "OVERWRITE EXISTING FILE?", MC_WHITE, MC_BLUE);
    draw_modal_row(10, name, MC_YELLOW, MC_BLUE);
    draw_modal_row(11, "Y: OVERWRITE", MC_WHITE, MC_BLUE);
    draw_modal_row(12, "N / ESC: SKIP", MC_WHITE, MC_BLUE);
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

#define MC_TREE_DEPTH 16
static zx_dir_entry directory_entries[MC_MAX_ENTRIES];

static int same_text(const char *left, const char *right) {
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static int same_path(const char *left, const char *right) {
    while (*left && *right) {
        char a = *left++, b = *right++;
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a != b) return 0;
    }
    return *left == *right;
}

static int panel_entry_index(const mc_panel *panel, const char *name) {
    for (int i = 0; i < panel->count; ++i)
        if (same_text(panel->entries[i].name, name)) return i;
    return -1;
}

static void transfer_one(int move, const char *source, const char *destination,
                         const char *name, const mc_panel *target_panel,
                         unsigned int *completed, unsigned int *failed,
                         unsigned int *skipped) {
    if (same_path(source, destination)) {
        ++*failed;
        return;
    }
    int destination_index = panel_entry_index(target_panel, name);
    if (destination_index >= 0) {
        if (target_panel->entries[destination_index].is_directory) {
            ++*failed;
            return;
        }
        if (!confirm_overwrite(name)) {
            ++*skipped;
            return;
        }
        if (zx_delete_path(destination) < 0) {
            ++*failed;
            return;
        }
    }
    int result = move ? zx_move_file(source, destination)
                      : zx_copy_file(source, destination);
    if (result < 0) ++*failed;
    else ++*completed;
}

static int delete_directory_tree(const char *path, unsigned int depth) {
    if (depth >= MC_TREE_DEPTH) return 0;
    for (;;) {
        int count = zx_list_directory(path, directory_entries, MC_MAX_ENTRIES);
        if (count < 0) return 0;
        if (count == 0) break;
        char child[256];
        if (!make_child_path(child, path, directory_entries[0].name)) return 0;
        if (directory_entries[0].is_directory) {
            if (!delete_directory_tree(child, depth + 1u)) return 0;
        } else if (zx_delete_path(child) < 0) {
            return 0;
        }
    }
    return zx_delete_path(path) >= 0;
}

static int directory_tree_size(const char *path, unsigned int depth,
                               unsigned int *total) {
    if (depth >= MC_TREE_DEPTH) return 0;
    char last[16];
    last[0] = '\0';
    for (;;) {
        int count = zx_list_directory(path, directory_entries, MC_MAX_ENTRIES);
        if (count < 0) return 0;
        if (count == 0) break;
        if (count == MC_MAX_ENTRIES) return 0;
        int index = 0;
        if (last[0]) {
            index = -1;
            for (int i = 0; i < count; ++i) {
                if (same_text(directory_entries[i].name, last)) {
                    index = i + 1;
                    break;
                }
            }
            if (index < 0 || index >= count) break;
        }
        zx_dir_entry *entry = &directory_entries[index];
        copy_text(last, entry->name, sizeof(last));
        if (entry->is_directory) {
            char child[256];
            if (!make_child_path(child, path, entry->name)) return 0;
            if (!directory_tree_size(child, depth + 1u, total)) return 0;
        } else {
            *total += entry->size;
        }
    }
    return 1;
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
                       is_disk_file(entry) ? "+3 FLOPPY DISK" :
                       is_audio_file(entry) ? "PCM AUDIO FILE" :
                       is_stc_file(entry) ? "STC AY MUSIC MODULE" : "FILE";
    if (!entry->is_directory && is_elf_file(entry)) kind = "APPLICATION";
    unsigned int value = entry->size;
    int size_known = 1;
    if (entry->is_directory) {
        char path[256];
        value = 0;
        if (!make_child_path(path, panel->path, entry->name) ||
            !directory_tree_size(path, 0, &value)) size_known = 0;
    }
    char size_text[32], reversed[12];
    unsigned int digits = 0, length = 0;
    if (!size_known) {
        const char unavailable[] = "SIZE: UNAVAILABLE";
        for (unsigned int i = 0; i < sizeof(unavailable) - 1; ++i)
            size_text[length++] = unavailable[i];
        size_text[length] = '\0';
    } else {
        const char prefix[] = "SIZE: ";
        for (unsigned int i = 0; i < sizeof(prefix) - 1; ++i)
            size_text[length++] = prefix[i];
        do {
            reversed[digits++] = (char)('0' + value % 10);
            value /= 10;
        } while (value && digits < sizeof(reversed));
        while (digits) size_text[length++] = reversed[--digits];
        const char suffix[] = " BYTES";
        for (unsigned int i = 0; i < sizeof(suffix) - 1; ++i)
            size_text[length++] = suffix[i];
        size_text[length] = '\0';
    }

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

typedef struct {
    int fd;
    unsigned char buffer[512];
    unsigned int offset;
    unsigned int length;
    int eof;
} mc_view_reader;

static int view_read(mc_view_reader *reader, unsigned char *ch) {
    if (reader->offset >= reader->length) {
        if (reader->eof) return 0;
        int count = zx_file_read(reader->fd, reader->buffer,
                                 (unsigned int)sizeof(reader->buffer));
        if (count <= 0) {
            reader->eof = 1;
            return 0;
        }
        reader->offset = 0;
        reader->length = (unsigned int)count;
    }
    *ch = reader->buffer[reader->offset++];
    return 1;
}

static void show_file(const mc_panel *panel) {
    if (panel->count <= 0 || panel->selected >= panel->count) return;
    const zx_dir_entry *entry = &panel->entries[panel->selected];
    if (entry->is_directory) return;
    char path[256];
    if (!make_child_path(path, panel->path, entry->name)) {
        set_status("PATH TOO LONG");
        return;
    }
    if (is_tap_file(entry) || is_snapshot_file(entry) ||
        is_screen_file(entry) || is_rom_file(entry) || is_disk_file(entry) ||
        is_audio_file(entry) || is_stc_file(entry) || is_elf_file(entry)) {
        const char *description = is_elf_file(entry) ?
            "NATIVE ZX FUSION ELF APPLICATION" :
            is_screen_file(entry) ?
            "BINARY ZX SPECTRUM 6912-BYTE SCREEN" :
            is_snapshot_file(entry) ? "BINARY ZX SPECTRUM SNA/Z80 SNAPSHOT" :
            is_rom_file(entry) ? "BINARY ZX SPECTRUM 48K/128K/+2/+3 ROM" :
            is_disk_file(entry) ? "BINARY +3 FLOPPY DISK (DSK)" :
            is_audio_file(entry) ? "PCM AUDIO FILE (WAV/OGG)" :
            is_stc_file(entry) ? "AY MUSIC MODULE (STC)" :
            "BINARY ZX SPECTRUM CASSETTE IMAGE";
        const char *action = is_elf_file(entry) ?
            "ENTER IN FILE LIST RUNS THIS APPLICATION" :
            is_screen_file(entry) ?
            "ENTER IN FILE LIST DISPLAYS THIS SCREEN IN ZX48" :
            is_snapshot_file(entry) ? "ENTER IN FILE LIST RUNS THIS SNAPSHOT IN ZX48" :
            is_rom_file(entry) ? "ENTER IN FILE LIST BOOTS THIS ROM IN ZX48" :
            is_disk_file(entry) ? "ENTER IN FILE LIST BOOTS THIS +3 DISK IN ZX48" :
            is_audio_file(entry) ? (is_wav_file(entry) ?
                "ENTER IN FILE LIST PLAYS THIS WAV IN PLAYWAV" :
                "ENTER IN FILE LIST PLAYS THIS OGG IN PLAYWAV") :
            is_stc_file(entry) ? "ENTER IN FILE LIST PLAYS THIS STC IN PLAYWAV" :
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
    int fd = zx_file_open(path, ZX_O_READ);
    if (fd < 0) {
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

    mc_view_reader reader;
    reader.fd = fd;
    reader.offset = 0;
    reader.length = 0;
    reader.eof = 0;
    unsigned char current = 0;
    int have = view_read(&reader, &current);
    for (unsigned int rows = 0; rows < 19 && have; ++rows) {
        blank_line(line);
        unsigned int length = 0;
        while (have && current != '\n' && length < MC_LINE_WIDTH - 1) {
            if (current != '\r')
                line[length++] = current >= 32 && current <= 126 ?
                                 (char)current : '.';
            have = view_read(&reader, &current);
        }
        emit_line(line, MC_LINE_WIDTH, MC_WHITE, MC_BLUE);
        if (have && current == '\n') have = view_read(&reader, &current);
    }
    (void)zx_file_close(fd);
    while (zx_get_key() == 0) __asm__ __volatile__("pause");
}

static void activate_selection(mc_panel *panel) {
    if (panel->count <= 0 || panel->selected >= panel->count) return;
    const zx_dir_entry *entry = &panel->entries[panel->selected];
    if (!entry->is_directory) {
        if (is_elf_file(entry)) {
            run_elf(panel);
            return;
        }
        show_file(panel);
        return;
    }
    char child[256];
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

static void run_elf(const mc_panel *panel) {
    char path[256];
    if (!selected_path(path, panel)) {
        set_status("PATH TOO LONG");
        return;
    }
    int pid = zx_spawn(path);
    if (pid < 0) {
        set_status("CANNOT START ELF PROGRAM");
        return;
    }
    zx_process_status status = {0};
    int waited = zx_wait(pid, &status);
    (void)zx_gfx_mode(0);
    (void)reload_panel((mc_panel *)panel);
    if (waited != pid) {
        set_status("PROGRAM WAIT FAILED");
    } else if (status.kind != ZX_PROCESS_STATUS_EXITED) {
        set_status("PROGRAM FAILED");
    } else if (status.value != 0) {
        set_status("PROGRAM EXIT ERROR");
    } else {
        set_status("PROGRAM FINISHED");
    }
    draw_screen();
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

static void set_transfer_status(int move, unsigned int completed,
                                 unsigned int failed, unsigned int skipped) {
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
    if (skipped != 0) {
        const char *skip_prefix = ", ";
        while (*skip_prefix) text[offset++] = *skip_prefix++;
        offset = append_number(text, offset, skipped);
        const char *skip_suffix = " SKIPPED";
        while (*skip_suffix) text[offset++] = *skip_suffix++;
    }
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

static int is_disk_file(const zx_dir_entry *entry) {
    unsigned int length = text_length(entry->name);
    return length >= 4 && entry->name[length - 4] == '.' &&
           entry->name[length - 3] == 'D' && entry->name[length - 2] == 'S' &&
           entry->name[length - 1] == 'K';
}

static int is_audio_file(const zx_dir_entry *entry) {
    unsigned int length = text_length(entry->name);
    if (length < 4 || entry->name[length - 4] != '.') return 0;
    return (entry->name[length - 3] == 'W' && entry->name[length - 2] == 'A' &&
            entry->name[length - 1] == 'V') ||
           (entry->name[length - 3] == 'O' && entry->name[length - 2] == 'G' &&
            entry->name[length - 1] == 'G');
}

static int is_stc_file(const zx_dir_entry *entry) {
    unsigned int length = text_length(entry->name);
    return length >= 4 && entry->name[length - 4] == '.' &&
           (entry->name[length - 3] == 'S' || entry->name[length - 3] == 's') &&
           (entry->name[length - 2] == 'T' || entry->name[length - 2] == 't') &&
           (entry->name[length - 1] == 'C' || entry->name[length - 1] == 'c');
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

static int is_elf_file(const zx_dir_entry *entry) {
    unsigned int length = text_length(entry->name);
    return length >= 4 && entry->name[length - 4] == '.' &&
           entry->name[length - 3] == 'E' && entry->name[length - 2] == 'L' &&
           entry->name[length - 1] == 'F';
}

static int is_loadable_basic_file(const zx_dir_entry *entry) {
    return is_basic_file(entry) || is_tap_file(entry);
}

static void open_basic(const mc_panel *panel) {
    char path[256];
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
    char path[256];
    if (!selected_path(path, panel) ||
        (!is_snapshot_file(&panel->entries[panel->selected]) &&
         !is_screen_file(&panel->entries[panel->selected]) &&
         !is_tap_file(&panel->entries[panel->selected]) &&
         !is_rom_file(&panel->entries[panel->selected]) &&
         !is_disk_file(&panel->entries[panel->selected]))) {
        set_status("SELECT A TAP, SNA, Z80, SCR, ROM OR DSK FILE");
        return;
    }
    if (is_screen_file(&panel->entries[panel->selected]) &&
        panel->entries[panel->selected].size != 6912) {
        set_status("SCR SCREEN MUST BE EXACTLY 6912 BYTES");
        return;
    }
    if (is_rom_file(&panel->entries[panel->selected]) &&
        panel->entries[panel->selected].size != 16384 &&
        panel->entries[panel->selected].size != 32768 &&
        panel->entries[panel->selected].size != 65536) {
        set_status("ROM MUST BE 16384, 32768 OR 65536 BYTES");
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
    char path[256];
    if (panel->selected < 0 || panel->selected >= panel->count ||
        panel->entries[panel->selected].is_directory ||
        (!is_wav_file(&panel->entries[panel->selected]) &&
         !is_ogg_file(&panel->entries[panel->selected]) &&
         !is_stc_file(&panel->entries[panel->selected])) ||
        !selected_path(path, panel)) {
        set_status("SELECT A WAV, OGG OR STC FILE");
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
    unsigned int completed = 0, failed = 0, skipped = 0;
    if (panel_is_vdisk(target_panel)) {
        set_status("VDISK IS READ ONLY");
        return;
    }
    if (marked_total != 0) {
        for (int i = 0; i < source_panel->count; ++i) {
            if (!marked[active_panel][i]) continue;
            char source[256], destination[64];
            if (source_panel->entries[i].is_directory ||
                !make_child_path(source, source_panel->path, source_panel->entries[i].name) ||
                !make_child_path(destination, target_panel->path, source_panel->entries[i].name)) {
                ++failed;
                continue;
            }
            transfer_one(move, source, destination, source_panel->entries[i].name,
                         target_panel, &completed, &failed, &skipped);
        }
    } else {
        char source[256], destination[64];
        if (!selected_path(source, source_panel) ||
            !make_child_path(destination, target_panel->path,
                             source_panel->entries[source_panel->selected].name)) {
            set_status("SELECT A FILE AND DESTINATION PANEL");
            return;
        }
        transfer_one(move, source, destination,
                     source_panel->entries[source_panel->selected].name,
                     target_panel, &completed, &failed, &skipped);
    }
    if (completed == 0 && failed == 0) {
        if (skipped != 0) set_status("TRANSFER CANCELLED");
        else set_status("NO FILES TO TRANSFER");
        return;
    }
    (void)reload_panel(target_panel);
    clear_marks(source_panel);
    clear_marks(target_panel);
    if (move && completed != 0) (void)reload_panel(source_panel);
    set_transfer_status(move, completed, failed, skipped);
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
    char source[256], destination[64], name[13];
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
    int was_directory = entry->is_directory;
    char path[256];
    if (!make_child_path(path, panel->path, entry->name)) {
        set_status("PATH TOO LONG");
        return;
    }
    if (!confirm_delete(entry->name, was_directory)) {
        set_status("DELETE CANCELLED");
        return;
    }
    int deleted = was_directory ? delete_directory_tree(path, 0) :
                                  zx_delete_path(path) >= 0;
    if (!deleted) {
        set_status("DELETE FAILED - READ ONLY OR BUSY");
        return;
    }
    clear_marks(panel);
    (void)reload_panel(panel);
    set_status(was_directory ? "DIRECTORY DELETED" : "ITEM DELETED");
}

/* ------------------------------------------------------------------------- */
/* Full-screen ASCII editor (F4 in the file list).                           */
/* ------------------------------------------------------------------------- */

#define EDIT_SCREEN_ROWS 32
#define EDIT_TEXT_TOP 1
#define EDIT_TEXT_ROWS (EDIT_SCREEN_ROWS - 3)
#define EDIT_MESSAGE_ROW (EDIT_SCREEN_ROWS - 2)
#define EDIT_STATUS_ROW (EDIT_SCREEN_ROWS - 1)
#define EDIT_WIDTH MC_LINE_WIDTH
#define EDIT_TAB_WIDTH 8

typedef struct {
    char path[256];
    char message[EDIT_WIDTH + 1];
    char search[64];
    unsigned int length;
    unsigned int cursor;
    unsigned int cursor_line;
    unsigned int cursor_line_start;
    unsigned int view_line;
    unsigned int view_col;
    unsigned int goal_col;
    unsigned int cursor_col;
    unsigned int selection_anchor;
    int selection_active;
    int modified;
    int insert_mode;
    int crlf;
    int syntax_basic;
    int have_search;
    int read_only;
    int ever_saved;
} zxfm_editor;

enum { EDIT_HISTORY_INSERT, EDIT_HISTORY_DELETE, EDIT_HISTORY_REPLACE };
typedef struct {
    unsigned int position;
    unsigned char old_char;
    unsigned char new_char;
    unsigned char kind;
} edit_history_entry;
#define EDIT_HISTORY_MAX 256
static edit_history_entry edit_history[EDIT_HISTORY_MAX];
static unsigned int edit_history_count;
static unsigned int edit_history_index;
#define EDIT_CLIPBOARD_MAX 65536
static char edit_clipboard[EDIT_CLIPBOARD_MAX];
static unsigned int edit_clipboard_length;

static zxfm_editor editor;
static const char editor_help[] =
    "F2 SAVE F3 FIND F5 GOTO F6 INS/OVR F7 NEXT F8 SAVEAS F9 HELP ^Z UNDO ^Y REDO ESC EXIT";

static int edit_path_is_home(const char *path) {
    static const char prefix[] = "/HOME/";
    for (unsigned int i = 0; i < sizeof(prefix) - 1; ++i) {
        char ch = path[i];
        if (!ch) return 0;
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
        if (ch != prefix[i]) return 0;
    }
    return 1;
}

static int edit_path_is_basic(const char *path) {
    unsigned int length = text_length(path);
    if (length < 4 || path[length - 4] != '.') return 0;
    unsigned int base = length - 3;
    for (unsigned int i = 0; i < 3; ++i) {
        char ch = path[base + i];
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
        if (ch != "BAS"[i]) return 0;
    }
    return 1;
}

static int edit_parent_directory(const char *path, char result[256]) {
    unsigned int length = text_length(path);
    while (length > 1 && path[length - 1] != '/') --length;
    if (length > 1) --length;
    if (length >= 256) return 0;
    for (unsigned int i = 0; i < length; ++i) result[i] = path[i];
    result[length] = '\0';
    return 1;
}

static void edit_message(const char *text) {
    copy_text(editor.message, text, sizeof(editor.message));
}

static void edit_fill_line(char *line) {
    for (unsigned int i = 0; i < EDIT_WIDTH; ++i) line[i] = ' ';
    line[EDIT_WIDTH] = '\0';
}

static unsigned int edit_append_text(char *line, unsigned int offset,
                                     const char *text) {
    while (*text && offset < EDIT_WIDTH) line[offset++] = *text++;
    return offset;
}

static unsigned int edit_append_number(char *line, unsigned int offset,
                                       unsigned int value) {
    char digits[10];
    unsigned int count = 0;
    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value && count < sizeof(digits));
    while (count && offset < EDIT_WIDTH) line[offset++] = digits[--count];
    return offset;
}

static unsigned int edit_line_end(unsigned int start) {
    unsigned int i = start;
    while (i < editor.length && file_buffer[i] != '\n') ++i;
    return i;
}

static unsigned int edit_previous_line_start(unsigned int start) {
    if (start == 0) return 0;
    unsigned int i = start - 1u;
    while (i > 0 && file_buffer[i - 1u] != '\n') --i;
    return i;
}

static unsigned int edit_display_col(unsigned int start, unsigned int offset) {
    unsigned int column = 0;
    if (offset > editor.length) offset = editor.length;
    for (unsigned int i = start; i < offset; ++i) {
        if (file_buffer[i] == '\t')
            column += EDIT_TAB_WIDTH - column % EDIT_TAB_WIDTH;
        else
            ++column;
    }
    return column;
}

static unsigned int edit_offset_for_col(unsigned int start, unsigned int end,
                                        unsigned int target) {
    unsigned int column = 0;
    for (unsigned int i = start; i < end; ++i) {
        unsigned int width = file_buffer[i] == '\t' ?
            EDIT_TAB_WIDTH - column % EDIT_TAB_WIDTH : 1u;
        if (target < column + width) return i;
        column += width;
        if (target == column) return i + 1u;
    }
    return end;
}

static void edit_locate(unsigned int offset) {
    unsigned int line = 0;
    unsigned int start = 0;
    for (unsigned int i = 0; i < offset; ++i) {
        if (file_buffer[i] == '\n') {
            ++line;
            start = i + 1u;
        }
    }
    editor.cursor_line = line;
    editor.cursor_line_start = start;
}

static void edit_history_clear(void) {
    edit_history_count = 0;
    edit_history_index = 0;
}

static void edit_history_record(unsigned char kind, unsigned int position,
                                unsigned char old_char, unsigned char new_char) {
    if (edit_history_index < edit_history_count)
        edit_history_count = edit_history_index;
    if (edit_history_count == EDIT_HISTORY_MAX) {
        for (unsigned int i = 1; i < EDIT_HISTORY_MAX; ++i)
            edit_history[i - 1] = edit_history[i];
        --edit_history_count;
        if (edit_history_index > 0) --edit_history_index;
    }
    edit_history_entry *entry = &edit_history[edit_history_count++];
    entry->position = position;
    entry->old_char = old_char;
    entry->new_char = new_char;
    entry->kind = kind;
    edit_history_index = edit_history_count;
}

static void edit_buffer_insert(unsigned int position, unsigned char ch) {
    for (unsigned int i = editor.length; i > position; --i)
        file_buffer[i] = file_buffer[i - 1u];
    file_buffer[position] = (char)ch;
    ++editor.length;
}

static unsigned char edit_buffer_delete(unsigned int position) {
    unsigned char removed = (unsigned char)file_buffer[position];
    for (unsigned int i = position; i + 1u < editor.length; ++i)
        file_buffer[i] = file_buffer[i + 1u];
    --editor.length;
    return removed;
}

static void edit_selection_clear(void);

static void edit_undo(void) {
    if (edit_history_index == 0) {
        edit_message("NOTHING TO UNDO");
        return;
    }
    edit_selection_clear();
    edit_history_entry *entry = &edit_history[--edit_history_index];
    unsigned int cursor;
    if (entry->kind == EDIT_HISTORY_INSERT) {
        (void)edit_buffer_delete(entry->position);
        cursor = entry->position;
    } else if (entry->kind == EDIT_HISTORY_DELETE) {
        edit_buffer_insert(entry->position, entry->old_char);
        cursor = entry->position;
    } else {
        file_buffer[entry->position] = (char)entry->old_char;
        cursor = entry->position;
    }
    editor.cursor = cursor;
    edit_locate(cursor);
    editor.goal_col = edit_display_col(editor.cursor_line_start, cursor);
    editor.modified = 1;
    edit_message("UNDO");
}

static void edit_redo(void) {
    if (edit_history_index >= edit_history_count) {
        edit_message("NOTHING TO REDO");
        return;
    }
    edit_selection_clear();
    edit_history_entry *entry = &edit_history[edit_history_index++];
    unsigned int cursor;
    if (entry->kind == EDIT_HISTORY_INSERT) {
        edit_buffer_insert(entry->position, entry->new_char);
        cursor = entry->position + 1u;
    } else if (entry->kind == EDIT_HISTORY_DELETE) {
        (void)edit_buffer_delete(entry->position);
        cursor = entry->position;
    } else {
        file_buffer[entry->position] = (char)entry->new_char;
        cursor = entry->position + 1u;
    }
    editor.cursor = cursor;
    edit_locate(cursor);
    editor.goal_col = edit_display_col(editor.cursor_line_start, cursor);
    editor.modified = 1;
    edit_message("REDO");
}

static void edit_selection_range(unsigned int *start, unsigned int *end) {
    if (editor.cursor < editor.selection_anchor) {
        *start = editor.cursor;
        *end = editor.selection_anchor;
    } else {
        *start = editor.selection_anchor;
        *end = editor.cursor;
    }
}

static void edit_selection_clear(void) {
    editor.selection_active = 0;
}

static void edit_selection_begin(void) {
    if (!editor.selection_active) {
        editor.selection_anchor = editor.cursor;
        editor.selection_active = 1;
    }
}

static void edit_selection_finish(void) {
    if (editor.selection_active && editor.cursor == editor.selection_anchor)
        editor.selection_active = 0;
}

static void edit_delete_selection(void) {
    if (!editor.selection_active) return;
    unsigned int start, end;
    edit_selection_range(&start, &end);
    for (unsigned int pos = end; pos > start; --pos) {
        unsigned char removed = (unsigned char)file_buffer[pos - 1u];
        edit_history_record(EDIT_HISTORY_DELETE, pos - 1u, removed, 0);
        (void)edit_buffer_delete(pos - 1u);
    }
    editor.selection_active = 0;
    editor.cursor = start;
    edit_locate(start);
    editor.goal_col = edit_display_col(editor.cursor_line_start, start);
    editor.modified = 1;
}

static int edit_selection_copy_data(void) {
    if (!editor.selection_active) return 0;
    unsigned int start, end;
    edit_selection_range(&start, &end);
    unsigned int length = end - start;
    if (!length) return 0;
    if (length > sizeof(edit_clipboard)) return -1;
    for (unsigned int i = 0; i < length; ++i)
        edit_clipboard[i] = file_buffer[start + i];
    edit_clipboard_length = length;
    return 1;
}

static void edit_copy_selection(void) {
    int result = edit_selection_copy_data();
    if (result > 0) edit_message("COPIED");
    else if (result < 0) edit_message("SELECTION TOO LARGE");
    else edit_message("NO SELECTION");
}

static void edit_cut_selection(void) {
    int result = edit_selection_copy_data();
    if (result < 0) {
        edit_message("SELECTION TOO LARGE");
        return;
    }
    if (result == 0) {
        edit_message("NO SELECTION");
        return;
    }
    edit_delete_selection();
    edit_message("CUT");
}

static void edit_paste_clipboard(void) {
    if (edit_clipboard_length == 0) {
        edit_message("CLIPBOARD EMPTY");
        return;
    }
    unsigned int selected = 0;
    if (editor.selection_active) {
        unsigned int start, end;
        edit_selection_range(&start, &end);
        selected = end - start;
    }
    if (editor.length - selected + edit_clipboard_length > ZX_SYS_READ_LARGE_MAX) {
        edit_message("FILE FULL");
        return;
    }
    if (editor.selection_active) edit_delete_selection();
    unsigned int position = editor.cursor;
    for (unsigned int i = 0; i < edit_clipboard_length; ++i) {
        unsigned char ch = (unsigned char)edit_clipboard[i];
        edit_history_record(EDIT_HISTORY_INSERT, position, 0, ch);
        edit_buffer_insert(position, ch);
        ++position;
    }
    editor.cursor = position;
    edit_locate(position);
    editor.goal_col = edit_display_col(editor.cursor_line_start, position);
    editor.modified = 1;
    edit_message("PASTED");
}

static const char *const edit_basic_keywords[] = {
    "ABS", "AND", "AT", "BEEP", "BORDER", "CAT", "CHR$", "CLEAR", "CLOSE",
    "CLS", "CODE", "CONTINUE", "COPY", "COS", "DATA", "DEF", "DIM", "DRAW",
    "END", "ERASE", "FN", "FOR", "FORMAT", "GO", "GOSUB", "GOTO", "IF", "IN",
    "INK", "INKEY$", "INPUT", "INT", "LEN", "LET", "LINE", "LIST", "LLIST",
    "LOAD", "LPRINT", "MOVE", "NEW", "NEXT", "NOT", "ON", "OPEN", "OR", "OUT",
    "PAPER", "PAUSE", "PEEK", "PI", "PLOT", "POKE", "PRINT", "RANDOMIZE",
    "READ", "RESTORE", "RETURN", "RND", "RUN", "SAVE", "SCREEN$", "SGN", "SIN",
    "SQR", "STEP", "STOP", "STR$", "SUB", "TAB", "TAN", "THEN", "TO", "USR",
    "VAL", "VERIFY"
};

static int edit_upper_char(int ch) {
    return (ch >= 'a' && ch <= 'z') ? ch - 'a' + 'A' : ch;
}

static int edit_word_start(unsigned char ch) {
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
}

static int edit_word_char(unsigned char ch) {
    return edit_word_start(ch) || (ch >= '0' && ch <= '9') || ch == '$';
}

static int edit_keyword_equals(const char *text, unsigned int length,
                               const char *keyword) {
    if (text_length(keyword) != length) return 0;
    for (unsigned int i = 0; i < length; ++i) {
        if (edit_upper_char((unsigned char)text[i]) !=
            (unsigned char)keyword[i])
            return 0;
    }
    return 1;
}

static unsigned char edit_basic_keyword_class(const char *text,
                                               unsigned int length) {
    if (length > 16) return 0;
    if (edit_keyword_equals(text, length, "REM")) return 3;
    for (unsigned int i = 0; i < sizeof(edit_basic_keywords) /
                                        sizeof(edit_basic_keywords[0]); ++i) {
        if (edit_keyword_equals(text, length, edit_basic_keywords[i]))
            return 1;
    }
    return 0;
}

static void edit_render_line(unsigned int start, unsigned int line_end,
                             char text[EDIT_WIDTH],
                             unsigned char selection_columns[EDIT_WIDTH],
                             unsigned char syntax_columns[EDIT_WIDTH]) {
    for (unsigned int i = 0; i < EDIT_WIDTH; ++i) {
        text[i] = ' ';
        selection_columns[i] = 0;
        syntax_columns[i] = 0;
    }
    unsigned int selection_start = 0, selection_end = 0;
    int selecting = editor.selection_active;
    if (selecting) edit_selection_range(&selection_start, &selection_end);
    int syntax = editor.syntax_basic;
    int in_string = 0;
    int in_comment = 0;
    unsigned int word_end = 0;
    unsigned char word_class = 0;
    int word_comment = 0;
    unsigned int column = 0;
    for (unsigned int i = start; i < line_end; ++i) {
        unsigned char ch = (unsigned char)file_buffer[i];
        unsigned char cls = 0;
        if (syntax) {
            if (!in_string && !in_comment && i >= word_end) {
                word_class = 0;
                word_comment = 0;
                if (edit_word_start(ch)) {
                    unsigned int j = i + 1u;
                    while (j < editor.length &&
                           edit_word_char((unsigned char)file_buffer[j]))
                        ++j;
                    word_end = j;
                    word_class = edit_basic_keyword_class(file_buffer + i,
                                                          j - i);
                    if (word_class == 3) word_comment = 1;
                } else {
                    word_end = i + 1u;
                }
            }
            if (in_comment) {
                cls = 3;
            } else if (in_string) {
                cls = 2;
                if (ch == '"') in_string = 0;
            } else if (ch == '"') {
                cls = 2;
                in_string = 1;
            } else if (ch == '\'') {
                cls = 3;
                in_comment = 1;
            } else if (i < word_end) {
                cls = word_class;
            }
            if (word_comment && i + 1u == word_end) in_comment = 1;
        }
        int selected = selecting && i >= selection_start && i < selection_end;
        if (ch == '\t') {
            unsigned int width = EDIT_TAB_WIDTH - column % EDIT_TAB_WIDTH;
            for (unsigned int c = column; c < column + width; ++c) {
                if (c < editor.view_col || c >= editor.view_col + EDIT_WIDTH)
                    continue;
                unsigned int screen = c - editor.view_col;
                if (selected) selection_columns[screen] = 1;
                if (cls) syntax_columns[screen] = cls;
            }
            column += width;
        } else {
            if (column >= editor.view_col &&
                column < editor.view_col + EDIT_WIDTH) {
                unsigned int screen = column - editor.view_col;
                text[screen] = (char)ch;
                if (selected) selection_columns[screen] = 1;
                if (cls) syntax_columns[screen] = cls;
            }
            ++column;
        }
    }
}

static unsigned int edit_line_start_at(unsigned int line) {
    unsigned int start = 0;
    for (unsigned int i = 0; i < line; ++i) {
        if (start >= editor.length) break;
        unsigned int end = edit_line_end(start);
        if (end >= editor.length) break;
        start = end + 1u;
    }
    return start;
}

static void edit_ensure_visible(void) {
    if (editor.cursor_line < editor.view_line)
        editor.view_line = editor.cursor_line;
    if (editor.cursor_line >= editor.view_line + EDIT_TEXT_ROWS)
        editor.view_line = editor.cursor_line - EDIT_TEXT_ROWS + 1u;
    editor.cursor_col = edit_display_col(editor.cursor_line_start,
                                         editor.cursor);
    if (editor.cursor_col < editor.view_col)
        editor.view_col = editor.cursor_col;
    if (editor.cursor_col >= editor.view_col + EDIT_WIDTH)
        editor.view_col = editor.cursor_col - EDIT_WIDTH + 1u;
}

static void edit_draw_row(unsigned int row, const char *text,
                          int ink, int paper) {
    if (zx_console_draw_at(0, row, text, EDIT_WIDTH,
                           (unsigned int)MC_ATTR(ink, paper)) < 0)
        zx_exit();
}

static void edit_build_status(char *line) {
    edit_fill_line(line);
    unsigned int offset = 0;
    offset = edit_append_text(line, offset, "LINE ");
    offset = edit_append_number(line, offset, editor.cursor_line + 1u);
    offset = edit_append_text(line, offset, " COL ");
    offset = edit_append_number(line, offset, editor.cursor_col + 1u);
    offset = edit_append_text(line, offset,
                              editor.insert_mode ? "  INS" : "  OVR");
    if (editor.selection_active)
        offset = edit_append_text(line, offset, "  SEL");
    offset = edit_append_text(line, offset, editor.crlf ? "  CRLF" : "  LF");
    if (editor.read_only)
        offset = edit_append_text(line, offset, "  READ-ONLY");
    if (editor.modified)
        (void)edit_append_text(line, offset, "  MODIFIED");
}

static void edit_redraw(void) {
    edit_ensure_visible();
    if (zx_console_clear() < 0) zx_exit();

    char line[EDIT_WIDTH + 1];
    edit_fill_line(line);
    unsigned int offset = 0;
    offset = edit_append_text(line, offset, "ZXFM EDIT  ");
    offset = edit_append_text(line, offset, editor.path);
    if (editor.modified)
        offset = edit_append_text(line, offset, " [MODIFIED]");
    if (editor.read_only)
        (void)edit_append_text(line, offset, " [READ-ONLY]");
    edit_draw_row(0, line, MC_BLACK, MC_CYAN);

    unsigned int start = edit_line_start_at(editor.view_line);
    int has_line = 1;
    for (unsigned int row = 0; row < EDIT_TEXT_ROWS; ++row) {
        char text[EDIT_WIDTH];
        unsigned char selection_columns[EDIT_WIDTH];
        unsigned char syntax_columns[EDIT_WIDTH];
        if (has_line) {
            unsigned int end = edit_line_end(start);
            edit_render_line(start, end, text, selection_columns,
                             syntax_columns);
            edit_draw_row(EDIT_TEXT_TOP + row, text, MC_WHITE, MC_BLUE);
            for (unsigned int column_index = 0;
                 column_index < EDIT_WIDTH;) {
                unsigned char cls = syntax_columns[column_index];
                if (!cls) {
                    ++column_index;
                    continue;
                }
                unsigned int run = column_index;
                while (column_index < EDIT_WIDTH &&
                       syntax_columns[column_index] == cls)
                    ++column_index;
                int ink = cls == 1 ? MC_YELLOW :
                          cls == 2 ? MC_CYAN : MC_GREEN;
                if (zx_console_draw_at(run, EDIT_TEXT_TOP + row,
                                       text + run, column_index - run,
                                       (unsigned int)MC_ATTR(ink,
                                                             MC_BLUE)) < 0)
                    zx_exit();
            }
            for (unsigned int column_index = 0;
                 column_index < EDIT_WIDTH;) {
                if (!selection_columns[column_index]) {
                    ++column_index;
                    continue;
                }
                unsigned int run = column_index;
                while (column_index < EDIT_WIDTH &&
                       selection_columns[column_index])
                    ++column_index;
                if (zx_console_draw_at(run, EDIT_TEXT_TOP + row,
                                       text + run, column_index - run,
                                       (unsigned int)MC_ATTR(MC_BLACK,
                                                             MC_YELLOW)) < 0)
                    zx_exit();
            }
            if (editor.cursor_line == editor.view_line + row) {
                unsigned int cursor_screen = editor.cursor_col - editor.view_col;
                if (cursor_screen < EDIT_WIDTH) {
                    char cursor = text[cursor_screen];
                    if (zx_console_draw_at(cursor_screen, EDIT_TEXT_TOP + row,
                                           &cursor, 1,
                                           (unsigned int)MC_ATTR(MC_BLACK,
                                                                  MC_WHITE)) < 0)
                        zx_exit();
                }
            }
            if (end < editor.length) start = end + 1u;
            else has_line = 0;
        } else {
            for (unsigned int i = 0; i < EDIT_WIDTH; ++i) text[i] = ' ';
            edit_draw_row(EDIT_TEXT_TOP + row, text, MC_WHITE, MC_BLUE);
        }
    }

    edit_fill_line(line);
    (void)edit_append_text(line, 0, editor.message);
    edit_draw_row(EDIT_MESSAGE_ROW, line, MC_WHITE, MC_BRIGHT_BLUE);
    edit_build_status(line);
    edit_draw_row(EDIT_STATUS_ROW, line, MC_BLACK, MC_CYAN);
}

static int edit_prompt(const char *label, char *buffer, unsigned int capacity) {
    unsigned int length = 0;
    if (capacity == 0) return -1;
    buffer[0] = '\0';
    for (;;) {
        char line[EDIT_WIDTH + 1];
        edit_fill_line(line);
        unsigned int offset = edit_append_text(line, 0, label);
        (void)edit_append_text(line, offset, buffer);
        edit_draw_row(EDIT_MESSAGE_ROW, line, MC_WHITE, MC_BRIGHT_BLUE);
        unsigned int cursor = text_length(label) + length;
        if (cursor >= EDIT_WIDTH) cursor = EDIT_WIDTH - 1u;
        char cell = ' ';
        if (zx_console_draw_at(cursor, EDIT_MESSAGE_ROW, &cell, 1,
                               (unsigned int)MC_ATTR(MC_BLACK, MC_WHITE)) < 0)
            zx_exit();
        int key = zx_get_key();
        if (key == 0) {
            __asm__ __volatile__("pause");
            continue;
        }
        if (key == '\n') return (int)length;
        if (key == ZX_KEY_ESCAPE || key == ZX_KEY_BREAK) return -1;
        if (key == '\b') {
            if (length) buffer[--length] = '\0';
        } else if (key >= 32 && key <= 126 && length + 1u < capacity) {
            buffer[length++] = (char)key;
            buffer[length] = '\0';
        }
    }
}

static int edit_write_path(const char *path) {
    unsigned int saved_length = editor.length;
    if (editor.crlf) {
        unsigned int newlines = 0;
        for (unsigned int i = 0; i < editor.length; ++i)
            if (file_buffer[i] == '\n') ++newlines;
        if (editor.length + newlines > ZX_SYS_READ_LARGE_MAX) {
            edit_message("FILE TOO LARGE FOR CRLF SAVE");
            return 0;
        }
        unsigned int source = editor.length;
        unsigned int destination = editor.length + newlines;
        while (source > 0) {
            unsigned char ch = (unsigned char)file_buffer[--source];
            file_buffer[--destination] = (char)ch;
            if (ch == '\n') file_buffer[--destination] = '\r';
        }
        saved_length = editor.length + newlines;
    }
    int result = zx_replace_file(path, file_buffer, saved_length);
    if (editor.crlf) {
        unsigned int destination = 0;
        for (unsigned int source = 0; source < saved_length; ++source) {
            if (file_buffer[source] == '\r' && source + 1u < saved_length &&
                file_buffer[source + 1u] == '\n')
                continue;
            file_buffer[destination++] = file_buffer[source];
        }
        editor.length = destination;
    }
    if (result < 0) {
        edit_message("SAVE FAILED - READ-ONLY OR DISK");
        return 0;
    }
    return 1;
}

static int edit_save(void) {
    if (editor.read_only) {
        edit_message("READ-ONLY FILE: COPY TO /HOME TO SAVE");
        return 0;
    }
    if (!edit_write_path(editor.path)) return 0;
    editor.modified = 0;
    editor.ever_saved = 1;
    edit_message("FILE SAVED");
    return 1;
}

static int edit_save_as(void) {
    if (editor.read_only) {
        edit_message("READ-ONLY FILE: COPY TO /HOME TO SAVE");
        return 0;
    }
    char name[13];
    int length = read_item_name("SAVE AS",
        "8.3 NAME   ENTER SAVE   ESC CANCEL", name);
    if (length <= 0) {
        edit_message("SAVE AS CANCELLED");
        return 0;
    }
    char parent[256], path[64];
    if (!edit_parent_directory(editor.path, parent) ||
        !make_child_path(path, parent, name)) {
        edit_message("PATH TOO LONG");
        return 0;
    }
    if (!same_path(path, editor.path)) {
        int fd = zx_file_open(path, ZX_O_READ);
        if (fd >= 0) {
            (void)zx_file_close(fd);
            if (!confirm_overwrite(name)) {
                edit_message("SAVE AS CANCELLED");
                return 0;
            }
        }
    }
    if (!edit_write_path(path)) return 0;
    copy_text(editor.path, path, sizeof(editor.path));
    editor.read_only = !edit_path_is_home(path);
    editor.syntax_basic = edit_path_is_basic(path);
    editor.modified = 0;
    editor.ever_saved = 1;
    edit_message("FILE SAVED");
    return 1;
}

static int edit_load_file(const char *path) {
    copy_text(editor.path, path, sizeof(editor.path));
    editor.read_only = !edit_path_is_home(path);
    int size = zx_read_file(path, file_buffer, sizeof(file_buffer));
    if (size < 0) {
        edit_message("FILE TOO LARGE OR READ FAILED");
        return 0;
    }
    unsigned int length = (unsigned int)size;
    unsigned int line_feeds = 0;
    unsigned int crlf_pairs = 0;
    for (unsigned int i = 0; i < length;) {
        unsigned char ch = (unsigned char)file_buffer[i];
        if (ch == '\r') {
            if (i + 1u >= length || file_buffer[i + 1u] != '\n') {
                edit_message("BINARY OR INVALID TEXT FILE");
                return 0;
            }
            ++crlf_pairs;
            i += 2u;
        } else if (ch == '\n') {
            ++line_feeds;
            ++i;
        } else if (ch == '\t' || (ch >= 32 && ch <= 126)) {
            ++i;
        } else {
            edit_message("BINARY OR NON-ASCII FILE");
            return 0;
        }
    }
    if (crlf_pairs && line_feeds) {
        edit_message("MIXED LINE ENDINGS NOT SUPPORTED");
        return 0;
    }
    if (crlf_pairs) {
        unsigned int destination = 0;
        for (unsigned int source = 0; source < length;) {
            if (file_buffer[source] == '\r' &&
                source + 1u < length && file_buffer[source + 1u] == '\n') {
                source += 2u;
                file_buffer[destination++] = '\n';
            } else {
                file_buffer[destination++] = file_buffer[source++];
            }
        }
        length = destination;
    }
    editor.length = length;
    editor.cursor = 0;
    editor.cursor_line = 0;
    editor.cursor_line_start = 0;
    editor.view_line = 0;
    editor.view_col = 0;
    editor.goal_col = 0;
    editor.cursor_col = 0;
    editor.selection_active = 0;
    editor.selection_anchor = 0;
    editor.modified = 0;
    editor.insert_mode = 1;
    editor.crlf = crlf_pairs != 0;
    editor.syntax_basic = edit_path_is_basic(editor.path);
    editor.have_search = 0;
    editor.search[0] = '\0';
    editor.ever_saved = 0;
    edit_history_clear();
    edit_message(editor_help);
    return 1;
}

static void edit_move_home(void) {
    editor.cursor = editor.cursor_line_start;
    editor.goal_col = 0;
}

static void edit_move_end(void) {
    unsigned int end = edit_line_end(editor.cursor_line_start);
    editor.cursor = end;
    editor.goal_col = edit_display_col(editor.cursor_line_start, end);
}

static void edit_move_left(void) {
    if (editor.cursor > editor.cursor_line_start) {
        --editor.cursor;
    } else if (editor.cursor_line > 0) {
        editor.cursor_line_start =
            edit_previous_line_start(editor.cursor_line_start);
        --editor.cursor_line;
        editor.cursor = edit_line_end(editor.cursor_line_start);
    } else {
        return;
    }
    editor.goal_col = edit_display_col(editor.cursor_line_start,
                                        editor.cursor);
}

static void edit_move_right(void) {
    unsigned int end = edit_line_end(editor.cursor_line_start);
    if (editor.cursor < end) {
        ++editor.cursor;
    } else if (editor.cursor == end && end < editor.length) {
        ++editor.cursor;
        ++editor.cursor_line;
        editor.cursor_line_start = editor.cursor;
    } else {
        return;
    }
    editor.goal_col = edit_display_col(editor.cursor_line_start,
                                        editor.cursor);
}

static void edit_move_vertical(int direction, unsigned int steps) {
    unsigned int moved = 0;
    if (direction < 0) {
        for (unsigned int i = 0; i < steps && editor.cursor_line > 0; ++i) {
            editor.cursor_line_start =
                edit_previous_line_start(editor.cursor_line_start);
            --editor.cursor_line;
            moved = 1;
        }
    } else {
        for (unsigned int i = 0; i < steps; ++i) {
            unsigned int end = edit_line_end(editor.cursor_line_start);
            if (end >= editor.length) break;
            editor.cursor_line_start = end + 1u;
            ++editor.cursor_line;
            moved = 1;
        }
    }
    if (!moved) return;
    unsigned int end = edit_line_end(editor.cursor_line_start);
    editor.cursor = edit_offset_for_col(editor.cursor_line_start, end,
                                        editor.goal_col);
}

static void edit_insert_char(unsigned char ch) {
    int replace_selection = editor.selection_active;
    if (replace_selection) edit_delete_selection();
    if (editor.length >= ZX_SYS_READ_LARGE_MAX) {
        edit_message("FILE FULL");
        return;
    }
    unsigned int end = edit_line_end(editor.cursor_line_start);
    if (!replace_selection && !editor.insert_mode && editor.cursor < end) {
        unsigned char old = (unsigned char)file_buffer[editor.cursor];
        edit_history_record(EDIT_HISTORY_REPLACE, editor.cursor, old, ch);
        file_buffer[editor.cursor++] = (char)ch;
    } else {
        edit_history_record(EDIT_HISTORY_INSERT, editor.cursor, 0, ch);
        edit_buffer_insert(editor.cursor, ch);
        ++editor.cursor;
    }
    editor.modified = 1;
    editor.goal_col = edit_display_col(editor.cursor_line_start,
                                        editor.cursor);
}

static void edit_enter(void) {
    if (editor.selection_active) edit_delete_selection();
    if (editor.length >= ZX_SYS_READ_LARGE_MAX) {
        edit_message("FILE FULL");
        return;
    }
    edit_history_record(EDIT_HISTORY_INSERT, editor.cursor, 0, '\n');
    edit_buffer_insert(editor.cursor, '\n');
    ++editor.cursor;
    ++editor.cursor_line;
    editor.cursor_line_start = editor.cursor;
    editor.modified = 1;
    editor.goal_col = 0;
}

static void edit_backspace(void) {
    if (editor.selection_active) {
        edit_delete_selection();
        return;
    }
    if (editor.cursor == 0) return;
    int joined_line = editor.cursor == editor.cursor_line_start;
    unsigned char removed = (unsigned char)file_buffer[editor.cursor - 1u];
    edit_history_record(EDIT_HISTORY_DELETE, editor.cursor - 1u, removed, 0);
    (void)edit_buffer_delete(editor.cursor - 1u);
    --editor.cursor;
    if (joined_line) {
        --editor.cursor_line;
        editor.cursor_line_start = edit_previous_line_start(editor.cursor_line_start);
    }
    editor.modified = 1;
    editor.goal_col = edit_display_col(editor.cursor_line_start,
                                        editor.cursor);
}

static void edit_delete(void) {
    if (editor.selection_active) {
        edit_delete_selection();
        return;
    }
    if (editor.cursor >= editor.length) return;
    unsigned char removed = (unsigned char)file_buffer[editor.cursor];
    edit_history_record(EDIT_HISTORY_DELETE, editor.cursor, removed, 0);
    (void)edit_buffer_delete(editor.cursor);
    editor.modified = 1;
    editor.goal_col = edit_display_col(editor.cursor_line_start,
                                        editor.cursor);
}

static void edit_toggle_insert(void) {
    editor.insert_mode = !editor.insert_mode;
    edit_message(editor.insert_mode ? "INSERT MODE" : "OVERWRITE MODE");
}

static int edit_search_from(unsigned int start, unsigned int length,
                            unsigned int *found) {
    if (!length || length > editor.length) return 0;
    for (unsigned int i = start; i + length <= editor.length; ++i) {
        unsigned int j = 0;
        while (j < length && file_buffer[i + j] == editor.search[j]) ++j;
        if (j == length) {
            *found = i;
            return 1;
        }
    }
    return 0;
}

static void edit_search(int next) {
    unsigned int length = text_length(editor.search);
    if (!length) {
        edit_message("NO SEARCH TEXT");
        return;
    }
    unsigned int start = editor.cursor + (next ? 1u : 0u);
    if (start > editor.length) start = editor.length;
    unsigned int found = 0;
    int ok = edit_search_from(start, length, &found);
    if (!ok && start > 0) ok = edit_search_from(0, length, &found);
    if (!ok) {
        edit_message("NOT FOUND");
        return;
    }
    editor.cursor = found;
    edit_locate(found);
    editor.goal_col = edit_display_col(editor.cursor_line_start, found);
    edit_message("MATCH FOUND");
}

static void edit_find_prompt(void) {
    char pattern[64];
    int length = edit_prompt("FIND: ", pattern, sizeof(pattern));
    if (length <= 0) {
        if (length == 0) edit_message("NO SEARCH TEXT");
        return;
    }
    copy_text(editor.search, pattern, sizeof(editor.search));
    editor.have_search = 1;
    edit_search(0);
}

static void edit_find_next(void) {
    if (!editor.have_search || !editor.search[0]) {
        edit_message("NO PREVIOUS SEARCH");
        return;
    }
    edit_search(1);
}

static int edit_parse_uint(const char *text, unsigned int *value) {
    if (!text[0]) return 0;
    unsigned int result = 0;
    for (unsigned int i = 0; text[i]; ++i) {
        if (text[i] < '0' || text[i] > '9') return 0;
        if (result > 999999u) return 0;
        result = result * 10u + (unsigned int)(text[i] - '0');
    }
    if (!result) return 0;
    *value = result;
    return 1;
}

static void edit_goto_line(unsigned int target) {
    unsigned int line = 1;
    unsigned int start = 0;
    unsigned int i = 0;
    while (line < target && i < editor.length) {
        if (file_buffer[i] == '\n') {
            ++line;
            start = i + 1u;
        }
        ++i;
    }
    if (line < target) {
        edit_message("LINE NOT FOUND");
        return;
    }
    editor.cursor_line = target - 1u;
    editor.cursor_line_start = start;
    editor.cursor = start;
    editor.goal_col = 0;
    edit_message("LINE JUMPED");
}

static void edit_goto_prompt(void) {
    char number[64];
    if (edit_prompt("GOTO LINE: ", number, sizeof(number)) <= 0) return;
    unsigned int target = 0;
    if (!edit_parse_uint(number, &target)) {
        edit_message("INVALID LINE NUMBER");
        return;
    }
    edit_goto_line(target);
}

static void edit_help_row(unsigned int row, const char *text, int ink, int paper) {
    char line[EDIT_WIDTH + 1];
    edit_fill_line(line);
    (void)edit_append_text(line, 0, text);
    edit_draw_row(row, line, ink, paper);
}

static void edit_help_screen(void) {
    if (zx_console_clear() < 0) zx_exit();
    edit_help_row(0, "ZXFM TEXT EDITOR", MC_BLACK, MC_CYAN);
    edit_help_row(1, "ARROWS / HOME / END / PAGEUP / PAGEDOWN MOVE", MC_WHITE, MC_BLUE);
    edit_help_row(2, "ENTER SPLITS A LINE", MC_WHITE, MC_BLUE);
    edit_help_row(3, "BACKSPACE / DELETE REMOVE CHARACTERS", MC_WHITE, MC_BLUE);
    edit_help_row(4, "INSERT OR F6 TOGGLES INSERT / OVERWRITE", MC_WHITE, MC_BLUE);
    edit_help_row(5, "F2 SAVE    F3 FIND    F5 GOTO LINE", MC_WHITE, MC_BLUE);
    edit_help_row(6, "F7 FIND NEXT    F8 SAVE AS    F9 HELP    ESC EXIT", MC_WHITE, MC_BLUE);
    edit_help_row(7, "CTRL+Z UNDO    CTRL+Y REDO", MC_WHITE, MC_BLUE);
    edit_help_row(8, "SHIFT+ARROWS SELECT    CTRL+INS COPY    SHIFT+INS PASTE", MC_WHITE, MC_BLUE);
    edit_help_row(9, "SHIFT+DEL CUT    ESC CLEARS SELECTION", MC_WHITE, MC_BLUE);
    edit_help_row(10, "ASCII TEXT ONLY; LF OR CRLF LINE ENDINGS", MC_WHITE, MC_BLUE);
    edit_help_row(11, "VDISK IS READ-ONLY; COPY TO /HOME TO SAVE", MC_WHITE, MC_BLUE);
    edit_help_row(12, "BASIC KEYWORDS, STRINGS AND COMMENTS ARE HIGHLIGHTED IN .BAS", MC_WHITE, MC_BLUE);
    edit_help_row(14, "PRESS ANY KEY TO RETURN", MC_WHITE, MC_BRIGHT_BLUE);
    for (;;) {
        int key = zx_get_key();
        if (key != 0) break;
        __asm__ __volatile__("pause");
    }
}

static int edit_confirm_leave(void) {
    if (!editor.modified) return 1;
    const char *prompt = editor.read_only ?
        "READ-ONLY: UNSAVED WORK - N=DISCARD  ESC=CANCEL" :
        "UNSAVED CHANGES - Y=SAVE  N=DISCARD  ESC=CANCEL";
    char line[EDIT_WIDTH + 1];
    edit_fill_line(line);
    (void)edit_append_text(line, 0, prompt);
    edit_draw_row(EDIT_MESSAGE_ROW, line, MC_WHITE, MC_BRIGHT_BLUE);
    for (;;) {
        int key = zx_get_key();
        if (key == 0) {
            __asm__ __volatile__("pause");
            continue;
        }
        if (key == ZX_KEY_ESCAPE || key == ZX_KEY_BREAK) return 0;
        if (key == 'n' || key == 'N') return 1;
        if (!editor.read_only && (key == 'y' || key == 'Y'))
            return edit_save() ? 1 : 0;
    }
}

static int edit_handle_key(int key) {
    switch (key) {
        case ZX_KEY_ESCAPE:
            if (editor.selection_active) {
                edit_selection_clear();
                return 0;
            }
            return edit_confirm_leave();
        case ZX_KEY_BREAK:
            return edit_confirm_leave();
        case ZX_KEY_F2:
            (void)edit_save();
            return 0;
        case ZX_KEY_F3:
            edit_selection_clear();
            edit_find_prompt();
            return 0;
        case ZX_KEY_F5:
            edit_selection_clear();
            edit_goto_prompt();
            return 0;
        case ZX_KEY_F6:
        case ZX_KEY_INSERT:
            edit_toggle_insert();
            return 0;
        case ZX_KEY_F7:
            edit_selection_clear();
            edit_find_next();
            return 0;
        case ZX_KEY_F8:
            (void)edit_save_as();
            return 0;
        case ZX_KEY_F9:
            edit_help_screen();
            return 0;
        case 26: /* Ctrl+Z */
            edit_undo();
            return 0;
        case 25: /* Ctrl+Y */
            edit_redo();
            return 0;
        case ZX_KEY_COPY:
            edit_copy_selection();
            return 0;
        case ZX_KEY_CUT:
            edit_cut_selection();
            return 0;
        case ZX_KEY_PASTE:
            edit_paste_clipboard();
            return 0;
        case ZX_KEY_SHIFT_UP:
            edit_selection_begin();
            edit_move_vertical(-1, 1);
            edit_selection_finish();
            return 0;
        case ZX_KEY_SHIFT_DOWN:
            edit_selection_begin();
            edit_move_vertical(1, 1);
            edit_selection_finish();
            return 0;
        case ZX_KEY_SHIFT_LEFT:
            edit_selection_begin();
            edit_move_left();
            edit_selection_finish();
            return 0;
        case ZX_KEY_SHIFT_RIGHT:
            edit_selection_begin();
            edit_move_right();
            edit_selection_finish();
            return 0;
        case ZX_KEY_UP:
            edit_selection_clear();
            edit_move_vertical(-1, 1);
            return 0;
        case ZX_KEY_DOWN:
            edit_selection_clear();
            edit_move_vertical(1, 1);
            return 0;
        case ZX_KEY_LEFT:
            edit_selection_clear();
            edit_move_left();
            return 0;
        case ZX_KEY_RIGHT:
            edit_selection_clear();
            edit_move_right();
            return 0;
        case ZX_KEY_HOME:
            edit_selection_clear();
            edit_move_home();
            return 0;
        case ZX_KEY_END:
            edit_selection_clear();
            edit_move_end();
            return 0;
        case ZX_KEY_PAGEUP:
            edit_selection_clear();
            edit_move_vertical(-1, EDIT_TEXT_ROWS - 1u);
            return 0;
        case ZX_KEY_PAGEDOWN:
            edit_selection_clear();
            edit_move_vertical(1, EDIT_TEXT_ROWS - 1u);
            return 0;
        case ZX_KEY_DELETE:
            edit_delete();
            return 0;
        case '\b':
            edit_backspace();
            return 0;
        case '\n':
            edit_enter();
            return 0;
        case '\t':
            edit_insert_char('\t');
            return 0;
        default:
            if (key >= 32 && key <= 126)
                edit_insert_char((unsigned char)key);
            return 0;
    }
}

static int edit_run(void) {
    edit_redraw();
    for (;;) {
        int key = zx_get_key();
        if (key == 0) {
            __asm__ __volatile__("pause");
            continue;
        }
        edit_message(editor_help);
        if (edit_handle_key(key)) return editor.ever_saved ? 1 : 0;
        edit_redraw();
    }
}

static int edit_selected_file(mc_panel *panel) {
    if (panel->selected < 0 || panel->selected >= panel->count) {
        set_status("NO ITEM SELECTED");
        return -1;
    }
    const zx_dir_entry *entry = &panel->entries[panel->selected];
    if (entry->is_directory) {
        set_status("SELECT A TEXT FILE");
        return -1;
    }
    if (is_tap_file(entry) || is_snapshot_file(entry) ||
        is_screen_file(entry) || is_rom_file(entry) || is_audio_file(entry) ||
        is_stc_file(entry) || is_elf_file(entry)) {
        set_status("BINARY FILE - USE F3 OR ENTER");
        return -1;
    }
    char path[256];
    if (!selected_path(path, panel)) {
        set_status("PATH TOO LONG");
        return -1;
    }
    if (entry->size > ZX_SYS_READ_LARGE_MAX) {
        set_status("FILE TOO LARGE TO EDIT");
        return -1;
    }
    if (!edit_load_file(path)) {
        set_status(editor.message);
        return -1;
    }
    return edit_run();
}

static void edit_or_import(mc_panel *panel) {
    if (panel->selected >= 0 && panel->selected < panel->count &&
        !panel->entries[panel->selected].is_directory &&
        is_tap_file(&panel->entries[panel->selected])) {
        open_basic(panel);
    } else {
        int result = edit_selected_file(panel);
        if (result >= 0) {
            (void)reload_panel(panel);
            set_status(result ? "FILE SAVED" : "EDITOR CLOSED");
        }
    }
}

static int show_action_menu(void) {
    static const char *const actions[] = {
        "VIEW (F3)", "EDIT (F4)", "COPY (F5)", "MOVE (F6)", "RENAME (F2)",
        "NEW DIR (F7)", "DELETE (F8)", "INFO (F9)", "REFRESH (R)", "QUIT (ESC)"
    };
    const int count = (int)(sizeof(actions) / sizeof(actions[0]));
    int selected = 0;
    int redraw = 1;
    for (;;) {
        if (redraw) {
            draw_modal_border(8, 1);
            draw_modal_row(9, "ACTIONS", MC_WHITE, MC_BLUE);
            for (int i = 0; i < count; ++i)
                draw_modal_row((unsigned int)(10 + i), actions[i],
                               i == selected ? MC_BLACK : MC_WHITE,
                               i == selected ? MC_YELLOW : MC_BLUE);
            draw_modal_row(20, "UP/DOWN  ENTER RUN  ESC CANCEL", MC_WHITE, MC_BLUE);
            draw_modal_border(21, 1);
            redraw = 0;
        }
        int key = zx_get_key();
        if (key == 0) {
            __asm__ __volatile__("pause");
            continue;
        }
        if (key == ZX_KEY_ESCAPE) return -1;
        if (key == ZX_KEY_UP) {
            if (selected > 0) { --selected; redraw = 1; }
        } else if (key == ZX_KEY_DOWN) {
            if (selected + 1 < count) { ++selected; redraw = 1; }
        } else if (key == '\n') {
            return selected;
        }
    }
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
    } else if (load_disk_state()) {
        set_status("RESTORED SESSION");
    } else {
        active_panel = 0;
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
        if (key == ZX_KEY_ESCAPE) {
            (void)save_disk_state();
            zx_exit();
        }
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
                     (is_audio_file(&panel->entries[panel->selected]) ||
                      is_stc_file(&panel->entries[panel->selected]))) {
                open_playwav(panel);
            }
            else activate_selection(panel);
        } else if (key == ZX_KEY_F3) {
            show_file(panel);
        } else if (key == ZX_KEY_F2) {
            rename_selection(panel);
        } else if (key == ZX_KEY_F4) {
            edit_or_import(panel);
        } else if (key == ZX_KEY_F10) {
            int action = show_action_menu();
            if (action >= 0) {
                draw_screen();
                if (action == 0) show_file(panel);
                else if (action == 1) edit_or_import(panel);
                else if (action == 2) copy_or_move(0);
                else if (action == 3) copy_or_move(1);
                else if (action == 4) rename_selection(panel);
                else if (action == 5) create_directory(panel);
                else if (action == 6) delete_selection(panel);
                else if (action == 7) show_item_information(panel);
                else if (action == 8) {
                    clear_marks(panel);
                    (void)reload_panel(panel);
                    set_status("DIRECTORY REFRESHED");
                } else if (action == 9) {
                    (void)save_disk_state();
                    zx_exit();
                }
            }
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
