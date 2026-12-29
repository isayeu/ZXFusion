# Changelog

## 2026-12-29 — DEC_TO_FP literal ROM oracle

- Capture raw five-byte `DEC_TO_FP` results from 48.ROM through tokenized `VAL` strings and a trace checkpoint at `PC=0x2695`, without QMP input into the ROM editor.
- Add a 36-case integer/fraction/E-format literal matrix covering rounding, the short-integer/full-float transition and boundary exponents; `make test-basic-numeric` checks the host against `tests/data/zx48-dec-to-fp-rom.txt`.
- Add `make test-zx48-dec-to-fp-rom` to regenerate and compare the literal oracle.
- Isolate the open DIV guard-rounding case `1E-20` (ROM `3E 3C E5 08 64` vs host `...63`) and keep it with the DIV TODO instead of the passing literal matrix.
- Remove the stale TODO statement that the scalar evaluator still needed a `zx48_fp` port; document the completed literal coverage and remaining chained-operation gaps.

## 2026-12-26 — USHELL child application chains

- Add `ZX_SYS_TAKE_CHAIN` (syscall 133) and `zx_take_chain_target()` so the top-level USHELL can consume pending BASIC, ZX48, PLAYWAV and file-manager chain requests.
- Preserve child chain requests for USHELL children and clear them for ordinary foreground children, keeping kernel-shell app chains unchanged.
- Make USHELL launch chained child applications and redraw its transcript once after the final child; file-manager state restore still applies.
- Add `ZX_SYS_CHDIR` (syscall 134) so USHELL's `cd` updates the console cwd inherited by child applications.
- Add `test-ushell-chain-vm.py` for `USHELL -> ZXFM -> BASIC -> ZXFM -> USHELL`.

## 2026-12-26 — Unified per-console foreground applications

- Route every kernel-shell application launch through the per-console foreground manager instead of a blocking foreground-root loop.
- Preserve application screens and pause/resume all foreground processes on console switches, including native full-screen and graphics applications.
- Service app chains (`ZXFM` to `BASIC`/`ZX48`/`PLAYWAV` and back) from the main loop across console switches.
- Keep the kernel shell idle loop from alternating with a live foreground app on every timer tick, so polling code such as BASIC `PAUSE` sees consecutive ticks; the shell still runs for switch requests and after app exit.
- Add `test-console-app-vm.py` for switching away from and back to a kernel-shell-launched `ZXFM` process.

## 2026-12-26 — Per-console user-space shells

- Start a persistent `USHELL` per console with the `ushell` command and keep kernel-shell fallback on consoles without one.
- Pause and resume per-console foreground processes when switching consoles, preserving their screen buffer, cwd, transcript and children.
- Move console-switch chord detection into the keyboard IRQ and remove those keys from app input while switching.
- Add `test-console-shell-vm.py` for independent shells, switching during a full-screen child, and shell exit/relaunch.

## 2026-12-26 — Direct program names and USHELL app launch

- Resolve bare `/USR/BIN` program names in the kernel shell, so `zx48`, `ushell` and other installed apps start without `RUN` or a full path.
- Teach `USHELL` to launch `/USR/BIN` children with arguments, wait for them, reset console/graphics state and redraw its transcript.
- Extend `test-ushell-vm.py` with bare-name launch, explicit `run`, argument passing and return from a full-screen ZXFM child.

## 2026-12-26 — User-space shell prototype

- Add the opt-in `USHELL.ELF` foreground application with file-system commands, hostname, uptime, echo, clear and exit.
- Share the SDK line-input helper for the user-space shell prompt and commands.
- Add `test-ushell-vm.py` and include the app in the boot image.

## 2026-12-26 — Per-console TTY input

- Give each text virtual console its own `zx_tty` object and queued input path.
- Route local keyboard events through the per-console TTY queue into the shared line editor.
- Keep local console output on the existing direct renderer for now.

## 2026-12-26 — Reusable TTY core

- Add `src/kernel/tty.[ch]` with input/output rings, line editing, echo and ownership flags.
- Embed `zx_tty` in process-owned PTY objects and use the same line editor for the local console input line.
- Add the host-side `make test-tty-editor` regression.

## 2026-12-26 — Optional external Spectrum corpus

- Move third-party Spectrum ROMs, games, audio samples, the +3 test disk and their golden frames out of the core repository into an ignored `external/` corpus with documented sources and terms.
- Overlay `external/vdisk` into the default `/MNT/VDISK` snapshot while leaving the core `vdisk/` project-owned.
- Make external-asset VM tests and host targets print `SKIP:` when their optional files are absent.

## 2026-12-26 — Kernel and image ASLR

- Add 32 prelinked kernel layouts at 64 KiB spacing; the UEFI loader reserves the 2-8 MiB region, chooses a random layout, logs the base and enters it with fixed boot/TSS stacks.
- Retain ELF relocation sections for native applications; the kernel loader picks a page-aligned random image bias, applies absolute relocations across page boundaries and validates the final image extent.
- Cache the current FAT sector while scanning for free clusters in `create_copy`, avoiding one disk read per allocated cluster after the image grows with the KASLR layouts.
- Add `scripts/test-kaslr-vm.py` and extend `ASLRTEST.ELF`/`scripts/test-aslr-vm.py` with image-base checks.
- Document CPU feature fallbacks and limitations in `docs/CPU_FEATURES.md`.

## 2026-12-26 — Kernel audit ring

- Add a 64-entry `zx_audit_entry` ring for process spawn/exit, capability drops, child-capability selection, handle restriction and handle transfer.
- Add `ZX_CAP_AUDIT` and `ZX_SYS_AUDIT_READ` (`132`) to drain audit records; restricted children without the capability cannot read them.
- Add `AUDTEST.ELF` and `scripts/test-audit-vm.py` for audit events and gating.

## 2026-12-26 — Capability handle transfer

- Add `ZX_SYS_CHANNEL_SEND_HANDLE` (`130`) and `ZX_SYS_CHANNEL_RECEIVE_HANDLE` (`131`) for attaching one channel/pipe/shared handle to a message.
- Transfer object references and rights across channels, refuse normal receive on handle messages, reject channel-queue cycles and release queued handles on channel destruction.
- Add `XFRTEST.ELF` and `scripts/test-handle-transfer-vm.py` for channel/pipe/shared transfer, lifetime, rights, cycle and normal-receive checks.

## 2026-12-26 — Per-handle rights

- Add inherited channel, pipe and shared-memory rights masks and `ZX_SYS_HANDLE_RESTRICT` (`129`) for subset-only narrowing.
- Enforce channel send/receive/wait, pipe read/write/wait and shared-map rights; shared mappings without write rights are read-only.
- Add `RTTEST.ELF` and `scripts/test-rights-vm.py` for channel/pipe rights, read-only shared faults and MAP denial.

## 2026-12-26 — Capability masks

- Add per-process `ZX_CAP_FS`, `ZX_CAP_NET` and `ZX_CAP_PROC` masks with inheritance through a parent-selected child mask.
- Enforce capability groups in syscall dispatch and add `ZX_SYS_GET_CAPABILITIES` (`126`), `ZX_SYS_DROP_CAPABILITY` (`127`) and `ZX_SYS_SET_CHILD_CAPABILITIES` (`128`).
- Add `CAPTEST.ELF` and `scripts/test-cap-vm.py` for restricted-child and parent-drop checks.

## 2026-12-26 — Heap-base ASLR

- Reserve a random 0-63-page base region in each process heap and vary the first allocation address.
- Extend `ASLRTEST.ELF` and `scripts/test-aslr-vm.py` with heap-window and heap-randomization checks.

## 2026-12-26 — Per-console graphics and input state

- Move ZX bitmap, UDG, border/scanline buffers, ink/paper/text/cursor state, graphics mode and full-screen text input buffers into a PMM-backed per-console graphics object.
- Initialize per-console defaults at console setup and keep kernel BSS below the boot stack (`_bss_end` 0x5d2ef0).

## 2026-12-26 — Alternate shell screen

- Save the shell framebuffer and output row before foreground application chains and restore them after normal full-screen/graphics exits.
- Keep application lines and shell history in the scrollback ring while the live shell screen returns.
- Extend `scripts/test-console-vm.py` with a shell-screen restoration check after ZXFM.
- Allocate per-console cell-pixel storage from PMM to keep kernel BSS below the boot stack.

## 2026-12-26 — Shared memory mappings

- Reserve a 256 KiB shared-mapping window at 10.75-11 MiB and keep ELF images below it.
- Add referenced-counted shared-memory objects, inherited handles, mapping into per-process windows and shared page-table leaves marked for teardown.
- Add `ZX_SYS_SHM_CREATE` (`122`), `ZX_SYS_SHM_MAP` (`123`), `ZX_SYS_SHM_UNMAP` (`124`) and `ZX_SYS_SHM_CLOSE` (`125`).
- Add `SHMTEST.ELF` and `scripts/test-shm-vm.py` for mapping, inheritance, cross-process visibility and unmap/remap.

## 2026-12-26 — Blocking pipe readiness

- Add `ZX_SYS_PIPE_WAIT` (`121`) and `zx_pipe_wait` for read/write readiness with polling, timeout and `ZX_PIPE_WAIT_FOREVER`.
- Wake pipe waiters from read/write progress and endpoint closes.
- Extend `PIPETEST.ELF` and `scripts/test-pipe-vm.py` with timeout and blocking read-wake checks.

## 2026-12-26 — Stream pipes

- Add process-owned nonblocking stream pipes with inherited read/write handles and 4096-byte buffers.
- Add `ZX_SYS_PIPE_CREATE` (`117`), `ZX_SYS_PIPE_READ` (`118`), `ZX_SYS_PIPE_WRITE` (`119`) and `ZX_SYS_PIPE_CLOSE` (`120`).
- Add `PIPETEST.ELF` and `scripts/test-pipe-vm.py` for read/write, EOF and inherited read-end checks.

## 2026-12-26 — Per-console screen state and foreground ownership

- Move text-screen cell pixels, ink/paper/native colors, attributes and full-screen mode into per-console state.
- Bind every process to its console and record the foreground owner for root applications.
- Preserve shell line scrollback while foreground applications run and exit.
- Extend `scripts/test-console-vm.py` with a ZXFM launch/exit scrollback check.

## 2026-12-26 — Console scrollback

- Record completed shell output lines in a 128-line per-console ring.
- PageUp/PageDown view older lines and restore the live console screen on return.
- Add the scrollback checks to `scripts/test-console-vm.py`.

## 2026-12-26 — Per-console shell history

- Move command history and history generation into per-console state.
- Persist console 1/2/3 histories in `/VAR/LOG/SHELL.HST`, `SHELL2.HST` and `SHELL3.HST`.
- Create and preserve the extra history files during image builds.
- Extend the console VM test with cross-console history isolation checks.

## 2026-12-26 — Text virtual consoles

- Add three local text consoles with per-console framebuffer snapshots, input lines, history drafts and current directories.
- Switch with `Ctrl+Alt+F1..F3` or the shell `CONSOLE N` command; refuse switching while a foreground application or graphics mode is active.
- Add contiguous kernel page allocation for console screen storage and the `scripts/test-console-vm.py` VM test.

## 2026-12-26 — Blocking multi-channel wait

- Add `ZX_SYS_CHANNEL_WAIT_ANY` (`116`) and `zx_channel_wait_any` for blocking on a channel handle mask.
- Extend `IPCTEST.ELF` and `scripts/test-ipc-vm.py` with ready, blocking, timeout and invalid-mask checks.

## 2026-12-26 — Channel select

- Add `ZX_SYS_CHANNEL_SELECT` (`115`) and `zx_channel_select`: a nonblocking bitmask query over channel handles 1..8.
- Extend `IPCTEST.ELF` and `scripts/test-ipc-vm.py` with empty/ready select checks.

## 2026-12-26 — Process/SDK ABI v2 freeze

- Deliver BASIC, ZX48 and PLAYWAV startup paths through `argv[1]`; add `zx_get_argv_string` and remove the legacy `*_take_path` syscalls.
- Move `zx_beep_us` from the colliding syscall number 91 to 114.
- Bump `ZXOS_ABI_VERSION` to 2.
- Make the ZX48/BASIC/PLAYWAV launch tests remove `/HOME/ZXFM.STA` from copied HOME images so persistent ZXFM state cannot select a different file.
- Link `zx48_fdc.c` into the ZX48 audio and pulse-ROM host tests.

## 2026-12-26 — ZXFM launches ELF applications

- Enter on a `.ELF` file now spawns it as a foreground child, waits for exit status, resets the native console and redraws ZXFM.
- F3 identifies ELF applications instead of opening them as text; F4 refuses to edit them.
- Add `scripts/test-zxfm-elf-vm.py` covering a ZXFM-launched `.ELF` that writes its result file.

## 2026-12-26 — Blocking channel wait

- Add `ZX_SYS_CHANNEL_WAIT`/`zx_channel_wait` with poll, finite tick timeout and `ZX_CHANNEL_WAIT_FOREVER`.
- Wake blocked processes through their saved syscall frame; channel close/destruction returns `-1`, timeout returns `0`.
- Extend `IPCTEST.ELF` and `scripts/test-ipc-vm.py` with blocking wake and timeout checks.

## 2026-12-26 — Stack canaries

- Build the kernel and native apps with `-fstack-protector-strong` and a global stack guard.
- Initialize the kernel guard in `entry.S` from CPUID/RDRAND before the first C call; initialize each user canary from `zx_random` in the runtime.
- Add `SSPTEST.ELF` and `scripts/test-ssp-vm.py` for a deliberate stack overflow caught by `__stack_chk_fail`.

## 2026-12-26 — Stack ASLR and guard page

- Randomize each process's 32 KiB user stack across eight page offsets in a 64 KiB stack window.
- Reserve a guard page below the stack window and shrink the user heap to 960 KiB; ELF images remain below 11 MiB.
- Add `ASLRTEST.ELF` and `scripts/test-aslr-vm.py` covering stack diversity, window bounds and the guard-page fault.

## 2026-12-26 — IPC message channels

- Add per-process message-channel handles inherited by spawned children, with reference counting and exit cleanup.
- Add `ZX_SYS_CHANNEL_CREATE/SEND/RECEIVE/CLOSE` and `zx_channel_*` SDK functions for queued 256-byte messages.
- Add `IPCTEST.ELF` and `scripts/test-ipc-vm.py` covering inheritance, send/receive, child exit and close.

## 2026-12-26 — User heap

- Reserve 11-12 MiB of the user window for a page-granular anonymous heap and keep ELF images below 11 MiB.
- Add `ZX_SYS_ALLOC`/`ZX_SYS_FREE`, `zx_alloc`/`zx_free`, a per-process page bitmap and zeroed writable non-executable pages.
- Add `HEAPTEST.ELF` and `scripts/test-heap-vm.py` covering allocation, isolation, writes, free/reuse and invalid operations.

## 2026-12-26 — Local process-owned PTYs

- Allow any process to create, attach, exchange bytes with and close PTYs; ownership remains PID-checked, and SSHD uses the same layer.
- Add `PTYTEST.ELF` and `scripts/test-pty-vm.py` covering child output, input, wait/exit status and close.

## 2026-12-25 — Process priorities

- Add process priorities 0..7 with inheritance and direct-child updates through `zx_set_priority`/`zx_get_priority`.
- Make the scheduler pick the highest-priority ready process, preserving round-robin order among equal priorities.
- Add `PRIOTEST.ELF` and `scripts/test-priority-vm.py` for default, self, inherited, child and invalid priority cases.

## 2026-12-25 — Process wait, exit status and kill

- Track each child's parent PID and queue exit results in the parent, so children can be reaped while the parent still collects their status.
- Add `ZX_SYS_WAIT` (103) and `ZX_SYS_KILL` (104), the blocking `zx_wait` SDK wrapper, `zx_kill`, `zx_exit_status`, and the `zx_process_status` ABI structure.
- Add `WAITTEST.ELF` and `scripts/test-wait-vm.py` covering exit statuses, wait-any, direct-child kill and invalid wait.

## 2026-12-25 — Eight process slots

- Increase the scheduler process table from four to eight slots; each slot keeps an independent address space, kernel stack, argv and environment.
- Add the `SLOTS.ELF` demo and `scripts/test-process-slots-vm.py`, which verifies one parent plus seven children and the `SPAWNED 7` result.

## 2026-12-25 — Larger F4 editor and whole-file SDK limit

- Raise the F4 editor and legacy whole-file read/replace limit from 256 KiB to 2 MiB; ZXFM uses a 2 MiB edit buffer while BASIC/ZX48 keep their 256 KiB buffers.
- Move the FAT16 replace staging chain to static storage for the larger limit.
- Add `scripts/test-zxfm-large-editor-vm.py`, which edits and saves a 320 KiB file through F4.

## 2026-12-25 — Process argv and environment vectors

- Add per-process double-NUL-terminated argv and environment vectors; `argv[0]` is the application path and a null environment on spawn inherits the parent vector.
- Add syscalls `ZX_SYS_GET_ARGS`, `ZX_SYS_GET_ENV`, `ZX_SYS_SPAWN_ARGS`, and `ZX_SYS_SPAWN_PTY_ARGS`, plus SDK wrappers `zx_get_argv`, `zx_get_env`, `zx_spawn_args`, and `zx_spawn_pty_args`.
- Local shell `run` now parses quoted arguments; SSHD `run` forwards argv through the PTY. Add the `ARGS.ELF` demo and `scripts/test-args-vm.py`.

## 2026-12-25 — OGG rates and multi-channel downmix

- Accept Ogg Vorbis files with 1-8 channels and 8-192 kHz; average all channels to mono for PLAYWAV.
- Move Tremor codebook temporary arrays from `alloca` to the OGG heap so multi-channel codebooks do not overflow the 32 KiB user stack.
- Add synthetic `OGG8K.OGG` and `OGG6CH.OGG` fixtures and extend `scripts/test-playwav-ogg-vm.py` with 8 kHz stereo and 6-channel cases.
- Accept same-format chained Ogg Vorbis links and rewind to the first link after open; add an `OGGCHAIN.OGG` fixture and a chained playback case.

## 2026-12-25 — SMEP/SMAP and syscall user-access window

- Enable CR4.SMEP and CR4.SMAP when CPUID reports support; clear AC in interrupt/exception entry and raise it only around syscall dispatch. ELF validation continues to reject W+X segments.
- Add `scripts/test-security-vm.py`, which checks the CR4 markers and a user-mode HELLO write syscall under SMAP.

## 2026-12-25 — ACPI HPET system timer

- Parse the ACPI HPET table and start HPET timer 0 in legacy replacement mode as the 100 Hz system tick, with PIT channel 0 as fallback.
- Use the HPET main counter for sub-tick PC-speaker/BASIC BEEP timing while keeping PIT channel 2 for tone generation.
- Extend `scripts/test-acpi-vm.py` to require HPET readiness and the 100 Hz HPET tick; BASIC BEEP/PAUSE and ZX48 audio VM tests pass.

## 2026-12-25 — SSH AES-GCM

- Add GHASH/AES-GCM primitives and SSH packet framing for
  `aes128-gcm@openssh.com` and `aes256-gcm@openssh.com`.
- Add NIST-vector and packet round-trip tests, offer both AES-GCM ciphers in
  KEXINIT, and enlarge the server KEXINIT buffers for the longer algorithm
  lists. OpenSSH sessions and 16 KiB rekey tests pass with both GCM key sizes.

## 2026-12-25 — ACPI table parsing, shutdown and reboot

- Discover the ACPI RSDP through the UEFI configuration table, parse RSDT/XSDT
  and FADT, read the DSDT `_S5` sleep type, and use the PM1a/PM1b control
  blocks and the FADT reset register.
- Add local shell `shutdown`/`poweroff` and `reboot`, plus
  `scripts/test-acpi-vm.py` covering a reboot followed by ACPI poweroff.

## 2026-12-25 — ZXFM marks and session persistence

- Persist ZXFM panel paths, selected filenames, and marked filenames in
  `/HOME/ZXFM.STA`. The state is written on normal exit and before launching a
  program, then restored on a fresh launch with selections/marks resolved by
  filename.
- Add `scripts/test-zxfm-marks-vm.py`, which runs two ZXFM sessions and checks
  the restored mark in the saved state.

## 2026-12-25 — SSHD encrypted TX backpressure

- Compact unsent encrypted bytes after each TCP send and pause terminal/cat/SCP
  services while the per-client output buffer is nearly full. Expected
  output-buffer backpressure is no longer reported as a TX failure; this keeps
  sustained SFTP/SCP transfers from stalling.

## 2026-12-25 — AVX/XSAVE explicitly outside the ABI

- Clear CR4.OSXSAVE during kernel startup, keeping the FXSAVE64 context format
  for x87/SSE and making AVX/XSAVE instructions fault.
- Extend `FPUTEST.ELF` with a CPUID OSXSAVE check; it now reports
  `FPU CONTEXT PASS: LAZY FAULT, IRQ, SYSCALL, SLEEP, AVX OFF`.

## 2026-12-24 — Legacy scp -O transfers

- Implement legacy SCP upload/download for regular files and recursive
  directories, including upload into an existing target directory, upload-side
  `C`/`T` control records (download does not emit timestamps), channel-window
  paced streaming, and SCP error records. Recursive traversal is bounded to 16
  levels and the 512-entry directory-listing limit.
- Extend `scripts/sshd-check.py` with >32 KiB file, directory-target, and
  recursive `scp -O` checks.

## 2026-12-24 — DHCP lease renewal and expiry

- Add a non-blocking DHCP state machine that renews at T1 with a unicast request,
  rebinds by broadcast at T2, retries once per second, and on lease expiry clears
  the address and reacquires in the background. Preserve DNS overrides across
  renewals.
- Support optional `renew_seconds`/`lease_seconds` debug overrides and extend
  `scripts/test-net-config-vm.py` with renewal and expiry/reacquisition cases
  (4 boots total). Increase the network config read buffer to 2048 bytes so the
  shipped commented `/ETC/NETWORK.CFG` is processed.

## 2026-12-24 — /ETC/NETWORK.CFG network configuration

- Read `/ETC/NETWORK.CFG` after the system volume is mounted, before SSH starts.
  Add `mode=dhcp`/`mode=static` and explicit `address`, `netmask`, `gateway` and
  `dns` settings; static mode skips DHCP, while DHCP mode can override only DNS.
  Add the repository source `etc/NETWORK.CFG` and copy it into the image.
- Add `scripts/test-net-config-vm.py`, covering static configuration with no
  DHCP traffic and DHCP with a DNS override against a temporary image copy.

## 2026-12-24 — Linux-style ip and hostname ping

- Add Linux-style `ip [-c] a|addr|address|l|link|r|route` to the local and SSH
  shells, showing the live link, address and route information. `-c` is accepted
  and ignored.
- Let `ping` accept a DNS hostname as well as an IPv4 literal, resolve it before
  sending ICMP, and print the resolved address. Add `zx_net_get_config` (98) for
  user-space network configuration and extend `scripts/sshd-check.py` with
  `ip -c a` and hostname `ping` checks.

## 2026-12-24 — DHCP client and route table

- Run a DHCP client at boot on the E1000, applying the lease's address, subnet
  mask, gateway and DNS server; retain the static QEMU `10.0.2.15/24` fallback
  when no server answers. Add an on-link/default route table and use it for
  ping, TCP connect and DNS next-hop selection. The shell `net` command and the
  status endpoint report the live configuration and DHCP/static source.
- Add `scripts/test-net-dhcp-vm.py` with a custom QEMU user-mode subnet and
  a TCP status check through hostfwd; add `ZXFUSION_NET_EXTRA` to the launcher.
  Update networking, README, architecture, verification and TODO docs.

## 2026-12-24 — ZXFM BASIC syntax highlighting

- Highlight BASIC keywords (yellow), quoted strings (cyan) and
  `REM`/apostrophe comments (green) in the F4 editor for `.BAS` files. The flag
  follows the file extension and is refreshed by Save As.
- Add `scripts/test-zxfm-syntax-vm.py` and the `SYNTAX.PPM` golden; update the
  ZXFM guide, README, verification protocol and TODO.

## 2026-12-24 — ZXFM editor selection and clipboard

- Add Shift+arrow character selection with yellow highlighting, Ctrl+Insert copy,
  Shift+Insert paste and Shift+Delete cut with a 64 KiB clipboard. Typing,
  Enter, Backspace and Delete replace or remove the active selection; Esc clears
  it. Add the corresponding keyboard ABI events.
- Add `scripts/test-zxfm-selection-vm.py` covering copy, cut, paste, selection
  replacement and the final saved bytes; update the SDK, ZXFM guide, README,
  verification protocol and TODO.

## 2026-12-24 — ZXFM editor undo/redo

- Add Ctrl+Z undo and Ctrl+Y redo to the ZXFM F4 editor with a 256-operation
  history for insertions, deletions and overwrite replacements; the editor
  recalculates its line and cursor state after each undo/redo.
- Map Ctrl+Z/Ctrl+Y to control codes in the keyboard layer, update the editor
  help text, and add `scripts/test-zxfm-undo-vm.py` covering replacement,
  insertion, deletion and multi-level undo/redo; update ZXFM, README,
  verification and TODO documentation.

## 2026-12-24 — ZXFM editor Save As

- Add F8 Save As to the ZXFM F4 editor: it prompts for an 8.3 name in the same
  directory, updates the active path after saving, and asks before replacing a
  different existing file. Read-only files still require copying to `/HOME`.
- Add `scripts/test-zxfm-saveas-vm.py`, covering Save As, a subsequent F2 save
  to the new path, and cancellation of an overwrite; update the ZXFM guide,
  README, verification and TODO docs.

## 2026-12-24 — ZXFM streaming F3 viewer

- Read F3 text previews through a 512-byte streaming handle instead of loading
  the whole file, removing the 256 KiB viewer limit while preserving the
  first-19-lines layout and line-splitting behavior.
- Add `scripts/test-zxfm-view-vm.py` with a reviewed `VIEW.PPM` golden for a
  324,000-byte file, and update the ZXFM, filesystem, verification, README and
  TODO docs.

## 2026-12-24 — ZXFM F10 action menu

- Add the F10 action menu with View, Edit, Copy, Move, Rename, New Dir, Delete,
  Info, Refresh and Quit; it invokes the same operations as the direct keys.
- Add `ZX_KEY_F10` to the keyboard ABI, an F10 scancode mapping, a reviewed
  `MENU.PPM` golden and `scripts/test-zxfm-menu-vm.py`; update the ZXFM guide,
  README, SDK key list, verification and TODO.

## 2026-12-24 — SFTP FSETSTAT resizing

- Add `zx_file_resize` (syscall 97), `vfs_resize` and `fat16_resize_file`.
  Growth zero-fills the extension, truncation releases trailing clusters, and
  read-only or multiply open files are rejected.
- Route SFTP `FSETSTAT` size changes through the handle-based resize operation,
  removing the old 32 KiB whole-file rewrite and its limit.
- Extend `make test-vfs-storage` with 40,000-byte growth and 2-byte truncation
  checks, and add a raw SFTP FSETSTAT 50,000 -> 20,000 byte test to
  `scripts/sshd-check.py`; update SDK, networking, verification, README and TODO
  documentation.

## 2026-12-24 — Shell cp/mv overwrite

- Add `ZX_SYS_COPY_FILE_OVERWRITE` (95) and `ZX_SYS_MOVE_FILE_OVERWRITE` (96)
  with VFS helpers and user wrappers; local and SSH shells now replace an
  existing destination file, while directory targets and self-copies fail.
- Extend `make test-vfs-storage` with overwrite, same-path and directory-target
  checks. Add `scripts/test-shell-overwrite-vm.py` for the local shell and
  OpenSSH `cp`/`mv` overwrite checks to `scripts/sshd-check.py`; update the SDK,
  networking, verification, README and TODO documentation.

## 2026-12-24 — ZXFM overwrite confirmation

- F5/F6 now prompt before overwriting an existing destination file. Y replaces
  it, N/Esc skips it without altering either file, and directory targets are
  refused; transfer status reports skipped files.
- Add `scripts/test-zxfm-overwrite-vm.py`, covering copy overwrite, declined
  overwrite and move overwrite, and update the ZXFM guide, README, full
  verification and TODO.

## 2026-12-24 — Streaming SSH shell cat

- Stream `cat` output through VFS file handles instead of loading at most 1400
  bytes, while preserving binary rejection and SSH channel backpressure.
- Handle OpenSSH's immediate exec stdin EOF without closing the channel before a
  deferred stream reports its status; add a >32 KiB `cat` check to
  `scripts/sshd-check.py` and update the networking, verification and TODO docs.

## 2026-12-24 — Native BASIC CAT and MOVE

- Add `CAT` to list the current VFS directory with names, file sizes and `DIR`
  markers, plus `MOVE "source" TO "destination"` for VFS file moves.
- Extend the native BASIC host test with CAT output and MOVE parsing checks;
  update the BASIC compatibility matrix, README, TODO and verification notes.

## 2026-12-24 — ZXFM aggregate directory size

- F9 information on a directory now recursively sums the sizes of all files
  below it. The traversal uses the shared directory scratch buffer and reports
  `SIZE: UNAVAILABLE` when the 512-entry per-directory listing limit is reached.
- Add `scripts/test-zxfm-size-vm.py` with the reviewed `SIZE.PPM` modal crop
  and update the ZXFM guide and full-verification M-02.

## 2026-12-24 — ZXFM recursive directory deletion

- F8 on a directory now asks `DELETE DIRECTORY AND CONTENTS?` and deletes the
  tree after confirmation. Contents are enumerated in small batches and removed
  depth-first, including nested files and directories; `/MNT/VDISK` remains
  read-only and unrelated entries are preserved.
- Add `scripts/test-zxfm-delete-vm.py` for a nested tree in a fresh HOME and
  update the ZXFM guide and full-verification M-06.

## 2026-12-24 — +3 uPD765A FDC, DSK and FORMAT

- Emulate the +3 uPD765A floppy controller at `0x2FFD`/`0x3FFD` with standard
  and extended CPC DSK parsing, seek/recalibrate, sense interrupt and drive
  status, read ID, specify, single- or multi-sector read/write, and FORMAT
  TRACK for the existing DSK track geometry. The
  controller is present in +3 mode even when no image is attached, so the ROM
  detects the +3 model and reports its drive set.
- Use the zlib-licensed `chips/upd765.h` model from [floooh/chips](https://github.com/floooh/chips)
  (commit `7ef8776f637a6424ac615da64de6b968b06de791`), vendored as
  `src/user/upd765.h` with its notice and local freestanding/multi-sector/seek
  changes preserved. Accept `.DSK` paths directly and from ZXFM, booting
  `PLUS3.ROM` with the image attached; writable `/HOME` images are committed
  when ZX48 exits, while `/MNT/VDISK` images remain read-only.
- Add `HELLO.DSK` from [ha1tch/plus3](https://github.com/ha1tch/plus3)
  (Apache-2.0, commit `b7eeb82ecd492e9a7ceb9a21a0a239862a8d5c13`) as a
  license-cleared fixture. `+3DOS` loads `A:HELLO.BAS`, saves `A:COPY.BAS` and
  runs `FORMAT "A:"` in `scripts/test-zx48-fdc-vm.py`, which checks
  `FDCHELLO.PPM`, `FDCSAVE.PPM`, `FDCPROMPT.PPM`, `FDCFORMAT.PPM`, the
  persisted directory and the 0xE5-formatted image; `make test-zx48-fdc`
  covers the host model.
- Correct `OUTI`/`OUTD` to use the post-decrement B value on the port address.
  The +3DOS save path uses `OUTI` to reach FDC port `0x3FFD`; the block-I/O host
  test now asserts the port order, and all six `z80test` suites still pass.
- Remaining FDC limits: READ TRACK, SCAN, READ DELETED DATA and FDC/disk state
  in snapshots; drive selects are aliased to one image and FORMAT preserves the
  image's existing sector geometry.

## 2026-12-23 — SFTP large files through kernel handles

- Replace the per-channel 32 KiB whole-file SFTP buffers with `zx_file_*`
  handles for reads, writes and attribute sizes, streaming file content both
  ways. `FSETSTAT` size changes still use the 32 KiB path.
- Raise SFTP packet reassembly from 32 KiB to 64 KiB so OpenSSH can send its
  normal large write packets; `scripts/sshd-check.py` now uploads, lists,
  reads back and renames a file larger than 32 KiB.
- Correct stale documentation that still limited VFS copy/move to 32 KiB (they
  already use 4 KiB streaming), and refresh stale SSH help-output markers in the
  OpenSSH integration script. Repair `make test-vfs-storage` to link the
  generated Unicode fold table so its 320 KiB copy/move coverage runs again.

## 2026-12-23 — PLAYWAV 32-bit, float and extensible WAV

- Accept 32-bit integer PCM and 32-bit IEEE-float WAV, including
  `WAVE_FORMAT_EXTENSIBLE` PCM/float GUIDs, with stereo downmix and the same
  bounded resampling/backpressure path. 32-bit PCM uses its signed high word;
  float samples are clamped to [-1,1].
- Extend `make test-playwav` to 72 PCM format/rate combinations plus
  float/extensible cases; stub the STC/AY paths so the WAV host test links
  independently after STC support was added.

## 2026-12-23 — 16K hardware modifier and ROM16

- Accept Spectaculator's bit 7 hardware modifier on v2/v3 48K `.Z80` images
  as the 16K model: the upper 32K reads as `0xFF` and ignores writes.
- Add the `ROM16` command to boot the bundled 48K ROM with only 16K of RAM,
  and include it in the ROM VM boot test (5 cases).
- Save 16K sessions with the modifier bit through F6; refuse F5 SNA for 16K
  because the format has no model bit. Add `ZX16K.Z80`, generated by
  `scripts/make-zx48-16k-demo.py`, and `scripts/test-zx48-16k-vm.py` for the
  VM memory-map check; host classification/save coverage is in
  `make test-zx48-interrupts`.

## 2026-12-23 — Floating bus for 48K/128K and +2A/+3

- Sample 48K/128K unattached odd-port reads at the I/O bus cycle instead of
  the instruction-start T-state.
- Model the +2A/+3 gate-array retained-bus latch: qualified low mirror ports,
  paging-lock suppression, display-fetch and home-RAM-bank 4-7 updates, and
  display-bank switching. Add `tests/zx48-floating-bus.c` and
  `make test-zx48-floating-bus`; the host test covers the Fuse-derived +3
  fetch vector, port qualification, lock, RAM transfers and screen-bank
  changes.

## 2026-12-23 — +2A/+3 .Z80 snapshots

- Recognize +2A/+3 v3 `.Z80` snapshots (hardware modes 7, 8 and 13), load the
  optional 55-byte extension and restore ports `0x7FFD` and `0x1FFD`; load
  `PLUS3.ROM` for these images. SNA remains 48K/128K/+2 only.
- Save +3 snapshots with F6 using hardware mode 7 and the 55-byte extension;
  extend the host roundtrip test and add
  `scripts/test-zx48-plus3-snapshot-vm.py` for F6 save, second-VM load and menu
  comparison.
- Wait for host keys to be released before starting/resuming a guest, so the
  Enter that submitted a path or ZXFM selection does not immediately select the
  +3 menu's Loader entry.

## 2026-12-23 — +2A/+3 gate-array contention

- Model the Amstrad gate-array contention: RAM banks 4-7 are contended in any
  slot, the delay pattern is `1,0,7,6,5,4,3,2`, the contended window is 129
  T-states per line, and only MREQ cycles wait; +3 I/O and internal cycles are
  uncontended.
- Decode the +3 FDC ports `0x2FFD`/`0x3FFD` to idle 0xFF so an unimplemented
  controller does not expose floating-bus bytes to the ROM probe; add the +3
  32-T-state interrupt pulse. Without these, accurate bank contention broke the
  +3 boot-menu path.
- Extend `make test-zx48-plus3` and `make test-zx48-timing` with bank-mapping,
  FDC-port, INT-pulse and frame/scanline-phase checks for the +3 model, and
  document the timing reference in the runtime notes.

## 2026-12-23 — Spectrum +2A/+3 memory model

- Add the bundled 64 KiB `PLUS3.ROM` and boot it as the +3 model from the
  `ROMPLUS3` command or a 64 KiB direct `.ROM` path. The 16 KiB ROM banks are
  selected by port `0x7FFD` bit 4 and port `0x1FFD` bit 2, and the special
  all-RAM maps from port `0x1FFD` are implemented.
- Extend ZXFM to accept 64 KiB ROM images and let the +3 runtime use the 48K
  BASIC page for its tape-loading trap.
- Add `make test-zx48-plus3`, the generated `PLUS3PG.ROM` paging diagnostic,
  `scripts/test-zx48-plus3-vm.py`, and a fourth ROM boot golden (`ROMPLUS3`).
  Extend the streaming TAP host test to +3 LOAD/VERIFY through the 48K BASIC
  page.
- Document the remaining boundaries: the +3 floppy controller, +3 snapshots,
  and +3-specific contention/floating-bus timing are not implemented yet.

This file records the major ZX Fusion development milestones. The dates mark
the state of the project snapshot, not a promise of release stability.

## 2026-12-23 — Precise BASIC BEEP and frame-aligned PAUSE

- Run PIT channel 0 in mode 2 and use its latched sub-tick counter for a
  blocking microsecond-accurate PC-speaker beep. Add the `zx_beep_us` syscall
  (number 91) with a 600-second bound; keep the old tick-based API.
- Make BASIC `BEEP` convert fractional seconds to microseconds and align
  `PAUSE` to the next 50 Hz frame boundary before counting frames.
- Extend the BASIC host test with conversion checks and add
  `scripts/test-basic-beep-vm.py` to measure two tones around a PAUSE.

## 2026-12-23 — License-cleared TAP corpus: ZX Snake

- Add the MIT-licensed `ZXSNAKE.TAP` release, including its BASIC loader and
  loading screen, with provenance in `docs/ZXSNAKE_LICENSE.md`.
- Add menu and GAME OVER golden frames and a VM test that selects QAOP, plays a
  no-input game to GAME OVER, returns to the menu and captures PC-speaker audio.
- Extend the vdisk TAP classification and the game-corpus progress notes.

## 2026-12-23 — License-cleared game corpus: ZX Dino

- Add the MIT-licensed `ZXDINO.Z80` game snapshot and its provenance in
  `docs/ZXDINO_LICENSE.md`.
- Add golden title, GAME OVER and self-playing DEMO message states, plus the
  first `scripts/test-zx48-zxdino-vm.py` corpus test with PC-speaker capture.
- Document the fixture in the vdisk catalog and license classification; the
  test runs from ZXFM and verifies the automatic demo restart.

## 2026-12-23 — Snapshot completeness policy and AY roundtrip test

- Document the accepted SNA/Z80 omissions as an explicit format boundary:
  tape position, audio phase and SNA's lack of AY/interrupt-delay, and the
  SNA 128K/+2 ambiguity are not silently treated as pending snapshot work.
  `.Z80` remains the AY-preserving format.
- Extend `make test-zx48-interrupts` with a roundtrip of all 16 AY registers
  and the selected register across 48K AY, Fuller Box, 128K and +2, together
  with frame phase, paging and RAM roundtrip checks.

## 2026-12-23 — STC Sound Tracker playback

- Add a freestanding MIT-licensed port of ReVerieTracker `stcformat` and
  `stcengine` (`src/user/stc_player.c`) that produces AY register writes per
  50 Hz frame.
- Extend `PLAYWAV` and ZXFM to play `.STC` modules through the existing AY
  mixer and AC'97 PCM path. Playback runs one pass and Ctrl+C stops it;
  ZXFM labels the type as STC and launches it on Enter.
- Add `vdisk/STCDEMO.STC` (synthetic two-second tone), the host regression
  `make test-stc-player` and the two-case VM test
  `scripts/test-playstc-vm.py`. `ACDC_Variations.stc` was verified locally.

## 2026-12-23 — ZX48 ROM boot conformance test

- Add `scripts/test-zx48-rom-vm.py`: boots `48.ROM`, `128.ROM` and
  `PLUS2.ROM`, waits for a stable 256x192 picture and compares it with
  `ROM48.PPM`, `ROM128.PPM` and `ROMPLUS2.PPM`. The reference screens are
  checked in and can be refreshed with `--update-golden`.

## 2026-12-23 — ZXFM F4 text editor

- Replace the F4 BASIC importer shortcut with a full-screen ASCII editor:
  cursor movement, scrolling, insert/overwrite, Home/End, PageUp/PageDown,
  Delete, tab/LF/CRLF handling, search, go-to-line, save, and an unsaved-change
  prompt. F4 on a TAP still uses the native BASIC importer.
- Add `ZX_KEY_PAGEUP`, `ZX_KEY_PAGEDOWN` and `ZX_KEY_INSERT` to the keyboard
  ABI, and cover editing/saving through `scripts/test-zxfm-editor-vm.py`.

## 2026-12-23 — Z80DEMO golden-frame test

- Add `scripts/test-zx48-golden-vm.py`: load `Z80DEMO.TAP`, `Z80DEMO.SNA`,
  `Z80DEMO.Z80` and `Z80V3.Z80`, verify the red border, and compare the
  normalized 256x192 picture with `tests/fixtures/zx48-golden/Z80DEMO.PPM`.
  All four formats currently produce the same SHA-256 screen hash.

## 2026-12-23 — Fuller Audio Box snapshot support

- Accept 48K `.Z80` snapshots with AY and Fuller Box mode bits. Restore the
  Fuller port pair `0x3F`/`0x5F`, the active-low `0x7F` joystick port and the
  1.63819 MHz AY clock; preserve the mode in F6 snapshots and keep rejecting
  Fuller mode on 128K images.
- Correct AY reads to match the hardware: the register-select port returns
  the selected register pointer and the data port returns the register value.
  Extend `tests/zx48-audio.c` and `tests/zx48-interrupts.c` accordingly, and
  add `FULLER.Z80` plus the `fuller` audio VM case (409.55 Hz AY tone).

## 2026-12-23 — RTYPE fast-start experiment

- Add `scripts/make-rtype-faststart.py`, a QMP developer tool that drives the
  RTYPE intro and stores local `RTYPE_START.SNA`/`RTYPE_PLAY.SNA` snapshots
  below `build/rtype-faststart`. The game's own on-screen prompt confirms
  `INPUT: QAOP + SPACE`; use the ZX48 QAOP profile (F8×4) for arrow keys.
- The experiment does not modify `RTYPE.TAP`. The generated snapshots are
  local-only derivatives because RTYPE has no documented redistribution
  license.

## 2026-12-22 — Opt-in PULSE/TZX waveform loading

- Re-enable the explicit `PULSE` (TAP) and `TZX` commands for custom EAR
  loaders. They drive port `0xFE` bit 6 from the retained waveform engine,
  while direct `.TAP` opening keeps the fast ROM block path. The commands use
  the whole-file 256 KiB ZX48 buffer and require the normal ROM loader to be
  started by the user.
- Fix TAP pause handling so the final data edge is not masked; previously the
  pulse engine forced the idle level at the same cycle and the 48K ROM lost the
  last data byte of a block. Add `tests/zx48-pulse.c` and
  `tests/zx48-pulse-rom.c`, the latter exercising the real 48K ROM `LD-BYTES`
  routine through the waveform engine.
- Add `PULSEBAS.TAP`/`PULSEBAS.TZX` with the required hidden 5-byte BASIC
  numeric representation, plus `scripts/test-zx48-pulse-vm.py`; both explicit
  PULSE and TZX cases load and RUN the program through the ROM.
- Add `EARLOAD.TAP`/`EARLOAD.TZX`: an autostart BASIC loader loads a CODE block
  through the ROM and runs a custom Z80 routine that reads port `0xFE` directly.
  Extend the VM test to four cases, including TAP and TZX custom-ear runs.
- Clarify that ROM `LD-BYTES` reads `DE` data bytes plus the following checksum
  byte; any tail of a physical TAP block is outside that call and is skipped by
  the next leader sync, so the fast adapter intentionally consumes the whole
  block. Raw waveform access for custom EAR loaders is provided by PULSE/TZX.

## 2026-12-22 — Beeper/AY PCM, TAP audit and QMP input diagnostics

- Capture the port `0xFE` beeper state at exact I/O T-states and mix the
  AC-coupled beeper with all three AY channels into one 44.1 kHz PCM stream;
  retain the PC-speaker fallback when AC'97/PCM is unavailable. Add Q12
  high-pass/saturating mixer helpers, correct the AY tone rate to
  `clock/(16*period)`, and cover beeper, AY, mixed output and fallback with
  host tests plus nine named VM audio cases.
- Add `scripts/tap-audit.py` to audit TAP block boundaries and match ZX48
  LD-BYTES journals to payload requests. The RTYPE audit distinguishes its
  genuinely bad block checksum at offset 7726 from the extra trailing byte
  after the requested DE at offset 30940; the other local TAP fixtures pass
  strict checksum auditing.
- Add `INPUTJOY.SNA`/`INPUTKEY.SNA` and `scripts/test-zx48-input-vm.py` for
  deterministic QMP key-down/key-up tests of Kempston, Cursor and QAOP
  keyboard profiles (two VM cases pass).
- Document the RTYPE intro and input-profile findings and flag `RTYPE.TAP` as
  a local compatibility fixture without a documented redistribution license.

## 2026-12-22 — ULA raster timing, border raster and PLAYWAV path

- Correct the ULA contention model to the 128 active display-fetch T-states of
  each visible line, starting at T=14335 (48K) or T=14361 (128K); the
  border/retrace remainder of a line is uncontended. Extend
  `make test-zx48-timing` to cover the window and phase at both models.
- Capture border colour per scanline in ZX48 (including a right-border sample
  for every visible line) and paint those bands through the new
  `ZX_SYS_GFX_BORDER_RASTER` syscall. Add `RASTER.SNA` and
  `scripts/test-zx48-raster-vm.py`, which compares the VM border boundary with
  an independent timing model (5/5 stable frames).
- Resample 48 kHz to 44.1 kHz through a 63-tap Q15 anti-alias FIR filter and
  use linear interpolation for 22.05 kHz; `make test-playwav` now checks 23 kHz
  rejection and passband retention. Update the VM capture reference.
- Pass `PLAYWAV PATH` from the shell and from a `.WAV` selection in ZXFM using
  `ZX_SYS_PLAYWAV_OPEN`/`ZX_SYS_PLAYWAV_TAKE_PATH`. Verify the explicit path in
  a VM with `scripts/test-playwav-path-vm.py`.
- Make the PLAYWAV VM reference comparison strip capture-inserted silence
  gaps before exact sample matching; note occasional AC'97 underruns for large
  VDISK blocks as a follow-up.
- Connect the AHCI controller's PCI IRQ (IRQ10 in QEMU), enable its port and
  global interrupts, and acknowledge port status in the handler. This removes
  the 10 ms timer-sleep fallback per sector that occasionally starved the
  AC'97 producer and inserted silence into 48 kHz captures.
- Account for internal T-states before stack/IO bus accesses in
  CALL/CALL cc/RST/PUSH/PUSH IX/RET cc and at the end of DJNZ/JR. Add
  `make test-z80-internal-wait` with uncontended and contended-stack phase
  checks.
- Add `RASTERT.SNA` (CALL/RST/PUSH/POP/RET/DJNZ/JR with a contended stack) and
  the `rastert` mode of `scripts/test-zx48-raster-vm.py`; the VM test supplies
  a minimal 48K ROM containing RET at the RST 0x38 vector.
- Account for the internal T-states in EX (SP),HL/IX and the four internal
  T-states between the read and write of RLD/RRD. Extend
  `make test-z80-internal-wait` with EX (SP),HL/IX, RLD/RRD and RETI/RETN bus
  phases.
- Add 128K snapshots `RASTER128.SNA` and `RASTERT128.SNA` (bank 5 for the
  contended code/stack, bank 2 for main/IM2, bank 0 at 0xC000) and the
  `raster128`/`rastert128` modes of `scripts/test-zx48-raster-vm.py`.
- Add per-T-state detail for the left and right border of every visible line
  (24 samples per side), the `ZX_SYS_GFX_BORDER_RASTER_DETAIL` syscall, and
  `SUBRAS.SNA` with the `subras` VM mode. The VM checker now verifies every
  side-border sample against the timing model.
- Add a full-frame border view (F4) with a 3x bitmap and 112-pixel top/bottom
  borders. ZX48 submits per-T-state colours for every scanline through
  `ZX_SYS_GFX_BORDER_RASTER_FULL`; `ZX_SYS_GFX_SCALE` selects the view. Add
  `TOPBORDER.SNA` and the `topborder` VM mode, which verifies both the 4x and
  3x views against the timing model.
- Add Ogg Vorbis playback to PLAYWAV using the vendored fixed-point Tremor
  decoder and libogg (pinned revisions, BSD Xiph licenses). PLAYWAV detects
  OggS, accepts mono/stereo 22.05/44.1/48 kHz seekable streams, downmixes to
  mono and feeds the existing AC'97 path; ZXFM now launches `.OGG` files in
  PLAYWAV. Add a host reference decoder and `scripts/test-playwav-ogg-vm.py`.

## 2026-12-21 — PCM format VM checks and AC'97 restart

- Verify four synthetic 8/24-bit mono/stereo WAV combinations at 22.05/48 kHz
  through SSH and QEMU recording, including two consecutive playbacks per file.
  Captured samples match the repeat/drop rate-conversion reference.
- Reset AC'97 hardware descriptor indices on stop so repeated playback does
  not traverse stale silent descriptors; enforce the DMA buffer size in the driver.
- Add `scripts/test-playwav-vm.py` and `ZXFUSION_VDISK_DIR` for isolated fixtures.
- Correct the documentation: `PLAYWAV PATH` currently ignores its path argument;
  selecting arbitrary WAV files remains an open TODO.

## 2026-12-21 — Z80 I/O bus phase accounting

- Account for the nominal 4T I/O bus slot in `bus_cyc` after the optional
  contention wait for both `IN` and `OUT` operations.
- Update repeated block-I/O phase checks for `INIR` and `OTIR`; memory-wait,
  interrupt, and standalone I/O regressions remain green.

## 2026-12-21 — Raster contention phase helper

- Centralize the 48K/128K ULA contention delay formula for memory and I/O in
  `zx48_ula_contention_delay`.
- Add `make test-zx48-timing` coverage for scanline boundaries, visible-area
  limits, the 6,5,4,3,2,1,0,0 pattern, and frame wrapping.

## 2026-12-21 — LFN Unicode matching refinement

- Extend FAT16 long-name comparison with Greek case-folding, including common
  tonos and diaeresis forms reduced to their base letters.
- Reject truncated UTF-8 sequences while folding lookup names.
- Add Greek-name coverage to `make test-fat16-lfn-fold`; full Unicode tables
  remain an explicit follow-up item in `docs/TODO.md`.
- Extend Cyrillic folding through U+045F and cover Ukrainian upper/lower pairs
  such as Є/є, І/і and Ї/ї in the same regression.
- Add adjacent upper/lower pair handling for the covered Cyrillic Extended
  ranges U+0460–U+052F, with regression cases from U+0460 and U+04F0.
- Raise the folded LFN comparison capacity to cover the full 255-character FAT
  name, including multi-codepoint `ß -> ss` expansion, and add long-name
  regression coverage.
- Fold fullwidth Latin A–Z/a–z compatibility forms to ASCII during LFN lookup,
  with regression coverage for a fullwidth-entered filename.
- Generalize common multi-codepoint LFN folds (`ß -> ss`, `Æ/æ -> ae`,
  `Œ/œ -> oe`, `Ĳ/ĳ -> ij`, `Þ/þ -> th`) and add regression coverage.
- Add common compatibility folds for long s (`ſ`), Kelvin sign (`K`) and
  Angstrom sign (`Å`) during LFN lookup, with regression coverage.
- Replace the partial Latin Extended-A heuristic with a complete compact
  U+0100–U+017F ASCII-base table, including stroked and dotless letters.
- Add canonical-decomposition ASCII folding for the covered Latin Extended-B
  range U+0180–U+024F, with regression coverage for horn and accented forms.
- Add canonical-decomposition ASCII folding for Latin Extended Additional
  U+1E00–U+1EFF, covering extended diacritics and Vietnamese forms.
- Generate the complete FAT16 LFN Unicode fold table from Python `unicodedata`:
  every Unicode scalar value is processed with NFKD and Unicode case-folding,
  combining marks are removed for the established accent-insensitive lookup
  policy, and multi-codepoint compatibility folds are retained. The generated
  table is linked into the kernel and covered by compatibility and
  supplementary-plane regressions in `make test-fat16-lfn-fold`.
- Raise the UEFI kernel image read limit to 2 MiB so the generated table is
  loadable; the reserved 4 MiB kernel region remains unchanged.

## 2026-12-21 — ZX48 ULA scanline phase

- Reset the ULA contention fetch phase at each scanline. This fixes the 128K
  228-T-state line, whose non-eight-aligned length previously shifted the
  `6,5,4,3,2,1,0,0` pattern on every subsequent line.
- Extend `make test-zx48-timing` with second-scanline checks for the 128K model.

## 2026-12-21 — AY mixer block rendering

- Add `zx_ay_mixer_render` for contiguous mono PCM blocks while preserving tone,
  noise, and envelope phase across calls.
- Extend `make test-ay-mixer` to verify block generation; a hardware/system PCM
  sink is still required before replacing the PC-speaker fallback.
- Add an OS-independent PCM sink callback and bounded AY stream renderer;
  `make test-ay-stream` verifies block splitting and continuous mixer phase.

## 2026-12-21 — Upstream reference review and Z80 diagnostics

- Review the supplied OS, Z80, AY, networking, and filesystem projects in
  `docs/UPSTREAM_RESEARCH.md`, including license and integration boundaries.
- Record the MIT `z80test` fixtures under `tests/fixtures/z80test/` and inspect
  them with `tests/z80test-runner.c`.
- The diagnostic run passes the documented CPU suites and exposes remaining
  undocumented flags and MEMPTR compatibility gaps for the next Z80 work block.
- Implement duplicate IM 0/2 ED encodings, quiet undefined ED two-byte NOPs,
  X/Y flags for `IN r,(C)` and `LD A,I/R`, and shared NMOS block-I/O flag
  calculation. The documented suites remain green; the strict flags suite still
  reports 12 failures and is not marked complete.
- Add the internal Q-latch value used by NMOS SCF/CCF X/Y flags, correct C±1 inputs
  for INI/IND, and the extra-cycle flags for repeated block instructions. The
  strict flags suite initially exposed 2 failures in repeated `INIR/INDR -> NOP`
  behavior; the MEMPTR suite passes completely.
- Correct the repeat block-I/O P/V calculation so B is counted once in the
  carry branch and cancelled in the no-carry branch. All six `z80test` suites
  now pass. `make test-z80-reference` runs the full set.
- Boot the rebuilt image in QEMU and launch `RTYPE.TAP` through ZX48's direct
  TAP path: its title screen appears. The bundled `Z80DEMO.TAP` also displays
  its graphics. Broader machine-TAP and game-control coverage remains open.
- Add an optional Z80 memory-wait callback and the first ULA contention layer in
  ZX48. Contended RAM now uses the visible-frame `6,5,4,3,2,1,0,0` delay
  pattern for 48K and 128K maps. Track a separate `bus_cyc` phase between
  successive memory accesses; exact internal T-state phasing remains tracked in
  `docs/TODO.md`.
- Add `test-z80-block-repeat-wait` for repeated `LDIR`, `CPIR`, `INIR` and
  `OTIR` phases. Repeat-only 5T intervals now advance `bus_cyc`, and `IND`/
  `INDR` include the 4T I/O-to-memory interval used by `INI`/`INIR`.
- Fix explicit `.ELF` application lookup: the FAT16 loader now accepts both
  `/USR/BIN/SSHD.ELF` and the suffix-omitted `/USR/BIN/SSHD` form. Add
  `test-fat16-app-read` against the real system image; SSHD now reaches its
  background start path in the rebuilt VM.

## 2026-12-21 — Direct TAP loader regression coverage

- Add host checks for large files, maximum-size blocks, short reads, malformed
  lengths, cancellation, read failure and rewind, plus actual runtime
  LOAD/VERIFY and ROM bank guards for 48K/128K/+2.
- Execute a 327,739-byte BASIC TAP in QEMU with all three models.
- Fix ZX48 log authorization for case-insensitive executable names and omitted
  .ELF suffixes, as accepted by the FAT application loader.
- Print TAP exit statistics as complete lines instead of one syscall per digit.

## 2026-12-21 — Additional TAP fixtures verified in VM

- Add `ZXDIAG.TAP`, `ZQLOAD48.TAP` and `ZQLOAD128.TAP` to the VDISK with
  source and license records in `vdisk/TAP_SOURCES.TXT`.
- Launch `ZXDIAG.TAP` through the direct file loader in QEMU. The diagnostic
  screen reports PASS for integrity, lower 16K, upper RAM walk, inversion,
  march and random tests, then reaches `*** Testing Completed ***`.
- Check `ZQLOAD48.TAP` as a legacy compatibility fixture. Its BASIC wrapper
  starts, then waits for its custom turbo tape loader; this is expected because
  ZX Fusion intentionally does not emulate sound/pulse cassette loading.
- Check `ZQLOAD128.TAP` in the VM. The file is present on the VDISK, but the
  FAT16 VFS now resolves its nine-character basename through the LFN chain;
  the BASIC wrapper starts and reaches the expected legacy turbo-loader wait.
- Add ASCII FAT16 LFN lookup while retaining short 8.3 matching. The VM check
  opens `ZQLOAD128.TAP` by its full name; Unicode normalization and malformed
  LFN-chain diagnostics remain future filesystem work.
- Validate FAT16 LFN slot order, continuity and short-name checksum before
  accepting a long-name match; incomplete or corrupted chains are ignored.
- Decode valid FAT16 LFN UTF-16 sequences to UTF-8, including surrogate pairs;
  malformed surrogate sequences are rejected during lookup.
- Clear stale LFN fragments when scanning unrelated directory entries, so a
  malformed or interrupted LFN sequence cannot make a later short-name entry
  resolve to the previous long name.
- Run the VFS storage and FAT consistency regression after the LFN changes;
  migration, nested files, repeated preparation and `fsck.fat` all pass.
- Add `test-z80-memory-wait` to lock down memory-wait callback addresses and
  `cyc`/`bus_cyc` accounting for a contended `LD A,(nn)` access.
- Extend the wait regression with monotonic bus-phase tracing across opcode,
  operand and data accesses; this is the baseline for the pending raster-level
  timing comparison.
- Refine `bus_cyc` to use Z80 M-cycle widths: opcode and prefix fetches are 4T,
  data reads and writes are 3T. The wait regression now locks down phases
  `0,4,7,10` for `LD A,(nn)` while preserving the architectural `cyc` count.
- Account for internal bus-idle T-states in `INC/DEC (HL)`, CB memory modify
  operations and DDCB writes, placing their write cycle at the correct phase.
- Stop issuing a spurious write bus cycle for `BIT n,(HL)`; the instruction now
  only performs its documented memory read.
- Place DD/FD indexed write cycles after their internal T-states for
  `INC/DEC (IX/IY+d)`, `LD (IX/IY+d),n` and register-to-indexed-memory loads.
- Place block transfer and input writes after their internal cycles: `LDI/LDD`
  now inserts 2T and `INI/IND` inserts the 4T I/O interval before RAM writes.
- Account for NMI and IM1/IM2 acknowledge phases before stack/vector memory
  accesses, keeping interrupt contention aligned without changing `cyc` totals.
- Account for the two-T IM0 acknowledge extension before executing the supplied
  interrupt opcode.
- Correct AY channel selection to honor separate tone/noise mixer bits and
  provide a register-6 noise-frequency fallback for noise-only channels.

## 2026-12-21 — Direct TAP loading for 128K and +2

- Add TAPE128/TAPEPLUS2 file mounts with model-specific ROM selection and
  bank-aware LD-BYTES interception. F9 rewinds the mounted file.
- Disable PULSE/TZX launcher commands: normal loading uses direct file blocks,
  without cassette waveforms or cassette-speed delays.
- Native build completed; VM verification remains pending.

## 2026-12-21 — Cassette loading policy

- Record the project decision that sound-based cassette loading is obsolete and
  is not used by the normal ZX Fusion launcher.
- `PULSE` and `TZX` are reserved legacy commands and are rejected explicitly;
  TAP files are loaded through direct VFS blocks without sound or cassette
  timing. PC-speaker beeper and AY output remain available for running programs.

## 2026-12-21 — Streaming TAP loading

- Read direct-launch and ROM fast-load TAP images through VFS descriptors,
  removing the 256 KiB image limit while retaining bounded block storage.
- Share CODE header/data handling between memory and file iterators; retain
  LOAD/VERIFY semantics and report file I/O failures separately from EOF.
- Validate block boundaries before launch, allow cancellation of the scan,
  close handles on all exits, and allow large TAP launches from ZXFM.
- Pulse/TZX loading and native BASIC import retain their existing limits.
- Build completed; VM verification of this new path is pending.

## 2026-12-21 — Persistent HOME and VFS

- Add a persistent 256 MiB FAT16 HOME sidecar, migrate the complete old HOME
  tree, and retain a source-image backup. Build system images via a temporary
  image and refuse to overwrite a running VM's disk.
- Introduce VFS mount/driver routing and process-owned open/read/write/seek/close
  syscalls, with process-exit cleanup, bounded buffers and open-file mutation
  guards. Preserve the old ABI and route SDK whole-file reads through handles.
- Stream file copies across volumes and retain FAT attributes/timestamps.
- BASIC SAVE creates or atomically replaces named program/array files in HOME;
  it no longer requires a preallocated file of the same size.
- Reduce per-sector AHCI timer waits with bounded polling; cache FAT chain reads
  and avoid rereading each FAT sector for every cluster allocation candidate.
- Add isolated migration/FAT-consistency tests and a native FDTEST application.
  VM SSH runs passed twice: 320 KiB I/O, pointer/access checks, descriptor limits
  and exit cleanup. VM checks also covered BASIC SAVE to a new file, ZXFM,
  paused ZX48 saving and restoring a snapshot after a system rebuild.
  Host Z80 tests also pass compressed/raw RAM roundtrips for
  48K, 128K and +2. This does not claim ext4/Btrfs or full POSIX support.

## 2026-12-20 — Compressed ZX48 snapshots

- Save F6 version-3 Z80 snapshots with standard per-page RLE for 48K, 128K,
  and original +2 machines. Use raw pages whenever compression is not smaller.
- Bound compression to the existing raw-page buffer budget, split long runs,
  escape ED pairs, and preserve the literal byte after a lone ED.
- Keep CPU, paging, AY and frame-phase fields unchanged. Runtime restore and
  interoperability checks against an independent emulator remain pending.
  Host compressed/raw memory roundtrips pass for all three models.

## 2026-12-20 — Selectable ZX48 game control profiles

- Extend F8 to cycle Cursor, ROM cursor, both Sinclair digit mappings, QAOP,
  and Kempston-only keyboard routing, including while paused.
- Map Right Ctrl/keypad 0 to profile-specific fire in game modes; retain
  Left Ctrl as Symbol Shift and keep physical letter/digit keys available.
- Keep native BASIC's ROM cursor behavior and the default direct-TAP mapping.
  Profiles are session-local and do not alter snapshot formats.
- VM checks of the new profiles remain pending.

## 2026-12-20 — ZX48 pause and frame stepping

- Add F7 pause/resume at frame boundaries and F10 single-frame stepping while
  paused. Keep snapshot saving, arrow mapping and exit controls available.
- Sleep between paused input polls, mute speaker output, and reset host pacing
  deadlines on resume. Preserve emulated memory/cycle state while waiting;
  overlays and pause state are not stored in guest snapshots.
- VM smoke checks passed on the bundled CODE demo: pause overlay, one-frame
  stepping, saving while paused, exit and snapshot restore after image rebuild.
  Extended game/input-profile coverage remains pending.

## 2026-12-20 — Cached ZX48 input and redefinable arrows

- Add opt-in keyboard poll syscall 80: retain short make/break taps for one
  input interval and consume Ctrl+C in the same queue drain. ZX48 uses this
  call; the existing held-state API keeps its original semantics.
- Cache the Spectrum keyboard matrix and Kempston state from one host snapshot
  approximately four times per emulated frame, eliminating per-IN input
  syscalls in ZX48 while retaining matrix ghosting.
- Map arrows to plain 5/6/7/8 for direct TAP games and snapshots, allowing
  single-key assignment in game menus. F8 toggles CAPS SHIFT combinations for
  ROM editing; direct ROM boot starts with that mapping.
- Build ZX48 and native BASIC successfully. Runtime latency and game key
  assignment have not yet been verified with this change.

## 2026-12-20 — Persistent ZX48 loader diagnostics

- Add a separate bounded direct-TAP journal module writing `/VAR/LOG/ZX48.LOG`.
  Retain the latest 32 reads with destination, count, block flags, caller,
  partial-transfer state and distinct failure reasons; record normal exit PC.
- Permit the canonical ZX48 executable to replace only this 8 KiB diagnostic
  file outside its ordinary `/HOME` write area. Log failure remains nonfatal.
- Preserve the journal across image rebuilds and document SSH inspection.

## 2026-12-19 — Route game tapes to the Spectrum runtime

- Match direct LD-BYTES transfers to the requested byte count rather than
  requiring identical physical block lengths. Preserve partial writes,
  VERIFY mismatch position, checksum accumulator and CP/XOR result flags.
- Print block count, failed-read count and file offset after direct TAP
  execution to make loader failures easier to locate without cassette timing.
- Open TAP files from ZXFM with ZX48 and automatic 48K ROM direct block loading;
  retain native BASIC import on F4. Extend the kernel Spectrum-open handoff
  to accept TAP paths. Submit LOAD after ROM startup without user input.
- Remove pulse playback from normal TAP launch; retain direct CODE launch
  and report missing blocks without falling through to the ROM tape reader.
- Avoid treating machine code embedded in BASIC tape loaders (such as the
  local RTYPE.TAP) as native BASIC source. Game execution still depends on
  custom-loader and Z80 compatibility; this is not a verified R-Type playthrough.

## 2026-12-19 — Snapshot validation and CPU restoration

- Restore standard AY expansions from extended 48K `.Z80` snapshots,
  independently of 128K memory paging. Preserve AY presence and register
  state on F6 save; reject unsupported Fuller Audio Box snapshots.
- Restart the AY envelope at the restored snapshot cycle instead of treating
  the video-frame phase as elapsed envelope time.
- Validate complete extended `.Z80` headers before detecting the machine.
  Distinguish malformed 128K headers from unsupported hardware.
- Reject 16K-modified 48K snapshots, version-1 SamRom snapshots, and paged
  Interface 1/MGT/Multiface ROMs instead of resuming with incompatible memory.
- Restore frame phase in the snapshot loader and clear stale INT/NMI, EI
  delay, HALT and WZ state while preserving host callbacks.
- Correct runtime and CPU-core documentation for the implemented live ULA
  interrupt window (32 T-states on 48K, 36 on 128K/+2) and IM0 timing.

## 2026-12-19 — Direct Spectrum screens and ROM images

- Restore original Spectrum +2 `.Z80` snapshots with their own ROM image,
  including hardware-mode 12 and modified 128K headers. Preserve the +2 model
  when saving a version-3 `.Z80` snapshot. Add `ROMPLUS2` and a bundled,
  separately licensed `PLUS2.ROM` for direct +2 BASIC boot.
- Preserve the video-frame T-state position in version-3 `.Z80` snapshots.
  Resume the remaining part of the frame before the next interrupt and align
  floating-bus reads with the restored phase. Older snapshot formats retain
  frame-start timing.
- Model 48K/128K ULA floating-bus reads on unattached odd ports. Return the
  active bitmap or attribute byte from the selected screen bank at display
  fetch T-states, with `0xFF` during idle periods; preserve Kempston and AY
  device reads.
- Save uncompressed version-3 48K/128K `.Z80` snapshots with F6 to new
  numbered files in `/HOME`. Preserve CPU PC without using stack RAM and
  include 128K paging and AY register state.
- Save a running ZX48 machine with F5 to a new numbered `.SNA` file in
  `/HOME`, supporting 48K and 128K RAM layouts. Show the path or disk/stack
  error on screen, leave emulated RAM untouched, and expand atomic file
  replacement to the existing 256 KiB read limit so snapshots fit.
- Give 128K AY tone registers an audible, single-voice PC-speaker fallback.
  Apply register masks, approximate envelope level per frame, choose the
  loudest enabled tone channel, and let an active ULA beeper take priority.
  Full three-channel PCM mixing and noise remain pending.
- Bundle the original 48K and 128K Spectrum ROMs in `vdisk/` for ZX48.
  Document their source, hashes, and separate Amstrad redistribution permission
  in `docs/ROM_LICENSE.md`; they are not covered by ZX Fusion's MIT license.
- Open a separately supplied `.ROM` directly from ZXFM or the ZX48 path prompt.
  Select 48K for exactly 16,384 bytes and 128K for exactly 32,768 bytes;
  reject other sizes before launch from ZXFM. Keep `ROM` and `ROM128` commands
  for default image locations and restore ZXFM navigation after exit.

- Accept valid 128K `.SNA` snapshots with a stack pointer outside RAM and
  snapshots whose saved PC is zero. Keep the 48K SNA RAM-stack check because
  that format recovers PC from the stack. Extended `.Z80` snapshots likewise
  permit PC zero; missing ROM images remain a runtime limitation.
- Display standard 6912-byte Spectrum `.SCR` screens through ZX48, directly
  from ZXFM or by entering their path at the ZX48 prompt. Reject invalid
  lengths, keep the image visible until Escape/Ctrl+C, and generate a sample
  `Z80DEMO.SCR`. Report unsupported file types explicitly.

## 2026-12-16 — Initial 48K Z80 snapshot runtime

- Open `.SNA` and `.Z80` snapshots directly with Enter in ZXFM. The kernel
  hands the selected path to the separate ZX48 process and restores both ZXFM
  panels when it exits. F3 identifies snapshot files without showing binary
  bytes as text; oversized snapshots are refused before launch.
- Add ZX Spectrum 128K RAM paging through port `0x7FFD`, shadow-screen
  selection, ROM bank selection and paging lock. Load plain 128K `.SNA` and
  version 2/3 `.Z80` snapshots, and boot an optional 32 KiB `128.ROM` with
  `ROM128`. Keep AY register state; audio synthesis remains pending. Increase
  the read-file limit to 256 KiB for 128K snapshots.
- Add ZX48 `TZX` pulse playback for standard/turbo data, pure tone, pulse
  sequences, pure data, timed pauses, and signal-level blocks. Validate the
  whole image and reject unsupported control flow and recordings instead of
  silently skipping their signals. F9 starts or rewinds mounted pulse tapes.
- Add ZX48 `PULSE` mode for standard TAP cassette playback. It feeds timed
  pilot, sync, data, and pause intervals to bit 6 of even-port reads, starting
  at the ROM's first LD-BYTES call. Keep `TAPE` as the fast-load option.
- Add ZX48 reset boot from a separately supplied 16 KiB 48K ROM. Enter `ROM`
  for the standard ROM locations or an absolute `.ROM` path to run the original
  Spectrum BASIC; reject missing and incorrectly sized images.
- Add ZX48 `TAPE` mode, which mounts a standard TAP and feeds blocks to the
  ROM's LD-BYTES routine for LOAD/VERIFY. This covers ROM BASIC loaders while
  leaving cassette pulse timing and custom tape loaders for later work.
- Add a process-owned, nonblocking PC-speaker tone syscall. ZX48 estimates
  periodic beeper pitch from ULA port bit 4 transitions per frame and releases
  the tone on exit or fault. Exact waveforms and AY audio remain pending.
- Add `ZX48.ELF` as an isolated user application that restores and executes
  48K `.SNA` snapshots in private memory. It connects Z80 I/O to the Spectrum
  keyboard and border, submits the bitmap and attributes as a frame, and paces
  execution at 50 Hz. Escape and Ctrl+C return to the shell.
- Import the MIT-licensed `superzazu/z80` CPU core with full 16-bit I/O ports
  and freestanding guest support. Preserve its license and source provenance.
- Add a bulk 6912-byte screen syscall and a ROM-independent demo snapshot.
  The VM runs the demo's Z80 drawing code; full Spectrum hardware and ROM
  compatibility are still in development.
- Add validated direct loading of standard CODE header/data pairs from TAP
  files. Multiple CODE blocks are copied into private 48K RAM and execution
  starts at the first load address. A generated `Z80DEMO.TAP` exercises the
  path without a ROM. Cassette pulse playback and BASIC loaders remain future
  work.
- Load 48K `.Z80` snapshots (versions 1, 2, and 3), including ED ED compressed
  RAM and raw or compressed 16K pages. Reject incomplete page sets and hardware
  modes that ZX48 does not emulate. Generate v1 and v3 demo snapshots.
- Emulate Kempston joystick reads on port `0x1F` and its aliases, mapping PC
  cursor/keypad directions and Space/Right Ctrl to the five active-high bits.
  Sinclair joystick modes remain available through Spectrum digit keys. A
  generic game-controls syscall keeps Kempston port decoding in ZX48/BASIC,
  rather than adding that port to the kernel.
- Move Spectrum keyboard row and port decoding into a shared user-space module
  used by ZX48 and BASIC. Add a generic 256-key held-state snapshot syscall;
  PC arrows synthesize the Spectrum CAPS SHIFT cursor combinations. Keep the
  older keyboard-port syscall for existing binaries.
- Anchor ZX48 frame boundaries to absolute Z80 T-state deadlines and sample
  each ULA interrupt as a short pulse. This prevents instruction overshoot
  from accumulating across frames and prevents a missed interrupt from firing
  later after `EI`.
- Keep ZX48's Escape exit responsive while Spectrum programs continuously
  poll keyboard or joystick ports by checking the held-key snapshot instead
  of relying on a raw key event that guest input polling can consume.
- Model keyboard matrix ghosting for multi-key combinations in the shared
  ZX48/BASIC port decoder, including CAPS SHIFT + B + V appearing as Space.
- Record potentially useful upstream implementations and license boundaries
  in `docs/UPSTREAM_RESEARCH.md`.

## 2026-12-16 — Spectrum BASIC memory and keyboard compatibility

- Add private 64 KiB Spectrum address space for BASIC `PEEK`/`POKE`, while
  mapping bitmap and attribute bytes to the live display and preserving UDGs.
  `POKE 23693` now updates permanent `ATTR_P` colors.
- Implement `IN` on Spectrum keyboard matrix ports using held PC keys. Add
  active-low row selection and Shift/Ctrl mappings for CAPS/SYMBOL SHIFT.
- Accept longer `DATA` items, preserve lexical boundaries before tokenized
  keywords, evaluate chained numeric comparisons and Spectrum string `AND`.
  These let the original SPACE10.TAP initialize and enter its game loop.
- Add original SPACE10.TAP integration coverage alongside Snake10 and the
  BASIC numeric regressions.

## 2026-12-15 — Snake TAP compatibility and CPU context fixes

- Accept tokenized TAP programs beginning with line 0, including SPACE10.TAP;
  distinguish the line number from a zero-filled end marker.
- Preserve x87/SSE registers and MXCSR across exceptions, IRQs, syscalls and
  process switches. Lazy BSS page faults no longer corrupt vectorized BASIC
  screen initialization. Give the scheduler idle loop its own stack to prevent
  resumed syscalls from overwriting idle frames. Clear kernel BSS explicitly
  on warm and cold boots.
- Fix PRINT comma padding, temporary attributes, transparent cell colors and
  permanent colors retained by CLS/RUN. Use Spectrum black-on-white defaults.
- Share native console attributes with PEEK/POKE and ATTR; recolor retained
  character shapes when attribute RAM changes. Initialize attribute RAM to
  black ink on white paper at boot.
- Accept SCREEN$/ATTR reads on all 24 rows and finish GO TO beyond the final
  program line normally.
- Evaluate numeric function expressions in direct PRINT (including PEEK and
  PI) instead of emitting their source text.
- Add original Snake10 TAP integration coverage for wall collisions, steering,
  food, screen colors and repeated runs, plus an optional guest FPU context
  diagnostic.

## 2026-12-12 — Development snapshot

- Enable ChaCha20-Poly1305 in SSH negotiation after fixing the inbound parser
  to accept valid 8-byte packet bodies, including the short NEWKEYS packet used
  during rekey. RFC-vector tests and live OpenSSH strict-KEX rekey at 16 KiB
  now pass with both ChaCha20-Poly1305 and AES-256-CTR/HMAC-SHA-512.
- Extend SSH key-expansion coverage to the 64-byte output required by
  ChaCha20-Poly1305.
- Start SSHD automatically after disk initialization for temporary development
  access. Its fixed SSH status messages are mirrored to QEMU's debug log without
  logging passwords or remote shell output.
- Confined authenticated SSH shell and SFTP path access to `/HOME`. SSH sessions
  now start in `/HOME`; path traversal and absolute paths outside the home tree
  are rejected for listing, reading, metadata, and mutation requests. OpenSSH
  integration verifies that the shell cannot read `/ETC/SSH/PASSWORD`, SFTP
  cannot list `/ETC/SSH`, and normal SFTP/SCP transfers still work.
- Negotiated OpenSSH Strict KEX. The server rejects out-of-order key-exchange
  messages and resets packet sequence counters after `NEWKEYS` at initial
  exchange and every rekey. Protocol and live OpenSSH checks verify the markers
  and a client rekey followed by encrypted shell input.
- Added OpenSSH remote TCP forwarding (`ssh -R`) for fixed and dynamically
  allocated ports. A port-zero request selects an available guest port from
  30000–39999 and returns it in `SSH_MSG_REQUEST_SUCCESS`. The kernel now
  owns multiple listeners per process, SSHD accepts forwarded TCP connections,
  opens `forwarded-tcpip` channels, and handles forwarding cancellation. The
  integration runner checks bidirectional forwarding through QEMU's loopback
  host mapping. Agent forwarding remains unsupported.
- Clear per-client transport keys, handshake/output buffers, and per-channel
  SFTP, terminal, and forwarding data when their SSH client or channel closes.
- Added IPv4 DNS resolution through QEMU's DNS proxy and enabled hostnames as
  SSH local-forward targets (`ssh -L`). The optional `sshd-check.py
  --dns-forward-host example.com` integration check verifies DNS plus HTTP data.
- Added negotiated SSH `hmac-sha2-512` alongside `hmac-sha2-256`, including
  streaming HMAC, 64-byte MAC framing, and direction-specific rekey key changes.
  RFC 4231 HMAC and packet integrity vectors pass; OpenSSH AES-128/SHA-256 and
  AES-256/SHA-512 sessions are covered by the live integration runner.
- Added AES-192-CTR negotiation, key expansion, and streaming encryption. NIST
  CTR vectors and an OpenSSH AES-192-CTR/HMAC-SHA-512 login pass.
- Added OpenSSH HMAC-SHA-256/512 encrypt-then-MAC packet framing. SSHD verifies
  tags over the clear length and encrypted packet before decrypting; packet
  tests reject modified tags and OpenSSH live checks force both SHA-256-ETM and
  SHA-512-ETM sessions.
- Expanded Ed25519 public-key authentication to up to 16 configured keys while
  preserving single-key image configuration and fallback for older images.
- Added the interoperable `curve25519-sha256@libssh.org` KEX alias. OpenSSH's
  forced-alias integration session uses AES-192-CTR and SHA-512-ETM.
- Expanded per-process user mappings to 8–12 MiB, moved the user stack to the
  top of that region, and increased ELF page tracking for the full 1024-page
  window. SSHD now supports four isolated channels per transport; verified by
  holding three OpenSSH PTY channels open while running a fourth `exec` channel,
  plus the full live OpenSSH integration suite.
- Hardened password and keyboard-interactive checks to compare a fixed 32-byte
  buffer without reading past short client-supplied password fields. Stopping
  SSHD now releases forwarded TCP handles across all channels. OpenSSH live
  checks reject truncated credentials through both password authentication
  methods.
- Corrected SSH identification parsing to accept hyphenated software-version
  names as allowed by RFC 4253, and added transport parser tests for banners,
  compatibility versions, and malformed identification lines.
- Added negotiated AES-256-CTR alongside AES-128-CTR. Key expansion now follows
  the selected cipher independently in each traffic direction and across rekey;
  NIST CTR vectors and OpenSSH's forced AES-128-CTR session and AES-256-CTR
  session/rekey pass.
- Implemented SSH Curve25519/Ed25519 key exchange and persistent kernel-managed
  host key storage, then activated AES-128-CTR/HMAC-SHA-256 encrypted transport.
- Added password authentication for the development `zx` account and an SSH
  session channel with an interactive shell and `exec` commands. Verified with
  live OpenSSH password login, filesystem-backed commands, and a PTY.
- Added Ed25519 public-key authentication for a configured OpenSSH `.pub` key,
  verifying signatures over the SSH session identifier and authentication
  request. Checked both accepted and unlisted keys against a live OpenSSH client.
- Added per-session remote directories, filesystem-backed `ls` and `cat`, PTY
  mode parsing, character echo and erase, Ctrl+C/Ctrl+D handling, and SSH channel
  peer-window/max-packet accounting.
- Added a bounded per-channel output queue so shell output waits for available
  SSH channel window space and resumes when the client sends `WINDOW_ADJUST`.
- Expanded the OpenSSH integration check to require rejection of an incorrect
  password as well as successful password and PTY sessions.
- Added SSH global-request handling so OpenSSH keepalive probes receive a
  standards-compliant unsupported-request reply without terminating sessions.
- Added client-initiated SSH rekey with continuous packet sequence numbers,
  stable session identifiers, and independent inbound/outbound NEWKEYS
  transitions. OpenSSH integration now verifies shell traffic after a forced
  16 KiB rekey. Authenticated long-lived sessions also rekey after one hour.
- Added the SFTP v3 subsystem for path resolution, metadata, directory listing,
  file downloads and uploads, removal, directory creation, and rename within
  `/HOME`. FAT16 file creation and size-changing replacement use a staged file
  and atomic directory-entry swap. Added SFTP `FSETSTAT` support for file size,
  write mode, and FAT16 timestamps, plus SSH channel exit status on subsystem
  EOF. OpenSSH verified `ls`, a 32 KiB `get`, SFTP create/rename/remove, and
  `scp -p` upload/download byte-for-byte round trips.
- Added outbound IPv4 TCP connects and OpenSSH `direct-tcpip` support for local
  `ssh -L` forwarding. The live test sends and echoes 4 KiB through the tunnel.
  The current implementation supports one forwarded channel per SSH session
  and numeric IPv4 target addresses.
- Made SSH encrypted packet queueing transactional: a frame rejected by a full
  output queue no longer advances AES-CTR or padding randomness. Direct TCP
  channel EOF is deferred until queued channel data is ready, preserving stream
  order through output backpressure.
- Aligned OpenSSH `exec` behavior with remote-command conventions: no synthetic
  shell banner, command output drains before exit-status/EOF/CLOSE, and unknown
  commands return status 127. The integration test checks the client-visible
  status as well as output.
- Split SSH connection state from SSH channel state and added a two-channel
  pool per TCP transport. Session shells, command execution, SFTP buffers,
  receive windows, and deferred output queues are isolated by server channel
  ID; closing one channel no longer tears down its SSH connection. Sized the
  pool so SSHD's BSS remains inside the current user address window.
- Added RFC 4256-style keyboard-interactive password authentication with a
  single non-echoing password prompt. OpenSSH integration verifies successful
  login with the separate password method disabled and rejects a wrong answer.
- Added RFC 8308 extension negotiation and a `server-sig-algs` advertisement for
  Ed25519, plus graceful SSH disconnects and explicit rejection of unsupported
  password-change requests.
- Added per-channel `env` request handling with a safe locale/terminal-variable
  allowlist; the interactive shell's `env` command reports only variables sent
  on that SSH channel.

- Organized the guest filesystem around Linux-like paths such as `/BOOT`,
  `/USR/BIN`, `/ETC`, `/HOME`, `/MNT`, `/TMP`, and `/VAR`, while keeping the
  FAT16 implementation and Spectrum compatibility goals.
- Expanded the kernel and native application model with isolated processes,
  round-robin scheduling, process creation, yield, and sleep calls.
- Added the QEMU E1000 network path, static IPv4 setup, ARP, ICMP diagnostics,
  and a bounded TCP API with a host-loopback status service.
- Renamed the text TCP command demo to the `sshd` system command and
  `/USR/BIN/SSHD.ELF`. Its diagnostic text commands remain available on port
  2322 alongside SSH.
- Temporarily start SSHD at boot for remote debugging, and expose a local QMP
  socket at `build/qmp.sock` by default so the VM can be controlled and stopped.
- Added SHA-256/SHA-512, HMAC, HMAC-DRBG, SSH packet framing and KEX negotiation,
  X25519, Ed25519 signing, AES-128-CTR, authenticated SSH packet transport, and
  RFC 4253 key expansion. Crypto primitives are checked against known vectors.
- Continued ZX Spectrum BASIC compatibility, including PRINT formatting and
  control codes, arrays, strings, graphics, sound, and bundled sample programs.
- Added ROM-independent `BLOCKIO.SNA` for VM/raster verification of repeated
  `LDIR/CPIR/INIR/OTIR`; it leaves a stable screen marker after all four
  instructions complete. The snapshot was launched through ZXFM in a fresh VM
  and reached the final `OTIR` stage; raster-sensitive contention comparison
  remains tracked separately.
- Added an OS-independent AY sample mixer core with three tone channels,
  tone/noise gating, envelope levels, and a 17-bit noise LFSR. `make
  test-ay-mixer` covers tone and noise generation; connecting it to a PCM sink
  remains the next audio step.
- Extended FAT16 LFN comparison with strict UTF-8 decoding, Latin base-letter
  normalization, combining-mark skipping, `ß -> ss`, and Cyrillic case-folding.
  Added `make test-fat16-lfn-fold`; full Unicode decomposition tables remain
  a separate TODO item.
- Added an optional Z80 I/O contention callback and connected ZX48's ULA phase
  delay for even-port accesses. `make test-z80-io-wait` verifies wait and bus
  phase accounting while existing block-I/O regressions remain unchanged.
- Expanded ZXFM with two-panel navigation and file operations, and documented
  system layout, BASIC compatibility, application APIs, and networking.

## 2026-12-21

- Added an optional QEMU AC'97 device path and a kernel PCI probe. A fresh VM
  detects the controller at NAM `0x6000` / NABM `0x6400` and enables I/O plus
  bus mastering; PCM DMA playback remains a separate follow-up.
- Added the first AC'97 PCM-out DMA ring bring-up: 32 cyclic 4 KiB buffers,
  44.1 kHz codec setup, and stream start. VM debug output confirms the ring
  starts with silence; user sample submission and completion IRQs remain open.
- Added bounded `ZX_SYS_PCM_WRITE` / `zx_pcm_write` submission with mapped-range
  validation, 2048-sample blocks, and DMA-ring backpressure. The syscall is
  compiled into the system ABI; AY stream wiring and completion IRQ handling
  remain open.
- Wired `ZX48.ELF` AY register writes to the mixer and render 882 samples per
  frame through the PCM syscall. Systems without AC'97 automatically retain
  the PC-speaker fallback; completion IRQs and audible VM verification remain.
- Added AC'97 completion IRQ handling on legacy IRQ11, including PIC unmasking
  and stream-status acknowledgement. A fresh VM reports one completion IRQ
  without an interrupt storm.
- Verified a clean UEFI boot with fresh `OVMF_VARS` after raising the loader
  limit for the generated kernel above 512 KiB. The kernel now reaches SSHD
  initialization without the previous reset loop, and an OpenSSH password
  login to port 2322 succeeds.
