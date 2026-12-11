# ZX Fusion

**An experimental x86-64 operating system inspired by the ZX Spectrum.** ZX
Fusion boots through UEFI into its own kernel and shell. It includes a native
BASIC interpreter, FAT16 storage, a two-panel file manager, a 256×192 graphics
mode, and PC-speaker sound. This is an active hobby project: it is not yet a
ZX Spectrum emulator and does not run Z80 binaries.

**ZX Fusion — экспериментальная операционная система для x86-64,
вдохновлённая ZX Spectrum.** Она загружается через UEFI в собственное ядро и
оболочку. В проект входят интерпретатор BASIC, FAT16, двухпанельный файловый
менеджер, графический режим 256×192 и звук через PC speaker. Разработка
продолжается: эмулятора ZX Spectrum и запуска Z80-программ пока нет.

## Current features / Возможности

- UEFI boot, x86-64 kernel, interrupt handling, physical and virtual memory,
  and isolated user applications running at ring 3.
- Shell commands: `help`, `ls`, `cd`, `pwd`, `basic`, `zxfm`, `run`, `clear`,
  `mem`, and `uptime`.
- FAT16 boot disk and a second `/VDISK` volume. The QEMU launcher creates
  `/VDISK` from the host `vdisk/` folder on each run; it is read-only to the
  guest, and guest changes do not persist.
- ZX Fusion BASIC with program editing, loops, branches, subroutines, arrays,
  string operations, graphics commands, `LOAD`/`SAVE`, `RND`, `INKEY$`, and
  `BEEP`. `Ctrl+C` interrupts a running program; `CONTINUE` resumes it.
- `ZXFM`, a two-panel file manager with navigation, BASIC open/view/edit,
  copy, move, directory creation, marking, and delete operations.
- Native graphics API and PC-speaker tones generated through PIT channel 2.

See [BASIC compatibility](docs/BASIC_COMPATIBILITY.md), [SDK](docs/SDK.md),
and [ZXFM guide](docs/ZXFM.md) for details and current limitations.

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

The build creates `build/ZXFusion.img`; the launcher uses KVM when available
and otherwise falls back to QEMU's software emulation. The generated disk image
is disposable build output; keep personal files outside it. The launcher
attaches the host `vdisk/` directory as a fresh FAT16 `/VDISK` snapshot on each
start. Add BASIC examples or other files to `vdisk/` and restart QEMU to refresh
that snapshot.

The launcher routes PC-speaker audio through PulseAudio by default. Override
the backend with `ZXFUSION_AUDIO_DRIVER=pipewire`, `alsa`, or `sdl`; use `none`
for silent/headless runs. `HEADLESS=1` starts QEMU without a display. For GDB
startup debugging, set `DEBUG=1`.

## Try it / Быстрый старт

At the `ZX>` prompt:

```text
cd /VDISK
ls
basic
```

In BASIC, load and run a sample:

```text
LOAD "BEEPS.BAS"
RUN
```

Other useful samples include `DEMO.BAS`, `GESS.BAS`, `GRAPHICS.BAS`,
`RNDTEST.BAS`, `STOPCONT.BAS`, and `BRKTEST.BAS`. `BEEPS.BAS` plays an
ascending and descending scale through the PC speaker.

Run `zxfm` from the shell to open the file manager. Use Tab to switch panels,
the arrow keys to navigate, Enter to open, F3 to view, F4 to edit a BASIC
program, F5 to copy, F6 to move, F7 to create a directory, and F8 to delete.
The guest's `/VDISK` remains read-only.

## Repository layout

- `src/boot/` — UEFI loader
- `src/kernel/` — kernel, memory, interrupts, storage, and device code
- `src/user/` — native applications, BASIC, and SDK
- `src/abi/` — syscall and key-code definitions
- `vdisk/` — BASIC samples and files copied to the guest `/VDISK`
- `docs/` — compatibility, API, and application documentation
- `tests/fixtures/` — small filesystem-manager fixtures
- `scripts/` — image creation and QEMU launch scripts

The original `3DGOLF.BAS` listing is not distributed in this repository because
its redistribution license is not specified. The interpreter compatibility
work can be reviewed and built without that listing.

## Project status / Статус проекта

ZX Fusion is a single-application system without a scheduler or networking.
The compatibility layer for Spectrum 48K/128K and Z80 software is future work.
Storage is FAT16; `/VDISK` is currently read-only and recreated from the host
folder for each QEMU launch.

ZX Fusion пока запускает одно приложение за раз, без планировщика и сети.
Совместимость со Spectrum 48K/128K и Z80-программами — дальнейшая работа.
Файловая система — FAT16; `/VDISK` доступен только для чтения и заново
формируется из каталога хоста при каждом запуске QEMU.

## License

Original ZX Fusion code, documentation, and examples in this repository are
licensed under the MIT License. See [LICENSE](LICENSE). Third-party materials
are excluded unless their redistribution terms are documented.
