# ZX OS native SDK (ABI v2)

The first SDK slice is a freestanding x86-64 C interface for native ZX OS apps.
It currently consists of `src/user/include/zxos.h`, the syscall numbers in
`src/abi/syscall.h`, and the startup/syscall stubs in `src/user/runtime.S` and
`src/user/syscall.S`.

ZX Fusion is a modern protected x86-64 operating system as well as a ZX
Spectrum compatibility platform. This SDK is the native interface to its
process, memory, filesystem, graphics, audio and network services; applications
run at CPL3 in private address spaces and use explicit syscalls and
process-owned handles.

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

Applications are freestanding: there is no hosted C library, but a
page-granular heap is available. Apps execute at CPL3 in a private CR3;
their ELF and stack pages are user-accessible, while kernel mappings are
supervisor-only. A 100 Hz HPET/PIT scheduler preempts user processes in round-robin
order. `zx_spawn` loads another ELF app into an independent address space;
`zx_yield` and `zx_sleep` let an app cooperate with the scheduler. The system
currently supports eight processes total. Process output and input share the
single system console. `zx_wait` waits for a child and returns its exit status;
`zx_kill` terminates a direct child. Process priorities are available. A
CPU exception from CPL3 terminates that process and reclaims its pages. The
shell resumes after the last process exits or faults. The user runtime
initializes a per-process stack canary from `zx_random` before `zx_main`, and
native code is built with `-fstack-protector-strong`.

Every process has a double-NUL-terminated argv vector (`argv[0]` is the
application path) and a double-NUL-terminated environment vector. The default
environment is `HOME=/HOME`, `PATH=/USR/BIN`, `USER=zx`; a null environment on
spawn inherits the caller's vector. `zx_spawn_args` and the shell/SSHD `run`
commands pass additional arguments. The `ARGS.ELF` demo writes both vectors to
`/HOME/ARGS.TXT`.

Children are associated with the process that spawned them. Exit results are
queued in the parent, so a child may finish before the parent calls `zx_wait`.
`zx_process_status.kind` is `ZX_PROCESS_STATUS_EXITED`, `KILLED`, or `FAULTED`;
`value` carries the exit code or fault vector. `zx_kill` accepts only a direct
child.

Process priorities range from 0 to `ZX_PRIORITY_MAX` (7); higher values run
first, with round-robin ordering among equal priorities. Children inherit the
parent's priority. `zx_set_priority`/`zx_get_priority` accept pid 0 for the
caller, or the caller's own PID/direct-child PID.

PTY objects are process-owned. Any process may create a PTY, spawn a child
attached to it, exchange input/output bytes and close it; ownership is checked
by PID. PTY-attached children are text-oriented: bitmap graphics and native
full-screen drawing calls remain unavailable. Local PTYs are the first building
block for virtual consoles and a native multiplexer. PTYs embed the shared
`zx_tty` core; the local console input line uses the same line-editor
operations.

The 10.75-11 MiB part of the user window is a 256 KiB shared-mapping window
(64 pages). The 11-12 MiB part contains the 960 KiB heap, a guard page and a
64 KiB stack window; each process maps its 32 KiB stack at one of eight
randomized page offsets and reserves a random 0-63-page base region in its
heap. ELF images must fit below 10.75 MiB. `zx_alloc`
returns a page-aligned block for a byte size, and `zx_free` releases the same
allocation with its original size. Heap pages are writable, non-executable and
reclaimed when the process exits. Native ELF images retain relocation sections
in the project link rules; the kernel chooses a random page-aligned image bias
inside the image window and applies the absolute relocations before entry.
Hand-written code must not embed absolute image addresses that are not
represented as ELF relocations.

Message channels are process-owned IPC objects. A process may hold up to eight
channel handles; children inherit the handle table when spawned. Each channel
queues up to eight messages of at most 256 bytes. `zx_channel_send` and
`zx_channel_receive` are non-blocking; a receive returns `0` when the queue is
empty and `-1` when the handle is invalid or the buffer is too small. Channels
are globally limited to eight live objects and are released when the last
holder closes or exits. `zx_channel_wait` polls with `0`, blocks for a positive
number of 100 Hz ticks, or blocks until data/close with
`ZX_CHANNEL_WAIT_FOREVER`; it returns `1` when a message is available, `0` on
timeout, and `-1` when the handle is invalid or the channel is destroyed.
`zx_channel_select` maps bits 0..7 of a handle mask to local handles 1..8 and
returns the ready subset without blocking; invalid or empty handles are
ignored.
`zx_channel_wait_any` maps the same handle mask and blocks until at least one
selected handle has a message, returning the ready handle mask; `0` means
timeout and `-1` means the mask is empty, oversized or contains an invalid
handle.

Stream pipes are referenced-counted one-way IPC objects. A process may hold up
to eight pipe handles inherited by children, and up to eight pipes may be live
at once. Each pipe has a 4096-byte buffer. `zx_pipe_create` returns separate
read/write handles; `zx_pipe_read` and `zx_pipe_write` are nonblocking, may
transfer fewer bytes than requested, and `zx_pipe_write` returns `0` when the
buffer is full. A read returns `0` when empty and `-2` after every write handle
is closed; writing with no remaining read ends fails with `-1`. `zx_pipe_wait`
polls or blocks on a read handle until data/EOF, or on a write handle until
buffer space is available, up to a tick timeout or `ZX_PIPE_WAIT_FOREVER`; it
returns `1` on readiness, `0` on timeout and `-1` for an invalid or closed
endpoint.

Shared-memory objects are referenced-counted, zero-initialized page ranges.
A process may hold up to eight shared handles inherited by children, and up to
eight objects may be live at once; each object is at most 64 pages (256 KiB).
`zx_shm_create` returns a handle, `zx_shm_map` maps it into the calling
process's shared window and returns its address, `zx_shm_unmap` removes the
mapping while retaining the handle, and `zx_shm_close` releases the handle.
`zx_shm_map` returns the existing address if that handle is already mapped.
Handles and references are released on process exit; the shared pages remain
alive while any handle exists.

Each process carries a capability mask with `ZX_CAP_FS`, `ZX_CAP_NET`,
`ZX_CAP_PROC` and `ZX_CAP_AUDIT` bits. Kernel-created root applications start
with `ZX_CAP_ALL`;
children inherit the parent's selected child mask. `zx_capabilities` returns
the current mask, `zx_drop_capability` irreversibly clears bits, and
`zx_set_child_capabilities` selects the mask for future children without
changing the caller's own rights. Filesystem, network, process-control and
audit-read syscalls return `-1` when the required capability is absent. Kernel-chained
application requests (`zx_basic_open`, `zx_spectrum_open`, `zx_playwav_open`)
require all capabilities because completion runs as a kernel-managed root
application.

Channel, pipe and shared-memory handles carry rights masks that are inherited
by children. Defaults cover send/receive/wait for channels, read/write/wait for
pipe endpoints and map/write for shared memory. `zx_handle_restrict` accepts
`ZX_HANDLE_CHANNEL`, `ZX_HANDLE_PIPE` or `ZX_HANDLE_SHM` and can only remove
rights from the current mask; it cannot grant a right back. Channel
send/receive/wait, pipe read/write/wait and shared MAP/WRITE checks fail when
the corresponding right is absent. Mapping a shared handle without write
rights creates a read-only mapping.

The kernel audit ring holds 64 `zx_audit_entry` records with sequence number,
tick, PID, event type and value. It records process spawn/exit, capability
drops and child-capability selection, handle restrictions and handle transfer.
`zx_audit_read` drains up to `ZX_AUDIT_CAPACITY` entries into a caller buffer and
requires `ZX_CAP_AUDIT`.

A channel message may carry one handle descriptor. `zx_channel_send_handle`
attaches a `zx_handle_info` (`type`, `handle`, `rights`) to a 1-256 byte
message; rights `0` copies the sender's current handle rights, otherwise the
request must be a subset. The queued message holds an object reference, so the
sender may close its handle before receipt. `zx_channel_receive_handle`
installs the transferred handle into the receiver and returns the message plus
the new handle metadata. Normal `zx_channel_receive` refuses handle-carrying
messages; receiving a normal message through the handle API returns
`type == 0`. Channel-handle transfer rejects queue cycles and channel
destruction releases queued references.

## Current calls

### Local keyboard snapshots

`zx_keyboard_state(state)` (syscall 76) writes the currently held PC set-1
keys into a 32-byte bitmap. Extended E0 keys use indices 128–255.

`zx_keyboard_poll(state)` (syscall 80) writes held keys plus new presses
encountered while draining the scan queue. A press followed by release in that
batch is therefore visible for one poll, without changing the held state.
It returns `1` when consuming pending Ctrl+C, `0` otherwise, and `-1` for an
invalid buffer or a PTY application. It is intended for sampled local game
input, not ordered event replay: multiple taps may coalesce and calls that
already consumed scans cannot be replayed. Do not mix it with another input
consumer when every short press matters.

### System calls

| Function | Syscall | Behavior |
| --- | ---: | --- |
| `int zx_write(const char *text, zx_size_t length)` | 1 | Writes one console record, up to 95 bytes. Returns `0` on success or `-1` for an invalid range/length. |
| `void zx_exit(void)` | 2 | Terminates the current process with exit code 0; the shell resumes when all processes from the launch have ended. |
| `void zx_exit_status(int status)` | 2 | Terminates the current process with a supplied exit status. |
| `int zx_get_key(void)` | 3 | Non-blocking key read. Returns ASCII, `\n`, `\b`, `ZX_KEY_*` editing/arrow/function constants, or `0` when the queue is empty. |
| `int zx_inkey(void)` | 27 | Returns a held printable key without consuming it only when exactly one non-modifier key is down; returns `0` when none, a non-printing key, or multiple keys are held. PC arrows are represented by Spectrum cursor digits `5`–`8`. |
| `int zx_check_break(void)` | 28 | Consumes pending keyboard scans and reports whether Ctrl+C was pressed. |
| `int zx_beep(unsigned int frequency_hz, unsigned int ticks)` | 26 | Plays a blocking PC-speaker tone; time is measured in 100 Hz system ticks. |
| `int zx_beep_us(unsigned int frequency_hz, unsigned int microseconds)` | 114 | Plays a blocking PC-speaker tone with a rounded-up microsecond duration; uses the HPET/PIT sub-tick clock. |
| `int zx_tone(unsigned int frequency_hz)` | 77 | Sets a nonblocking 20–20,000 Hz PC-speaker tone; `0` stops the caller's tone. Another process cannot take over an active tone. Exit or fault releases it. |
| `int zx_gfx_read_byte(unsigned int address)` | 70 | Reads one byte from the virtual Spectrum bitmap (16384–22527), attribute (22528–23295), or UDG (65368–65535) region. Returns `-1` outside those ranges. |
| `void zx_yield(void)` | 38 | Gives up the current time slice at the next 100 Hz timer tick. |
| `int zx_sleep(unsigned long ticks)` | 39 | Sleeps for up to 360,000 system ticks (one hour); returns after a timer wakeup. |
| `int zx_spawn(const char *path)` | 40 | Starts an ELF app from a FAT16 path in a separate address space. Returns its PID or `-1`; eight processes total including the shell-launched app. |
| `int zx_spawn_args(const char *path, const char *arguments, const char *environment)` | 101 | Spawns an app with an extra double-NUL-terminated argv vector and optional environment; a null environment inherits the caller's. |
| `int zx_spawn_pty_args(const char *path, unsigned int terminal, const char *arguments, const char *environment)` | 102 | PTY variant of `zx_spawn_args`; attaches the child to a terminal owned by the caller. |
| `int zx_wait(int pid, zx_process_status *status)` | 103 | Blocks until a direct child (or any child for `pid == 0`) exits, then returns its PID and fills `kind` (`EXITED`, `KILLED`, `FAULTED`) and `value`. Returns `-1` if no such child exists. |
| `int zx_kill(int pid)` | 104 | Terminates a direct child. Returns `0` on success or `-1` for a non-child, already-exited, or current process. |
| `int zx_set_priority(int pid, int priority)` | 105 | Sets a priority in 0..7 for the caller or a direct child. Returns `0` or `-1`. |
| `int zx_get_priority(int pid)` | 106 | Returns the priority of the caller or a direct child, or `-1`. |
| `void *zx_alloc(zx_size_t size)` | 107 | Allocates a page-granular anonymous heap block; returns `0` when the request is too large or memory is exhausted. |
| `int zx_free(void *pointer, zx_size_t size)` | 108 | Releases a previously allocated heap block using its original size. Returns `0` or `-1`. |
| `int zx_channel_create(void)` | 109 | Creates a message channel and returns a local handle (`1..8`) or `-1`. |
| `int zx_channel_send(int handle, const void *message, zx_size_t length)` | 110 | Queues a 1-256 byte message on a channel; returns `0` or `-1` when full or invalid. |
| `int zx_channel_receive(int handle, void *message, zx_size_t capacity)` | 111 | Pops one message; returns its length, `0` when empty, or `-1` for an invalid handle or too-small buffer. |
| `int zx_channel_close(int handle)` | 112 | Releases one local channel handle; returns `0` or `-1`. |
| `int zx_channel_wait(int handle, zx_size_t timeout_ticks)` | 113 | Polls with `0`, blocks for a positive tick count or `ZX_CHANNEL_WAIT_FOREVER`; returns `1` on data, `0` on timeout, `-1` on invalid/closed channel. |
| `int zx_channel_select(unsigned int handle_mask)` | 115 | Nonblocking ready-subset query for handles 1..8 encoded in bits 0..7; returns the ready bitmask. |
| `int zx_channel_wait_any(unsigned int handle_mask, zx_size_t timeout_ticks)` | 116 | Polls or blocks until any selected channel has data; returns the ready handle bitmask, `0` on timeout, or `-1` for an invalid mask/handle. |
| `int zx_pipe_create(int handles[2])` | 117 | Creates a stream pipe and writes its read/write handles to `handles[0..1]`; returns `0` or `-1`. |
| `int zx_pipe_read(int handle, void *buffer, zx_size_t capacity)` | 118 | Nonblocking read; returns bytes read, `0` when empty, `-2` at EOF, or `-1` for an invalid handle/buffer. |
| `int zx_pipe_write(int handle, const void *buffer, zx_size_t length)` | 119 | Nonblocking write; returns bytes accepted (possibly partial, `0` when full) or `-1` for an invalid handle or closed reader. |
| `int zx_pipe_close(int handle)` | 120 | Releases one local pipe handle; returns `0` or `-1`. |
| `int zx_pipe_wait(int handle, zx_size_t timeout_ticks)` | 121 | Polls or blocks on a read/write pipe endpoint; returns `1` on readiness, `0` on timeout, or `-1` for an invalid/closed endpoint. |
| `int zx_shm_create(zx_size_t size)` | 122 | Creates a zero-initialized shared object of up to 64 pages and returns a local handle (`1..8`) or `-1`. |
| `void *zx_shm_map(int handle)` | 123 | Maps the shared object into the caller's 256 KiB shared window and returns its address, or `0` on failure. |
| `int zx_shm_unmap(int handle)` | 124 | Removes the caller's mapping while keeping the handle open; returns `0` or `-1`. |
| `int zx_shm_close(int handle)` | 125 | Unmaps and releases one local shared-memory handle; returns `0` or `-1`. |
| `unsigned int zx_capabilities(void)` | 126 | Returns the caller's `ZX_CAP_FS`/`NET`/`PROC`/`AUDIT` capability mask. |
| `int zx_drop_capability(unsigned int mask)` | 127 | Irreversibly clears capability bits from the caller and its child mask; returns `0` or `-1`. |
| `int zx_set_child_capabilities(unsigned int mask)` | 128 | Selects the capability mask inherited by future children from the caller; returns `0` or `-1`. |
| `int zx_handle_restrict(unsigned int type, int handle, unsigned int rights)` | 129 | Narrows rights on a channel/pipe/shared-memory handle; rejects grants and unknown bits; returns `0` or `-1`. |
| `int zx_channel_send_handle(int channel, const void *message, zx_size_t length, const zx_handle_info *info)` | 130 | Sends a 1-256 byte message with one attached channel/pipe/shared handle; returns `0` or `-1`. |
| `int zx_channel_receive_handle(int channel, void *message, zx_size_t capacity, zx_handle_info *info)` | 131 | Receives a message and installs any attached handle; returns message length, `0` when empty, or `-1`. |
| `int zx_audit_read(zx_audit_entry *entries, unsigned int capacity)` | 132 | Drains up to `capacity` audit records; requires `ZX_CAP_AUDIT`. Returns the number copied or `-1`. |
| `int zx_get_argv(char *buffer, zx_size_t capacity)` | 99 | Copies this process's double-NUL-terminated argv vector (including `argv[0]`) and returns its byte count, or `-1` if the buffer is too small. |
| `int zx_get_argv_string(unsigned int index, char *buffer, zx_size_t capacity)` | — | Copies one argv entry; returns its length, `0` when absent, or `-1` for an invalid/short buffer. |
| `int zx_get_env(char *buffer, zx_size_t capacity)` | 100 | Copies this process's double-NUL-terminated environment vector and returns its byte count, or `-1` if the buffer is too small. |
| `int zx_get_pid(void)` | 41 | Returns the current process identifier. |
| `int zx_net_poll(void)` | 42 | Processes up to four queued network frames; cooperative network apps should call this while waiting for I/O. `zx_yield()` also polls before giving up its time slice. |
| `int zx_dns_resolve(const unsigned char *hostname, unsigned int hostname_length, unsigned char address[4])` | 62 | Resolves a length-delimited DNS hostname to IPv4; names are limited to 253 bytes. |
| `int zx_ping(const unsigned char address[4])` | 63 | Sends one ICMP echo request and returns the round-trip time in system ticks, or `-1`. |
| `int zx_net_get_config(zx_net_config *config)` | 98 | Copies the current IPv4 address, netmask, gateway, DNS, MAC, prefix length and DHCP-source flag into a caller-provided `zx_net_config`. |
| `int zx_tcp_listen(unsigned short port)` | 43 | Starts one nonblocking TCP listener owned by the calling process. Port 2307 is reserved for the read-only status service. |
| `int zx_tcp_accept(void)` | 44 | Legacy API: returns `1` for a new connection, `0` while waiting, or `-1` on error. Use the handle API for multiple clients. |
| `int zx_tcp_receive(unsigned char *buffer, unsigned int capacity)` | 45 | Legacy receive from the first accepted connection; returns `0` when empty and `-2` at peer EOF. |
| `int zx_tcp_send(const unsigned char *buffer, unsigned int length)` | 46 | Legacy send on the first accepted connection. Returns `0` while a segment awaits ACK or the peer window is zero; may return a partial byte count when the peer window is smaller than the request. |
| `int zx_tcp_close(void)` | 47 | Legacy close for the first accepted connection and listener. Process exit/fault releases all owned connections. |
| `int zx_tcp_accept_connection(void)` | 48 | Handle API: returns a positive connection handle, `0` while waiting, or `-1` on error. Up to four clients per listener. |
| `int zx_tcp_receive_connection(unsigned int handle, unsigned char *buffer, unsigned int capacity)` | 49 | Nonblocking receive for that handle, up to 512 bytes per call; returns `0` when empty and `-2` at peer EOF. A peer half-close still permits local sends. |
| `int zx_tcp_send_connection(unsigned int handle, const unsigned char *buffer, unsigned int length)` | 50 | Sends up to 512 bytes on that handle, bounded by the peer's advertised window. Returns `0` while its prior segment awaits ACK or the peer window is zero; may return a partial byte count. |
| `int zx_tcp_close_connection(unsigned int handle)` | 51 | Starts graceful FIN shutdown after queued data is acknowledged. The handle stops accepting sends immediately; the kernel keeps the slot through FIN acknowledgment and a two-second TIME_WAIT. The listener remains active. |
| `int zx_random(unsigned char *buffer, unsigned int length)` | 52 | Fills 1–256 writable bytes from CPU RDRAND. Returns `0` or `-1`; fails when unsupported or after ten unsuccessful instruction retries, with no predictable fallback. |

`zx_net_config` is a packed 30-byte structure declared in `src/abi/syscall.h`;
`prefix` is the IPv4 prefix length and `dhcp` is 1 when the address came from
the boot-time DHCP lease, 0 for the static fallback.

The optional HMAC-DRBG in `src/user/crypto/hmac_drbg.h` seeds from `zx_random`,
limits generated output to 64 KiB per call, and reseeds after 1 MiB. Add both
`sha256-user.o` and `hmac-drbg-user.o` when linking an application that uses it.

The QEMU launcher connects the emulated PC speaker to the PulseAudio backend by
default. Set `ZXFUSION_AUDIO_DRIVER=pipewire` (or `alsa`, `sdl`) to select a
different host backend; `none` disables host audio output. For diagnostics,
`ZXFUSION_AUDIO_DRIVER=wav` records QEMU output to `build/qemu-audio.wav`;
`ZXFUSION_AUDIO_WAV` overrides that path.
| `unsigned long zx_ticks(void)` | 13 | Returns the 100 Hz system tick counter. |
| `int zx_put_char(int character)` | 4 | Echoes one printable character, Backspace, or Enter in the app console. |
| `int zx_read_file(const char *path, char *buffer, zx_size_t capacity)` | SDK over 81–85; legacy ABI 5 | Reads a complete file, up to 2 MiB; link `file-io-user.o`. |
| `int zx_write_file(const char *path, const char *buffer, zx_size_t length)` | 6 | Replaces an existing, equally sized `.BAS` or `.DAT` file in `/HOME`. |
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
registers (`RDI`, `RSI`, `RDX`, `RCX`, up to four arguments). Apps enter the
kernel with `int 0x80`. ABI constants
and the version marker are shared through `src/abi/syscall.h`.
ABI v2 includes the argv/env calls, wait/kill/exit-status and priority support,
the eight-process table, user heap, message channels, stream pipes, shared
memory, capability masks, per-handle rights, capability handle transfer and
the kernel audit ring and ZXFM path delivery through `argv[1]`;
`ZXOS_ABI_VERSION` is now 2.
The legacy
`zx_basic_take_path`/`zx_spectrum_take_path`/`zx_playwav_take_path` syscalls
were removed, and `zx_beep_us` moved from the colliding number 91 to 114.
`zx_take_chain_target()` (syscall 133) lets the top-level USHELL consume one
pending child chain request. It returns `ZX_CHAIN_BASIC`, `ZX_CHAIN_SPECTRUM`,
`ZX_CHAIN_PLAYWAV` or `ZX_CHAIN_FILE_MANAGER`, writing the file path for the
first three; other processes cannot query the chain mailbox. USHELL uses it to
run a chained child before redrawing its transcript and to restore the file
manager after a BASIC/ZX48/PLAYWAV run.
`zx_chdir()` (syscall 134) changes the active console current directory after
resolving and validating the path; child applications inherit it.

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
`SAVE "/HOME/PROGRAM.BAS"` saves
the current program with atomic file replacement. Expressions support signed integers, the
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
creates or atomically replaces a named file under `/HOME`; `LOAD` reads numbered BASIC
source from either FAT16 volume, including the read-only `/MNT/VDISK` snapshot.
Ready-to-run examples live in `/MNT/VDISK` and exercise loops, branching, input,
and subroutines. Applications can poll
`zx_get_key` directly when they need event-style input instead of a complete
line. BASIC's `SCREEN$(row,column)` reads the tracked 32×24 text cells using
zero-based Spectrum coordinates. It reflects BASIC text output, `CLS`, `PRINT
AT`, and scrolling, but does not convert arbitrary bitmap art back into
characters.

Native applications can enumerate FAT16 directories with `zx_list_directory`.
It returns up to 32 entries with 8.3 display names and a directory flag. The
`ZXFM.ELF` sample uses this API to browse two paths and preview files. Its
`zx_copy_file` call streams a file into a new directory entry
on a writable VFS volume; a source file may come from `/MNT/VDISK`. `zx_move_file`
moves an existing entry between directories on the same volume without copying
the data, or copies then deletes for a move between writable volumes. A failed
cross-volume deletion can leave both copies; this operation is not atomic. Both calls fail if the destination name already exists. The VDisk is read-only.
`zx_copy_file_overwrite` (syscall 95) and `zx_move_file_overwrite` (syscall 96)
replace an existing destination file and are used by shell `cp`/`mv`; they reject
directory destinations and copies/moves onto the same path. Same-volume
overwrite moves delete the old destination before moving, so they are not atomic
either. Full-screen text applications can call `zx_console_clear` to clear
the app display area, `zx_console_rows` to query the usable row count, and
`zx_console_draw_at` to paint colored text spans at checked cell coordinates.
The row count excludes the system header and shell prompt, so text apps can
scroll within the visible area instead of drawing into the shell prompt. The
kernel restores the shell display when the application exits.

`zx_delete_path` removes a file or an empty directory on a writable VFS
volume. It refuses to modify the read-only VDisk and does not delete
directories recursively.

The ZX display uses a 256x192 bitmap and a 32x24 attribute map with 8x8 color
cells. The bitmap bytes use the classic Spectrum interleaved row layout. The
screen is enlarged with nearest-neighbor pixels and centered in the framebuffer.
The SDK provides the same screen to native apps. `zx_get_key` also returns
`ZX_KEY_UP`, `ZX_KEY_DOWN`, `ZX_KEY_LEFT`, `ZX_KEY_RIGHT`, `ZX_KEY_HOME`,
`ZX_KEY_END`, `ZX_KEY_PAGEUP`, `ZX_KEY_PAGEDOWN`, `ZX_KEY_DELETE`,
`ZX_KEY_INSERT`, `ZX_KEY_ESCAPE`, `ZX_KEY_F2` through `ZX_KEY_F10`, and
`ZX_KEY_BREAK`. Shifted arrows return `ZX_KEY_SHIFT_UP/DOWN/LEFT/RIGHT`;
Ctrl+Insert, Shift+Delete and Shift+Insert return `ZX_KEY_COPY`, `ZX_KEY_CUT`
and `ZX_KEY_PASTE`.
For raster border effects, `zx_gfx_border_raster(lines, right, first_line,
total_lines)` (syscall 91) submits one border colour per Spectrum scanline and
a separate right-border colour for each of the 192 visible lines; the kernel
renders those bands around the current screen bitmap.
`zx_gfx_border_raster_detail(lines, right, detail, layout)` (syscall 92) adds
24 samples per visible line for the left and right border; `layout` packs
`first_line`, `total_lines` (9 bits), and the sample count.
`zx_gfx_border_raster_full(const zx_border_full_frame *frame)` (syscall 93)
sends per-T-state border colours for every scanline; `zx_gfx_scale(scale)`
(syscall 94) overrides the bitmap scale (0 restores the automatic scale).
ZX48 submits the full frame every frame and uses F4 to switch between the
automatic 4x view and a 3x full-frame view with taller top/bottom borders.
The `DRAW.ELF` sample combines these calls into a keyboard-controlled paint
screen: arrows or Caps Shift+5/6/7/8 move a blinking 8x8 cursor, Space paints,
C cycles ink colors, and Esc returns to the shell. Launch it with
`RUN /USR/BIN/DRAW.ELF`.

`PROTECT.ELF` is an intentional fault-injection app for checking user/kernel
boundaries. Run `RUN /USR/BIN/PROTECT.ELF` and choose `1` to read kernel memory, `2` to write its
read-only code page, or `3` to read an unmapped address. Each selection should
fault the app, reclaim its mapped pages, and return to the shell; the kernel
reports `USER APP FAULTED - KERNEL RECOVERED`.

BASIC adds `INK n`, `PAPER n`,
`CLS`, `PLOT x,y`, and `DRAW dx,dy`; `DRAW` starts at the most recent plot or
line endpoint. BASIC uses the Spectrum lower-left coordinate origin. Native
SDK pixel calls use the usual top-left origin. `LOAD "/MNT/VDISK/GRAPHICS.BAS"` loads
a ready-to-run graphics example.

BASIC also supports the 21 safe user-defined graphics characters. `USR "A"`
through `USR "U"` return virtual addresses in the UDG bitmap area; `POKE`
writes individual bitmap bytes there, and string markers `\a` through `\u`
draw the corresponding 8×8 glyph. `zx_gfx_set_udg()` exposes the same glyph
upload operation to native applications.

Each text console keeps its own latest 16 non-empty commands in
`/VAR/LOG/SHELL.HST`, `/VAR/LOG/SHELL2.HST` or `/VAR/LOG/SHELL3.HST` on the
FAT16 volume. Use the Up and Down arrow keys to browse the active console's
history; it survives reboot and is independent of the BASIC program buffer.
Image rebuilds preserve these files; the complete `/HOME` tree lives on its
persistent disk.

The PS/2 scan-code translator tracks left and right Shift and Ctrl separately.
Caps Lock toggles once per physical press, ignoring typematic repeat make codes.
Run `LOAD "KEYTEST.BAS"` in BASIC to inspect key characters and codes while
checking Shift and Caps Lock behavior interactively. When a native app asks to
open a BASIC source through `zx_basic_open()`, the system launches BASIC with
the absolute source path as `argv[1]` and returns to ZXFM with its saved
navigation state after BASIC exits. ZXFM uses the same handoff for Spectrum
files: `zx_spectrum_open()` queues an absolute `.SNA`, `.Z80`, `.SCR` or `.ROM`
path and the kernel launches ZX48 with that path as `argv[1]`. Starting ZX48
directly without an argument leaves the startup path empty, so its interactive
path prompt remains available; the file-manager state is restored when the
ZX48 process exits.
PLAYWAV uses the same pattern for audio files: `zx_playwav_open()` (syscall 89)
queues a normalized `.WAV`, `.OGG` or `.STC` path and the kernel launches
PLAYWAV with that path as `argv[1]`. The shell's `PLAYWAV [PATH]` command also
passes the path as `argv[1]` and otherwise selects `/MNT/VDISK/PCMTEST.WAV`
(available when the optional external corpus is installed).
Native apps can read individual argument entries with `zx_get_argv_string()`.
PLAYWAV decodes Ogg Vorbis with the bundled fixed-point
Tremor decoder (1-8 channels, 8-192 kHz, same-format chained seekable files),
plays integer PCM 8/16/24/32-bit and 32-bit IEEE-float WAV files (including
`WAVE_FORMAT_EXTENSIBLE`), plays STC Sound Tracker modules through a native
50 Hz AY engine ported from ReVerieTracker, and sends the same mono 44.1 kHz
stream to AC'97.

## Building and installing

`make image` compiles the bundled C apps with Clang in freestanding mode, links
them with the SDK startup and syscall stubs, and places `HELLO.ELF` and
`BASIC.ELF` in `/USR/BIN` on the boot image. The shell can launch an app from its
current directory with `run NAME` or by path with `run /USR/BIN/NAME.ELF`.

This is an initial ABI and may evolve before it is treated as stable. The
console write limit and synchronous exit behavior are intentional constraints
of this prototype.

## Process-owned file handles

Link `file-io-user.o` alongside `user-syscall.o` for the whole-file SDK wrapper.
Existing binaries can continue using syscall 5. Newly linked BASIC, ZX48, ZXFM
and SSHD use handles through `zx_read_file`; atomic replacement remains separate.

- `zx_file_open(path, flags)` (81): returns a handle >= 3, or -1.
  Combine `ZX_O_READ`, `ZX_O_WRITE`, `ZX_O_CREATE`, `ZX_O_TRUNC`, `ZX_O_APPEND`.
  Create/truncate/append require write access; read or write must be specified.
- `zx_file_read(fd, buffer, length)` (82): byte count, zero at EOF, or -1.
- `zx_file_write(fd, buffer, length)` (83): byte count or -1. Append writes at EOF
  even after seek. A call transfers at most `ZX_FILE_IO_MAX` (65536) bytes.
- `zx_file_seek(fd, offset, whence)` (84): new signed 64-bit position or -1.
  Whence is `ZX_SEEK_SET`, `ZX_SEEK_CUR`, `ZX_SEEK_END`; no seeking past EOF.
- `zx_file_resize(fd, size)` (97): zero or -1. Changes the file length, growing
  with zero bytes or truncating; requires a writable handle and no other open
  handle to the same file. Resize is not transactional.
- `zx_file_close(fd)` (85): zero or -1. Handles belong to the calling process;
  there are 8 per process and 32 globally, automatically reclaimed on exit.

Handles do not inherit across spawn. File reads require writable user buffers;
writes require mapped buffers. Generic handles cannot read SSH secrets.
Non-SSHD writable opens are restricted to `/HOME`. VDisk is read-only.
An open writer excludes other opens of that file; readers may share it.
Legacy mutations also reject files with open handles. These are native ZX Fusion
semantics, not POSIX descriptor/errno compatibility.
