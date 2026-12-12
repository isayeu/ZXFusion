# Changelog

This file records the major ZX Fusion development milestones. The dates mark
the state of the project snapshot, not a promise of release stability.

## 2026-12-12 — Development snapshot

- Organized the guest filesystem around Linux-like paths such as `/BOOT`,
  `/USR/BIN`, `/ETC`, `/HOME`, `/MNT`, `/TMP`, and `/VAR`, while keeping the
  FAT16 implementation and Spectrum compatibility goals.
- Expanded the kernel and native application model with isolated processes,
  round-robin scheduling, process creation, yield, and sleep calls.
- Added the QEMU E1000 network path, static IPv4 setup, ARP, ICMP diagnostics,
  and a bounded TCP API with a host-loopback status service.
- Added SSH groundwork: SHA-256/HMAC, HMAC-DRBG, SSH packet framing and
  negotiation parsing, X25519, Curve25519 exchange-hash construction, and
  transport key derivation. This is cryptographic groundwork only; a complete
  SSH server and SSH protocol support are not yet available.
- Renamed the text TCP command demo to the `sshd` system command and
  `/USR/BIN/SSHD.ELF`. It remains an explicitly labeled placeholder on port
  2322 and does not implement SSH.
- Continued ZX Spectrum BASIC compatibility, including PRINT formatting and
  control codes, arrays, strings, graphics, sound, and bundled sample programs.
- Expanded ZXFM with two-panel navigation and file operations, and documented
  system layout, BASIC compatibility, application APIs, and networking.
