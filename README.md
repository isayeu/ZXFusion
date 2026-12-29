# ZX Fusion

**An experimental modern x86-64 operating system with a ZX Spectrum
compatibility subsystem, organized as a general-purpose system with Linux-like
hierarchy and operating principles.** ZX Fusion is not only a Spectrum runtime:
the kernel provides ring-3 process isolation, private address spaces, NX and
read-only kernel pages, preemptive scheduling, UEFI boot, PCI device discovery
and drivers, a VFS with mount points and process-owned streaming handles, and a
TCP/IP stack, with SSH implemented as a user-space server.
It also includes a native BASIC interpreter, FAT16 storage, a two-panel file
manager, a 256×192 graphics mode, and PC-speaker sound. Full Spectrum
compatibility is a project goal, not current functionality: the Z80 runtime can
execute 48K/128K `.SNA` and 16K/48K/128K/+2/+2A/+3 `.Z80` snapshots and directly load standard CODE
`.TAP` blocks. AY (including standard 48K expansions in `.Z80` snapshots) now
runs through a three-channel PCM mixer together with a T-state-timed 1-bit
beeper; without AC'97 the earlier single-voice PC-speaker fallback remains.
Several peripherals and some ULA timing details are still missing; the 16K
hardware modifier, +2A/+3 memory map, four-bank ROM boot and +3 floating-bus
latch are now present. Process/SDK ABI v2 is complete: argv/env,
wait/join/kill, priority, eight slots, a user heap and ZXFM argument handoff
are present. IPC base mechanisms are complete: message channels, handle
inheritance and rights/transfer, blocking single-handle and wait-any,
nonblocking select, stream pipes, shared-memory mappings and per-process
capability masks. The modern-OS roadmap continues with SMP/threads, user
permissions,
ACPI suspend/resume, APIC timer, security hardening and a richer storage
stack. Three text virtual consoles with a shared kernel shell and opt-in
persistent per-console USHELL sessions are implemented; the remaining local
terminal, default per-console shell and native-multiplexer plan is in
[docs/TERMINAL.md](docs/TERMINAL.md); upstream tmux is deferred until a
POSIX compatibility layer exists.

**Экспериментальная современная ОС для x86-64 с подсистемой совместимости
ZX Spectrum, организованная как система общего назначения с иерархией и
принципами, близкими к Linux.** ZX Fusion — не только среда Spectrum: ядро
обеспечивает ring-3 изоляцию процессов, приватные адресные пространства, NX и
read-only страницы ядра, вытесняющее планирование, UEFI-загрузку, обнаружение и
драйверы PCI-устройств, VFS с точками монтирования и потоковыми файловыми
дескрипторами, принадлежащими процессам, а также стек TCP/IP; SSH реализован
как пользовательский сервер. В систему также входят интерпретатор BASIC, FAT16,
двухпанельный файловый менеджер, графический режим 256×192 и звук через
PC speaker. Полная совместимость со Spectrum — цель, а не текущее состояние:
среда Z80 запускает снимки 48K/128K `.SNA` и 16K/48K/128K/+2/+2A/+3 `.Z80` и напрямую загружает
стандартные блоки CODE из `.TAP`. AY (включая штатные 48K-расширения в `.Z80`)
теперь сводится в трёхканальный PCM-микс вместе с T-state-точным 1-битным
beeper; без AC'97 остаётся прежний одноголосный PC-speaker fallback. Карта
памяти +2A/+3, загрузка четырёхбанкового ROM и 16K hardware modifier уже
реализованы; uPD765A FDC и `.DSK` поддерживаются, а часть периферии и
`.SNA` для +3 всё ещё отсутствуют;
+3 floating-bus latch
и базовая точность ULA уже реализованы. Process/SDK ABI v2 завершён: argv/env,
wait/join/kill, priority, восемь слотов, user heap и передача аргументов из
ZXFM уже есть. Базовые IPC-механизмы завершены: message channels,
наследование handles и rights/transfer, blocking wait для одного handle или
набора, nonblocking select, stream pipes, shared memory mappings и
per-process capability masks. Следующие вехи — SMP/потоки,
права пользователей,
ACPI suspend/resume,
таймер APIC, усиление безопасности и более развитый стек хранения. Три
текстовые виртуальные консоли с общим kernel-shell и opt-in постоянными
per-console сессиями USHELL уже реализованы; план оставшихся локальных
терминалов, per-console shell по умолчанию и нативного мультиплексора — в
[docs/TERMINAL.md](docs/TERMINAL.md); upstream tmux отложен до появления
POSIX-слоя.

## Design direction / Направление развития

ZX Fusion combines two goals: preserve the ZX Spectrum software and hardware
environment, while presenting it inside a modern general-purpose operating
system. The Spectrum defines the machine personality and compatibility
contract; Linux is the reference for the system hierarchy and workflow: a
root-based file tree, mounted volumes, commands and applications, independent
processes, and clear kernel/user boundaries. This does not imply Linux ABI or
POSIX compatibility.

Совмещаем две цели: сохранить среду программ и устройств ZX Spectrum и
предоставить её внутри современной ОС общего назначения. Spectrum задаёт
совместимое окружение; Linux служит ориентиром для иерархии и принципов работы:
корневое дерево файлов, подключаемые тома, команды и приложения, отдельные
процессы и граница между ядром и пользовательскими программами. Совместимость
с Linux ABI или POSIX этим не подразумевается.

## Modern OS direction / Направление современной ОС

The modern-OS track is a first-class goal alongside Spectrum compatibility, not
an afterthought. The kernel and system services already provide protected ring-3
processes, private address spaces, NX/read-only kernel pages, a preemptive
scheduler, UEFI boot and PCI device discovery, a VFS with explicit mounts and
process-owned streaming handles, AHCI/AC'97/E1000 drivers, DHCP-configured IPv4
with on-link/default routes, TCP and an SSH server. Process/SDK ABI v2 is
complete (argv/env, wait/join/kill, priority, eight slots, a user heap and ZXFM
argument handoff are available). IPC base mechanisms are complete: message
channels, handle inheritance and rights/transfer, blocking single-handle and
wait-any, nonblocking select, stream pipes, shared-memory mappings and
per-process capability masks. The next modern-OS milestones are SMP/threads,
user accounts and permissions, security hardening (kernel KASLR, user image
ASLR, stack and heap-base ASLR, a guard page, kernel/user stack canaries,
per-process FS/NET/PROC/AUDIT capability masks, per-handle rights/transfer and
the kernel audit ring are present; CPU feature fallbacks are documented), ACPI suspend/resume,
APIC timer and device management, a modern filesystem
engine and production TCP reliability.

Современная ОС — равноправная цель наряду с совместимостью Spectrum, а не
второстепенное дополнение. Ядро и системные сервисы уже дают защищённые ring-3
процессы, приватные адресные пространства, NX/read-only страницы ядра,
вытесняющий планировщик, UEFI-загрузку и PCI-обнаружение устройств, VFS с
явными точками монтирования и принадлежащими процессам потоковыми файловыми
дескрипторами, драйверы AHCI/AC'97/E1000, DHCP-настроенный IPv4 с таблицей
маршрутов, TCP и SSH-сервер. Process/SDK ABI v2 завершён (argv/env,
wait/join/kill, priority, восемь слотов, user heap и передача аргументов из
ZXFM). Базовые IPC-механизмы завершены: message channels, наследование
handles и rights/transfer, blocking wait для одного handle или набора,
nonblocking select, stream pipes, shared memory mappings и per-process
capability masks. Следующие вехи — SMP/потоки,
пользователи и права,
усиление безопасности (KASLR, image ASLR, stack ASLR, heap-base ASLR, guard page,
stack canaries, per-process FS/NET/PROC/AUDIT capability masks,
per-handle rights/transfer и kernel audit ring уже есть; fallback-и CPU-функций
документированы),
ACPI suspend/resume, таймер APIC и управление устройствами, современный файловый
движок и надёжный TCP.

Spectrum compatibility remains a user-space workload, not the definition of the
operating system; see the roadmap in [TODO.md](docs/TODO.md).
Совместимость со Spectrum остаётся пользовательской нагрузкой, а не
определением ОС; см. план в [TODO.md](docs/TODO.md).

## Current features / Возможности

- Modern protected kernel: UEFI boot, x86-64, interrupt handling, physical and
  virtual memory, per-process address spaces, NX/read-only kernel pages, ring-3
  user applications and a 100 Hz preemptive round-robin scheduler for up to eight
  concurrent processes.
- ACPI table discovery (RSDP, RSDT/XSDT, FADT, DSDT `_S5`, HPET), PM1a/PM1b
  poweroff and the FADT reset register. The 100 Hz system tick uses HPET timer 0
  in legacy replacement mode, with PIT fallback; the HPET main counter provides
  sub-tick PC-speaker/BASIC BEEP timing. Local shell commands `shutdown`/
  `poweroff` and `reboot` are available.
- SMEP/SMAP when supported and W^X user mappings: ELF rejects W+X segments;
  SMAP user-memory access is confined to the syscall dispatch window, while
  interrupt and exception entry clears AC.
- Per-process user-stack and heap-base ASLR: eight stack locations are selected
  per spawn, a guard page separates the 64 KiB stack window from the user heap,
  and each process reserves a random 0-63-page base region in its heap.
- Kernel KASLR: the UEFI loader selects one of 32 prelinked kernel layouts in
  64 KiB steps, reserves the 2-8 MiB kernel/staging region and enters the
  selected layout's base; the boot and TSS stacks stay at fixed top addresses.
- User image ASLR: the ELF loader applies explicit relocation sections and maps
  each native image at a random page-aligned bias inside the 8-10.75 MiB image
  window, keeping it below the shared-memory, heap and stack regions.
- CPU feature fallbacks and limitations are explicit in
  [docs/CPU_FEATURES.md](docs/CPU_FEATURES.md).
- Kernel and native apps are built with `-fstack-protector-strong` using a
  global guard; the kernel guard is randomized before its first C call, and the
  user runtime initializes its own canary from `zx_random` when available.
- Shell commands: `help`, `ls`, `cat`, `df`, `cd`, `pwd`, `mkdir`, `rm`, `cp`,
  `mv`, `basic`, `zxfm`, `playwav`, `sshd`, `run`, `clear`, `console`, `mem`,
  `uptime`, `hostname`, `shutdown`, `poweroff`, and `reboot`. `cp` and `mv`
  replace an existing destination file; directories and
  copying or moving a file onto itself are rejected. Programs in `/USR/BIN` can
  also be started by name without a path, for example `zx48` or `ushell`;
  arguments follow the program name.
- `USHELL.ELF` is an opt-in user-space shell prototype. Launch it with `ushell`
  (or `run ushell`); it implements file-system commands, hostname, uptime, echo,
  clear and exit through the SDK line editor, and can launch `/USR/BIN`
  applications by name with arguments. It waits for the child, follows child
  chain requests for BASIC, ZX48, PLAYWAV and ZXFM, resets console state and
  redraws its transcript. Its `cd` also updates the console current directory
  inherited by child applications. The kernel shell remains the default, but
  USHELL can be started as a persistent shell on each virtual console.
- Per-console USHELL sessions preserve their screen, current directory,
  transcript and foreground child when switching consoles; inactive console
  shells and applications are paused rather than running in the background.
- Native applications launched from the kernel shell use the same per-console
  foreground manager: they start asynchronously, preserve their screen, and
  pause or resume with console switches. Application chains such as
  `ZXFM` -> `BASIC`/`ZX48`/`PLAYWAV` return through that service, including
  when the user switches consoles while the chain is active.
- Three local text virtual consoles: each keeps its own framebuffer snapshot,
  input line, command history and current directory. Histories persist in
  `/VAR/LOG/SHELL.HST`, `SHELL2.HST` and `SHELL3.HST`. Switch with
  `Ctrl+Alt+F1..F3` or shell command `console N`. Foreground applications and
  their children, including graphics children, remain switchable and pause
  while their console is inactive.
  PageUp/PageDown browse a
  128-line per-console shell scrollback and return to the live screen; shell
  scrollback survives foreground application runs, and full-screen applications
  return to the saved shell screen on normal exit. Text-screen cells,
  attributes, full-screen mode, graphics state and foreground ownership are
  per-console; graphics/input storage is PMM-backed.
- VFS with FAT16 system disk, persistent `/HOME` data disk, process-owned
  streaming file handles, and a read-only `/MNT/VDISK` volume. The QEMU launcher creates
  `/MNT/VDISK` from the host `vdisk/` folder on each run; it is read-only to the
  guest, and guest changes do not persist.
- ZX Fusion BASIC with program editing, loops, branches, subroutines, arrays,
  string operations, graphics commands, `LOAD`/`SAVE`, `CAT`, file `MOVE`,
  `RND`, `INKEY$`, and `BEEP`. `BEEP` accepts fractional seconds through a microsecond PC-speaker
  path; `PAUSE` aligns to the next 50 Hz frame. `Ctrl+C` interrupts a running
  program; `CONTINUE` resumes it.
- `ZXFM`, a two-panel file manager with navigation, BASIC open/view/edit,
  copy, move, directory creation, marking, and delete operations. Panel paths,
  selections and marks persist between sessions in `/HOME/ZXFM.STA`. Enter also
  runs `.ELF` applications as a foreground child and redraws ZXFM after the
  child exits.
- `PLAYWAV` plays integer and IEEE-float PCM WAV (8/16/24/32-bit PCM,
  32-bit float, WAVE_FORMAT_EXTENSIBLE), Ogg Vorbis (1-8 channels, 8-192 kHz,
  same-format chained links, downmixed to mono) and compiled STC Sound Tracker
  modules. STC uses a native
  50 Hz AY engine and the same 44.1 kHz AC'97 output; Ctrl+C stops playback.
- Native graphics API and PC-speaker tones generated through PIT channel 2.
- `ZX48.ELF`, a separate user process that runs 48K/128K/+2 `.SNA` and
  16K/48K/128K/+2/+2A/+3 `.Z80` snapshots, 48K/128K/+2/+3 ROM images (`ROM16`
  boots the 48K ROM in 16K mode) and standalone CODE blocks from `.TAP`
  files. It has private
  memory, keyboard and Kempston joystick reads, border output, a 256×192
  screen, T-state-timed beeper and three-channel AY PCM mixing on AC'97
  (single-voice PC-speaker fallback without AC'97), 50 Hz frame pacing, and
  Spectrum ULA interrupt timing. The +3 model includes the uPD765A FDC,
  including track formatting on an existing DSK geometry; a `.DSK` path boots
  `PLUS3.ROM` with the disk attached, and writable images are committed when
  ZX48 exits. `ZX48` (or `RUN ZX48`) starts it; press Enter for
  `Z80DEMO.TAP`, enter `ROM`, `ROM128`, `ROMPLUS2`, or `ROMPLUS3` to boot a
  Spectrum ROM from the optional external corpus, enter `TAPE` for direct ROM file-block loading, or an
  absolute file path. Explicit `PULSE`/`TZX` commands opt into waveform loading
  for custom EAR loaders; direct TAP files keep the fast file-block path.
  Escape or
  Ctrl+C exits. F7 pauses/resumes; F10 advances one frame while paused.
  F5/F6 save SNA/Z80 snapshots even on pause; Z80 saves compress individual
  RAM pages when beneficial. F8 cycles Cursor, ROM cursor, Sinclair,
  QAOP and Kempston-only input profiles.
  See [ZX48 runtime](docs/ZX48_RUNTIME.md) for ROM setup and current limits.
- Direct TAP loading streams blocks through VFS, allowing files larger than
  256 KiB without buffering the complete image. A 327,739-byte BASIC TAP has
  been loaded in QEMU in 48K, 128K and +2 modes; `TAPE128`/`TAPEPLUS2`/`TAPEPLUS3`
  select the banked models for manual ROM loading.
- In ZXFM, Enter on a `.TAP` automatically loads it in ZX48 using file blocks
  through the original ROM (no cassette pulses or manual LOAD); F4 on a TAP retains
  native BASIC import. Custom loaders that bypass ROM can use the explicit
  `PULSE`/`TZX` waveform modes.
  Enter on a `.SNA` or `.Z80` file launches it in ZX48; Enter on a
  standard `.SCR` file displays its bitmap and colours, while Enter on a
  16 KiB, 32 KiB or 64 KiB `.ROM` boots 48K, 128K or +3 Spectrum BASIC.
  Enter on a `.DSK` boots the +3 ROM with the floppy image attached.
  These return to
  the same directories and selections after ZX48 exits.
- Intel E1000 Ethernet driver for QEMU, a boot-time DHCP client with static
  QEMU user-mode fallback, an on-link/default route table, ARP and ICMP `ping`
  diagnostics, plus loopback-forwarded read-only UDP/TCP status queries and a TCP
  socket API for up to four concurrent clients. The status query reports the
  current DHCP or static address. The local and SSH shells expose Linux-style
  `ip` and hostname-aware `ping`. General-purpose multi-interface networking is
  still in development. The kernel also has bounded outbound TCP connections for
  SSH local forwarding. `sshd` supports SSH-2.0 with
  Curve25519/Ed25519, AES-128/192/256-CTR and AES-128/256-GCM, HMAC-SHA-256/512
  including OpenSSH Encrypt-then-MAC, password,
  keyboard-interactive and optional
  public-key authentication, basic shell/exec channels, SFTP v3 with
  file-handle I/O for large files, FSETSTAT resizing, and verified OpenSSH `scp`
  and legacy `scp -O` file and recursive directory transfers. OpenSSH local `-L`
  forwarding supports one
  `direct-tcpip` IPv4-literal target per session. The SSH shell offers per-session
  `pwd`/`cd`, filesystem-backed `ls` and streaming `cat`, and PTY echo/edit keys.
- Run `make test-sshd` for the protocol check and
  `python3 scripts/sshd-check.py` for OpenSSH integration, including
  AES-128-GCM/AES-256-GCM and 16 KiB rekey cases, a >32 KiB streamed `cat`,
  FSETSTAT resize, shell `cp`/`mv` overwrite, the `ip -c a` / hostname `ping`
  commands, and `scp -O` file, directory-target and recursive transfers.
  Run `python3 scripts/test-net-dhcp-vm.py` for the boot-time DHCP lease and
  route selection; it boots QEMU on a custom user-mode subnet and checks the
  lease and TCP status endpoint. Run `python3 scripts/test-net-config-vm.py` for
  `/ETC/NETWORK.CFG` static mode, DHCP DNS overrides, background lease renewal
  and expiry/reacquisition; it runs four boots against a temporary image copy.
- Run `make test-beeper-mixer test-zx48-audio test-ay-mixer` for the host
  beeper/AY PCM checks. `python3 scripts/test-zx48-audio-vm.py` captures and
  checks 48K beeper, 48K/128K/+2 AY, Fuller Box AY, mixed audio and the
  no-AC'97 fallback.
- Run `python3 scripts/test-zx48-input-vm.py` for deterministic Kempston and
  Cursor/QAOP profile checks with `INPUTJOY.SNA`/`INPUTKEY.SNA`. The
  [tap-audit.py](scripts/tap-audit.py) tool audits TAP block boundaries and
  explains `CHECKSUM` requests from a ZX48 journal.
- Run `make test-zx48-pulse test-zx48-pulse-rom` for pulse-engine timing and
  real 48K ROM `LD-BYTES` loading. `python3 scripts/test-zx48-pulse-vm.py`
  loads and runs `PULSEBAS.TAP`/`PULSEBAS.TZX` and the custom-EAR
  `EARLOAD.TAP`/`EARLOAD.TZX` fixtures through the ROM using explicit
  `PULSE`/`TZX` modes (four VM cases).
- Run `make test-stc-player` for the native STC parser/player event-stream
  regression and `python3 scripts/test-playstc-vm.py` for shell/ZXFM launch,
  completion/cancellation and QEMU audio capture.
- Run `python3 scripts/test-basic-beep-vm.py` for BASIC BEEP/PAUSE audio:
  two fractional-duration beeps around a PAUSE are captured from the PC speaker,
  and `make test-basic-numeric` checks the exact microsecond conversion,
  CAT/MOVE command coverage and 36 raw ROM `DEC_TO_FP` literal results.
- Run `python3 scripts/test-zx48-golden-vm.py` to load the project-owned
  `Z80DEMO.TAP`/`SNA`/`Z80` fixtures and compare their normalized 256x192
  screen with `tests/fixtures/zx48-golden/Z80DEMO.PPM`.
- Run `python3 scripts/test-zx48-rom-vm.py` to boot `48.ROM`, `ROM16`,
  `128.ROM`, `PLUS2.ROM` and `PLUS3.ROM` and compare their normalized boot screens with
  `external/golden/ROM48.PPM`, `ROM128.PPM`, `ROMPLUS2.PPM` and
  `ROMPLUS3.PPM` (`ROM16` reuses the 48K golden; 5 cases). `make test-zx48-plus3` checks the paging and FDC-port decode
  helpers, `make test-zx48-timing` checks the 48K/128K/+3 contention windows
  and INT pulses, `python3 scripts/test-zx48-plus3-vm.py` runs the
  project-owned +3 paging diagnostic ROM, and
  `python3 scripts/test-zx48-plus3-snapshot-vm.py` saves and reloads a +3
  `.Z80` snapshot through F6 and the path loader, and
  `python3 scripts/test-zx48-16k-vm.py` checks the 16K hardware-modifier
  diagnostic. `make test-zx48-fdc` checks the uPD765A/DSK host model, and
  `python3 scripts/test-zx48-fdc-vm.py` boots +3 with the optional external
  `HELLO.DSK`, loads `HELLO.BAS`, saves `COPY.BAS` and runs `FORMAT "A:"`,
  verifying the golden screens, the formatted 0xE5 image and `/HOME` disk
  persistence.
- Run `python3 scripts/test-zx48-zxdino-vm.py` for the ZX Dino entry
  (`ZXDINO.Z80`, MIT) in the optional external corpus; it checks GAME OVER, title, the self-playing
  demo and non-silent PC-speaker audio. `python3 scripts/test-zx48-zxsnake-vm.py`
  loads the MIT `ZXSNAKE.TAP` from the external corpus, selects QAOP, checks menu/GAME OVER/menu and
  captures PC-speaker audio.
- Run `python3 scripts/test-zxfm-editor-vm.py` for the ZXFM F4 text editor:
  open `EDIT.TXT` in `/HOME`, append text and a second line, save with F2,
  exit with Esc and compare the written bytes.
  Run `python3 scripts/test-zxfm-large-editor-vm.py` to edit a 320 KiB file
  through the F4 buffer and verify the saved bytes.
  Run `python3 scripts/test-zxfm-delete-vm.py` for recursive F8 directory
  deletion, including nested files and preservation of an unrelated file.
  Run `python3 scripts/test-zxfm-size-vm.py` for the F9 aggregate directory
  size modal. Run `python3 scripts/test-zxfm-overwrite-vm.py` for the F5/F6
  overwrite prompt: confirmed overwrite, declined overwrite and move overwrite.
  Run `python3 scripts/test-zxfm-menu-vm.py` for the F10 action menu and its
  INFO entry. Run `python3 scripts/test-zxfm-view-vm.py` for the F3 streaming
  viewer on a file larger than 256 KiB. Run
  `python3 scripts/test-zxfm-saveas-vm.py` for the F4 editor F8 Save As flow.
  Run `python3 scripts/test-zxfm-undo-vm.py` for Ctrl+Z/Ctrl+Y undo and redo.
  Run `python3 scripts/test-zxfm-selection-vm.py` for Shift+arrow selection and
  cut/copy/paste. Run `python3 scripts/test-zxfm-marks-vm.py` for mark and
  session persistence in `/HOME/ZXFM.STA`. Run
  `python3 scripts/test-zxfm-syntax-vm.py` for BASIC syntax
  highlighting in `.BAS` files. Run
  `python3 scripts/test-zxfm-elf-vm.py` for Enter launching an `.ELF`
  application from the file list.
- Run `python3 scripts/test-shell-overwrite-vm.py` for local shell `cp`/`mv`
  replacement of existing destination files; `scripts/sshd-check.py` checks the
  same commands through OpenSSH.
- Run `python3 scripts/test-console-vm.py` for text virtual console switching,
  screen preservation, per-console current directories, history isolation and
  scrollback restoration, including scrollback and shell-screen restoration
  after ZXFM exits.
- Run `python3 scripts/test-ushell-vm.py` to launch the user-space shell
  prototype and verify its line input, directory changes, file operations,
  external application launch and return from a full-screen child.
- Run `python3 scripts/test-ushell-chain-vm.py` to change directory inside
  USHELL, launch ZXFM, open a BASIC file, follow the BASIC chain and return to
  ZXFM before exiting.
- Run `python3 scripts/test-console-shell-vm.py` to run independent USHELL
  sessions on two consoles, switch between them and a full-screen child, and
  verify their current directories and saved screens survive switching.
- Run `python3 scripts/test-console-app-vm.py` to switch away from and back to
  a native `ZXFM` process launched directly from the kernel shell, verifying
  that it stays paused while inactive and resumes its input.
- Run `python3 scripts/test-acpi-vm.py` for ACPI reboot (second boot), HPET
  timer 0 at 100 Hz, and poweroff (QEMU exits).
- Run `python3 scripts/test-security-vm.py` for SMEP/SMAP CR4 state and a
  user-mode HELLO write syscall under SMAP.
- Run `python3 scripts/test-args-vm.py` for shell argv parsing, the
  per-process argv/env vectors, and default environment values.
- Run `python3 scripts/test-process-slots-vm.py` to spawn seven children from
  one parent and verify the eight-slot process table.
- Run `python3 scripts/test-wait-vm.py` for `wait/join`, exit status,
  direct-child `kill` and result queuing.
- Run `python3 scripts/test-priority-vm.py` for default/self/child priority
  values, inheritance and invalid arguments.
- Run `python3 scripts/test-pty-vm.py` for local process-owned PTYs: child
  output, input, wait/exit status and close.
- Run `python3 scripts/test-heap-vm.py` for page-granular user heap allocation,
  isolation, free/reuse and invalid operations.
- Run `python3 scripts/test-ipc-vm.py` for inherited message channels,
  blocking wait, wait-any, timeout, select, parent/child send/receive and
  channel close.
- Run `python3 scripts/test-pipe-vm.py` for inherited stream pipes, buffered
  read/write, EOF, read-end inheritance and blocking readiness.
- Run `python3 scripts/test-shm-vm.py` for shared-memory creation, mapping,
  zero initialization, inherited handles, cross-process visibility and
  unmap/remap.
- Run `python3 scripts/test-cap-vm.py` for per-process FS/NET/PROC/AUDIT capability
  masks, restricted-child inheritance and irreversible capability drops.
- Run `python3 scripts/test-audit-vm.py` for the kernel audit ring, capability
  drop/restriction/transfer events and AUDIT capability gating.
- Run `python3 scripts/test-rights-vm.py` for per-handle channel/pipe/shared
  memory rights, subset-only restriction and read-only shared mappings.
- Run `python3 scripts/test-handle-transfer-vm.py` for channel/pipe/shared
  handle transfer, rights attenuation, sender-close lifetime and cycle rejection.
- Run `python3 scripts/test-aslr-vm.py` for stack/heap/image-base randomization,
  stack-window, heap-window and image-window validation and the guard-page fault.
- Run `python3 scripts/test-kaslr-vm.py` for eight boots across the randomized
  prelinked kernel layouts.
- Run `python3 scripts/test-ssp-vm.py` for a user stack-buffer overflow caught
  by the stack canary and reported as child exit status 1.
- Run `make test-playwav` for the PLAYWAV WAV formats (PCM 8/16/24/32-bit,
  float and extensible). Run `make test-zx48-interrupts test-zx48-tap-stream
  test-basic-numeric test-zx48-plus3 test-zx48-timing test-zx48-floating-bus
  test-zx48-fdc test-z80-block-repeat-wait`
  for the current ZX48/BASIC host regressions.
  Run `make test-zx48-dec-to-fp-rom` to recapture the 36-case `DEC_TO_FP`
  literal oracle from 48.ROM and compare it with the checked-in fixture.
  Run
  `make test-z80-reference` for
  all six Z80 reference suites, including strict flags and MEMPTR. The MIT
  `z80test` fixtures are under `tests/fixtures/z80test/`.
- Process-owned message channels: up to eight handles per process, inherited
  by children, eight 256-byte messages per channel, and `zx_channel_wait` with
  finite tick timeout or `ZX_CHANNEL_WAIT_FOREVER`; `zx_channel_wait_any`
  blocks on a handle mask and returns its ready mask, while
  `zx_channel_select` reports the ready subset without blocking.
- Process-owned stream pipes: up to eight pipe handles per process and eight
  live pipe objects, 4096-byte buffers, inherited read/write endpoints,
  nonblocking read/write, blocking `zx_pipe_wait` readiness and EOF when all
  write ends close.
- Process-owned shared memory: up to eight handles per process, up to eight
  live objects, up to 64 pages per object, inherited handles, a 256 KiB shared
  mapping window per process and zero-initialized shared pages.
- Per-process capability masks: `ZX_CAP_FS`, `ZX_CAP_NET`, `ZX_CAP_PROC` and
  `ZX_CAP_AUDIT` gate filesystem, network, process-control and audit-read
  syscalls; a parent can select
  the capability mask inherited by future children without losing its own
  rights, and a process can irreversibly drop its own capabilities.
  Kernel-managed app-chain requests require all capabilities.
- Per-handle rights: channel, pipe and shared-memory handles carry rights masks
  inherited by children; `zx_handle_restrict` can only remove rights. Channel
  send/receive/wait, pipe read/write/wait and shared-map rights are enforced,
  and a shared handle without write rights maps read-only.
- Capability handle transfer: a channel message can carry one channel, pipe or
  shared-memory handle with preserved or narrowed rights. Receiving installs a
  new local handle, queued references survive sender close, and channel-queue
  cycles are rejected.
- Native process calls: `zx_spawn`, `zx_spawn_args`, `zx_yield`, `zx_sleep`,
  `zx_wait`, `zx_kill`, `zx_set_priority`, `zx_get_priority`,
  `zx_exit_status`, `zx_alloc`, `zx_free`, `zx_get_argv`,
  `zx_get_argv_string`, `zx_get_env`,
  `zx_channel_create`, `zx_channel_send`, `zx_channel_receive`, and
  `zx_channel_close`, plus `zx_channel_wait`, `zx_channel_wait_any` and
  `zx_channel_select`, plus `zx_pipe_create`, `zx_pipe_read`, `zx_pipe_write`
  and `zx_pipe_close`, plus `zx_pipe_wait`, plus `zx_shm_create`,
  `zx_shm_map`, `zx_shm_unmap` and `zx_shm_close`; each process has an
  independent address space, stack, argv vector, environment vector, anonymous
  heap region and inherited IPC channel/pipe/shared-memory handles, plus
  `zx_capabilities`, `zx_drop_capability`, `zx_set_child_capabilities` and
  `zx_handle_restrict`, `zx_channel_send_handle`/`zx_channel_receive_handle`
  and `zx_audit_read`.
  A 64-entry kernel audit ring records process spawn/exit, capability
  changes, handle restrictions and handle transfer; `zx_audit_read` drains it.

See [filesystem layout](docs/FILESYSTEM.md), [architecture direction](docs/ARCHITECTURE.md), [local terminal plan](docs/TERMINAL.md), [BASIC compatibility](docs/BASIC_COMPATIBILITY.md), [ZX48 runtime](docs/ZX48_RUNTIME.md), [SDK](docs/SDK.md), [CPU feature fallbacks](docs/CPU_FEATURES.md), [ZXFM guide](docs/ZXFM.md), and the [complete verification protocol (Russian)](docs/FULL_VERIFICATION_RU.md) for details and current limitations.

## Optional external Spectrum corpus / Опциональный внешний корпус Spectrum

The core repository contains project-owned and generated fixtures only.
Third-party Spectrum ROMs, games, audio samples, +3 disk images and golden
frames are kept in an ignored external corpus, by default `external/`; see
[`external/README.md`](external/README.md) for the expected layout, sources and
terms. `scripts/run-qemu.sh` overlays `external/vdisk/` into `/MNT/VDISK` when
the default `vdisk/` directory is used. Tests that require missing external
files print `SKIP:` and exit successfully.

Ядро репозитория содержит только проектные и сгенерированные фикстуры.
Сторонние Spectrum ROM-образы, игры, аудио, образы дисков +3 и эталонные кадры
вынесены в игнорируемый внешний корпус, по умолчанию `external/`; состав,
источники и условия описаны в [`external/README.md`](external/README.md).
При использовании стандартного `vdisk/` скрипт `scripts/run-qemu.sh`
подмешивает `external/vdisk/` в `/MNT/VDISK`. Если нужного внешнего файла нет,
тесты печатают `SKIP:` и завершаются успешно.

## Build and run / Сборка и запуск

Requirements: `make`, Clang/LLVM (`clang`, `lld`, `lld-link`, `llvm-objcopy`),
QEMU x86-64, OVMF, `dosfstools`, `mtools`, `sfdisk`, and Python 3.

On Arch Linux, the packages are typically `base-devel clang lld llvm
qemu-desktop edk2-ovmf dosfstools mtools util-linux python`. On Debian or
Ubuntu, use the corresponding `build-essential clang lld llvm
qemu-system-x86 ovmf dosfstools mtools fdisk python3` packages.

```sh
make image
./scripts/run-qemu.sh
```

To build or boot a separate image without replacing the default disk, set
`ZXFUSION_IMAGE=build/ZXFusion-debug.img` for either command.

The build creates `build/ZXFusion.img`; the launcher uses KVM when available
and otherwise falls back to QEMU's software emulation. The generated disk image
is disposable build output; keep personal files outside it. The launcher
attaches the host `vdisk/` directory as a fresh FAT16 `/MNT/VDISK` snapshot on each
start. Add BASIC examples or other files to `vdisk/` and restart QEMU to refresh
that snapshot.

The launcher routes PC-speaker audio through PulseAudio by default. Override
the backend with `ZXFUSION_AUDIO_DRIVER=pipewire`, `alsa`, or `sdl`; use `none`
for silent/headless runs. `HEADLESS=1` starts QEMU without a display. For GDB
startup debugging, set `DEBUG=1`. The launcher creates a local QMP control
socket at `build/qmp.sock` by default; set `ZXFUSION_QMP_SOCKET` to choose a
different path. `ZXFUSION_NET_EXTRA` appends extra QEMU user-mode network
options to the `-nic` argument for tests. A local controller can inspect or stop
the VM; restarting is done by launching the same script again. The kernel
temporarily starts
`/USR/BIN/SSHD.ELF` during
boot so the service is available for remote debugging; it returns to the shell
if the service exits.

Run `python3 scripts/test-playwav-vm.py` after `make image` to check synthetic
8/24/32-bit PCM files at 22.05/44.1/48 kHz, repeated playback and
captured samples.
The test needs free VM ports and uses the development `zx` account. Generated
fixtures, captures and results are stored in `build/pcm-vm-test/`.
`ZXFUSION_VDISK_DIR` selects an alternative host directory for the read-only
VDISK snapshot, allowing tests without replacing the optional external audio
sample.
Run `python3 scripts/test-playwav-ogg-vm.py` to check Ogg Vorbis playback,
the host reference decoder and ZXFM's OGG launch path; it uses the synthetic
`vdisk/OGGTEST.OGG`, `vdisk/OGG48.OGG`, `vdisk/OGG8K.OGG`,
`vdisk/OGG6CH.OGG` and `vdisk/OGGCHAIN.OGG` fixtures and stores its results in
`build/playwav-ogg-vm-test/`.

For host-side audio diagnostics, set `ZXFUSION_AUDIO_DRIVER=wav`. QEMU then
writes its mixed output to `build/qemu-audio.wav`; set `ZXFUSION_AUDIO_WAV` to
choose another path. The file is useful for comparing the guest stream with
the source fixture. The capture path is part of the audio regression: it checks
the PCM format, channel identity, useful-signal duration, and absence of BDL
descriptor bytes in the output stream.

On hosts where PulseAudio rejects QEMU's optional volume/mute control calls,
QEMU may print `set_sink_input_volume()` or `set_source_output_mute()` warnings.
They concern host mixer control only; PCM playback remains usable. Use
`ZXFUSION_AUDIO_DRIVER=wav` when a warning-free deterministic capture is
needed.

## Try it / Быстрый старт

At the `ZX>` prompt:

```text
cd /MNT/VDISK
ls
cat README.TXT
df
df /MNT/VDISK
basic
```

File operations are available from the shell:

```text
mkdir TEST
cp /MNT/VDISK/README.TXT /HOME/README.TXT
mv OLD.TXT NEW.TXT
rm OLD.TXT
```

`rm` deletes files or empty directories only. The VDisk snapshot is read-only;
copying from it to the boot disk is supported, while moving or deleting files
there is not. Copy and move destinations must be new filenames, not existing
directories. Copies use 4 KiB chunks and support files larger than 32 KiB.

The project-owned synthetic STC module is a quick player check:

```text
PLAYWAV /MNT/VDISK/STCDEMO.STC
```

In BASIC, load and run a sample:

```text
LOAD "BEEPS.BAS"
RUN
```

The focused language checks are grouped by topic: `FLOWTEST.BAS` covers
branches, loops, and subroutines; `ARRTEST.BAS` covers numeric arrays and
map-string building; `STRTEST.BAS` covers strings and string arrays;
`MATH.BAS` covers arithmetic, `DEF FN`, and `RND`; `GFXTEST.BAS` covers
`TAB`, text attributes, and user-defined glyphs; `KEYTEST.BAS` checks
`INKEY$`, key codes, Shift, and Caps Lock. `MATH.BAS` covers arithmetic,
negative integer powers, `PI`, trigonometric/inverse-trigonometric functions,
`EXP`, `LN`, `DEF FN`, and `RND`. `BEEPS.BAS` covers sound and `PAUSE`.
`STOPCONT.BAS` and `BRKTEST.BAS` remain separate because they need
interactive stop/continue and break actions. `DEMO.BAS`, `GESS.BAS`,
`GRAPHICS.BAS`, and the golf course utilities remain standalone examples.

Run `zxfm` from the shell to open the file manager. Use Tab to switch panels,
the arrow keys to navigate, Enter to open, F3 to view (streaming text preview for
  large files), F4 to edit an ASCII
text or `.BAS` file up to 2 MiB in the built-in editor, F5 to copy, F6 to move, F7 to
create a directory, F8 to delete files or directories recursively after
confirmation, and F10 to open the action menu. F5/F6 ask before overwriting an
existing destination file. F4 on a `.TAP` still imports the
native BASIC program. The editor supports arrows, Home/End, PageUp/PageDown,
Insert, search, go-to-line, Save As with F8, Ctrl+Z/Ctrl+Y undo/redo, selection
with Shift+arrows, cut/copy/paste, BASIC syntax highlighting for `.BAS` files,
and save/exit confirmation; binary and non-ASCII files are rejected, and VDISK
files open read-only.
After a BASIC program opened from ZXFM exits with `EXIT`, ZXFM resumes with its
panel paths and selection restored. The guest's `/MNT/VDISK` remains read-only.
F9 shows the selected item's type and size; for a directory it reports the
aggregate size of all files below it.

Run `RUN /USR/BIN/PROCS.ELF` to see process creation and timer scheduling:
the demo starts `HELLO.ELF` as a child, then sleeps and resumes several times.
`RUN /USR/BIN/ARGS.ELF alpha beta` demonstrates argv and environment delivery;
the app writes its vectors to `/HOME/ARGS.TXT`.
`RUN /USR/BIN/SLOTS.ELF` spawns seven `HELLO.ELF` children and writes the
successful count to `/HOME/SLOTS.TXT`.
`RUN /USR/BIN/WAITTEST.ELF` waits for children with exit statuses 7 and 9,
kills a sleeping child and writes its checks to `/HOME/WAIT.TXT`.
`RUN /USR/BIN/PRIOTEST.ELF` exercises priority inheritance, direct-child
priority changes and writes its checks to `/HOME/PRIO.TXT`.
`RUN /USR/BIN/PTYTEST.ELF` creates a local PTY, runs itself on it, exchanges
text and writes its checks to `/HOME/PTY.TXT`.
`RUN /USR/BIN/HEAPTEST.ELF` exercises the user heap and writes its checks to
`/HOME/HEAP.TXT`.
`RUN /USR/BIN/IPCTEST.ELF` creates an inherited message channel, blocks in
`zx_channel_wait` and `zx_channel_wait_any`, exchanges `ping`/`pong`, checks
timeout and select and writes its checks to `/HOME/IPC.TXT`.
`RUN /USR/BIN/ASLRTEST.ELF` samples child stack, heap and image addresses,
checks the guard page and writes its checks to `/HOME/STACK.TXT`.
`RUN /USR/BIN/SSPTEST.ELF` overflows a child stack buffer and writes the
canary result to `/HOME/SSP.TXT`.

Run `ip -c a` (or `net`) to show the emulated adapter's MAC and current
DHCP/static IPv4 configuration, `ip route` to show the routes, or
`ping 10.0.2.2` / `ping ya.ru` to check the QEMU user-mode network with an IPv4
literal or DNS hostname. Network settings live in `/ETC/NETWORK.CFG`; the
repository source is `etc/NETWORK.CFG`. While the VM is running, `python3
scripts/net-status.py` reads its text status over TCP (`--udp` selects UDP). See
[Networking](docs/NETWORKING.md) for the current network scope and SSH limits.
Run `sshd` from any current directory to start the SSH server at
`/USR/BIN/SSHD.ELF` on guest port 2322. It supports Curve25519 key exchange,
Ed25519 host signatures, AES-128/192/256-CTR with HMAC-SHA-256/512 transport
(including OpenSSH Encrypt-then-MAC), password and keyboard-interactive
authentication (plus up to 16 configured Ed25519 public keys),
and basic shell/exec channels. To configure a key, set
`ZXFUSION_SSH_PUBLIC_KEYS` to newline-separated OpenSSH `.pub` lines during
`make image` (`ZXFUSION_SSH_PUBLIC_KEY` remains available for one key).
The development account is
`zx` with password `zx`; set `ZXFUSION_SSH_PASSWORD` when rebuilding to change
it. Run `python3 scripts/sshd-check.py` to exercise OpenSSH and the legacy
text diagnostics through the host-forwarded port. See
[Networking](docs/NETWORKING.md) for algorithm and shell details.

See [CHANGELOG.md](CHANGELOG.md) for the major development milestones.

For host-side ZX48 timing, floating-bus and snapshot checks, run
`make test-zx48-interrupts test-zx48-floating-bus`.
This verifies the 48K and 128K/+2 INT windows, `EI`/`DI`, `HALT`, IM0/IM1/IM2,
NMI priority, version-3 `.Z80` frame-phase restoration, and AY
register/selection roundtrip for 48K AY, Fuller Box, 128K and +2. It does not
replace the interactive VM checks in [FULL_VERIFICATION_RU.md](docs/FULL_VERIFICATION_RU.md).

## Repository layout

- `src/boot/` — UEFI loader
- `src/kernel/` — kernel, memory, interrupts, storage, and device code
- `src/user/` — native applications, BASIC, and SDK
- `src/abi/` — syscall and key-code definitions
- `etc/` — default guest system configuration (for example `NETWORK.CFG`)
- guest root filesystem — `/BOOT`, `/USR/BIN`, `/ETC`, `/HOME`, `/MNT`, `/TMP`, and `/VAR`
- `vdisk/` — project-owned BASIC samples and generated fixtures for the guest `/MNT/VDISK`
- `external/` — optional ignored third-party Spectrum corpus (see its README)
- `docs/` — compatibility, API, and application documentation
- `tests/fixtures/` — project-owned test fixtures
- `scripts/` — image creation and QEMU launch scripts
- `AUTHORS` — project author and maintainer

The original `3DGOLF.BAS` listing is not distributed in the core repository
because its redistribution license is not specified; a local copy belongs in
the external corpus. The interpreter compatibility work can be reviewed and
built without that listing.

## Project status / Статус проекта

ZX Fusion supports up to eight scheduled user processes and a QEMU E1000 network
path with DHCP-configured IPv4, an on-link/default route table and an early TCP
API for up to four clients. General-purpose multi-interface TCP/IP is still in
development. SSH supports encrypted password sessions, with
a remote shell limited to its built-in command set.
The 48K/128K/+2 snapshot runtime does not yet provide complete Spectrum
hardware compatibility; additional peripherals and remaining ULA timing work
remain in development. The +2A/+3 memory map, four ROM banks, paging ports,
uPD765A controller and DSK support are implemented, and the optional external
`PLUS3.ROM` boots. The +3 gate-array floating bus is modeled as a retained bus
latch.
+2A/+3 `.Z80` snapshots restore all eight RAM banks plus ports `0x7FFD` and
`0x1FFD`; SNA has no field for `0x1FFD`, so +2A/+3 snapshots are `.Z80` only.
The gate-array contention model uses banks 4-7, the 1/0/7/6/5/4/3/2 pattern, a
129-T-state window, and MREQ-only gating. Original
+2 snapshots use hardware mode 12 and the `PLUS2.ROM` image from the optional
external corpus. `.SNA`
cannot identify whether a 128K image came from a +2, so 128K SNA files use
`128.ROM`.
The modern-OS track is equally active: SMP/threads, user permissions,
ACPI suspend/resume, APIC timer, security hardening and a richer
storage/network stack are on the roadmap.
Storage is FAT16; `/MNT/VDISK` is currently read-only and recreated from the host
folder for each QEMU launch.

ZX Fusion запускает до восьми пользовательских процессов по планировщику и
имеет базовый сетевой путь E1000 для QEMU с DHCP/статической адресацией и
таблицей маршрутов, а также ранний TCP API до четырёх клиентов;
TCP/IP общего назначения и расширение SSH shell остаются дальнейшей работой.
Среда запускает снимки 16K/48K/128K/+2 и отдельные CODE TAP, но полная совместимость
оборудования, включая часть периферии и некоторые детали ULA, остаётся
дальнейшей работой. Карта памяти +2A/+3, четыре ROM-банка и порты пейджинга
реализованы, `PLUS3.ROM` загружается, `ROM16` запускает 48K ROM в 16K-режиме; контроллер диска +3 uPD765A и DSK реализованы.
Floating bus +3 смоделирован как retained-bus latch. Снимки +2A/+3 существуют в `.Z80` и восстанавливают
восемь банков RAM и порты `0x7FFD`/`0x1FFD`; в `.SNA` нет поля `0x1FFD`.
Contention +3 смоделирован через банки 4–7, шаблон 1/0/7/6/5/4/3/2, окно 129 T
и задержку только MREQ. Для `.Z80` +2 используется `PLUS2.ROM`; формат `.SNA`
не сохраняет различие между 128K и +2.
Направление современной ОС развивается равноправно: SMP/потоки, права
пользователей, ACPI suspend/resume, таймер APIC, усиление безопасности и
более развитый стек хранения/сети — в планах.
Файловая система — FAT16; `/MNT/VDISK` доступен только для чтения и заново
формируется из каталога хоста при каждом запуске QEMU.

## Author / Автор

**Isayeu Andrei** ([@isayeu](https://github.com/isayeu)) — author and
maintainer of ZX Fusion / автор и основной разработчик ZX Fusion. See
[AUTHORS](AUTHORS).

## License

Original ZX Fusion code, documentation, and examples in this repository are
licensed under the MIT License. See [LICENSE](LICENSE) and [AUTHORS](AUTHORS).
The vendored Z80 CPU
core is also MIT licensed; its copyright notice and license are preserved in
[`src/user/z80/LICENSE`](src/user/z80/LICENSE). The STC parser/player is a
port of ReVerieTracker's MIT-licensed `stcformat` and `stcengine` packages;
attribution and the MIT notice are preserved in
[`src/user/stc_LICENSE.txt`](src/user/stc_LICENSE.txt). The +3 floppy
controller is based on the zlib-licensed `upd765.h` from
[floooh/chips](https://github.com/floooh/chips) at commit
`7ef8776f637a6424ac615da64de6b968b06de791`, vendored in
[`src/user/upd765.h`](src/user/upd765.h) with its notice retained. The
+3DOS test disk is `hello.dsk` from
[ha1tch/plus3](https://github.com/ha1tch/plus3) at commit
`b7eeb82ecd492e9a7ceb9a21a0a239862a8d5c13`, expected as
`external/plus3/HELLO.DSK` under
Apache-2.0; its license is in
[`tests/fixtures/plus3/LICENSE`](tests/fixtures/plus3/LICENSE) and its
provenance is in [`docs/PLUS3_DISK_LICENSE.md`](docs/PLUS3_DISK_LICENSE.md).
The MIT-licensed ZX Dino and ZX Snake corpus fixtures are documented in
[`docs/ZXDINO_LICENSE.md`](docs/ZXDINO_LICENSE.md) and
[`docs/ZXSNAKE_LICENSE.md`](docs/ZXSNAKE_LICENSE.md); both are part of the
optional external corpus. The original Spectrum ROM images have
[separate redistribution terms](docs/ROM_LICENSE.md) and are not MIT-licensed.
The vendored fixed-point Ogg Vorbis decoder is Tremor
and its framing/bitreader is libogg; both are BSD-licensed. Their notices are
preserved in [`src/user/ogg/COPYING`](src/user/ogg/COPYING) and
[`src/user/ogg/COPYING.libogg`](src/user/ogg/COPYING.libogg). Other third-party
materials are excluded from the core repository unless their redistribution
terms are documented. The
local [`external/vdisk/RTYPE.TAP`](external/vdisk/RTYPE.TAP) game fixture and
[`external/vdisk/ACDC_Variations.stc`](external/vdisk/ACDC_Variations.stc)
Sound Tracker module have no documented redistribution terms in this repository
and are not part of the license-cleared corpus. See
[`external/README.md`](external/README.md) for the full external asset list.

### Persistent user disk

`make image` and `scripts/run-qemu.sh` create `build/ZXFusion.home.img` once,
migrating the complete existing `/HOME`. Later system rebuilds retain this disk.
The migration keeps a `.pre-home-migration` system-image backup. Stop the VM
before rebuilding and back up both system and HOME images. Set
`ZXFUSION_HOME_IMAGE` consistently for build and launch to choose another disk.
See [storage details](docs/FILESYSTEM.md) and run `make test-vfs-storage` for the
isolated migration and streaming-I/O checks.
