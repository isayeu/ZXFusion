# External code and reference projects

This shortlist was reviewed on 2026-12-16 for the ZX Spectrum compatibility
runtime and later system work. Before importing code, pin a source revision,
keep its copyright/license text, and distinguish emulator code from ROM images
and game data, which can have separate distribution terms.
The modern-OS track is developed in parallel; this document records external
references for both the Spectrum compatibility and the modern general-purpose OS
work.

## Audio decoder dependency added on 2026-12-22

Ogg Vorbis playback in `PLAYWAV` now vendors two Xiph.Org projects under
`src/user/ogg/`:

- [Tremor](https://gitlab.xiph.org/xiph/tremor) at commit
  `820fb3237ea81af44c9cc468c8b4e20128e3e5ad` (fixed-point Vorbis decoder,
  BSD-style Xiph license in `COPYING`).
- [libogg](https://gitlab.xiph.org/xiph/ogg) at commit
  `06a5e0262cdc28aa4ae6797627a783b5010440f0` (Ogg framing/bitreader,
  BSD-style Xiph license in `COPYING.libogg`).

The sources are pinned, their license texts are retained, and the freestanding
build uses the small compatibility layer in `src/user/ogg/`. No math library is
required by the decoder.

## Floppy controller dependency added on 2026-12-24

- [floooh/chips](https://github.com/floooh/chips) at commit
  `7ef8776f637a6424ac615da64de6b968b06de791` provides the standalone
  zlib-licensed `chips/upd765.h` NEC uPD765 model. It is vendored as
  `src/user/upd765.h` with its license notice retained; the local freestanding,
  multi-sector, seek-interrupt and FORMAT TRACK changes are recorded in the file
  header.
- [ha1tch/plus3](https://github.com/ha1tch/plus3) at commit
  `b7eeb82ecd492e9a7ceb9a21a0a239862a8d5c13` provides the Apache-2.0
  `pkg/diskimg/testdata/hello.dsk` fixture, used as
  `external/plus3/HELLO.DSK`. Its license is copied to
  `tests/fixtures/plus3/LICENSE` and its provenance is recorded in
  `docs/PLUS3_DISK_LICENSE.md`.

## Review of the projects supplied on 2026-12-21

The links below were checked as reference material. No external source was
copied into the freestanding image during this review. A project is listed as
an implementation dependency only after its license, build model, and ROM/data
terms are suitable for ZX Fusion.

### Recommended now

- [OSDev Expanded Main Page](https://wiki.osdev.org/Expanded_Main_Page) is a
  useful map for the next kernel layers: boot/interrupts, keyboard input,
  memory management, filesystems, networking, and host-side tests. It is a
  documentation reference, not a code dependency.
- [redcode/Z80](https://github.com/redcode/Z80) is a portable Z80 emulator
  reference with LGPL-3.0 source. Keep it outside the freestanding runtime;
  use it as an independent behavioral oracle where its license is acceptable.
  The in-tree core remains the runtime implementation.
- [z80test](https://github.com/raxoft/z80test) is now vendored as host-side
  fixtures in `tests/fixtures/z80test/` with its MIT notice. The new
  `tests/z80test-runner.c` can execute the TAP test programs against
  `src/user/z80/`. This is the highest-value item from the supplied links:
  `z80doc`, `z80docflags`, `z80flags`, `z80full`, `z80ccf`, and `z80memptr`
  provide a repeatable CPU baseline. All six suites pass with the current
  core. Duplicate IM encodings, undefined ED NOP handling, X/Y flag paths,
  block-I/O P/V, Q, and MEMPTR behavior were corrected against this baseline.
- [oisee/minz](https://github.com/oisee/minz) is a possible future Z80
  assembler/compiler toolchain for examples and developer tooling. It is not a
  runtime dependency and should be evaluated separately from the OS image.

### Useful references after the current compatibility work

- [hoglet67/chips](https://github.com/hoglet67/chips) is a collection of
  standalone chip models and can inform ULA/peripheral timing. Confirm the
  exact license of any selected header before copying code.
- [asashnov/libayemu](https://github.com/asashnov/libayemu) and
  [AY8912_ESP32](https://github.com/Dim-aka/AY8912_ESP32) are AY-3-8910
  implementation references. They may help improve 128K audio, but neither is
  used as a dependency until the source license and the nonblocking audio
  interface are settled.
- [tcp-ip-stack-the-hard-way](https://github.com/0xmortuex/tcp-ip-stack-the-hard-way)
  and [networking-from-scratch](https://github.com/TanayK07/networking-from-scratch)
  are educational references for packet parsing and TCP state machines. They
  are not drop-in replacements for the existing ZX Fusion network/SSHD path;
  license and correctness review is required before reuse.
- [FreeRTOS FAT lab](https://github.com/FreeRTOS/Lab-Project-FreeRTOS-FAT),
  [fat_io_lib](https://github.com/ultraembedded/fat_io_lib), and
  [francois-berder/fat16](https://github.com/francois-berder/fat16) are useful
  comparisons for FAT32 and block-device tests. ZX Fusion keeps its current
  VFS/FAT16 implementation; a future filesystem port is part of the modern-OS
  track and must preserve the project license and the existing direct-file TAP
  path.

### Not selected for implementation

- [dasPEG basic.das](https://daslang.io/tutorials/dasPEG/07_basic.das) was not
  used: it is a parser tutorial, not a Spectrum BASIC runtime component.
- [Baeldung CN](https://www.baeldung-cn.com) is a Java/Spring tutorial site and
  has no implementation role in the freestanding kernel.
- [speccy-bootcamp](https://github.com/alfishe/speccy-bootcamp) and
  [goose-os](https://github.com/UshakovSergeySergey/goose-os) remain
  unverified references in this review; no code or license claim is made from
  them.

### Current priorities

This list is scoped to external-code evaluation for the Z80/ZX48 work; it does
not order the modern-OS track.

1. The ED opcode/flags/MEMPTR work identified by the MIT `z80test` fixtures is
   complete; keep the host runner as a regression check for all six suites.
2. Use license-cleared references for the remaining ZX48 timing/peripheral
   details and for machine-code/game coverage, including custom loaders.
3. Unified beeper+AY PCM mixing, T-state beeper capture and the AC'97/PC-speaker
   tests are complete; use the AY/chip references for any remaining audio
   compatibility details and for broader machine-code coverage.
4. The modern-OS track (SMP/threads, process ABI, security, storage, networking
   and SSH) proceeds in parallel; FAT32/ext4 and a fuller network stack belong
   there, not to a deferred Spectrum-only phase. See [TODO.md](TODO.md).

## Near-term Spectrum work

1. [ZOT](https://github.com/antirez/ZOT) — MIT C implementation of a 48K
   Spectrum, including `spectrum.c` for ULA/keyboard/border/beeper and
   `tzx.c` for TAP/TZX pulse playback. Its small, separate modules are the
   best fit for extending `ZX48.ELF` with tape loading and more accurate ULA
   timing. Its ROM image is not covered by the emulator source license.
2. [z80test](https://github.com/raxoft/z80test) — MIT Z80 instruction tests,
   including documented and undocumented flags and registers. Use it to
   validate the Z80 core already vendored in `src/user/z80/` before replacing
   or tuning that core.
3. [GZX](https://github.com/jxsvoboda/gzx) — permissively licensed emulator
   covering 48K/128K, TAP/TZX/WAV, SNA/Z80 snapshots, AY, and joysticks. It
   is useful as an independent format and hardware reference; its bundled ROMs
   have separate terms.
4. [Ayumi](https://github.com/true-grue/ayumi) — MIT C AY-3-8910/YM2149
   emulation. Consider it when implementing Spectrum 128K sound, after ZX
   Fusion has a nonblocking audio output interface.

## Audio-specific conclusion

The AY references are useful for waveform semantics, envelope/noise timing, and
the YM2149 clock divider. A QEMU WAV capture of `PLAYWAV` initially showed BDL
descriptor bytes instead of queued PCM samples; the AC'97 BDL length unit was
corrected using the QEMU/ICH documentation. The path now has queue drain/stop,
bounded writes, completion IRQs, beeper+AY mixing and OGG decoding. ZX48's AY
tone output now uses the standard `clock/(16*period)` square-wave rate; the
earlier bit-24 gate produced an octave-low tone. Explicit PULSE/TZX waveform
loading now covers custom EAR loaders; remaining Spectrum tape/audio work is
broader TZX control-flow/direct-recording support and ULA/peripheral coverage.
`libayemu`, `AY8912_ESP32`, `chips`, and `Ayumi` remain reference-only; their
code is not copied into the freestanding image.

Fuse remains an independent behavioral reference. See
[FUSE_REFERENCE.md](FUSE_REFERENCE.md) for its GPL and ROM-license boundary.

## ULA internal-phase review (2026-12-29)

The Zilog manual, Fuse's Spectrum timing code, and the cycle-level Z80 timing
article were reviewed while mapping `bus_idle()` in the in-tree Z80 core.
They support checking an instruction as memory/I/O bus phases plus internal
T-states; total instruction cycles alone do not prove the phase of a contended
MREQ. Fuse remains reference-only (GPL source was not copied). ZX Fusion's +3
model is MREQ-only, so internal cycles and I/O advance phase without
receiving a WAIT delay. Exact host assertions now cover indexed register
stores and DDCB/FDCB BIT/modify operations. This found and fixed an ordering
error in `LD (IX/IY+d),r` (displacement MREQ was late by 5T), plus a one-T
early operand MREQ and missing read-cycle T-state in DDCB/FDCB. The +3 raster
VM mode passes 5/5 captures using an extended +3 snapshot. All current
`bus_idle()` call sites are mapped in [ULA_BUS_PHASES.md](ULA_BUS_PHASES.md)
and the full current inventory now has corresponding host assertions.

The full `bus_idle()` inventory then exposed two additional local timing
errors. `BIT (HL)` had a 12T architectural total but advanced `bus_cyc` only
11T. Block I/O had been modeled as a 4T I/O phase plus four extra idle T-states
before the RAM write. The official manual specifies block I/O as 16T
`4,5,3,4`; the core now asserts input port/RAM MREQ at T=9/T=12 and output
RAM/port MREQ at T=9/T=12. Exact tests cover both directions and all repeat
forms, plus NMI and IM0/1/2 stack/vector MREQs. These fixes and test evidence
are recorded in [ULA_BUS_PHASES.md](ULA_BUS_PHASES.md).

- [Zilog Z80 CPU User Manual](https://www.robkalmeijer.nl/techniek/electronica/datasheets/z/z80_cpu.pdf)
- [Official Zilog Z80 CPU User Manual (UM008011)](https://www.zilog.com/docs/z80/um0080.pdf)
- [Fuse Spectrum timing implementation](https://github.com/fuse-emulator/fuse/blob/master/spectrum.c)
- [Cycle-level Z80 instruction timing](https://floooh.github.io/2021/12/06/z80-instruction-timing.html)
- [+3 contention reference](https://sinclair.wiki.zxnet.co.uk/wiki/Contended_I/O)

## Later operating-system work

- [lwIP](https://github.com/lwip-tcpip/lwip) — BSD-licensed TCP/IP stack. It
  may replace or extend the current narrow guest network stack after its
  device and buffer APIs are stable.
- [lwext4](https://github.com/gkostka/lwext4) — small ext2/3/4 library, but
  its upstream README identifies GPLv2 files (`ext4_xattr.c`,
  `ext4_extents.c`). Importing the complete library would change the
  combined project's license obligations; inspect individual files before
  considering it for ZX Fusion's MIT-licensed build.
