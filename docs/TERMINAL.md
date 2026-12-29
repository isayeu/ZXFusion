# Local terminals, virtual consoles and multiplexing

Status: design note. Local process-owned PTYs and three text virtual consoles
with a shared kernel shell exist. A reusable `zx_tty` core now backs the SSHD
PTY line discipline, and each local console now owns a `zx_tty` object for its
queued input path. An opt-in user-space shell prototype (`USHELL.ELF`) also
exists, launches `/USR/BIN` applications, and can run as a persistent shell on
each virtual console. Kernel-shell native applications and their chains now
run asynchronously under a per-console foreground manager. Default per-console
shells, background execution while inactive and `zxmux` remain unimplemented.

## Decision

The project will not attempt to compile or lightly patch upstream tmux in the
near term. tmux is a POSIX application that needs libc, libevent, ncurses/
terminfo, `fork`/`exec`/`wait`, signals, job control, termios, PTYs, Unix
sockets and a terminal emulator. Those layers do not exist in ZX Fusion yet.

The near-term target is a native terminal layer: TTY/console objects with
per-process ownership, optionally followed by text virtual consoles and a
native multiplexer (`zxmux`). Upstream tmux remains a long-term possibility
after a POSIX compatibility layer exists.

## Current foundations

- The kernel shell is kernel-side and uses the active text console. Three
  text consoles have separate framebuffer snapshots, input-line state, command
  histories and current directories; `Ctrl+Alt+F1..F3` and the shell
  `CONSOLE N` command switch the active console.
- `USHELL.ELF` is a foreground-only user-space shell prototype that uses the
  SDK line editor and filesystem syscalls. It launches `/USR/BIN` programs by
  name with arguments as foreground child processes and can be started as a
  persistent per-console shell with `ushell`. The kernel shell remains the
  default launcher for this and other native applications.
- Kernel-shell application launches are asynchronous and use the same
  per-console foreground manager as USHELL. The main loop services exits and
  app chains; a switch saves the application screen, pauses its processes, and
  restores them when that console becomes active again.
- The local console is line-oriented (`zx_write` plus native full-screen
  drawing calls); it does not interpret general ANSI/terminal escape streams.
- PTY objects are process-owned: any process can create one, attach a child
  with `zx_spawn_pty_args`, exchange bytes and close it. SSHD uses the same
  input/output rings and ownership model.
- A reusable `zx_tty` core owns input/output rings, line editing, echo and
  ownership flags. SSHD PTY objects embed it; each local console owns a
  `zx_tty` for queued input, and its input line shares the same editor.
- The kernel shell line editor supports insertion, Backspace/Delete, Home/End,
  arrows, history and Tab completion for commands and VFS paths. Unique
  completions append a separator; shell dispatch trims that separator before
  matching the command. The VM regression is
  `scripts/test-console-line-editor-vm.py`.
- Processes have independent address spaces, argv, environment, eight slots and
  a preemptive scheduler.
- The 10.75-11 MiB part of the user window is a 256 KiB shared-mapping window;
  the 11-12 MiB part contains a 960 KiB page-granular anonymous heap and a
  64 KiB stack window with per-process stack and heap-base ASLR and a guard
  page; ELF images fit below 10.75 MiB.
- Process-owned message channels with inherited handles, single/any-handle
  blocking wait and nonblocking select provide bounded IPC for a future
  user-space shell or multiplexer control path.
- Full-screen native applications use the console/graphics APIs. PTY-attached
  applications deliberately cannot use those APIs.

## Current progress

- Text virtual consoles are implemented as a first slice: console switching
  saves and restores each console's full framebuffer, while shell input,
  history, history cursor and current directory are per-console. Command
  history is persisted separately in `/VAR/LOG/SHELL.HST`, `SHELL2.HST` and
  `SHELL3.HST`.
- Each console keeps a 128-line scrollback of completed shell output;
  PageUp/PageDown show older lines and restore the live screen when returning
  to the bottom.
- Text-screen cell pixels, ink/paper/native colors, attributes, full-screen
  mode, ZX bitmap/UDG/border/cursor state and full-screen input buffers are
  per-console and PMM-backed; a managed foreground application sets that
  console's foreground owner, and every process records its bound console.
- Shell line scrollback survives foreground application runs because
  application screen clears no longer discard the console's command history.
- Full-screen and graphics applications run over a saved alternate shell
  screen; a normal exit restores the previous framebuffer and output row while
  the application's lines remain in the scrollback history.
- Any managed foreground application, including a kernel-shell-launched native
  app and its foreground children, is paused on switch and resumed on return;
  full-screen, graphics and USHELL screens are saved per console.
- Reusable TTY core: input/output rings and the line editor moved to
  `src/kernel/tty.[ch]`; SSHD PTY objects and all three local consoles embed
  `zx_tty`. Local console keyboard events enter the per-console input queue and
  the kernel shell drains them through the shared editor. Local PTYs remain
  available to every process.
- First user-space shell slice: `USHELL.ELF` supports file-system commands
  (`pwd`, `cd`, `ls`, `cat`, `mkdir`, `rm`, `cp`, `mv`, `df`), hostname,
  uptime, echo, clear and exit through the shared readline helper.
- USHELL application launch: bare `/USR/BIN` names and `run PROGRAM [ARGS]`
  spawn foreground child processes through `zx_spawn_args` and `zx_wait`.
  After the child exits, USHELL consumes a pending chain request through
  `ZX_SYS_TAKE_CHAIN` and launches BASIC, ZX48, PLAYWAV or ZXFM as the next
  user-space child before resetting graphics/console state and redrawing its
  transcript. USHELL's `cd` updates the console current directory through
  `zx_chdir`, so child applications inherit the selected directory. The kernel
  shell and USHELL both resolve `/USR/BIN` names directly, including `zx48`
  and `ushell`.
- Per-console user-space shells: kernel-shell `ushell` starts a persistent
  USHELL process bound to the active console. Each console can have its own
  shell with independent screen, cwd, transcript and foreground children;
  console switches pause inactive foreground processes and restore their
  screens. `scripts/test-console-shell-vm.py` verifies two independent shells,
  switching while a child is active, and resume/exit behavior.
- Kernel-shell native applications run asynchronously through the same
  per-console manager. `scripts/test-console-app-vm.py` switches away from and
  back to a directly launched `ZXFM` process and verifies that it remains
  paused while inactive and resumes its input.
- USHELL child chains: `scripts/test-ushell-chain-vm.py` launches ZXFM from
  USHELL after changing directory inside it, opens a BASIC file, follows the
  BASIC chain and returns to ZXFM.

## Gaps

- The local `zx_console` uses the per-console TTY input queue and shared
  editor. Text output now enters and drains the same queued TTY output ring;
  common ANSI CSI sequences are consumed per console (`ESC[2J`, `ESC[K` and
  SGR/other control sequences). Full screen-cell scrollback remains separate
  from line history. Before every scroll, the complete 32x24 cell state is
  appended to a per-console PMM-backed history chain; the first PageUp renders
  the newest snapshot and PageDown restores the live screen. The chain grows
  until physical memory is exhausted.
- The kernel shell execution loop is shared between consoles; each console has
  its own command history and history file.
- Console, keyboard and graphics APIs are global rather than scoped to the
  current process's console.
- PTY streams are not yet screen consoles: there is no per-pane screen buffer,
  ANSI emulation or foreground process group.
- Wait/join/kill, exit status and priorities are available; a process-group/
  job-control model is not.
- No ANSI/terminal emulation on the local console.
- The user-space shell is only an opt-in prototype; the default local shell is
  still part of the kernel. USHELL can be started per console, but it is not
  auto-started as the default shell. Inactive console shells and their
  foreground children are stopped and resume on return; they do not run in the
  background. Kernel-shell native apps use the shared per-console chain and
  screen-restore service. Child applications launched from USHELL use the
  user-space launcher and transcript repaint path, now including chain
  requests; kernel screen snapshots for those children remain unimplemented.
- No users, permissions or local login/getty model.

## Target user experience

- More than one local interactive session, switchable from the keyboard.
- Optional Linux-like text virtual consoles on `Ctrl+Alt+F1` onward.
- A native full-screen multiplexer with windows/panes, a status line and a
  prefix key (for example `Ctrl+B`).
- Long-running local applications continue while their console is not active.
- A future local login path on each console, isolated by users/permissions.

## Options

### Kernel virtual consoles

Text virtual consoles are the most direct match for `Ctrl+Alt+F1..F3`. Each
console has its own screen buffer, input queue and foreground process. A global
keyboard switcher selects the active console. Graphics applications need a
separate decision: per-console framebuffer, pause-and-restore, or an exclusive
graphics console.

### Native multiplexer (`zxmux`)

A user-space multiplexer can provide tmux-like windows and panes inside one
console. It draws through the existing full-screen API, owns local PTYs and
spawns child applications. For native full-screen applications, panes should
prefer a per-pane console/TTY object over raw ANSI output; otherwise a terminal
emulator is required and ZXFM/BASIC/ZX48 still cannot render into the pane.

### Upstream tmux

This is deferred. It would require, at minimum:

- a C library or a large compatibility shim;
- `fork`, `execvp`, `waitpid`, process groups and signals;
- termios, `openpty`, `ioctl`/window size and controlling TTY setup;
- Unix sockets and a poll/select-compatible event loop;
- libevent and ncurses/terminfo;
- an ANSI/VT terminal emulator on the local console;
- a shell and a job-control-ready process ABI.

Porting tmux would therefore be a POSIX-compatibility project, not a small
application port.

## Recommended staged plan

1. Reusable TTY/console object and per-process console ownership: the first
   slice is implemented (`zx_tty`; SSHD PTY and all local consoles embed it,
   and local console input and text output use the per-console queues).
2. Local PTY ownership is available; PTYs and local consoles now share
   `zx_tty`. Use it as the TTY basis for multiplexer panes.
3. Text virtual consoles with keyboard switching are implemented; add the
   native `zxmux` screen and key bindings on top of the console object.
4. Move or clone the shell per console. Persistent per-console USHELL sessions
   and their switching are implemented, and kernel-shell native applications
   now use the same asynchronous per-console manager for chaining and screen
   snapshots. USHELL child chaining is implemented through a user-space chain
   query; default/auto-started per-console shells, background execution while
   inactive and kernel screen snapshots for USHELL children remain. Process ABI
   v2 already provides the process and argv foundation.
5. Use the available `wait`/`join`/`kill`/priority support and enough process
   slots for local shells, SSH sessions and applications.
6. Add users, permissions and local login/getty before treating consoles as
   security boundaries.
7. Add ANSI/terminal emulation or a per-pane console/TTY so native full-screen
   apps work in panes; then revisit graphical virtual consoles.
8. Only after the POSIX layer exists, consider porting upstream tmux.

## Constraints

- QEMU's graphical display may consume `Ctrl+Alt` as its host grab key. Tests can
  inject the combination through QMP; an alternative switch chord or shell
  command is useful on real hardware. The shell `CONSOLE N` command provides
  that alternative.
- Eight process slots are tight if every console runs a user-space shell while
  SSHD, SSH sessions and applications remain active; the process table may need
  further growth.
- Virtual consoles are not a security boundary until users/permissions and
  per-console login exist.
- The first milestone should preserve the current SSHD PTY behavior and the
  existing local console API for applications.
