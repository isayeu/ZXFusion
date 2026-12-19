# Changelog

This file records the major ZX Fusion development milestones. The dates mark
the state of the project snapshot, not a promise of release stability.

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
- Expanded ZXFM with two-panel navigation and file operations, and documented
  system layout, BASIC compatibility, application APIs, and networking.
