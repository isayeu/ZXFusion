# Changelog

This file records the major ZX Fusion development milestones. The dates mark
the state of the project snapshot, not a promise of release stability.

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
