# External code and reference projects

This shortlist was reviewed on 2026-12-16 for the ZX Spectrum compatibility
runtime and later system work. Before importing code, pin a source revision,
keep its copyright/license text, and distinguish emulator code from ROM images
and game data, which can have separate distribution terms.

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
  `z80doc`, `z80docflags`, and `z80flags` provide a repeatable CPU baseline.
  The current run passes `z80doc` and `z80docflags`; it reports missing ED
  opcode behavior and failures in `z80flags`, `z80full`, and `z80memptr`, so
  those failures are tracked as compatibility work rather than hidden by the
  build. Duplicate IM encodings, undefined ED NOP handling, and several
  documented X/Y flag paths are now implemented; strict undocumented behavior
  remains open.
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
  VFS/FAT16 implementation while Spectrum compatibility is the priority. A
  future filesystem port must preserve the project license and the existing
  direct-file TAP path.

### Not selected for implementation

- [dasPEG basic.das](https://daslang.io/tutorials/dasPEG/07_basic.das) was not
  used: it is a parser tutorial, not a Spectrum BASIC runtime component.
- [Baeldung CN](https://www.baeldung-cn.com) is a Java/Spring tutorial site and
  has no implementation role in the freestanding kernel.
- [speccy-bootcamp](https://github.com/alfishe/speccy-bootcamp) and
  [goose-os](https://github.com/UshakovSergeySergey/goose-os) remain
  unverified references in this review; no code or license claim is made from
  them.

### Current priority derived from this review

1. Complete the ED opcode and flags/memptr compatibility work identified by
   the MIT `z80test` fixtures.
2. Keep the host Z80 runner as a regression diagnostic and add it to the test
   checklist once all currently selected suites pass.
3. Then improve timing/AY behavior using a license-cleared chip reference.
4. Evaluate FAT32/ext4 and a fuller network stack only after the Spectrum
   runtime and SSHD remain stable.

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

Fuse remains an independent behavioral reference. See
[FUSE_REFERENCE.md](FUSE_REFERENCE.md) for its GPL and ROM-license boundary.

## Later operating-system work

- [lwIP](https://github.com/lwip-tcpip/lwip) — BSD-licensed TCP/IP stack. It
  may replace or extend the current narrow guest network stack after its
  device and buffer APIs are stable.
- [lwext4](https://github.com/gkostka/lwext4) — small ext2/3/4 library, but
  its upstream README identifies GPLv2 files (`ext4_xattr.c`,
  `ext4_extents.c`). Importing the complete library would change the
  combined project's license obligations; inspect individual files before
  considering it for ZX Fusion's MIT-licensed build.
