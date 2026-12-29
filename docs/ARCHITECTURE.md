# ZX Fusion architecture direction

ZX Fusion has two complementary design targets:

1. **ZX Spectrum compatibility.** Spectrum BASIC programs and, ultimately,
   Spectrum machine-code software should see the behavior of a compatible
   Spectrum environment.
2. **A modern general-purpose operating system.** The system should organize
   files, applications, processes, and devices through a hierarchy similar in
   spirit to Linux, with protected user processes, private address spaces,
   preemptive scheduling, a VFS, networking, device drivers, security and a
   path to SMP/threads.

The Spectrum target defines the software-visible machine. The Linux reference
defines how users navigate and run the system. ZX Fusion is not a Linux
distribution and this direction does not require the Linux or POSIX ABI.

The two goals are equal. Spectrum compatibility is a user-space workload that
runs on the modern OS; the kernel also serves native applications, storage,
networking, SSH and future multi-core/multiuser features.

## Modern OS direction

ZX Fusion is developed as a modern general-purpose OS, not only as a Spectrum
runtime. The modern-OS track shapes the kernel and system services:

- protected ring-3 processes with private CR3 address spaces, lazy BSS,
  NX/read-only kernel pages and fault recovery;
- a preemptive round-robin scheduler with a 100 Hz HPET timer (legacy
  replacement mode, PIT fallback) and HPET/PIT sub-tick clock for blocking
  PC-speaker timing, plus UEFI boot and PCI device discovery;
- a VFS with explicit mounts, persistent `/HOME`, read-only snapshots and
  process-owned streaming handles;
- AHCI, AC'97 and E1000 drivers, DHCP-configured IPv4 with on-link/default
  routes, ARP/ICMP, bounded TCP and SSH/SFTP/SCP;
- ACPI discovery through the UEFI configuration table: RSDP, RSDT/XSDT, FADT,
  DSDT `_S5`, HPET table, PM1a/PM1b control blocks and the FADT reset register,
  with HPET timer 0 as the 100 Hz system tick (PIT fallback), the HPET main
  counter for sub-tick PC-speaker timing, and local shell `shutdown`/`poweroff`
  and `reboot`;
- FXSAVE64 context preservation for x87/SSE; CR4.OSXSAVE is cleared at boot so
  AVX/XSAVE are explicitly outside the ABI;
- SMEP and SMAP when supported: ELF rejects W+X user segments, SMAP user-memory
  access is permitted only during syscall dispatch, and interrupt/exception
  entry clears AC.
- Kernel and native apps are built with `-fstack-protector-strong` and a global
  stack guard. `entry.S` initializes the kernel guard from RDRAND/CPUID before
  the first C call; the user runtime initializes its per-process canary from
  `zx_random` before `zx_main`. The UEFI loader remains built without stack
  protection.
- Kernel KASLR chooses one of 32 prelinked 64 KiB-spaced layouts at boot; user
  ELF images are loaded at a random bias using retained relocation sections,
  and stack/heap bases are randomized per process. CPU feature fallbacks and
  their limitations are documented in [CPU_FEATURES.md](CPU_FEATURES.md).

Process/SDK ABI v2 is complete (argv/env, wait/join/kill, priority, eight slots,
user heap, message channels, blocking wait and ZXFM argv handoff are
available). IPC base mechanisms are complete: message channels, handle
inheritance and rights/transfer, blocking single-handle and wait-any,
nonblocking select, stream pipes, shared-memory mappings and per-process
capability masks. The next modern-OS milestones are SMP and threads, user accounts and
permissions, security hardening (kernel KASLR, user image ASLR, stack and
heap-base ASLR, guard page, stack canaries, per-process FS/NET/PROC/AUDIT
capability masks, per-handle rights/transfer and the kernel audit ring are
present; CPU feature fallbacks are documented), ACPI
suspend/resume, APIC timer and device management, a modern filesystem
engine and production TCP reliability. The detailed staged plan is in
[TODO.md](TODO.md).

Spectrum CPU, ROM, ports, tape and model-specific hardware belong to user-space
compatibility processes such as `ZX48.ELF`. The native kernel supplies generic
memory, scheduling, file, display and input services. For example, the kernel
reports held keyboard scan codes and local game controls. A shared user-space
module maps them to Spectrum keyboard rows and the Kempston port for ZX48 and
BASIC. The older Spectrum keyboard matrix syscall remains for existing binary
compatibility. Spectrum bitmap rendering still contains compatibility behavior
in the kernel and is a migration candidate as the user-space device model
matures.

## System organization

- A single root namespace contains system files, applications, and mounted
  storage volumes. Applications use paths and can be launched by the shell or
  file manager.
- The kernel owns hardware, memory, process scheduling, and system calls.
  User applications use those services through the ZX Fusion SDK.
- Shell commands and interactive tools are ordinary system applications where
  practical, rather than special modes tied to one working directory.
- Spectrum programs should run inside a compatibility environment exposed as a
  process. That keeps Spectrum behavior separate from the kernel while still
  allowing files and lifecycle to follow the host OS model.

These are architectural goals. Current limitations, including the single-CPU
scheduler without threads, eight process slots, FAT16 storage without
ownership/permissions or journaling, the early TCP stack, missing ACPI
suspend/resume and APIC timer, the read-only `/MNT/VDISK` snapshot, partial BASIC compatibility,
and remaining Spectrum timing and peripheral differences, are documented in the
relevant subsystem guides.

## Spectrum compatibility path

Compatibility should be measured against documented Spectrum behavior and
programs, not only by using familiar command names. The staged work is:

1. Complete BASIC language, keyboard, screen, graphics, and sound behavior.
2. Define compatible file and tape-image loading and saving without exposing
   host hardware addresses directly to programs.
3. Expand the initial 48K Z80 execution environment with accurate Spectrum
   memory, I/O, ROM, timing, tape loading, and sound behavior.
4. Extend the model for 128K memory paging and hardware, then use a compatibility
   suite to find remaining timing and peripheral differences.

### Z80 flag and MEMPTR fidelity

The Z80 core has an internal Q-latch that stores the previous F value after a
flag-writing instruction, NMOS SCF/CCF X/Y handling, C±1 block-input
arithmetic, repeated block-instruction extra-cycle flags, and MEMPTR/WZ
behavior. This state is internal to the CPU and is not written to SNA or Z80
snapshot formats. Pending INT/NMI requests and the post-EI interrupt delay are
also CPU execution state, not fields in either snapshot format; restoring a
snapshot therefore cannot resume that interrupt boundary exactly. All six host
`z80test-runner` suites now pass, including the
strict flags, full, CCF, and MEMPTR suites. Explicit PULSE/TZX waveform loading
is available for custom EAR loaders. The next compatibility work is VM coverage
of a license-cleared machine-code/game corpus with golden screen/audio frames,
broader TZX control-flow support, and the remaining ULA/peripheral/timing
details tracked in [TODO.md](TODO.md).
The block-I/O formulas follow section 4.3 of the
[Undocumented Z80 Documented](https://www.z80.info/zip/z80-documented.pdf).
Repeated block instructions expose their internal repeat interval through the
same `bus_cyc` phase used by ULA contention; host coverage is provided by
`make test-z80-block-repeat-wait`. `OUTI` and `OUTD` place the post-decrement
B value on the high half of the port address; the repeat test asserts this
because +3DOS uses `OUTI` to reach FDC data port `0x3FFD`.

The native BASIC work continues. ZX48 already provides 48K, 128K, original
+2 and +3 memory models, ROM execution, +3 FDC/DSK support, direct TAP block
loading, and SNA/Z80 snapshots.
Timing and hardware compatibility still require broader program coverage. The BASIC feature matrix is maintained in
[BASIC compatibility](BASIC_COMPATIBILITY.md). The
[Fuse reference review](FUSE_REFERENCE.md) records useful implementation
boundaries and licensing constraints. The [ZX48 runtime](ZX48_RUNTIME.md)
describes the verified Z80 execution path and missing hardware behavior.

## Linux-inspired system path

The existing shell, path handling, FAT16 volumes, native applications, and
process scheduler are the base for a more complete hierarchy. Future storage
and application work should preserve one path namespace and explicit mount
points. Future compatibility runtimes should remain user processes and use
kernel services for storage, scheduling, and devices.

## Local terminals and multiplexing

The local shell is kernel-side by default; opt-in USHELL sessions can run as
persistent per-console user-space shells. Three text virtual consoles keep
separate framebuffer snapshots, input-line state, command histories and current
directories, plus per-console text-screen cells/attributes, graphics state,
full-screen input buffers and foreground ownership; `Ctrl+Alt+F1..F3` or
shell `CONSOLE N` switches the active console. Kernel-shell native apps and
USHELL sessions run asynchronously under a per-console foreground manager;
their processes, including graphics children, pause and resume on switch.
Processes record their bound console, but console, keyboard and graphics APIs
still operate on the active console rather than routing through that binding.
Full-screen applications run over an alternate shell screen that
is restored on normal exit while their lines remain in the scrollback history.
Process-owned PTY objects can attach local or SSH children and
exchange byte streams, but they are not screen consoles. The first reusable
TTY slices are implemented: PTYs embed `zx_tty`, and every local console embeds
`zx_tty` for its queued input path; an opt-in user-space shell prototype also
uses the SDK line editor, launches `/USR/BIN` children, and can run as a
persistent shell on each console. The next terminal steps are default/
auto-started per-console shells, background execution with process-bound
console APIs, kernel screen snapshots for USHELL child applications, routing
local console output through the queued TTY path, and adding a native
multiplexer instead of porting upstream tmux.
Native full-screen applications need per-console or
per-pane console objects rather than raw ANSI byte streams. The staged design,
options and tmux assessment are documented in [TERMINAL.md](TERMINAL.md).

## Process and CPU model

The current scheduler is preemptive and switches among user processes on one
CPU. It does not yet provide threads within a process or symmetric
multiprocessing (SMP). Kernel services and device drivers use shared global
state without SMP locks, so starting multiple cores before introducing locking
and per-CPU state would risk races and memory corruption.

The next safe concurrency stages are: add per-CPU scheduler/interrupt state and
kernel spinlocks; parse ACPI MADT and initialize local APICs; bring up secondary
CPUs and schedule processes across them; then add process-shared address spaces
and thread lifecycle APIs. Threads should be built on a multi-core-safe process
model, not enabled by treating existing processes as threads.

ELF user processes now map file-backed pages at load time and defer pure BSS
zero-fill pages until first access. The page-fault handler allocates and clears
the requested page, checks the segment's write/execute permissions, and resumes
the interrupted user context. System-call pointer validation also materializes
lazy pages before the kernel reads or writes those buffers. This reduces
startup allocation for programs with large static buffers while preserving
zero-initialized memory semantics.

The 10.75-11 MiB portion of the user window is a 256 KiB shared-mapping
window. The 11-12 MiB portion contains a 960 KiB page-granular anonymous heap,
a guard page and a 64 KiB stack window; ELF images must end below 10.75 MiB.
The UEFI loader reserves 2-8 MiB, selects one of 32 prelinked kernel layouts in
64 KiB steps and keeps the boot/TSS stacks at fixed top addresses; native ELF
images retain relocation sections and receive a random page-aligned load bias
inside the 8-10.75 MiB image window. Absolute addresses in hand-written code
that are not covered by ELF relocations are therefore not supported.
Each process maps its 32 KiB stack at one of eight randomized page offsets,
leaving the page below the chosen stack unmapped, and reserves a random
0-63-page base region in its heap. Each process tracks allocated heap pages in
a bitmap. `zx_alloc` finds a free run, maps
zeroed writable non-executable pages and returns a page-aligned address;
`zx_free` unmaps and returns the pages to the physical allocator.
Address-space destruction reclaims process-owned image/heap/stack pages;
shared-memory leaves stay owned by their object reference counts.

IPC message channels are referenced-counted kernel objects. Each process has an
eight-entry local handle table; `zx_spawn` copies the parent's table into the
child and increments channel references. A channel queues up to eight messages
of at most 256 bytes. Closing a handle or exiting a process releases its
references; the object is destroyed when the last reference disappears.
`zx_channel_wait` blocks a process with a tick timeout or
`ZX_CHANNEL_WAIT_FOREVER`; send/destroy wakes waiters through the saved
syscall frame. `zx_channel_select` maps a handle bitmask to the subset with
queued messages without blocking; `zx_channel_wait_any` blocks on such a mask
and returns its ready subset. Stream pipes add a separate referenced-counted
one-way buffered object with inherited read/write endpoints, 4096-byte
capacity, nonblocking read/write, EOF after the last write end closes and
blocking read/write readiness waits. Shared-memory objects add referenced-
counted multi-page ranges mapped into a per-process 256 KiB window with
inherited handles. Processes also carry an FS/NET/PROC/AUDIT capability mask:
`zx_set_child_capabilities` selects the mask inherited by future children
without changing the parent's own rights, `zx_drop_capability` irreversibly
clears bits, and the syscall dispatcher rejects filesystem/network/process/
audit-read calls whose capability is absent. Per-handle rights on channels, pipes and
shared memory can be narrowed with `zx_handle_restrict`, and mapping a shared
handle without write rights is read-only. `zx_channel_send_handle` attaches one
handle descriptor with a message, transfers a reference and preserves or
narrows rights; `zx_channel_receive_handle` installs a new local handle.
Normal receive refuses handle-carrying messages, channel destruction releases
queued references, and channel-handle transfer rejects queue cycles. A
64-entry kernel audit ring records process spawn/exit, capability changes,
handle restrictions and handle transfer; `zx_audit_read` drains entries and
requires `ZX_CAP_AUDIT`.

### Interrupt register preservation

Every exception, IRQ and system-call frame has an aligned 512-byte FXSAVE64
image immediately below its existing general-register frame. FXRSTOR64 restores
x87, MXCSR and all sixteen XMM registers before returning or selecting another
process. Newly created tasks start with an empty x87 stack, zero XMM registers
and default control words. This also protects compiler-generated SSE copies
when a lazy BSS page fault occurs in the middle of a user instruction stream.
The ABI explicitly disables AVX/XSAVE: kernel startup clears CR4.OSXSAVE (and
therefore CPUID.1:ECX.OSXSAVE), so AVX/XSAVE instructions fault instead of
silently losing state in the FXSAVE64 context format. The scheduler idle loop
uses a dedicated stack, so a resumed process cannot overwrite a suspended
idle frame with its next syscall.

The raw kernel binary excludes the NOLOAD BSS section. Kernel entry explicitly
zeros that section on every boot, including warm resets.

For guest verification, `make fpu-context-app` builds `build/FPUTEST.ELF`.
Copy it to `vdisk/` before starting the VM and run
`RUN /MNT/VDISK/FPUTEST.ELF` alongside the background SSHD. It must report
`FPU CONTEXT PASS: LAZY FAULT, IRQ, SYSCALL, SLEEP, AVX OFF` after checking lazy
allocation, IRQ preemption, system calls, sleeps and CPUID OSXSAVE being clear.
`make test-basic-snake` runs the unmodified external
`external/vdisk/SNAKE10.TAP` through the host interpreter/display model, checking walls,
input, food and repeated RUN in both display modes.

## Storage implementation

The kernel now routes file operations through VFS mount resolution and a driver
operation table. FAT16 serves `/`, persistent `/HOME`, and read-only `/MNT/VDISK`.
Process-owned streaming handles supplement the compatible whole-file ABI.
User programs consume the SDK; mount routing and FAT allocation stay in the
kernel. No filesystem daemon has been embedded in the kernel. ext4/Btrfs,
a generic block cache, asynchronous disk I/O and SMP synchronization remain
future work. The current kernel serializes filesystem calls on one CPU.
