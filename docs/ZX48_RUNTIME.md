# ZX48 runtime

`/USR/BIN/ZX48.ELF` is a ZX Spectrum 16K/48K/128K/+3 compatibility process. It owns a
private Z80 address space with optional 128K banked RAM. The native kernel remains x86-64 and provides
the display, keyboard, scheduler, and file access through syscalls. Running a
snapshot or tape program therefore cannot read or write kernel memory or
another application.

## Run

Normal TAP loading uses file blocks without cassette signals or cassette-speed
delays. Explicit `PULSE` (TAP) and `TZX` commands opt into waveform playback
for custom EAR loaders: the 48K ROM is booted and the user runs the normal ROM
loader, or F9 restarts the waveform. These explicit modes drive port `0xFE`
bit 6 (EAR); direct TAP and the `TAPE` command keep the fast file-block path.

`TAPE128`, `TAPEPLUS2` and `TAPEPLUS3` mount a TAP file with the corresponding
ROM and banked RAM. Invoke LOAD from the ROM to request direct file blocks. The ROM
loader trap operates only in ROM bank 1 on 128K/+2 and in the 48 BASIC page
(ROM bank 3) on +3; it checks the entry bytes before consuming a block. F9 rewinds an attached TAP without resetting
the guest or its RAM, including while paused. Direct paths still default to
48K. A 327,739-byte BASIC TAP has been loaded and executed in QEMU using
direct 48K launch, TAPE128 and TAPEPLUS2. This checks standard ROM loading;
custom loaders and arbitrary games still require their own compatibility checks.

For a snapshot, screen, ROM, or +3 disk image, open ZXFM, select a `.SNA`,
`.Z80`, `.SCR`, `.ROM`, or `.DSK` file, and press Enter.
ZXFM passes its full path to ZX48 and resumes with the same panels when ZX48
exits. This avoids entering a path at the runtime prompt. Snapshots over the
256 KiB read-file limit are refused before launch. The manual path prompt is
still available when ZX48 is started directly from the shell.

1. Build with `make image` and boot the VM with `scripts/run-qemu.sh`.
2. At the `ZX>` prompt, enter `RUN ZX48`.
3. Press Enter to run the bundled, ROM-independent `Z80DEMO.TAP`; enter `ROM`
   to boot a 48K ROM from `/HOME/48.ROM` or `/MNT/VDISK/48.ROM`, or `ROM16`
   for the same 48K ROM with only 16K of RAM, or `ROM128`
   to boot a 32 KiB 128K ROM from `/HOME/128.ROM` or `/MNT/VDISK/128.ROM`, or
   `ROMPLUS2` for the original +2 ROM from `/HOME/PLUS2.ROM` or
   `/MNT/VDISK/PLUS2.ROM`, or `ROMPLUS3` for the four-bank +3 ROM from
   `/HOME/PLUS3.ROM` or `/MNT/VDISK/PLUS3.ROM`; enter `TAPE`, `TAPE128`,
   `TAPEPLUS2` or `TAPEPLUS3` to boot that ROM with a standard TAP image
   mounted for fast loading. Alternatively, enter an absolute path to a
   16 KiB 48K/16K, 32 KiB 128K or 64 KiB +3 `.ROM`, a 48K/128K `.SNA`, a
   16K/48K/128K/+2/+2A/+3 `.Z80` snapshot, a 6912-byte `.SCR` screen, a `.TAP`
   with standard CODE blocks, or a `.DSK` +3 floppy image.
   `TAPE` prompts for the TAP path. Before the guest starts or resumes, ZX48
   waits briefly for all host keys to be released so the Enter used to submit a
   path is not delivered to the Spectrum keyboard.
4. Press F9 to rewind an attached TAP to its first block.
   Press F5 while the Z80 is running to save a `.SNA` snapshot to the first
   available `/HOME/SNAP0000.SNA` through `/HOME/SNAP9999.SNA` name. ZX48
   briefly shows the saved path or an error at the bottom of the display.
   Press F6 to save a version-3 `.Z80` snapshot with per-page compression under the
   corresponding numbered `.Z80` name. Existing files are never selected for
   either key.
   Press Escape or Ctrl+C to return to the shell, or to ZXFM when launched
   from its file list.

Press F4 to switch between the screen-optimised view (4x active bitmap, 16 px
top/bottom border) and the full-frame border view (3x active bitmap, 112 px
top/bottom border). The full-frame view gives every top/bottom scanline its
own rows and is used to inspect sub-scanline border effects.

ZX48 checks the held Escape key independently of guest `IN` port reads, so
programs that poll the keyboard continuously cannot consume the exit key.

### Pause and frame stepping

F7 toggles pause at the next emulated frame boundary. While paused, Z80
instructions and emulated cycle counters stop advancing, and the PC-speaker
output is muted. The host process sleeps between keyboard polls rather than
busy-waiting. F10 advances one frame and returns to pause; release and press
it again for another frame. Holding either key does not repeat the action.

F5/F6 snapshot saving, F8 arrow mapping, and Escape/Ctrl+C remain available
while paused. Hold the desired game keys when pressing F10 to supply them
to the next frame. Notices are host overlays and are not written into the
snapshot's Spectrum RAM. Pause state is also host-only: reopening a saved
snapshot starts execution normally. Resuming resets the wall-clock pacing
deadline so time spent paused does not cause a burst of catch-up frames.
These controls apply to CPU execution, not the static SCR viewer.

`Z80DEMO.TAP`, `Z80DEMO.SNA`, `Z80DEMO.Z80` (compressed version 1), and
`Z80V3.Z80` (version 3 with compressed and raw pages) are generated by
`scripts/make-z80-demo.py`. They run Z80 instructions that write the bitmap and
attributes and set the border, then loop in RAM.

`BLOCKIO.SNA` is generated by the same script for timing diagnostics. It is
ROM-independent, executes `LDIR`, `CPIR`, `INIR`, and `OTIR` in sequence, then
fills the attribute area with a stable completion marker. Open it through ZXFM
like `Z80DEMO.SNA`.

`RASTER.SNA` is another generated, ROM-independent diagnostic. Its frame-
synchronized IM2 handler paints the border red, runs a long NOP chain in
contended RAM (0x6000), then paints the border blue. The red/blue scanline
boundary measures accumulated ULA contention delay and is checked in a VM
against an independent timing model by `scripts/test-zx48-raster-vm.py`.
`RASTERT.SNA` extends that program with `CALL`, `RST`, `PUSH`, `POP`, `RET`,
`DJNZ`, and `JR` plus a contended stack at 0x5EFx. Its `RST 0x38` needs a 48K
ROM whose 0x0038 vector is `RET`; the VM test supplies a minimal `DIAG48.ROM`
in a temporary HOME image. Run `scripts/test-zx48-raster-vm.py` (mode
`raster`) or with the `rastert` argument to check both boundaries. The same
two programs have 128K snapshots (`RASTER128.SNA` and `RASTERT128.SNA`) with
bank 5 holding the contended code/stack and bank 2 holding the main loop and
IM2 handler; the test's `raster128` and `rastert128` modes supply the needed
minimal 128K ROM. `SUBRAS.SNA` uses a chain length that places the blue write
in the middle of the right border of scanline 173; the `subras` test mode
verifies all 24 left/right border samples. `TOPBORDER.SNA` places the blue
write at scanline 32, offset 99; the `topborder` test mode checks the
top/bottom border samples in both the normal 4x view and the F4 full-frame 3x
view.

Internal CPU bus phases are inventoried in `docs/ULA_BUS_PHASES.md`. Host
coverage includes indexed IX/IY read-modify-write, indexed immediate stores,
and `EX (SP),IX/IY`; the +3 checks apply contention only to actual memory MREQ
callbacks. `make test-zx48-raster-vm-plus3` also checks an
extended +3 snapshot and captured raster boundary (5/5 frames).

## Direct Spectrum screens

ZX48 displays standard 6912-byte `.SCR` files as 6144 bitmap bytes followed
by 768 colour attributes. The screen remains visible until Escape or Ctrl+C.
Malformed lengths are rejected. This path displays a static screen; it does
not start the Z80 CPU or load a program. `Z80DEMO.SCR` is generated with the
other demo files. Format reference: [World of Spectrum file formats](https://worldofspectrum.org/faq/reference/formats.htm).

## Opening game TAP files

Direct TAP launch and `TAPE` mode use a read-only VFS descriptor. Validation
scans the two-byte block lengths and checks all boundaries before launch;
payloads are read only when requested. A single block needs at most 65,535
bytes of scratch storage, independent of total file size. The format adapter
accepts 32-bit file lengths; available disk capacity remains the practical
limit. Ctrl+C can cancel the initial scan.

The descriptor stays open throughout ROM loading and is closed on every exit
path (immediately after a standalone CODE load). VFS prevents replacement or
mutation of an open source. EOF and file-read errors produce distinct runtime
diagnostics. Snapshot saves do not include the attached TAP or its offset.
Explicit PULSE/TZX waveform loading uses the same ROM models and the retained
pulse engine; the native BASIC importer and snapshot limits are unchanged.

`make test-zx48-tap-stream` checks 393,222-byte input, maximum-size blocks,
short reads, truncated payloads, cancellation, read errors and rewind. It also
exercises the runtime's LOAD/VERIFY code with the optional external
48K/128K/+2/+3 ROMs (the target prints `SKIP:` if they are missing),
including bank selection, EOF and rejection of an altered ROM entry.

Enter on a `.TAP` in ZXFM, or an explicit TAP path in ZX48, automatically
loads through the original 48K ROM. After ROM initialization reaches its
editor, ZX48 supplies a tokenized LOAD command and lets the ROM parse it.
Calls to LD-BYTES receive file blocks directly, without cassette pulses,
sound decoding or manual keyboard input. Missing blocks stop with a diagnostic
instead of falling through to the physical tape reader. CODE-only files
beginning with a CODE header retain the direct entry-point launch.

Direct LD-BYTES reads respect the requested DE count: the following byte is
used as checksum even if the physical TAP block is longer. Short blocks keep
the bytes already transferred and update IX/DE; VERIFY stops at the first
mismatch without modifying RAM. A bad checksum is reported through carry
after the transfer, as in the ROM. On exit, ZX48 reports consumed block count,
failed reads and the current file offset. Failed reads can include expected
header mismatches while the ROM searches for a program.

Any payload bytes beyond the checksum selected by the ROM call belong to the
same physical block. The next LD-BYTES call starts with a new leader sync, so
the fast adapter consumes the complete TAP block and starts the next call at
the next block; carrying that tail into the next call would not match the ROM.
`scripts/tap-audit.py FILE [--log ZX48.LOG]` reports the requested `DE`, the
checksum byte and any tail; RTYPE.TAP exercises this. Custom EAR readers that
need the raw waveform can use explicit PULSE/TZX mode. See
[RTYPE_VM_CHECK.md](RTYPE_VM_CHECK.md).

### Direct-load journal

`/VAR/LOG/ZX48.LOG` records the latest direct TAP session, retaining the last
32 read requests. It is replaced atomically at session start, after each
request and on normal exit; it is bounded to 8 KiB. Read it through the SSH
shell with `cat /VAR/LOG/ZX48.LOG`. The image builder preserves this log when
rebuilding the same image.

Each row contains the TAP byte offset and full block size (including flag and
checksum), initial IX, requested DE, remaining bytes, expected and actual flag,
and the caller's return address. Addresses/flags use hex; sizes and offsets use
decimal. `got=0x100` means there was no block at EOF. Results distinguish `OK`,
`FLAG`, `VERIFY`, `CHECKSUM`, `SHORT` and `EOF`; a failed read need not be fatal
when a loader is deliberately searching for a header. The footer state records
the stop PC and runtime failure code (0: no runtime abort, 1: editor layout,
2: missing block, 3: ROM startup timeout).

`state=running` means no normal exit has been recorded; it does not prove that
the game is making progress. A new session replaces the previous session.
Only the canonical `/USR/BIN/ZX48.ELF` receives permission to replace this
specific log outside `/HOME`. If writing fails, logging stops for that session
and reports the failure on exit without changing emulated CPU results. The
journal covers direct ROM block calls, not custom routines reading EAR.

This preserves binary REM contents in game loaders. Direct TAP loading uses
the fast ROM block path and does not automatically fall back to waveform
emulation. Custom routines that read EAR directly can run in explicit
PULSE/TZX mode, where ZX48 drives port `0xFE` bit 6 from the tape waveform.
The bootstrap follows
[MAIN-2](https://skoolkid.github.io/rom/asm/12A2.html) and
[SET-MIN](https://skoolkid.github.io/rom/asm/16B0.html), and rejects an unexpected
ROM/editor layout rather than writing into an arbitrary address.

F4 on a TAP in ZXFM still imports it into native BASIC; F4 on a text file
opens the ZXFM editor. That importer is suitable for BASIC programs, not
arbitrary machine code stored in REM lines. Enter
on an empty ZX48 prompt still launches the bundled CODE demo directly.

## Z80 snapshot loading

Extended 48K snapshots can enable a standard AY expansion using bit 2 of
header byte 37, or a Fuller Audio Box when bits 2 and 6 are set. ZX48
restores the AY register selection and all 16 registers. The standard
`0xFFFD`/`0xBFFD` pair and the Fuller `0x3F`/`0x5F` pair are decoded; reading
the select port returns the selected register pointer and reading the data
port returns the register value. Fuller Box also provides the dedicated
`0x7F` joystick port (active-low F--RLDU) and uses the 1.63819 MHz AY clock;
the standard AY uses 1.75 MHz on 48K and 1.7734 MHz on 128K/+2. F6 retains the
selected mode. RAM layout and frame timing remain 48K. Plain 48K snapshots
keep AY disabled; 128K/+2 always have AY.
With AC'97, 48K AY and 128K/+2 use the three-channel AY mixer (tone, noise and
envelope) together with the T-state beeper stream; without AC'97 the
single-voice PC-speaker fallback remains. Envelope phase is not stored in
`.Z80`, so it restarts at the restored CPU cycle count.

The runtime restores 48K `.Z80` version 1, 2, and 3 CPU registers, border,
and RAM. It accepts both compressed and uncompressed version 1 images; version
2/3 48K images use pages 8, 4, and 5. Spectaculator's bit 7 in the extended
header turns a 48K image into 16K; the upper 32K reads as `0xFF` and ignores
writes, and the model uses `48.ROM`. Plain 128K and original Spectrum +2
version 2/3 images use all eight pages 3 through 10 and restore port `0x7FFD`.
The +2 model is selected by hardware mode 12 or the modified-hardware flag
on a 128K image; it uses the separate `PLUS2.ROM`. Pages may be compressed or
raw. Missing, duplicate, truncated, or overflowing pages are rejected.
+2A/+3 version-3 `.Z80` snapshots use hardware modes 7, 8, or 13 and restore
all eight pages plus ports `0x7FFD` and `0x1FFD`; hardware mode 13 selects the
+2A variant. The 55-byte v3 extension carries the `0x1FFD` byte (a 54-byte +3
image is accepted with `0x1FFD` zero). These images use the `PLUS3.ROM` image.
Interface 1, MGT, paged TR-DOS and SamRom snapshot modes remain rejected.
Version-1 SamRom images are unsupported. Truncated extended headers
are reported as invalid files before model detection. Loading clears pending
INT/NMI requests, EI
delay, HALT and the internal WZ register; these states are not stored in Z80.
128K `.SNA` snapshots restore the eight RAM banks, CPU registers, PC, border,
and paging latch; snapshots with a paged TR-DOS ROM are rejected. The 48K
format recovers PC from two RAM bytes at SP, while the 128K format stores PC
explicitly and permits any saved SP. A saved PC of zero is accepted and enters
the ROM when that model's ROM image is available. Format references:
[SNA format](https://worldofspectrum.net/faq/reference/formats.htm) and
[Z80 format](https://www.worldofspectrum.net/zx-modules/fileformats/z80format.html).

F5 writes standard 48K (49,179 byte) or 128K (131,103/147,487 byte) `.SNA`
snapshots. The 48K variant needs two writable stack bytes in Spectrum RAM;
when SP cannot accommodate them, ZX48 reports an error without changing the
running machine. SNA does not record tape position, AY registers, or the exact
interrupt-delay state, so those peripheral details are not restored by SNA.
F6 writes 16K, 48K, 128K or +2A/+3 `.Z80` snapshots with the CPU PC stored
separately from the stack. A 16K session sets Spectaculator's hardware-modifier
bit 7. In 128K and +2A/+3 mode the file also carries the paging latch, AY
register selection, and all 16 AY registers. A +2 session is saved as hardware
mode 12; a +3 session uses hardware mode 7 and the 55-byte v3 extension with
port `0x1FFD`. F5 from the +3 model is refused because SNA has no field for
`0x1FFD`, and F5 from 16K is refused because SNA has no 16K model bit; use F6.
Each 16 KiB RAM page uses the standard
`ED ED count value` encoding when it reduces size; otherwise the page is written
raw with length `0xFFFF`. Runs
are split at 255 bytes, pairs of ED bytes are escaped, and the byte following
a literal ED remains literal to prevent ambiguity. Version-3 pages have no
version-1 end marker. The maximum file size remains 49,247 bytes for 16K/48K,
131,182 bytes for 128K/+2 and 131,183 bytes for +2A/+3; the actual size depends
on RAM contents. This
reduces disk traffic for compressible snapshots without changing their guest
state. See the [Z80 compression specification](https://worldofspectrum.net/faq/reference/z80format.htm).
SNA does not identify whether a 128K machine was a +2, so loading a 128K SNA
uses the original 128K ROM; it also has no field for +2A/+3 `0x1FFD`, so those
models require `.Z80`. Neither snapshot format records tape position or
the beeper/AY mixer and DC-filter phase, so those resume from defaults. This
is an explicit format boundary: use `.Z80` when AY state must survive, and
treat the remaining SNA/Z80 omissions as accepted losses rather than pending
snapshot features. `make test-zx48-interrupts` covers the restored frame
phase, compressed/raw RAM, paging and AY register/selection roundtrip for
48K AY, Fuller Box, 128K, +2, +2A/+3 and the 16K hardware modifier.
Version-3 `.Z80` snapshots store the current T-state within the frame. ZX48
restores that position and runs only the remaining part of the frame before
the next INT; older `.Z80` versions and `.SNA` begin at frame start. Sub-frame
raster effects still differ around instruction-internal bus-idle and some
floating-bus edge cases, and the CPU's pending interrupt delay is not stored by
these formats. See the [Z80 timing-field
description](https://rk.nvg.ntnu.no/sinclair/formats/z80-format.html).

In 128K mode, bank 5 occupies `0x4000–0x7FFF`, bank 2 occupies
`0x8000–0xBFFF`, and bits 0–2 of port `0x7FFD` select the bank at
`0xC000–0xFFFF`. Bit 3 selects the displayed bank 5 or 7, bit 4 selects ROM
0 or 1, and bit 5 locks further paging writes until reset. ZX48 also keeps
AY register selection and readback state. With AC'97 it uses the full AY mixer
together with the beeper; without AC'97 it approximates one AY tone through
the PC speaker. The 128K/+3 frame uses 70,908 Z80 T-states.
See the [128K hardware reference](https://worldofspectrum.org/faq/reference/128kreference.htm).

The +2A/+3 model adds port `0x1FFD`. In normal mode, `0x7FFD` retains the 128K
layout, while `0x1FFD` bit 2 is the high ROM-bank bit and bit 0 is the special
paging enable. Four special all-RAM configurations then replace the ROM and
fixed RAM slots, selected by `0x1FFD` bits 1–2: banks 0–3, banks 4–7,
banks 4/5/6/3, and banks 4/7/6/3 from `0x0000` to `0xFFFF`. Port `0x7FFD`
continues to select the displayed bank 5 or 7 and keeps the top-bank latch for
when normal mode returns; bit 5 latches both paging ports. The paging behavior
was cross-checked against the Apache-2.0 [ZenZX](https://github.com/ha1tch/zenzx)
implementation and the CC-BY-SA [speccy-bootcamp memory reference](https://github.com/alfishe/speccy-bootcamp/blob/main/05_development/03_memory_and_io/memory_and_io_plus3.md).
The four-bank ROM, normal and special maps, and the +3 boot path have host
and VM diagnostics. The +3 gate-array contention model (contended banks,
129-T-state window, and MREQ-only gating) and its 32-T-state interrupt pulse
are checked by the host timing and paging helpers. The +3 gate-array floating
bus keeps a retained video-bus value, updated by display fetches and by CPU
accesses to home RAM banks 4-7; qualified low mirror ports expose it while
paging is unlocked, and a display-bank change preserves the old value until the
next fetch. The +3 FDC and DSK support is described below.

## Direct CODE TAP loading

ZX48 checks the checksum of each TAP block, copies standard CODE header/data
pairs into 48K RAM, and starts execution at the load address of the first CODE
block. Additional CODE blocks are also copied. This supports standalone
machine-code programs that begin at their load address. Explicit TAP paths use
the streaming file API, without the 262,144-byte whole-file read limit.

The standalone CODE path skips BASIC loader statements; a CODE block's load
address is not necessarily its true entry point. TAP files starting with a
BASIC header automatically use the ROM's LOAD command instead. Use `TAPE`
for manual ROM loading, or `TAPE128`/`TAPEPLUS2`/`TAPEPLUS3` for the banked
models.
The old cassette-signal path is not used by ZX Fusion.

## ROM boot and optional ROM

### Запуск ROM с файлом

Из shell можно сразу передать ROM-команде файл для беззвуковой загрузки:

```text
RUN ZX48 ROM /MNT/VDISK/PROGRAM.TAP
RUN ZX48 ROM /MNT/VDISK/PROGRAM.BAS
```

Для `.TAP` ZX48 загружает подходящий ROM и подключает стандартные TAP-блоки;
после старта используется обычная команда ROM `LOAD`, без генерации сигнала на
порте EAR. `.BAS` принимается в двух бинарных формах: как готовый TAP под
другим расширением либо как сырая токенизированная Spectrum BASIC-программа.
Во втором случае ZX48 на лету оборачивает программу в пару BASIC TAP-блоков и
передаёт их оригинальному ROM. Текстовый numbered listing (`10 PRINT ...`)
автоматически токенизируется перед упаковкой; поддерживаются ключевые слова,
строки, `REM`, `DATA`, операторы и целые числовые константы. Звуковая загрузка
для этого пути не используется.

После `RUN ZX48 ROM …` пользователь остаётся в ROM-сеансе: экран Spectrum и
состояние Z80 не передаются обратно в shell `ZX>`. Отпускание клавиши, `Ctrl+C`
или ошибка TAP не закрывают процесс; после отпускания клавиши эмуляция
продолжается с текущего состояния ROM. Для выхода из такого сеанса нажмите
`F2`; управление вернётся в shell `ZX>`.

Enter `ROM` at the ZX48 prompt to reset the Z80 at address 0 and execute the
original 48K Spectrum BASIC ROM. Place a 16,384-byte ROM at `/HOME/48.ROM` or
`/MNT/VDISK/48.ROM`. `ROM16` boots the same 48K ROM with only the lower 16K of
RAM fitted; upper reads return `0xFF` and writes are ignored. `ROM128` uses a
32,768-byte image at `/HOME/128.ROM` or
`/MNT/VDISK/128.ROM`. `ROMPLUS2` boots the original Spectrum +2 using
`/HOME/PLUS2.ROM` or `/MNT/VDISK/PLUS2.ROM`; `ROMPLUS3` boots the four-bank +3
ROM from `/HOME/PLUS3.ROM` or `/MNT/VDISK/PLUS3.ROM`. All four VDisk ROM paths
are supplied with ZX Fusion.
An absolute `.ROM` path, including one selected in ZXFM,
chooses 48K, 128K or +3 automatically from the exact file size; it cannot
distinguish 16K from 48K because both use the same 16 KiB ROM, so use `ROM16`.
A file named
`PLUS2.ROM` selects the +2 model when opened directly. The two 16 KiB
halves of a 128K image map to ROM banks 0 and 1 in file order; a 64 KiB +3
image is four 16 KiB banks in file order. Other lengths are rejected. This is
the ROM's Z80 BASIC, separate from ZX Fusion's native BASIC application.
Keyboard and screen output use the ZX48 Spectrum hardware model. See
[the separate ROM copyright and redistribution terms](ROM_LICENSE.md).

## +3 floppy controller and DSK

The +3 model exposes a uPD765A-compatible FDC at `0x2FFD` (main status) and
`0x3FFD` (data/command). The controller is present even when no image is
inserted, so the +3 ROM identifies the +3 model and reports its drive set. The
emulator implements SPECIFY, RECALIBRATE, SEEK, SENSE INTERRUPT STATUS, SENSE
DRIVE STATUS, READ ID, single- and multi-sector READ DATA/WRITE DATA, and
FORMAT TRACK. FORMAT keeps the sector geometry already described by the DSK
track; it does not create a new track layout. Drive
selects are aliased to one attached image; `A:` is the +3's built-in disk and
`M:` is its RAMdisk. Standard and extended CPC DSK containers are accepted up to
the 256 KiB whole-file read limit. A `.DSK` path, or Enter on it in ZXFM, boots
`PLUS3.ROM` with the image attached. Writable images are committed when ZX48
returns to the shell; `/MNT/VDISK` images are write-protected. READ TRACK,
SCAN and READ DELETED DATA are not implemented, and FDC/disk state is not stored
in `.Z80`/`.SNA` snapshots. Host coverage is `make test-zx48-fdc`; the +3DOS
load/save/format path and disk persistence are checked by
`python3 scripts/test-zx48-fdc-vm.py`.

`TAPE` mode opens a standard TAP file for block-by-block reads, then boots the ROM.
When the ROM calls its [LD-BYTES routine at `0x0556`](https://skoolkid.github.io/rom/asm/0556.html),
ZX48 supplies the next TAP block directly. It supports the ROM's LOAD and
VERIFY paths, including BASIC programs and their subsequent data/CODE blocks.
Block type, requested length, and XOR parity are checked. The TAP block order
is preserved, and mismatched blocks are consumed as they would be on tape.
Direct TAP/TAPE loading is a fast-load path, so cassette pulses, pauses and
loading sounds are not reproduced.

### Waveform loading (PULSE/TZX)

At the ZX48 prompt, `PULSE` reads a whole TAP image into the pulse engine and
boots the 48K ROM; `TZX` does the same for a TZX image. Run the ROM loader
(for example `LOAD ""`) as on tape; F9 restarts the waveform. The engine drives
port `0xFE` bit 6 (EAR) with pilot, sync, data and pause pulses, so custom
loaders that read the cassette input directly can run inside the emulated
machine. Supported TZX blocks are standard/turbo data, pure tone, pulse
sequence, pause, level and metadata; control flow, direct recording, CSW and
generalized data blocks are rejected. The explicit commands read the whole
source file into the 256 KiB ZX48 buffer; direct TAP loading remains streaming
and supports larger files. There is no automatic waveform fallback from direct
TAP. Playback starts when the CPU first enters ROM `LD-BYTES`, or when F9 is
pressed; a custom loader that bypasses that entry can start the waveform with
F9. `make test-zx48-pulse test-zx48-pulse-rom` checks waveform timing and real
48K ROM `LD-BYTES` loading; `scripts/test-zx48-pulse-vm.py` loads and runs
`PULSEBAS` and the custom-EAR `EARLOAD` TAP/TZX fixtures through the ROM. The
`EARLOAD` BASIC program autostarts, loads a CODE block through the ROM, and
starts a Z80 routine that reads port `0xFE` directly and changes the border
after observing the waveform.

Snapshots and CODE programs may also call ROM routines; ZX48 loads the model's
ROM from the standard paths when present. The optional external ROMs are
overlaid at `/MNT/VDISK/48.ROM`, `/MNT/VDISK/128.ROM`,
`/MNT/VDISK/PLUS2.ROM`, and `/MNT/VDISK/PLUS3.ROM`; their
[redistribution terms](ROM_LICENSE.md)
are separate from the ZX Fusion and CPU-core licenses.
When a program enters the ROM area without a ROM image, the runtime stops with
an explanatory message.

## Implemented and pending

- 48K ROM reset boot (including `ROM16` with only 16K of RAM) and standard
  TAP fast-load through ROM LD-BYTES; explicit PULSE/TZX waveform playback for
  custom EAR loaders; 48K/128K `.SNA`
  and 16K/48K/128K/+2/+2A/+3 `.Z80` snapshot restore; validated direct loading of
  standard CODE TAP blocks.
- +2A/+3 ROM boot with four 16 KiB ROM banks, ports `0x7FFD`/`0x1FFD`, and
  four special all-RAM paging configurations; the +3 gate-array contention
  model is implemented (banks 4-7, 1/0/7/6/5/4/3/2, 129-T window, MREQ only)
  together with its 32-T-state interrupt pulse. +2A/+3 `.Z80` snapshots restore
  paging and both ports; F5/SNA remains unsupported for +3. The +3 uPD765A FDC
  and DSK read/write paths plus FORMAT TRACK are implemented; READ TRACK, SCAN,
  READ DELETED DATA and FDC snapshot state remain pending. The 16K hardware modifier
  is supported for `.Z80` images, including F6 save and the upper-RAM open-bus
  behavior.
- Z80 execution with cycle counts, 50 Hz frame pacing, frame interrupts,
  16K/48K/128K/+3 ROM and RAM mapping, ULA keyboard port input, Kempston joystick input,
  48K/128K floating-bus reads and the +2A/+3 retained-bus latch,
  128K RAM paging and shadow screen, per-T-state border capture for every
  scanline, per-T-state left/right border detail, F4 full-frame top/bottom
  border view, bitmap and attribute rendering, flash attributes, and
  T-state-timed beeper PCM (port `0xFE` bit 4) mixed with the three-channel
  AY sample mixer on AC'97; without AC'97 the process falls back to single-voice
  PC-speaker tones.
- Missing: TZX control-flow/direct-recording block types, remaining
  instruction-internal bus-idle cases, additional
  models/peripherals, and full ROM/peripheral conformance checks.

## Beeper

ZX48 records every bit 4 transition on even-port writes with its exact I/O bus
cycle, not just the instruction boundary. For each 50 Hz frame it renders 882
PCM samples: sample `k` is taken at `frame_start + k * frame_tstates / 882`,
and a write affects samples after its bus cycle. The 1-bit level passes through
an AC-coupling high-pass filter in `src/user/beeper_mixer.c` (a static level is
silent) and is mixed with the AY stream into one 44.1 kHz mono block submitted
to AC'97. The DAC is not band-limited. When AC'97 is unavailable, or the first
PCM submission fails, ZX48 keeps the previous frequency-estimated PC-speaker
fallback and releases it on exit or fault. The fallback estimates half-periods
from bus-cycle edges using 3.5 MHz in 48K mode and 3.5469 MHz in 128K/+2 mode.
The PCM path reproduces arbitrary port-bit patterns within the sample grid, but
tape EAR input and analogue MIC/EAR coupling are not modelled. See the
[Spectrum port reference](https://worldofspectrum.org/faq/reference/48kreference.htm).

## AY mixer and PC-speaker fallback

ZX48 stores AY-3-8912 register writes through the 128K address and data ports,
including tone periods, mixer enables, channel volumes and envelope shape. It
masks unused register bits and restores AY state from supported 48K/128K/+2
`.Z80` snapshots. The standalone `src/user/ay_mixer.c` module generates three
independent channels with tone/noise gating, envelope levels and the AY 17-bit
LFSR. Its tone output uses the standard AY period formula
`clock/(16*period)`; the previous bit-24 gate produced an octave-low tone.

The kernel probes the optional QEMU AC'97 controller
(`ZXFUSION_PCM_DEVICE=ac97`) and programs a 32-entry 44.1 kHz PCM-out DMA
ring; the bounded user-to-ring syscall returns 0 when the ring is full. With
AC'97, ZX48 sums the T-state beeper DAC and the AY mixer into 882 samples per
frame and submits them in bounded blocks. If AC'97 is unavailable or the first
submission fails, it uses the single-voice PC-speaker fallback: the loudest
active AY tone is selected, with the ULA beeper taking precedence when it is
sounding. Completion IRQs and audible output are verified in the VM and with
QEMU WAV captures. The AY clock and divider follow the
[Spectrum 128K technical reference](https://www.worldofspectrum.net/faq/reference/128kreference.htm).

Host checks: `make test-ay-mixer test-ay-stream test-beeper-mixer
test-zx48-audio`. VM capture: `python3 scripts/test-zx48-audio-vm.py`.
The fixtures (`AUDIOBEP.SNA`, `AY48.Z80`, `AY128.Z80`, `AYP2.Z80`,
`MIX48.Z80`, `MIX128.Z80`, `MIXP2.Z80`) are generated by
`scripts/make-zx48-audio-demo.py`.

Frame timing is based on the 100 Hz host timer (HPET or PIT fallback). The display is submitted once per
frame. Frames contain 69,888 T-states in 48K mode and 70,908 in 128K/+2/+3 mode.
The live ULA INT input is asserted for 32 T-states on 48K and +2A/+3, and for
36 T-states on 128K/+2. It is sampled at instruction boundaries, respecting the
delay after `EI`.
An unaccepted pulse is not latched for a later frame. On 48K and 128K/+2,
ZX48 applies the ULA contention callback to contended RAM and even-port I/O
using the standard `6,5,4,3,2,1,0,0` delay pattern. Contention is active only
during the 128 display-fetch T-states of each of the 192 visible lines: the
window starts at T=14335 on 48K and T=14361 on 128K, and border/retrace time
is uncontended. The phase resets at every scanline, including the 228-T-state
128K scanline.

The +2A/+3 gate array contends banks 4-7 in any slot, including the all-RAM
special modes, with pattern `1,0,7,6,5,4,3,2`, onset T=14361, and a 129-T-state
window. It pulls WAIT only on MREQ cycles, so I/O and internal T-states are not
contended on +3. The reference is the
[+2A/+3 contention timing](https://github.com/alfishe/speccy-bootcamp/blob/main/05_development/05_display_and_timing/contention_timing.md).
`RASTER.SNA` and
`scripts/test-zx48-raster-vm.py` verify the frame/scanline phase in a VM against
an independent timing model. The border is captured at
T-state resolution for every scanline: the normal 4x view shows that detail
in the left/right border, while F4 switches to a 3x view whose 112-pixel
top/bottom borders expose every scanline and render its per-T-state colour
across the row.
Unattached odd-port reads now follow the 48K/128K ULA display-fetch pattern:
bitmap and attribute bytes from the visible screen bank appear during active
fetch T-states, while border and idle periods return `0xFF`. Kempston and AY
ports retain their device values. The fetch pattern uses the same T-state
phase as the contention model, and the read samples the I/O bus cycle rather
than the instruction-start T-state. On +2A/+3, low mirror ports
`A15..A12=0, A1=0, A0=1` return the gate array's retained bus byte while paging
is unlocked; it is driven by display fetches and CPU accesses to home RAM banks
4-7, with a display-bank switch preserving the old byte until the next fetch.
The schedule follows Fuse's [`specplus3_bus_*`](https://github.com/fuse-emulator/fuse/blob/master/machines/specplus3.c) model.
The default 4x layout compresses top/bottom border scanlines into 16 pixels;
F4's full-frame view shows every line.
Programs depending on exact beam position may still differ from physical hardware.
See the [floating-bus timing reference](https://sinclair.wiki.zxnet.co.uk/wiki/Floating_bus).
On the Ferranti ULA models, even-port I/O also goes through the contention
callback, adding the phase-dependent wait before the device operation; +3 I/O
is not delayed. ZX48 records the border
colour for every T-state of every scanline and submits the full frame through
`ZX_SYS_GFX_BORDER_RASTER_FULL`; the older per-line
`ZX_SYS_GFX_BORDER_RASTER` path remains as a fallback and for simpler clients.
`ZX_SYS_GFX_BORDER_RASTER_DETAIL` is still available for callers that only
want 24 left/right samples per visible line. `ZX_SYS_GFX_SCALE` overrides the
bitmap scale; ZX48 uses scale 3 for the full-frame view and 0 (automatic 4x)
for the normal view.
The native BASIC interpreter is a separate application and retains its own
compatibility matrix.

## Joystick input

Kempston input is available on port `0x1F` (and its partially decoded aliases)
with active-high bits: right `1`, left `2`, down `4`, up `8`, fire `16`.
Use the PC arrow keys or keypad directions; Space, keypad 0, or Right Ctrl
fires. Sinclair joystick modes use the ordinary Spectrum digit-key matrix:
keys `6`–`0` for Sinclair 1 and `1`–`5` for Sinclair 2. This applies to Z80
programs in ZX48 and to the native BASIC `IN` function. See the
[Spectrum port reference](https://worldofspectrum.org/faq/reference/ports.htm).

ZX48 and BASIC share a user-space Spectrum port decoder. ZX48 refreshes its
held-key snapshot approximately four times per emulated frame (about 5 ms
apart); guest keyboard and Kempston reads use the decoded local cache rather
than making a kernel call for every Z80 IN instruction.
The dedicated `zx_keyboard_poll` call also retains new presses encountered
while draining the host queue, even if a release follows in that same batch.
Such short taps appear for one cached input interval; the next poll restores
the actual held state. This is sampled input, not a timestamped replay of
every transition: several taps within one batch may collapse into one, and
presses already consumed by another input API are not replayed. Ctrl+C is
reported by the same call, avoiding a second queue drain for break checking.

For direct TAP games and snapshots, PC arrows map to single Spectrum keys:
`5` (left), `6` (down), `7` (up), and `8` (right). Games can accept these in
their redefine-keys menu; arrows and the corresponding digits are aliases,
not independent keys. F8 cycles through the following session-local profiles,
with an on-screen notice (including while paused):

- Cursor: left/right/down/up = 5/8/6/7; fire = 0.
- ROM cursor: CAPS SHIFT plus 5/8/6/7; Right Ctrl remains Symbol Shift.
- Sinclair 6–0: left/right/down/up/fire = 6/7/8/9/0.
- Sinclair 1–5: left/right/down/up/fire = 1/2/3/4/5.
- QAOP: left/right/down/up/fire = O/P/A/Q/Space.
- Kempston only: arrows and the auxiliary fire keys do not synthesize
  keyboard-matrix keys.

In game profiles Right Ctrl and keypad 0 supply fire. Space remains a real
Spectrum Space key and also fires Kempston; it is not remapped to a Sinclair
digit. Left Ctrl remains Symbol Shift. Keypad directions continue to drive
Kempston only. Physical letters/digits and Shift are preserved, and Kempston
port reads remain available in every profile. Select the corresponding
control option inside the game; changing F8 does not change its menu setting.
The Sinclair mappings follow the [ZX Interface 2 manual](https://worldofspectrum.net/pub/sinclair/hardware-info/z/ZXInterface2_Manual.html).

Direct ROM boot and legacy tape modes start with the shifted mapping for ROM
editing. Direct TAP games and snapshots start in Cursor mode. The profile is
not saved in SNA/Z80 files. Native BASIC retains the ROM cursor mapping.

`python3 scripts/test-zx48-input-vm.py` drives the project-generated
`INPUTJOY.SNA` and `INPUTKEY.SNA` diagnostics with deterministic QMP
key-down/key-up events and checks the resulting border colour. It verifies
Kempston directions/fire, the Cursor profile, and the QAOP profile after four
F8 transitions; generated by `scripts/make-zx48-input-demo.py`.

`python3 scripts/test-zx48-rom-vm.py` boots `48.ROM`, `ROM16`, `128.ROM`,
`PLUS2.ROM` and `PLUS3.ROM` with no program, waits for a stable white-border
picture and compares the normalized 256x192 boot screen with `ROM48.PPM`,
`ROM128.PPM`, `ROMPLUS2.PPM` and `ROMPLUS3.PPM` under
`external/golden/`; `ROM16` reuses the 48K screen. The test rejects
the intermediate black frame that precedes the 48K copyright notice or
128K/+2/+3 menu.

`python3 scripts/test-zx48-16k-vm.py` loads the project-owned `ZX16K.Z80`
16K-modifier snapshot. Its program reads `0x8000`, which must return `0xFF` on
a 16K machine but would read page 4's zero byte on a 48K machine; it reports a
green or red border accordingly.

`make test-zx48-plus3` checks the ROM-bank selector, special-paging helper
table, contended-bank mapping and port decoding. `make test-zx48-timing` checks
the 48K/128K/+3 contention windows and delay patterns.
`make test-zx48-floating-bus` checks 48K/128K I/O-bus-cycle sampling and the
+3 retained-bus latch, port qualification, paging lock, home-RAM transfers and
display-bank changes. `python3
scripts/test-zx48-plus3-vm.py` boots the project-owned 64 KiB `PLUS3PG.ROM`,
which checks all four ROM banks, enters special configuration 2, reads and
writes banks 4/5/6/3 through the four slots,
restores the normal map and reports success with a green border.
`python3 scripts/test-zx48-plus3-snapshot-vm.py` boots `PLUS3.ROM`, saves a
snapshot with F6, checks the 55-byte v3 extension and +3 hardware mode, then
loads it in a second VM and compares the restored menu with `ROMPLUS3.PPM`.

`python3 scripts/test-zx48-zxdino-vm.py` is the first game in the optional
external corpus. It loads the MIT `ZXDINO.Z80` snapshot through ZXFM and checks
golden GAME OVER, title and self-playing DEMO message states together with
captured PC-speaker audio.

`python3 scripts/test-zx48-zxsnake-vm.py` loads the MIT `ZXSNAKE.TAP` game
from the optional external corpus through ZXFM, checks its menu, selects QAOP,
waits for a no-input GAME OVER,
presses a key to return to the menu and captures PC-speaker audio. The game
uses the 48K ROM `BEEP` routine, so the test supplies `48.ROM` in its
temporary HOME image.

The decoder propagates low signals through pressed switches, including matrix
ghosting: holding CAPS SHIFT, B, and V also makes Space appear pressed when its
row is read. Keyboard scan timing and host-key rollover remain approximate.

The Z80 CPU core is vendored under its MIT license; see
[`src/user/z80/README.md`](../src/user/z80/README.md). Fuse was used as an
independent behavior reference; no GPL Fuse implementation code is included.
