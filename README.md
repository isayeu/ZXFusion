# ZX Fusion

**An experimental x86-64 operating system whose compatibility target is the
ZX Spectrum, organized as a general-purpose system with Linux-like hierarchy
and operating principles.** ZX Fusion boots through UEFI into its own kernel
and shell. It includes a native BASIC interpreter, FAT16 storage, a two-panel
file manager, a 256×192 graphics mode, and PC-speaker sound. Full Spectrum
compatibility is a project goal, not current functionality: the Z80 runtime
can execute 48K/128K `.SNA` and `.Z80` snapshots and directly load standard
CODE `.TAP` blocks. AY (including standard 48K expansions in `.Z80` snapshots)
has a single-voice PC-speaker fallback; full AY mixing
and several peripherals are still missing.

**ZX Fusion — экспериментальная ОС для x86-64, цель совместимости которой —
ZX Spectrum, а иерархия и принципы организации системы близки к Linux.** Она
загружается через UEFI в собственное ядро и оболочку. В проект входят
интерпретатор BASIC, FAT16, двухпанельный файловый менеджер, графический режим
256×192 и звук через PC speaker. Полная совместимость со Spectrum — цель, а не
текущее состояние: среда Z80 запускает снимки 48K/128K `.SNA` и `.Z80` и
напрямую загружает стандартные блоки CODE из `.TAP`. Для AY есть одноголосное
приближение через PC speaker; полное сведение каналов и часть периферии пока
не реализованы.

## Design direction / Направление развития

ZX Fusion combines two goals: preserve the ZX Spectrum software and hardware
environment, while presenting it inside a structured operating system. The
Spectrum defines the machine personality and compatibility contract; Linux is
the reference for the system hierarchy and workflow: a root-based file tree,
mounted volumes, commands and applications, independent processes, and clear
kernel/user boundaries. This does not imply Linux ABI or POSIX compatibility.

Совмещаем две цели: сохранить среду программ и устройств ZX Spectrum и
предоставить её внутри полноценной структурированной ОС. Spectrum задаёт
совместимое окружение; Linux служит ориентиром для иерархии и принципов работы:
корневое дерево файлов, подключаемые тома, команды и приложения, отдельные
процессы и граница между ядром и пользовательскими программами. Совместимость
с Linux ABI или POSIX этим не подразумевается.

## Current features / Возможности

- UEFI boot, x86-64 kernel, interrupt handling, physical and virtual memory,
  isolated user applications running at ring 3, and a 100 Hz round-robin
  scheduler for up to four concurrent processes.
- Shell commands: `help`, `ls`, `cat`, `df`, `cd`, `pwd`, `mkdir`, `rm`, `cp`,
  `mv`, `basic`, `zxfm`, `sshd`, `run`, `clear`, `mem`, `uptime`, and `hostname`.
- VFS with FAT16 system disk, persistent `/HOME` data disk, process-owned
  streaming file handles, and a read-only `/MNT/VDISK` volume. The QEMU launcher creates
  `/MNT/VDISK` from the host `vdisk/` folder on each run; it is read-only to the
  guest, and guest changes do not persist.
- ZX Fusion BASIC with program editing, loops, branches, subroutines, arrays,
  string operations, graphics commands, `LOAD`/`SAVE`, `RND`, `INKEY$`, and
  `BEEP`. `Ctrl+C` interrupts a running program; `CONTINUE` resumes it.
- `ZXFM`, a two-panel file manager with navigation, BASIC open/view/edit,
  copy, move, directory creation, marking, and delete operations.
- Native graphics API and PC-speaker tones generated through PIT channel 2.
- `ZX48.ELF`, a separate user process that runs 48K/128K/+2 `.SNA` and `.Z80`
  snapshots and standalone CODE blocks from `.TAP` files. It has private
  memory, keyboard and Kempston joystick reads, border output, a 256×192
  screen, approximate 48K beeper and single-voice AY tones, 50 Hz frame pacing,
  and Spectrum ULA interrupt timing. `RUN ZX48` starts it; press Enter for
  `Z80DEMO.TAP`, enter `ROM`, `ROM128`, or `ROMPLUS2` to boot the bundled
  Spectrum BASIC ROM, enter `TAPE` for direct ROM file-block loading, or an
  absolute file path. Cassette waveform loading (`PULSE`/`TZX`) is obsolete and
  disabled. Escape or
  Ctrl+C exits. F7 pauses/resumes; F10 advances one frame while paused.
  F5/F6 save SNA/Z80 snapshots even on pause; Z80 saves compress individual
  RAM pages when beneficial. F8 cycles Cursor, ROM cursor, Sinclair,
  QAOP and Kempston-only input profiles.
  See [ZX48 runtime](docs/ZX48_RUNTIME.md) for ROM setup and current limits.
- Direct TAP loading streams blocks through VFS, allowing files larger than
  256 KiB without buffering the complete image. A 327,739-byte BASIC TAP has
  been loaded in QEMU in 48K, 128K and +2 modes; `TAPE128`/`TAPEPLUS2` select
  the banked models for manual ROM loading.
- In ZXFM, Enter on a `.TAP` automatically loads it in ZX48 using file blocks
  through the original ROM (no cassette pulses or manual LOAD); F4 retains
  native BASIC import. Custom loaders that bypass ROM still need support.
  Enter on a `.SNA` or `.Z80` file launches it in ZX48; Enter on a
  standard `.SCR` file displays its bitmap and colours, while Enter on a
  16 KiB or 32 KiB `.ROM` boots 48K or 128K Spectrum BASIC.
  These return to
  the same directories and selections after ZX48 exits.
- Intel E1000 Ethernet driver for QEMU, static QEMU user-mode IPv4, ARP, and
  ICMP `ping` diagnostics, plus loopback-forwarded read-only UDP/TCP status
  queries and a TCP socket API for up to four concurrent clients. General-purpose
  networking and DHCP are not implemented yet. The kernel also has bounded
  outbound TCP connections for SSH local forwarding. `sshd` supports SSH-2.0 with
  Curve25519/Ed25519, AES-128/192/256-CTR, HMAC-SHA-256/512 including
  OpenSSH Encrypt-then-MAC, password,
  keyboard-interactive and optional
  public-key authentication, basic shell/exec channels, SFTP v3, and verified
  OpenSSH `scp` transfers. OpenSSH local `-L` forwarding supports one
  `direct-tcpip` IPv4-literal target per session. The SSH shell offers per-session
  `pwd`/`cd`, filesystem-backed `ls`/`cat`, and PTY echo/edit keys.
- Run `make test-sshd` for the protocol check and
  `python3 scripts/sshd-check.py` for OpenSSH integration.
- Run `make test-zx48-interrupts test-zx48-tap-stream test-basic-numeric` for
  the current ZX48/BASIC host regressions. The MIT `z80test` fixtures are
  available under `tests/fixtures/z80test/`; build the diagnostic runner with
  `cc -std=c11 -O2 -Wall -Wextra -Werror -Isrc/user tests/z80test-runner.c
  src/user/z80/z80.c -o build/z80test-runner` and run it against the TAP files.
  The documented `z80doc` and `z80docflags` suites pass; undocumented flags and
  MEMPTR suites remain active compatibility work.
- Native process calls: `zx_spawn`, `zx_yield`, and `zx_sleep`; each process
  has an independent address space and stack.

See [filesystem layout](docs/FILESYSTEM.md), [architecture direction](docs/ARCHITECTURE.md), [BASIC compatibility](docs/BASIC_COMPATIBILITY.md), [ZX48 runtime](docs/ZX48_RUNTIME.md), [SDK](docs/SDK.md), [ZXFM guide](docs/ZXFM.md), and the [complete verification protocol (Russian)](docs/FULL_VERIFICATION_RU.md) for details and current limitations.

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
different path. A local controller can inspect or stop the VM; restarting is
done by launching the same script again. The kernel temporarily starts
`/USR/BIN/SSHD.ELF` during
boot so the service is available for remote debugging; it returns to the shell
if the service exits.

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
directories. Copies support empty files and files up to 32 KiB.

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
the arrow keys to navigate, Enter to open, F3 to view, F4 to edit a BASIC
program, F5 to copy, F6 to move, F7 to create a directory, and F8 to delete.
After a BASIC program opened from ZXFM exits with `EXIT`, ZXFM resumes with its
panel paths and selection restored. The guest's `/MNT/VDISK` remains read-only.
F9 shows the selected file's type and size.

Run `RUN /USR/BIN/PROCS.ELF` to see process creation and timer scheduling:
the demo starts `HELLO.ELF` as a child, then sleeps and resumes several times.

Run `net` to show the emulated adapter's MAC address, or `ping 10.0.2.2` to
check the QEMU user-mode network. While the VM is running, `python3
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

For host-side ZX48 timing and snapshot checks, run `make test-zx48-interrupts`.
This verifies the 48K and 128K/+2 INT windows, `EI`/`DI`, `HALT`, IM0/IM1/IM2,
NMI priority, and version-3 `.Z80` frame-phase restoration. It does not replace
the interactive VM checks in [FULL_VERIFICATION_RU.md](docs/FULL_VERIFICATION_RU.md).

## Repository layout

- `src/boot/` — UEFI loader
- `src/kernel/` — kernel, memory, interrupts, storage, and device code
- `src/user/` — native applications, BASIC, and SDK
- `src/abi/` — syscall and key-code definitions
- guest root filesystem — `/BOOT`, `/USR/BIN`, `/ETC`, `/HOME`, `/MNT`, `/TMP`, and `/VAR`
- `vdisk/` — BASIC samples and files copied to the guest `/MNT/VDISK`
- `docs/` — compatibility, API, and application documentation
- `tests/fixtures/` — small filesystem-manager fixtures
- `scripts/` — image creation and QEMU launch scripts

The original `3DGOLF.BAS` listing is not distributed in this repository because
its redistribution license is not specified. The interpreter compatibility
work can be reviewed and built without that listing.

## Project status / Статус проекта

ZX Fusion supports up to four scheduled user processes and a basic QEMU E1000
network path with an early TCP API for up to four clients. General-purpose
TCP/IP is still in development. SSH supports encrypted password sessions, with
a remote shell limited to its built-in command set.
The 48K/128K/+2 snapshot runtime does not yet provide complete Spectrum
hardware compatibility; full AY mixing, exact contention, and additional
peripherals remain in development. Original +2 snapshots use hardware mode 12
and the bundled `PLUS2.ROM` image. `.SNA` cannot identify whether a 128K image
came from a +2, so 128K SNA files use `128.ROM`.
Storage is FAT16; `/MNT/VDISK` is currently read-only and recreated from the host
folder for each QEMU launch.

ZX Fusion запускает до четырёх пользовательских процессов по планировщику и
имеет базовый сетевой путь E1000 для QEMU и ранний TCP API до четырёх клиентов;
TCP/IP общего назначения и расширение SSH shell остаются дальнейшей работой.
Среда запускает снимки 48K/128K/+2 и отдельные CODE TAP, но полная совместимость
оборудования, включая полноценный звук AY и точную конкуренцию памяти, остаётся
дальнейшей работой. Для `.Z80` +2 используется `PLUS2.ROM`; формат `.SNA` не
сохраняет различие между 128K и +2.
Файловая система — FAT16; `/MNT/VDISK` доступен только для чтения и заново
формируется из каталога хоста при каждом запуске QEMU.

## License

Original ZX Fusion code, documentation, and examples in this repository are
licensed under the MIT License. See [LICENSE](LICENSE). The vendored Z80 CPU
core is also MIT licensed; its copyright notice and license are preserved in
[`src/user/z80/LICENSE`](src/user/z80/LICENSE). The bundled original Spectrum
ROM images have [separate redistribution terms](docs/ROM_LICENSE.md) and are
not MIT-licensed. Other third-party materials are excluded unless their
redistribution terms are documented.

### Persistent user disk

`make image` and `scripts/run-qemu.sh` create `build/ZXFusion.home.img` once,
migrating the complete existing `/HOME`. Later system rebuilds retain this disk.
The migration keeps a `.pre-home-migration` system-image backup. Stop the VM
before rebuilding and back up both system and HOME images. Set
`ZXFUSION_HOME_IMAGE` consistently for build and launch to choose another disk.
See [storage details](docs/FILESYSTEM.md) and run `make test-vfs-storage` for the
isolated migration and streaming-I/O checks.
