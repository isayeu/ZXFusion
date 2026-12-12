# Changelog

This file records the major ZX Fusion development milestones. The dates mark
the state of the project snapshot, not a promise of release stability.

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
