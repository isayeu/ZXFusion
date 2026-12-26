# Fuse as a ZX Spectrum reference

Fuse 1.9.1 was inspected from the locally installed source archive
`fuse-1.9.1.tar.gz`. It is useful as an independent behavioral reference for
the Spectrum compatibility layer, rather than as source code for the current
ZX Fusion build.

## What is useful

- `machines/spec48.c`, `memory_pages.c`, and `peripherals/ula.c` show how Fuse
  separates the 48K machine's memory map and ports from its CPU. ZX Fusion can
  use the same *boundary*: a Spectrum compatibility process with private Z80
  memory and I/O, backed by kernel services for display, input, and sound.
- `z80/` provides a complete Z80 implementation and instruction checks. It is
  a useful independent reference for the flags, interrupts, and cycle counts
  of ZX Fusion's separate Z80 runtime.
- `event.c` and `spectrum.c` schedule work in Spectrum T-states and frames.
  This is the right model to compare with games whose speed depends on CPU
  timing; the speed of the host x86 processor is not a Spectrum clock.
- `keyboard.c` and `peripherals/ula.c` model the active-low keyboard rows and
  ULA port read together. Compare key combinations and shift behavior against
  Fuse when refining ZX Fusion's `IN` and `INKEY$` implementations.
- `display.c` models the bitmap, attributes, border, and timed screen changes.
  Use output comparisons to refine ZX Fusion's 256×192 compatibility display.
- `tape.c` uses `libspectrum` for tape blocks, and `libspectrum` also handles
  snapshot formats. This identifies the file-format cases to support after
  BASIC-only TAP import: CODE and array blocks, TZX, SNA, and Z80 snapshots.

## Source and ROM licensing

Fuse's source headers and `COPYING` say GPL version 2 or later; the
[Fuse project](https://fuse-emulator.sourceforge.net/) states the same for
Fuse and [libspectrum](https://fuse-emulator.sourceforge.net/libspectrum.php).
ZX Fusion currently uses MIT. Copying Fuse or libspectrum code into a combined
distributed work would require treating that work under the applicable GPL
terms and preserving copyright notices. No Fuse code has been imported here.
The ROM files have separate terms listed in Fuse's `roms/README.copyright`;
the original 48K and 128K ROMs are not covered by Fuse's GPL. ZX Fusion can
use these files from the optional external corpus (`external/vdisk/`) under
the separate permission documented in [ROM_LICENSE.md](ROM_LICENSE.md).

## SPACE10.TAP reference check

The exact `external/vdisk/SPACE10.TAP` was opened in Fuse 1.9.1 with `--machine 48
--auto-load --tape`. After loading, `GO TO 1` displayed game graphics, then
the ROM BASIC reported `2 Variable not found, 3:7`. ZX Fusion also reaches
line 3 and reports an undefined string variable, `G$`, on the idle-keyboard
path. This TAP is therefore useful for checking loading, parsing, and the
initial display, but its final error cannot by itself prove a ZX Fusion
interpreter regression. A separately verified working TAP is needed for an
end-to-end compatibility test.

## Runtime progress

ZX Fusion now builds `ZX48.ELF` as a separate user process. It uses a
permissively licensed Z80 core, private 64 KiB memory, initial ULA keyboard
and border ports, frame pacing, 48K `.SNA` and `.Z80` loading, and direct CODE
`.TAP` loading. The bundled ROM-independent demos execute in the VM. See [ZX48 runtime](ZX48_RUNTIME.md)
for the supported path and current limits. Spectrum ROMs and other third-party
assets stay in the optional external corpus.
