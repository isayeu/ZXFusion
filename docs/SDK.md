# ZX OS native SDK (ABI v1)

The first SDK slice is a freestanding x86-64 C interface for native ZX OS apps.
It currently consists of `src/user/include/zxos.h`, the syscall numbers in
`src/abi/syscall.h`, and the startup/syscall stubs in `src/user/runtime.S` and
`src/user/syscall.S`.

## Application entry point

An application implements `zx_main`. The bundled `_start` calls it and then
calls `zx_exit`, which returns control to the shell.

```c
#include "zxos.h"

void zx_main(void) {
    static const char message[] = "HELLO FROM ZX OS";
    zx_write(message, sizeof(message) - 1);
}
```

Applications are freestanding: there is no hosted C library, heap, command-line
argument vector, or process environment yet. The kernel currently runs one
application synchronously at a time. Apps execute at CPL3 in a private CR3;
their ELF and stack pages are user-accessible, while kernel mappings are
supervisor-only. A CPU exception from CPL3 terminates that app, releases its
address-space pages, and returns to the shell. There is no scheduler yet.

## Current calls

| Function | Syscall | Behavior |
| --- | ---: | --- |
| `int zx_write(const char *text, zx_size_t length)` | 1 | Writes one console record, up to 95 bytes. Returns `0` on success or `-1` for an invalid range/length. |
| `void zx_exit(void)` | 2 | Exits the application and resumes the shell. |
| `int zx_get_key(void)` | 3 | Non-blocking key read. Returns ASCII, `\n`, `\b`, `ZX_KEY_UP`, `ZX_KEY_DOWN`, or `0` when the queue is empty. |
| `int zx_inkey(void)` | 27 | Returns the currently held printable key without consuming it, or `0` when no printable key is held. |
| `int zx_check_break(void)` | 28 | Consumes pending keyboard scans and reports whether Ctrl+C was pressed. |
| `int zx_beep(unsigned int frequency_hz, unsigned int ticks)` | 26 | Plays a blocking PC-speaker tone; time is measured in 100 Hz PIT ticks. |

The QEMU launcher connects the emulated PC speaker to the PulseAudio backend by
default. Set `ZXFUSION_AUDIO_DRIVER=pipewire` (or `alsa`, `sdl`) to select a
different host backend; `none` disables host audio output.
| `unsigned long zx_ticks(void)` | 13 | Returns the 100 Hz PIT tick counter. |
| `int zx_put_char(int character)` | 4 | Echoes one printable character, Backspace, or Enter in the app console. |
| `int zx_read_file(const char *path, char *buffer, zx_size_t capacity)` | 5 | Reads a file from FAT16, up to 4096 bytes. |
| `int zx_write_file(const char *path, const char *buffer, zx_size_t length)` | 6 | Replaces an existing, equally sized `.BAS` file in `/APPS`. |
| `int zx_gfx_mode(int enabled)` | 7 | Enters the ZX graphics screen or returns to the shell display. |
| `int zx_gfx_clear(void)` | 8 | Clears the ZX screen using the current ink and paper colors. |
| `int zx_gfx_plot(int x, int y)` | 9 | Sets one pixel in the 256x192 bitmap. Coordinates outside the screen fail. |
| `int zx_gfx_colors(int ink, int paper)` | 10 | Sets the current 0-15 ink and paper colors. |
| `int zx_gfx_cursor(int x, int y, int color)` | 11 | Displays a removable crosshair overlay; pass `-1, -1` to hide it. |
| `int zx_console_draw_at(unsigned int column, unsigned int row, const char *text, zx_size_t length, unsigned int attribute)` | 23 | Draws up to 100 printable characters in the full-screen console. Attribute uses the low nibble for foreground and the high nibble for background; cells are 12×18 pixels. |

`zx_readline(buffer, capacity)` is an inline SDK helper built on `zx_get_key`
and `zx_put_char`. It edits a bounded, null-terminated line, echoes characters
as they are typed, supports Backspace, and returns when Enter is pressed. The
returned length excludes the null terminator. The current implementation waits
by polling, so apps should call it only while they own the foreground console.

The syscall number is passed in `RAX`; arguments use the x86-64 System V
registers (`RDI`, `RSI`). Apps enter the kernel with `int 0x80`. ABI constants
and the version marker are shared through `src/abi/syscall.h`.

`BASIC.ELF` implements a compact ZX-style BASIC with numbered program lines.
Lines can contain `LET A=expression`, `INPUT A`, `PRINT expression`,
`PRINT value, value`, `PRINT text`, `GOTO line`,
`IF expression THEN statement list`, `FOR A=start TO end [STEP n]`,
`NEXT A`, `GOSUB line`, `RETURN`, `STOP`, `PAUSE n`, `BORDER n`, `INK n`, `PAPER n`, `CLS`,
`PLOT x,y`, `DRAW dx,dy`, `END`, or `REM text`. Numeric and string relations
are `=`, `<>`, `<`, `<=`, `>`, and `>=`. `LIST` displays the program,
`PAUSE n` waits up to n 50 Hz frames, with `PAUSE 0` waiting for a key;
`RUN` executes it, `CONTINUE` resumes after `STOP` or a Ctrl+C break, `NEW` clears the program
and variables, `LOAD "file.BAS"` loads a numbered text program from FAT16, and
`SAVE "APPS/PROGRAM.BAS"` saves
the current program into a preallocated file. Expressions support signed integers, the
operators `+`, `-`, `*`, `/`, and parentheses. Variables are the single letters
`A` through `Z`. Entering a line number with no text deletes that line. The
program holds up to 32 lines, and one run stops with a step-limit error after
10,000 statements to prevent an accidental infinite loop. The program is lost
when the application exits unless saved. Direct `LET`, `PRINT`, `LOAD`, `SAVE`,
`HELP`, and `EXIT` are also available. `INPUT A` prompts for a signed decimal
integer; `PRINT` accepts comma-separated values and quoted strings. Numbered
programs support numeric `DEF FN` definitions and `FN A(...)` calls, with up to
26 distinct single-letter parameters and eight nested calls; direct-mode `DEF`
is rejected. FOR loops
can nest up to eight levels and share the 10,000-statement run limit. `SAVE`
replaces the preallocated `/APPS/PROGRAM.BAS` file; `LOAD` reads numbered BASIC
source from either FAT16 volume, including the read-only `/VDISK` snapshot.
Ready-to-run examples live in `/VDISK` and exercise loops, branching, input,
and subroutines. Applications can poll
`zx_get_key` directly when they need event-style input instead of a complete
line.

Native applications can enumerate FAT16 directories with `zx_list_directory`.
It returns up to 32 entries with 8.3 display names and a directory flag. The
`ZXFM.ELF` sample uses this API to browse two paths and preview files. Its
`zx_copy_file` call copies a file of up to 4096 bytes into a new directory entry
on the system FAT16 volume; a source file may come from `/VDISK`. `zx_move_file`
moves an existing entry between directories on the system volume without copying
the data. Both calls fail if the destination name already exists. The VDisk is
read-only. Full-screen text applications can call `zx_console_clear` to clear
the app display area and `zx_console_draw_at` to paint colored text spans at
checked cell coordinates; the kernel restores the shell display when the
application exits.

`zx_delete_path` removes a file or an empty directory on the system FAT16
volume. It refuses to modify the read-only VDisk and does not delete
directories recursively.

The ZX display uses a 256x192 bitmap and a 32x24 attribute map with 8x8 color
cells. The bitmap bytes use the classic Spectrum interleaved row layout. The
screen is enlarged with nearest-neighbor pixels and centered in the framebuffer.
The SDK provides the same screen to native apps. `ZX_KEY_UP`, `ZX_KEY_DOWN`,
`ZX_KEY_LEFT`, `ZX_KEY_RIGHT`, `ZX_KEY_ESCAPE`, and `ZX_KEY_F3` through
`ZX_KEY_F8` are returned by `zx_get_key`.
The `DRAW.ELF` sample combines these calls into a keyboard-controlled paint
screen: arrows or Caps Shift+5/6/7/8 move a blinking 8x8 cursor, Space paints,
C cycles ink colors, and Esc returns to the shell. Launch it with
`RUN /APPS/DRAW.ELF`.

`PROTECT.ELF` is an intentional fault-injection app for checking user/kernel
boundaries. Run `RUN /APPS/PROTECT` and choose `1` to read kernel memory, `2` to write its
read-only code page, or `3` to read an unmapped address. Each selection should
fault the app, reclaim its mapped pages, and return to the shell; the kernel
reports `USER APP FAULTED - KERNEL RECOVERED`.

BASIC adds `INK n`, `PAPER n`,
`CLS`, `PLOT x,y`, and `DRAW dx,dy`; `DRAW` starts at the most recent plot or
line endpoint. BASIC uses the Spectrum lower-left coordinate origin. Native
SDK pixel calls use the usual top-left origin. `LOAD "/VDISK/GRAPHICS.BAS"` loads
a ready-to-run graphics example.

The shell keeps the latest 16 non-empty commands in `/SHELL.HST` on the FAT16
volume. Use the Up and Down arrow keys to browse them; this history belongs to
the shell, survives reboot, and is independent of the BASIC program buffer.
Image rebuilds preserve this file and the saved `/APPS/PROGRAM.BAS` program.

## Building and installing

`make image` compiles the bundled C apps with Clang in freestanding mode, links
them with the SDK startup and syscall stubs, and places `HELLO.ELF` and
`BASIC.ELF` in `/APPS` on the boot image. The shell can launch an app from its
current directory with `run NAME` or by path with `run /APPS/NAME.ELF`.

This is an initial ABI and may evolve before it is treated as stable. The
console write limit and synchronous exit behavior are intentional constraints
of this prototype.
