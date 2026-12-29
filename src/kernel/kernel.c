#include "../boot/bootinfo.h"
#include "interrupts.h"
#include "memory.h"
#include "tty.h"
#include "elf64.h"
#include "ahci.h"
#include "ac97.h"
#include "acpi.h"
#include "vfs.h"
#include "net.h"
#include "../abi/syscall.h"

#define CONSOLE_CONTENT_TOP 92u
#define SHELL_HISTORY_SIZE 16u
#define HISTORY_FILE_SIZE 4096u
#define HISTORY_SLOT_SIZE 2048u
#define HISTORY_SLOT_CHECKSUM 2044u
#define SSHD_LOG_CAPACITY 4096u
#define CONSOLE_KEY_COMPLETE 0x11cu

typedef unsigned short zx_u16;

/* Read by interrupts.S.  Non-zero only when CR4.SMAP is active. */
volatile unsigned char smap_active;
/* Read by interrupts.S after syscall_dispatch to schedule a blocking wait. */
volatile unsigned char syscall_schedule_pending;

static void debug_write(const char *text) {
    while (*text != '\0') {
        __asm__ __volatile__("outb %0, $0xe9" : : "a"(*text++));
    }
}

static zx_audit_entry audit_ring[ZX_AUDIT_CAPACITY];
static unsigned int audit_head;
static unsigned int audit_count;
static zx_u64 audit_sequence;

static void audit_event(unsigned int type, unsigned int pid, zx_u64 value) {
    unsigned int index;
    if (audit_count == ZX_AUDIT_CAPACITY) {
        index = audit_head;
        audit_head = (audit_head + 1) % ZX_AUDIT_CAPACITY;
    } else {
        index = (audit_head + audit_count) % ZX_AUDIT_CAPACITY;
        ++audit_count;
    }
    zx_audit_entry *entry = &audit_ring[index];
    entry->sequence = ++audit_sequence;
    entry->tick = timer_ticks();
    entry->pid = pid;
    entry->type = type;
    entry->value = value;
}

zx_u64 __stack_chk_guard;

/* Called from entry.S before the first stack-protected C function. */
__attribute__((no_stack_protector))
void stack_guard_init(void) {
    zx_u64 guard = 0x00a5c3e1f2d4b600ULL;
    zx_u32 eax = 1, ebx, ecx = 0, edx;
    __asm__ __volatile__("cpuid" : "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx));
    (void)ebx;
    (void)edx;
    if ((ecx & (1u << 30)) != 0) {
        zx_u64 random = 0;
        unsigned char available = 0;
        __asm__ __volatile__("rdrand %0; setc %1"
                             : "=&r"(random), "=m"(available) : : "cc");
        zx_u64 candidate = random & ~0xffULL;
        if (available && candidate) guard = candidate;
    }
    __stack_chk_guard = guard;
}

__attribute__((no_stack_protector, noreturn))
void __stack_chk_fail(void) {
    debug_write("ZX Fusion: stack canary failed\r\n");
    for (;;) __asm__ __volatile__("cli; hlt");
}

static void debug_write_ipv4(const unsigned char address[4]) {
    for (unsigned int i = 0; i < 4; ++i) {
        if (i != 0) debug_write(".");
        char text[4] = {0, 0, 0, 0};
        unsigned int value = address[i];
        if (value >= 100) {
            text[0] = (char)('0' + value / 100);
            text[1] = (char)('0' + (value / 10) % 10);
            text[2] = (char)('0' + value % 10);
        } else if (value >= 10) {
            text[0] = (char)('0' + value / 10);
            text[1] = (char)('0' + value % 10);
        } else {
            text[0] = (char)('0' + value);
        }
        debug_write(text);
    }
}

static volatile zx_u32 *console_pixels;
static zx_u32 console_width, console_height, console_stride;
enum { ZX_CONSOLE_LIMIT = 3 };
#define ZX_CONSOLE_LINE_HISTORY 128u
typedef struct {
    char left[16];
    char right[96];
    unsigned int right_x;
    zx_u32 left_color;
    zx_u32 right_color;
} zx_console_line;
typedef struct {
    int gfx_active;
    unsigned char bitmap[6144];
    unsigned char udg[21 * 8];
    zx_u64 gfx_flash_phase;
    unsigned int ink, paper, text_x, text_y;
    unsigned int text_bright, text_inverse;
    unsigned int border;
    unsigned char border_lines[312];
    unsigned char border_right[192];
    unsigned char border_left_detail[192 * ZX_BORDER_DETAIL_SAMPLES];
    unsigned char border_right_detail[192 * ZX_BORDER_DETAIL_SAMPLES];
    unsigned char border_scan[ZX_BORDER_FULL_LINES * ZX_BORDER_SCAN_STRIDE];
    unsigned char border_wrap[ZX_BORDER_DETAIL_SAMPLES];
    unsigned int border_first_line;
    unsigned int border_total_lines;
    unsigned int border_line_len;
    int border_raster_active;
    int border_detail_active;
    int border_full_active;
    unsigned int gfx_scale_override;
    unsigned int cursor_x, cursor_y, cursor_color;
    int cursor_visible;
    zx_u64 cursor_blink_phase;
    zx_u32 line_x, line_y, line_length;
    int line_active;
    int input_editing;
    zx_u32 input_start_x, input_len, input_pos;
    zx_u32 input_gfx_x, input_gfx_y;
    char input_buffer[96];
    zx_u64 input_blink_phase;
} zx_graphics;
#define ZX_CONSOLE_CELL_COUNT (32u * 24u)
typedef struct {
    unsigned char valid[ZX_CONSOLE_CELL_COUNT];
    unsigned char attributes[ZX_CONSOLE_CELL_COUNT];
    unsigned char ink[ZX_CONSOLE_CELL_COUNT];
    unsigned char paper[ZX_CONSOLE_CELL_COUNT];
    unsigned char native_colors[ZX_CONSOLE_CELL_COUNT];
    unsigned short pixels[ZX_CONSOLE_CELL_COUNT][18];
} zx_console_cell_snapshot;
typedef struct zx_console_cell_history_node {
    struct zx_console_cell_history_node *next;
    zx_console_cell_snapshot snapshot;
} zx_console_cell_history_node;
typedef struct {
    zx_u32 *screen;
    zx_u32 *user_screen;
    zx_graphics *graphics;
    zx_u32 row;
    zx_u32 prompt_row;
    zx_tty tty;
    zx_console_cell_history_node *cell_history_head;
    zx_console_cell_history_node *cell_history_tail;
    unsigned int cell_history_count;
    char output_line[96];
    unsigned int output_length;
    unsigned char output_ansi_state;
    unsigned int output_ansi_param;
    unsigned char output_ansi_have_param;
    char draft[96];
    unsigned int draft_offset;
    char cwd[64];
    char commands[SHELL_HISTORY_SIZE][96];
    unsigned int command_count;
    unsigned int command_next;
    zx_u32 command_generation;
    unsigned char command_ready;
    zx_console_line lines[ZX_CONSOLE_LINE_HISTORY];
    unsigned int line_count;
    unsigned int line_next;
    unsigned int scroll_offset;
    unsigned char scroll_active;
    unsigned char attributes[768];
    unsigned short (*cell_pixels)[18];
    unsigned char cell_valid[32 * 24];
    unsigned char cell_ink[32 * 24];
    unsigned char cell_paper[32 * 24];
    unsigned char cell_native[32 * 24];
    zx_u64 flash_phase;
    unsigned char app_fullscreen;
    zx_u32 foreground_pid;
    zx_u32 user_shell_pid;
    zx_u32 user_shell_row;
    unsigned char foreground_faulted;
    unsigned char initialized;
} zx_console;
static zx_console consoles[ZX_CONSOLE_LIMIT];
static zx_console *active_console = &consoles[0];
#define console_y (active_console->row)
#define prompt_y (active_console->prompt_row)
#define input_line (active_console->tty.editor.line)
#define input_length (active_console->tty.editor.length)
#define input_cursor (active_console->tty.editor.cursor)
#define history_draft (active_console->draft)
#define history_offset (active_console->draft_offset)
#define current_directory (active_console->cwd)
#define command_history (active_console->commands)
#define history_count (active_console->command_count)
#define history_next (active_console->command_next)
#define history_generation (active_console->command_generation)
#define history_file_ready (active_console->command_ready)
#define zx_attributes (active_console->attributes)
#define console_cell_pixels (active_console->cell_pixels)
#define console_cell_valid (active_console->cell_valid)
#define console_cell_ink (active_console->cell_ink)
#define console_cell_paper (active_console->cell_paper)
#define console_cell_native_colors (active_console->cell_native)
#define console_flash_phase (active_console->flash_phase)
#define app_console_fullscreen (active_console->app_fullscreen)
#define zx_gfx_active (active_console->graphics->gfx_active)
#define zx_bitmap (active_console->graphics->bitmap)
#define zx_udg (active_console->graphics->udg)
#define zx_gfx_flash_phase (active_console->graphics->gfx_flash_phase)
#define zx_ink (active_console->graphics->ink)
#define zx_paper (active_console->graphics->paper)
#define zx_text_x (active_console->graphics->text_x)
#define zx_text_y (active_console->graphics->text_y)
#define zx_text_bright (active_console->graphics->text_bright)
#define zx_text_inverse (active_console->graphics->text_inverse)
#define zx_border (active_console->graphics->border)
#define zx_border_lines (active_console->graphics->border_lines)
#define zx_border_right (active_console->graphics->border_right)
#define zx_border_left_detail (active_console->graphics->border_left_detail)
#define zx_border_right_detail (active_console->graphics->border_right_detail)
#define zx_border_scan (active_console->graphics->border_scan)
#define zx_border_wrap (active_console->graphics->border_wrap)
#define zx_border_first_line (active_console->graphics->border_first_line)
#define zx_border_total_lines (active_console->graphics->border_total_lines)
#define zx_border_line_len (active_console->graphics->border_line_len)
#define zx_border_raster_active (active_console->graphics->border_raster_active)
#define zx_border_detail_active (active_console->graphics->border_detail_active)
#define zx_border_full_active (active_console->graphics->border_full_active)
#define zx_gfx_scale_override (active_console->graphics->gfx_scale_override)
#define zx_cursor_x (active_console->graphics->cursor_x)
#define zx_cursor_y (active_console->graphics->cursor_y)
#define zx_cursor_color (active_console->graphics->cursor_color)
#define zx_cursor_visible (active_console->graphics->cursor_visible)
#define zx_cursor_blink_phase (active_console->graphics->cursor_blink_phase)
#define app_line_x (active_console->graphics->line_x)
#define app_line_y (active_console->graphics->line_y)
#define app_line_length (active_console->graphics->line_length)
#define app_line_active (active_console->graphics->line_active)
#define app_input_editing (active_console->graphics->input_editing)
#define app_input_start_x (active_console->graphics->input_start_x)
#define app_input_length (active_console->graphics->input_len)
#define app_input_cursor (active_console->graphics->input_pos)
#define zx_input_gfx_x (active_console->graphics->input_gfx_x)
#define zx_input_gfx_y (active_console->graphics->input_gfx_y)
#define app_input_buffer (active_console->graphics->input_buffer)
#define app_input_blink_phase (active_console->graphics->input_blink_phase)
static unsigned char shell_file_buffer[32768];
static zx_u64 shell_cursor_blink_phase = ~0ULL;
static unsigned char keyboard_held_character[256];
static unsigned char keyboard_held[256];
static char pending_basic_path[64];
static char pending_spectrum_path[64];
static char pending_playwav_path[64];
static unsigned char file_manager_state[2048];
static unsigned int file_manager_state_size;
static int file_manager_state_valid;
static int return_to_file_manager;
static int file_manager_restore_pending;
static int normalize_path(const char *argument, char result[64]);
static void shell_complete_input(void);
static void console_timer_indicator(zx_u64 phase);
static unsigned char app_image[512 * 1024] __attribute__((aligned(4096)));
static int disk_ready;
static int console_ready;
static int sshd_autostart_pending;
static int cpu_rdrand_available;
static volatile int app_active;
static volatile int app_faulted;
static volatile zx_u64 app_fault_vector;
/* A foreground launch performs ELF mapping, VFS and console setup on the
 * shell's kernel stack.  Keep the saved interrupt frame at the bottom of a
 * generously sized stack so that this deep path cannot overwrite it before
 * the scheduler returns through iretq. */
enum { ZX_PROCESS_LIMIT = 8, ZX_PROCESS_STACK_SIZE = 32768 };
#define ZX_PROCESS_ARGS_MAX 256
#define ZX_PROCESS_ENV_MAX 256
/* Double-NUL-terminated argv/env vectors: each string is NUL-terminated and
   the vector ends with an additional empty string. */
static const char default_environment[] =
    "HOME=/HOME\0PATH=/USR/BIN\0USER=zx\0";
#define ZX_USER_STACK_WINDOW_BOTTOM 0x00bf0000ULL
#define ZX_USER_STACK_WINDOW_TOP    0x00c00000ULL
#define ZX_USER_STACK_PAGES 8u
#define ZX_HEAP_BITMAP_WORDS ((ZX_USER_HEAP_PAGES + 63u) / 64u)
enum { ZX_PROCESS_FREE, ZX_PROCESS_READY, ZX_PROCESS_RUNNING,
       ZX_PROCESS_SLEEPING, ZX_PROCESS_ZOMBIE };
typedef struct {
    zx_u64 r15, r14, r13, r12, r11, r10, r9, r8;
    zx_u64 rdi, rsi, rbp, rbx, rdx, rcx, rax;
    zx_u64 vector, error, rip, cs, rflags, user_rsp, ss;
} zx_interrupt_frame;
#define ZX_CHILD_RESULT_LIMIT 16
#define ZX_CHANNEL_LIMIT 8
#define ZX_CHANNEL_HANDLE_LIMIT 8
#define ZX_CHANNEL_MESSAGES 8
#define ZX_CHANNEL_MESSAGE_MAX 256
typedef struct {
    unsigned char messages[ZX_CHANNEL_MESSAGES][ZX_CHANNEL_MESSAGE_MAX];
    unsigned int lengths[ZX_CHANNEL_MESSAGES];
    unsigned char handle_kinds[ZX_CHANNEL_MESSAGES];
    unsigned char handle_slots[ZX_CHANNEL_MESSAGES];
    unsigned char handle_rights[ZX_CHANNEL_MESSAGES];
    unsigned int head;
    unsigned int count;
    unsigned int refcount;
} zx_channel;
#define ZX_PIPE_LIMIT 8
#define ZX_PIPE_HANDLE_LIMIT 8
typedef struct {
    unsigned char *buffer;
    unsigned int head;
    unsigned int count;
    unsigned int read_refs;
    unsigned int write_refs;
} zx_pipe;
#define ZX_SHM_LIMIT 8
#define ZX_SHM_HANDLE_LIMIT 8
typedef struct {
    unsigned char *memory;
    unsigned int pages;
    unsigned int refcount;
} zx_shm;
typedef struct {
    zx_u32 pid;
    unsigned int kind;
    unsigned int value;
} zx_child_result;
typedef struct {
    zx_address_space address_space;
    elf64_lazy_range lazy_ranges[ELF64_LAZY_RANGE_LIMIT];
    unsigned int lazy_range_count;
    zx_u64 saved_frame;
    zx_u64 kernel_stack_top;
    zx_u64 wake_tick;
    zx_u32 pid;
    zx_u32 parent_pid;
    unsigned int priority;
    zx_u32 terminal_handle;
    zx_console *console;
    unsigned char state;
    unsigned char faulted;
    unsigned char foreground;
    unsigned char foreground_root;
    unsigned char stopped;
    unsigned char managed;
    unsigned char shell;
    unsigned char exit_published;
    unsigned int exit_kind;
    unsigned int exit_status;
    char name[32];
    char arguments[ZX_PROCESS_ARGS_MAX];
    char environment[ZX_PROCESS_ENV_MAX];
    unsigned int arguments_length;
    unsigned int environment_length;
    zx_child_result child_results[ZX_CHILD_RESULT_LIMIT];
    unsigned int child_result_count;
    zx_u64 heap_bitmap[ZX_HEAP_BITMAP_WORDS];
    unsigned char channel_handles[ZX_CHANNEL_HANDLE_LIMIT];
    unsigned char pipe_handles[ZX_PIPE_HANDLE_LIMIT];
    unsigned char shm_handles[ZX_SHM_HANDLE_LIMIT];
    unsigned char shm_map_start[ZX_SHM_HANDLE_LIMIT];
    unsigned char shm_map_pages[ZX_SHM_HANDLE_LIMIT];
    unsigned char channel_rights[ZX_CHANNEL_HANDLE_LIMIT];
    unsigned char pipe_rights[ZX_PIPE_HANDLE_LIMIT];
    unsigned char shm_rights[ZX_SHM_HANDLE_LIMIT];
    zx_u64 user_stack_top;
    int wait_channel;
    unsigned int wait_channel_mask;
    int wait_pipe;
    unsigned char wait_pipe_write;
    unsigned int capabilities;
    unsigned int child_capabilities;
} zx_process;

enum { ZX_PTY_LIMIT = 4 };
/* One full 6912-byte ZX screen is 13824 bytes in ASCII-hex plus framing.
 * 16 KiB per PTY covers that frame and keeps the kernel BSS within the fixed
 * low-memory layout. */
enum { ZX_PTY_GRAPHICS_BUFFER_MAX = 16384 };
typedef struct {
    zx_u32 handle, owner_pid, child_pid;
    unsigned int child_slot;
    zx_tty tty;
    /* Graphics protocol data is kept separate from the interactive TTY ring.
     * A full ZX screen expands to more than 14 KiB as ASCII-hex, so it must
     * not be rejected just because the 4 KiB line-oriented ring is busy. */
    unsigned char graphics_output[ZX_PTY_GRAPHICS_BUFFER_MAX];
    unsigned int graphics_output_head;
    unsigned int graphics_output_count;
    unsigned char active;
} zx_pty;
static zx_process processes[ZX_PROCESS_LIMIT];
static zx_pty process_terminals[ZX_PTY_LIMIT];
static zx_channel channels[ZX_CHANNEL_LIMIT];
static zx_pipe pipes[ZX_PIPE_LIMIT];
static zx_shm shm_objects[ZX_SHM_LIMIT];
static zx_u32 next_terminal_handle = 1;
static unsigned char process_kernel_stacks[ZX_PROCESS_LIMIT][ZX_PROCESS_STACK_SIZE]
    __attribute__((aligned(16)));
static int current_process = -1;
static zx_u64 scheduler_idle_frame;
volatile unsigned char scheduler_idle_safe;
static unsigned char scheduler_idle_turn;
static int scheduler_last_process = -1;
static unsigned char sshd_host_seed[32];
static int sshd_host_seed_ready;
static unsigned char sshd_password[32];
static int sshd_password_ready;
static unsigned char sshd_authorized_key[32];
static int sshd_authorized_key_ready;
static char sshd_log_buffer[SSHD_LOG_CAPACITY];
static unsigned int sshd_log_length;
static int sshd_log_loaded;
static zx_u32 next_process_pid = 1;
static unsigned int stack_aslr_counter;
static unsigned int heap_aslr_counter;
static unsigned int image_aslr_counter;
static zx_u32 speaker_tone_owner;
zx_u64 scheduler_syscall_exit(zx_u64 frame_pointer);
zx_u64 scheduler_fault(zx_u64 frame_pointer);
zx_u64 scheduler_syscall_switch(zx_u64 frame_pointer);
int scheduler_has_live_processes(void);
static int process_spawn(const char *path, const char *arguments,
                         unsigned int arguments_length,
                         const char *environment,
                         unsigned int environment_length);
static zx_pty *terminal_owned(unsigned int handle, unsigned int owner_pid);
static int process_user_range_mapped(zx_u64 address, zx_u64 length);
static int process_user_range_writable(zx_u64 address, zx_u64 length);
static void process_close_channels(unsigned int index);
static void process_close_pipes(unsigned int index);
static void process_close_shm(unsigned int index);
static void pipe_release_endpoint(unsigned int slot, int write_end);
static void shm_object_release(unsigned int slot);

static int current_process_is_sshd(void) {
    static const char name[] = "/USR/BIN/SSHD.ELF";
    if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT) return 0;
    for (unsigned int i = 0; i < sizeof(name); ++i)
        if (processes[current_process].name[i] != name[i]) return 0;
    return 1;
}

/* FPUTEST is an opt-in diagnostic binary. Mirror only its fixed result line
 * to the debug log so headless VM regressions can verify the exact outcome
 * without exposing arbitrary application output. */
static int current_process_is_fputest(void) {
    static const char name[] = "/MNT/VDISK/FPUTEST.ELF";
    if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT) return 0;
    for (unsigned int i = 0; i < sizeof(name); ++i) {
        char left = processes[current_process].name[i];
        char right = name[i];
        if (left >= 'a' && left <= 'z') left -= 'a' - 'A';
        if (right >= 'a' && right <= 'z') right -= 'a' - 'A';
        if (left != right) return 0;
    }
    return 1;
}

/* A native emulator may replace only its bounded diagnostic file outside
 * /HOME. This does not grant applications general access to /VAR/LOG. */
static int current_process_can_write_zx48_log(const char *path, zx_u64 size) {
    static const char name[] = "/USR/BIN/ZX48.ELF";
    static const char log[] = "/VAR/LOG/ZX48.LOG";
    static const char math[] = "/VAR/LOG/ZX48.MATH";
    if (size > 8192u || current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
        return 0;
    /* FAT app lookup is case-insensitive and permits omitting .ELF. Match
     * those same spellings without granting access to another directory. */
    for (unsigned int i = 0; i < sizeof(name); ++i) {
        char ch = processes[current_process].name[i];
        if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        if (i == sizeof(name) - 5 && ch == 0) break;
        if (ch != name[i]) return 0;
    }
    int log_match = 1, math_match = 1;
    for (unsigned int i = 0; i < sizeof(log); ++i) {
        char ch = path[i];
        if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        if (ch != log[i]) log_match = 0;
        if (ch != math[i]) math_match = 0;
    }
    return log_match || math_match;
}

static int cpu_disable_osxsave(void) {
    zx_u64 cr4;
    __asm__ __volatile__("mov %%cr4, %0" : "=r"(cr4));
    if ((cr4 & (1ULL << 18)) == 0) return 0;
    cr4 &= ~(1ULL << 18);
    __asm__ __volatile__("mov %0, %%cr4" : : "r"(cr4) : "memory");
    return 1;
}

static void cpu_enable_smep_smap(void) {
    unsigned int max_leaf, ebx, ecx, edx;
    __asm__ __volatile__("cpuid"
                         : "=a"(max_leaf), "=b"(ebx), "=c"(ecx), "=d"(edx)
                         : "a"(0u));
    (void)ebx; (void)ecx; (void)edx;
    if (max_leaf < 7u) {
        debug_write("ZX Fusion: CPU has no leaf 7; SMEP/SMAP unavailable\r\n");
        return;
    }
    unsigned int leaf7_ebx, leaf7_eax, leaf7_ecx, leaf7_edx;
    __asm__ __volatile__("cpuid"
                         : "=a"(leaf7_eax), "=b"(leaf7_ebx),
                           "=c"(leaf7_ecx), "=d"(leaf7_edx)
                         : "a"(7u), "c"(0u));
    (void)leaf7_eax; (void)leaf7_ecx; (void)leaf7_edx;
    int smep_supported = (leaf7_ebx & (1u << 7)) != 0;
    int smap_supported = (leaf7_ebx & (1u << 20)) != 0;
    zx_u64 cr4;
    __asm__ __volatile__("mov %%cr4, %0" : "=r"(cr4));
    zx_u64 wanted = cr4;
    if (smep_supported) wanted |= 1ULL << 20;
    if (smap_supported) wanted |= 1ULL << 21;
    if (wanted != cr4)
        __asm__ __volatile__("mov %0, %%cr4" : : "r"(wanted) : "memory");
    smap_active = (smap_supported && (wanted & (1ULL << 21))) ? 1 : 0;
    if (smep_supported)
        debug_write("ZX Fusion: SMEP enabled in CR4\r\n");
    else
        debug_write("ZX Fusion: CPU lacks SMEP; SMEP not enabled\r\n");
    if (smap_active)
        debug_write("ZX Fusion: SMAP enabled in CR4\r\n");
    else
        debug_write("ZX Fusion: CPU lacks SMAP; SMAP not enabled\r\n");
}

static int cpu_has_rdrand(void) {
    zx_u32 eax = 1, ebx, ecx = 0, edx;
    __asm__ __volatile__("cpuid" : "+a"(eax), "=b"(ebx), "+c"(ecx), "=d"(edx));
    (void)ebx;
    (void)edx;
    return (ecx & (1u << 30)) != 0;
}

static int cpu_random_u64(zx_u64 *value) {
    unsigned char available;
    __asm__ __volatile__("rdrand %0; setc %1"
                         : "=&r"(*value), "=m"(available) : : "cc");
    return available != 0;
}
/* Preserve Ctrl+C when a polling syscall consumes its scan code before BASIC
 * reaches ZX_SYS_CHECK_BREAK (for example, while executing PAUSE/INKEY$). */
static volatile int keyboard_break_pending;
static volatile int console_switch_pending = -1;
static void console_error(const char *message);
static void console_clear(void);
static void console_clear_screen(void);
static void console_save_screen(zx_console *console);
static void console_restore_screen(zx_console *console);
static void console_prompt(void);
static void console_scrollback_exit(void);
static void console_refresh_input(void);
static void app_refresh_input(void);
static void app_update_input_cursor(void);
static unsigned int path_arguments(char *buffer, const char *path) {
    unsigned int i = 0;
    while (path[i] && i + 2 < ZX_PROCESS_ARGS_MAX) {
        buffer[i] = path[i];
        ++i;
    }
    buffer[i] = '\0';
    buffer[i + 1] = '\0';
    return i + 2;
}

static void run_application(const char *name, const char *arguments,
                            unsigned int arguments_length);
static int keyboard_translate_scancode(unsigned char scan);
static int string_equal(const char *a, const char *b) {
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}
static int keyboard_translate_event(unsigned char scan, unsigned char *pressed);
static int keyboard_current_character(void);
static unsigned int spectrum_keyboard_in(unsigned int port);
static unsigned int host_game_controls(void);

static void debug_hex(zx_u64 value) {
    static const char digits[] = "0123456789ABCDEF";
    for (int shift = 60; shift >= 0; shift -= 4) {
        char digit[2] = {digits[(value >> shift) & 0x0f], 0};
        debug_write(digit);
    }
}

typedef struct __attribute__((packed)) {
    zx_u16 offset_low;
    zx_u16 selector;
    unsigned char ist;
    unsigned char attributes;
    zx_u16 offset_middle;
    zx_u32 offset_high;
    zx_u32 reserved;
} idt_entry;

typedef struct __attribute__((packed)) {
    zx_u16 limit;
    zx_u64 base;
} idt_register;

static idt_entry idt[256];
extern void *isr_stub_table[32];
extern void *irq_stub_table[16];
extern void syscall_stub(void);
extern void gdt_load(const void *gdtr);
extern void user_enter(zx_u64 entry, zx_u64 user_stack, zx_u64 initial_frame);

typedef struct __attribute__((packed)) {
    zx_u32 reserved0;
    zx_u64 rsp0, rsp1, rsp2;
    zx_u64 reserved1;
    zx_u64 ist1, ist2, ist3, ist4, ist5, ist6, ist7;
    zx_u64 reserved2;
    zx_u16 reserved3;
    zx_u16 io_map_base;
} task_state_segment;

typedef struct __attribute__((packed)) {
    zx_u16 limit;
    zx_u64 base;
} descriptor_register;

static zx_u64 gdt[7] __attribute__((aligned(16)));
static task_state_segment tss;

static void arch_init(void) {
    gdt[0] = 0;
    gdt[1] = 0x00af9a000000ffffULL; /* kernel code */
    gdt[2] = 0x00cf92000000ffffULL; /* kernel data */
    gdt[3] = 0x00cff2000000ffffULL; /* user data */
    gdt[4] = 0x00affa000000ffffULL; /* user code */
    tss.rsp0 = 0x9e0000ULL;
    tss.io_map_base = sizeof(tss);
    zx_u64 base = (zx_u64)&tss;
    zx_u64 limit = sizeof(tss) - 1;
    gdt[5] = (limit & 0xffff) | ((base & 0xffffff) << 16) |
             (0x89ULL << 40) | ((limit & 0xf0000) << 32) |
             ((base & 0xff000000ULL) << 32);
    gdt[6] = base >> 32;
    descriptor_register gdtr = {(zx_u16)(sizeof(gdt) - 1), (zx_u64)gdt};
    gdt_load(&gdtr);
    zx_u16 tss_selector = 0x28;
    __asm__ __volatile__("ltr %0" : : "r"(tss_selector));
}

static void idt_set_gate(unsigned int vector, zx_u64 address, zx_u16 selector) {
    idt[vector].offset_low = (zx_u16)address;
    idt[vector].selector = selector;
    idt[vector].ist = 0;
    idt[vector].attributes = 0x8e;
    idt[vector].offset_middle = (zx_u16)(address >> 16);
    idt[vector].offset_high = (zx_u32)(address >> 32);
    idt[vector].reserved = 0;
}

static void idt_init(void) {
    for (unsigned int vector = 0; vector < 32; ++vector)
        idt_set_gate(vector, (zx_u64)isr_stub_table[vector], 0x08);
    for (unsigned int irq = 0; irq < 16; ++irq)
        idt_set_gate(32 + irq, (zx_u64)irq_stub_table[irq], 0x08);
    idt_set_gate(0x80, (zx_u64)syscall_stub, 0x08);
    idt[0x80].attributes = 0xee; /* present, DPL 3, 64-bit interrupt gate */
    idt_register idtr = {(zx_u16)(sizeof(idt) - 1), (zx_u64)idt};
    __asm__ __volatile__("lidt %0" : : "m"(idtr));
}

static void copy_kernel_string(char *destination, unsigned int capacity,
                               const char *source) {
    unsigned int i = 0;
    if (capacity == 0) return;
    while (i + 1 < capacity && source[i]) {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = '\0';
}

static void sshd_log_append(const char *message, unsigned int length) {
    static const char path[] = "/VAR/LOG/SSHD.LOG";
    if (!disk_ready || message == 0 || length == 0) return;
    if (!sshd_log_loaded) {
        zx_u32 stored = 0;
        if (vfs_read_file(path, sshd_log_buffer,
                            sizeof(sshd_log_buffer), &stored))
            sshd_log_length = stored;
        sshd_log_loaded = 1;
    }

    char record[128];
    unsigned int used = 0;
    record[used++] = '[';
    zx_u64 ticks = timer_ticks();
    char digits[20];
    unsigned int digit_count = 0;
    do {
        digits[digit_count++] = (char)('0' + ticks % 10);
        ticks /= 10;
    } while (ticks && digit_count < sizeof(digits));
    while (digit_count) record[used++] = digits[--digit_count];
    record[used++] = ']';
    record[used++] = ' ';
    for (unsigned int i = 0; i < length && used + 2 < sizeof(record); ++i) {
        unsigned char ch = (unsigned char)message[i];
        if (ch == '\r' || ch == '\n') continue;
        record[used++] = ch >= 32 && ch < 127 ? (char)ch : '?';
    }
    record[used++] = '\r';
    record[used++] = '\n';

    if (used > sizeof(sshd_log_buffer)) return;
    if (sshd_log_length + used > sizeof(sshd_log_buffer)) {
        unsigned int remove = sshd_log_length + used - sizeof(sshd_log_buffer);
        while (remove < sshd_log_length && sshd_log_buffer[remove - 1] != '\n')
            ++remove;
        if (remove >= sshd_log_length) {
            sshd_log_length = 0;
        } else {
            sshd_log_length -= remove;
            for (unsigned int i = 0; i < sshd_log_length; ++i)
                sshd_log_buffer[i] = sshd_log_buffer[i + remove];
        }
    }
    for (unsigned int i = 0; i < used; ++i)
        sshd_log_buffer[sshd_log_length++] = record[i];
    (void)vfs_replace_file(path, sshd_log_buffer, sshd_log_length);
}

static void process_reap(unsigned int index) {
    if (index >= ZX_PROCESS_LIMIT || processes[index].state == ZX_PROCESS_FREE) return;
    if (speaker_tone_owner && speaker_tone_owner == processes[index].pid) {
        pc_speaker_tone(0);
        speaker_tone_owner = 0;
    }
    vfs_close_all(processes[index].pid);
    process_close_channels(index);
    process_close_pipes(index);
    process_close_shm(index);
    paging_address_space_destroy(&processes[index].address_space);
    processes[index].saved_frame = 0;
    processes[index].lazy_range_count = 0;
    processes[index].state = ZX_PROCESS_FREE;
    processes[index].pid = 0;
}

static zx_process *process_find_pid(zx_u32 pid, int include_zombie) {
    if (!pid) return 0;
    for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i) {
        zx_process *process = &processes[i];
        if (process->state == ZX_PROCESS_FREE) continue;
        if (process->state == ZX_PROCESS_ZOMBIE && !include_zombie) continue;
        if (process->pid == pid) return process;
    }
    return 0;
}

static int process_parent_is_shell(zx_u32 parent_pid) {
    zx_process *parent = process_find_pid(parent_pid, 0);
    return parent && parent->shell;
}

static void process_record_child_result(zx_u32 parent_pid, zx_u32 child_pid,
                                        unsigned int kind,
                                        unsigned int value) {
    if (!parent_pid) return;
    zx_process *parent = process_find_pid(parent_pid, 0);
    if (!parent) return;
    if (parent->child_result_count == ZX_CHILD_RESULT_LIMIT) {
        for (unsigned int i = 1; i < parent->child_result_count; ++i)
            parent->child_results[i - 1] = parent->child_results[i];
        --parent->child_result_count;
    }
    zx_child_result *result =
        &parent->child_results[parent->child_result_count++];
    result->pid = child_pid;
    result->kind = kind;
    result->value = value;
}

static void process_publish_exit(unsigned int index, unsigned int kind,
                                 unsigned int value) {
    if (index >= ZX_PROCESS_LIMIT) return;
    zx_process *process = &processes[index];
    if (process->state == ZX_PROCESS_FREE || process->exit_published) return;
    process->exit_kind = kind;
    process->exit_status = value;
    process->exit_published = 1;
    process_close_channels(index);
    process_close_pipes(index);
    process_close_shm(index);
    process_record_child_result(process->parent_pid, process->pid, kind, value);
    audit_event(ZX_AUDIT_PROCESS_EXIT, process->pid,
                ((zx_u64)kind << 32) | (zx_u64)value);
}

static int process_take_child_result(zx_process *parent, zx_u32 pid,
                                     unsigned int *kind, unsigned int *value,
                                     zx_u32 *child_pid) {
    for (unsigned int i = 0; i < parent->child_result_count; ++i) {
        zx_child_result *result = &parent->child_results[i];
        if (pid && result->pid != pid) continue;
        if (child_pid) *child_pid = result->pid;
        if (kind) *kind = result->kind;
        if (value) *value = result->value;
        for (unsigned int j = i + 1; j < parent->child_result_count; ++j)
            parent->child_results[j - 1] = parent->child_results[j];
        --parent->child_result_count;
        return 1;
    }
    return 0;
}

static int process_has_live_child(zx_u32 parent_pid, zx_u32 wanted_pid) {
    for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i) {
        zx_process *process = &processes[i];
        if (process->state != ZX_PROCESS_READY &&
            process->state != ZX_PROCESS_RUNNING &&
            process->state != ZX_PROCESS_SLEEPING) continue;
        if (process->parent_pid != parent_pid) continue;
        if (wanted_pid && process->pid != wanted_pid) continue;
        return 1;
    }
    return 0;
}

static int heap_page_used(const zx_process *process, unsigned int page) {
    return (process->heap_bitmap[page / 64u] &
            (1ULL << (page % 64u))) != 0;
}

static void heap_page_set(zx_process *process, unsigned int page) {
    process->heap_bitmap[page / 64u] |= 1ULL << (page % 64u);
}

static void heap_page_clear(zx_process *process, unsigned int page) {
    process->heap_bitmap[page / 64u] &= ~(1ULL << (page % 64u));
}

static unsigned int heap_find_run(const zx_process *process, unsigned int pages) {
    if (pages == 0 || pages > ZX_USER_HEAP_PAGES)
        return ZX_USER_HEAP_PAGES;
    for (unsigned int start = 0; start + pages <= ZX_USER_HEAP_PAGES; ++start) {
        int available = 1;
        for (unsigned int i = 0; i < pages; ++i) {
            if (heap_page_used(process, start + i)) {
                available = 0;
                break;
            }
        }
        if (available) return start;
    }
    return ZX_USER_HEAP_PAGES;
}

static unsigned int heap_pages_for_size(zx_u64 size) {
    return (unsigned int)((size + 4095ULL) / 4096ULL);
}

static void heap_rollback(zx_process *process, unsigned int start,
                          unsigned int pages) {
    for (unsigned int i = pages; i > 0; --i) {
        unsigned int page = start + i - 1;
        zx_u64 address = ZX_USER_HEAP_BOTTOM + (zx_u64)page * 4096ULL;
        zx_u64 physical = paging_unmap_user_page(address);
        if (physical) pmm_free_page((void *)physical);
        heap_page_clear(process, page);
    }
}

static void *process_heap_alloc(zx_process *process, zx_u64 size) {
    if (size == 0 ||
        size > (zx_u64)ZX_USER_HEAP_PAGES * 4096ULL) return 0;
    unsigned int pages = heap_pages_for_size(size);
    unsigned int start = heap_find_run(process, pages);
    if (start == ZX_USER_HEAP_PAGES) return 0;
    for (unsigned int i = 0; i < pages; ++i) {
        void *page = pmm_alloc_page();
        if (page == 0) {
            heap_rollback(process, start, i);
            return 0;
        }
        unsigned char *bytes = (unsigned char *)page;
        for (unsigned int byte = 0; byte < 4096; ++byte) bytes[byte] = 0;
        zx_u64 address = ZX_USER_HEAP_BOTTOM + (zx_u64)(start + i) * 4096ULL;
        if (!paging_map_user_page(address, (zx_u64)page, 1, 0)) {
            pmm_free_page(page);
            heap_rollback(process, start, i);
            return 0;
        }
        heap_page_set(process, start + i);
    }
    return (void *)(ZX_USER_HEAP_BOTTOM + (zx_u64)start * 4096ULL);
}

static int process_heap_free(zx_process *process, zx_u64 address, zx_u64 size) {
    if (size == 0 ||
        size > (zx_u64)ZX_USER_HEAP_PAGES * 4096ULL ||
        address < ZX_USER_HEAP_BOTTOM || address >= ZX_USER_HEAP_TOP ||
        (address & 4095ULL) != 0) return 0;
    unsigned int pages = heap_pages_for_size(size);
    if (address + (zx_u64)pages * 4096ULL > ZX_USER_HEAP_TOP) return 0;
    unsigned int start =
        (unsigned int)((address - ZX_USER_HEAP_BOTTOM) / 4096ULL);
    for (unsigned int i = 0; i < pages; ++i)
        if (!heap_page_used(process, start + i)) return 0;
    if (!paging_user_range_mapped(address, (zx_u64)pages * 4096ULL))
        return 0;
    for (unsigned int i = 0; i < pages; ++i) {
        zx_u64 physical = paging_unmap_user_page(address + (zx_u64)i * 4096ULL);
        if (!physical) return 0;
        pmm_free_page((void *)physical);
        heap_page_clear(process, start + i);
    }
    return 1;
}

static int channel_handle_slot(const zx_process *process, int handle) {
    if (!process || handle <= 0 || handle > ZX_CHANNEL_HANDLE_LIMIT)
        return -1;
    unsigned char value = process->channel_handles[handle - 1];
    if (!value || value > ZX_CHANNEL_LIMIT) return -1;
    unsigned int slot = (unsigned int)(value - 1);
    return channels[slot].refcount ? (int)slot : -1;
}

static unsigned int channel_handle_rights(const zx_process *process,
                                          int handle) {
    if (channel_handle_slot(process, handle) < 0) return 0;
    return process->channel_rights[handle - 1];
}

static unsigned int channel_ready_mask(const zx_process *process,
                                       unsigned int handle_mask) {
    unsigned int ready = 0;
    for (unsigned int i = 0; i < ZX_CHANNEL_HANDLE_LIMIT; ++i) {
        if ((handle_mask & (1u << i)) == 0) continue;
        int slot = channel_handle_slot(process, (int)i + 1);
        if (slot >= 0 && channels[slot].count > 0) ready |= 1u << i;
    }
    return ready;
}

static int channel_mask_valid(const zx_process *process,
                              unsigned int handle_mask) {
    for (unsigned int i = 0; i < ZX_CHANNEL_HANDLE_LIMIT; ++i) {
        if ((handle_mask & (1u << i)) == 0) continue;
        if (channel_handle_slot(process, (int)i + 1) < 0 ||
            (process->channel_rights[i] & ZX_RIGHT_WAIT) == 0)
            return 0;
    }
    return 1;
}

static int channel_mask_has_slot(const zx_process *process,
                                 unsigned int handle_mask,
                                 unsigned int slot) {
    for (unsigned int i = 0; i < ZX_CHANNEL_HANDLE_LIMIT; ++i) {
        if ((handle_mask & (1u << i)) == 0) continue;
        if (process->channel_handles[i] == (unsigned char)(slot + 1))
            return 1;
    }
    return 0;
}

static void channel_wake_waiters(unsigned int slot, int result) {
    for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i) {
        zx_process *process = &processes[i];
        if (process->state != ZX_PROCESS_SLEEPING) continue;
        zx_u64 value = (zx_u64)(long long)result;
        int wake = 0;
        if (process->wait_channel == (int)slot) {
            process->wait_channel = -1;
            wake = 1;
        } else {
            unsigned int mask = process->wait_channel_mask;
            if (mask && channel_mask_has_slot(process, mask, slot)) {
                if (result >= 0) {
                    unsigned int ready = channel_ready_mask(process, mask);
                    if (ready == 0) continue;
                    value = ready;
                }
                process->wait_channel_mask = 0;
                wake = 1;
            }
        }
        if (!wake) continue;
        process->state = ZX_PROCESS_READY;
        process->wake_tick = 0;
        zx_interrupt_frame *frame =
            (zx_interrupt_frame *)process->saved_frame;
        if (frame) frame->rax = value;
    }
}

static void channel_release(unsigned int slot) {
    if (slot >= ZX_CHANNEL_LIMIT) return;
    zx_channel *channel = &channels[slot];
    if (channel->refcount) --channel->refcount;
    if (!channel->refcount) {
        for (unsigned int i = 0; i < channel->count; ++i) {
            unsigned int index =
                (channel->head + i) % ZX_CHANNEL_MESSAGES;
            unsigned char kind = channel->handle_kinds[index];
            unsigned int object = channel->handle_slots[index];
            if (kind == 1 && object < ZX_CHANNEL_LIMIT)
                channel_release(object);
            else if ((kind == 2 || kind == 3) && object < ZX_PIPE_LIMIT)
                pipe_release_endpoint(object, kind == 3);
            else if (kind == 4 && object < ZX_SHM_LIMIT)
                shm_object_release(object);
        }
        channel->head = 0;
        channel->count = 0;
        channel_wake_waiters(slot, -1);
    }
}

static void process_close_channels(unsigned int index) {
    if (index >= ZX_PROCESS_LIMIT) return;
    zx_process *process = &processes[index];
    for (unsigned int i = 0; i < ZX_CHANNEL_HANDLE_LIMIT; ++i) {
        unsigned char value = process->channel_handles[i];
        if (value && value <= ZX_CHANNEL_LIMIT)
            channel_release((unsigned int)(value - 1));
        process->channel_handles[i] = 0;
        process->channel_rights[i] = 0;
    }
}

static void process_inherit_channels(zx_process *child) {
    if (!child || current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
        return;
    const zx_process *parent = &processes[current_process];
    for (unsigned int i = 0; i < ZX_CHANNEL_HANDLE_LIMIT; ++i) {
        unsigned char value = parent->channel_handles[i];
        if (!value || value > ZX_CHANNEL_LIMIT) continue;
        unsigned int slot = (unsigned int)(value - 1);
        if (channels[slot].refcount == 0) continue;
        ++channels[slot].refcount;
        child->channel_handles[i] = value;
        child->channel_rights[i] = parent->channel_rights[i];
    }
}

static int pipe_handle_decode(const zx_process *process, int handle,
                              unsigned int *slot, int *write_end) {
    if (!process || handle <= 0 || handle > ZX_PIPE_HANDLE_LIMIT) return 0;
    unsigned char value = process->pipe_handles[handle - 1];
    if (!value) return 0;
    unsigned int index = (unsigned int)(value & 0x7fu);
    if (index == 0 || index > ZX_PIPE_LIMIT) return 0;
    *slot = index - 1;
    *write_end = (value & 0x80u) != 0;
    zx_pipe *pipe = &pipes[*slot];
    return pipe->read_refs != 0 || pipe->write_refs != 0;
}

static unsigned int pipe_handle_rights(const zx_process *process, int handle) {
    unsigned int slot = 0;
    int write_end = 0;
    if (!pipe_handle_decode(process, handle, &slot, &write_end)) return 0;
    return process->pipe_rights[handle - 1];
}

static void pipe_wake_waiters(unsigned int slot, int write_waiters,
                              int result) {
    for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i) {
        zx_process *process = &processes[i];
        if (process->state != ZX_PROCESS_SLEEPING ||
            process->wait_pipe != (int)slot ||
            (int)process->wait_pipe_write != write_waiters) continue;
        process->wait_pipe = -1;
        process->wait_pipe_write = 0;
        process->state = ZX_PROCESS_READY;
        process->wake_tick = 0;
        zx_interrupt_frame *frame =
            (zx_interrupt_frame *)process->saved_frame;
        if (frame) frame->rax = (zx_u64)(long long)result;
    }
}

static int pipe_alloc_handle(zx_process *process, unsigned char value) {
    for (unsigned int i = 0; i < ZX_PIPE_HANDLE_LIMIT; ++i) {
        if (process->pipe_handles[i]) continue;
        process->pipe_handles[i] = value;
        return (int)i + 1;
    }
    return -1;
}

static int pipe_create(zx_process *process, int *read_handle,
                       int *write_handle) {
    if (!process) return 0;
    unsigned int slot = ZX_PIPE_LIMIT;
    for (unsigned int i = 0; i < ZX_PIPE_LIMIT; ++i) {
        if (pipes[i].read_refs == 0 && pipes[i].write_refs == 0) {
            slot = i;
            break;
        }
    }
    if (slot == ZX_PIPE_LIMIT) return 0;
    unsigned char *buffer = (unsigned char *)pmm_alloc_page();
    if (!buffer) return 0;
    int read = pipe_alloc_handle(process, (unsigned char)(slot + 1));
    if (read < 0) {
        pmm_free_page(buffer);
        return 0;
    }
    int write =
        pipe_alloc_handle(process, (unsigned char)(0x80u | (slot + 1)));
    if (write < 0) {
        process->pipe_handles[read - 1] = 0;
        pmm_free_page(buffer);
        return 0;
    }
    zx_pipe *pipe = &pipes[slot];
    pipe->buffer = buffer;
    pipe->head = 0;
    pipe->count = 0;
    pipe->read_refs = 1;
    pipe->write_refs = 1;
    process->pipe_rights[read - 1] = ZX_RIGHT_PIPE_READ;
    process->pipe_rights[write - 1] = ZX_RIGHT_PIPE_WRITE;
    *read_handle = read;
    *write_handle = write;
    return 1;
}

static int pipe_read(zx_process *process, int handle, zx_u64 buffer,
                     unsigned int capacity) {
    unsigned int slot = 0;
    int write_end = 0;
    if (!pipe_handle_decode(process, handle, &slot, &write_end) ||
        write_end || capacity == 0)
        return -1;
    if ((pipe_handle_rights(process, handle) & ZX_RIGHT_READ) == 0)
        return -1;
    zx_pipe *pipe = &pipes[slot];
    if (pipe->count == 0)
        return pipe->write_refs == 0 ? -2 : 0;
    unsigned int length = pipe->count;
    if (capacity < length) length = capacity;
    if (!process_user_range_writable(buffer, length)) return -1;
    unsigned char *destination = (unsigned char *)buffer;
    for (unsigned int i = 0; i < length; ++i) {
        destination[i] = pipe->buffer[pipe->head];
        pipe->head = (pipe->head + 1) % ZX_PIPE_BUFFER_MAX;
    }
    pipe->count -= length;
    pipe_wake_waiters(slot, 1, 1);
    return (int)length;
}

static int pipe_write(zx_process *process, int handle, zx_u64 buffer,
                      unsigned int length) {
    unsigned int slot = 0;
    int write_end = 0;
    if (!pipe_handle_decode(process, handle, &slot, &write_end) ||
        !write_end)
        return -1;
    if ((pipe_handle_rights(process, handle) & ZX_RIGHT_WRITE) == 0)
        return -1;
    zx_pipe *pipe = &pipes[slot];
    if (pipe->read_refs == 0) return -1;
    if (length == 0) return 0;
    unsigned int space = ZX_PIPE_BUFFER_MAX - pipe->count;
    if (space == 0) return 0;
    unsigned int chunk = length < space ? length : space;
    if (!process_user_range_mapped(buffer, chunk)) return -1;
    const unsigned char *source = (const unsigned char *)buffer;
    unsigned int tail = (pipe->head + pipe->count) % ZX_PIPE_BUFFER_MAX;
    for (unsigned int i = 0; i < chunk; ++i) {
        pipe->buffer[tail] = source[i];
        tail = (tail + 1) % ZX_PIPE_BUFFER_MAX;
    }
    pipe->count += chunk;
    pipe_wake_waiters(slot, 0, 1);
    return (int)chunk;
}

static void pipe_release_endpoint(unsigned int slot, int write_end) {
    if (slot >= ZX_PIPE_LIMIT) return;
    zx_pipe *pipe = &pipes[slot];
    if (write_end) {
        if (pipe->write_refs) --pipe->write_refs;
        if (pipe->write_refs == 0) pipe_wake_waiters(slot, 0, 1);
    } else {
        if (pipe->read_refs) --pipe->read_refs;
        if (pipe->read_refs == 0) pipe_wake_waiters(slot, 1, -1);
    }
    if (pipe->read_refs == 0 && pipe->write_refs == 0) {
        if (pipe->buffer) pmm_free_page(pipe->buffer);
        pipe->buffer = 0;
        pipe->head = 0;
        pipe->count = 0;
    }
}

static int pipe_close(zx_process *process, int handle) {
    unsigned int slot = 0;
    int write_end = 0;
    if (!pipe_handle_decode(process, handle, &slot, &write_end)) return 0;
    process->pipe_handles[handle - 1] = 0;
    process->pipe_rights[handle - 1] = 0;
    pipe_release_endpoint(slot, write_end);
    return 1;
}

static void process_close_pipes(unsigned int index) {
    if (index >= ZX_PROCESS_LIMIT) return;
    zx_process *process = &processes[index];
    for (unsigned int i = 0; i < ZX_PIPE_HANDLE_LIMIT; ++i)
        if (process->pipe_handles[i]) (void)pipe_close(process, (int)i + 1);
}

static void process_inherit_pipes(zx_process *child) {
    if (!child || current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
        return;
    const zx_process *parent = &processes[current_process];
    for (unsigned int i = 0; i < ZX_PIPE_HANDLE_LIMIT; ++i) {
        unsigned char value = parent->pipe_handles[i];
        if (!value) continue;
        unsigned int slot = 0;
        int write_end = 0;
        if (!pipe_handle_decode(parent, (int)i + 1, &slot, &write_end))
            continue;
        if (write_end) {
            if (pipes[slot].write_refs == 0) continue;
            ++pipes[slot].write_refs;
        } else {
            if (pipes[slot].read_refs == 0) continue;
            ++pipes[slot].read_refs;
        }
        child->pipe_handles[i] = value;
        child->pipe_rights[i] = parent->pipe_rights[i];
    }
}

static int shm_handle_slot(const zx_process *process, int handle) {
    if (!process || handle <= 0 || handle > ZX_SHM_HANDLE_LIMIT) return -1;
    unsigned char value = process->shm_handles[handle - 1];
    if (!value || value > ZX_SHM_LIMIT) return -1;
    unsigned int slot = (unsigned int)(value - 1);
    if (shm_objects[slot].refcount == 0) return -1;
    return (int)slot;
}

static unsigned int shm_handle_rights(const zx_process *process, int handle) {
    if (shm_handle_slot(process, handle) < 0) return 0;
    return process->shm_rights[handle - 1];
}

static void shm_object_release(unsigned int slot) {
    if (slot >= ZX_SHM_LIMIT) return;
    zx_shm *object = &shm_objects[slot];
    if (object->refcount) --object->refcount;
    if (object->refcount) return;
    if (object->memory) {
        for (unsigned int i = 0; i < object->pages; ++i)
            pmm_free_page(object->memory + (zx_u64)i * 4096ULL);
    }
    object->memory = 0;
    object->pages = 0;
}

static int shm_create(zx_process *process, zx_u64 size) {
    if (!process || size == 0 || size > ZX_SHM_MAX_SIZE) return 0;
    unsigned int pages = (unsigned int)((size + 4095ULL) / 4096ULL);
    if (pages == 0 || pages > ZX_USER_SHARED_PAGES) return 0;
    int handle = -1;
    for (unsigned int i = 0; i < ZX_SHM_HANDLE_LIMIT; ++i) {
        if (!process->shm_handles[i]) {
            handle = (int)i;
            break;
        }
    }
    unsigned int slot = ZX_SHM_LIMIT;
    for (unsigned int i = 0; i < ZX_SHM_LIMIT; ++i) {
        if (shm_objects[i].refcount == 0) {
            slot = i;
            break;
        }
    }
    if (handle < 0 || slot == ZX_SHM_LIMIT) return 0;
    unsigned char *memory = (unsigned char *)pmm_alloc_pages(pages);
    if (!memory) return 0;
    zx_shm *object = &shm_objects[slot];
    object->memory = memory;
    object->pages = pages;
    object->refcount = 1;
    process->shm_handles[handle] = (unsigned char)(slot + 1);
    process->shm_map_start[handle] = 0;
    process->shm_map_pages[handle] = 0;
    process->shm_rights[handle] = ZX_RIGHT_SHM;
    return handle + 1;
}

static int shm_range_overlaps(const zx_process *process, unsigned int start,
                              unsigned int pages) {
    for (unsigned int i = 0; i < ZX_SHM_HANDLE_LIMIT; ++i) {
        unsigned int other_pages = process->shm_map_pages[i];
        if (!other_pages) continue;
        unsigned int other_start = process->shm_map_start[i];
        if (start < other_start + other_pages &&
            other_start < start + pages)
            return 1;
    }
    return 0;
}

static void *shm_map(zx_process *process, int handle) {
    int slot = shm_handle_slot(process, handle);
    if (slot < 0) return 0;
    unsigned int rights = shm_handle_rights(process, handle);
    if ((rights & ZX_RIGHT_MAP) == 0) return 0;
    unsigned int index = (unsigned int)(handle - 1);
    if (process->shm_map_pages[index] != 0)
        return (void *)(ZX_USER_SHARED_BOTTOM +
                        (zx_u64)process->shm_map_start[index] * 4096ULL);
    zx_shm *object = &shm_objects[slot];
    unsigned int pages = object->pages;
    unsigned int start = ZX_USER_SHARED_PAGES;
    for (unsigned int candidate = 0;
         candidate + pages <= ZX_USER_SHARED_PAGES; ++candidate) {
        if (!shm_range_overlaps(process, candidate, pages)) {
            start = candidate;
            break;
        }
    }
    if (start == ZX_USER_SHARED_PAGES) return 0;
    for (unsigned int i = 0; i < pages; ++i) {
        zx_u64 virtual_address =
            ZX_USER_SHARED_BOTTOM + (zx_u64)(start + i) * 4096ULL;
        zx_u64 physical_address =
            (zx_u64)object->memory + (zx_u64)i * 4096ULL;
        if (!paging_map_shared_user_page(virtual_address, physical_address,
                                         (rights & ZX_RIGHT_WRITE) != 0)) {
            for (unsigned int j = 0; j < i; ++j)
                (void)paging_unmap_user_page(
                    ZX_USER_SHARED_BOTTOM +
                    (zx_u64)(start + j) * 4096ULL);
            return 0;
        }
    }
    process->shm_map_start[index] = (unsigned char)start;
    process->shm_map_pages[index] = (unsigned char)pages;
    return (void *)(ZX_USER_SHARED_BOTTOM + (zx_u64)start * 4096ULL);
}

static int shm_unmap(zx_process *process, int handle) {
    int slot = shm_handle_slot(process, handle);
    if (slot < 0) return 0;
    unsigned int index = (unsigned int)(handle - 1);
    unsigned int pages = process->shm_map_pages[index];
    if (pages == 0) return 0;
    unsigned int start = process->shm_map_start[index];
    for (unsigned int i = 0; i < pages; ++i)
        (void)paging_unmap_user_page(
            ZX_USER_SHARED_BOTTOM + (zx_u64)(start + i) * 4096ULL);
    process->shm_map_start[index] = 0;
    process->shm_map_pages[index] = 0;
    return 1;
}

static int shm_close(zx_process *process, int handle) {
    int slot = shm_handle_slot(process, handle);
    if (slot < 0) return 0;
    unsigned int index = (unsigned int)(handle - 1);
    if (process->shm_map_pages[index] != 0)
        (void)shm_unmap(process, handle);
    process->shm_handles[index] = 0;
    process->shm_map_start[index] = 0;
    process->shm_map_pages[index] = 0;
    process->shm_rights[index] = 0;
    shm_object_release((unsigned int)slot);
    return 1;
}

static void process_close_shm(unsigned int index) {
    if (index >= ZX_PROCESS_LIMIT) return;
    zx_process *process = &processes[index];
    for (unsigned int i = 0; i < ZX_SHM_HANDLE_LIMIT; ++i) {
        unsigned char value = process->shm_handles[i];
        process->shm_handles[i] = 0;
        process->shm_map_start[i] = 0;
        process->shm_map_pages[i] = 0;
        process->shm_rights[i] = 0;
        if (value && value <= ZX_SHM_LIMIT)
            shm_object_release((unsigned int)(value - 1));
    }
}

static void process_inherit_shm(zx_process *child) {
    if (!child || current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
        return;
    const zx_process *parent = &processes[current_process];
    for (unsigned int i = 0; i < ZX_SHM_HANDLE_LIMIT; ++i) {
        unsigned char value = parent->shm_handles[i];
        if (!value || value > ZX_SHM_LIMIT) continue;
        unsigned int slot = (unsigned int)(value - 1);
        if (shm_objects[slot].refcount == 0) continue;
        ++shm_objects[slot].refcount;
        child->shm_handles[i] = value;
        child->shm_map_start[i] = 0;
        child->shm_map_pages[i] = 0;
        child->shm_rights[i] = parent->shm_rights[i];
    }
}

static int channel_create(zx_process *process) {
    if (!process) return -1;
    int local_handle = -1;
    for (unsigned int i = 0; i < ZX_CHANNEL_HANDLE_LIMIT; ++i) {
        if (!process->channel_handles[i]) {
            local_handle = (int)i;
            break;
        }
    }
    if (local_handle < 0) return -1;
    unsigned int slot = ZX_CHANNEL_LIMIT;
    for (unsigned int i = 0; i < ZX_CHANNEL_LIMIT; ++i) {
        if (channels[i].refcount == 0) {
            slot = i;
            break;
        }
    }
    if (slot == ZX_CHANNEL_LIMIT) return -1;
    zx_channel *channel = &channels[slot];
    channel->head = 0;
    channel->count = 0;
    channel->refcount = 1;
    process->channel_handles[local_handle] = (unsigned char)(slot + 1);
    process->channel_rights[local_handle] = ZX_RIGHT_CHANNEL;
    return local_handle + 1;
}

static int channel_send(zx_process *process, int handle, zx_u64 message,
                        unsigned int length) {
    if (!process || length == 0 || length > ZX_CHANNEL_MESSAGE_MAX)
        return 0;
    int slot = channel_handle_slot(process, handle);
    if (slot < 0) return 0;
    if ((channel_handle_rights(process, handle) & ZX_RIGHT_SEND) == 0)
        return 0;
    if (!process_user_range_mapped(message, length)) return 0;
    zx_channel *channel = &channels[slot];
    if (channel->count >= ZX_CHANNEL_MESSAGES) return 0;
    unsigned int tail =
        (channel->head + channel->count) % ZX_CHANNEL_MESSAGES;
    const unsigned char *source = (const unsigned char *)message;
    for (unsigned int i = 0; i < length; ++i)
        channel->messages[tail][i] = source[i];
    channel->lengths[tail] = length;
    channel->handle_kinds[tail] = 0;
    channel->handle_slots[tail] = 0;
    channel->handle_rights[tail] = 0;
    ++channel->count;
    channel_wake_waiters((unsigned int)slot, 1);
    return 1;
}

static int channel_receive(zx_process *process, int handle, zx_u64 message,
                           unsigned int capacity) {
    if (!process || capacity == 0) return -1;
    int slot = channel_handle_slot(process, handle);
    if (slot < 0) return -1;
    if ((channel_handle_rights(process, handle) & ZX_RIGHT_RECEIVE) == 0)
        return -1;
    zx_channel *channel = &channels[slot];
    if (channel->count == 0) return 0;
    unsigned int head = channel->head;
    if (channel->handle_kinds[head] != 0) return -1;
    unsigned int length = channel->lengths[head];
    if (length > capacity) return -1;
    if (!process_user_range_writable(message, length)) return -1;
    unsigned char *destination = (unsigned char *)message;
    for (unsigned int i = 0; i < length; ++i)
        destination[i] = channel->messages[head][i];
    channel->head = (head + 1) % ZX_CHANNEL_MESSAGES;
    channel->handle_kinds[head] = 0;
    channel->handle_slots[head] = 0;
    channel->handle_rights[head] = 0;
    --channel->count;
    return (int)length;
}

static int channel_reaches(unsigned int from, unsigned int target,
                           unsigned int visited) {
    if (from == target) return 1;
    if (from >= ZX_CHANNEL_LIMIT || (visited & (1u << from)) != 0)
        return 0;
    visited |= 1u << from;
    const zx_channel *channel = &channels[from];
    for (unsigned int i = 0; i < channel->count; ++i) {
        unsigned int index =
            (channel->head + i) % ZX_CHANNEL_MESSAGES;
        if (channel->handle_kinds[index] != 1) continue;
        unsigned int next = channel->handle_slots[index];
        if (channel_reaches(next, target, visited)) return 1;
    }
    return 0;
}

static int channel_transfer_source(const zx_process *process,
                                   const zx_handle_info *info,
                                   unsigned int *kind, unsigned int *slot,
                                   unsigned int *rights) {
    if (!process || !info) return 0;
    unsigned int current = 0;
    unsigned int allowed = 0;
    if (info->type == ZX_HANDLE_CHANNEL) {
        int channel = channel_handle_slot(process, info->handle);
        if (channel < 0) return 0;
        *kind = 1;
        *slot = (unsigned int)channel;
        current = process->channel_rights[info->handle - 1];
        allowed = ZX_RIGHT_CHANNEL;
    } else if (info->type == ZX_HANDLE_PIPE) {
        unsigned int pipe_slot = 0;
        int write_end = 0;
        if (!pipe_handle_decode(process, info->handle, &pipe_slot,
                                &write_end))
            return 0;
        *kind = write_end ? 3u : 2u;
        *slot = pipe_slot;
        current = process->pipe_rights[info->handle - 1];
        allowed = ZX_RIGHT_READ | ZX_RIGHT_WRITE | ZX_RIGHT_WAIT;
    } else if (info->type == ZX_HANDLE_SHM) {
        int shm = shm_handle_slot(process, info->handle);
        if (shm < 0) return 0;
        *kind = 4;
        *slot = (unsigned int)shm;
        current = process->shm_rights[info->handle - 1];
        allowed = ZX_RIGHT_SHM;
    } else {
        return 0;
    }
    unsigned int requested = info->rights ? info->rights : current;
    if ((requested & ~allowed) != 0 || (requested & ~current) != 0)
        return 0;
    *rights = requested;
    return 1;
}

static int channel_send_handle(zx_process *process, int channel_handle,
                               zx_u64 message, unsigned int length,
                               zx_u64 info_pointer) {
    if (!process || length == 0 || length > ZX_CHANNEL_MESSAGE_MAX)
        return 0;
    int target = channel_handle_slot(process, channel_handle);
    if (target < 0) return 0;
    if ((channel_handle_rights(process, channel_handle) & ZX_RIGHT_SEND) == 0)
        return 0;
    if (!process_user_range_mapped(message, length)) return 0;
    if (!info_pointer ||
        !process_user_range_mapped(info_pointer, sizeof(zx_handle_info)))
        return 0;
    zx_handle_info info = *(const zx_handle_info *)info_pointer;
    unsigned int kind = 0;
    unsigned int slot = 0;
    unsigned int rights = 0;
    if (!channel_transfer_source(process, &info, &kind, &slot, &rights))
        return 0;
    zx_channel *channel = &channels[target];
    if (channel->count >= ZX_CHANNEL_MESSAGES) return 0;
    if (kind == 1 &&
        channel_reaches(slot, (unsigned int)target, 0))
        return 0;
    if (kind == 1) {
        ++channels[slot].refcount;
    } else if (kind == 2) {
        ++pipes[slot].read_refs;
    } else if (kind == 3) {
        ++pipes[slot].write_refs;
    } else {
        ++shm_objects[slot].refcount;
    }
    unsigned int tail =
        (channel->head + channel->count) % ZX_CHANNEL_MESSAGES;
    const unsigned char *source = (const unsigned char *)message;
    for (unsigned int i = 0; i < length; ++i)
        channel->messages[tail][i] = source[i];
    channel->lengths[tail] = length;
    channel->handle_kinds[tail] = (unsigned char)kind;
    channel->handle_slots[tail] = (unsigned char)slot;
    channel->handle_rights[tail] = (unsigned char)rights;
    ++channel->count;
    channel_wake_waiters((unsigned int)target, 1);
    audit_event(ZX_AUDIT_HANDLE_TRANSFER, process->pid,
                ((zx_u64)info.type << 32) |
                ((zx_u64)info.handle << 16) |
                (zx_u64)rights);
    return 1;
}

static int channel_receive_handle(zx_process *process, int channel_handle,
                                  zx_u64 message, unsigned int capacity,
                                  zx_u64 info_pointer) {
    if (!process || capacity == 0 ||
        !info_pointer ||
        !process_user_range_writable(info_pointer, sizeof(zx_handle_info)))
        return -1;
    int target = channel_handle_slot(process, channel_handle);
    if (target < 0) return -1;
    if ((channel_handle_rights(process, channel_handle) &
         ZX_RIGHT_RECEIVE) == 0)
        return -1;
    zx_channel *channel = &channels[target];
    zx_handle_info out = {0, 0, 0};
    if (channel->count == 0) {
        *(zx_handle_info *)info_pointer = out;
        return 0;
    }
    unsigned int head = channel->head;
    unsigned int length = channel->lengths[head];
    if (length > capacity) return -1;
    if (!process_user_range_writable(message, length)) return -1;
    unsigned char kind = channel->handle_kinds[head];
    if (kind != 0) {
        unsigned int slot = channel->handle_slots[head];
        int local = -1;
        if (kind == 1) {
            for (unsigned int i = 0; i < ZX_CHANNEL_HANDLE_LIMIT; ++i)
                if (!process->channel_handles[i]) {
                    local = (int)i;
                    break;
                }
            if (local < 0) return -1;
            process->channel_handles[local] = (unsigned char)(slot + 1);
            process->channel_rights[local] = channel->handle_rights[head];
            out.type = ZX_HANDLE_CHANNEL;
        } else if (kind == 2 || kind == 3) {
            unsigned char value = (unsigned char)(
                kind == 3 ? (0x80u | (slot + 1)) : (slot + 1));
            int handle_number = pipe_alloc_handle(process, value);
            if (handle_number < 0) return -1;
            local = handle_number - 1;
            process->pipe_rights[local] = channel->handle_rights[head];
            out.type = ZX_HANDLE_PIPE;
        } else {
            for (unsigned int i = 0; i < ZX_SHM_HANDLE_LIMIT; ++i)
                if (!process->shm_handles[i]) {
                    local = (int)i;
                    break;
                }
            if (local < 0) return -1;
            process->shm_handles[local] = (unsigned char)(slot + 1);
            process->shm_map_start[local] = 0;
            process->shm_map_pages[local] = 0;
            process->shm_rights[local] = channel->handle_rights[head];
            out.type = ZX_HANDLE_SHM;
        }
        out.handle = local + 1;
        out.rights = channel->handle_rights[head];
    }
    unsigned char *destination = (unsigned char *)message;
    for (unsigned int i = 0; i < length; ++i)
        destination[i] = channel->messages[head][i];
    channel->handle_kinds[head] = 0;
    channel->handle_slots[head] = 0;
    channel->handle_rights[head] = 0;
    channel->head = (head + 1) % ZX_CHANNEL_MESSAGES;
    --channel->count;
    *(zx_handle_info *)info_pointer = out;
    return (int)length;
}

static int channel_close(zx_process *process, int handle) {
    if (!process || handle <= 0 || handle > ZX_CHANNEL_HANDLE_LIMIT)
        return 0;
    unsigned char value = process->channel_handles[handle - 1];
    if (!value || value > ZX_CHANNEL_LIMIT) return 0;
    process->channel_handles[handle - 1] = 0;
    process->channel_rights[handle - 1] = 0;
    channel_release((unsigned int)(value - 1));
    return 1;
}

/* Load a process into an independent CR3 and prepare the same interrupt frame
   used by the PIT path. The image buffer is only a staging area; ELF pages are
   owned by the new address space after this function returns. */
static int process_create(const char *path, unsigned int *slot_out,
                          unsigned int terminal_handle, int foreground,
                          int foreground_root, const char *arguments,
                          unsigned int arguments_length,
                          const char *environment,
                          unsigned int environment_length) {
    unsigned int slot = ZX_PROCESS_LIMIT;
    for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i)
        if (processes[i].state == ZX_PROCESS_FREE) { slot = i; break; }
    if (slot == ZX_PROCESS_LIMIT || path == 0) return -1;

    zx_u32 image_size = 0;
    if (!disk_ready || !vfs_read_app(path, app_image, sizeof(app_image), &image_size)) {
        debug_write("ZX Fusion: process image read failed: ");
        debug_write(path);
        debug_write("\r\n");
        return -1;
    }
    if (!elf64_validate(app_image, image_size)) {
        debug_write("ZX Fusion: process ELF validation failed\r\n");
        return -1;
    }
    zx_u64 image_highest = 0;
    if (!elf64_image_extent(app_image, image_size, &image_highest)) {
        debug_write("ZX Fusion: process ELF extent invalid\r\n");
        return -1;
    }
    zx_u64 image_aslr_max = ZX_USER_IMAGE_TOP - image_highest;

    zx_process *process = &processes[slot];
    process->state = ZX_PROCESS_FREE;
    process->saved_frame = 0;
    process->faulted = 0;
    process->lazy_range_count = 0;
    process->wake_tick = 0;
    process->terminal_handle = terminal_handle;
    process->console = active_console;
    process->foreground = foreground != 0;
    process->foreground_root = foreground_root != 0;
    process->stopped = 0;
    process->managed = 0;
    process->shell = 0;
    process->parent_pid = current_process >= 0 &&
        current_process < ZX_PROCESS_LIMIT ?
        processes[current_process].pid : 0;
    process->priority = current_process >= 0 &&
        current_process < ZX_PROCESS_LIMIT ?
        processes[current_process].priority : 0;
    process->exit_published = 0;
    process->exit_kind = 0;
    process->exit_status = 0;
    process->child_result_count = 0;
    process->user_stack_top = 0;
    process->wait_channel = -1;
    process->wait_channel_mask = 0;
    process->wait_pipe = -1;
    process->wait_pipe_write = 0;
    if (current_process >= 0 && current_process < ZX_PROCESS_LIMIT) {
        process->capabilities = processes[current_process].child_capabilities;
    } else {
        process->capabilities = ZX_CAP_ALL;
    }
    process->child_capabilities = process->capabilities;
    for (unsigned int i = 0; i < ZX_HEAP_BITMAP_WORDS; ++i)
        process->heap_bitmap[i] = 0;
    for (unsigned int i = 0; i < ZX_CHANNEL_HANDLE_LIMIT; ++i) {
        process->channel_handles[i] = 0;
        process->channel_rights[i] = 0;
    }
    for (unsigned int i = 0; i < ZX_PIPE_HANDLE_LIMIT; ++i) {
        process->pipe_handles[i] = 0;
        process->pipe_rights[i] = 0;
    }
    for (unsigned int i = 0; i < ZX_SHM_HANDLE_LIMIT; ++i) {
        process->shm_handles[i] = 0;
        process->shm_map_start[i] = 0;
        process->shm_map_pages[i] = 0;
        process->shm_rights[i] = 0;
    }
    process->arguments_length = 0;
    process->environment_length = 0;
    unsigned int path_length = 0;
    while (path[path_length]) ++path_length;
    if (path_length + 2 > sizeof(process->arguments)) return -1;
    for (unsigned int i = 0; i < path_length; ++i)
        process->arguments[i] = path[i];
    process->arguments[path_length] = '\0';
    if (arguments && arguments_length) {
        if (arguments_length < 2 ||
            arguments[arguments_length - 1] != '\0' ||
            arguments[arguments_length - 2] != '\0' ||
            arguments_length > sizeof(process->arguments) - path_length - 1)
            return -1;
        for (unsigned int i = 0; i < arguments_length; ++i)
            process->arguments[path_length + 1 + i] = arguments[i];
        process->arguments_length = path_length + 1 + arguments_length;
    } else {
        process->arguments[path_length + 1] = '\0';
        process->arguments_length = path_length + 2;
    }
    if (environment && environment_length) {
        if (environment_length < 2 ||
            environment[environment_length - 1] != '\0' ||
            environment[environment_length - 2] != '\0' ||
            environment_length > sizeof(process->environment))
            return -1;
        for (unsigned int i = 0; i < environment_length; ++i)
            process->environment[i] = environment[i];
        process->environment_length = environment_length;
    } else if (current_process >= 0 && current_process < ZX_PROCESS_LIMIT &&
               processes[current_process].environment_length) {
        unsigned int length = processes[current_process].environment_length;
        if (length > sizeof(process->environment)) return -1;
        for (unsigned int i = 0; i < length; ++i)
            process->environment[i] = processes[current_process].environment[i];
        process->environment_length = length;
    } else {
        unsigned int length = sizeof(default_environment);
        if (length > sizeof(process->environment)) return -1;
        for (unsigned int i = 0; i < length; ++i)
            process->environment[i] = default_environment[i];
        process->environment_length = length;
    }
    if (!paging_address_space_create(&process->address_space)) {
        debug_write("ZX Fusion: process address space allocation failed\r\n");
        return -1;
    }
    paging_address_space_activate(&process->address_space);

    zx_u64 stack_entropy = 0;
    if (cpu_rdrand_available) {
        for (unsigned int attempt = 0; attempt < 10; ++attempt) {
            if (cpu_random_u64(&stack_entropy)) break;
        }
    }
    stack_entropy ^= (zx_u64)stack_aslr_counter++;
    unsigned int stack_slide = (unsigned int)(stack_entropy % 8ULL) + 1u;
    zx_u64 user_stack_bottom =
        ZX_USER_STACK_WINDOW_BOTTOM + (zx_u64)stack_slide * 4096ULL;
    zx_u64 user_stack_top =
        user_stack_bottom + (zx_u64)ZX_USER_STACK_PAGES * 4096ULL;
    if (user_stack_top > ZX_USER_STACK_WINDOW_TOP) {
        paging_address_space_deactivate();
        paging_address_space_destroy(&process->address_space);
        return -1;
    }
    process->user_stack_top = user_stack_top;

    zx_u64 heap_entropy = 0;
    if (cpu_rdrand_available) {
        for (unsigned int attempt = 0; attempt < 10; ++attempt) {
            if (cpu_random_u64(&heap_entropy)) break;
        }
    }
    heap_entropy ^= (zx_u64)heap_aslr_counter++;
    unsigned int heap_guard_pages = (unsigned int)(heap_entropy % 64ULL);
    for (unsigned int i = 0; i < heap_guard_pages; ++i)
        process->heap_bitmap[i / 64u] |= 1ULL << (i % 64u);

    int stack_ready = 1;
    for (unsigned int i = 0; i < ZX_USER_STACK_PAGES; ++i) {
        void *page = pmm_alloc_page();
        if (page == 0 || !paging_map_user_page(user_stack_bottom + (zx_u64)i * 0x1000ULL,
                                               (zx_u64)page, 1, 0)) {
            if (page != 0) pmm_free_page(page);
            stack_ready = 0;
            break;
        }
    }
    zx_u64 entry = 0;
    zx_u64 image_entropy = 0;
    if (cpu_rdrand_available) {
        for (unsigned int attempt = 0; attempt < 10; ++attempt) {
            if (cpu_random_u64(&image_entropy)) break;
        }
    }
    image_entropy ^= (zx_u64)image_aslr_counter++;
    unsigned int image_slots = (unsigned int)(image_aslr_max / 4096ULL) + 1u;
    zx_u64 image_bias = (image_entropy % image_slots) * 4096ULL;
    int image_ready = stack_ready &&
        elf64_load(app_image, image_size, image_bias, &entry,
                   process->lazy_ranges, ELF64_LAZY_RANGE_LIMIT,
                   &process->lazy_range_count);
    if (!image_ready) {
        debug_write(stack_ready ? "ZX Fusion: process ELF mapping failed\r\n" :
                                  "ZX Fusion: process stack allocation failed\r\n");
        if (stack_ready) elf64_unload();
        paging_address_space_deactivate();
        paging_address_space_destroy(&process->address_space);
        process->lazy_range_count = 0;
        return -1;
    }

    paging_address_space_deactivate();
    zx_u64 stack_top = (zx_u64)&process_kernel_stacks[slot][ZX_PROCESS_STACK_SIZE];
    zx_u64 frame_address = (stack_top - sizeof(zx_interrupt_frame)) & ~0x0fULL;
    zx_interrupt_frame *frame = (zx_interrupt_frame *)frame_address;
    for (unsigned int i = 0; i < sizeof(*frame) / sizeof(zx_u64); ++i)
        ((zx_u64 *)frame)[i] = 0;
    /* Match SAVE_INTERRUPT_FPU in interrupts.S, including first dispatch. */
    unsigned char *fpu = (unsigned char *)(frame_address - 512);
    for (unsigned int i = 0; i < 512; ++i) fpu[i] = 0;
    fpu[0] = 0x7f; fpu[1] = 0x03; /* x87 control word: masked exceptions. */
    fpu[24] = 0x80; fpu[25] = 0x1f; /* MXCSR reset value. */
    frame->rip = entry;
    frame->cs = 0x23;
    frame->rflags = 0x202;
    frame->user_rsp = user_stack_top;
    frame->ss = 0x1b;
    process->saved_frame = frame_address;
    process->kernel_stack_top = stack_top;
    process->pid = next_process_pid++;
    if (next_process_pid == 0) next_process_pid = 1;
    process_inherit_channels(process);
    process_inherit_pipes(process);
    process_inherit_shm(process);
    process->state = ZX_PROCESS_READY;
    copy_kernel_string(process->name, sizeof(process->name), path);
    audit_event(ZX_AUDIT_PROCESS_SPAWN, process->pid, process->parent_pid);
    if (slot_out != 0) *slot_out = slot;
    return (int)slot;
}

static int process_spawn(const char *path, const char *arguments,
                         unsigned int arguments_length,
                         const char *environment,
                         unsigned int environment_length) {
    unsigned int slot;
    int foreground = current_process >= 0 && current_process < ZX_PROCESS_LIMIT &&
        processes[current_process].foreground;
    if (process_create(path, &slot, 0, foreground, 0, arguments,
                       arguments_length, environment, environment_length) < 0)
        return -1;
    if (current_process >= 0 && current_process < ZX_PROCESS_LIMIT)
        paging_address_space_activate(&processes[current_process].address_space);
    return (int)processes[slot].pid;
}

static int process_spawn_terminal(const char *path, unsigned int handle,
                                  const char *arguments,
                                  unsigned int arguments_length,
                                  const char *environment,
                                  unsigned int environment_length) {
    if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT) return -1;
    zx_pty *terminal = terminal_owned(handle, processes[current_process].pid);
    if (!terminal || terminal->child_pid) return -1;
    unsigned int slot;
    if (process_create(path, &slot, handle, 0, 0, arguments,
                       arguments_length, environment, environment_length) < 0)
        return -1;
    terminal->child_slot = slot;
    terminal->child_pid = processes[slot].pid;
    paging_address_space_activate(&processes[current_process].address_space);
    return (int)terminal->child_pid;
}

static zx_pty *terminal_find(unsigned int handle) {
    if (!handle) return 0;
    for (unsigned int i = 0; i < ZX_PTY_LIMIT; ++i)
        if (process_terminals[i].active && process_terminals[i].handle == handle)
            return &process_terminals[i];
    return 0;
}

static zx_pty *terminal_owned(unsigned int handle, unsigned int owner_pid) {
    zx_pty *terminal = terminal_find(handle);
    return terminal && terminal->owner_pid == owner_pid ? terminal : 0;
}

static int terminal_child_alive(const zx_pty *terminal) {
    if (!terminal || !terminal->child_pid || terminal->child_slot >= ZX_PROCESS_LIMIT)
        return 0;
    const zx_process *child = &processes[terminal->child_slot];
    return child->pid == terminal->child_pid && child->state != ZX_PROCESS_FREE &&
           child->state != ZX_PROCESS_ZOMBIE;
}

static void terminal_owner_cleanup(unsigned int owner_pid) {
    for (unsigned int i = 0; i < ZX_PTY_LIMIT; ++i) {
        zx_pty *terminal = &process_terminals[i];
        if (!terminal->active || terminal->owner_pid != owner_pid) continue;
        terminal->tty.input_closed = 1;
        if (terminal->child_pid && terminal_child_alive(terminal))
            processes[terminal->child_slot].state = ZX_PROCESS_ZOMBIE;
        terminal->active = 0;
    }
}

static int terminal_input_put(zx_pty *terminal, unsigned short key) {
    return terminal && zx_tty_input_put(&terminal->tty, key);
}

static int terminal_input_get(zx_pty *terminal) {
    return terminal ? zx_tty_input_get(&terminal->tty) : -1;
}

static int terminal_write_output(zx_pty *terminal, const unsigned char *data,
                                 unsigned int length) {
    return terminal && zx_tty_output_write(&terminal->tty, data, length);
}

static int terminal_graphics_queue(zx_pty *terminal,
                                   const unsigned char *data,
                                   unsigned int length) {
    if (!terminal || terminal->tty.input_closed ||
        length > ZX_PTY_GRAPHICS_BUFFER_MAX - terminal->graphics_output_count)
        return 0;
    unsigned int tail = (terminal->graphics_output_head +
                         terminal->graphics_output_count) %
                        ZX_PTY_GRAPHICS_BUFFER_MAX;
    for (unsigned int i = 0; i < length; ++i)
        terminal->graphics_output[(tail + i) % ZX_PTY_GRAPHICS_BUFFER_MAX] =
            data[i];
    terminal->graphics_output_count += length;
    return 1;
}

static int terminal_graphics_get(zx_pty *terminal) {
    if (!terminal || !terminal->graphics_output_count) return -1;
    unsigned char byte = terminal->graphics_output[
        terminal->graphics_output_head];
    terminal->graphics_output_head = (terminal->graphics_output_head + 1) %
                                     ZX_PTY_GRAPHICS_BUFFER_MAX;
    --terminal->graphics_output_count;
    return byte;
}

static int terminal_graphics_cursor(zx_pty *terminal, unsigned int column,
                                    unsigned int row) {
    char sequence[24];
    unsigned int length = 0;
    sequence[length++] = 0x1b;
    sequence[length++] = '[';
    unsigned int value = row + 1;
    char digits[6];
    unsigned int count = 0;
    do { digits[count++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (count) sequence[length++] = digits[--count];
    sequence[length++] = ';';
    value = column + 1;
    count = 0;
    do { digits[count++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (count) sequence[length++] = digits[--count];
    sequence[length++] = 'H';
    return terminal_write_output(terminal, (const unsigned char *)sequence, length);
}

static int terminal_graphics_plot(zx_pty *terminal, unsigned int x,
                                  unsigned int y) {
    /* A ZX pixel is represented by one terminal cell. This deliberately
     * favors portability over a terminal-specific sixel/kitty extension. */
    if (!terminal_graphics_cursor(terminal, x / 8u, y / 8u)) return 0;
    return terminal_write_output(terminal, (const unsigned char *)"#", 1);
}

/* ZXG1 is a DCS stream understood by a future graphical SSH client. Payloads
 * are ASCII-hex so control bytes cannot terminate or corrupt an SSH PTY. */
static int terminal_graphics_emit(zx_pty *terminal, const char *operation,
                                  unsigned int offset,
                                  const unsigned char *data,
                                  unsigned int length) {
    char frame[720];
    unsigned int used = 0;
    frame[used++] = 0x1b; frame[used++] = 'P';
    frame[used++] = 'Z'; frame[used++] = 'X'; frame[used++] = 'G';
    frame[used++] = '1'; frame[used++] = ';';
    while (*operation && used + 1 < sizeof(frame)) frame[used++] = *operation++;
    frame[used++] = ';';
    char digits[12];
    unsigned int count = 0, value = offset;
    do { digits[count++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (count) frame[used++] = digits[--count];
    frame[used++] = ';';
    count = 0; value = length;
    do { digits[count++] = (char)('0' + value % 10); value /= 10; } while (value);
    while (count) frame[used++] = digits[--count];
    frame[used++] = ':';
    static const char hex[] = "0123456789ABCDEF";
    for (unsigned int i = 0; i < length && used + 3 < sizeof(frame); ++i) {
        frame[used++] = hex[data[i] >> 4];
        frame[used++] = hex[data[i] & 15u];
    }
    frame[used++] = 0x1b; frame[used++] = '\\';
    return terminal_graphics_queue(terminal, (const unsigned char *)frame, used);
}

static int terminal_put_char(zx_pty *terminal, int ch) {
    return terminal && zx_tty_line_key(&terminal->tty, ch);
}

static int scheduler_pick_next(int from) {
    int best = -1;
    unsigned int best_priority = 0;
    for (unsigned int offset = 1; offset <= ZX_PROCESS_LIMIT; ++offset) {
        unsigned int i = (unsigned int)((from + (int)offset + ZX_PROCESS_LIMIT) %
                                        ZX_PROCESS_LIMIT);
        if (processes[i].state != ZX_PROCESS_READY || processes[i].stopped) continue;
        if (best < 0 || processes[i].priority > best_priority) {
            best = (int)i;
            best_priority = processes[i].priority;
        }
    }
    return best;
}

static zx_u64 scheduler_select(int old_index) {
    int next = scheduler_pick_next(old_index);
    if (next < 0) {
        current_process = -1;
        app_active = 0;
        paging_address_space_deactivate();
        tss.rsp0 = 0x9e0000ULL;
        for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i)
            if (processes[i].state == ZX_PROCESS_ZOMBIE) process_reap(i);
        if (scheduler_idle_frame) {
            zx_u64 idle = scheduler_idle_frame;
            scheduler_idle_frame = 0;
            scheduler_idle_turn = 0;
            return idle;
        }
        return 0;
    }
    zx_process *process = &processes[next];
    process->state = ZX_PROCESS_RUNNING;
    current_process = next;
    scheduler_last_process = next;
    app_active = 1;
    tss.rsp0 = process->kernel_stack_top;
    paging_address_space_activate(&process->address_space);
    /* Reap dead processes only after another address space is active. */
    for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i)
        if ((int)i != next && processes[i].state == ZX_PROCESS_ZOMBIE)
            process_reap(i);
    return process->saved_frame;
}

/* The kernel shell is the idle task. Do not alternate it with a live
 * foreground application on every timer tick: polling code such as BASIC
 * PAUSE must observe consecutive ticks, and the shell is only needed for a
 * console-switch request or after the foreground process exits. */
static int scheduler_idle_allowed(void) {
    if (!console_ready || !active_console || !active_console->foreground_pid)
        return 1;
    if (console_switch_pending >= 0) return 1;
    zx_process *foreground =
        process_find_pid(active_console->foreground_pid, 1);
    return !foreground || foreground->state == ZX_PROCESS_ZOMBIE ||
           foreground->state == ZX_PROCESS_FREE;
}

zx_u64 scheduler_tick(zx_u64 frame_pointer) {
    zx_u64 now = timer_ticks();
    for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i)
        if (processes[i].state == ZX_PROCESS_SLEEPING &&
            processes[i].wake_tick <= now) {
            processes[i].state = ZX_PROCESS_READY;
            processes[i].wait_channel = -1;
            processes[i].wait_channel_mask = 0;
            processes[i].wait_pipe = -1;
            processes[i].wait_pipe_write = 0;
        }

    if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT) {
        zx_interrupt_frame *idle = (zx_interrupt_frame *)frame_pointer;
        if ((idle->cs & 3u) == 0) {
            if (!scheduler_idle_safe) return 0;
            scheduler_idle_frame = frame_pointer;
        }
        int next = scheduler_pick_next(scheduler_last_process);
        if (next < 0) return 0;
        processes[next].state = ZX_PROCESS_RUNNING;
        current_process = next;
        scheduler_last_process = next;
        app_active = 1;
        scheduler_idle_turn = 1;
        tss.rsp0 = processes[next].kernel_stack_top;
        paging_address_space_activate(&processes[next].address_space);
        return processes[next].saved_frame;
    }
    int old = current_process;
    zx_process *process = &processes[old];
    zx_interrupt_frame *frame = (zx_interrupt_frame *)frame_pointer;
    /* Never switch away from a process while it is executing a kernel syscall.
       Such an interrupt frame has no user RSP/SS pair and cannot be restored
       as a suspended user context. Blocking syscalls switch explicitly below. */
    if ((frame->cs & 3u) != 3u) return 0;
    process->saved_frame = frame_pointer;
    if (process->state == ZX_PROCESS_RUNNING) process->state = ZX_PROCESS_READY;
    if (scheduler_idle_frame && scheduler_idle_safe && scheduler_idle_turn &&
        scheduler_idle_allowed()) {
        zx_u64 idle = scheduler_idle_frame;
        scheduler_idle_frame = 0;
        scheduler_idle_turn = 0;
        current_process = -1;
        app_active = 0;
        paging_address_space_deactivate();
        tss.rsp0 = 0x9e0000ULL;
        return idle;
    }
    int next = scheduler_pick_next(old);
    if (next < 0) {
        if (scheduler_idle_frame && scheduler_idle_allowed()) {
            zx_u64 idle = scheduler_idle_frame;
            scheduler_idle_frame = 0;
            scheduler_idle_turn = 0;
            current_process = -1;
            app_active = 0;
            paging_address_space_deactivate();
            tss.rsp0 = 0x9e0000ULL;
            return idle;
        }
        if (process->state == ZX_PROCESS_READY) process->state = ZX_PROCESS_RUNNING;
        return 0;
    }
    if (next == old) {
        process->state = ZX_PROCESS_RUNNING;
        scheduler_idle_turn = scheduler_idle_frame != 0;
        return 0;
    }
    (void)frame;
    processes[next].state = ZX_PROCESS_RUNNING;
    current_process = next;
    scheduler_last_process = next;
    app_active = 1;
    scheduler_idle_turn = scheduler_idle_frame != 0;
    tss.rsp0 = processes[next].kernel_stack_top;
    paging_address_space_activate(&processes[next].address_space);
    return processes[next].saved_frame;
}

zx_u64 scheduler_syscall_switch(zx_u64 frame_pointer) {
    if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT) return 0;
    int old = current_process;
    processes[old].saved_frame = frame_pointer;
    return scheduler_select(old);
}

static int process_is_foreground_root(unsigned int slot) {
    return slot < ZX_PROCESS_LIMIT && processes[slot].state != ZX_PROCESS_FREE &&
           processes[slot].foreground_root;
}

static void clear_foreground_child_launch_state(void) {
    pending_basic_path[0] = '\0';
    pending_spectrum_path[0] = '\0';
    pending_playwav_path[0] = '\0';
    return_to_file_manager = 0;
}

static zx_u64 return_to_shell_from_foreground(void) {
    for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i) {
        if (!processes[i].foreground) continue;
        terminal_owner_cleanup(processes[i].pid);
        net_tcp_close_owner(processes[i].pid);
        processes[i].state = ZX_PROCESS_ZOMBIE;
    }
    current_process = -1;
    app_active = 0;
    paging_address_space_deactivate();
    tss.rsp0 = 0x9e0000ULL;
    return 1;
}

int scheduler_has_live_processes(void) {
    for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i)
        if (processes[i].state == ZX_PROCESS_READY ||
            processes[i].state == ZX_PROCESS_RUNNING ||
            processes[i].state == ZX_PROCESS_SLEEPING)
            return 1;
    return 0;
}

zx_u64 scheduler_syscall_exit(zx_u64 frame_pointer) {
    (void)frame_pointer;
    if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT) return 0;
    int old = current_process;
    int foreground_root = process_is_foreground_root((unsigned int)old);
    if (!foreground_root && processes[old].foreground &&
        !processes[old].managed &&
        !process_parent_is_shell(processes[old].parent_pid))
        clear_foreground_child_launch_state();
    terminal_owner_cleanup(processes[old].pid);
    net_tcp_close_owner(processes[old].pid);
    process_publish_exit((unsigned int)old, processes[old].exit_kind,
                         processes[old].exit_status);
    if (processes[old].managed)
        debug_write("ZX Fusion: user application pages released\r\n");
    processes[old].state = ZX_PROCESS_ZOMBIE;
    if (foreground_root) return return_to_shell_from_foreground();
    return scheduler_select(old);
}

zx_u64 scheduler_fault(zx_u64 frame_pointer) {
    if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT) return 0;
    int old = current_process;
    int foreground_root = process_is_foreground_root((unsigned int)old);
    if (!foreground_root && processes[old].foreground &&
        !processes[old].managed &&
        !process_parent_is_shell(processes[old].parent_pid))
        clear_foreground_child_launch_state();
    processes[old].saved_frame = frame_pointer;
    terminal_owner_cleanup(processes[old].pid);
    net_tcp_close_owner(processes[old].pid);
    processes[old].faulted = 1;
    if (foreground_root) app_faulted = 1;
    zx_interrupt_frame *fault_frame = (zx_interrupt_frame *)frame_pointer;
    process_publish_exit((unsigned int)old, ZX_PROCESS_STATUS_FAULTED,
                         fault_frame ? fault_frame->vector : 0);
    if (processes[old].managed) {
        if (processes[old].console)
            processes[old].console->foreground_faulted = 1;
        debug_write("ZX Fusion: user fault recovered; app pages released\r\n");
    }
    processes[old].state = ZX_PROCESS_ZOMBIE;
    if (foreground_root) return return_to_shell_from_foreground();
    return scheduler_select(old);
}

static int process_materialize_lazy_page(zx_u64 page_address, int write, int execute) {
    if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT) return 0;
    zx_process *process = &processes[current_process];
    for (unsigned int i = 0; i < process->lazy_range_count; ++i) {
        const elf64_lazy_range *range = &process->lazy_ranges[i];
        if (page_address < range->start || page_address >= range->end) continue;
        if (write && !range->writable) return 0;
        if (execute && !range->executable) return 0;
        if (!paging_user_page_is_demandable(page_address)) return 0;
        void *page = pmm_alloc_page();
        if (page == 0) return 0;
        unsigned char *bytes = (unsigned char *)page;
        for (unsigned int byte = 0; byte < 4096; ++byte) bytes[byte] = 0;
        if (!paging_map_user_page(page_address, (zx_u64)page,
                                  range->writable, range->executable)) {
            pmm_free_page(page);
            return 0;
        }
        return 1;
    }
    return 0;
}

static int process_resolve_lazy_page(zx_u64 fault_address, zx_u64 error) {
    if ((error & (8ULL | 0x20ULL | 0x8000ULL)) != 0) return 0;
    return process_materialize_lazy_page(fault_address & ~4095ULL,
                                         (error & 2) != 0,
                                         (error & 0x10) != 0);
}

static int process_ensure_user_range(zx_u64 address, zx_u64 length, int write) {
    if (address < 0x800000ULL || address >= 0xc00000ULL || length == 0 ||
        length > 0xc00000ULL - address) return 0;
    zx_u64 first = address & ~4095ULL;
    zx_u64 last = (address + length - 1) & ~4095ULL;
    for (zx_u64 page = first; page <= last; page += 4096) {
        if (paging_user_range_mapped(page, 1)) continue;
        if (!process_materialize_lazy_page(page, write, 0)) return 0;
    }
    return 1;
}

static int process_user_range_mapped(zx_u64 address, zx_u64 length) {
    return process_ensure_user_range(address, length, 0) &&
           paging_user_range_mapped(address, length);
}

static int process_user_range_writable(zx_u64 address, zx_u64 length) {
    return process_ensure_user_range(address, length, 1) &&
           paging_user_range_writable(address, length);
}

static int copy_user_string_list(zx_u64 address, char *destination,
                                 unsigned int capacity, unsigned int *length) {
    if (!address) {
        *length = 0;
        return 1;
    }
    if (!process_user_range_mapped(address, 1)) return 0;
    if (((const char *)address)[0] == '\0') {
        *length = 0;
        return 1;
    }
    int previous_zero = 0;
    for (unsigned int i = 0; i < capacity; ++i) {
        if (!process_user_range_mapped(address + i, 1)) return 0;
        char ch = ((const char *)address)[i];
        destination[i] = ch;
        if (ch == '\0') {
            if (previous_zero && i > 0) {
                *length = i + 1;
                return 1;
            }
            previous_zero = 1;
        } else {
            previous_zero = 0;
        }
    }
    return 0;
}

static int copy_user_path(zx_u64 address, char *path, unsigned int capacity) {
    if (!address) return 0;
    for (unsigned int i = 0; i + 1 < capacity; ++i) {
        if (!process_user_range_mapped(address + i, 1)) return 0;
        path[i] = ((const char *)address)[i];
        if (path[i] == '\0') return 1;
    }
    return 0;
}

int exception_dispatch(zx_u64 vector, zx_u64 error, zx_u64 rip, zx_u64 cr2,
                       zx_u64 code_segment) {
    if (vector == 14 && (code_segment & 3) == 3 && app_active &&
        process_resolve_lazy_page(cr2, error)) return 1;
    debug_write("ZX Fusion: CPU exception vector=0x");
    debug_hex(vector);
    debug_write(" error=0x");
    debug_hex(error);
    debug_write(" rip=0x");
    debug_hex(rip);
    debug_write(" cr2=0x");
    debug_hex(cr2);
    debug_write(" cs=0x");
    debug_hex(code_segment);
    debug_write(" proc=");
    debug_hex(current_process < 0 ? 0xFFFFFFFFu : (unsigned int)current_process);
    debug_write("\r\n");
    /* A fault raised at CPL3 belongs to the foreground app. The ISR stub
       returns through user_return_from_ring3, discarding the user frame. */
    if ((code_segment & 3) == 3 && app_active) {
        app_fault_vector = vector;
        if (current_process >= 0 && current_process < ZX_PROCESS_LIMIT) {
            processes[current_process].faulted = 1;
            if (current_process == 0) app_faulted = 1;
            processes[current_process].state = ZX_PROCESS_ZOMBIE;
        }
        return 2;
    }
    console_error("FATAL CPU EXCEPTION - DETAILS IN DEBUG LOG");
    for (;;) __asm__ __volatile__("cli; hlt");
}

static const unsigned char *glyph(char ch) {
    static const unsigned char font[26][7] = {
        {14,17,17,31,17,17,17}, {30,17,17,30,17,17,30}, {14,17,16,16,16,17,14},
        {30,17,17,17,17,17,30}, {31,16,16,30,16,16,31}, {31,16,16,30,16,16,16},
        {14,17,16,23,17,17,15}, {17,17,17,31,17,17,17}, {14,4,4,4,4,4,14},
        {7,2,2,2,18,18,12}, {17,18,20,24,20,18,17}, {16,16,16,16,16,16,31},
        {17,27,21,21,17,17,17}, {17,25,25,21,19,19,17}, {14,17,17,17,17,17,14},
        {30,17,17,30,16,16,16}, {14,17,17,17,21,18,13}, {30,17,17,30,20,18,17},
        {15,16,16,14,1,1,30}, {31,4,4,4,4,4,4}, {17,17,17,17,17,17,14},
        {17,17,17,17,17,10,4}, {17,17,17,21,21,21,10}, {17,17,10,4,10,17,17},
        {17,17,10,4,4,4,4}, {31,1,2,4,8,16,31}
    };
    static const unsigned char numbers[10][7] = {
        {14,17,19,21,25,17,14}, {4,12,4,4,4,4,14}, {14,17,1,2,4,8,31},
        {30,1,1,14,1,1,30}, {2,6,10,18,31,2,2}, {31,16,16,30,1,1,30},
        {14,16,16,30,17,17,14}, {31,1,2,4,8,8,8}, {14,17,17,14,17,17,14},
        {14,17,17,15,1,1,14}
    };
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    if (ch >= 'A' && ch <= 'Z') return font[(unsigned)(ch - 'A')];
    if (ch >= '0' && ch <= '9') return numbers[(unsigned)(ch - '0')];
    static const unsigned char space[7] = {0,0,0,0,0,0,0};
    static const unsigned char left_bracket[7] = {6,4,4,4,4,4,6};
    static const unsigned char right_bracket[7] = {12,4,4,4,4,4,12};
    static const unsigned char colon[7] = {0,4,4,0,4,4,0};
    static const unsigned char period[7] = {0,0,0,0,0,6,6};
    static const unsigned char hyphen[7] = {0,0,0,31,0,0,0};
    static const unsigned char slash[7] = {1,2,2,4,8,8,16};
    static const unsigned char greater[7] = {16,8,4,2,4,8,16};
    static const unsigned char underscore[7] = {0,0,0,0,0,0,31};
    static const unsigned char bang[7] = {4,4,4,4,4,0,4};
    static const unsigned char quote[7] = {10,10,10,0,0,0,0};
    static const unsigned char hash[7] = {10,31,10,10,31,10,0};
    static const unsigned char dollar[7] = {4,15,20,14,5,30,4};
    static const unsigned char percent[7] = {24,25,2,4,8,19,3};
    static const unsigned char ampersand[7] = {12,18,20,8,21,18,13};
    static const unsigned char apostrophe[7] = {4,4,2,0,0,0,0};
    static const unsigned char left_paren[7] = {2,4,8,8,8,4,2};
    static const unsigned char right_paren[7] = {8,4,2,2,2,4,8};
    static const unsigned char asterisk[7] = {0,21,14,31,14,21,0};
    static const unsigned char plus[7] = {0,4,4,31,4,4,0};
    static const unsigned char comma[7] = {0,0,0,0,4,4,8};
    static const unsigned char semicolon[7] = {0,4,4,0,4,4,8};
    static const unsigned char less[7] = {2,4,8,16,8,4,2};
    static const unsigned char equal[7] = {0,31,0,31,0,0,0};
    static const unsigned char question[7] = {14,17,1,2,4,0,4};
    static const unsigned char at[7] = {14,17,23,21,23,16,14};
    static const unsigned char backslash[7] = {16,8,8,4,2,2,1};
    static const unsigned char caret[7] = {4,10,17,0,0,0,0};
    /* Spectrum uses character 0x60 for the pound sign rather than an ASCII
       backtick.  Keep the same byte value so tokenized BASIC text renders
       with the original ROM character set. */
    static const unsigned char pound[7] = {14,5,5,30,4,4,31};
    static const unsigned char copyright[7] = {14,17,21,21,21,17,14};
    static const unsigned char left_brace[7] = {2,4,4,8,4,4,2};
    static const unsigned char pipe[7] = {4,4,4,4,4,4,4};
    static const unsigned char right_brace[7] = {8,4,4,2,4,4,8};
    static const unsigned char tilde[7] = {0,0,9,22,0,0,0};
    if (ch == ' ') return space;
    if (ch == '[') return left_bracket;
    if (ch == ']') return right_bracket;
    if (ch == ':') return colon;
    if (ch == '.') return period;
    if (ch == '-') return hyphen;
    if (ch == '/') return slash;
    if (ch == '>') return greater;
    if (ch == '_') return underscore;
    if (ch == '!') return bang;
    if (ch == '"') return quote;
    if (ch == '#') return hash;
    if (ch == '$') return dollar;
    if (ch == '%') return percent;
    if (ch == '&') return ampersand;
    if (ch == '\'') return apostrophe;
    if (ch == '(') return left_paren;
    if (ch == ')') return right_paren;
    if (ch == '*') return asterisk;
    if (ch == '+') return plus;
    if (ch == ',') return comma;
    if (ch == ';') return semicolon;
    if (ch == '<') return less;
    if (ch == '=') return equal;
    if (ch == '?') return question;
    if (ch == '@') return at;
    if (ch == '\\') return backslash;
    if (ch == '^') return caret;
    if (ch == '`') return pound;
    if ((unsigned char)ch == 0x7f) return copyright;
    if (ch == '{') return left_brace;
    if (ch == '|') return pipe;
    if (ch == '}') return right_brace;
    if (ch == '~') return tilde;
    static const unsigned char blank[7] = {0,0,0,0,0,0,0};
    return blank;
}

static void fill_rect(volatile zx_u32 *pixels, zx_u32 stride,
                      zx_u32 x, zx_u32 y, zx_u32 w, zx_u32 h,
                      zx_u32 color) {
    for (zx_u32 row = y; row < y + h; ++row)
        for (zx_u32 col = x; col < x + w; ++col)
            pixels[row * stride + col] = color;
}

static void draw_text(volatile zx_u32 *pixels, zx_u32 stride,
                      zx_u32 x, zx_u32 y, const char *text,
                      zx_u32 scale, zx_u32 color) {
    while (*text) {
        const unsigned char *rows = glyph(*text++);
        for (zx_u32 row = 0; row < 7; ++row) {
            for (zx_u32 col = 0; col < 5; ++col) {
                if ((rows[row] & (1u << (4 - col))) != 0)
                    fill_rect(pixels, stride, x + col * scale, y + row * scale,
                              scale, scale, color);
            }
        }
        x += 6 * scale;
    }
}

static const zx_u32 zx_palette[16];

static int zx_is_udg(unsigned char character) {
    return character >= 0x80 && character < 0x80 + 21;
}

static int zx_is_mosaic(unsigned char character) {
    return character >= 0x95 && character <= 0xa4;
}

/* Spectrum block-graphics codes use bit 1 for top-left, bit 0 for
 * top-right, bit 3 for bottom-left, and bit 2 for bottom-right. */
static int zx_mosaic_pixel(unsigned char character, unsigned int row,
                           unsigned int column) {
    unsigned int quadrant = (row >= 4 ? 2u : 0u) + (column >= 4 ? 1u : 0u);
    static const unsigned char bits[4] = {1, 0, 3, 2};
    unsigned int bit = bits[quadrant];
    return ((character - 0x95u) & (1u << bit)) != 0;
}

static void console_draw_character(zx_u32 x, zx_u32 y, unsigned char character,
                                   unsigned int ink, unsigned int paper,
                                   int over) {
    zx_u32 foreground = zx_palette[ink & 15u];
    zx_u32 background = zx_palette[paper & 15u];
    if (!over) fill_rect(console_pixels, console_stride, x, y, 12, 18, background);
    if (zx_is_mosaic(character)) {
        for (unsigned int row = 0; row < 2; ++row)
            for (unsigned int column = 0; column < 2; ++column)
                if (zx_mosaic_pixel(character, row * 4, column * 4)) {
                    zx_u32 px = x + 2 + column * 4;
                    zx_u32 py = y + 1 + row * 8;
                    if (over) {
                        for (zx_u32 dy = 0; dy < 8; ++dy)
                            for (zx_u32 dx = 0; dx < 4; ++dx) {
                                zx_u32 offset = (py + dy) * console_stride + px + dx;
                                console_pixels[offset] = console_pixels[offset] == foreground
                                    ? background : foreground;
                            }
                    } else fill_rect(console_pixels, console_stride, px, py, 4, 8,
                                    foreground);
                }
        return;
    }
    if (zx_is_udg(character)) {
        const unsigned char *rows = zx_udg + (character - 0x80) * 8;
        for (unsigned int row = 0; row < 8; ++row)
            for (unsigned int column = 0; column < 8; ++column)
                if (rows[row] & (0x80u >> column)) {
                    zx_u32 px = x + 2 + column;
                    zx_u32 py = y + 1 + row * 2;
                    if (over) {
                        for (zx_u32 dy = 0; dy < 2; ++dy)
                            {
                                zx_u32 offset = (py + dy) * console_stride + px;
                                console_pixels[offset] = console_pixels[offset] == foreground
                                    ? background : foreground;
                            }
                    } else fill_rect(console_pixels, console_stride, px, py, 1, 2, foreground);
                }
        return;
    }
    const unsigned char *rows = glyph((char)character);
    for (unsigned int row = 0; row < 7; ++row)
        for (unsigned int column = 0; column < 5; ++column)
            if (rows[row] & (1u << (4 - column))) {
                zx_u32 px = x + column * 2;
                zx_u32 py = y + row * 2;
                if (over) {
                    for (zx_u32 dy = 0; dy < 2; ++dy)
                        for (zx_u32 dx = 0; dx < 2; ++dx) {
                            zx_u32 offset = (py + dy) * console_stride + (px + dx);
                            console_pixels[offset] = console_pixels[offset] == foreground
                                ? background : foreground;
                        }
                } else fill_rect(console_pixels, console_stride, px, py, 2, 2, foreground);
            }
}

static void console_store_cell(unsigned int cell, unsigned char character, int over) {
    unsigned short pixels[18] = {0};
    int udg = zx_is_udg(character), mosaic = zx_is_mosaic(character);
    const unsigned char *rows = udg ? zx_udg + (character - 0x80) * 8 : glyph((char)character);
    unsigned int height = (udg || mosaic) ? 8u : 7u;
    unsigned int width = (udg || mosaic) ? 8u : 5u;
    for (unsigned int y = 0; y < height; ++y)
        for (unsigned int x = 0; x < width; ++x) {
            int set = mosaic ? zx_mosaic_pixel(character, y, x) :
                (rows[y] & (1u << (width - 1 - x))) != 0;
            if (!set) continue;
            unsigned int px = (udg || mosaic) ? x + 2 : x * 2;
            unsigned int py = y * 2 + ((udg || mosaic) ? 1u : 0u);
            unsigned short bits = (unsigned short)(((udg || mosaic) ? 1u : 3u) << px);
            pixels[py] |= bits;
            pixels[py + 1] |= bits;
        }
    for (unsigned int y = 0; y < 18; ++y)
        if (over && console_cell_valid[cell]) console_cell_pixels[cell][y] ^= pixels[y];
        else console_cell_pixels[cell][y] = pixels[y];
    console_cell_valid[cell] = 1;
}

static void console_render_cell(unsigned int cell) {
    if (!console_ready || zx_gfx_active || !console_cell_valid[cell]) return;
    unsigned int x0 = 32 + (cell % 32) * 12;
    unsigned int y0 = CONSOLE_CONTENT_TOP + (cell / 32) * 18;
    if (x0 + 12 > console_width || y0 + 18 > prompt_y - 8) return;
    unsigned char attribute = zx_attributes[cell];
    unsigned int bright = (attribute & 0x40u) ? 8u : 0;
    unsigned int ink = console_cell_native_colors[cell] ? console_cell_ink[cell] :
        (attribute & 7u) | bright;
    unsigned int paper = console_cell_native_colors[cell] ? console_cell_paper[cell] :
        ((attribute >> 3) & 7u) | bright;
    if ((attribute & 0x80u) && ((timer_ticks() / 50) & 1u)) {
        unsigned int swap = ink; ink = paper; paper = swap;
    }
    for (unsigned int y = 0; y < 18; ++y)
        for (unsigned int x = 0; x < 12; ++x)
            console_pixels[(y0 + y) * console_stride + x0 + x] =
                zx_palette[(console_cell_pixels[cell][y] & (1u << x)) ? ink : paper];
}

static void console_flash_update(void) {
    if (zx_gfx_active) return;
    zx_u64 phase = timer_ticks() / 50;
    if (phase == console_flash_phase) return;
    console_flash_phase = phase;
    for (unsigned int cell = 0; cell < 32 * 24; ++cell) {
        if (zx_attributes[cell] & 0x80u) console_render_cell(cell);
    }
}

static const zx_u32 zx_palette[16] = {
    0x00000000, 0x000000c0, 0x00c00000, 0x00c000c0,
    0x0000c000, 0x0000c0c0, 0x00c0c000, 0x00c0c0c0,
    0x00000000, 0x000000ff, 0x00ff0000, 0x00ff00ff,
    0x0000ff00, 0x0000ffff, 0x00ffff00, 0x00ffffff
};

static unsigned int zx_bitmap_offset(unsigned int x, unsigned int y) {
    return ((y & 0xc0u) << 5) | ((y & 7u) << 8) | ((y & 0x38u) << 2) | (x >> 3);
}

static void zx_screen_geometry(unsigned int *scale, unsigned int *left,
                               unsigned int *top) {
    unsigned int s = zx_gfx_scale_override;
    if (s == 0) {
        unsigned int scale_x = console_width / 256u;
        unsigned int scale_y = console_height / 192u;
        s = scale_x < scale_y ? scale_x : scale_y;
    }
    if (s == 0) s = 1;
    *scale = s;
    *left = (console_width - 256u * s) / 2u;
    *top = (console_height - 192u * s) / 2u;
}

static void zx_render_cell(unsigned int cell_x, unsigned int cell_y) {
    if (!console_ready || console_width < 256 || console_height < 192 ||
        cell_x >= 32 || cell_y >= 24) return;
    unsigned int scale, left, top;
    zx_screen_geometry(&scale, &left, &top);
    unsigned char attribute = zx_attributes[cell_y * 32 + cell_x];
    unsigned int bright = (attribute & 0x40u) ? 8u : 0u;
    unsigned int ink = (attribute & 7u) | bright;
    unsigned int paper = ((attribute >> 3) & 7u) | bright;
    if ((attribute & 0x80u) != 0 && ((timer_ticks() / 50) & 1u) != 0) {
        unsigned int temporary = ink;
        ink = paper;
        paper = temporary;
    }
    int cursor_flash = zx_gfx_active && zx_cursor_visible &&
        (zx_cursor_x >> 3) == cell_x && (zx_cursor_y >> 3) == cell_y &&
        ((timer_ticks() / 50) & 1u) == 0;
    for (unsigned int dy = 0; dy < 8; ++dy) {
        unsigned int y = cell_y * 8 + dy;
        for (unsigned int dx = 0; dx < 8; ++dx) {
            unsigned int x = cell_x * 8 + dx;
            unsigned int offset = zx_bitmap_offset(x, y);
            zx_u32 color = (zx_bitmap[offset] & (0x80u >> (x & 7u)))
                ? zx_palette[ink] : zx_palette[paper];
            if (cursor_flash && (dx == 0 || dx == 7 || dy == 0 || dy == 7))
                color = zx_palette[zx_cursor_color];
            fill_rect(console_pixels, console_stride, left + x * scale,
                      top + y * scale, scale, scale, color);
        }
    }
}

static unsigned char zx_current_text_attribute(unsigned int flags, unsigned char previous) {
    unsigned int ink = zx_ink & 7u, paper = zx_paper & 7u;
    /* Transparent colors preserve the destination cell's existing color. */
    if (zx_ink == 8) ink = previous & 7u;
    if (zx_paper == 8) paper = (previous >> 3) & 7u;
    if (zx_text_inverse) { unsigned int swap = ink; ink = paper; paper = swap; }
    unsigned int bright = zx_text_bright ? 0x40u : 0;
    return (unsigned char)(ink | (paper << 3) | bright |
                           ((flags & 2u) ? 0x80u : 0));
}

static int zx_set_pixel(unsigned int x, unsigned int y, int on) {
    if (x >= 256 || y >= 192) return 0;
    unsigned int cell = (y >> 3) * 32 + (x >> 3);
    unsigned int offset = zx_bitmap_offset(x, y);
    unsigned char mask = (unsigned char)(0x80u >> (x & 7u));
    if (on) zx_bitmap[offset] |= mask;
    else zx_bitmap[offset] &= (unsigned char)~mask;
    zx_attributes[cell] = zx_current_text_attribute(0, zx_attributes[cell]);
    zx_render_cell(x >> 3, y >> 3);
    return 1;
}

static void zx_graphics_clear(void) {
    for (unsigned int i = 0; i < sizeof(zx_bitmap); ++i) zx_bitmap[i] = 0;
    unsigned char attribute = zx_current_text_attribute(0, 56);
    for (unsigned int i = 0; i < sizeof(zx_attributes); ++i) zx_attributes[i] = attribute;
    zx_text_x = zx_text_y = 0;
    if (console_ready)
        for (unsigned int y = 0; y < 24; ++y)
            for (unsigned int x = 0; x < 32; ++x) zx_render_cell(x, y);
}

static void zx_render_border(void) {
    if (!console_ready || !zx_gfx_active) return;
    fill_rect(console_pixels, console_stride, 0, 0, console_width, console_height,
              zx_palette[zx_border]);
    for (unsigned int y = 0; y < 24; ++y)
        for (unsigned int x = 0; x < 32; ++x) zx_render_cell(x, y);
}

static void zx_fill_border_samples(unsigned int x0, unsigned int width,
                                   unsigned int y, unsigned int height,
                                   const unsigned char *colors,
                                   unsigned int count) {
    if (width == 0 || count == 0 || height == 0) return;
    unsigned int start = 0;
    while (start < count) {
        unsigned int color = colors[start] & 15u;
        unsigned int end = start + 1u;
        while (end < count && (colors[end] & 15u) == color) ++end;
        unsigned int px0 = x0 + (start * width) / count;
        unsigned int px1 = x0 + (end * width) / count;
        if (px1 > px0)
            fill_rect(console_pixels, console_stride, px0, y, px1 - px0, height,
                      zx_palette[color]);
        start = end;
    }
}

static void zx_render_scan_row(unsigned int line, unsigned int y,
                               unsigned int left, unsigned int scale,
                               unsigned int line_len) {
    unsigned int screen_width = 256u * scale;
    unsigned int right_x = left + screen_width;
    unsigned int right_width = console_width > right_x ?
                               console_width - right_x : 0;
    const unsigned char *center =
        &zx_border_scan[line * ZX_BORDER_SCAN_STRIDE];
    const unsigned char *right = center + 128u;
    const unsigned char *left_samples = line == 0 ? zx_border_wrap :
        &zx_border_scan[(line - 1u) * ZX_BORDER_SCAN_STRIDE +
                        (line_len - ZX_BORDER_DETAIL_SAMPLES)];
    zx_fill_border_samples(0, left, y, 1, left_samples,
                           ZX_BORDER_DETAIL_SAMPLES);
    zx_fill_border_samples(left, screen_width, y, 1, center, 128u);
    zx_fill_border_samples(right_x, right_width, y, 1, right,
                           ZX_BORDER_DETAIL_SAMPLES);
}

static void zx_render_raster_border(void) {
    if (!console_ready || !zx_gfx_active || !zx_border_raster_active) return;
    if (console_width < 256 || console_height < 192) return;
    unsigned int scale, left, top;
    zx_screen_geometry(&scale, &left, &top);
    unsigned int total = zx_border_total_lines;
    unsigned int first = zx_border_first_line;
    unsigned int line_len = zx_border_line_len;
    if (total == 0 || total > sizeof(zx_border_lines) ||
        first + 192 > total) return;
    if (zx_border_full_active &&
        (line_len != 224u && line_len != 228u)) return;
    for (unsigned int y = 0; y < top; ++y) {
        unsigned int line = (y * first) / top;
        if (line >= total) line = total - 1;
        if (zx_border_full_active) {
            zx_render_scan_row(line, y, left, scale, line_len);
        } else {
            fill_rect(console_pixels, console_stride, 0, y, console_width, 1,
                      zx_palette[zx_border_lines[line] & 15u]);
        }
    }
    unsigned int screen_bottom = top + 192 * scale;
    if (screen_bottom > console_height) screen_bottom = console_height;
    for (unsigned int d = 0; d < 192; ++d) {
        unsigned int y0 = top + d * scale;
        if (y0 >= console_height) break;
        unsigned int height = scale;
        if (y0 + height > screen_bottom) height = screen_bottom - y0;
        unsigned int line = first + d;
        unsigned int left_color = zx_border_lines[line] & 15u;
        unsigned int right_color = zx_border_right[d] & 15u;
        if (left > 0) {
            if (zx_border_full_active) {
                const unsigned char *samples =
                    &zx_border_scan[(line - 1u) * ZX_BORDER_SCAN_STRIDE +
                                    (line_len - ZX_BORDER_DETAIL_SAMPLES)];
                zx_fill_border_samples(0, left, y0, height, samples,
                                       ZX_BORDER_DETAIL_SAMPLES);
            } else if (zx_border_detail_active) {
                for (unsigned int t = 0; t < ZX_BORDER_DETAIL_SAMPLES; ++t) {
                    unsigned int x0 = (t * left) / ZX_BORDER_DETAIL_SAMPLES;
                    unsigned int x1 = ((t + 1u) * left) / ZX_BORDER_DETAIL_SAMPLES;
                    if (x1 > x0)
                        fill_rect(console_pixels, console_stride, x0, y0, x1 - x0,
                                  height, zx_palette[
                                      zx_border_left_detail[d * ZX_BORDER_DETAIL_SAMPLES + t] & 15u]);
                }
            } else {
                fill_rect(console_pixels, console_stride, 0, y0, left, height,
                          zx_palette[left_color]);
            }
        }
        unsigned int right_x = left + 256 * scale;
        if (right_x < console_width) {
            unsigned int right_width = console_width - right_x;
            if (zx_border_full_active) {
                const unsigned char *samples =
                    &zx_border_scan[line * ZX_BORDER_SCAN_STRIDE + 128u];
                zx_fill_border_samples(right_x, right_width, y0, height,
                                       samples, ZX_BORDER_DETAIL_SAMPLES);
            } else if (zx_border_detail_active) {
                for (unsigned int t = 0; t < ZX_BORDER_DETAIL_SAMPLES; ++t) {
                    unsigned int x0 = (t * right_width) / ZX_BORDER_DETAIL_SAMPLES;
                    unsigned int x1 = ((t + 1u) * right_width) / ZX_BORDER_DETAIL_SAMPLES;
                    if (x1 > x0)
                        fill_rect(console_pixels, console_stride, right_x + x0, y0,
                                  x1 - x0, height, zx_palette[
                                      zx_border_right_detail[d * ZX_BORDER_DETAIL_SAMPLES + t] & 15u]);
                }
            } else {
                fill_rect(console_pixels, console_stride, right_x, y0,
                          right_width, height, zx_palette[right_color]);
            }
        }
    }
    unsigned int bottom_lines = total - first - 192;
    unsigned int bottom_pixels = console_height > screen_bottom ?
                                 console_height - screen_bottom : 0;
    for (unsigned int y = screen_bottom; y < console_height; ++y) {
        unsigned int line = first + 192;
        if (bottom_lines > 0 && bottom_pixels > 0) {
            line += ((y - screen_bottom) * bottom_lines) / bottom_pixels;
            if (line >= total) line = total - 1;
        }
        if (line >= total) line = total - 1;
        if (zx_border_full_active) {
            zx_render_scan_row(line, y, left, scale, line_len);
        } else {
            fill_rect(console_pixels, console_stride, 0, y, console_width, 1,
                      zx_palette[zx_border_lines[line] & 15u]);
        }
    }
    for (unsigned int y = 0; y < 24; ++y)
        for (unsigned int x = 0; x < 32; ++x) zx_render_cell(x, y);
}

static int zx_graphics_cursor(int x, int y, unsigned int color) {
    if (!zx_gfx_active || color > 15) return 0;
    if (zx_cursor_visible) {
        unsigned int old_x = zx_cursor_x, old_y = zx_cursor_y;
        zx_cursor_visible = 0;
        zx_render_cell(old_x >> 3, old_y >> 3);
    }
    if (x < 0 || y < 0) {
        return 1;
    }
    if (x >= 256 || y >= 192) return 0;
    zx_cursor_x = (unsigned int)x;
    zx_cursor_y = (unsigned int)y;
    zx_cursor_color = color;
    zx_cursor_visible = 1;
    zx_cursor_blink_phase = timer_ticks() / 50;
    zx_render_cell(zx_cursor_x >> 3, zx_cursor_y >> 3);
    return 1;
}

static void zx_graphics_cursor_blink(void) {
    if (!zx_gfx_active || !zx_cursor_visible) return;
    zx_u64 phase = timer_ticks() / 50;
    if (phase == zx_cursor_blink_phase) return;
    zx_cursor_blink_phase = phase;
    zx_render_cell(zx_cursor_x >> 3, zx_cursor_y >> 3);
}

static void zx_graphics_scroll(void) {
    for (unsigned int y = 0; y < 184; ++y)
        for (unsigned int x = 0; x < 256; ++x) {
            unsigned int from = zx_bitmap_offset(x, y + 8);
            unsigned int to = zx_bitmap_offset(x, y);
            unsigned char mask = (unsigned char)(0x80u >> (x & 7u));
            if (zx_bitmap[from] & (0x80u >> (x & 7u))) zx_bitmap[to] |= mask;
            else zx_bitmap[to] &= (unsigned char)~mask;
        }
    for (unsigned int y = 184; y < 192; ++y)
        for (unsigned int x = 0; x < 256; ++x) {
            unsigned int offset = zx_bitmap_offset(x, y);
            zx_bitmap[offset] &= (unsigned char)~(0x80u >> (x & 7u));
        }
    for (unsigned int y = 0; y < 23; ++y)
        for (unsigned int x = 0; x < 32; ++x)
            zx_attributes[y * 32 + x] = zx_attributes[(y + 1) * 32 + x];
    unsigned char attribute = zx_current_text_attribute(0, 56);
    for (unsigned int x = 0; x < 32; ++x) zx_attributes[23 * 32 + x] = attribute;
    for (unsigned int cell_y = 0; cell_y < 24; ++cell_y)
        for (unsigned int cell_x = 0; cell_x < 32; ++cell_x)
            zx_render_cell(cell_x, cell_y);
}

static void zx_graphics_character(char ch) {
    if (ch == '\n') {
        zx_text_x = 0;
        if (++zx_text_y >= 24) {
            zx_text_y = 23;
            zx_graphics_scroll();
        }
        return;
    }
    if (zx_text_x >= 32) { zx_text_x = 0; ++zx_text_y; }
    if (zx_text_y >= 24) { zx_graphics_character('\n'); }
    unsigned char character = (unsigned char)ch;
    int is_udg = zx_is_udg(character);
    int is_mosaic = zx_is_mosaic(character);
    const unsigned char *rows = is_udg
        ? zx_udg + (character - 0x80) * 8 : glyph(ch);
    unsigned int x0 = zx_text_x * 8, y0 = zx_text_y * 8;
    unsigned int cell = zx_text_y * 32 + zx_text_x;
    zx_attributes[cell] = zx_current_text_attribute(0, zx_attributes[cell]);
    for (unsigned int y = 0; y < 8; ++y)
        for (unsigned int x = 0; x < 8; ++x) {
            unsigned int px = x0 + x, py = y0 + y;
            unsigned int offset = zx_bitmap_offset(px, py);
            unsigned char mask = (unsigned char)(0x80u >> (px & 7u));
            int set = is_mosaic ? zx_mosaic_pixel(character, y, x) :
                is_udg ? (rows[y] & (0x80u >> x)) != 0 :
                (y < 7 && x < 5 && (rows[y] & (1u << (4 - x))) != 0);
            if (set) zx_bitmap[offset] |= mask;
            else zx_bitmap[offset] &= (unsigned char)~mask;
        }
    zx_render_cell(zx_text_x, zx_text_y);
    ++zx_text_x;
}

static int zx_graphics_text_at(unsigned int column, unsigned int row,
                              const char *text, unsigned int length, unsigned int flags) {
    if (!zx_gfx_active || column >= 32 || row >= 24 || length > 100 ||
        length > 32 - column) return 0;
    for (unsigned int i = 0; i < length; ++i) {
        unsigned char character = (unsigned char)text[i];
        int is_udg = zx_is_udg(character);
        int is_mosaic = zx_is_mosaic(character);
        const unsigned char *rows = is_udg
            ? zx_udg + (character - 0x80) * 8 : glyph(text[i]);
        unsigned int cell_x = column + i;
        unsigned int cell_y = row;
        unsigned int cell = cell_y * 32 + cell_x;
        zx_attributes[cell] = zx_current_text_attribute(flags, zx_attributes[cell]);
        for (unsigned int dy = 0; dy < 8; ++dy) {
            for (unsigned int dx = 0; dx < 8; ++dx) {
                unsigned int x = cell_x * 8 + dx;
                unsigned int y = cell_y * 8 + dy;
                unsigned int offset = zx_bitmap_offset(x, y);
                unsigned char mask = (unsigned char)(0x80u >> (x & 7u));
                int set = is_mosaic ? zx_mosaic_pixel(character, dy, dx) :
                    is_udg ? (rows[dy] & (0x80u >> dx)) != 0 :
                    (dy < 7 && dx < 5 &&
                     (rows[dy] & (1u << (4 - dx))) != 0);
                if (set) {
                    if (flags & 1u) zx_bitmap[offset] ^= mask;
                    else zx_bitmap[offset] |= mask;
                } else if ((flags & 1u) == 0) {
                    zx_bitmap[offset] &= (unsigned char)~mask;
                }
            }
        }
        zx_render_cell(cell_x, cell_y);
    }
    return 1;
}

static void zx_graphics_flash_update(void) {
    static zx_u64 previous_phase = ~0ULL;
    if (!zx_gfx_active) return;
    zx_u64 phase = timer_ticks() / 50;
    if (phase == previous_phase) return;
    previous_phase = phase;
    for (unsigned int cell = 0; cell < 32 * 24; ++cell)
        if (zx_attributes[cell] & 0x80u)
            zx_render_cell(cell % 32, cell / 32);
}

static void console_copy_line(char *destination, unsigned int capacity,
                              const char *source) {
    if (capacity == 0) return;
    unsigned int i = 0;
    while (i + 1 < capacity && source[i]) {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = '\0';
}

static void console_history_record(const char *left, const char *right,
                                   unsigned int right_x, zx_u32 left_color,
                                   zx_u32 right_color) {
    zx_console *console = active_console;
    zx_console_line *line = &console->lines[console->line_next];
    console_copy_line(line->left, sizeof(line->left), left);
    console_copy_line(line->right, sizeof(line->right), right);
    line->right_x = right_x;
    line->left_color = left_color;
    line->right_color = right_color;
    console->line_next =
        (console->line_next + 1) % ZX_CONSOLE_LINE_HISTORY;
    if (console->line_count < ZX_CONSOLE_LINE_HISTORY)
        ++console->line_count;
}

static void console_scroll(void) {
    zx_console *console = active_console;
    unsigned int snapshot_pages = (unsigned int)(
        (sizeof(zx_console_cell_history_node) + 4095u) / 4096u);
    zx_console_cell_history_node *node =
        (zx_console_cell_history_node *)pmm_alloc_pages(snapshot_pages);
    if (node) {
        node->next = 0;
        zx_console_cell_snapshot *snapshot = &node->snapshot;
        for (unsigned int cell = 0; cell < ZX_CONSOLE_CELL_COUNT; ++cell) {
            snapshot->valid[cell] = console_cell_valid[cell];
            snapshot->attributes[cell] = zx_attributes[cell];
            snapshot->ink[cell] = console_cell_ink[cell];
            snapshot->paper[cell] = console_cell_paper[cell];
            snapshot->native_colors[cell] = console_cell_native_colors[cell];
            for (unsigned int y = 0; y < 18; ++y)
                snapshot->pixels[cell][y] = console_cell_pixels[cell][y];
        }
        if (console->cell_history_tail)
            console->cell_history_tail->next = node;
        else
            console->cell_history_head = node;
        console->cell_history_tail = node;
        ++console->cell_history_count;
    }
    for (unsigned int cell = 0; cell < 32 * 23; ++cell) {
        console_cell_valid[cell] = console_cell_valid[cell + 32];
        zx_attributes[cell] = zx_attributes[cell + 32];
        console_cell_ink[cell] = console_cell_ink[cell + 32];
        console_cell_paper[cell] = console_cell_paper[cell + 32];
        console_cell_native_colors[cell] = console_cell_native_colors[cell + 32];
        for (unsigned int y = 0; y < 18; ++y)
            console_cell_pixels[cell][y] = console_cell_pixels[cell + 32][y];
    }
    for (unsigned int cell = 32 * 23; cell < 32 * 24; ++cell) {
        console_cell_valid[cell] = 0;
        zx_attributes[cell] = 56;
        console_cell_native_colors[cell] = 0;
    }
    const zx_u32 line_height = 18;
    zx_u32 content_bottom = prompt_y - 8;
    for (zx_u32 y = CONSOLE_CONTENT_TOP; y + line_height < content_bottom; ++y)
        for (zx_u32 x = 0; x < console_width; ++x)
            console_pixels[y * console_stride + x] =
                console_pixels[(y + line_height) * console_stride + x];
    fill_rect(console_pixels, console_stride, 0, content_bottom - line_height,
              console_width, line_height, 0x00080d18);
    console_y = content_bottom - line_height;
}

static void console_render_cell_snapshot(void) {
    zx_console *console = active_console;
    if (!console_ready || !console->cell_history_tail || zx_gfx_active) return;
    const zx_console_cell_snapshot *snapshot =
        &console->cell_history_tail->snapshot;
    for (unsigned int cell = 0; cell < ZX_CONSOLE_CELL_COUNT; ++cell) {
        unsigned int x0 = 32 + (cell % 32) * 12;
        unsigned int y0 = CONSOLE_CONTENT_TOP + (cell / 32) * 18;
        if (x0 + 12 > console_width || y0 + 18 > prompt_y - 8) continue;
        unsigned int attribute = snapshot->attributes[cell];
        unsigned int bright = (attribute & 0x40u) ? 8u : 0;
        unsigned int ink = snapshot->native_colors[cell] ?
            snapshot->ink[cell] : (attribute & 7u) | bright;
        unsigned int paper = snapshot->native_colors[cell] ?
            snapshot->paper[cell] : ((attribute >> 3) & 7u) | bright;
        if (!snapshot->valid[cell]) paper = 0;
        for (unsigned int y = 0; y < 18; ++y)
            for (unsigned int x = 0; x < 12; ++x)
                console_pixels[(y0 + y) * console_stride + x0 + x] =
                    zx_palette[(snapshot->pixels[cell][y] & (1u << x)) ? ink : paper];
    }
}

static void console_line(const char *message, const char *status, zx_u32 status_color) {
    if (!console_ready) return;
    if (console_y + 18 > prompt_y - 8) console_scroll();
    draw_text(console_pixels, console_stride, 32, console_y, status, 2, status_color);
    draw_text(console_pixels, console_stride, 32 + 6 * 2 * 6, console_y,
              message, 2, 0x00c5d3df);
    console_history_record(status, message, 32 + 6 * 2 * 6, status_color,
                           0x00c5d3df);
    console_y += 18;
}

static void console_ok(const char *message) {
    console_line(message, "[ OK ]", 0x0000e890);
}

/* Render bytes from the local console TTY output ring.  Keeping this path
 * separate from console_line() makes local output obey the same queued TTY
 * ownership rules as PTYs, while retaining the Spectrum-style line history. */
static void console_tty_flush(void) {
    zx_console *console = active_console;
    int byte;
    while ((byte = zx_tty_output_get(&console->tty)) >= 0) {
        /* Keep ANSI state per console so fragmented output cannot leak
         * between virtual consoles. */
        if (console->output_ansi_state == 1) {
            if (byte == '[') {
                console->output_ansi_state = 2;
                console->output_ansi_param = 0;
                console->output_ansi_have_param = 0;
            } else {
                console->output_ansi_state = 0;
            }
            continue;
        }
        if (console->output_ansi_state == 2) {
            if (byte >= '0' && byte <= '9') {
                if (console->output_ansi_param < 1000)
                    console->output_ansi_param =
                        console->output_ansi_param * 10 + (unsigned int)(byte - '0');
                console->output_ansi_have_param = 1;
                continue;
            }
            if (byte == ';') continue;
            if (byte >= 0x40 && byte <= 0x7e) {
                unsigned int param = console->output_ansi_have_param ?
                    console->output_ansi_param : 0;
                if (byte == 'J' && (param == 0 || param == 2)) {
                    console->output_length = 0;
                    console_clear_screen();
                } else if (byte == 'K') {
                    console->output_length = 0;
                }
                console->output_ansi_state = 0;
                console->output_ansi_param = 0;
                console->output_ansi_have_param = 0;
                continue;
            }
            console->output_ansi_state = 0;
            continue;
        }
        if (byte == 0x1b) {
            console->output_ansi_state = 1;
            continue;
        }
        if (byte == '\r') continue;
        if (byte == '\n') {
            console->output_line[console->output_length] = '\0';
            console_line(console->output_line, "      ", 0x0000e890);
            console->output_length = 0;
            continue;
        }
        if (byte == '\b') {
            if (console->output_length) --console->output_length;
            continue;
        }
        if (byte < 32 || byte > 126) continue;
        if (console->output_length + 1 >= sizeof(console->output_line)) {
            console->output_line[console->output_length] = '\0';
            console_line(console->output_line, "      ", 0x0000e890);
            console->output_length = 0;
        }
        console->output_line[console->output_length++] = (char)byte;
    }
    if (console->output_length) {
        console->output_line[console->output_length] = '\0';
        console_line(console->output_line, "      ", 0x0000e890);
        console->output_length = 0;
    }
}

static void console_text(const char *message) {
    if (!console_ready || !message) return;
    unsigned int length = 0;
    while (message[length]) ++length;
    if (!zx_tty_output_write(&active_console->tty,
                             (const unsigned char *)message, length)) {
        /* Preserve the old bounded line behaviour if a caller ever fills the
         * ring: flush it and retry once before dropping the message. */
        console_tty_flush();
        (void)zx_tty_output_write(&active_console->tty,
                                  (const unsigned char *)message, length);
    }
    console_tty_flush();
}

static unsigned int app_input_capacity(void) {
    if (zx_gfx_active) return zx_input_gfx_x < 32 ? 32 - zx_input_gfx_x : 0;
    if (app_input_start_x + 16 >= console_width) return 0;
    return (console_width - app_input_start_x - 16) / 12;
}

static void app_refresh_input(void) {
    if (!app_input_editing) return;
    if (zx_gfx_active) {
        zx_graphics_cursor(-1, -1, 15);
        unsigned int old_x = zx_text_x, old_y = zx_text_y;
        unsigned int cells = app_input_length;
        unsigned int capacity = app_input_capacity();
        if (cells < capacity) ++cells;
        if (cells > app_input_capacity()) cells = app_input_capacity();
        for (unsigned int i = 0; i < cells; ++i) {
            zx_text_x = zx_input_gfx_x + i;
            zx_text_y = zx_input_gfx_y;
            zx_graphics_character(i < app_input_length ? app_input_buffer[i] : ' ');
        }
        zx_text_x = zx_input_gfx_x + app_input_cursor;
        zx_text_y = zx_input_gfx_y;
        zx_graphics_cursor((int)(zx_text_x * 8), (int)(zx_text_y * 8), 15);
        (void)old_x;
        (void)old_y;
        return;
    }
    zx_u32 right = console_width > 16 ? console_width - 16 : console_width;
    if (app_input_start_x >= right) return;
    fill_rect(console_pixels, console_stride, app_input_start_x, app_line_y,
              right - app_input_start_x, 16, 0x00080d18);
    draw_text(console_pixels, console_stride, app_input_start_x, app_line_y,
              app_input_buffer, 2, 0x00c5d3df);
    zx_u32 x = app_input_start_x + app_input_cursor * 12;
    if (((timer_ticks() / 32) & 1u) == 0 && x + 12 <= right) {
        fill_rect(console_pixels, console_stride, x, app_line_y, 12, 16, 0x00c5d3df);
        if (app_input_cursor < app_input_length) {
            char current[2] = {app_input_buffer[app_input_cursor], '\0'};
            draw_text(console_pixels, console_stride, x, app_line_y,
                      current, 2, 0x00080d18);
        }
    }
}

static void app_update_input_cursor(void) {
    if (!app_input_editing) return;
    zx_u64 phase = timer_ticks() / 32;
    if (phase == app_input_blink_phase) return;
    app_input_blink_phase = phase;
    app_refresh_input();
}

static unsigned int capability_required(zx_u64 number) {
    switch (number) {
    case ZX_SYS_READ_FILE:
    case ZX_SYS_WRITE_FILE:
    case ZX_SYS_LIST_DIR:
    case ZX_SYS_GET_CWD:
    case ZX_SYS_CHDIR:
    case ZX_SYS_COPY_FILE:
    case ZX_SYS_MOVE_FILE:
    case ZX_SYS_MAKE_DIRECTORY:
    case ZX_SYS_DELETE_PATH:
    case ZX_SYS_FM_SAVE:
    case ZX_SYS_FM_RESTORE:
    case ZX_SYS_RENAME_PATH:
    case ZX_SYS_DISK_SPACE:
    case ZX_SYS_SSH_HOSTKEY:
    case ZX_SYS_SSH_PASSWORD:
    case ZX_SYS_SSH_AUTHORIZED_KEY:
    case ZX_SYS_REPLACE_FILE:
    case ZX_SYS_SET_FILE_METADATA:
    case ZX_SYS_GFX_LOAD_SCREEN:
    case ZX_SYS_FILE_OPEN:
    case ZX_SYS_FILE_READ:
    case ZX_SYS_FILE_WRITE:
    case ZX_SYS_FILE_SEEK:
    case ZX_SYS_FILE_CLOSE:
    case ZX_SYS_COPY_FILE_OVERWRITE:
    case ZX_SYS_MOVE_FILE_OVERWRITE:
    case ZX_SYS_FILE_RESIZE:
        return ZX_CAP_FS;
    case ZX_SYS_BASIC_OPEN:
    case ZX_SYS_SPECTRUM_OPEN:
    case ZX_SYS_PLAYWAV_OPEN:
        return ZX_CAP_ALL;
    case ZX_SYS_NET_POLL:
    case ZX_SYS_NET_LISTEN:
    case ZX_SYS_NET_ACCEPT:
    case ZX_SYS_NET_RECEIVE:
    case ZX_SYS_NET_SEND:
    case ZX_SYS_NET_CLOSE:
    case ZX_SYS_NET_ACCEPT_CONNECTION:
    case ZX_SYS_NET_RECEIVE_CONNECTION:
    case ZX_SYS_NET_SEND_CONNECTION:
    case ZX_SYS_NET_CLOSE_CONNECTION:
    case ZX_SYS_NET_CONNECT:
    case ZX_SYS_NET_UNLISTEN:
    case ZX_SYS_NET_ACCEPT_CONNECTION_ON:
    case ZX_SYS_NET_LISTEN_DYNAMIC:
    case ZX_SYS_DNS_RESOLVE:
    case ZX_SYS_NET_PING:
    case ZX_SYS_NET_CONFIG:
        return ZX_CAP_NET;
    case ZX_SYS_SPAWN:
    case ZX_SYS_SPAWN_PTY:
    case ZX_SYS_SPAWN_ARGS:
    case ZX_SYS_SPAWN_PTY_ARGS:
    case ZX_SYS_KILL:
    case ZX_SYS_SET_PRIORITY:
        return ZX_CAP_PROC;
    case ZX_SYS_AUDIT_READ:
        return ZX_CAP_AUDIT;
    default:
        return 0;
    }
}

zx_u64 syscall_dispatch(zx_u64 number, zx_u64 argument1, zx_u64 argument2,
                        zx_u64 argument3, zx_u64 argument4) {
    unsigned int capability = capability_required(number);
    if (capability && current_process >= 0 &&
        current_process < ZX_PROCESS_LIMIT &&
        (processes[current_process].capabilities & capability) != capability)
        return (zx_u64)-1;
    if (current_process >= 0 && current_process < ZX_PROCESS_LIMIT &&
        processes[current_process].terminal_handle) {
        zx_pty *graphics_terminal =
            terminal_find(processes[current_process].terminal_handle);
        if (number == ZX_SYS_CONSOLE_CLEAR) {
            static const unsigned char clear_sequence[] = "\033[2J\033[H";
            return terminal_write_output(graphics_terminal, clear_sequence,
                                         sizeof(clear_sequence) - 1) ? 0 : (zx_u64)-1;
        }
        if (number == ZX_SYS_GFX_MODE) {
            if (argument1 > 1) return (zx_u64)-1;
            static const unsigned char clear_sequence[] = "\033[2J\033[H";
            if (!terminal_graphics_emit(graphics_terminal, "MD",
                                        (unsigned int)argument1, 0, 0))
                return (zx_u64)-1;
            return terminal_write_output(graphics_terminal, clear_sequence,
                                         sizeof(clear_sequence) - 1) ? 0 : (zx_u64)-1;
        }
        if (number == ZX_SYS_GFX_CLEAR) {
            static const unsigned char clear_sequence[] = "\033[2J\033[H";
            if (!terminal_graphics_emit(graphics_terminal, "FR", 0, 0, 0))
                return (zx_u64)-1;
            return terminal_write_output(graphics_terminal, clear_sequence,
                                         sizeof(clear_sequence) - 1) ? 0 : (zx_u64)-1;
        }
        if (number == ZX_SYS_GFX_TEXT_AT) {
            unsigned int length = (unsigned int)(argument4 & 0xffu);
            if (length == 0 || length > 100 || argument3 == 0 ||
                argument1 >= 32 || argument2 >= 24 ||
                !process_user_range_mapped(argument3, length))
                return (zx_u64)-1;
            if (!terminal_graphics_cursor(graphics_terminal,
                                          (unsigned int)argument1,
                                          (unsigned int)argument2))
                return (zx_u64)-1;
            return terminal_write_output(graphics_terminal,
                                         (const unsigned char *)argument3,
                                         length) ? 0 : (zx_u64)-1;
        }
        if (number == ZX_SYS_GFX_SET_UDG) {
            if (argument1 >= 21 || argument2 == 0 ||
                !process_user_range_mapped(argument2, 8)) return (zx_u64)-1;
            return terminal_graphics_emit(graphics_terminal, "UDG",
                                          (unsigned int)argument1,
                                          (const unsigned char *)argument2, 8) ?
                0 : (zx_u64)-1;
        }
        if (number == ZX_SYS_GFX_WRITE_BYTE) {
            if (argument1 < 16384 || argument1 >= 16384 + sizeof(zx_bitmap) ||
                argument2 > 255) return (zx_u64)-1;
            unsigned char value = (unsigned char)argument2;
            return terminal_graphics_emit(graphics_terminal, "WB",
                                          (unsigned int)(argument1 - 16384),
                                          &value, 1) ? 0 : (zx_u64)-1;
        }
        if (number == ZX_SYS_GFX_WRITE_ATTRIBUTE) {
            if (argument1 < 22528 ||
                argument1 >= 22528 + sizeof(zx_attributes) || argument2 > 255)
                return (zx_u64)-1;
            unsigned char value = (unsigned char)argument2;
            return terminal_graphics_emit(graphics_terminal, "WA",
                                          (unsigned int)(argument1 - 22528),
                                          &value, 1) ? 0 : (zx_u64)-1;
        }
        if (number == ZX_SYS_GFX_LOAD_SCREEN) {
            if (argument1 == 0 || !process_user_range_mapped(argument1, 6912))
                return (zx_u64)-1;
            const unsigned char *screen = (const unsigned char *)argument1;
            for (unsigned int offset = 0; offset < 6912; offset += 256) {
                unsigned int length = 6912 - offset;
                if (length > 256) length = 256;
                if (!terminal_graphics_emit(graphics_terminal, "FB", offset,
                                            screen + offset, length))
                    return (zx_u64)-1;
            }
            return 0;
        }
        if (number == ZX_SYS_GFX_PLOT) {
            if ((long long)argument1 < 0 || (long long)argument2 < 0 ||
                argument1 >= 256 || argument2 >= 192) return (zx_u64)-1;
            unsigned char point[4] = {
                (unsigned char)argument1, (unsigned char)(argument1 >> 8),
                (unsigned char)argument2, (unsigned char)(argument2 >> 8)};
            return terminal_graphics_emit(graphics_terminal, "PX", 0,
                                          point, sizeof(point)) ? 0 : (zx_u64)-1;
        }
        if (number == ZX_SYS_GFX_COLORS) {
            if (argument1 > 15 || argument2 > 15) return (zx_u64)-1;
            unsigned char colors[2] = {(unsigned char)argument1,
                                       (unsigned char)argument2};
            return terminal_graphics_emit(graphics_terminal, "CL", 0,
                                          colors, sizeof(colors)) ? 0 : (zx_u64)-1;
        }
        if (number == ZX_SYS_GFX_BORDER) {
            if (argument1 > 7) return (zx_u64)-1;
            unsigned char border = (unsigned char)argument1;
            return terminal_graphics_emit(graphics_terminal, "BD", 0,
                                          &border, 1) ? 0 : (zx_u64)-1;
        }
        if (number == ZX_SYS_GFX_STYLE) {
            if (argument1 > 1 || argument2 > 1) return (zx_u64)-1;
            unsigned char style[2] = {(unsigned char)argument1,
                                      (unsigned char)argument2};
            return terminal_graphics_emit(graphics_terminal, "ST", 0,
                                          style, sizeof(style)) ? 0 : (zx_u64)-1;
        }
        if (number == ZX_SYS_GFX_PLOT) {
            if ((long long)argument1 < 0 || (long long)argument2 < 0 ||
                argument1 >= 256 || argument2 >= 192)
                return (zx_u64)-1;
            return terminal_graphics_plot(graphics_terminal,
                                          (unsigned int)argument1,
                                          (unsigned int)argument2) ? 0 : (zx_u64)-1;
        }
        if (number == ZX_SYS_GFX_MODE || number == ZX_SYS_GFX_SET_UDG ||
            number == ZX_SYS_GFX_STYLE || number == ZX_SYS_GFX_TEXT_AT ||
            number == ZX_SYS_GFX_CLEAR || number == ZX_SYS_GFX_PLOT ||
            number == ZX_SYS_GFX_POINT || number == ZX_SYS_GFX_READ_BYTE ||
            number == ZX_SYS_GFX_WRITE_ATTRIBUTE || number == ZX_SYS_GFX_WRITE_BYTE ||
            number == ZX_SYS_GFX_LOAD_SCREEN ||
            number == ZX_SYS_SPECTRUM_IN || number == ZX_SYS_GAME_CONTROLS ||
            number == ZX_SYS_KEYBOARD_STATE || number == ZX_SYS_KEYBOARD_POLL ||
            number == ZX_SYS_GFX_COLORS ||
            number == ZX_SYS_GFX_BORDER || number == ZX_SYS_GFX_BORDER_RASTER ||
            number == ZX_SYS_GFX_BORDER_RASTER_DETAIL ||
            number == ZX_SYS_GFX_BORDER_RASTER_FULL ||
            number == ZX_SYS_GFX_SCALE ||
            number == ZX_SYS_GFX_CURSOR ||
            number == ZX_SYS_GFX_SCROLL || number == ZX_SYS_CONSOLE_SCROLL ||
            number == ZX_SYS_CONSOLE_ROWS || number == ZX_SYS_CONSOLE_DRAW_AT)
            return (zx_u64)-1;
    }
    if (number == ZX_SYS_SSH_PASSWORD) {
        static const char sshd_path[] = "/USR/BIN/SSHD.ELF";
        static const char password_path[] = "/ETC/SSH/PASSWORD";
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || !process_user_range_writable(argument1, 32))
            return (zx_u64)-1;
        for (unsigned int i = 0; i < sizeof(sshd_path); ++i)
            if (processes[current_process].name[i] != sshd_path[i])
                return (zx_u64)-1;
        if (!sshd_password_ready) {
            unsigned char file[64];
            zx_u32 size = 0;
            if (!disk_ready || !vfs_read_file(password_path, file,
                    sizeof(file), &size) || size != sizeof(file))
                return (zx_u64)-1;
            unsigned int length = 0;
            while (length < sizeof(sshd_password) && file[length]) {
                unsigned char ch = file[length];
                if (ch < 32 || ch > 126) return (zx_u64)-1;
                sshd_password[length++] = ch;
            }
            if (!length || length == sizeof(sshd_password)) return (zx_u64)-1;
            sshd_password_ready = 1;
            for (unsigned int i = 0; i < sizeof(file); ++i) file[i] = 0;
        }
        for (unsigned int i = 0; i < sizeof(sshd_password); ++i)
            ((unsigned char *)argument1)[i] = sshd_password[i];
        return 0;
    }
    if (number == ZX_SYS_SSH_AUTHORIZED_KEY) {
        static const char sshd_path[] = "/USR/BIN/SSHD.ELF";
        static const char key_path[] = "/ETC/SSH/AUTHKEY";
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || !process_user_range_writable(argument1, 32))
            return (zx_u64)-1;
        for (unsigned int i = 0; i < sizeof(sshd_path); ++i)
            if (processes[current_process].name[i] != sshd_path[i])
                return (zx_u64)-1;
        if (!sshd_authorized_key_ready) {
            zx_u32 key_size = 0;
            if (!disk_ready || !vfs_read_file(key_path, sshd_authorized_key,
                    sizeof(sshd_authorized_key), &key_size) ||
                key_size != sizeof(sshd_authorized_key)) return (zx_u64)-1;
            unsigned char nonzero = 0;
            for (unsigned int i = 0; i < sizeof(sshd_authorized_key); ++i)
                nonzero |= sshd_authorized_key[i];
            if (!nonzero) return (zx_u64)-1;
            sshd_authorized_key_ready = 1;
        }
        for (unsigned int i = 0; i < sizeof(sshd_authorized_key); ++i)
            ((unsigned char *)argument1)[i] = sshd_authorized_key[i];
        return 0;
    }
    if (number == ZX_SYS_SSH_HOSTKEY) {
        static const char sshd_path[] = "/USR/BIN/SSHD.ELF";
        static const char key_path[] = "/ETC/SSH/HOSTKEY";
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || !process_user_range_writable(argument1, 32))
            return (zx_u64)-1;
        for (unsigned int i = 0; i < sizeof(sshd_path); ++i)
            if (processes[current_process].name[i] != sshd_path[i])
                return (zx_u64)-1;
        if (!sshd_host_seed_ready) {
            zx_u32 key_size = 0;
            int loaded = disk_ready && vfs_read_file(key_path,
                sshd_host_seed, sizeof(sshd_host_seed), &key_size) &&
                key_size == sizeof(sshd_host_seed);
            unsigned char nonzero = 0;
            if (loaded)
                for (unsigned int i = 0; i < sizeof(sshd_host_seed); ++i)
                    nonzero |= sshd_host_seed[i];
            if (!loaded || !nonzero) {
                zx_u64 word = 0;
                for (unsigned int offset = 0; offset < sizeof(sshd_host_seed); offset += 8) {
                    int ready = 0;
                    for (unsigned int attempt = 0; attempt < 10; ++attempt)
                        if (cpu_random_u64(&word)) { ready = 1; break; }
                    if (!ready) {
                        for (unsigned int i = 0; i < sizeof(sshd_host_seed); ++i)
                            sshd_host_seed[i] = 0;
                        word = 0;
                        return (zx_u64)-1;
                    }
                    for (unsigned int byte = 0; byte < 8; ++byte)
                        sshd_host_seed[offset + byte] = (unsigned char)(word >> (byte * 8));
                    word = 0;
                }
                if (!disk_ready || !vfs_write_fixed_file(key_path,
                        sshd_host_seed, sizeof(sshd_host_seed))) {
                    for (unsigned int i = 0; i < sizeof(sshd_host_seed); ++i)
                        sshd_host_seed[i] = 0;
                    return (zx_u64)-1;
                }
            }
            sshd_host_seed_ready = 1;
        }
        for (unsigned int i = 0; i < sizeof(sshd_host_seed); ++i)
            ((unsigned char *)argument1)[i] = sshd_host_seed[i];
        return 0;
    }
    if (number == ZX_SYS_RANDOM) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            !cpu_rdrand_available || argument1 == 0 || argument2 == 0 ||
            argument2 > ZX_SYS_RANDOM_MAX ||
            !process_user_range_writable(argument1, argument2)) return (zx_u64)-1;
        unsigned char generated[ZX_SYS_RANDOM_MAX];
        zx_u64 word = 0;
        for (zx_u64 offset = 0; offset < argument2; offset += 8) {
            int ready = 0;
            for (unsigned int attempt = 0; attempt < 10; ++attempt) {
                if (cpu_random_u64(&word)) {
                    ready = 1;
                    break;
                }
            }
            if (!ready) {
                volatile unsigned char *wipe = generated;
                for (unsigned int i = 0; i < sizeof(generated); ++i) wipe[i] = 0;
                word = 0;
                return (zx_u64)-1;
            }
            for (unsigned int byte = 0; byte < 8 && offset + byte < argument2; ++byte)
                generated[offset + byte] = (unsigned char)(word >> (byte * 8));
            word = 0;
        }
        unsigned char *destination = (unsigned char *)argument1;
        for (zx_u64 i = 0; i < argument2; ++i) destination[i] = generated[i];
        volatile unsigned char *wipe = generated;
        for (unsigned int i = 0; i < sizeof(generated); ++i) wipe[i] = 0;
        return 0;
    }
    if (number == ZX_SYS_NET_POLL) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
            return (zx_u64)-1;
        net_poll();
        return 0;
    }
    if (number == ZX_SYS_NET_CONNECT) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument2 == 0 || argument2 > 65535 ||
            !process_user_range_mapped(argument1, 4)) return (zx_u64)-1;
        unsigned char address[4];
        for (unsigned int i = 0; i < sizeof(address); ++i)
            address[i] = ((const unsigned char *)argument1)[i];
        return (zx_u64)net_tcp_connect(address, (unsigned short)argument2,
                                       processes[current_process].pid);
    }
    if (number == ZX_SYS_NET_PING) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || !process_user_range_mapped(argument1, 4) ||
            !net_is_ready()) return (zx_u64)-1;
        unsigned char address[4];
        for (unsigned int i = 0; i < sizeof(address); ++i)
            address[i] = ((const unsigned char *)argument1)[i];
        zx_u64 elapsed = 0;
        return net_ping(address, &elapsed) ? elapsed : (zx_u64)-1;
    }
    if (number == ZX_SYS_NET_CONFIG) {
        if (!net_is_ready() || argument1 == 0 ||
            !process_user_range_writable(argument1, sizeof(zx_net_config)))
            return (zx_u64)-1;
        zx_net_config config;
        net_get_ip(config.address);
        net_get_netmask(config.netmask);
        net_get_gateway(config.gateway);
        net_get_dns(config.dns);
        net_get_mac(config.mac);
        config.prefix = net_get_prefix();
        config.dhcp = net_dhcp_acquired() ? 1u : 0u;
        for (unsigned int i = 0; i < sizeof(config); ++i)
            ((unsigned char *)argument1)[i] = ((unsigned char *)&config)[i];
        return 0;
    }
    if (number == ZX_SYS_DNS_RESOLVE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument2 == 0 || argument2 > 253 ||
            argument3 == 0 || !process_user_range_mapped(argument1, argument2) ||
            !process_user_range_writable(argument3, 4)) return (zx_u64)-1;
        unsigned char hostname[253], address[4];
        for (zx_u64 i = 0; i < argument2; ++i)
            hostname[i] = ((const unsigned char *)argument1)[i];
        if (!net_dns_resolve(hostname, (unsigned int)argument2, address))
            return (zx_u64)-1;
        for (unsigned int i = 0; i < sizeof(address); ++i)
            ((unsigned char *)argument3)[i] = address[i];
        return 0;
    }
    if (number == ZX_SYS_NET_LISTEN) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > 65535) return (zx_u64)-1;
        return net_tcp_listen((unsigned short)argument1,
                              processes[current_process].pid) ? 0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_NET_LISTEN_DYNAMIC) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
            return (zx_u64)-1;
        unsigned short assigned_port = 0;
        if (!net_tcp_listen_dynamic(processes[current_process].pid,
                                    &assigned_port)) return (zx_u64)-1;
        return assigned_port;
    }
    if (number == ZX_SYS_NET_UNLISTEN) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > 65535) return (zx_u64)-1;
        return net_tcp_unlisten((unsigned short)argument1,
                               processes[current_process].pid) ? 0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_NET_ACCEPT) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT) return (zx_u64)-1;
        net_poll();
        return (zx_u64)net_tcp_accept(processes[current_process].pid);
    }
    if (number == ZX_SYS_NET_RECEIVE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument2 == 0 || argument2 > ZX_SYS_NET_BUFFER_MAX ||
            !process_user_range_mapped(argument1, argument2)) return (zx_u64)-1;
        net_poll();
        unsigned char buffer[ZX_SYS_NET_BUFFER_MAX];
        int length = net_tcp_receive(processes[current_process].pid, buffer,
                                     (unsigned int)argument2);
        if (length == -2) return (zx_u64)-2;
        if (length < 0) return (zx_u64)-1;
        for (int i = 0; i < length; ++i) ((unsigned char *)argument1)[i] = buffer[i];
        return (zx_u64)length;
    }
    if (number == ZX_SYS_NET_SEND) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument2 == 0 || argument2 > ZX_SYS_NET_BUFFER_MAX ||
            !process_user_range_mapped(argument1, argument2)) return (zx_u64)-1;
        unsigned char buffer[ZX_SYS_NET_BUFFER_MAX];
        for (zx_u64 i = 0; i < argument2; ++i) buffer[i] = ((const unsigned char *)argument1)[i];
        net_poll();
        int sent = net_tcp_send(processes[current_process].pid, buffer,
                                (unsigned int)argument2);
        return sent < 0 ? (zx_u64)-1 : (zx_u64)sent;
    }
    if (number == ZX_SYS_NET_CLOSE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT) return (zx_u64)-1;
        net_tcp_close_owner(processes[current_process].pid);
        return 0;
    }
    if (number == ZX_SYS_NET_ACCEPT_CONNECTION) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
            return (zx_u64)-1;
        net_poll();
        return (zx_u64)net_tcp_accept_connection(processes[current_process].pid);
    }
    if (number == ZX_SYS_NET_ACCEPT_CONNECTION_ON) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > 65535) return (zx_u64)-1;
        net_poll();
        return (zx_u64)net_tcp_accept_connection_on(
            (unsigned short)argument1, processes[current_process].pid);
    }
    if (number == ZX_SYS_NET_RECEIVE_CONNECTION) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > 0x7fffffffULL || argument2 == 0 ||
            argument3 == 0 || argument3 > ZX_SYS_NET_BUFFER_MAX ||
            !process_user_range_mapped(argument2, argument3)) return (zx_u64)-1;
        net_poll();
        unsigned char buffer[ZX_SYS_NET_BUFFER_MAX];
        int length = net_tcp_receive_handle(processes[current_process].pid,
                    (unsigned int)argument1, buffer, (unsigned int)argument3);
        if (length == -2) return (zx_u64)-2;
        if (length < 0) return (zx_u64)-1;
        for (int i = 0; i < length; ++i) ((unsigned char *)argument2)[i] = buffer[i];
        return (zx_u64)length;
    }
    if (number == ZX_SYS_NET_SEND_CONNECTION) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > 0x7fffffffULL || argument2 == 0 ||
            argument3 == 0 || argument3 > ZX_SYS_NET_BUFFER_MAX ||
            !process_user_range_mapped(argument2, argument3)) return (zx_u64)-1;
        unsigned char buffer[ZX_SYS_NET_BUFFER_MAX];
        for (zx_u64 i = 0; i < argument3; ++i)
            buffer[i] = ((const unsigned char *)argument2)[i];
        net_poll();
        int sent = net_tcp_send_handle(processes[current_process].pid,
                    (unsigned int)argument1, buffer, (unsigned int)argument3);
        return sent < 0 ? (zx_u64)-1 : (zx_u64)sent;
    }
    if (number == ZX_SYS_NET_CLOSE_CONNECTION) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > 0x7fffffffULL) return (zx_u64)-1;
        net_tcp_close_handle(processes[current_process].pid,
                             (unsigned int)argument1);
        return 0;
    }
    if (number == ZX_SYS_TICKS) return timer_ticks();
    if (number == ZX_SYS_GET_PID)
        return current_process >= 0 && current_process < ZX_PROCESS_LIMIT
            ? processes[current_process].pid : 0;
    if (number == ZX_SYS_YIELD) {
        net_poll();
        if (current_process >= 0 && current_process < ZX_PROCESS_LIMIT &&
            processes[current_process].state == ZX_PROCESS_RUNNING)
            processes[current_process].state = ZX_PROCESS_READY;
        return 0;
    }
    if (number == ZX_SYS_SLEEP) {
        if (argument1 > 360000 || current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
            return (zx_u64)-1;
        if (argument1 == 0) return 0;
        zx_process *process = &processes[current_process];
        process->wait_channel = -1;
        process->wait_channel_mask = 0;
        process->wait_pipe = -1;
        process->wait_pipe_write = 0;
        process->wake_tick = timer_ticks() + argument1;
        process->state = ZX_PROCESS_SLEEPING;
        return 0;
    }
    if (number == ZX_SYS_GET_ARGS || number == ZX_SYS_GET_ENV) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
            return (zx_u64)-1;
        zx_process *process = &processes[current_process];
        const char *source = number == ZX_SYS_GET_ARGS ?
            process->arguments : process->environment;
        unsigned int length = number == ZX_SYS_GET_ARGS ?
            process->arguments_length : process->environment_length;
        if (argument2 == 0) return length;
        if (argument1 == 0 || argument2 < length ||
            !process_user_range_writable(argument1, length))
            return (zx_u64)-1;
        for (unsigned int i = 0; i < length; ++i)
            ((char *)argument1)[i] = source[i];
        return length;
    }
    if (number == ZX_SYS_TAKE_CHAIN) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            !processes[current_process].shell)
            return (zx_u64)-1;
        if (argument1 == 0 || argument2 == 0) return (zx_u64)-1;
        zx_u64 capacity = argument2 > 64 ? 64 : argument2;
        if (!process_user_range_writable(argument1, capacity))
            return (zx_u64)-1;
        const char *pending = 0;
        int kind = ZX_CHAIN_NONE;
        if (pending_basic_path[0] != '\0') {
            pending = pending_basic_path;
            kind = ZX_CHAIN_BASIC;
        } else if (pending_spectrum_path[0] != '\0') {
            pending = pending_spectrum_path;
            kind = ZX_CHAIN_SPECTRUM;
        } else if (pending_playwav_path[0] != '\0') {
            pending = pending_playwav_path;
            kind = ZX_CHAIN_PLAYWAV;
        } else if (return_to_file_manager) {
            kind = ZX_CHAIN_FILE_MANAGER;
        }
        if (kind == ZX_CHAIN_NONE) {
            ((char *)argument1)[0] = '\0';
            return 0;
        }
        if (pending) {
            unsigned int length = 0;
            while (pending[length]) ++length;
            if ((zx_u64)length + 1 > capacity) return (zx_u64)-1;
            for (unsigned int i = 0; i <= length; ++i)
                ((char *)argument1)[i] = pending[i];
        } else {
            ((char *)argument1)[0] = '\0';
        }
        if (kind == ZX_CHAIN_BASIC) pending_basic_path[0] = '\0';
        else if (kind == ZX_CHAIN_SPECTRUM) pending_spectrum_path[0] = '\0';
        else if (kind == ZX_CHAIN_PLAYWAV) pending_playwav_path[0] = '\0';
        else if (kind == ZX_CHAIN_FILE_MANAGER) {
            return_to_file_manager = 0;
            file_manager_restore_pending = 1;
        }
        debug_write("ZX Fusion: USHELL chain target ");
        char label[2] = {(char)('0' + kind), '\0'};
        debug_write(label);
        debug_write("\r\n");
        return (zx_u64)kind;
    }
    if (number == ZX_SYS_SPAWN) {
        char path[64];
        char resolved_path[64];
        if (argument1 == 0) return (zx_u64)-1;
        unsigned int i = 0;
        for (; i + 1 < sizeof(path); ++i) {
            if (!process_user_range_mapped(argument1 + i, 1)) return (zx_u64)-1;
            path[i] = ((const char *)argument1)[i];
            if (path[i] == '\0') break;
        }
        if (i + 1 >= sizeof(path) || path[i] != '\0' ||
            !normalize_path(path, resolved_path)) return (zx_u64)-1;
        return (zx_u64)process_spawn(resolved_path, 0, 0, 0, 0);
    }
    if (number == ZX_SYS_SPAWN_ARGS) {
        char path[64], resolved_path[64];
        char arguments[ZX_PROCESS_ARGS_MAX], environment[ZX_PROCESS_ENV_MAX];
        unsigned int arguments_length = 0, environment_length = 0;
        if (!copy_user_path(argument1, path, sizeof(path)) ||
            !normalize_path(path, resolved_path) ||
            !copy_user_string_list(argument2, arguments, sizeof(arguments),
                                   &arguments_length) ||
            !copy_user_string_list(argument3, environment, sizeof(environment),
                                   &environment_length))
            return (zx_u64)-1;
        return (zx_u64)process_spawn(resolved_path, arguments, arguments_length,
                                     environment, environment_length);
    }
    if (number == ZX_SYS_WAIT) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 > 0xffffffffULL) return (zx_u64)-1;
        if (argument2 &&
            !process_user_range_writable(argument2, sizeof(zx_process_status)))
            return (zx_u64)-1;
        zx_process *parent = &processes[current_process];
        zx_u32 child_pid = 0;
        unsigned int kind = 0, value = 0;
        if (process_take_child_result(parent, (zx_u32)argument1,
                                      &kind, &value, &child_pid)) {
            if (argument2) {
                unsigned int *status = (unsigned int *)argument2;
                status[0] = kind;
                status[1] = value;
            }
            return child_pid;
        }
        return process_has_live_child(parent->pid, (zx_u32)argument1) ?
            0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_KILL) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > 0xffffffffULL) return (zx_u64)-1;
        zx_u32 target_pid = (zx_u32)argument1;
        unsigned int target = ZX_PROCESS_LIMIT;
        for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i) {
            if (processes[i].state == ZX_PROCESS_FREE ||
                processes[i].state == ZX_PROCESS_ZOMBIE) continue;
            if (processes[i].pid == target_pid) {
                target = i;
                break;
            }
        }
        if (target == ZX_PROCESS_LIMIT || target == (unsigned int)current_process ||
            processes[target].parent_pid != processes[current_process].pid)
            return (zx_u64)-1;
        terminal_owner_cleanup(processes[target].pid);
        net_tcp_close_owner(processes[target].pid);
        process_publish_exit(target, ZX_PROCESS_STATUS_KILLED, 0);
        processes[target].state = ZX_PROCESS_ZOMBIE;
        return 0;
    }
    if (number == ZX_SYS_SET_PRIORITY) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 > 0xffffffffULL || argument2 > ZX_PRIORITY_MAX)
            return (zx_u64)-1;
        zx_process *caller = &processes[current_process];
        zx_u32 pid = (zx_u32)argument1;
        unsigned int target = ZX_PROCESS_LIMIT;
        if (pid == 0 || pid == caller->pid) {
            target = (unsigned int)current_process;
        } else {
            for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i) {
                if (processes[i].state == ZX_PROCESS_FREE ||
                    processes[i].state == ZX_PROCESS_ZOMBIE) continue;
                if (processes[i].pid == pid &&
                    processes[i].parent_pid == caller->pid) {
                    target = i;
                    break;
                }
            }
        }
        if (target == ZX_PROCESS_LIMIT) return (zx_u64)-1;
        processes[target].priority = (unsigned int)argument2;
        return 0;
    }
    if (number == ZX_SYS_GET_PRIORITY) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 > 0xffffffffULL)
            return (zx_u64)-1;
        zx_process *caller = &processes[current_process];
        zx_u32 pid = (zx_u32)argument1;
        if (pid == 0 || pid == caller->pid) return caller->priority;
        for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i) {
            if (processes[i].state == ZX_PROCESS_FREE ||
                processes[i].state == ZX_PROCESS_ZOMBIE) continue;
            if (processes[i].pid == pid &&
                processes[i].parent_pid == caller->pid)
                return processes[i].priority;
        }
        return (zx_u64)-1;
    }
    if (number == ZX_SYS_ALLOC) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
            return 0;
        return (zx_u64)process_heap_alloc(&processes[current_process],
                                          argument1);
    }
    if (number == ZX_SYS_FREE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
            return (zx_u64)-1;
        return process_heap_free(&processes[current_process],
                                 argument1, argument2) ? 0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_CHANNEL_CREATE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
            return (zx_u64)-1;
        return (zx_u64)channel_create(&processes[current_process]);
    }
    if (number == ZX_SYS_CHANNEL_SEND) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_CHANNEL_HANDLE_LIMIT ||
            argument2 == 0 || argument3 == 0 ||
            argument3 > ZX_CHANNEL_MESSAGE_MAX)
            return (zx_u64)-1;
        return channel_send(&processes[current_process], (int)argument1,
                            argument2, (unsigned int)argument3) ?
            0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_CHANNEL_RECEIVE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_CHANNEL_HANDLE_LIMIT ||
            argument2 == 0 || argument3 == 0 || argument3 > 0x7fffffffULL)
            return (zx_u64)-1;
        return (zx_u64)channel_receive(&processes[current_process],
                                       (int)argument1, argument2,
                                       (unsigned int)argument3);
    }
    if (number == ZX_SYS_CHANNEL_SEND_HANDLE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_CHANNEL_HANDLE_LIMIT ||
            argument2 == 0 || argument3 == 0 ||
            argument3 > ZX_CHANNEL_MESSAGE_MAX || argument4 == 0)
            return (zx_u64)-1;
        return channel_send_handle(&processes[current_process],
                                   (int)argument1, argument2,
                                   (unsigned int)argument3, argument4) ?
            0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_CHANNEL_RECEIVE_HANDLE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_CHANNEL_HANDLE_LIMIT ||
            argument2 == 0 || argument3 == 0 ||
            argument3 > 0x7fffffffULL || argument4 == 0)
            return (zx_u64)-1;
        return (zx_u64)channel_receive_handle(&processes[current_process],
                                               (int)argument1, argument2,
                                               (unsigned int)argument3,
                                               argument4);
    }
    if (number == ZX_SYS_CHANNEL_CLOSE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_CHANNEL_HANDLE_LIMIT)
            return (zx_u64)-1;
        return channel_close(&processes[current_process], (int)argument1) ?
            0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_CHANNEL_WAIT) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_CHANNEL_HANDLE_LIMIT ||
            (argument2 > 360000ULL &&
             argument2 != ZX_CHANNEL_WAIT_FOREVER))
            return (zx_u64)-1;
        zx_process *process = &processes[current_process];
        int slot = channel_handle_slot(process, (int)argument1);
        if (slot < 0) return (zx_u64)-1;
        if ((process->channel_rights[argument1 - 1] & ZX_RIGHT_WAIT) == 0)
            return (zx_u64)-1;
        if (channels[slot].count > 0) return 1;
        if (argument2 == 0) return 0;
        process->wait_channel = slot;
        process->wait_channel_mask = 0;
        process->wait_pipe = -1;
        process->wait_pipe_write = 0;
        process->wake_tick = argument2 == ZX_CHANNEL_WAIT_FOREVER ?
            ~0ULL : timer_ticks() + argument2;
        process->state = ZX_PROCESS_SLEEPING;
        syscall_schedule_pending = 1;
        return 0;
    }
    if (number == ZX_SYS_CHANNEL_SELECT) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 > 0xffULL)
            return (zx_u64)-1;
        return channel_ready_mask(&processes[current_process],
                                  (unsigned int)argument1);
    }
    if (number == ZX_SYS_CHANNEL_WAIT_ANY) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > 0xffULL ||
            (argument2 > 360000ULL &&
             argument2 != ZX_CHANNEL_WAIT_FOREVER))
            return (zx_u64)-1;
        zx_process *process = &processes[current_process];
        unsigned int mask = (unsigned int)argument1;
        if (!channel_mask_valid(process, mask)) return (zx_u64)-1;
        unsigned int ready = channel_ready_mask(process, mask);
        if (ready != 0) return ready;
        if (argument2 == 0) return 0;
        process->wait_channel = -1;
        process->wait_channel_mask = mask;
        process->wait_pipe = -1;
        process->wait_pipe_write = 0;
        process->wake_tick = argument2 == ZX_CHANNEL_WAIT_FOREVER ?
            ~0ULL : timer_ticks() + argument2;
        process->state = ZX_PROCESS_SLEEPING;
        syscall_schedule_pending = 1;
        return 0;
    }
    if (number == ZX_SYS_PIPE_CREATE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 ||
            !process_user_range_writable(argument1, 2 * sizeof(int)))
            return (zx_u64)-1;
        int read_handle = 0;
        int write_handle = 0;
        if (!pipe_create(&processes[current_process], &read_handle,
                         &write_handle))
            return (zx_u64)-1;
        int *handles = (int *)argument1;
        handles[0] = read_handle;
        handles[1] = write_handle;
        return 0;
    }
    if (number == ZX_SYS_PIPE_READ) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_PIPE_HANDLE_LIMIT ||
            argument2 == 0 || argument3 == 0 ||
            argument3 > 0x7fffffffULL)
            return (zx_u64)-1;
        return (zx_u64)pipe_read(&processes[current_process],
                                 (int)argument1, argument2,
                                 (unsigned int)argument3);
    }
    if (number == ZX_SYS_PIPE_WRITE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_PIPE_HANDLE_LIMIT ||
            argument2 == 0 || argument3 == 0 ||
            argument3 > 0x7fffffffULL)
            return (zx_u64)-1;
        return (zx_u64)pipe_write(&processes[current_process],
                                  (int)argument1, argument2,
                                  (unsigned int)argument3);
    }
    if (number == ZX_SYS_PIPE_CLOSE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_PIPE_HANDLE_LIMIT)
            return (zx_u64)-1;
        return pipe_close(&processes[current_process], (int)argument1) ?
            0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_PIPE_WAIT) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_PIPE_HANDLE_LIMIT ||
            (argument2 > 360000ULL &&
             argument2 != ZX_PIPE_WAIT_FOREVER))
            return (zx_u64)-1;
        zx_process *process = &processes[current_process];
        unsigned int slot = 0;
        int write_end = 0;
        if (!pipe_handle_decode(process, (int)argument1, &slot, &write_end))
            return (zx_u64)-1;
        if ((process->pipe_rights[argument1 - 1] & ZX_RIGHT_WAIT) == 0)
            return (zx_u64)-1;
        zx_pipe *pipe = &pipes[slot];
        if (write_end) {
            if (pipe->read_refs == 0) return (zx_u64)-1;
            if (pipe->count < ZX_PIPE_BUFFER_MAX) return 1;
        } else {
            if (pipe->count > 0 || pipe->write_refs == 0) return 1;
        }
        if (argument2 == 0) return 0;
        process->wait_channel = -1;
        process->wait_channel_mask = 0;
        process->wait_pipe = (int)slot;
        process->wait_pipe_write = (unsigned char)(write_end != 0);
        process->wake_tick = argument2 == ZX_PIPE_WAIT_FOREVER ?
            ~0ULL : timer_ticks() + argument2;
        process->state = ZX_PROCESS_SLEEPING;
        syscall_schedule_pending = 1;
        return 0;
    }
    if (number == ZX_SYS_SHM_CREATE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_SHM_MAX_SIZE)
            return (zx_u64)-1;
        int handle = shm_create(&processes[current_process], argument1);
        return handle > 0 ? (zx_u64)handle : (zx_u64)-1;
    }
    if (number == ZX_SYS_SHM_MAP) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_SHM_HANDLE_LIMIT)
            return 0;
        return (zx_u64)shm_map(&processes[current_process], (int)argument1);
    }
    if (number == ZX_SYS_SHM_UNMAP) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_SHM_HANDLE_LIMIT)
            return (zx_u64)-1;
        return shm_unmap(&processes[current_process], (int)argument1) ?
            0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_SHM_CLOSE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > ZX_SHM_HANDLE_LIMIT)
            return (zx_u64)-1;
        return shm_close(&processes[current_process], (int)argument1) ?
            0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_GET_CAPABILITIES) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
            return (zx_u64)-1;
        return processes[current_process].capabilities;
    }
    if (number == ZX_SYS_DROP_CAPABILITY) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            (argument1 & ~(zx_u64)ZX_CAP_ALL) != 0)
            return (zx_u64)-1;
        zx_process *process = &processes[current_process];
        process->capabilities &= ~(unsigned int)argument1;
        process->child_capabilities &= process->capabilities;
        audit_event(ZX_AUDIT_CAPABILITY_DROP, process->pid, argument1);
        return 0;
    }
    if (number == ZX_SYS_SET_CHILD_CAPABILITIES) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            (argument1 & ~(zx_u64)ZX_CAP_ALL) != 0)
            return (zx_u64)-1;
        zx_process *process = &processes[current_process];
        unsigned int mask = (unsigned int)argument1;
        if ((mask & ~process->capabilities) != 0) return (zx_u64)-1;
        process->child_capabilities = mask;
        audit_event(ZX_AUDIT_CHILD_CAPABILITIES, process->pid,
                    (zx_u64)mask);
        return 0;
    }
    if (number == ZX_SYS_HANDLE_RESTRICT) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument2 == 0 || argument2 > ZX_SHM_HANDLE_LIMIT ||
            (argument3 & ~(zx_u64)0xff) != 0)
            return (zx_u64)-1;
        zx_process *process = &processes[current_process];
        int handle = (int)argument2;
        unsigned char *rights = 0;
        unsigned int allowed = 0;
        if (argument1 == ZX_HANDLE_CHANNEL) {
            if (channel_handle_slot(process, handle) < 0)
                return (zx_u64)-1;
            rights = &process->channel_rights[handle - 1];
            allowed = ZX_RIGHT_CHANNEL;
        } else if (argument1 == ZX_HANDLE_PIPE) {
            unsigned int slot = 0;
            int write_end = 0;
            if (!pipe_handle_decode(process, handle, &slot, &write_end))
                return (zx_u64)-1;
            rights = &process->pipe_rights[handle - 1];
            allowed = ZX_RIGHT_READ | ZX_RIGHT_WRITE | ZX_RIGHT_WAIT;
        } else if (argument1 == ZX_HANDLE_SHM) {
            if (shm_handle_slot(process, handle) < 0)
                return (zx_u64)-1;
            rights = &process->shm_rights[handle - 1];
            allowed = ZX_RIGHT_SHM;
        } else {
            return (zx_u64)-1;
        }
        if ((argument3 & ~(zx_u64)allowed) != 0 ||
            (argument3 & ~(zx_u64)(*rights)) != 0)
            return (zx_u64)-1;
        *rights = (unsigned char)argument3;
        audit_event(ZX_AUDIT_HANDLE_RESTRICT, process->pid,
                    ((zx_u64)argument1 << 32) |
                    ((zx_u64)handle << 16) |
                    (zx_u64)argument3);
        return 0;
    }
    if (number == ZX_SYS_AUDIT_READ) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument2 == 0 ||
            argument2 > ZX_AUDIT_CAPACITY ||
            !process_user_range_writable(
                argument1, argument2 * (zx_u64)sizeof(zx_audit_entry)))
            return (zx_u64)-1;
        unsigned int capacity = (unsigned int)argument2;
        unsigned int count = audit_count < capacity ? audit_count : capacity;
        zx_audit_entry *output = (zx_audit_entry *)argument1;
        for (unsigned int i = 0; i < count; ++i)
            output[i] = audit_ring[(audit_head + i) % ZX_AUDIT_CAPACITY];
        audit_head = (audit_head + count) % ZX_AUDIT_CAPACITY;
        audit_count -= count;
        return count;
    }
    if (number == ZX_SYS_PTY_CREATE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
            return (zx_u64)-1;
        for (unsigned int i = 0; i < ZX_PTY_LIMIT; ++i) {
            zx_pty *terminal = &process_terminals[i];
            if (terminal->active) continue;
            for (unsigned int j = 0; j < sizeof(*terminal); ++j)
                ((unsigned char *)terminal)[j] = 0;
            zx_tty_init(&terminal->tty);
            terminal->active = 1;
            terminal->owner_pid = processes[current_process].pid;
            terminal->handle = next_terminal_handle++;
            if (!terminal->handle) terminal->handle = next_terminal_handle++;
            return terminal->handle;
        }
        return (zx_u64)-1;
    }
    if (number == ZX_SYS_SPAWN_PTY) {
        if (argument1 == 0 || argument2 == 0 || argument2 > 0x7fffffffULL ||
            current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
            return (zx_u64)-1;
        char path[64], resolved_path[64];
        unsigned int i = 0;
        for (; i + 1 < sizeof(path); ++i) {
            if (!process_user_range_mapped(argument1 + i, 1)) return (zx_u64)-1;
            path[i] = ((const char *)argument1)[i];
            if (!path[i]) break;
        }
        if (i + 1 >= sizeof(path) || path[i] ||
            !normalize_path(path, resolved_path)) return (zx_u64)-1;
        return (zx_u64)process_spawn_terminal(resolved_path,
                                              (unsigned int)argument2,
                                              0, 0, 0, 0);
    }
    if (number == ZX_SYS_SPAWN_PTY_ARGS) {
        if (argument1 == 0 || argument2 == 0 || argument2 > 0x7fffffffULL ||
            current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
            return (zx_u64)-1;
        char path[64], resolved_path[64];
        char arguments[ZX_PROCESS_ARGS_MAX], environment[ZX_PROCESS_ENV_MAX];
        unsigned int arguments_length = 0, environment_length = 0;
        if (!copy_user_path(argument1, path, sizeof(path)) ||
            !normalize_path(path, resolved_path) ||
            !copy_user_string_list(argument3, arguments, sizeof(arguments),
                                   &arguments_length) ||
            !copy_user_string_list(argument4, environment, sizeof(environment),
                                   &environment_length))
            return (zx_u64)-1;
        return (zx_u64)process_spawn_terminal(resolved_path,
                                              (unsigned int)argument2,
                                              arguments, arguments_length,
                                              environment, environment_length);
    }
    if (number == ZX_SYS_PTY_WRITE || number == ZX_SYS_PTY_READ) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > 0x7fffffffULL || argument2 == 0 ||
            argument3 == 0 || argument3 > ZX_SYS_PTY_BUFFER_MAX) return (zx_u64)-1;
        zx_u32 owner_pid = processes[current_process].pid;
        zx_pty *terminal = terminal_owned((unsigned int)argument1, owner_pid);
        if (number == ZX_SYS_PTY_WRITE) {
            if (!terminal || terminal->tty.input_closed ||
                !process_user_range_mapped(argument2, argument3))
                return (zx_u64)-1;
            unsigned int written = 0;
            const unsigned char *input = (const unsigned char *)argument2;
            while (written < argument3 && terminal_input_put(terminal, input[written]))
                ++written;
            return written;
        }
        if (!terminal || !process_user_range_writable(argument2, argument3))
            return (zx_u64)-1;
        unsigned int read = 0;
        unsigned char *output = (unsigned char *)argument2;
        while (read < argument3) {
            int byte = zx_tty_output_get(&terminal->tty);
            if (byte < 0) byte = terminal_graphics_get(terminal);
            if (byte < 0) break;
            output[read++] = (unsigned char)byte;
        }
        if (read) return read;
        return terminal_child_alive(terminal) ? 0 : (zx_u64)-2;
    }
    if (number == ZX_SYS_PTY_CLOSE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > 0x7fffffffULL)
            return (zx_u64)-1;
        zx_pty *terminal = terminal_owned((unsigned int)argument1,
                                          processes[current_process].pid);
        if (!terminal) return (zx_u64)-1;
        terminal->tty.input_closed = 1;
        if (terminal_child_alive(terminal)) {
            process_publish_exit(terminal->child_slot,
                                 ZX_PROCESS_STATUS_KILLED, 0);
            processes[terminal->child_slot].state = ZX_PROCESS_ZOMBIE;
        }
        terminal->active = 0;
        return 0;
    }
    if (number == ZX_SYS_PTY_KEY) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 == 0 || argument1 > 0x7fffffffULL ||
            argument2 > 0x7fff) return (zx_u64)-1;
        zx_pty *terminal = terminal_owned((unsigned int)argument1,
                                          processes[current_process].pid);
        return terminal_input_put(terminal, (unsigned short)argument2) ?
            0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_WRITE) {
        if (argument2 == 0 || argument2 > ZX_SYS_WRITE_MAX ||
            !process_user_range_mapped(argument1, argument2))
            return (zx_u64)-1;
        char message[96];
        const char *user = (const char *)argument1;
        for (zx_u64 i = 0; i < argument2; ++i) message[i] = user[i];
        message[argument2] = '\0';
        if (current_process >= 0 && current_process < ZX_PROCESS_LIMIT &&
            processes[current_process].terminal_handle) {
            zx_pty *terminal = terminal_find(processes[current_process].terminal_handle);
            return terminal_write_output(terminal, (const unsigned char *)message,
                                         (unsigned int)argument2) ? 0 : (zx_u64)-1;
        }
        /* Keep SSH transport diagnostics in QEMU's debug log. This is limited
           to fixed SSHD status strings; remote shell output is never mirrored. */
        unsigned int sshd_name_match = current_process_is_sshd();
        if (sshd_name_match && argument2 >= 4 &&
            message[0] == 'S' && message[1] == 'S' &&
            message[2] == 'H' && message[3] == ' ') {
            debug_write("ZX Fusion SSHD: ");
            debug_write(message);
            debug_write("\r\n");
        }
        if (sshd_name_match) {
            sshd_log_append(message, (unsigned int)argument2);
            return 0;
        }
        if (current_process_is_fputest() && argument2 >= 11 &&
            message[0] == 'F' && message[1] == 'P' && message[2] == 'U' &&
            message[3] == ' ' && message[4] == 'C' && message[5] == 'O' &&
            message[6] == 'N' && message[7] == 'T' && message[8] == 'E' &&
            message[9] == 'X' && message[10] == 'T') {
            debug_write("ZX Fusion FPUTEST: ");
            debug_write(message);
            debug_write("\r\n");
        }
        if (zx_gfx_active) {
            for (zx_u64 i = 0; i < argument2; ++i) zx_graphics_character(message[i]);
            zx_graphics_character('\n');
        } else console_text(message);
        return 0;
    }
    if (number == ZX_SYS_EXIT) {
        debug_write("ZX Fusion: user application exited\r\n");
        zx_text_bright = zx_text_inverse = 0;
        if (current_process >= 0 && current_process < ZX_PROCESS_LIMIT) {
            processes[current_process].exit_kind = ZX_PROCESS_STATUS_EXITED;
            processes[current_process].exit_status = (unsigned int)argument1;
            processes[current_process].state = ZX_PROCESS_ZOMBIE;
        }
        return 1;
    }
    if (number == ZX_SYS_GET_KEY) {
        if (current_process >= 0 && current_process < ZX_PROCESS_LIMIT &&
            processes[current_process].terminal_handle) {
            zx_pty *terminal = terminal_find(processes[current_process].terminal_handle);
            if (!terminal) return 4;
            int byte = terminal_input_get(terminal);
            if (byte == 3) {
                keyboard_break_pending = 1;
                return 0;
            }
            if (byte >= 0) return (zx_u64)byte;
            return terminal->tty.input_closed ? 4 : 0;
        }
        zx_graphics_cursor_blink();
        zx_graphics_flash_update();
        console_flash_update();
        app_update_input_cursor();
        unsigned char scan;
        while (keyboard_pop_scancode(&scan)) {
            int key = keyboard_translate_scancode(scan);
            if (key == ZX_KEY_BREAK) {
                keyboard_break_pending = 1;
                continue;
            }
            if (key != '\0') return (zx_u64)key;
        }
        return 0;
    }
    if (number == ZX_SYS_INKEY) {
        if (current_process >= 0 && current_process < ZX_PROCESS_LIMIT &&
            processes[current_process].terminal_handle) {
            zx_pty *terminal = terminal_find(processes[current_process].terminal_handle);
            if (!terminal) return 0;
            int byte = terminal_input_get(terminal);
            if (byte == 3) {
                keyboard_break_pending = 1;
                return 0;
            }
            return byte < 0 ? 0 : (zx_u64)byte;
        }
        zx_graphics_cursor_blink();
        zx_graphics_flash_update();
        console_flash_update();
        app_update_input_cursor();
        unsigned char scan;
        while (keyboard_pop_scancode(&scan))
            if (keyboard_translate_scancode(scan) == ZX_KEY_BREAK)
                keyboard_break_pending = 1;
        return (zx_u64)keyboard_current_character();
    }
    if (number == ZX_SYS_CHECK_BREAK) {
        if (current_process >= 0 && current_process < ZX_PROCESS_LIMIT &&
            processes[current_process].terminal_handle) {
            zx_pty *terminal = terminal_find(processes[current_process].terminal_handle);
            if (!terminal) return 0;
            unsigned short retained[ZX_SYS_PTY_BUFFER_MAX];
            unsigned int retained_count = 0;
            int pressed = keyboard_break_pending;
            while (terminal->tty.input_count) {
                int byte = terminal_input_get(terminal);
                if (byte == 3) pressed = 1;
                else retained[retained_count++] = (unsigned short)byte;
            }
            terminal->tty.input_head = 0;
            for (unsigned int i = 0; i < retained_count; ++i)
                (void)terminal_input_put(terminal, retained[i]);
            keyboard_break_pending = 0;
            return (zx_u64)pressed;
        }
        unsigned char scan;
        int pressed = keyboard_break_pending;
        while (keyboard_pop_scancode(&scan))
            if (keyboard_translate_scancode(scan) == ZX_KEY_BREAK) pressed = 1;
        keyboard_break_pending = 0;
        return (zx_u64)pressed;
    }
    if (number == ZX_SYS_BEEP || number == ZX_SYS_BEEP_US) {
        zx_u64 maximum = number == ZX_SYS_BEEP ? 60000u : 600000000u;
        if (speaker_tone_owner || argument1 > 20000 ||
            argument2 == 0 || argument2 > maximum)
            return (zx_u64)-1;
        int success = number == ZX_SYS_BEEP ?
            pc_speaker_beep((unsigned int)argument1, (unsigned int)argument2) :
            pc_speaker_beep_us((unsigned int)argument1, (unsigned int)argument2);
        return success ? 0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_TONE) {
        if (current_process < 0 || current_process >= ZX_PROCESS_LIMIT ||
            argument1 > 20000 || (argument1 != 0 && argument1 < 20))
            return (zx_u64)-1;
        zx_u32 pid = processes[current_process].pid;
        if (speaker_tone_owner && speaker_tone_owner != pid)
            return (zx_u64)-1;
        if (!pc_speaker_tone((unsigned int)argument1)) return (zx_u64)-1;
        speaker_tone_owner = argument1 ? pid : 0;
        return 0;
    }
    if (number == ZX_SYS_PCM_WRITE) {
        if (argument1 == 0 || argument2 == 0 ||
            argument2 > ZX_SYS_PCM_MAX_SAMPLES ||
            !process_user_range_mapped(argument1, argument2 * 2u))
            return (zx_u64)-1;
        return (zx_u64)ac97_pcm_write((const void *)argument1,
                                      (unsigned int)argument2);
    }
    if (number == ZX_SYS_PCM_PENDING) return (zx_u64)ac97_pcm_pending();
    if (number == ZX_SYS_PCM_STOP) {
        ac97_pcm_stop();
        return 0;
    }
    if (number == ZX_SYS_PUT_CHAR) {
        int ch = (int)argument1;
        if (current_process >= 0 && current_process < ZX_PROCESS_LIMIT &&
            processes[current_process].terminal_handle) {
            zx_pty *terminal = terminal_find(processes[current_process].terminal_handle);
            return terminal_put_char(terminal, ch) ? 0 : (zx_u64)-1;
        }
        if (!console_ready) return (zx_u64)-1;
        if (ch == ZX_INPUT_START) {
            app_input_editing = 1;
            app_input_length = app_input_cursor = 0;
            app_input_buffer[0] = '\0';
            app_input_blink_phase = ~0ULL;
            if (zx_gfx_active) {
                zx_input_gfx_x = zx_text_x;
                zx_input_gfx_y = zx_text_y;
            } else {
                if (!app_line_active) {
                    if (console_y + 18 > prompt_y - 8) console_scroll();
                    app_line_x = 32;
                    app_line_y = console_y;
                    app_line_length = 0;
                    app_line_active = 1;
                }
                app_input_start_x = app_line_x + app_line_length * 12;
            }
            app_refresh_input();
            return 0;
        }
        if (app_input_editing) {
            unsigned int capacity = app_input_capacity();
            if (ch == '\n') {
                app_refresh_input();
                app_input_editing = 0;
                if (zx_gfx_active) {
                    zx_graphics_cursor(-1, -1, 15);
                    zx_graphics_character('\n');
                } else {
                    zx_u32 right = console_width > 16 ? console_width - 16 : console_width;
                    if (app_input_start_x < right) {
                        fill_rect(console_pixels, console_stride, app_input_start_x, app_line_y,
                                  right - app_input_start_x, 16, 0x00080d18);
                        draw_text(console_pixels, console_stride, app_input_start_x, app_line_y,
                                  app_input_buffer, 2, 0x00c5d3df);
                    }
                    app_line_length += app_input_length;
                    console_y = app_line_y + 18;
                    app_line_active = 0;
                    app_line_length = 0;
                    if (console_y + 18 > prompt_y - 8) console_scroll();
                }
                return 0;
            }
            if (ch == '\b') {
                if (app_input_cursor != 0) {
                    for (unsigned int i = app_input_cursor - 1; i < app_input_length; ++i)
                        app_input_buffer[i] = app_input_buffer[i + 1];
                    --app_input_cursor;
                    --app_input_length;
                    app_refresh_input();
                }
                return 0;
            }
            if (ch == ZX_KEY_DELETE) {
                if (app_input_cursor < app_input_length) {
                    for (unsigned int i = app_input_cursor; i < app_input_length; ++i)
                        app_input_buffer[i] = app_input_buffer[i + 1];
                    --app_input_length;
                    app_input_buffer[app_input_length] = '\0';
                    app_refresh_input();
                }
                return 0;
            }
            if (ch == ZX_KEY_LEFT) {
                if (app_input_cursor != 0) --app_input_cursor;
                app_refresh_input();
                return 0;
            }
            if (ch == ZX_KEY_RIGHT) {
                if (app_input_cursor < app_input_length) ++app_input_cursor;
                app_refresh_input();
                return 0;
            }
            if (ch == ZX_KEY_HOME) {
                app_input_cursor = 0;
                app_refresh_input();
                return 0;
            }
            if (ch == ZX_KEY_END) {
                app_input_cursor = app_input_length;
                app_refresh_input();
                return 0;
            }
            if (ch < 32 || ch > 126 || app_input_length >= capacity ||
                app_input_length >= sizeof(app_input_buffer) - 1) return (zx_u64)-1;
            for (unsigned int i = app_input_length; i > app_input_cursor; --i)
                app_input_buffer[i] = app_input_buffer[i - 1];
            app_input_buffer[app_input_cursor++] = (char)ch;
            ++app_input_length;
            app_input_buffer[app_input_length] = '\0';
            app_refresh_input();
            return 0;
        }
        if (zx_gfx_active) {
            if (ch == '\b') {
                if (zx_text_x != 0) --zx_text_x;
                zx_graphics_character(' ');
                if (zx_text_x != 0) --zx_text_x;
                return 0;
            }
            if (ch == '\n' || (ch >= 32 && ch <= 126)) {
                zx_graphics_character((char)ch);
                return 0;
            }
            return (zx_u64)-1;
        }
        if (ch == '\n') {
            if (app_line_active) {
                console_y = app_line_y + 18;
                app_line_active = 0;
                app_line_length = 0;
                if (console_y + 18 > prompt_y - 8) console_scroll();
            }
            return 0;
        }
        if (ch == '\b') {
            if (app_line_active && app_line_length != 0) {
                --app_line_length;
                zx_u32 x = 32 + app_line_length * 12;
                fill_rect(console_pixels, console_stride, x, app_line_y, 12, 16, 0x00080d18);
            }
            return 0;
        }
        if (ch < 32 || ch > 126) return (zx_u64)-1;
        if (!app_line_active) {
            if (console_y + 18 > prompt_y - 8) console_scroll();
            app_line_x = 32;
            app_line_y = console_y;
            app_line_length = 0;
            app_line_active = 1;
        }
        zx_u32 max_chars = console_width > 48 ? (console_width - 48) / 12 : 0;
        if (app_line_length >= max_chars) return (zx_u64)-1;
        char text[2] = {(char)ch, '\0'};
        draw_text(console_pixels, console_stride, app_line_x + app_line_length * 12,
                  app_line_y, text, 2, 0x00c5d3df);
        ++app_line_length;
        return 0;
    }
    if (number == ZX_SYS_GFX_MODE) {
        if (!console_ready || console_width < 256 || console_height < 192 || argument1 > 1)
            return (zx_u64)-1;
        zx_border_raster_active = 0;
        zx_border_detail_active = 0;
        zx_border_full_active = 0;
        zx_gfx_scale_override = 0;
        zx_gfx_active = argument1 != 0;
        zx_gfx_flash_phase = ~0ULL;
        if (zx_gfx_active) {
            app_console_fullscreen = 0;
            zx_cursor_visible = 0;
            fill_rect(console_pixels, console_stride, 0, 0, console_width,
                      console_height, zx_palette[zx_border]);
            zx_graphics_clear();
        } else console_clear_screen();
        return 0;
    }
    if (number == ZX_SYS_GFX_SET_UDG) {
        if (argument1 >= 21 || argument2 == 0 ||
            !process_user_range_mapped(argument2, 8)) return (zx_u64)-1;
        const unsigned char *rows = (const unsigned char *)argument2;
        for (unsigned int row = 0; row < 8; ++row)
            zx_udg[(unsigned int)argument1 * 8 + row] = rows[row];
        return 0;
    }
    if (number == ZX_SYS_GFX_STYLE) {
        if (argument1 > 1 || argument2 > 1) return (zx_u64)-1;
        zx_text_bright = (unsigned int)argument1;
        zx_text_inverse = (unsigned int)argument2;
        return 0;
    }
    if (number == ZX_SYS_GFX_TEXT_AT) {
        unsigned int length = (unsigned int)(argument4 & 0xffu);
        unsigned int flags = (unsigned int)((argument4 >> 8) & 0xffu);
        if (length == 0 || length > 100 || argument3 == 0 ||
            !process_user_range_mapped(argument3, length)) return (zx_u64)-1;
        char text[101];
        const char *user_text = (const char *)argument3;
        for (unsigned int i = 0; i < length; ++i) {
            unsigned char ch = (unsigned char)user_text[i];
            if (ch < 32 || (ch > 126 && (ch < 0x80 || ch > 0xa4)))
                return (zx_u64)-1;
            text[i] = (char)ch;
        }
        return zx_graphics_text_at((unsigned int)argument1,
                                   (unsigned int)argument2, text, length,
                                   flags) ? 0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_GFX_CLEAR) {
        if (!zx_gfx_active) return (zx_u64)-1;
        zx_graphics_clear();
        return 0;
    }
    if (number == ZX_SYS_GFX_PLOT) {
        if (!zx_gfx_active || (long long)argument1 < 0 || (long long)argument2 < 0 ||
            argument1 >= 256 || argument2 >= 192) return (zx_u64)-1;
        return zx_set_pixel((unsigned int)argument1, (unsigned int)argument2, 1) ? 0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_GFX_POINT) {
        if (!zx_gfx_active || (long long)argument1 < 0 || (long long)argument2 < 0 ||
            argument1 >= 256 || argument2 >= 192) return (zx_u64)-1;
        unsigned int offset = zx_bitmap_offset((unsigned int)argument1,
                                               (unsigned int)argument2);
        return (zx_bitmap[offset] & (0x80u >> (argument1 & 7u))) ? 1 : 0;
    }
    if (number == ZX_SYS_GFX_READ_BYTE) {
        if (argument1 >= 16384 && argument1 < 16384 + sizeof(zx_bitmap))
            return zx_bitmap[argument1 - 16384];
        if (argument1 >= 22528 && argument1 < 22528 + sizeof(zx_attributes))
            return zx_attributes[argument1 - 22528];
        if (argument1 >= 65368 && argument1 < 65368 + sizeof(zx_udg))
            return zx_udg[argument1 - 65368];
        return (zx_u64)-1;
    }
    if (number == ZX_SYS_GFX_WRITE_BYTE) {
        if (argument1 < 16384 || argument1 >= 16384 + sizeof(zx_bitmap) ||
            argument2 > 255) return (zx_u64)-1;
        unsigned int offset = (unsigned int)(argument1 - 16384);
        zx_bitmap[offset] = (unsigned char)argument2;
        unsigned int y = ((offset >> 8) & 7u) | ((offset >> 2) & 0x38u) |
                         ((offset >> 5) & 0xc0u);
        if (zx_gfx_active) zx_render_cell((offset & 31u), y >> 3);
        return 0;
    }
    if (number == ZX_SYS_GFX_LOAD_SCREEN) {
        if (!zx_gfx_active || argument1 == 0 ||
            !process_user_range_mapped(argument1, 6912)) return (zx_u64)-1;
        const unsigned char *screen = (const unsigned char *)argument1;
        unsigned char changed[32 * 24];
        for (unsigned int cell = 0; cell < 32 * 24; ++cell) changed[cell] = 0;
        for (unsigned int offset = 0; offset < sizeof(zx_bitmap); ++offset) {
            unsigned char value = screen[offset];
            if (zx_bitmap[offset] == value) continue;
            zx_bitmap[offset] = value;
            unsigned int y = ((offset >> 8) & 7u) | ((offset >> 2) & 0x38u) |
                             ((offset >> 5) & 0xc0u);
            changed[(y >> 3) * 32 + (offset & 31u)] = 1;
        }
        for (unsigned int cell = 0; cell < 32 * 24; ++cell) {
            unsigned char value = screen[6144 + cell];
            if (zx_attributes[cell] == value) continue;
            zx_attributes[cell] = value;
            console_cell_native_colors[cell] = 0;
            changed[cell] = 1;
        }
        zx_u64 phase = timer_ticks() / 50;
        if (phase != zx_gfx_flash_phase) {
            zx_gfx_flash_phase = phase;
            for (unsigned int cell = 0; cell < 32 * 24; ++cell)
                if (zx_attributes[cell] & 0x80u) changed[cell] = 1;
        }
        for (unsigned int cell = 0; cell < 32 * 24; ++cell)
            if (changed[cell]) zx_render_cell(cell % 32, cell / 32);
        return 0;
    }
    if (number == ZX_SYS_SPECTRUM_IN) {
        if (argument1 > 65535) return (zx_u64)-1;
        return spectrum_keyboard_in((unsigned int)argument1);
    }
    if (number == ZX_SYS_GAME_CONTROLS)
        return host_game_controls();
    if (number == ZX_SYS_KEYBOARD_STATE || number == ZX_SYS_KEYBOARD_POLL) {
        if (argument1 == 0 || !process_user_range_mapped(
                argument1, ZX_KEYBOARD_STATE_BYTES)) return (zx_u64)-1;
        unsigned char pressed[ZX_KEYBOARD_STATE_BYTES] = {0};
        int poll = number == ZX_SYS_KEYBOARD_POLL;
        unsigned char scan;
        while (keyboard_pop_scancode(&scan)) {
            if (keyboard_translate_event(scan, poll ? pressed : 0) == ZX_KEY_BREAK)
                keyboard_break_pending = 1;
        }
        unsigned char *state = (unsigned char *)argument1;
        for (unsigned int i = 0; i < ZX_KEYBOARD_STATE_BYTES; ++i)
            state[i] = pressed[i];
        for (unsigned int i = 0; i < 256; ++i)
            if (keyboard_held[i]) state[i >> 3] |= (unsigned char)(1u << (i & 7u));
        int interrupted = poll && keyboard_break_pending;
        if (poll) keyboard_break_pending = 0;
        return (zx_u64)interrupted;
    }
    if (number == ZX_SYS_GFX_WRITE_ATTRIBUTE) {
        if (argument1 < 22528 ||
            argument1 >= 22528 + sizeof(zx_attributes)) {
            return (zx_u64)-1;
        }
        if (argument2 > 255) return (zx_u64)-1;
        unsigned int cell = (unsigned int)(argument1 - 22528);
        zx_attributes[cell] = (unsigned char)argument2;
        console_cell_native_colors[cell] = 0;
        /* PRINT and PEEK/POKE share attribute RAM in both renderers. */
        if (zx_gfx_active) zx_render_cell(cell % 32, cell / 32);
        else console_render_cell(cell);
        return 0;
    }
    if (number == ZX_SYS_GFX_COLORS) {
        if (argument1 > 15 || argument2 > 15) return (zx_u64)-1;
        zx_ink = (unsigned int)argument1;
        zx_paper = (unsigned int)argument2;
        return 0;
    }
    if (number == ZX_SYS_GFX_BORDER) {
        if (argument1 > 7) return (zx_u64)-1;
        zx_border_raster_active = 0;
        zx_border_detail_active = 0;
        zx_border_full_active = 0;
        zx_border = (unsigned int)argument1;
        zx_render_border();
        return 0;
    }
    if (number == ZX_SYS_GFX_BORDER_RASTER) {
        if (!console_ready || !zx_gfx_active || argument1 == 0 || argument2 == 0)
            return (zx_u64)-1;
        unsigned int first = (unsigned int)argument3;
        unsigned int total = (unsigned int)argument4;
        if (total == 0 || total > sizeof(zx_border_lines) ||
            first > total || total - first < 192 ||
            !process_user_range_mapped(argument1, total) ||
            !process_user_range_mapped(argument2, 192))
            return (zx_u64)-1;
        const unsigned char *lines = (const unsigned char *)argument1;
        const unsigned char *right = (const unsigned char *)argument2;
        for (unsigned int i = 0; i < total; ++i)
            if (lines[i] > 15u) return (zx_u64)-1;
        for (unsigned int i = 0; i < 192; ++i)
            if (right[i] > 15u) return (zx_u64)-1;
        for (unsigned int i = 0; i < total; ++i) zx_border_lines[i] = lines[i];
        for (unsigned int i = 0; i < 192; ++i) zx_border_right[i] = right[i];
        zx_border_first_line = first;
        zx_border_total_lines = total;
        zx_border_raster_active = 1;
        zx_border_detail_active = 0;
        zx_border_full_active = 0;
        zx_render_raster_border();
        return 0;
    }
    if (number == ZX_SYS_GFX_BORDER_RASTER_DETAIL) {
        if (!console_ready || !zx_gfx_active || argument1 == 0 ||
            argument2 == 0 || argument3 == 0) return (zx_u64)-1;
        unsigned int layout = (unsigned int)argument4;
        unsigned int first = layout & 0xffu;
        unsigned int total = (layout >> 8) & 0x1ffu;
        unsigned int samples = (layout >> 17) & 0xffu;
        if (samples != ZX_BORDER_DETAIL_SAMPLES || total == 0 ||
            total > sizeof(zx_border_lines) || first > total ||
            total - first < 192 ||
            !process_user_range_mapped(argument1, total) ||
            !process_user_range_mapped(argument2, 192) ||
            !process_user_range_mapped(argument3,
                2u * 192u * ZX_BORDER_DETAIL_SAMPLES))
            return (zx_u64)-1;
        const unsigned char *lines = (const unsigned char *)argument1;
        const unsigned char *right = (const unsigned char *)argument2;
        const unsigned char *detail = (const unsigned char *)argument3;
        for (unsigned int i = 0; i < total; ++i)
            if (lines[i] > 15u) return (zx_u64)-1;
        for (unsigned int i = 0; i < 192u; ++i)
            if (right[i] > 15u) return (zx_u64)-1;
        for (unsigned int i = 0; i < 2u * 192u * ZX_BORDER_DETAIL_SAMPLES; ++i)
            if (detail[i] > 15u) return (zx_u64)-1;
        for (unsigned int i = 0; i < total; ++i) zx_border_lines[i] = lines[i];
        for (unsigned int i = 0; i < 192u; ++i) zx_border_right[i] = right[i];
        for (unsigned int i = 0; i < 192u * ZX_BORDER_DETAIL_SAMPLES; ++i) {
            zx_border_left_detail[i] = detail[i];
            zx_border_right_detail[i] =
                detail[192u * ZX_BORDER_DETAIL_SAMPLES + i];
        }
        zx_border_first_line = first;
        zx_border_total_lines = total;
        zx_border_raster_active = 1;
        zx_border_detail_active = 1;
        zx_border_full_active = 0;
        zx_render_raster_border();
        return 0;
    }
    if (number == ZX_SYS_GFX_BORDER_RASTER_FULL) {
        if (!console_ready || !zx_gfx_active || argument1 == 0 ||
            !process_user_range_mapped(argument1,
                                       sizeof(zx_border_full_frame)))
            return (zx_u64)-1;
        const zx_border_full_frame *frame =
            (const zx_border_full_frame *)argument1;
        unsigned int first = frame->first_line;
        unsigned int total = frame->total_lines;
        unsigned int line_len = frame->line_len;
        if ((line_len != 224u && line_len != 228u) ||
            total == 0 || total > ZX_BORDER_FULL_LINES ||
            (line_len == 224u && total != 312u) ||
            (line_len == 228u && total != 311u) ||
            first > total || total - first < 192u)
            return (zx_u64)-1;
        for (unsigned int i = 0; i < total; ++i)
            if (frame->lines[i] > 15u) return (zx_u64)-1;
        for (unsigned int i = 0; i < 192u; ++i)
            if (frame->right[i] > 15u) return (zx_u64)-1;
        for (unsigned int n = 0; n < total; ++n)
            for (unsigned int t = 0; t < line_len; ++t)
                if (frame->scan[n * ZX_BORDER_SCAN_STRIDE + t] > 15u)
                    return (zx_u64)-1;
        for (unsigned int i = 0; i < total; ++i)
            zx_border_lines[i] = frame->lines[i];
        for (unsigned int i = 0; i < 192u; ++i)
            zx_border_right[i] = frame->right[i];
        for (unsigned int n = 0; n < total; ++n)
            for (unsigned int t = 0; t < line_len; ++t)
                zx_border_scan[n * ZX_BORDER_SCAN_STRIDE + t] =
                    frame->scan[n * ZX_BORDER_SCAN_STRIDE + t];
        zx_border_first_line = first;
        zx_border_total_lines = total;
        zx_border_line_len = line_len;
        zx_border_raster_active = 1;
        zx_border_detail_active = 0;
        zx_border_full_active = 1;
        zx_render_raster_border();
        for (unsigned int t = 0; t < ZX_BORDER_DETAIL_SAMPLES; ++t)
            zx_border_wrap[t] =
                frame->scan[(total - 1u) * ZX_BORDER_SCAN_STRIDE +
                            (line_len - ZX_BORDER_DETAIL_SAMPLES + t)];
        return 0;
    }
    if (number == ZX_SYS_GFX_SCALE) {
        if (!console_ready) return (zx_u64)-1;
        unsigned int scale = (unsigned int)argument1;
        if (scale != 0 && (scale > 8u ||
                           256u * scale > console_width ||
                           192u * scale > console_height))
            return (zx_u64)-1;
        zx_gfx_scale_override = scale;
        if (zx_gfx_active) {
            if (zx_border_raster_active) zx_render_raster_border();
            else zx_render_border();
        }
        return 0;
    }
    if (number == ZX_SYS_GFX_CURSOR) {
        if ((long long)argument1 < 0 || (long long)argument2 < 0)
            return zx_graphics_cursor(-1, -1, (unsigned int)argument3) ? 0 : (zx_u64)-1;
        return zx_graphics_cursor((int)argument1, (int)argument2,
                                  (unsigned int)argument3) ? 0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_LIST_DIR) {
        if (argument1 == 0 || argument2 == 0 || argument3 == 0 ||
            argument3 > ZX_SYS_DIR_MAX)
            return (zx_u64)-1;
        char path[64], resolved_path[64];
        unsigned int path_length = 0;
        for (; path_length < sizeof(path); ++path_length) {
            if (!process_user_range_mapped(argument1 + path_length, 1)) return (zx_u64)-1;
            path[path_length] = ((const char *)argument1)[path_length];
            if (path[path_length] == '\0') break;
        }
        if (path_length == sizeof(path) ||
            !process_user_range_writable(argument2, argument3 * 24)) return (zx_u64)-1;
        if (!normalize_path(path, resolved_path)) return (zx_u64)-1;
        char names[ZX_SYS_DIR_MAX * 16];
        unsigned char directories[ZX_SYS_DIR_MAX];
        zx_u32 sizes[ZX_SYS_DIR_MAX];
        int count = disk_ready ? vfs_list_directory(resolved_path, names,
                            directories, sizes, (zx_u32)argument3) : -1;
        if (count < 0) return (zx_u64)-1;
        unsigned char *output = (unsigned char *)argument2;
        for (int i = 0; i < count; ++i) {
            for (unsigned int j = 0; j < 16; ++j)
                output[(unsigned int)i * 24 + j] = (unsigned char)names[(unsigned int)i * 16 + j];
            unsigned int is_directory = directories[i] != 0;
            for (unsigned int j = 0; j < 4; ++j)
                output[(unsigned int)i * 24 + 16 + j] = (unsigned char)(is_directory >> (j * 8));
            for (unsigned int j = 0; j < 4; ++j)
                output[(unsigned int)i * 24 + 20 + j] =
                    (unsigned char)(sizes[i] >> (j * 8));
        }
        return (zx_u64)count;
    }
    if (number == ZX_SYS_CONSOLE_CLEAR) {
        if (!console_ready || zx_gfx_active) return (zx_u64)-1;
        app_console_fullscreen = 1;
        app_line_active = 0;
        app_line_length = 0;
        app_input_editing = 0;
        for (unsigned int i = 0; i < 32 * 24; ++i) {
            console_cell_valid[i] = 0;
            zx_attributes[i] = 56;
            console_cell_native_colors[i] = 0;
        }
        console_flash_phase = ~0ULL;
        console_clear_screen();
        return 0;
    }
    if (number == ZX_SYS_CONSOLE_SCROLL) {
        if (!console_ready || zx_gfx_active) return (zx_u64)-1;
        console_scroll();
        return 0;
    }
    if (number == ZX_SYS_CONSOLE_ROWS) {
        if (!console_ready || !app_console_fullscreen || zx_gfx_active ||
            prompt_y <= CONSOLE_CONTENT_TOP + 8) return (zx_u64)-1;
        zx_u32 bottom = prompt_y - 8;
        zx_u32 rows = (bottom - CONSOLE_CONTENT_TOP) / 18;
        if (rows > 24) rows = 24;
        return rows == 0 ? 1 : rows;
    }
    if (number == ZX_SYS_CONSOLE_DRAW_AT) {
        zx_u32 length = (zx_u32)(argument4 & 0xffu);
        unsigned int attribute = (unsigned int)((argument4 >> 8) & 0xffu);
        unsigned int flags = (unsigned int)((argument4 >> 16) & 0xffu);
        if (!console_ready || !app_console_fullscreen || zx_gfx_active ||
            length == 0 || length > 100 || argument2 >= console_height / 18 ||
            argument1 > (console_width > 64 ? (console_width - 64) / 12 : 0))
            return (zx_u64)-1;
        unsigned int columns = console_width > 64 ? (console_width - 64) / 12 : 0;
        if (length > columns - (unsigned int)argument1 ||
            !process_user_range_mapped(argument3, length)) return (zx_u64)-1;
        char text[101];
        const char *user_text = (const char *)argument3;
        for (zx_u32 i = 0; i < length; ++i) {
            unsigned char ch = (unsigned char)user_text[i];
            if (ch < 32 || (ch > 126 && (ch < 0x80 || ch > 0xa4)))
                return (zx_u64)-1;
            text[i] = (char)ch;
        }
        text[length] = '\0';
        zx_u32 y = CONSOLE_CONTENT_TOP + (zx_u32)argument2 * 18;
        if (y + 18 > prompt_y - 8) return (zx_u64)-1;
        unsigned int foreground = attribute & 0x0fu;
        unsigned int background = (attribute >> 4) & 0x0fu;
        int over = (flags & 1u) != 0;
        int flash = (flags & 2u) != 0;
        for (zx_u32 i = 0; i < length; ++i) {
            unsigned int cell_column = (unsigned int)argument1 + i;
            if (cell_column < 32 && argument2 < 24) {
                unsigned int cell = (unsigned int)argument2 * 32 + cell_column;
                zx_attributes[cell] = (unsigned char)((foreground & 7u) |
                    ((background & 7u) << 3) | (((foreground | background) & 8u) << 3) |
                    (flash ? 0x80u : 0));
                console_cell_ink[cell] = (unsigned char)foreground;
                console_cell_paper[cell] = (unsigned char)background;
                console_cell_native_colors[cell] = 1;
                console_store_cell(cell, (unsigned char)text[i], over);
                console_render_cell(cell);
                continue;
            }
            unsigned int draw_ink = foreground, draw_paper = background;
            if (flash && ((timer_ticks() / 50) & 1u) != 0) {
                unsigned int swap = draw_ink; draw_ink = draw_paper; draw_paper = swap;
            }
            console_draw_character(32 + ((zx_u32)argument1 + i) * 12, y,
                                   (unsigned char)text[i], draw_ink, draw_paper, over);
        }
        if (y + 18 > console_y) console_y = y + 18;
        app_line_active = 0;
        return 0;
    }
    if (number == ZX_SYS_GFX_SCROLL) {
        if (!zx_gfx_active) return (zx_u64)-1;
        zx_graphics_scroll();
        zx_text_x = 0;
        zx_text_y = 23;
        return 0;
    }
    if (number == ZX_SYS_GET_CWD) {
        if (argument1 == 0 || argument2 == 0 || argument2 > 64 ||
            !process_user_range_writable(argument1, argument2)) return (zx_u64)-1;
        unsigned int length = 0;
        while (current_directory[length]) ++length;
        if (length + 1 > argument2) return (zx_u64)-1;
        for (unsigned int i = 0; i <= length; ++i)
            ((char *)argument1)[i] = current_directory[i];
        return length;
    }
    if (number == ZX_SYS_CHDIR) {
        if (!console_ready || !active_console || argument1 == 0)
            return (zx_u64)-1;
        char path[64], resolved_path[64];
        unsigned int length = 0;
        for (; length < sizeof(path); ++length) {
            if (!process_user_range_mapped(argument1 + length, 1))
                return (zx_u64)-1;
            path[length] = ((const char *)argument1)[length];
            if (path[length] == '\0') break;
        }
        if (length == sizeof(path) || !normalize_path(path, resolved_path) ||
            !disk_ready || !vfs_directory_exists(resolved_path))
            return (zx_u64)-1;
        unsigned int i = 0;
        while (resolved_path[i]) {
            current_directory[i] = resolved_path[i];
            ++i;
        }
        current_directory[i] = '\0';
        return 0;
    }
    if (number == ZX_SYS_DISK_SPACE) {
        char path[64], resolved_path[64];
        if (argument1 == 0 || argument2 == 0 ||
            !process_user_range_writable(argument2, 8)) return (zx_u64)-1;
        unsigned int i = 0;
        for (; i < sizeof(path); ++i) {
            if (!process_user_range_mapped(argument1 + i, 1)) return (zx_u64)-1;
            path[i] = ((const char *)argument1)[i];
            if (path[i] == '\0') break;
        }
        if (i == sizeof(path) || !normalize_path(path, resolved_path)) return (zx_u64)-1;
        zx_u32 free_bytes = 0, total_bytes = 0;
        if (!disk_ready || !vfs_get_space(resolved_path, &free_bytes, &total_bytes))
            return (zx_u64)-1;
        ((zx_u32 *)argument2)[0] = free_bytes;
        ((zx_u32 *)argument2)[1] = total_bytes;
        return 0;
    }
    if (number == ZX_SYS_BASIC_OPEN) {
        char path[64], resolved_path[64];
        if (argument1 == 0) return (zx_u64)-1;
        unsigned int length = 0;
        for (; length < sizeof(path); ++length) {
            if (!process_user_range_mapped(argument1 + length, 1)) return (zx_u64)-1;
            path[length] = ((const char *)argument1)[length];
            if (path[length] == '\0') break;
        }
        int is_bas = length >= 5 && path[length - 4] == '.' &&
            path[length - 3] == 'B' && path[length - 2] == 'A' &&
            path[length - 1] == 'S';
        int is_tap = length >= 5 && path[length - 4] == '.' &&
            path[length - 3] == 'T' && path[length - 2] == 'A' &&
            path[length - 1] == 'P';
        if (length == sizeof(path) || (!is_bas && !is_tap) ||
            !normalize_path(path, resolved_path)) return (zx_u64)-1;
        unsigned int resolved_length = 0;
        while (resolved_path[resolved_length]) ++resolved_length;
        if (resolved_length >= sizeof(pending_basic_path)) return (zx_u64)-1;
        for (unsigned int i = 0; i <= resolved_length; ++i)
            pending_basic_path[i] = resolved_path[i];
        if (file_manager_state_valid) return_to_file_manager = 1;
        return 0;
    }
    if (number == ZX_SYS_SPECTRUM_OPEN) {
        char path[64], resolved_path[64];
        if (argument1 == 0) return (zx_u64)-1;
        unsigned int length = 0;
        for (; length < sizeof(path); ++length) {
            if (!process_user_range_mapped(argument1 + length, 1)) return (zx_u64)-1;
            path[length] = ((const char *)argument1)[length];
            if (path[length] == '\0') break;
        }
        int is_sna = length >= 5 && path[length - 4] == '.' &&
            path[length - 3] == 'S' && path[length - 2] == 'N' &&
            path[length - 1] == 'A';
        int is_z80 = length >= 5 && path[length - 4] == '.' &&
            path[length - 3] == 'Z' && path[length - 2] == '8' &&
            path[length - 1] == '0';
        int is_scr = length >= 5 && path[length - 4] == '.' &&
            path[length - 3] == 'S' && path[length - 2] == 'C' &&
            path[length - 1] == 'R';
        int is_rom = length >= 5 && path[length - 4] == '.' &&
            path[length - 3] == 'R' && path[length - 2] == 'O' &&
            path[length - 1] == 'M';
        int is_tap = length >= 5 && path[length - 4] == '.' &&
            path[length - 3] == 'T' && path[length - 2] == 'A' &&
            path[length - 1] == 'P';
        if (length == sizeof(path) || (!is_sna && !is_z80 && !is_scr && !is_rom && !is_tap) ||
            !normalize_path(path, resolved_path)) return (zx_u64)-1;
        unsigned int resolved_length = 0;
        while (resolved_path[resolved_length]) ++resolved_length;
        if (resolved_length >= sizeof(pending_spectrum_path)) return (zx_u64)-1;
        for (unsigned int i = 0; i <= resolved_length; ++i)
            pending_spectrum_path[i] = resolved_path[i];
        if (file_manager_state_valid) return_to_file_manager = 1;
        return 0;
    }
    if (number == ZX_SYS_PLAYWAV_OPEN) {
        char path[64], resolved_path[64];
        if (argument1 == 0) return (zx_u64)-1;
        unsigned int length = 0;
        for (; length < sizeof(path); ++length) {
            if (!process_user_range_mapped(argument1 + length, 1)) return (zx_u64)-1;
            path[length] = ((const char *)argument1)[length];
            if (path[length] == '\0') break;
        }
        int is_wav = length >= 5 && path[length - 4] == '.' &&
            (path[length - 3] == 'W' || path[length - 3] == 'w') &&
            (path[length - 2] == 'A' || path[length - 2] == 'a') &&
            (path[length - 1] == 'V' || path[length - 1] == 'v');
        int is_ogg = length >= 5 && path[length - 4] == '.' &&
            (path[length - 3] == 'O' || path[length - 3] == 'o') &&
            (path[length - 2] == 'G' || path[length - 2] == 'g') &&
            (path[length - 1] == 'G' || path[length - 1] == 'g');
        int is_stc = length >= 5 && path[length - 4] == '.' &&
            (path[length - 3] == 'S' || path[length - 3] == 's') &&
            (path[length - 2] == 'T' || path[length - 2] == 't') &&
            (path[length - 1] == 'C' || path[length - 1] == 'c');
        if (length == sizeof(path) || (!is_wav && !is_ogg && !is_stc) ||
            !normalize_path(path, resolved_path)) return (zx_u64)-1;
        unsigned int resolved_length = 0;
        while (resolved_path[resolved_length]) ++resolved_length;
        if (resolved_length >= sizeof(pending_playwav_path)) return (zx_u64)-1;
        for (unsigned int i = 0; i <= resolved_length; ++i)
            pending_playwav_path[i] = resolved_path[i];
        if (file_manager_state_valid) return_to_file_manager = 1;
        return 0;
    }
    if (number == ZX_SYS_FM_SAVE) {
        if (argument1 == 0 || argument2 == 0 || argument2 > sizeof(file_manager_state) ||
            !process_user_range_mapped(argument1, argument2)) return (zx_u64)-1;
        const unsigned char *source = (const unsigned char *)argument1;
        for (zx_u64 i = 0; i < argument2; ++i) file_manager_state[i] = source[i];
        file_manager_state_size = (unsigned int)argument2;
        file_manager_state_valid = 1;
        return 0;
    }
    if (number == ZX_SYS_FM_RESTORE) {
        if (!file_manager_restore_pending || !file_manager_state_valid || argument1 == 0 ||
            argument2 < file_manager_state_size || argument2 > sizeof(file_manager_state) ||
            !process_user_range_writable(argument1, argument2)) return (zx_u64)-1;
        unsigned char *target = (unsigned char *)argument1;
        for (unsigned int i = 0; i < file_manager_state_size; ++i)
            target[i] = file_manager_state[i];
        file_manager_restore_pending = 0;
        file_manager_state_valid = 0;
        return file_manager_state_size;
    }
    if (number == ZX_SYS_COPY_FILE || number == ZX_SYS_MOVE_FILE ||
        number == ZX_SYS_COPY_FILE_OVERWRITE || number == ZX_SYS_MOVE_FILE_OVERWRITE ||
        number == ZX_SYS_RENAME_PATH) {
        char source[64], destination[64], resolved_source[64], resolved_destination[64];
        if (argument1 == 0 || argument2 == 0) return (zx_u64)-1;
        char *buffers[2] = {source, destination};
        zx_u64 addresses[2] = {argument1, argument2};
        for (unsigned int p = 0; p < 2; ++p) {
            unsigned int i = 0;
            for (; i < 64; ++i) {
                if (!process_user_range_mapped(addresses[p] + i, 1)) return (zx_u64)-1;
                buffers[p][i] = ((const char *)addresses[p])[i];
                if (buffers[p][i] == '\0') break;
            }
            if (i == 64) return (zx_u64)-1;
        }
        if (!normalize_path(source, resolved_source) ||
            !normalize_path(destination, resolved_destination)) return (zx_u64)-1;
        int success;
        if (number == ZX_SYS_COPY_FILE)
            success = vfs_copy_file(resolved_source, resolved_destination);
        else if (number == ZX_SYS_COPY_FILE_OVERWRITE)
            success = vfs_copy_file_overwrite(resolved_source, resolved_destination);
        else if (number == ZX_SYS_MOVE_FILE)
            success = vfs_move_file(resolved_source, resolved_destination);
        else if (number == ZX_SYS_MOVE_FILE_OVERWRITE)
            success = vfs_move_file_overwrite(resolved_source, resolved_destination);
        else
            success = vfs_rename_path(resolved_source, resolved_destination);
        return success ? 0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_MAKE_DIRECTORY) {
        char path[64], resolved_path[64];
        if (argument1 == 0) return (zx_u64)-1;
        unsigned int i = 0;
        for (; i < sizeof(path); ++i) {
            if (!process_user_range_mapped(argument1 + i, 1)) return (zx_u64)-1;
            path[i] = ((const char *)argument1)[i];
            if (path[i] == '\0') break;
        }
        if (i == sizeof(path) || !normalize_path(path, resolved_path)) return (zx_u64)-1;
        return vfs_create_directory(resolved_path) ? 0 : (zx_u64)-1;
    }
    if (number == ZX_SYS_DELETE_PATH) {
        char path[64], resolved_path[64];
        if (argument1 == 0) return (zx_u64)-1;
        unsigned int i = 0;
        for (; i < sizeof(path); ++i) {
            if (!process_user_range_mapped(argument1 + i, 1)) return (zx_u64)-1;
            path[i] = ((const char *)argument1)[i];
            if (path[i] == '\0') break;
        }
        if (i == sizeof(path) || !normalize_path(path, resolved_path)) return (zx_u64)-1;
        return vfs_delete_path(resolved_path) ? 0 : (zx_u64)-1;
    }
    if ((number >= ZX_SYS_FILE_OPEN && number <= ZX_SYS_FILE_CLOSE) ||
        number == ZX_SYS_FILE_RESIZE) {
        if (!disk_ready || current_process < 0 || current_process >= ZX_PROCESS_LIMIT)
            return (zx_u64)-1;
        zx_u32 owner = processes[current_process].pid;
        if (number == ZX_SYS_FILE_OPEN) {
            char path[64], resolved[64];
            unsigned int i = 0;
            if (!argument1 || argument2 > 31) return (zx_u64)-1;
            for (; i < sizeof(path); ++i) {
                if (!process_user_range_mapped(argument1 + i, 1)) return (zx_u64)-1;
                path[i] = ((const char *)argument1)[i];
                if (!path[i]) break;
            }
            if (i == sizeof(path) || !normalize_path(path, resolved)) return (zx_u64)-1;
            /* The descriptor API must not bypass the legacy secret-file boundary. */
            if (string_equal(resolved, "/ETC/SSH/HOSTKEY") ||
                string_equal(resolved, "/ETC/SSH/PASSWORD")) return (zx_u64)-1;
            if ((argument2 & ZX_O_WRITE) && !current_process_is_sshd()) {
                static const char prefix[] = "/HOME/";
                for (i = 0; i < sizeof(prefix) - 1; ++i)
                    if (resolved[i] != prefix[i]) return (zx_u64)-1;
            }
            return (zx_u64)vfs_open(owner, resolved, (unsigned int)argument2);
        }
        if (argument1 > 0x7fffffffu) return (zx_u64)-1;
        if (number == ZX_SYS_FILE_RESIZE) {
            if (argument2 > 0xffffffffu) return (zx_u64)-1;
            return vfs_resize(owner, (int)argument1, (zx_u32)argument2) ? 0 : (zx_u64)-1;
        }
        if (number == ZX_SYS_FILE_CLOSE) return (zx_u64)vfs_close(owner, (int)argument1);
        if (number == ZX_SYS_FILE_SEEK) {
            if (argument3 > ZX_SEEK_END) return (zx_u64)-1;
            return (zx_u64)vfs_seek(owner, (int)argument1, (long long)argument2, (unsigned int)argument3);
        }
        if (argument3 > ZX_FILE_IO_MAX || (argument3 && (!argument2 ||
            !(number == ZX_SYS_FILE_READ ? process_user_range_writable(argument2, argument3) :
              process_user_range_mapped(argument2, argument3))))) return (zx_u64)-1;
        return number == ZX_SYS_FILE_READ ?
            (zx_u64)vfs_read(owner, (int)argument1, (void *)argument2, (zx_u32)argument3) :
            (zx_u64)vfs_write(owner, (int)argument1, (const void *)argument2, (zx_u32)argument3);
    }
    if (number == ZX_SYS_REPLACE_FILE) {
        char path[64], resolved_path[64];
        static const char home_prefix[] = "/HOME/";
        if (argument1 == 0 || argument3 > ZX_SYS_READ_LARGE_MAX ||
            (argument3 && (argument2 == 0 ||
             !process_user_range_mapped(argument2, argument3)))) return (zx_u64)-1;
        unsigned int i = 0;
        for (; i < sizeof(path); ++i) {
            if (!process_user_range_mapped(argument1 + i, 1)) return (zx_u64)-1;
            path[i] = ((const char *)argument1)[i];
            if (!path[i]) break;
        }
        if (i == sizeof(path) || !normalize_path(path, resolved_path)) return (zx_u64)-1;
        if (!current_process_is_sshd() &&
            !current_process_can_write_zx48_log(resolved_path, argument3))
            for (i = 0; i < sizeof(home_prefix) - 1; ++i) {
                char ch = resolved_path[i];
                if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
                if (ch != home_prefix[i]) return (zx_u64)-1;
            }
        if (!disk_ready || !vfs_replace_file(resolved_path,
                (const void *)argument2, (zx_u32)argument3)) return (zx_u64)-1;
        return 0;
    }
    if (number == ZX_SYS_SET_FILE_METADATA) {
        char path[64], resolved_path[64];
        static const char home_prefix[] = "/HOME/";
        if (argument1 == 0 || argument2 > 12 || (argument2 & ~12ULL))
            return (zx_u64)-1;
        if ((argument2 & 8u) &&
            (!argument4 || !process_user_range_mapped(argument4, 8)))
            return (zx_u64)-1;
        unsigned int i = 0;
        for (; i < sizeof(path); ++i) {
            if (!process_user_range_mapped(argument1 + i, 1)) return (zx_u64)-1;
            path[i] = ((const char *)argument1)[i];
            if (!path[i]) break;
        }
        if (i == sizeof(path) || !normalize_path(path, resolved_path)) return (zx_u64)-1;
        if (!current_process_is_sshd())
            for (i = 0; i < sizeof(home_prefix) - 1; ++i) {
                char ch = resolved_path[i];
                if (ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
                if (ch != home_prefix[i]) return (zx_u64)-1;
            }
        unsigned int access_time = 0, modification_time = 0;
        if (argument2 & 8u) {
            access_time = ((const unsigned int *)argument4)[0];
            modification_time = ((const unsigned int *)argument4)[1];
        }
        if (!disk_ready || !vfs_set_file_metadata(resolved_path,
                (unsigned int)argument2, (unsigned int)argument3,
                access_time, modification_time))
            return (zx_u64)-1;
        return 0;
    }
    if (number == ZX_SYS_READ_FILE || number == ZX_SYS_WRITE_FILE) {
        char path[64];
        char resolved_path[64];
        zx_u64 transfer_limit = number == ZX_SYS_READ_FILE ?
            ZX_SYS_READ_LARGE_MAX : ZX_SYS_FILE_MAX;
        if (argument1 == 0 || argument3 == 0 || argument3 > transfer_limit)
            return (zx_u64)-1;
        unsigned int path_length = 0;
        for (; path_length < sizeof(path); ++path_length) {
            if (!process_user_range_mapped(argument1 + path_length, 1)) return (zx_u64)-1;
            path[path_length] = ((const char *)argument1)[path_length];
            if (path[path_length] == '\0') break;
        }
        if (path_length == sizeof(path) || !process_user_range_mapped(argument2, argument3))
            return (zx_u64)-1;
        if (!normalize_path(path, resolved_path)) return (zx_u64)-1;
        if (number == ZX_SYS_READ_FILE) {
            static const char ssh_key_path[] = "/ETC/SSH/HOSTKEY";
            static const char ssh_password_path[] = "/ETC/SSH/PASSWORD";
            unsigned int key_path_index = 0, password_path_index = 0;
            while (resolved_path[key_path_index] && ssh_key_path[key_path_index] &&
                   resolved_path[key_path_index] == ssh_key_path[key_path_index])
                ++key_path_index;
            while (resolved_path[password_path_index] &&
                   ssh_password_path[password_path_index] &&
                   resolved_path[password_path_index] == ssh_password_path[password_path_index])
                ++password_path_index;
            if ((!resolved_path[key_path_index] && !ssh_key_path[key_path_index]) ||
                (!resolved_path[password_path_index] &&
                 !ssh_password_path[password_path_index]))
                return (zx_u64)-1;
            if (!process_user_range_writable(argument2, argument3)) return (zx_u64)-1;
            zx_u32 size = 0;
            if (!disk_ready || !vfs_read_file(resolved_path, (void *)argument2,
                                                (zx_u32)argument3, &size))
                return (zx_u64)-1;
            return size;
        }
        static const char home_prefix[] = "/HOME/";
        unsigned int path_size = 0;
        while (resolved_path[path_size]) ++path_size;
        int is_basic = path_size >= 4 && resolved_path[path_size - 4] == '.' &&
            resolved_path[path_size - 3] == 'B' && resolved_path[path_size - 2] == 'A' &&
            resolved_path[path_size - 1] == 'S';
        int is_data = path_size >= 4 && resolved_path[path_size - 4] == '.' &&
            resolved_path[path_size - 3] == 'D' && resolved_path[path_size - 2] == 'A' &&
            resolved_path[path_size - 1] == 'T';
        if (path_size < sizeof(home_prefix) - 1 + 4 || (!is_basic && !is_data))
            return (zx_u64)-1;
        for (unsigned int i = 0; i < sizeof(home_prefix) - 1; ++i) {
            char path_char = resolved_path[i];
            if (path_char >= 'a' && path_char <= 'z') path_char -= 'a' - 'A';
            if (path_char != home_prefix[i]) return (zx_u64)-1;
        }
        if (!disk_ready || !vfs_write_fixed_file(resolved_path, (const void *)argument2,
                                                    (zx_u32)argument3))
            return (zx_u64)-1;
        return 0;
    }
    return 0;
}

static int application_is_ushell(const char *name) {
    static const char path[] = "/usr/bin/ushell";
    static const char suffix[] = ".elf";
    if (!name) return 0;
    unsigned int i = 0;
    for (; path[i]; ++i) {
        if (!name[i]) return 0;
        char left = name[i];
        char right = path[i];
        if (left >= 'A' && left <= 'Z') left = (char)(left - 'A' + 'a');
        if (left != right) return 0;
    }
    if (!name[i]) return 1;
    for (unsigned int j = 0; suffix[j]; ++j, ++i) {
        char ch = name[i];
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        if (ch != suffix[j]) return 0;
    }
    return name[i] == '\0';
}

static int console_launch_foreground_process(const char *name,
                                             const char *arguments,
                                             unsigned int arguments_length,
                                             int user_shell) {
    unsigned int slot = 0;
    if (process_create(name, &slot, 0, 1, 0, arguments, arguments_length,
                       0, 0) < 0) {
        console_error("USER APPLICATION LOAD FAILED");
        return 0;
    }
    zx_process *process = &processes[slot];
    process->managed = 1;
    process->shell = user_shell ? 1 : 0;
    active_console->foreground_pid = process->pid;
    active_console->user_shell_pid = user_shell ? process->pid : 0;
    active_console->foreground_faulted = 0;
    debug_write("ZX Fusion: entering user application from shell\r\n");
    if (user_shell) {
        debug_write("ZX Fusion: user shell started on console ");
        char label[2] = {(char)('1' + (active_console - consoles)), '\0'};
        debug_write(label);
        debug_write("\r\n");
    }
    return 1;
}

static void console_start_foreground_app(const char *name, const char *arguments,
                                         unsigned int arguments_length) {
    if (!console_ready || !active_console || !active_console->screen ||
        !active_console->user_screen) {
        console_error("FOREGROUND SCREEN STORAGE UNAVAILABLE");
        return;
    }
    if (active_console->foreground_pid) {
        console_error("FOREGROUND APPLICATION ALREADY RUNNING");
        return;
    }
    for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i) {
        if (processes[i].state != ZX_PROCESS_FREE && processes[i].foreground_root) {
            console_error("FOREGROUND APPLICATION ALREADY RUNNING");
            return;
        }
    }
    if (active_console->scroll_active) console_scrollback_exit();
    console_save_screen(active_console);
    active_console->user_shell_row = active_console->row;
    (void)console_launch_foreground_process(name, arguments, arguments_length,
                                            application_is_ushell(name));
}

static void run_application(const char *name, const char *arguments,
                            unsigned int arguments_length) {
    console_start_foreground_app(name, arguments, arguments_length);
}

static void console_error(const char *message) {
    console_line(message, "[FAIL]", 0x000040ff);
}

static void console_init(const zx_boot_info *boot) {
    if (boot == 0 || boot->framebuffer == 0 || boot->width < 64 || boot->height < 180 ||
        boot->pixels_per_scanline < boot->width ||
        boot->framebuffer_size < (zx_u64)boot->pixels_per_scanline * boot->height * 4)
        return;
    console_pixels = (volatile zx_u32 *)(zx_u64)boot->framebuffer;
    console_width = boot->width;
    console_height = boot->height;
    console_stride = boot->pixels_per_scanline;
    for (zx_u32 y = 0; y < console_height; ++y)
        for (zx_u32 x = 0; x < console_width; ++x)
            console_pixels[y * console_stride + x] = 0x00080d18;
    draw_text(console_pixels, console_stride, 32, 24, "ZX FUSION", 3, 0x00ffffff);
    draw_text(console_pixels, console_stride, 32, 53, "BOOT LOG / X86-64", 1, 0x0000d8ff);
    fill_rect(console_pixels, console_stride, 32, 72, console_width - 64, 2, 0x0000d8ff);
    active_console = &consoles[0];
    for (unsigned int i = 0; i < ZX_CONSOLE_LIMIT; ++i) {
        consoles[i].screen = 0;
        consoles[i].user_screen = 0;
        consoles[i].cell_pixels = 0;
        consoles[i].cell_history_head = 0;
        consoles[i].cell_history_tail = 0;
        consoles[i].cell_history_count = 0;
        consoles[i].graphics = 0;
        consoles[i].row = CONSOLE_CONTENT_TOP;
        consoles[i].prompt_row = console_height - 48;
        zx_tty_init(&consoles[i].tty);
        consoles[i].tty.editor.active = 1;
        consoles[i].draft[0] = '\0';
        consoles[i].draft_offset = 0;
        consoles[i].cwd[0] = '/';
        consoles[i].cwd[1] = '\0';
        consoles[i].command_count = 0;
        consoles[i].command_next = 0;
        consoles[i].command_generation = 0;
        consoles[i].command_ready = 0;
        consoles[i].line_count = 0;
        consoles[i].line_next = 0;
        consoles[i].scroll_offset = 0;
        consoles[i].scroll_active = 0;
        for (unsigned int cell = 0; cell < 32 * 24; ++cell)
            consoles[i].attributes[cell] = 56;
        consoles[i].flash_phase = ~0ULL;
        consoles[i].app_fullscreen = 0;
        consoles[i].foreground_pid = 0;
        consoles[i].user_shell_pid = 0;
        consoles[i].user_shell_row = CONSOLE_CONTENT_TOP;
        consoles[i].foreground_faulted = 0;
        consoles[i].initialized = 0;
    }
    console_y = CONSOLE_CONTENT_TOP;
    console_ready = 1;
    prompt_y = console_height - 48;
}

static void console_prompt(void) {
    if (!console_ready) return;
    fill_rect(console_pixels, console_stride, 0, prompt_y - 2,
              console_width, 18, 0x00080d18);
    draw_text(console_pixels, console_stride, 32, prompt_y, "ZX> ", 2, 0x0000d8ff);
    fill_rect(console_pixels, console_stride, 32 + 4 * 12, prompt_y,
              console_width - 32 - 4 * 12 - 16, 16, 0x00080d18);
    draw_text(console_pixels, console_stride, 32 + 4 * 12, prompt_y,
              input_line, 2, 0x00ffffff);
    console_refresh_input();
}

static void console_draw_input_cursor(void) {
    if (!console_ready || ((timer_ticks() / 32) & 1u) != 0) return;
    zx_u32 x = 32 + 4 * 12 + input_cursor * 12;
    if (x + 12 > console_width - 16) return;
    fill_rect(console_pixels, console_stride, x, prompt_y, 12, 16, 0x00c5d3df);
    if (input_cursor < input_length) {
        char current[2] = {input_line[input_cursor], '\0'};
        draw_text(console_pixels, console_stride, x, prompt_y, current, 2, 0x00080d18);
    }
}

static void console_refresh_input(void) {
    if (!console_ready) return;
    fill_rect(console_pixels, console_stride, 32 + 4 * 12, prompt_y,
              console_width - 32 - 4 * 12 - 16, 16, 0x00080d18);
    draw_text(console_pixels, console_stride, 32 + 4 * 12, prompt_y,
              input_line, 2, 0x00ffffff);
    console_draw_input_cursor();
}

static void console_update_input_cursor(void) {
    zx_u64 phase = timer_ticks() / 32;
    if (phase == shell_cursor_blink_phase) return;
    shell_cursor_blink_phase = phase;
    console_refresh_input();
}

static void history_copy(char destination[96], const char source[96]) {
    unsigned int i = 0;
    while (i < 95 && source[i]) {
        destination[i] = source[i];
        ++i;
    }
    destination[i] = '\0';
}

static int history_equals(const char *left, const char *right) {
    while (*left && *right && *left == *right) {
        ++left;
        ++right;
    }
    return *left == '\0' && *right == '\0';
}

static zx_u32 history_get_u32(const unsigned char *data) {
    return (zx_u32)data[0] | ((zx_u32)data[1] << 8) |
           ((zx_u32)data[2] << 16) | ((zx_u32)data[3] << 24);
}

static void history_put_u32(unsigned char *data, zx_u32 value) {
    data[0] = (unsigned char)value;
    data[1] = (unsigned char)(value >> 8);
    data[2] = (unsigned char)(value >> 16);
    data[3] = (unsigned char)(value >> 24);
}

static zx_u32 history_checksum(const unsigned char *slot) {
    zx_u32 checksum = 2166136261u;
    for (zx_u32 i = 0; i < HISTORY_SLOT_CHECKSUM; ++i) {
        checksum ^= slot[i];
        checksum *= 16777619u;
    }
    return checksum;
}

static int history_slot_valid(const unsigned char *slot) {
    if (slot[0] != 'Z' || slot[1] != 'X' || slot[2] != 'H' || slot[3] != '1' ||
        history_get_u32(slot + 8) > SHELL_HISTORY_SIZE ||
        history_get_u32(slot + 12) >= SHELL_HISTORY_SIZE ||
        history_get_u32(slot + HISTORY_SLOT_CHECKSUM) != history_checksum(slot))
        return 0;
    for (unsigned int entry = 0; entry < SHELL_HISTORY_SIZE; ++entry) {
        int terminated = 0;
        for (unsigned int i = 0; i < 96; ++i)
            if (slot[16 + entry * 96 + i] == '\0') { terminated = 1; break; }
        if (!terminated) return 0;
    }
    return 1;
}

static const char *console_history_path(unsigned int index) {
    static const char *const paths[ZX_CONSOLE_LIMIT] = {
        "/VAR/LOG/SHELL.HST",
        "/VAR/LOG/SHELL2.HST",
        "/VAR/LOG/SHELL3.HST",
    };
    return index < ZX_CONSOLE_LIMIT ? paths[index] : paths[0];
}

static int history_load_console(zx_console *console, const char *path) {
    unsigned char file[HISTORY_FILE_SIZE];
    zx_u32 size = 0;
    if (!vfs_read_fixed_file(path, file, sizeof(file), &size) ||
        size != HISTORY_FILE_SIZE) return 0;
    console->command_ready = 1;
    const unsigned char *slot0 = file;
    const unsigned char *slot1 = file + HISTORY_SLOT_SIZE;
    int valid0 = history_slot_valid(slot0);
    int valid1 = history_slot_valid(slot1);
    if (!valid0 && !valid1) return 1;
    const unsigned char *slot = !valid0 ? slot1 : !valid1 ? slot0 :
        (history_get_u32(slot1 + 4) > history_get_u32(slot0 + 4) ? slot1 : slot0);
    console->command_generation = history_get_u32(slot + 4);
    console->command_count = history_get_u32(slot + 8);
    console->command_next = history_get_u32(slot + 12);
    for (unsigned int entry = 0; entry < SHELL_HISTORY_SIZE; ++entry)
        for (unsigned int i = 0; i < 96; ++i)
            console->commands[entry][i] = (char)slot[16 + entry * 96 + i];
    console->draft_offset = 0;
    console->draft[0] = '\0';
    return 1;
}

static int history_load(void) {
    int active_ok = 0;
    for (unsigned int i = 0; i < ZX_CONSOLE_LIMIT; ++i) {
        int ok = history_load_console(&consoles[i], console_history_path(i));
        if (&consoles[i] == active_console) active_ok = ok;
    }
    return active_ok;
}

static void history_persist(void) {
    if (!history_file_ready) return;
    unsigned char file[HISTORY_FILE_SIZE];
    zx_u32 size = 0;
    const char *path = console_history_path(
        (unsigned int)(active_console - consoles));
    if (!vfs_read_fixed_file(path, file, sizeof(file), &size) ||
        size != HISTORY_FILE_SIZE) {
        debug_write("ZX Fusion: cannot read shell history file\r\n");
        history_file_ready = 0;
        return;
    }
    zx_u32 generation = history_generation + 1;
    unsigned char *slot = file + (generation & 1u) * HISTORY_SLOT_SIZE;
    for (zx_u32 i = 0; i < HISTORY_SLOT_SIZE; ++i) slot[i] = 0;
    slot[0] = 'Z'; slot[1] = 'X'; slot[2] = 'H'; slot[3] = '1';
    history_put_u32(slot + 4, generation);
    history_put_u32(slot + 8, history_count);
    history_put_u32(slot + 12, history_next);
    for (unsigned int entry = 0; entry < SHELL_HISTORY_SIZE; ++entry)
        for (unsigned int i = 0; i < 96; ++i)
            slot[16 + entry * 96 + i] = (unsigned char)command_history[entry][i];
    history_put_u32(slot + HISTORY_SLOT_CHECKSUM, history_checksum(slot));
    if (!vfs_write_fixed_file(path, file, sizeof(file))) {
        debug_write("ZX Fusion: shell history write failed\r\n");
        console_error("SHELL HISTORY SAVE FAILED");
        return;
    }
    history_generation = generation;
    debug_write("ZX Fusion: shell history saved\r\n");
}

static void history_store_current(void) {
    if (input_length == 0) return;
    if (history_count != 0) {
        unsigned int newest = (history_next + SHELL_HISTORY_SIZE - 1) % SHELL_HISTORY_SIZE;
        if (history_equals(command_history[newest], input_line)) return;
    }
    history_copy(command_history[history_next], input_line);
    history_next = (history_next + 1) % SHELL_HISTORY_SIZE;
    if (history_count < SHELL_HISTORY_SIZE) ++history_count;
    history_persist();
}

static void history_move(int direction) {
    if (history_count == 0) return;
    if (direction < 0) {
        if (history_offset == 0) {
            history_copy(history_draft, input_line);
            history_offset = 1;
        } else if (history_offset < history_count) {
            ++history_offset;
        }
    } else {
        if (history_offset == 0) return;
        --history_offset;
    }

    if (history_offset == 0) {
        history_copy(input_line, history_draft);
    } else {
        unsigned int index = (history_next + SHELL_HISTORY_SIZE - history_offset) %
                             SHELL_HISTORY_SIZE;
        history_copy(input_line, command_history[index]);
    }
    unsigned int length = 0;
    while (input_line[length]) ++length;
    input_length = length;
    input_cursor = length;
    console_refresh_input();
}

static void console_clear_screen(void) {
    if (!console_ready) return;
    for (zx_u32 y = 0; y < console_height; ++y)
        for (zx_u32 x = 0; x < console_width; ++x)
            console_pixels[y * console_stride + x] = 0x00080d18;
    draw_text(console_pixels, console_stride, 32, 24, "ZX FUSION", 3, 0x00ffffff);
    draw_text(console_pixels, console_stride, 32, 53, "ZX OS / X86-64", 1, 0x0000d8ff);
    fill_rect(console_pixels, console_stride, 32, 72, console_width - 64, 2, 0x0000d8ff);
    for (unsigned int cell = 0; cell < 32 * 24; ++cell) {
        console_cell_valid[cell] = 0;
        zx_attributes[cell] = 56;
        console_cell_native_colors[cell] = 0;
    }
    active_console->scroll_offset = 0;
    active_console->scroll_active = 0;
    console_y = CONSOLE_CONTENT_TOP;
}

static void console_clear(void) {
    if (!console_ready) return;
    console_clear_screen();
    active_console->line_count = 0;
    active_console->line_next = 0;
}

static void console_save_buffer(zx_u32 *destination) {
    if (!console_ready || !destination) return;
    for (zx_u32 y = 0; y < console_height; ++y) {
        zx_u32 *row = destination + (zx_u64)y * console_width;
        volatile zx_u32 *source =
            console_pixels + (zx_u64)y * console_stride;
        for (zx_u32 x = 0; x < console_width; ++x)
            row[x] = source[x];
    }
}

static void console_restore_buffer(const zx_u32 *source) {
    if (!console_ready || !source) return;
    for (zx_u32 y = 0; y < console_height; ++y) {
        const zx_u32 *row = source + (zx_u64)y * console_width;
        volatile zx_u32 *destination =
            console_pixels + (zx_u64)y * console_stride;
        for (zx_u32 x = 0; x < console_width; ++x)
            destination[x] = row[x];
    }
}

static void console_save_screen(zx_console *console) {
    if (!console) return;
    console_save_buffer(console->screen);
}

static void console_restore_screen(zx_console *console) {
    if (!console) return;
    console_restore_buffer(console->screen);
}

static void console_save_user_screen(zx_console *console) {
    if (!console) return;
    console_save_buffer(console->user_screen);
}

static void console_restore_user_screen(zx_console *console) {
    if (!console) return;
    console_restore_buffer(console->user_screen);
}

static void console_scrollback_exit(void) {
    if (!console_ready || !active_console->scroll_active) return;
    console_restore_screen(active_console);
    active_console->scroll_offset = 0;
    active_console->scroll_active = 0;
}

static unsigned int console_history_rows(void) {
    zx_u32 bottom = prompt_y - 8;
    if (bottom <= CONSOLE_CONTENT_TOP) return 0;
    unsigned int rows = (bottom - CONSOLE_CONTENT_TOP) / 18;
    if (rows > ZX_CONSOLE_LINE_HISTORY) rows = ZX_CONSOLE_LINE_HISTORY;
    return rows;
}

static void console_history_render(void) {
    if (!console_ready) return;
    unsigned int rows = console_history_rows();
    if (rows == 0) return;
    fill_rect(console_pixels, console_stride, 0, CONSOLE_CONTENT_TOP,
              console_width, rows * 18, 0x00080d18);
    unsigned int count = active_console->line_count;
    unsigned int offset = active_console->scroll_offset;
    if (offset > count) offset = count;
    unsigned int end = count - offset;
    unsigned int start = end > rows ? end - rows : 0;
    unsigned int oldest = (active_console->line_next +
                           ZX_CONSOLE_LINE_HISTORY - count) %
                          ZX_CONSOLE_LINE_HISTORY;
    for (unsigned int row = 0; row < rows && start + row < end; ++row) {
        const zx_console_line *line =
            &active_console->lines[(oldest + start + row) %
                                   ZX_CONSOLE_LINE_HISTORY];
        zx_u32 y = CONSOLE_CONTENT_TOP + row * 18;
        draw_text(console_pixels, console_stride, 32, y, line->left, 2,
                  line->left_color);
        draw_text(console_pixels, console_stride, line->right_x, y,
                  line->right, 2, line->right_color);
    }
}

static void console_scrollback_enter(void) {
    if (!console_ready || active_console->scroll_active) return;
    unsigned int rows = console_history_rows();
    if (active_console->line_count <= rows || !active_console->screen) return;
    console_save_screen(active_console);
    active_console->scroll_active = 1;
    active_console->scroll_offset = 0;
    console_render_cell_snapshot();
}

static int console_scrollback_key(int ch) {
    if (ch == ZX_KEY_PAGEUP) {
        if (!active_console->scroll_active) {
            console_scrollback_enter();
            if (active_console->scroll_active) return 1;
        }
        if (!active_console->scroll_active) return 1;
        unsigned int rows = console_history_rows();
        if (rows == 0) rows = 1;
        active_console->scroll_offset += rows;
        unsigned int max_offset = active_console->line_count > rows ?
            active_console->line_count - rows : 0;
        if (active_console->scroll_offset > max_offset)
            active_console->scroll_offset = max_offset;
        console_history_render();
        return 1;
    }
    if (ch == ZX_KEY_PAGEDOWN) {
        if (!active_console->scroll_active) return 1;
        unsigned int rows = console_history_rows();
        if (rows == 0) rows = 1;
        if (active_console->scroll_offset > rows)
            active_console->scroll_offset -= rows;
        else
            active_console->scroll_offset = 0;
        if (active_console->scroll_offset == 0)
            console_scrollback_exit();
        else
            console_history_render();
        return 1;
    }
    if (active_console->scroll_active) console_scrollback_exit();
    return 0;
}

static void console_pause_foreground(zx_console *console, int stopped) {
    for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i) {
        zx_process *process = &processes[i];
        if (process->state == ZX_PROCESS_FREE || process->console != console ||
            !process->foreground)
            continue;
        process->stopped = stopped ? 1 : 0;
    }
}

static void console_kill_foreground_children(zx_console *console,
                                             zx_u32 keep_pid) {
    for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i) {
        zx_process *process = &processes[i];
        if (process->state == ZX_PROCESS_FREE ||
            process->state == ZX_PROCESS_ZOMBIE ||
            process->console != console || !process->foreground ||
            process->pid == keep_pid)
            continue;
        terminal_owner_cleanup(process->pid);
        net_tcp_close_owner(process->pid);
        process->stopped = 0;
        process->state = ZX_PROCESS_ZOMBIE;
    }
}

static void console_restore_kernel_shell(zx_console *console) {
    if (!console || !console->screen) return;
    if (console->graphics) {
        console->graphics->gfx_active = 0;
        console->graphics->line_active = 0;
        console->graphics->line_length = 0;
        console->graphics->input_editing = 0;
        console->graphics->input_len = 0;
        console->graphics->input_pos = 0;
        console->graphics->input_buffer[0] = '\0';
    }
    console->app_fullscreen = 0;
    console->foreground_pid = 0;
    console->user_shell_pid = 0;
    console->row = console->user_shell_row;
    console->scroll_offset = 0;
    console->scroll_active = 0;
    console_restore_screen(console);
    if (console == active_console) console_prompt();
}

static int console_take_pending_application(char path[64],
                                            char arguments[ZX_PROCESS_ARGS_MAX],
                                            unsigned int *arguments_length) {
    *arguments_length = 0;
    arguments[0] = '\0';
    if (pending_basic_path[0] != '\0') {
        *arguments_length = path_arguments(arguments, pending_basic_path);
        copy_kernel_string(path, 64, "/USR/BIN/BASIC.ELF");
        pending_basic_path[0] = '\0';
        return 1;
    }
    if (pending_spectrum_path[0] != '\0') {
        *arguments_length = path_arguments(arguments, pending_spectrum_path);
        copy_kernel_string(path, 64, "/USR/BIN/ZX48.ELF");
        pending_spectrum_path[0] = '\0';
        return 1;
    }
    if (pending_playwav_path[0] != '\0') {
        *arguments_length = path_arguments(arguments, pending_playwav_path);
        copy_kernel_string(path, 64, "/USR/BIN/PLAYWAV.ELF");
        pending_playwav_path[0] = '\0';
        return 1;
    }
    if (return_to_file_manager) {
        return_to_file_manager = 0;
        file_manager_restore_pending = 1;
        copy_kernel_string(path, 64, "/USR/BIN/ZXFM.ELF");
        return 1;
    }
    return 0;
}

static void console_service_foreground_app(void) {
    if (!console_ready || !active_console || !active_console->foreground_pid)
        return;
    zx_console *console = active_console;
    zx_process *process = process_find_pid(console->foreground_pid, 1);
    if (process && process->state != ZX_PROCESS_ZOMBIE &&
        process->state != ZX_PROCESS_FREE)
        return;
    int was_user_shell = console->user_shell_pid != 0;
    int was_faulted = console->foreground_faulted;
    console->foreground_faulted = 0;
    console_kill_foreground_children(console, console->foreground_pid);
    char next_path[64], next_arguments[ZX_PROCESS_ARGS_MAX];
    unsigned int next_arguments_length = 0;
    if (was_user_shell)
        clear_foreground_child_launch_state();
    if (!was_user_shell &&
        console_take_pending_application(next_path, next_arguments,
                                         &next_arguments_length)) {
        if (was_faulted)
            console_error("USER APP FAULTED - KERNEL RECOVERED");
        int clear_screen = console->app_fullscreen ||
            (console->graphics && console->graphics->gfx_active);
        if (console->graphics) {
            console->graphics->gfx_active = 0;
            console->graphics->line_active = 0;
            console->graphics->line_length = 0;
            console->graphics->input_editing = 0;
            console->graphics->input_len = 0;
            console->graphics->input_pos = 0;
            console->graphics->input_buffer[0] = '\0';
        }
        console->app_fullscreen = 0;
        if (clear_screen) console_clear_screen();
        console->foreground_pid = 0;
        console->user_shell_pid = 0;
        if (console_launch_foreground_process(next_path, next_arguments,
                                              next_arguments_length, 0))
            return;
    }
    console_restore_kernel_shell(console);
    if (was_faulted)
        console_error("USER APP FAULTED - KERNEL RECOVERED");
    if (was_user_shell) {
        debug_write("ZX Fusion: user shell exited on console ");
        char label[2] = {(char)('1' + (console - consoles)), '\0'};
        debug_write(label);
        debug_write("\r\n");
    }
}

static int console_switch_to(unsigned int index) {
    if (!console_ready || index >= ZX_CONSOLE_LIMIT) return -1;
    if (!active_console->foreground_pid && active_console->scroll_active)
        console_scrollback_exit();
    if (active_console == &consoles[index]) return 0;
    if (!active_console->screen || !consoles[index].screen) return -1;
    if (active_console->foreground_pid && !active_console->user_screen)
        return -1;
    if (consoles[index].foreground_pid && !consoles[index].user_screen)
        return -1;
    zx_console *old = active_console;
    zx_console *target = &consoles[index];
    if (old->foreground_pid) {
        console_save_user_screen(old);
        console_pause_foreground(old, 1);
    } else {
        if (old->foreground_pid != 0 || zx_gfx_active) return -1;
        console_save_screen(old);
    }
    active_console = target;
    if (target->foreground_pid) {
        console_restore_user_screen(target);
        console_pause_foreground(target, 0);
    } else if (!target->initialized) {
        target->row = CONSOLE_CONTENT_TOP;
        target->prompt_row = console_height - 48;
        console_clear();
        console_prompt();
        target->initialized = 1;
        console_timer_indicator(~0ULL);
    } else {
        console_restore_screen(target);
        console_refresh_input();
        console_timer_indicator(~0ULL);
    }
    debug_write("ZX Fusion: active console ");
    char label[2] = {(char)('1' + index), '\0'};
    debug_write(label);
    debug_write("\r\n");
    return 0;
}

static void console_setup_consoles(void) {
    if (!console_ready) return;
    zx_u64 bytes = (zx_u64)console_width * console_height * sizeof(zx_u32);
    unsigned int pages = (unsigned int)((bytes + 4095) / 4096);
    if (pages == 0) return;
    for (unsigned int i = 0; i < ZX_CONSOLE_LIMIT; ++i) {
        consoles[i].screen = (zx_u32 *)pmm_alloc_pages(pages);
        if (consoles[i].screen && i == 0) {
            console_save_screen(&consoles[0]);
            consoles[0].initialized = 1;
        }
    }
    if (!consoles[0].screen) {
        for (unsigned int i = 0; i < ZX_CONSOLE_LIMIT; ++i)
            consoles[i].screen = 0;
        debug_write("ZX Fusion: virtual console storage unavailable\r\n");
    }
    int user_screens_ready = 1;
    for (unsigned int i = 0; i < ZX_CONSOLE_LIMIT; ++i) {
        consoles[i].user_screen = (zx_u32 *)pmm_alloc_pages(pages);
        if (!consoles[i].user_screen) user_screens_ready = 0;
    }
    if (!user_screens_ready) {
        for (unsigned int i = 0; i < ZX_CONSOLE_LIMIT; ++i)
            consoles[i].user_screen = 0;
        debug_write("ZX Fusion: per-console shell screens unavailable\r\n");
    }
    unsigned int cell_pages = (unsigned int)(
        (32u * 24u * 18u * sizeof(unsigned short) + 4095u) / 4096u);
    unsigned char *cell_storage =
        (unsigned char *)pmm_alloc_pages(cell_pages * ZX_CONSOLE_LIMIT);
    if (!cell_storage) {
        debug_write("ZX Fusion: virtual console cell storage unavailable\r\n");
    } else {
        for (unsigned int i = 0; i < ZX_CONSOLE_LIMIT; ++i)
            consoles[i].cell_pixels =
                (unsigned short (*)[18])(cell_storage +
                    (zx_u64)i * cell_pages * 4096ULL);
    }
    unsigned int graphics_pages = (unsigned int)(
        (sizeof(zx_graphics) + 4095u) / 4096u);
    unsigned char *graphics_storage =
        (unsigned char *)pmm_alloc_pages(graphics_pages * ZX_CONSOLE_LIMIT);
    if (!graphics_storage) {
        debug_write("ZX Fusion: virtual console graphics storage unavailable\r\n");
    } else {
        for (unsigned int i = 0; i < ZX_CONSOLE_LIMIT; ++i) {
            zx_graphics *graphics =
                (zx_graphics *)(graphics_storage +
                    (zx_u64)i * graphics_pages * 4096ULL);
            consoles[i].graphics = graphics;
            graphics->ink = 7;
            graphics->cursor_color = 15;
            graphics->gfx_flash_phase = ~0ULL;
            graphics->cursor_blink_phase = ~0ULL;
            graphics->input_blink_phase = ~0ULL;
        }
    }
}

static void append_decimal(char *buffer, unsigned int *length, zx_u64 value) {
    char digits[21];
    unsigned int count = 0;
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value && count < sizeof(digits));
    while (count) buffer[(*length)++] = digits[--count];
}

static void append_text(char *buffer, unsigned int *length, const char *text) {
    while (*text) buffer[(*length)++] = *text++;
}

static void append_ipv4(char *buffer, unsigned int *length,
                        const unsigned char address[4]) {
    for (unsigned int i = 0; i < 4; ++i) {
        if (i != 0) buffer[(*length)++] = '.';
        append_decimal(buffer, length, address[i]);
    }
}

static void append_mac(char *buffer, unsigned int *length,
                       const unsigned char mac[6]) {
    static const char hex[] = "0123456789abcdef";
    for (unsigned int i = 0; i < 6; ++i) {
        buffer[(*length)++] = hex[mac[i] >> 4];
        buffer[(*length)++] = hex[mac[i] & 15];
        if (i != 5) buffer[(*length)++] = ':';
    }
}

static int normalize_path(const char *argument, char result[64]) {
    char combined[128];
    unsigned int length = 0;
    if (argument[0] == '/') {
        for (unsigned int i = 0; argument[i]; ++i) {
            if (length == sizeof(combined) - 1) return 0;
            combined[length++] = argument[i];
        }
    } else {
        for (unsigned int i = 0; current_directory[i] && length < sizeof(combined) - 1; ++i)
            combined[length++] = current_directory[i];
        if (length > 1 && length < sizeof(combined) - 1) combined[length++] = '/';
        for (unsigned int i = 0; argument[i]; ++i) {
            if (length == sizeof(combined) - 1) return 0;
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
        unsigned int part_length = i - start;
        if (part_length == 1 && combined[start] == '.') continue;
        if (part_length == 2 && combined[start] == '.' && combined[start + 1] == '.') {
            if (out > 1) {
                --out;
                while (out > 1 && result[out - 1] != '/') --out;
                if (out > 1) --out;
            }
            continue;
        }
        if (out > 1) {
            if (out >= 63) return 0;
            result[out++] = '/';
        }
        if (part_length > 63 - out) return 0;
        for (unsigned int j = 0; j < part_length; ++j)
            result[out++] = combined[start + j];
    }
    result[out] = '\0';
    return 1;
}

static int shell_command_prefix(const char *name) {
    unsigned int i = 0;
    while (name[i]) {
        char c = input_line[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c + ('a' - 'A'));
        if (c != name[i]) return 0;
        ++i;
    }
    return input_line[i] == '\0' || input_line[i] == ' ';
}

static int shell_word_is(const char *actual, const char *expected) {
    unsigned int i = 0;
    while (actual[i] && expected[i]) {
        char ch = actual[i];
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + ('a' - 'A'));
        if (ch != expected[i]) return 0;
        ++i;
    }
    return actual[i] == 0 && expected[i] == 0;
}

static int sshd_process_slot(void) {
    static const char name[] = "/USR/BIN/SSHD.ELF";
    for (unsigned int i = 0; i < ZX_PROCESS_LIMIT; ++i) {
        if (processes[i].state == ZX_PROCESS_FREE || processes[i].state == ZX_PROCESS_ZOMBIE)
            continue;
        unsigned int j = 0;
        while (j < sizeof(name) && processes[i].name[j] == name[j]) ++j;
        if (j == sizeof(name)) return (int)i;
    }
    return -1;
}

static int sshd_service_start(void) {
    if (sshd_process_slot() >= 0) return 1;
    static const char path[] = "/USR/BIN/SSHD.ELF";
    unsigned int slot;
    if (process_create(path, &slot, 0, 0, 0, 0, 0, 0, 0) < 0) return 0;
    console_ok("SSHD BACKGROUND SERVICE STARTED ON PORT 2322");
    return 1;
}

static void sshd_service_stop(void) {
    int slot = sshd_process_slot();
    if (slot < 0) {
        console_text("SSHD IS NOT RUNNING");
        return;
    }
    unsigned int pid = processes[slot].pid;
    terminal_owner_cleanup(pid);
    net_tcp_close_owner(pid);
    processes[slot].state = ZX_PROCESS_ZOMBIE;
    process_reap((unsigned int)slot);
    console_ok("SSHD STOPPED");
}

static int shell_parse_paths(const char *arguments, char first[64], char second[64]) {
    char *outputs[2] = {first, second};
    unsigned int count = 0;
    while (*arguments == ' ') ++arguments;
    while (*arguments && count < 2) {
        char quote = 0;
        unsigned int length = 0;
        if (*arguments == '"' || *arguments == '\'') quote = *arguments++;
        while (*arguments && ((quote && *arguments != quote) ||
                              (!quote && *arguments != ' '))) {
            if (length >= 63) return -1;
            outputs[count][length++] = *arguments++;
        }
        if (quote) {
            if (*arguments != quote) return -1;
            ++arguments;
        }
        if (length == 0) return -1;
        outputs[count][length] = '\0';
        ++count;
        if (*arguments && *arguments != ' ') return -1;
        while (*arguments == ' ') ++arguments;
    }
    return *arguments ? -1 : (int)count;
}

static int shell_parse_ipv4(const char *text, unsigned char address[4]) {
    for (unsigned int part = 0; part < 4; ++part) {
        if (*text < '0' || *text > '9') return 0;
        unsigned int value = 0, digits = 0;
        while (*text >= '0' && *text <= '9') {
            value = value * 10 + (unsigned int)(*text++ - '0');
            if (value > 255 || ++digits > 3) return 0;
        }
        address[part] = (unsigned char)value;
        if (part != 3) {
            if (*text++ != '.') return 0;
        } else if (*text != '\0') {
            return 0;
        }
    }
    return 1;
}

static int shell_parse_u32(const char *text, unsigned int *value) {
    if (!text || !*text) return 0;
    unsigned int result = 0;
    unsigned int digits = 0;
    while (*text) {
        if (*text < '0' || *text > '9') return 0;
        unsigned int digit = (unsigned int)(*text - '0');
        if (result > (0xffffffffu - digit) / 10u) return 0;
        result = result * 10u + digit;
        ++text;
        if (++digits > 10) return 0;
    }
    *value = result;
    return 1;
}

static int shell_copy_argument(const char *argument, char *result,
                               unsigned int capacity) {
    while (*argument == ' ' || *argument == '\t') ++argument;
    unsigned int length = 0;
    while (argument[length] && argument[length] != ' ' &&
           argument[length] != '\t') ++length;
    if (!length || length + 1u > capacity) return 0;
    for (unsigned int i = 0; i < length; ++i) result[i] = argument[i];
    result[length] = '\0';
    return 1;
}

static unsigned int shell_text_length(const char *text) {
    unsigned int length = 0;
    while (text[length]) ++length;
    return length;
}

static int shell_take_argument(const char **cursor, char *result,
                               unsigned int capacity) {
    const char *text = *cursor;
    while (*text == ' ' || *text == '\t') ++text;
    if (!*text) {
        *cursor = text;
        return 0;
    }
    char quote = 0;
    if (*text == '"' || *text == '\'') quote = *text++;
    unsigned int length = 0;
    while (*text && ((quote && *text != quote) ||
                     (!quote && *text != ' ' && *text != '\t'))) {
        if (length + 1u >= capacity) return -1;
        result[length++] = *text++;
    }
    if (quote && *text != quote) return -1;
    if (quote) ++text;
    if (!length) return -1;
    result[length] = '\0';
    if (*text && *text != ' ' && *text != '\t') return -1;
    *cursor = text;
    return 1;
}

static int shell_parse_run(const char *arguments, char *path,
                           unsigned int path_capacity, char *flat,
                           unsigned int flat_capacity,
                           unsigned int *flat_length) {
    const char *cursor = arguments;
    if (shell_take_argument(&cursor, path, path_capacity) != 1) return 0;
    unsigned int used = 0;
    int count = 0;
    for (;;) {
        char token[64];
        int result = shell_take_argument(&cursor, token, sizeof(token));
        if (result == 0) break;
        if (result < 0) return 0;
        unsigned int length = shell_text_length(token);
        if (used + length + 2u > flat_capacity) return 0;
        for (unsigned int i = 0; i < length; ++i) flat[used++] = token[i];
        flat[used++] = '\0';
        ++count;
    }
    if (!count) {
        *flat_length = 0;
        return 1;
    }
    if (used + 1u > flat_capacity) return 0;
    flat[used++] = '\0';
    *flat_length = used;
    return 1;
}

static int shell_launch_named(const char *arguments) {
    char path_argument[64], app_arguments[ZX_PROCESS_ARGS_MAX];
    unsigned int app_arguments_length = 0;
    if (!shell_parse_run(arguments, path_argument, sizeof(path_argument),
                         app_arguments, sizeof(app_arguments),
                         &app_arguments_length) || !path_argument[0])
        return 0;
    char candidate[64];
    if (!normalize_path(path_argument, candidate)) return 0;
    int has_slash = 0;
    for (unsigned int i = 0; path_argument[i]; ++i)
        if (path_argument[i] == '/') has_slash = 1;
    zx_u32 image_size = 0;
    if (has_slash) {
        if (!disk_ready ||
            !vfs_read_app(candidate, app_image, sizeof(app_image), &image_size))
            return 0;
        run_application(candidate,
                        app_arguments_length ? app_arguments : 0,
                        app_arguments_length);
        return 1;
    }
    if (disk_ready &&
        vfs_read_app(candidate, app_image, sizeof(app_image), &image_size)) {
        run_application(candidate,
                        app_arguments_length ? app_arguments : 0,
                        app_arguments_length);
        return 1;
    }
    static const char system_bin[] = "/USR/BIN/";
    char system_path[64];
    unsigned int length = sizeof(system_bin) - 1;
    for (unsigned int i = 0; i < length; ++i) system_path[i] = system_bin[i];
    unsigned int i = 0;
    while (path_argument[i] && length + 1 < sizeof(system_path))
        system_path[length++] = path_argument[i++];
    if (path_argument[i] != '\0') return 0;
    system_path[length] = '\0';
    if (!disk_ready ||
        !vfs_read_app(system_path, app_image, sizeof(app_image), &image_size))
        return 0;
    run_application(system_path,
                    app_arguments_length ? app_arguments : 0,
                    app_arguments_length);
    return 1;
}

static int shell_parse_ip_object(const char *arguments, char object[16]) {
    while (*arguments) {
        while (*arguments == ' ' || *arguments == '\t') ++arguments;
        if (!*arguments) break;
        const char *start = arguments;
        while (*arguments && *arguments != ' ' && *arguments != '\t')
            ++arguments;
        unsigned int length = (unsigned int)(arguments - start);
        if (start[0] == '-') continue;
        if (length == 0 || length >= 16) return 0;
        for (unsigned int i = 0; i < length; ++i) object[i] = start[i];
        object[length] = '\0';
        return 1;
    }
    return 0;
}

static void shell_ip_usage(void) {
    console_text("USAGE: IP [-C] A|L|R");
    console_text(" A / ADDR / ADDRESS  SHOW INTERFACE ADDRESS");
    console_text(" L / LINK            SHOW LINK/ETHER");
    console_text(" R / ROUTE           SHOW ROUTES");
}

static void shell_run_ip(void) {
    char object[16];
    if (!shell_parse_ip_object(input_line + 2, object)) {
        shell_ip_usage();
        return;
    }
    if (shell_word_is(object, "help") || shell_word_is(object, "?")) {
        shell_ip_usage();
        return;
    }
    int show_address = shell_word_is(object, "a") ||
                       shell_word_is(object, "addr") ||
                       shell_word_is(object, "address");
    int show_link = shell_word_is(object, "l") ||
                    shell_word_is(object, "link");
    int show_route = shell_word_is(object, "r") ||
                     shell_word_is(object, "route") ||
                     shell_word_is(object, "ro");
    if (!show_address && !show_link && !show_route) {
        shell_ip_usage();
        return;
    }
    if (!net_is_ready()) {
        console_error("NETWORK DEVICE IS NOT READY");
        return;
    }
    unsigned char ip[4], mask[4], gateway[4], mac[6];
    net_get_ip(ip);
    net_get_netmask(mask);
    net_get_gateway(gateway);
    net_get_mac(mac);
    unsigned int prefix = net_get_prefix();
    if (show_address || show_link) {
        console_text("1: eth0: <BROADCAST,MULTICAST,UP> mtu 1500");
        char line[160];
        unsigned int length = 0;
        append_text(line, &length, "    link/ether ");
        append_mac(line, &length, mac);
        append_text(line, &length, " brd ff:ff:ff:ff:ff:ff");
        line[length] = '\0';
        console_text(line);
    }
    if (show_address) {
        unsigned char broadcast[4];
        for (unsigned int i = 0; i < 4; ++i)
            broadcast[i] = (unsigned char)(ip[i] | (unsigned char)~mask[i]);
        char line[160];
        unsigned int length = 0;
        append_text(line, &length, "    inet ");
        append_ipv4(line, &length, ip);
        line[length++] = '/';
        append_decimal(line, &length, prefix);
        append_text(line, &length, " brd ");
        append_ipv4(line, &length, broadcast);
        append_text(line, &length, " scope global");
        if (net_dhcp_acquired()) append_text(line, &length, " dynamic");
        append_text(line, &length, " eth0");
        line[length] = '\0';
        console_text(line);
    }
    if (show_route) {
        int has_gateway = 0;
        for (unsigned int i = 0; i < 4; ++i)
            if (gateway[i]) has_gateway = 1;
        char line[160];
        unsigned int length;
        if (has_gateway) {
            length = 0;
            append_text(line, &length, "default via ");
            append_ipv4(line, &length, gateway);
            append_text(line, &length, " dev eth0");
            line[length] = '\0';
            console_text(line);
        }
        unsigned char network[4];
        for (unsigned int i = 0; i < 4; ++i)
            network[i] = (unsigned char)(ip[i] & mask[i]);
        length = 0;
        append_ipv4(line, &length, network);
        line[length++] = '/';
        append_decimal(line, &length, prefix);
        append_text(line, &length, " dev eth0 proto kernel scope link src ");
        append_ipv4(line, &length, ip);
        line[length] = '\0';
        console_text(line);
    }
}

static void run_command(void) {
    /* Completion appends a separator after a unique command/file.  Normalize
     * that editor-only whitespace before dispatch so `pw<Tab><Enter>` follows
     * the same command path as typing `pwd` directly. */
    while (input_length && (input_line[input_length - 1] == ' ' ||
                            input_line[input_length - 1] == '\t')) {
        input_line[--input_length] = '\0';
    }
    if (input_length == 0) return;
    if (input_length == 4 && input_line[0] == 'h' && input_line[1] == 'e' &&
        input_line[2] == 'l' && input_line[3] == 'p') {
        console_text("ZX FUSION COMMANDS");
        console_text("HELP  SHOW THIS LIST");
        console_text("LS    LIST CURRENT DIRECTORY");
        console_text("DF [PATH] SHOW FREE/TOTAL FAT16 SPACE");
        console_text("CAT FILE  SHOW A TEXT FILE");
        console_text("MKDIR PATH  CREATE DIRECTORY");
        console_text("RM PATH     DELETE FILE OR EMPTY DIR");
        console_text("CP SRC DST  COPY FILE");
        console_text("MV SRC DST  MOVE FILE");
        console_text("PWD   SHOW CURRENT DIRECTORY");
        console_text("CD    CHANGE DIRECTORY");
        console_text("BASIC START ZX FUSION BASIC");
        console_text("ZXFM  START TWO-PANEL FILE MANAGER");
        console_text("PLAYWAV [PATH] PLAY WAV/OGG/STC");
        console_text("SSHD  START TEMPORARY SSH SERVICE PLACEHOLDER");
        console_text("SHUTDOWN  POWER OFF VIA ACPI");
        console_text("REBOOT    RESTART VIA ACPI OR KEYBOARD CONTROLLER");
        console_text("RUN NAME [ARGS]  CURRENT DIRECTORY OR /USR/BIN");
        console_text("RUN PATH [ARGS]  START ELF BY PATH");
        console_text("RUN /USR/BIN/DRAW.ELF  GRAPHICS PAINT APP");
        console_text("ZX48  RUN ZX48.ELF");
        console_text("USHELL  START PER-CONSOLE USER SHELL");
        console_text("OTHER /USR/BIN NAME  RUN IT DIRECTLY WITH ARGS");
        console_text("CLEAR CLEAR THE SCREEN");
        console_text("CONSOLE N SWITCH TEXT CONSOLE 1-3");
        console_text("PGUP/PGDN SCROLL CONSOLE HISTORY");
        console_text("MEM   SHOW PHYSICAL MEMORY");
        console_text("UPTIME SHOW TIME SINCE BOOT");
        console_text("HOSTNAME SHOW SYSTEM NAME FROM /ETC/HOSTNAME");
        console_text("NET   SHOW ETHERNET DEVICE STATUS");
        console_text("IP [-C] A|L|R  SHOW ADDRESSES/LINKS/ROUTES");
        console_text("PING HOST|IPv4  SEND ICMP ECHO REQUEST");
    } else if (input_length == 5 && input_line[0] == 'c' && input_line[1] == 'l' &&
               input_line[2] == 'e' && input_line[3] == 'a' && input_line[4] == 'r') {
        console_clear();
    } else if (shell_command_prefix("console")) {
        const char *argument = input_line + 7;
        while (*argument == ' ') ++argument;
        if (argument[0] >= '1' &&
            argument[0] <= (char)('0' + ZX_CONSOLE_LIMIT) &&
            argument[1] == '\0') {
            if (console_switch_to((unsigned int)(argument[0] - '1')) < 0)
                console_error("CONSOLE UNAVAILABLE");
        } else {
            console_error("USAGE: CONSOLE 1-3");
        }
    } else if (input_length == 2 && input_line[0] == 'l' && input_line[1] == 's') {
        char names[ZX_SYS_DIR_MAX * 16];
        unsigned char directories[ZX_SYS_DIR_MAX];
        zx_u32 sizes[ZX_SYS_DIR_MAX];
        int count = disk_ready ? vfs_list_directory(current_directory, names,
                            directories, sizes, ZX_SYS_DIR_MAX) : -1;
        if (count < 0) {
            console_error("CANNOT READ CURRENT DIRECTORY");
        } else if (count == 0) {
            console_text("DIRECTORY IS EMPTY");
        } else {
            for (int i = 0; i < count; ++i) console_text(names + i * 16);
        }
    } else if (shell_command_prefix("df")) {
        const char *args = input_line + 2;
        while (*args == ' ') ++args;
        char path_argument[64], unused[64], path[64];
        int parsed = shell_parse_paths(args, path_argument, unused);
        if (parsed < 0 || parsed > 1) {
            console_error("USAGE: DF [PATH]");
        } else {
            int valid = parsed == 0 ?
                (normalize_path(current_directory, path) != 0) :
                (normalize_path(path_argument, path) != 0);
            zx_u32 free_bytes = 0, total_bytes = 0;
            if (!valid) {
                console_error("INVALID VOLUME PATH");
            } else if (!disk_ready || !vfs_get_space(path, &free_bytes, &total_bytes)) {
                console_error("CANNOT READ FAT16 SPACE");
            } else {
                char message[64] = "FREE BYTES: ";
                unsigned int length = 12;
                append_decimal(message, &length, free_bytes);
                const char suffix[] = " / TOTAL: ";
                for (unsigned int i = 0; i < sizeof(suffix) - 1; ++i)
                    message[length++] = suffix[i];
                append_decimal(message, &length, total_bytes);
                message[length] = '\0';
                console_text(message);
            }
        }
    } else if (input_length >= 3 && input_line[0] == 'c' && input_line[1] == 'a' &&
               input_line[2] == 't' && (input_length == 3 || input_line[3] == ' ')) {
        const char *argument = input_line + 3;
        while (*argument == ' ') ++argument;
        unsigned int argument_length = 0;
        while (argument[argument_length]) ++argument_length;
        if (argument_length >= 2 && argument[0] == '"' &&
            argument[argument_length - 1] == '"') {
            ++argument;
            argument_length -= 2;
        }
        if (argument_length == 0 || argument_length >= 64) {
            console_error("USAGE: CAT FILE");
        } else {
            char path_argument[64];
            for (unsigned int i = 0; i < argument_length; ++i)
                path_argument[i] = argument[i];
            path_argument[argument_length] = '\0';
            char path[64];
            zx_u32 file_size = 0;
            if (!disk_ready || !normalize_path(path_argument, path)) {
                console_error("INVALID FILE PATH");
            } else if (!vfs_read_file(path, shell_file_buffer,
                                        sizeof(shell_file_buffer), &file_size)) {
                console_error("FILE NOT FOUND OR TOO LARGE");
            } else {
                int text_file = 1;
                for (zx_u32 i = 0; i < file_size; ++i) {
                    unsigned char c = shell_file_buffer[i];
                    if (c == 0 || (c < 32 && c != '\n' && c != '\r' && c != '\t')) {
                        text_file = 0;
                        break;
                    }
                }
                if (!text_file) {
                    console_error("BINARY FILE - CANNOT DISPLAY");
                } else if (file_size == 0) {
                    console_text("FILE IS EMPTY");
                } else {
                    char line[128];
                    unsigned int line_length = 0;
                    for (zx_u32 i = 0; i < file_size; ++i) {
                        unsigned char c = shell_file_buffer[i];
                        if (c == '\r') continue;
                        if (c == '\t') c = ' ';
                        if (c == '\n') {
                            line[line_length] = '\0';
                            console_text(line);
                            line_length = 0;
                        } else {
                            line[line_length++] = (char)c;
                            if (line_length == sizeof(line) - 1) {
                                line[line_length] = '\0';
                                console_text(line);
                                line_length = 0;
                            }
                        }
                    }
                    if (line_length != 0) {
                        line[line_length] = '\0';
                        console_text(line);
                    }
                }
            }
        }
    } else if (shell_command_prefix("mkdir") || shell_command_prefix("rm") ||
               shell_command_prefix("cp") || shell_command_prefix("mv")) {
        int is_mkdir = shell_command_prefix("mkdir");
        int is_rm = shell_command_prefix("rm");
        int is_copy = shell_command_prefix("cp");
        const char *args = input_line;
        while (*args && *args != ' ') ++args;
        while (*args == ' ') ++args;
        char first[64], second[64], source[64], destination[64];
        int parsed = shell_parse_paths(args, first, second);
        int expected = (is_copy || shell_command_prefix("mv")) ? 2 : 1;
        if (parsed != expected) {
            console_error(expected == 2 ? "USAGE: CP SOURCE DESTINATION" :
                                           "USAGE: MKDIR PATH OR RM PATH");
        } else if (!normalize_path(first, source) ||
                   (expected == 2 && !normalize_path(second, destination))) {
            console_error("INVALID FILE PATH");
        } else {
            int success = is_mkdir ? vfs_create_directory(source) :
                          is_rm ? vfs_delete_path(source) :
                          is_copy ? vfs_copy_file_overwrite(source, destination) :
                                    vfs_move_file_overwrite(source, destination);
            if (success) console_ok(is_mkdir ? "DIRECTORY CREATED" :
                                    is_rm ? "PATH DELETED" :
                                    is_copy ? "FILE COPIED" : "FILE MOVED");
            else console_error(is_mkdir ? "MKDIR FAILED - DISK IS READ ONLY OR NAME EXISTS" :
                               is_rm ? "RM FAILED - DISK IS READ ONLY OR DIR NOT EMPTY" :
                               is_copy ? "COPY FAILED - CHECK PATH OR DISK SPACE" :
                                         "MOVE FAILED - BOOT DISK FILES ONLY");
        }
    } else if (shell_command_prefix("ip")) {
        shell_run_ip();
    } else if (shell_command_prefix("ping")) {
        char hostname[254];
        if (!shell_copy_argument(input_line + 4, hostname, sizeof(hostname))) {
            console_error("USAGE: PING HOST|A.B.C.D");
        } else if (!net_is_ready()) {
            console_error("NETWORK DEVICE IS NOT READY");
        } else {
            unsigned char address[4];
            if (!shell_parse_ipv4(hostname, address) &&
                !net_dns_resolve((const unsigned char *)hostname,
                                 shell_text_length(hostname), address)) {
                console_error("PING FAILED - UNKNOWN HOST");
            } else {
                char banner[320];
                unsigned int banner_length = 0;
                append_text(banner, &banner_length, "PING ");
                append_text(banner, &banner_length, hostname);
                append_text(banner, &banner_length, " (");
                append_ipv4(banner, &banner_length, address);
                append_text(banner, &banner_length, ")");
                banner[banner_length] = '\0';
                console_text(banner);
                zx_u64 elapsed = 0;
                if (net_ping(address, &elapsed)) {
                    if (elapsed == 0) {
                        console_ok("PING REPLY RTT: <10 MS");
                    } else {
                        char message[64] = "PING REPLY RTT MS: ";
                        unsigned int length = 19;
                        append_decimal(message, &length, elapsed * 10);
                        message[length] = '\0';
                        console_ok(message);
                    }
                } else {
                    console_error("PING FAILED - NO ARP OR ICMP REPLY");
                }
            }
        }
    } else if (input_length == 3 && input_line[0] == 'n' && input_line[1] == 'e' &&
               input_line[2] == 't') {
        if (!net_is_ready()) {
            console_error("NO SUPPORTED ETHERNET DEVICE");
        } else {
            static const char hex[] = "0123456789ABCDEF";
            unsigned char mac[6];
            char message[] = "E1000 MAC: 00:00:00:00:00:00";
            net_get_mac(mac);
            unsigned int offset = 11;
            for (unsigned int i = 0; i < 6; ++i) {
                message[offset++] = hex[mac[i] >> 4];
                message[offset++] = hex[mac[i] & 15];
                if (i != 5) ++offset;
            }
            console_text(message);
            unsigned char ip[4], mask[4], gateway[4], dns[4];
            net_get_ip(ip);
            net_get_netmask(mask);
            net_get_gateway(gateway);
            net_get_dns(dns);
            char config[160];
            unsigned int config_length = 0;
            append_text(config, &config_length, "IP: ");
            append_ipv4(config, &config_length, ip);
            append_text(config, &config_length, "  MASK: ");
            append_ipv4(config, &config_length, mask);
            append_text(config, &config_length, "  GATEWAY: ");
            append_ipv4(config, &config_length, gateway);
            append_text(config, &config_length, "  DNS: ");
            append_ipv4(config, &config_length, dns);
            append_text(config, &config_length,
                        net_dhcp_acquired() ? "  DHCP" : "  STATIC");
            config[config_length] = '\0';
            console_text(config);
        }
    } else if ((input_length == 8 && input_line[0] == 'h' && input_line[1] == 'o' &&
                input_line[2] == 's' && input_line[3] == 't' && input_line[4] == 'n' &&
                input_line[5] == 'a' && input_line[6] == 'm' && input_line[7] == 'e') ||
               (input_length == 8 && input_line[0] == 'H' && input_line[1] == 'O' &&
                input_line[2] == 'S' && input_line[3] == 'T' && input_line[4] == 'N' &&
                input_line[5] == 'A' && input_line[6] == 'M' && input_line[7] == 'E')) {
        zx_u32 size = 0;
        if (!disk_ready || !vfs_read_file("/ETC/HOSTNAME", shell_file_buffer,
                                             sizeof(shell_file_buffer) - 1, &size) || size == 0) {
            console_error("CANNOT READ /ETC/HOSTNAME");
        } else {
            while (size && (shell_file_buffer[size - 1] == '\n' ||
                            shell_file_buffer[size - 1] == '\r')) --size;
            shell_file_buffer[size] = '\0';
            console_text((const char *)shell_file_buffer);
        }
    } else if (input_length == 3 && input_line[0] == 'p' && input_line[1] == 'w' &&
               input_line[2] == 'd') {
        console_text(current_directory);
    } else if (input_length >= 2 && input_line[0] == 'c' && input_line[1] == 'd' &&
               (input_length == 2 || input_line[2] == ' ')) {
        const char *argument = input_line + 2;
        while (*argument == ' ') ++argument;
        char candidate[64];
        int path_valid = 1;
        if (*argument == '\0') {
            candidate[0] = '/';
            candidate[1] = '\0';
        } else {
            path_valid = normalize_path(argument, candidate);
        }
        if (path_valid) {
            if (disk_ready && vfs_directory_exists(candidate)) {
                unsigned int i = 0;
                do { current_directory[i] = candidate[i]; } while (candidate[i++]);
            } else {
                console_error("DIRECTORY NOT FOUND");
            }
        } else {
            console_error("INVALID DIRECTORY PATH");
        }
    } else if ((input_length == 5 && input_line[0] == 'b' && input_line[1] == 'a' &&
                input_line[2] == 's' && input_line[3] == 'i' && input_line[4] == 'c') ||
               (input_length == 5 && input_line[0] == 'B' && input_line[1] == 'A' &&
                input_line[2] == 'S' && input_line[3] == 'I' && input_line[4] == 'C')) {
        run_application("/USR/BIN/BASIC.ELF", 0, 0);
    } else if ((input_length == 4 && input_line[0] == 'z' && input_line[1] == 'x' &&
                input_line[2] == 'f' && input_line[3] == 'm') ||
               (input_length == 4 && input_line[0] == 'Z' && input_line[1] == 'X' &&
                input_line[2] == 'F' && input_line[3] == 'M')) {
        run_application("/USR/BIN/ZXFM.ELF", 0, 0);
    } else if ((input_length >= 7 && input_line[0] == 'p' && input_line[1] == 'l' &&
                input_line[2] == 'a' && input_line[3] == 'y' && input_line[4] == 'w' &&
                input_line[5] == 'a' && input_line[6] == 'v' &&
                (input_length == 7 || input_line[7] == ' ')) ||
               (input_length >= 7 && input_line[0] == 'P' && input_line[1] == 'L' &&
                input_line[2] == 'A' && input_line[3] == 'Y' && input_line[4] == 'W' &&
                input_line[5] == 'A' && input_line[6] == 'V' &&
                (input_length == 7 || input_line[7] == ' '))) {
        const char *argument = input_line + 7;
        while (*argument == ' ') ++argument;
        char first[64], unused[64];
        int parsed = shell_parse_paths(argument, first, unused);
        if (parsed < 0 || parsed > 1) {
            console_error("USAGE: PLAYWAV [PATH]");
        } else if (parsed == 0) {
            run_application("/USR/BIN/PLAYWAV.ELF", 0, 0);
        } else {
            char candidate[64];
            if (!normalize_path(first, candidate)) {
                console_error("INVALID FILE PATH");
            } else {
                char playwav_arguments[ZX_PROCESS_ARGS_MAX];
                unsigned int length =
                    path_arguments(playwav_arguments, candidate);
                run_application("/USR/BIN/PLAYWAV.ELF",
                                playwav_arguments, length);
            }
        }
    } else if (shell_command_prefix("shutdown") ||
               shell_command_prefix("poweroff")) {
        if (acpi_poweroff()) console_text("POWERING OFF");
        else console_error("ACPI POWEROFF UNAVAILABLE OR FAILED");
    } else if (shell_command_prefix("reboot")) {
        if (acpi_reboot()) console_text("REBOOT REQUESTED");
        else console_error("REBOOT FAILED");
    } else if (shell_command_prefix("sshd")) {
        const char *action = input_line + 4;
        while (*action == ' ') ++action;
        if (*action == 0 || shell_word_is(action, "status")) {
            console_text(sshd_process_slot() >= 0 ?
                         "SSHD RUNNING ON PORT 2322" : "SSHD IS NOT RUNNING");
        } else if (shell_word_is(action, "start")) {
            if (sshd_service_start()) console_text("SSHD READY");
            else console_error("SSHD START FAILED");
        } else if (shell_word_is(action, "stop")) {
            sshd_service_stop();
        } else if (shell_word_is(action, "restart")) {
            if (sshd_process_slot() >= 0) sshd_service_stop();
            if (!sshd_service_start()) console_error("SSHD RESTART FAILED");
        } else {
            console_text("USAGE: SSHD [STATUS|START|STOP|RESTART]");
        }
    } else if (input_length >= 3 && input_line[0] == 'r' && input_line[1] == 'u' &&
               input_line[2] == 'n' && (input_length == 3 || input_line[3] == ' ')) {
        const char *argument = input_line + 3;
        while (*argument == ' ') ++argument;
        if (*argument == '\0') {
            run_application("/USR/BIN/HELLO.ELF", 0, 0);
        } else {
            char path_argument[64];
            char app_arguments[ZX_PROCESS_ARGS_MAX];
            unsigned int app_arguments_length = 0;
            if (!shell_parse_run(argument, path_argument, sizeof(path_argument),
                                 app_arguments, sizeof(app_arguments),
                                 &app_arguments_length)) {
                console_error("USAGE: RUN [APPLICATION] [ARGS]");
            } else {
                char candidate[64];
                if (!normalize_path(path_argument, candidate)) {
                    console_error("INVALID APPLICATION PATH");
                } else {
                    int has_slash = 0;
                    for (unsigned int i = 0; path_argument[i]; ++i)
                        if (path_argument[i] == '/') has_slash = 1;
                    if (!has_slash) {
                        zx_u32 image_size = 0;
                        if (!disk_ready || !vfs_read_app(candidate, app_image,
                                                           sizeof(app_image), &image_size)) {
                            static const char system_bin[] = "/USR/BIN/";
                            char system_path[64];
                            unsigned int length = sizeof(system_bin) - 1;
                            for (unsigned int i = 0; i < length; ++i) system_path[i] = system_bin[i];
                            unsigned int i = 0;
                            while (path_argument[i] && length + 1 < sizeof(system_path))
                                system_path[length++] = path_argument[i++];
                            if (path_argument[i] != '\0') {
                                console_error("APPLICATION NAME TOO LONG");
                            } else {
                                system_path[length] = '\0';
                                run_application(system_path,
                                                app_arguments_length ? app_arguments : 0,
                                                app_arguments_length);
                            }
                        } else {
                            run_application(candidate,
                                            app_arguments_length ? app_arguments : 0,
                                            app_arguments_length);
                        }
                    } else {
                        run_application(candidate,
                                        app_arguments_length ? app_arguments : 0,
                                        app_arguments_length);
                    }
                }
            }
        }
    } else if (input_length == 3 && input_line[0] == 'm' && input_line[1] == 'e' &&
               input_line[2] == 'm') {
        char message[64] = "FREE PAGES: ";
        unsigned int length = 12;
        append_decimal(message, &length, pmm_free_pages());
        const char suffix[] = " / TOTAL: ";
        for (unsigned int i = 0; i < sizeof(suffix) - 1; ++i) message[length++] = suffix[i];
        append_decimal(message, &length, pmm_total_pages());
        message[length] = '\0';
        console_text(message);
    } else if (input_length == 6 && input_line[0] == 'u' && input_line[1] == 'p' &&
               input_line[2] == 't' && input_line[3] == 'i' && input_line[4] == 'm' &&
               input_line[5] == 'e') {
        char message[48] = "UPTIME SECONDS: ";
        unsigned int length = 16;
        append_decimal(message, &length, timer_ticks() / 100);
        message[length] = '\0';
        console_text(message);
    } else if (!shell_launch_named(input_line)) {
        console_text("UNKNOWN COMMAND - TYPE HELP");
    }
}

static void console_record_command(void) {
    if (input_length == 0) return;
    if (console_y + 18 > prompt_y - 8) console_scroll();
    draw_text(console_pixels, console_stride, 32, console_y, "ZX> ", 2, 0x0000d8ff);
    draw_text(console_pixels, console_stride, 32 + 4 * 12, console_y,
              input_line, 2, 0x00c5d3df);
    console_history_record("ZX> ", input_line, 32 + 4 * 12, 0x0000d8ff,
                           0x00c5d3df);
    console_y += 18;
}

static void console_timer_indicator(zx_u64 phase) {
    static zx_u64 previous_phase = ~0ULL;
    if (!console_ready || phase == previous_phase) return;
    previous_phase = phase;
    zx_u32 y = console_height - 24;
    draw_text(console_pixels, console_stride, 32, y, "SYSTEM TIMER 100 HZ", 1, 0x0000d8ff);
    fill_rect(console_pixels, console_stride, console_width - 32, y, 10, 10,
              (phase & 1) ? 0x00304050 : 0x0000e890);
}

static int keyboard_translate_scancode(unsigned char scan) {
    return keyboard_translate_event(scan, 0);
}

static int keyboard_translate_event(unsigned char scan, unsigned char *pressed) {
    static int left_shift_down;
    static int right_shift_down;
    static int left_ctrl_down;
    static int right_ctrl_down;
    static int caps_key_down;
    static int caps_lock;
    static int extended_prefix;
    static const char keys[128] = {
        [0x02]='1',[0x03]='2',[0x04]='3',[0x05]='4',[0x06]='5',
        [0x07]='6',[0x08]='7',[0x09]='8',[0x0a]='9',[0x0b]='0',
        [0x0c]='-',[0x0d]='=',[0x1a]='[',[0x1b]=']',
        [0x10]='q',[0x11]='w',[0x12]='e',[0x13]='r',[0x14]='t',
        [0x15]='y',[0x16]='u',[0x17]='i',[0x18]='o',[0x19]='p',
        [0x27]=';',[0x28]='\'',[0x29]='`',[0x2b]='\\',
        [0x1e]='a',[0x1f]='s',[0x20]='d',[0x21]='f',[0x22]='g',
        [0x23]='h',[0x24]='j',[0x25]='k',[0x26]='l',
        [0x2c]='z',[0x2d]='x',[0x2e]='c',[0x2f]='v',[0x30]='b',
        [0x31]='n',[0x32]='m',[0x33]=',',[0x34]='.',[0x35]='/',[0x39]=' '
    };
    static const char shifted_keys[128] = {
        [0x02]='!',[0x03]='@',[0x04]='#',[0x05]='$',[0x06]='%',
        [0x07]='^',[0x08]='&',[0x09]='*',[0x0a]='(',[0x0b]=')',
        [0x0c]='_',[0x0d]='+',[0x1a]='{',[0x1b]='}',
        [0x27]=':',[0x28]='"',[0x29]='~',[0x2b]='|',
        [0x33]='<',[0x34]='>',[0x35]='?'
    };
    static const char keypad_digits[128] = {
        [0x47]='7', [0x48]='8', [0x49]='9', [0x4b]='4', [0x4c]='5',
        [0x4d]='6', [0x4f]='1', [0x50]='2', [0x51]='3', [0x52]='0',
        [0x4a]='-', [0x4e]='+', [0x53]='.'
    };
    if (scan == 0xe0) { extended_prefix = 1; return '\0'; }
    unsigned char code = scan & 0x7f;
    int released = (scan & 0x80) != 0;
    int extended = extended_prefix;
    extended_prefix = 0;
    unsigned int key_index = code | (extended ? 0x80u : 0u);
    if (pressed && !released && !keyboard_held[key_index])
        pressed[key_index >> 3] |= (unsigned char)(1u << (key_index & 7u));
    if (code == 0x1d) {
        if (extended) right_ctrl_down = !released;
        else left_ctrl_down = !released;
        keyboard_held[key_index] = !released;
        return '\0';
    }
    if (extended) {
        if (released) {
            keyboard_held[key_index] = 0;
            keyboard_held_character[key_index] = 0;
            return '\0';
        }
        int shift = left_shift_down || right_shift_down;
        int key = '\0';
        if (code == 0x1c) key = '\n';
        else if (code == 0x35) key = '/';
        else if (code == 0x48) key = shift ? ZX_KEY_SHIFT_UP : ZX_KEY_UP;
        else if (code == 0x50) key = shift ? ZX_KEY_SHIFT_DOWN : ZX_KEY_DOWN;
        else if (code == 0x4b) key = shift ? ZX_KEY_SHIFT_LEFT : ZX_KEY_LEFT;
        else if (code == 0x4d) key = shift ? ZX_KEY_SHIFT_RIGHT : ZX_KEY_RIGHT;
        else if (code == 0x47) key = ZX_KEY_HOME;
        else if (code == 0x4f) key = ZX_KEY_END;
        else if (code == 0x52)
            key = (left_ctrl_down || right_ctrl_down) ? ZX_KEY_COPY :
                  shift ? ZX_KEY_PASTE : ZX_KEY_INSERT;
        else if (code == 0x49) key = ZX_KEY_PAGEUP;
        else if (code == 0x51) key = ZX_KEY_PAGEDOWN;
        else if (code == 0x53) key = shift ? ZX_KEY_CUT : ZX_KEY_DELETE;
        keyboard_held[key_index] = 1;
        keyboard_held_character[key_index] = (unsigned char)(
            code == 0x48 ? '7' : code == 0x50 ? '6' :
            code == 0x4b ? '5' : code == 0x4d ? '8' :
            code == 0x1c ? '\n' :
            key >= 32 && key <= 126 ? key : 0);
        return key;
    }
    if (code == 0x2a || code == 0x36) {
        if (code == 0x2a) left_shift_down = !released;
        else right_shift_down = !released;
        keyboard_held[key_index] = !released;
        return '\0';
    }
    if (code == 0x3a) {
        /* Typematic repeats must not toggle Caps Lock while it is held. */
        if (released) caps_key_down = 0;
        else if (!caps_key_down) {
            caps_key_down = 1;
            caps_lock = !caps_lock;
        }
        return '\0';
    }
    if (released) {
        keyboard_held[key_index] = 0;
        keyboard_held_character[key_index] = 0;
        return '\0';
    }
    keyboard_held[key_index] = 1;
    if (code == 0x3c) return ZX_KEY_F2;
    if (code == 0x3d) return ZX_KEY_F3;
    if (code == 0x3e) return ZX_KEY_F4;
    if (code == 0x3f) return ZX_KEY_F5;
    if (code == 0x40) return ZX_KEY_F6;
    if (code == 0x41) return ZX_KEY_F7;
    if (code == 0x42) return ZX_KEY_F8;
    if (code == 0x43) return ZX_KEY_F9;
    if (code == 0x44) return ZX_KEY_F10;
    if ((left_ctrl_down || right_ctrl_down) && code == 0x2e)
        return ZX_KEY_BREAK; /* Ctrl+C */
    if ((left_ctrl_down || right_ctrl_down) && code == 0x2c)
        return 26; /* Ctrl+Z */
    if ((left_ctrl_down || right_ctrl_down) && code == 0x15)
        return 25; /* Ctrl+Y */
    int shift_down = left_shift_down || right_shift_down;
    if (shift_down) {
        if (code == 0x06) { keyboard_held_character[key_index] = '5'; return ZX_KEY_LEFT; }
        if (code == 0x07) { keyboard_held_character[key_index] = '6'; return ZX_KEY_DOWN; }
        if (code == 0x08) { keyboard_held_character[key_index] = '7'; return ZX_KEY_UP; }
        if (code == 0x09) { keyboard_held_character[key_index] = '8'; return ZX_KEY_RIGHT; }
    }
    if (code == 0x01) return ZX_KEY_ESCAPE;
    if (code == 0x0f) {
        keyboard_held_character[key_index] = '\t';
        return '\t';
    }
    if (code == 0x0e) {
        keyboard_held_character[key_index] = '\b';
        return '\b';
    }
    if (code == 0x1c) {
        keyboard_held_character[key_index] = '\n';
        return '\n';
    }

    char ch = keypad_digits[code];
    if (ch == '\0') ch = shift_down ? shifted_keys[code] : keys[code];
    if (shift_down && ch == '\0') ch = keys[code];
    if (ch >= 'a' && ch <= 'z' && (shift_down != caps_lock))
        ch = (char)(ch - 'a' + 'A');
    if (ch >= 32 && ch <= 126) {
        keyboard_held_character[key_index] = (unsigned char)ch;
    }
    return ch;
}

static int keyboard_current_character(void) {
    /* A Spectrum INKEY$ scan does not require the keyboard to be idle apart
     * from one key: games commonly hold a direction and a fire key together.
     * Resolve simultaneous PC keys in a stable scan-code order and skip
     * modifiers/non-character keys. */
    for (unsigned int i = 0; i < 256; ++i) {
        if (!keyboard_held[i]) continue;
        int character = keyboard_held_character[i];
        if (character != 0) return character;
    }
    return 0;
}

/* Expose host game controls without embedding a guest joystick port in the
 * kernel. Compatibility processes decide how to map these five controls. */
static unsigned int host_game_controls(void) {
    unsigned char scan;
    while (keyboard_pop_scancode(&scan)) {
        if (keyboard_translate_scancode(scan) == ZX_KEY_BREAK)
            keyboard_break_pending = 1;
    }
    unsigned int result = 0;
    if (keyboard_held[0xcdu] || keyboard_held[0x4du]) result |= ZX_GAME_RIGHT;
    if (keyboard_held[0xcbu] || keyboard_held[0x4bu]) result |= ZX_GAME_LEFT;
    if (keyboard_held[0xd0u] || keyboard_held[0x50u]) result |= ZX_GAME_DOWN;
    if (keyboard_held[0xc8u] || keyboard_held[0x48u]) result |= ZX_GAME_UP;
    if (keyboard_held[0x39u] || keyboard_held[0x9du] ||
        keyboard_held[0x52u]) result |= ZX_GAME_FIRE;
    return result;
}

/* Spectrum ULA keyboard: a low address line A8..A15 selects each five-key
 * half-row. Bit 6 is the idle EAR input; keyboard columns are active low. */
static unsigned int spectrum_keyboard_in(unsigned int port) {
    static const unsigned char keys[8][5] = {
        {0x2a, 0x2c, 0x2d, 0x2e, 0x2f}, /* CAPS, Z X C V */
        {0x1e, 0x1f, 0x20, 0x21, 0x22}, /* A S D F G */
        {0x10, 0x11, 0x12, 0x13, 0x14}, /* Q W E R T */
        {0x02, 0x03, 0x04, 0x05, 0x06}, /* 1 2 3 4 5 */
        {0x0b, 0x0a, 0x09, 0x08, 0x07}, /* 0 9 8 7 6 */
        {0x19, 0x18, 0x17, 0x16, 0x15}, /* P O I U Y */
        {0x1c, 0x26, 0x25, 0x24, 0x23}, /* ENTER L K J H */
        {0x39, 0x1d, 0x32, 0x31, 0x30}  /* SPACE SYM M N B */
    };
    unsigned char scan;
    while (keyboard_pop_scancode(&scan)) {
        if (keyboard_translate_scancode(scan) == ZX_KEY_BREAK)
            keyboard_break_pending = 1;
    }
    if (port & 1u) return 255u;
    unsigned int result = 0xbfu;
    for (unsigned int row = 0; row < 8; ++row) {
        if (port & (0x100u << row)) continue;
        for (unsigned int column = 0; column < 5; ++column) {
            unsigned int code = keys[row][column];
            int held = keyboard_held[code];
            if (row == 0 && column == 0) held |= keyboard_held[0x36];
            if (row == 7 && column == 1) held |= keyboard_held[0x9d];
            if (held) result &= ~(1u << column);
        }
    }
    return result;
}

typedef struct {
    char common[64];
    unsigned int common_length;
    unsigned int matches;
    int only_directory;
    int have_match;
} shell_completion;

static char shell_lower(char value) {
    if (value >= 'A' && value <= 'Z') return (char)(value - 'A' + 'a');
    return value;
}

static void shell_consider_completion(shell_completion *state, const char *name,
                                      int is_directory, const char *prefix,
                                      unsigned int prefix_length) {
    unsigned int i = 0;
    while (i < prefix_length && name[i] &&
           shell_lower(name[i]) == shell_lower(prefix[i])) ++i;
    if (i != prefix_length) return;

    char candidate[64];
    unsigned int length = 0;
    while (name[length] && length < sizeof(candidate) - 2) {
        candidate[length] = name[length];
        ++length;
    }
    if (is_directory && length < sizeof(candidate) - 1) candidate[length++] = '/';
    candidate[length] = '\0';

    if (!state->have_match) {
        state->have_match = 1;
        state->common_length = length;
        for (i = 0; i <= length; ++i) state->common[i] = candidate[i];
        state->only_directory = is_directory;
    } else {
        unsigned int common = 0;
        while (common < state->common_length && common < length &&
               shell_lower(state->common[common]) == shell_lower(candidate[common]))
            ++common;
        state->common_length = common;
        state->common[common] = '\0';
    }
    ++state->matches;
}

static void shell_complete_input(void) {
    static const char *commands[] = {
        "help", "clear", "ls", "df", "cat", "mkdir", "rm", "cp", "mv",
        "pwd", "cd", "basic", "zxfm", "sshd", "run", "mem", "uptime", "hostname", "net", "ip", "ping",
        "shutdown", "poweroff", "reboot"
    };
    unsigned int token_start = input_cursor;
    while (token_start && input_line[token_start - 1] != ' ') --token_start;
    unsigned int prefix_length = input_cursor - token_start;
    unsigned int name_start = 0;
    char prefix[96];
    for (unsigned int i = 0; i < prefix_length; ++i)
        prefix[i] = input_line[token_start + i];
    prefix[prefix_length] = '\0';

    shell_completion state = {{0}, 0, 0, 0, 0};
    if (token_start == 0) {
        for (unsigned int i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i)
            shell_consider_completion(&state, commands[i], 0, prefix, prefix_length);
    }

    if (disk_ready && token_start != 0) {
        char directory_part[96];
        unsigned int slash = prefix_length;
        while (slash && prefix[slash - 1] != '/') --slash;
        name_start = slash;
        char name_prefix[96];
        for (unsigned int i = name_start; i < prefix_length; ++i)
            name_prefix[i - name_start] = prefix[i];
        name_prefix[prefix_length - name_start] = '\0';

        if (slash == 0) {
            int run_argument = token_start == 4 &&
                shell_lower(input_line[0]) == 'r' &&
                shell_lower(input_line[1]) == 'u' &&
                shell_lower(input_line[2]) == 'n' && input_line[3] == ' ';
            if (run_argument) {
                directory_part[0] = '/';
                directory_part[1] = 'U';
                directory_part[2] = 'S';
                directory_part[3] = 'R';
                directory_part[4] = '/';
                directory_part[5] = 'B';
                directory_part[6] = 'I';
                directory_part[7] = 'N';
                directory_part[8] = '\0';
            } else {
                unsigned int n = 0;
                while (current_directory[n] && n < sizeof(directory_part) - 1) {
                    directory_part[n] = current_directory[n];
                    ++n;
                }
                directory_part[n] = '\0';
            }
        } else {
            unsigned int parent_length = slash;
            if (parent_length > 1 && prefix[parent_length - 1] == '/') --parent_length;
            for (unsigned int i = 0; i < parent_length; ++i)
                directory_part[i] = prefix[i];
            directory_part[parent_length] = '\0';
            if (directory_part[0] != '/') {
                char relative[96];
                unsigned int n = 0;
                while (directory_part[n] && n < sizeof(relative) - 1) {
                    relative[n] = directory_part[n];
                    ++n;
                }
                relative[n] = '\0';
                n = 0;
                while (current_directory[n] && n < sizeof(directory_part) - 1) {
                    directory_part[n] = current_directory[n];
                    ++n;
                }
                if (n > 1 && n < sizeof(directory_part) - 1)
                    directory_part[n++] = '/';
                for (unsigned int i = 0; relative[i] && n < sizeof(directory_part) - 1; ++i)
                    directory_part[n++] = relative[i];
                directory_part[n] = '\0';
            }
        }

        char resolved[64];
        if (normalize_path(directory_part, resolved)) {
            char names[ZX_SYS_DIR_MAX * 16];
            unsigned char directories[ZX_SYS_DIR_MAX];
            zx_u32 sizes[ZX_SYS_DIR_MAX];
            int count = vfs_list_directory(resolved, names, directories, sizes,
                                             ZX_SYS_DIR_MAX);
            if (count > 0) {
                for (int i = 0; i < count; ++i)
                    shell_consider_completion(&state, names + i * 16,
                                              directories[i] != 0, name_prefix,
                                              prefix_length - name_start);
            }
        }
    }

    unsigned int name_prefix_length = prefix_length - name_start;
    if (!state.have_match || state.common_length < name_prefix_length) return;
    char replacement[96];
    if (name_start + state.common_length >= sizeof(replacement)) return;
    unsigned int replacement_length = 0;
    for (unsigned int i = 0; i < name_start; ++i)
        replacement[replacement_length++] = prefix[i];
    for (unsigned int i = 0; i < state.common_length; ++i)
        replacement[replacement_length++] = state.common[i];
    int append_space = state.matches == 1 && !state.only_directory &&
                       input_cursor == input_length;
    if (append_space && replacement_length < sizeof(replacement) - 1)
        replacement[replacement_length++] = ' ';
    unsigned int old_length = input_cursor - token_start;
    unsigned int new_length = input_length - old_length + replacement_length;
    if (new_length >= sizeof(input_line)) return;

    for (unsigned int i = input_length; i >= input_cursor; --i) {
        unsigned int source = i;
        unsigned int destination = token_start + replacement_length + (i - input_cursor);
        input_line[destination] = input_line[source];
        if (i == input_cursor) break;
    }
    for (unsigned int i = 0; i < replacement_length; ++i)
        input_line[token_start + i] = replacement[i];
    input_length = new_length;
    input_cursor = token_start + replacement_length;
    history_offset = 0;
    history_copy(history_draft, input_line);
    console_refresh_input();
}

static void console_handle_key(int ch) {
    if (ch == CONSOLE_KEY_COMPLETE) {
        shell_complete_input();
        return;
    }
    if (ch == '\0') return;
    if (console_scrollback_key(ch)) return;
    if (ch == '\b') {
        (void)zx_tty_editor_backspace(&active_console->tty.editor);
        history_offset = 0;
        history_copy(history_draft, input_line);
        console_refresh_input();
        return;
    }
    if (ch == '\n') {
        zx_console *command_console = active_console;
        console_record_command();
        history_store_current();
        history_offset = 0;
        for (unsigned int i = 0; i < input_length; ++i)
            if (input_line[i] >= 'A' && input_line[i] <= 'Z')
                input_line[i] = (char)(input_line[i] - 'A' + 'a');
        run_command();
        zx_tty_editor_clear(&command_console->tty.editor);
        if (active_console == command_console &&
            command_console->foreground_pid == 0)
            console_prompt();
        return;
    }
    if (ch == ZX_KEY_UP) {
        history_move(-1);
        return;
    }
    if (ch == ZX_KEY_DOWN) {
        history_move(1);
        return;
    }
    if (ch == ZX_KEY_LEFT) {
        (void)zx_tty_editor_left(&active_console->tty.editor);
        console_refresh_input();
        return;
    }
    if (ch == ZX_KEY_RIGHT) {
        (void)zx_tty_editor_right(&active_console->tty.editor);
        console_refresh_input();
        return;
    }
    if (ch == ZX_KEY_HOME) {
        (void)zx_tty_editor_home(&active_console->tty.editor);
        console_refresh_input();
        return;
    }
    if (ch == ZX_KEY_END) {
        (void)zx_tty_editor_end(&active_console->tty.editor);
        console_refresh_input();
        return;
    }
    if (ch == ZX_KEY_DELETE) {
        if (zx_tty_editor_delete(&active_console->tty.editor)) {
            history_offset = 0;
            history_copy(history_draft, input_line);
        }
        console_refresh_input();
        return;
    }
    if (ch < 32 || ch > 126) return;
    if (!zx_tty_editor_insert(&active_console->tty.editor, (unsigned char)ch))
        return;
    history_offset = 0;
    history_copy(history_draft, input_line);
    console_refresh_input();
}

static void console_tty_poll(void) {
    if (!console_ready) return;
    zx_console *console = active_console;
    int ch;
    while (active_console == console && console->foreground_pid == 0 &&
           (ch = zx_tty_input_get(&console->tty)) >= 0)
        console_handle_key(ch);
}

int console_switch_scancode(unsigned char scan) {
    static int extended;
    static int left_ctrl, right_ctrl;
    static int left_alt, right_alt;
    if (scan == 0xe0) {
        extended = 1;
        return 0;
    }
    unsigned char code = scan & 0x7f;
    int released = (scan & 0x80) != 0;
    int is_extended = extended;
    extended = 0;
    if (code == 0x1d) {
        if (is_extended) right_ctrl = !released;
        else left_ctrl = !released;
        return 0;
    }
    if (code == 0x38) {
        if (is_extended) right_alt = !released;
        else left_alt = !released;
        return 0;
    }
    if (code >= 0x3b && code <= 0x3d &&
        (left_ctrl || right_ctrl) && (left_alt || right_alt)) {
        if (!released && code - 0x3b < ZX_CONSOLE_LIMIT)
            console_switch_pending = (int)(code - 0x3b);
        return 1;
    }
    return 0;
}

static char *shell_trim_text(char *text) {
    while (*text == ' ' || *text == '\t') ++text;
    unsigned int length = 0;
    while (text[length]) ++length;
    while (length &&
           (text[length - 1] == ' ' || text[length - 1] == '\t' ||
            text[length - 1] == '\r')) --length;
    text[length] = '\0';
    return text;
}

static int shell_ipv4_is_zero(const unsigned char address[4]) {
    for (unsigned int i = 0; i < 4; ++i)
        if (address[i]) return 0;
    return 1;
}

static int shell_netmask_valid(const unsigned char mask[4]) {
    int zero_seen = 0;
    int one_seen = 0;
    for (unsigned int i = 0; i < 4; ++i) {
        for (unsigned int bit = 0; bit < 8; ++bit) {
            if (mask[i] & (unsigned char)(1u << (7u - bit))) {
                if (zero_seen) return 0;
                one_seen = 1;
            } else {
                zero_seen = 1;
            }
        }
    }
    return one_seen;
}

static void net_config_apply(void) {
    if (!net_is_ready()) return;
    char buffer[2048];
    zx_u32 size = 0;
    if (!vfs_read_fixed_file("/ETC/NETWORK.CFG", buffer, sizeof(buffer) - 1u,
                             &size) || size == 0) {
        debug_write("ZX Fusion: no network config, using DHCP\r\n");
        net_configure_dhcp();
        return;
    }
    if (size >= sizeof(buffer)) size = sizeof(buffer) - 1u;
    buffer[size] = '\0';
    int mode_static = 0;
    int mode_dhcp = 1;
    int have_address = 0, have_netmask = 0;
    int have_gateway = 0, have_dns = 0;
    int have_renew_seconds = 0;
    int have_lease_seconds = 0;
    unsigned int renew_seconds = 0;
    unsigned int lease_seconds = 0;
    int config_error = 0;
    unsigned char address[4] = {0, 0, 0, 0};
    unsigned char netmask[4] = {0, 0, 0, 0};
    unsigned char gateway[4] = {0, 0, 0, 0};
    unsigned char dns[4] = {0, 0, 0, 0};
    unsigned int position = 0;
    while (position < size) {
        unsigned int start = position;
        while (position < size && buffer[position] != '\n') ++position;
        unsigned int end = position;
        if (position < size && buffer[position] == '\n') ++position;
        if (end > start && buffer[end - 1] == '\r') --end;
        buffer[end] = '\0';
        char *line = shell_trim_text(buffer + start);
        if (*line == '\0' || *line == '#') continue;
        char *equals = line;
        while (*equals && *equals != '=') ++equals;
        if (*equals != '=') continue;
        *equals = '\0';
        char *key = shell_trim_text(line);
        char *value = shell_trim_text(equals + 1);
        if (shell_word_is(key, "mode")) {
            if (shell_word_is(value, "dhcp")) {
                mode_dhcp = 1;
                mode_static = 0;
            } else if (shell_word_is(value, "static")) {
                mode_dhcp = 0;
                mode_static = 1;
            } else {
                config_error = 1;
            }
        } else if (shell_word_is(key, "address")) {
            if (shell_parse_ipv4(value, address)) have_address = 1;
            else config_error = 1;
        } else if (shell_word_is(key, "netmask")) {
            if (shell_parse_ipv4(value, netmask)) have_netmask = 1;
            else config_error = 1;
        } else if (shell_word_is(key, "gateway")) {
            if (shell_parse_ipv4(value, gateway)) have_gateway = 1;
            else config_error = 1;
        } else if (shell_word_is(key, "dns")) {
            if (shell_parse_ipv4(value, dns)) have_dns = 1;
            else config_error = 1;
        } else if (shell_word_is(key, "renew_seconds")) {
            if (shell_parse_u32(value, &renew_seconds))
                have_renew_seconds = 1;
            else
                config_error = 1;
        } else if (shell_word_is(key, "lease_seconds")) {
            if (shell_parse_u32(value, &lease_seconds))
                have_lease_seconds = 1;
            else
                config_error = 1;
        }
    }
    if (mode_static && !config_error && have_address && have_netmask &&
        !shell_ipv4_is_zero(address) && shell_netmask_valid(netmask)) {
        net_set_renew_override(0);
        net_set_lease_override(0);
        net_configure_static(address, netmask, gateway, dns);
        debug_write("ZX Fusion: network config static ip=");
        debug_write_ipv4(address);
        debug_write(" mask=");
        debug_write_ipv4(netmask);
        debug_write(" gateway=");
        debug_write_ipv4(gateway);
        debug_write(" dns=");
        debug_write_ipv4(dns);
        debug_write("\r\n");
    } else if (mode_dhcp && !config_error) {
        net_set_lease_override(have_lease_seconds ? lease_seconds : 0u);
        net_set_renew_override(have_renew_seconds ? renew_seconds : 0u);
        net_configure_dhcp();
        if (have_dns) {
            net_override_dns(dns);
            debug_write("ZX Fusion: network config dhcp dns=");
            debug_write_ipv4(dns);
            debug_write("\r\n");
        } else {
            debug_write("ZX Fusion: network config dhcp\r\n");
        }
    } else {
        debug_write("ZX Fusion: invalid network config, using DHCP\r\n");
        net_set_lease_override(0);
        net_set_renew_override(0);
        net_configure_dhcp();
    }
    (void)have_gateway;
}

void kernel_main(zx_boot_info *boot) {
    debug_write("ZX Fusion: kernel entered after ExitBootServices\r\n");
    if (boot != 0) {
    }
    console_init(boot);
    console_ok("UEFI HANDOFF COMPLETE");
    arch_init();
    if (cpu_disable_osxsave())
        debug_write("ZX Fusion: CR4.OSXSAVE cleared; AVX/XSAVE disabled in ABI\r\n");
    else
        debug_write("ZX Fusion: CR4.OSXSAVE already clear; AVX/XSAVE disabled in ABI\r\n");
    cpu_rdrand_available = cpu_has_rdrand();
    if (cpu_rdrand_available) console_ok("CPU RDRAND READY");
    else debug_write("ZX Fusion: CPU RDRAND unavailable; random syscall disabled\r\n");
    idt_init();
    debug_write("ZX Fusion: IDT loaded (exceptions + PIC IRQs)\r\n");
    console_ok("IDT READY: EXCEPTIONS AND IRQ 0-15");
    paging_init();
    console_ok("PAGING ACTIVE: 4K/2M IDENTITY MAP");
    cpu_enable_smep_smap();
    (void)acpi_init(boot != 0 ? boot->acpi_rsdp : 0);
    pmm_init(boot);
    void *probe_page = pmm_alloc_page();
    if (probe_page != 0) {
        pmm_free_page(probe_page);
        debug_write("ZX Fusion: physical page allocator online\r\n");
        console_ok("PMM ONLINE: 4K PAGE ALLOCATOR");
    } else {
        debug_write("ZX Fusion: physical page allocator has no free pages\r\n");
        console_error("PMM HAS NO FREE PAGES");
    }
    console_setup_consoles();
    console_ok("ZX FUSION KERNEL READY");
    interrupts_init();
    console_ok("PIC REMAPPED: IRQ0/IRQ1");
    console_ok(system_timer_is_hpet() ? "HPET TIMER: 100 HZ" :
                                           "PIT TIMER: 100 HZ");
    console_ok("PS/2 KEYBOARD READY");
    __asm__ __volatile__("sti" : : : "memory");
    if (net_init()) {
        debug_write("ZX Fusion: Intel E1000 network controller initialized\r\n");
        console_ok("NETWORK READY: E1000 ETHERNET");
    } else {
        debug_write("ZX Fusion: supported E1000 network controller not found\r\n");
    }
    if (ac97_init()) {
        console_ok("AUDIO READY: AC97 PCM CONTROLLER");
        interrupts_enable_irq(ac97_irq_line());
    } else {
        debug_write("ZX Fusion: AC97 PCM controller not found\r\n");
    }
    int ahci_ready = ahci_init();
    if (ahci_ready) {
        debug_write("ZX Fusion: AHCI controller ready\r\n");
        if (ahci_irq_line() < 16u) interrupts_enable_irq(ahci_irq_line());
    } else {
        debug_write("ZX Fusion: AHCI controller not found\r\n");
    }
    if (ahci_ready && vfs_init()) {
        disk_ready = 1;
        debug_write("ZX Fusion: AHCI disk and GPT/FAT16 ready\r\n");
        console_ok("DISK READY: AHCI GPT FAT16");
        net_config_apply();
        if (vfs_vdisk_available()) {
            debug_write("ZX Fusion: VDISK snapshot mounted as FAT16\r\n");
            console_ok("VDISK READY: FAT16 SNAPSHOT");
        } else {
            debug_write("ZX Fusion: optional VDISK not available\r\n");
        }
        if (vfs_home_available()) {
            debug_write("ZX Fusion: persistent HOME mounted as FAT16\r\n");
            console_ok("HOME READY: PERSISTENT FAT16");
        }
        if (history_load()) console_ok("SHELL HISTORY READY");
        else console_error("SHELL HISTORY UNAVAILABLE");
        /* Show the interactive shell before loading the background daemon. */
        sshd_autostart_pending = 1;
    } else {
        debug_write("ZX Fusion: AHCI or FAT16 initialization failed\r\n");
        console_error("DISK NOT READY - SYSTEM APPS UNAVAILABLE");
        if (net_is_ready()) net_configure_dhcp();
    }
    console_prompt();
    console_timer_indicator(0);
    for (;;) {
        scheduler_idle_safe = 1;
        __asm__ __volatile__("sti; hlt" : : : "memory");
        scheduler_idle_safe = 0;
        scheduler_idle_frame = 0;
        console_service_foreground_app();
        int requested_console = -1;
        __asm__ __volatile__("cli" ::: "memory");
        requested_console = console_switch_pending;
        console_switch_pending = -1;
        __asm__ __volatile__("sti" ::: "memory");
        if (requested_console >= 0 && requested_console < ZX_CONSOLE_LIMIT)
            (void)console_switch_to((unsigned int)requested_console);
        if (!active_console->foreground_pid) {
            zx_console *shell_console = active_console;
            unsigned char scan;
            while (keyboard_pop_scancode(&scan)) {
                /* Translate first so QMP/PS2 implementations that expose Tab
                 * as a normal printable control byte follow the same path as
                 * the raw 0x0f scan code.  Releases translate to NUL and are
                 * naturally ignored. */
                int key = keyboard_translate_scancode(scan);
                if (key == '\t') key = CONSOLE_KEY_COMPLETE;
                if (key != '\0')
                    (void)zx_tty_input_put(&active_console->tty,
                                           (unsigned short)key);
                console_tty_poll();
                if (active_console != shell_console ||
                    shell_console->foreground_pid != 0)
                    break;
            }
            console_tty_poll();
        }
        net_poll();
        if (sshd_autostart_pending) {
            sshd_autostart_pending = 0;
            if (!sshd_service_start()) console_error("SSHD AUTOSTART FAILED");
        }
        if (!active_console->foreground_pid) {
            console_timer_indicator(timer_ticks() / 50);
            console_update_input_cursor();
        }
    }
}
