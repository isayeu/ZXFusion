#include "zxos.h"

#define USHELL_LINE_MAX 96
#define USHELL_PATH_MAX 256
#define USHELL_DIR_MAX 512
#define USHELL_TRANSCRIPT_MAX 4096

static char shell_cwd[USHELL_PATH_MAX];
static zx_dir_entry directory[USHELL_DIR_MAX];
static char file_buffer[1024];
static char transcript[USHELL_TRANSCRIPT_MAX];
static unsigned int transcript_length;

static void transcript_append(char ch) {
    if (transcript_length + 1 >= sizeof(transcript)) {
        unsigned int drop = transcript_length / 2;
        for (unsigned int i = drop; i < transcript_length; ++i)
            transcript[i - drop] = transcript[i];
        transcript_length -= drop;
    }
    transcript[transcript_length++] = ch;
}

static void output_char(char ch) {
    (void)zx_put_char((unsigned char)ch);
    transcript_append(ch);
}

static void print_text(const char *text) {
    while (*text) output_char(*text++);
}

static void print_line(const char *text) {
    print_text(text);
    output_char('\n');
}

static void print_unsigned(unsigned long value) {
    char digits[24];
    unsigned int used = 0;
    do {
        digits[used++] = (char)('0' + value % 10);
        value /= 10;
    } while (value != 0);
    while (used) output_char(digits[--used]);
}

static int text_equal(const char *left, const char *right) {
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static unsigned int text_length(const char *text) {
    unsigned int length = 0;
    while (text[length]) ++length;
    return length;
}

static char *skip_spaces(char *text) {
    while (*text == ' ' || *text == '\t') ++text;
    return text;
}

static int next_argument(char **cursor, char *out, unsigned int capacity) {
    char *text = skip_spaces(*cursor);
    if (!*text) {
        out[0] = '\0';
        *cursor = text;
        return 0;
    }
    char quote = 0;
    if (*text == '\'' || *text == '"') quote = *text++;
    unsigned int used = 0;
    while (*text && (quote ? *text != quote : *text != ' ' && *text != '\t')) {
        if (used + 1 >= capacity) return -1;
        out[used++] = *text++;
    }
    if (quote) {
        if (*text != quote) return -1;
        ++text;
    }
    out[used] = '\0';
    *cursor = text;
    return 1;
}

static int resolve_path(const char *argument, char result[USHELL_PATH_MAX]) {
    char combined[128];
    unsigned int length = 0;
    if (argument[0] == '/') {
        for (unsigned int i = 0; argument[i]; ++i) {
            if (length + 1 >= sizeof(combined)) return 0;
            combined[length++] = argument[i];
        }
    } else {
        for (unsigned int i = 0; shell_cwd[i]; ++i) {
            if (length + 1 >= sizeof(combined)) return 0;
            combined[length++] = shell_cwd[i];
        }
        if (length > 1 && length + 1 < sizeof(combined)) combined[length++] = '/';
        for (unsigned int i = 0; argument[i]; ++i) {
            if (length + 1 >= sizeof(combined)) return 0;
            combined[length++] = argument[i];
        }
    }
    combined[length] = '\0';

    unsigned int out = 1;
    result[0] = '/';
    for (unsigned int i = 0; combined[i];) {
        while (combined[i] == '/') ++i;
        if (!combined[i]) break;
        unsigned int start = i;
        while (combined[i] && combined[i] != '/') ++i;
        unsigned int part = i - start;
        if (part == 1 && combined[start] == '.') continue;
        if (part == 2 && combined[start] == '.' && combined[start + 1] == '.') {
            if (out > 1) {
                --out;
                while (out > 1 && result[out - 1] != '/') --out;
                if (out > 1) --out;
            }
            continue;
        }
        if (out > 1) {
            if (out >= USHELL_PATH_MAX - 1) return 0;
            result[out++] = '/';
        }
        if (part > USHELL_PATH_MAX - 1 - out) return 0;
        for (unsigned int j = 0; j < part; ++j) result[out++] = combined[start + j];
    }
    result[out] = '\0';
    return 1;
}

static int directory_exists(const char *path) {
    zx_dir_entry entry;
    return zx_list_directory(path, &entry, 1) >= 0;
}

static void command_ls(char *arguments) {
    char argument[USHELL_PATH_MAX];
    char path[USHELL_PATH_MAX];
    int parsed = next_argument(&arguments, argument, sizeof(argument));
    if (parsed < 0) {
        print_line("ushell: invalid argument");
        return;
    }
    if (!resolve_path(argument, path)) {
        print_line("ushell: invalid path");
        return;
    }
    int count = zx_list_directory(path, directory, USHELL_DIR_MAX);
    if (count < 0) {
        print_line("ushell: cannot read directory");
        return;
    }
    if (count == 0) {
        print_line("directory is empty");
        return;
    }
    for (int i = 0; i < count; ++i) {
        print_text(directory[i].name);
        if (directory[i].is_directory) output_char('/');
        output_char('\n');
    }
}

static void command_cat(char *arguments) {
    char argument[USHELL_PATH_MAX];
    char path[USHELL_PATH_MAX];
    if (next_argument(&arguments, argument, sizeof(argument)) <= 0 ||
        !resolve_path(argument, path)) {
        print_line("usage: cat FILE");
        return;
    }
    int fd = zx_file_open(path, ZX_O_READ);
    if (fd < 0) {
        print_line("ushell: file not found");
        return;
    }
    int binary = 0;
    for (;;) {
        int amount = zx_file_read(fd, file_buffer, sizeof(file_buffer));
        if (amount < 0) {
            (void)zx_file_close(fd);
            print_line("ushell: read error");
            return;
        }
        if (amount == 0) break;
        for (int i = 0; i < amount; ++i) {
            unsigned char ch = (unsigned char)file_buffer[i];
            if (ch == 0 || (ch < 32 && ch != '\r' && ch != '\n' && ch != '\t')) {
                binary = 1;
                break;
            }
        }
        if (binary) break;
    }
    if (binary || zx_file_seek(fd, 0, ZX_SEEK_SET) < 0) {
        (void)zx_file_close(fd);
        print_line(binary ? "ushell: binary file" : "ushell: seek error");
        return;
    }
    int last = '\n';
    for (;;) {
        int amount = zx_file_read(fd, file_buffer, sizeof(file_buffer));
        if (amount <= 0) break;
        for (int i = 0; i < amount; ++i) {
            output_char(file_buffer[i]);
            last = (unsigned char)file_buffer[i];
        }
    }
    (void)zx_file_close(fd);
    if (last != '\n') output_char('\n');
}

static void command_cd(char *arguments) {
    char argument[USHELL_PATH_MAX];
    char path[USHELL_PATH_MAX];
    int parsed = next_argument(&arguments, argument, sizeof(argument));
    if (parsed < 0) {
        print_line("ushell: invalid argument");
        return;
    }
    if (parsed == 0) {
        argument[0] = '/';
        argument[1] = '\0';
    }
    if (!resolve_path(argument, path) || !directory_exists(path)) {
        print_line("ushell: directory not found");
        return;
    }
    if (zx_chdir(path) < 0) {
        print_line("ushell: chdir failed");
        return;
    }
    unsigned int i = 0;
    while (path[i] && i + 1 < sizeof(shell_cwd)) {
        shell_cwd[i] = path[i];
        ++i;
    }
    shell_cwd[i] = '\0';
}

static void command_df(char *arguments) {
    char argument[USHELL_PATH_MAX];
    char path[USHELL_PATH_MAX];
    int parsed = next_argument(&arguments, argument, sizeof(argument));
    if (parsed < 0) {
        print_line("ushell: invalid argument");
        return;
    }
    if (!resolve_path(argument, path)) {
        print_line("ushell: invalid path");
        return;
    }
    zx_disk_space space;
    if (zx_get_disk_space(path, &space) != 0) {
        print_line("ushell: cannot read volume");
        return;
    }
    print_text("free bytes: ");
    print_unsigned(space.free_bytes);
    print_text(" / total: ");
    print_unsigned(space.total_bytes);
    print_text("\n");
}

static void command_hostname(void) {
    char hostname[128];
    int length = zx_read_file("/ETC/HOSTNAME", hostname, sizeof(hostname));
    if (length < 0) {
        print_line("ushell: hostname unavailable");
        return;
    }
    while (length > 0 &&
           (hostname[length - 1] == '\n' || hostname[length - 1] == '\r'))
        --length;
    for (int i = 0; i < length; ++i) output_char(hostname[i]);
    output_char('\n');
}

static void command_help(void) {
    print_line("ZX Fusion user shell (prototype)");
    print_line("help clear pwd cd [PATH] ls [PATH] cat FILE");
    print_line("mkdir PATH rm PATH cp SRC DST mv SRC DST df [PATH]");
    print_line("hostname uptime echo TEXT run PROGRAM [ARGS] exit");
    print_line("a /USR/BIN name can also be typed directly");
}

static void redraw_shell_screen(void) {
    (void)zx_gfx_mode(0);
    (void)zx_console_clear();
    for (unsigned int i = 0; i < transcript_length; ++i)
        (void)zx_put_char((unsigned char)transcript[i]);
    if (transcript_length && transcript[transcript_length - 1] != '\n')
        (void)zx_put_char('\n');
}

static int copy_text(char *destination, unsigned int capacity,
                     const char *source) {
    unsigned int i = 0;
    for (; source[i]; ++i) {
        if (i + 1 >= capacity) return 0;
        destination[i] = source[i];
    }
    destination[i] = '\0';
    return 1;
}

static int set_single_argument(char *arguments, unsigned int capacity,
                               const char *path) {
    unsigned int length = text_length(path);
    if (length + 2 > capacity) return 0;
    for (unsigned int i = 0; i <= length; ++i) arguments[i] = path[i];
    arguments[length + 1] = '\0';
    return 1;
}

static void report_child_status(const char *label, const zx_process_status *status) {
    if (status->kind == ZX_PROCESS_STATUS_FAULTED ||
        (status->kind == ZX_PROCESS_STATUS_EXITED && status->value != 0)) {
        print_text("ushell: ");
        print_text(label);
        print_text(" exited with status ");
        print_unsigned(status->value);
        print_text("\n");
    }
}

static int launch_program(const char *program, char *arguments) {
    char path[USHELL_PATH_MAX];
    int has_slash = 0;
    for (unsigned int i = 0; program[i]; ++i)
        if (program[i] == '/') has_slash = 1;
    if (has_slash) {
        if (!resolve_path(program, path)) {
            print_line("ushell: invalid application path");
            return -1;
        }
    } else {
        static const char prefix[] = "/USR/BIN/";
        unsigned int used = sizeof(prefix) - 1;
        unsigned int length = text_length(program);
        if (used + length >= sizeof(path)) {
            print_line("ushell: application name too long");
            return -1;
        }
        for (unsigned int i = 0; i < used; ++i) path[i] = prefix[i];
        for (unsigned int i = 0; i < length; ++i) path[used + i] = program[i];
        path[used + length] = '\0';
    }

    char child_arguments[256];
    unsigned int child_length = 0;
    int child_argc = 0;
    char *cursor = arguments;
    for (;;) {
        char token[64];
        int result = next_argument(&cursor, token, sizeof(token));
        if (result < 0) {
            print_line("ushell: invalid arguments");
            return -1;
        }
        if (result == 0) break;
        unsigned int length = text_length(token);
        if (child_length + length + 2 > sizeof(child_arguments)) {
            print_line("ushell: too many arguments");
            return -1;
        }
        for (unsigned int i = 0; i < length; ++i)
            child_arguments[child_length++] = token[i];
        child_arguments[child_length++] = '\0';
        ++child_argc;
    }
    if (child_argc) child_arguments[child_length++] = '\0';

    char label[USHELL_PATH_MAX];
    if (!copy_text(label, sizeof(label), program)) return -1;
    int launched = 0;
    for (;;) {
        int pid = zx_spawn_args(path, child_argc ? child_arguments : 0, 0);
        if (pid < 0) {
            if (!launched) return 0;
            redraw_shell_screen();
            print_line("ushell: chain application not found");
            return 1;
        }
        launched = 1;
        zx_process_status status;
        (void)zx_wait(pid, &status);
        char next_path[USHELL_PATH_MAX];
        int chain = zx_take_chain_target(next_path, sizeof(next_path));
        const char *chain_app = 0;
        const char *chain_label = 0;
        int chain_argc = 0;
        if (chain == ZX_CHAIN_BASIC) {
            chain_app = "/USR/BIN/BASIC.ELF";
            chain_label = "basic";
            chain_argc = 1;
        } else if (chain == ZX_CHAIN_SPECTRUM) {
            chain_app = "/USR/BIN/ZX48.ELF";
            chain_label = "zx48";
            chain_argc = 1;
        } else if (chain == ZX_CHAIN_PLAYWAV) {
            chain_app = "/USR/BIN/PLAYWAV.ELF";
            chain_label = "playwav";
            chain_argc = 1;
        } else if (chain == ZX_CHAIN_FILE_MANAGER) {
            chain_app = "/USR/BIN/ZXFM.ELF";
            chain_label = "zxfm";
        }
        if (chain_app) {
            (void)zx_gfx_mode(0);
            (void)zx_console_clear();
            if (!copy_text(path, sizeof(path), chain_app) ||
                (chain_argc &&
                 !set_single_argument(child_arguments,
                                      sizeof(child_arguments), next_path)) ||
                !copy_text(label, sizeof(label), chain_label)) {
                redraw_shell_screen();
                print_line("ushell: chain path too long");
                return 1;
            }
            child_argc = chain_argc;
            continue;
        }
        redraw_shell_screen();
        report_child_status(label, &status);
        return 1;
    }
}

static int execute_command(char *line) {
    char command[16];
    char *text = skip_spaces(line);
    unsigned int command_length = 0;
    while (*text && *text != ' ' && *text != '\t') {
        if (command_length + 1 >= sizeof(command)) {
            print_line("ushell: command too long");
            return 1;
        }
        char ch = *text++;
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        command[command_length++] = ch;
    }
    command[command_length] = '\0';
    text = skip_spaces(text);
    if (!command[0]) return 1;

    if (text_equal(command, "help")) command_help();
    else if (text_equal(command, "clear")) {
        if (zx_console_clear() < 0) print_line("ushell: clear failed");
        else transcript_length = 0;
    } else if (text_equal(command, "pwd")) print_line(shell_cwd);
    else if (text_equal(command, "cd")) command_cd(text);
    else if (text_equal(command, "ls")) command_ls(text);
    else if (text_equal(command, "cat")) command_cat(text);
    else if (text_equal(command, "df")) command_df(text);
    else if (text_equal(command, "hostname")) command_hostname();
    else if (text_equal(command, "uptime")) {
        print_text("uptime seconds: ");
        print_unsigned(zx_ticks() / 100);
        print_text("\n");
    } else if (text_equal(command, "echo")) print_line(text);
    else if (text_equal(command, "exit") || text_equal(command, "quit")) return 0;
    else if (text_equal(command, "run")) {
        char program[USHELL_PATH_MAX];
        if (next_argument(&text, program, sizeof(program)) <= 0) {
            print_line("usage: run PROGRAM [ARGS]");
        } else {
            int result = launch_program(program, text);
            if (result == 0) print_line("ushell: run: application not found");
        }
    } else if (text_equal(command, "mkdir") || text_equal(command, "rm")) {
        char argument[USHELL_PATH_MAX], path[USHELL_PATH_MAX];
        if (next_argument(&text, argument, sizeof(argument)) <= 0 ||
            !resolve_path(argument, path)) {
            print_line("ushell: invalid path");
        } else if (text_equal(command, "mkdir")) {
            print_line(zx_make_directory(path) == 0 ? "done" : "ushell: mkdir failed");
        } else {
            print_line(zx_delete_path(path) == 0 ? "done" : "ushell: rm failed");
        }
    } else if (text_equal(command, "cp") || text_equal(command, "mv")) {
        char source_arg[USHELL_PATH_MAX], destination_arg[USHELL_PATH_MAX];
        char source[USHELL_PATH_MAX], destination[USHELL_PATH_MAX];
        if (next_argument(&text, source_arg, sizeof(source_arg)) <= 0 ||
            next_argument(&text, destination_arg, sizeof(destination_arg)) <= 0 ||
            !resolve_path(source_arg, source) ||
            !resolve_path(destination_arg, destination)) {
            print_line("usage: cp SOURCE DEST | mv SOURCE DEST");
        } else {
            int result = text_equal(command, "cp") ?
                zx_copy_file_overwrite(source, destination) :
                zx_move_file_overwrite(source, destination);
            print_line(result == 0 ? "done" : "ushell: operation failed");
        }
    } else {
        int result = launch_program(command, text);
        if (result == 0) print_line("ushell: unknown command; try help");
    }
    return 1;
}

void zx_main(void) {
    if (zx_getcwd(shell_cwd, sizeof(shell_cwd)) < 0) {
        shell_cwd[0] = '/';
        shell_cwd[1] = '\0';
    }
    (void)zx_console_clear();
    print_text("ZX FUSION USER SHELL\n");
    print_line("type help for commands, exit to return to the kernel shell");
    char line[USHELL_LINE_MAX];
    for (;;) {
        int length = zx_readline_prompt("ushell> ", line, sizeof(line));
        if (length < 0) break;
        if (length == 0) continue;
        for (int i = 0; i < length; ++i)
            if (line[i] >= 'A' && line[i] <= 'Z')
                line[i] = (char)(line[i] - 'A' + 'a');
        if (!execute_command(line)) break;
    }
    print_line("bye");
    zx_exit();
}
