# External code and reference projects

This shortlist was reviewed on 2026-12-16 for the ZX Spectrum compatibility
runtime and later system work. Before importing code, pin a source revision,
keep its copyright/license text, and distinguish emulator code from ROM images
and game data, which can have separate distribution terms.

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
