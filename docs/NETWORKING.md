# Networking

## Current implementation

ZX Fusion currently targets QEMU's emulated Intel 82540EM (`e1000`) adapter.
The kernel finds it on PCI, configures bus mastering and MMIO, initializes
transmit and receive descriptor rings, and reads the adapter MAC address.
The QEMU launcher attaches it to QEMU user-mode networking.
Networking is part of the modern general-purpose OS track; DHCP/routing,
production TCP reliability and interrupt-driven NIC support are on the roadmap.

The first IP configuration is fixed to QEMU's default user-mode network:
guest `10.0.2.15/24`, gateway `10.0.2.2`. The shell commands are:

```text
net
ping 10.0.2.2
```

`net` prints the E1000 MAC address. `ping` uses ARP to resolve the local target
or gateway and sends an IPv4 ICMP echo request. The SSH shell exposes the same
connectivity check as `ping A.B.C.D` and reports the reply time in milliseconds. The current implementation does
not provide DHCP or a general routing table. A basic IPv4 DNS resolver is
available for SSH forwarding. The TCP API supports one
listener with up to four simultaneous clients and bounded nonblocking I/O.

For screenshot-free, read-only VM diagnostics, the launcher forwards TCP and
UDP port 2307 from `127.0.0.1` on the host to the guest. The TCP listener
supports one client and one request per connection: send `STATUS` followed by a
newline, and the guest returns its readiness, address, and uptime counter,
then closes the connection. Use `python3 scripts/net-status.py`; `--udp`
selects the older UDP query. This narrow listener is not a general TCP stack or
socket API, and it accepts no remote commands. IPv4 and TCP checksums are
validated; an incomplete handshake retries SYN-ACK and expires, and an idle
established connection is reclaimed. Forwarding remains bound to host loopback.

`zx_tcp_listen` plus the handle-based `zx_tcp_accept_connection`,
`zx_tcp_receive_connection`, `zx_tcp_send_connection`, and
`zx_tcp_close_connection` calls expose the user-app TCP API. One listener can
accept up to four simultaneous clients. Each connection has 1024 bytes of
queued receive data and one unacknowledged transmit segment of up to 512 bytes.
The TCP advertised window follows each connection's free receive-buffer space;
when an app drains data, the kernel sends a window update so that peer can
resume. Incoming peer-window updates use the TCP SND.WL1/SND.WL2 sequence and
acknowledgment ordering, so delayed segments cannot roll the advertised window
backward; acknowledgments beyond data sent are ignored. Outbound data is bounded
by the most recently accepted peer window,
and a send may complete partially or return zero while the peer window is
closed. Incoming payload is acknowledged only after it has been queued, and
pure ACK packets do not trigger another ACK. App close requests now send FIN
after outstanding data is acknowledged, retry FIN|ACK on timeout, and retain a
completed connection in TIME_WAIT for two seconds. If an owning app exits or a
connection expires, the kernel sends RST|ACK and releases its slot. Established
connections idle for ten minutes are reclaimed. The original single-connection
calls remain available for older applications. Apps must call `zx_net_poll()` or
`zx_yield()` cooperatively while waiting. `/USR/BIN/SSHD.ELF` runs as a
background user process on guest port 2322 and starts automatically when the
disk is ready. The kernel time-slices it with the local shell's idle context, so
SSH does not consume local keyboard input. Use `sshd status`, `sshd stop`,
`sshd start`, or `sshd restart` in the local shell. SSHD supports SSH-2.0 with
`curve25519-sha256` and its `@libssh.org` alias, Ed25519 host keys,
`chacha20-poly1305@openssh.com`, `aes128-ctr`, `aes192-ctr`, and
`aes256-ctr`, plus
`hmac-sha2-256`, `hmac-sha2-512`, and the OpenSSH encrypt-then-MAC variants;
the persistent host seed is stored in
`/ETC/SSH/HOSTKEY`.
ChaCha20-Poly1305 packet primitives, short control packets, and the 64-byte
SSH key expansion are vector-tested. Live OpenSSH checks exercise strict-KEX
rekey at 16 KiB with both ChaCha20-Poly1305 and AES-256-CTR/HMAC-SHA-512.
Only `SSHD.ELF` can retrieve the private seed through the kernel syscall. The
password for account `zx` is stored in `/ETC/SSH/PASSWORD`; a fresh image uses
the development password `zx`. To change it when rebuilding, run
`ZXFUSION_SSH_PASSWORD='your-password' make image`. Image rebuilds preserve an
existing host key and password when that variable is omitted.

Up to 16 Ed25519 public keys can authenticate account `zx`. Set
`ZXFUSION_SSH_PUBLIC_KEYS` to newline-separated OpenSSH `.pub` lines when
rebuilding the image. `ZXFUSION_SSH_PUBLIC_KEY` remains supported for a single
key. The image stores raw 32-byte keys consecutively in `/ETC/SSH/AUTHKEYS`;
existing keys are preserved when both variables are omitted. Older images with
`/ETC/SSH/AUTHKEY` continue to work as a one-key fallback.

Password, keyboard-interactive and Ed25519 public-key authentication are
implemented over encrypted transport. SSHD supports the `ssh-userauth` service,
session channels, `pty-req`, `window-change`, `shell`, `exec`, extension info,
and orderly disconnects. The initial exchange advertises Ed25519 through
`server-sig-algs`. Channel data observes peer windows and maximum packet
sizes and handles window adjustments. The PTY reads terminal echo,
canonical-input, and signal modes; it supports character echo, Backspace,
Ctrl+C, and Ctrl+D. Resize requests are accepted, though the ZX text console
still has a fixed layout. The account `zx` has administrator access to the
filesystem through SSH shell and SFTP. Its initial working directory is
`/HOME`; `cd /` exposes the full system tree. The shell provides `help`,
`clear`, `pwd`, `ls`, `cd`, `cat`, `mkdir`, `rm`, `cp`, `mv`, `df`, `hostname`,
`uptime`, `basic`, `run`, `ping`, `env`, `status`, `echo`, and `exit`. ELF
applications in `/USR/BIN` can also be started by name (for example, `HELLO` or
`BASIC`) or by path, with interactive text I/O attached to the SSH channel;
application arguments are not supported yet. `cat` is limited
to text files up to 1400 bytes; SFTP handles larger files and binary transfers.
The kernel continues to protect the SSH private host key and password from file
reads. `basic` and `run ELF` start native processes attached to a kernel-managed SSH
PTY, so text input/output, line editing, Ctrl+C, and Ctrl+D travel through the
SSH channel. ANSI clear-screen and cursor-editing sequences are used for text
apps. ZX bitmap graphics and ZXFM's full-screen drawing API are not streamed to
a text terminal; those calls fail for PTY-attached apps instead of changing the
local VM display. Arbitrary POSIX commands and pipelines are not implemented.
The kernel currently has four process slots, one occupied by SSHD while it is
running, so at most three children can run alongside it. The server supports
up to four simultaneous clients. The QEMU
launcher forwards to host `127.0.0.1:2322` by default; host ports can be
overridden with `ZXFUSION_SSH_HOST_PORT` and `ZXFUSION_NET_HOST_PORT`.
OpenSSH checks can be run with:

```sh
python3 scripts/sshd-check.py
```

When the image contains an authorized key, also pass its private key to verify
public-key login:

```sh
python3 scripts/sshd-check.py --identity ~/.ssh/id_ed25519
```

If the default host ports are already in use, `ZXFUSION_SSH_HOST_PORT` and
`ZXFUSION_NET_HOST_PORT` select alternate loopback-only ports for the QEMU
forwarding rules.

The legacy text diagnostic protocol remains available on the same port for
`nc`-style probes. It accepts one command per line:

```text
HELP       list supported commands
PING       return PONG
STATUS     return ZXFUSION READY
ECHO text  return the text after ECHO
QUIT       return BYE and close this client
```

SSHD protocol milestones are persisted in `/VAR/LOG/SSHD.LOG` (the newest
roughly 4 KiB are retained); each line begins with uptime in PIT ticks. SSHD
messages are no longer printed over the local console. View the log with
`cat /VAR/LOG/SSHD.LOG`. Diagnostic commands are matched without regard to
case. Non-text and overlong
requests receive an error. Stop the service from the local shell with `sshd stop`.
A peer FIN reports EOF for receive, while the app may still send queued
response data before closing its side.

When a user app owns the CPU, the kernel's idle shell loop is not running. A
cooperative app can call `zx_net_poll()` to process up to four queued frames;
`zx_yield()` does the same before switching tasks. The E1000 remains polled,
so a CPU-bound app that neither calls these functions nor makes other syscalls
can delay network service.

## SSH roadmap

OpenSSH is not a drop-in executable for this kernel: ZX Fusion does not yet have
a POSIX process model, libc, or file descriptors. The `sshd` app implements the
SSH transport and a small channel shell directly over the kernel TCP API. The
TCP stack is still an early implementation: it supports four simultaneous
clients, outbound connects, backpressure, peer windows, half-close, and TIME_WAIT,
but still needs production retransmission and congestion control. SSH crypto includes
SHA-256/SHA-512, HMAC, HMAC-DRBG, AES-128/192/256-CTR, ChaCha20-Poly1305,
authenticated packet framing,
KEXINIT negotiation, X25519, Ed25519 signing, exchange-hash construction, and
RFC 4253 key expansion. Initial transport encryption, password/public-key
authentication, PTY sessions, keepalives, and client-initiated rekey are
verified with OpenSSH. Strict KEX is negotiated with compatible clients;
unexpected messages during key exchange close the connection, and packet
sequence numbers reset after `NEWKEYS`, including rekeys. `sshd-check.py`
checks the Strict KEX markers and forces a 16 KiB rekey before sending a shell
command under the new keys. The server initiates rekey after one hour on
authenticated sessions. The X25519 shared-secret `mpint` conversion follows
RFC 8731. `make test-crypto`
checks primitive vectors; `make test-sshd` checks SSHD protocol framing;
`python3 scripts/sshd-check.py` runs live OpenSSH checks.

SSH `exec` requests return only the command's output and an `exit-status`; an
unknown command returns 127. The interactive shell keeps its own banner and
prompt.

Current SSH limitations: the only account is `zx`; the shell supports a fixed
set of ZX Fusion commands rather than POSIX shell syntax; ELF applications do
not yet receive command-line arguments. Each SSH transport supports up to four
simultaneous channels with isolated session and SFTP state. The kernel maps a
4 MiB user region from 8 to 12 MiB and reserves the top 32 KiB for the user
stack; SSHD's larger per-channel state fits below that stack. OpenSSH local `-L`
forwarding supports `direct-tcpip` channels and IPv4 address literals as the
target. SSH `-L` resolves IPv4 hostnames through the guest DNS resolver as well
as accepting address literals. The current QEMU network uses DNS at
10.0.2.3. Remote `-R` forwarding supports up to seven guest TCP ports per SSHD
process through `tcpip-forward`, `cancel-tcpip-forward`, and `forwarded-tcpip`,
including port-zero allocation from the guest's dynamic range 30000–39999.
Agent forwarding is not implemented. The current network stack has one guest interface, so accepted
remote-forward listeners are reachable on that interface regardless of the
requested bind-address spelling. The QEMU launcher maps host loopback port
24443 to guest port 24443 and 24444 to guest port 30000 for the fixed-port and
port-zero remote-forward integration tests; change the host sides with
`ZXFUSION_SSH_REMOTE_HOST_PORT` and `ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT`. The integration
check keeps three PTY channels open while a
fourth OpenSSH ControlMaster channel runs an `exec` command, and verifies a 4 KiB
bidirectional TCP echo through `ssh -L`, including encrypted-output backpressure.
It also verifies bidirectional data through `ssh -R` and an incoming
`forwarded-tcpip` channel. To test outbound DNS and hostname forwarding to an
HTTP endpoint, pass `--dns-forward-host example.com` (and optionally
`--dns-forward-port`).
SFTP v3 supports path resolution,
metadata, directory listing, downloads, uploads, file/directory removal,
directory creation, and rename across the system filesystem. The `zx` SSH
account is an administrator; only the root directory itself cannot be replaced
or removed, and the SSH host key and login password remain protected from file
reads. File content is read, written and measured through kernel `zx_file_*`
handles, so transfers are not limited to 32 KiB; SFTP packets are reassembled up
to 64 KiB. `FSETSTAT` size changes above 32 KiB are not supported yet. Metadata
is applied on handle close. OpenSSH's current `scp` client is verified in its
default SFTP mode, including `scp -p` metadata preservation. The legacy SCP
protocol selected by `scp -O` and additional algorithm families are not
implemented. OpenSSH tests
force ChaCha20-Poly1305 and AES-128/192/256-CTR sessions with standard and
encrypt-then-MAC SHA-2 tags; ChaCha20-Poly1305 and AES-256 are also forced
through client-initiated rekey.
Sessions use Curve25519 and Ed25519. Public-key authentication accepts up to
16 configured Ed25519 keys.
SSH ignore/debug messages are parsed, and unsupported global requests (including
OpenSSH keepalives) receive a protocol-level failure reply without dropping the
session.
The host key seed is protected from ordinary app reads by a dedicated kernel
call, but there is no user/account permission system yet. Keep the QEMU host
forward bound to `127.0.0.1` while these system and network layers are still
evolving.

The kernel also exposes `zx_random()` (syscall 52). It checks the CPUID RDRAND
feature bit and obtains each 64-bit word directly from RDRAND, retrying at most
ten times. The request is bounded to 256 bytes and is copied to the application
only after the whole request succeeds; unsupported hardware or repeated
instruction failure returns an error, never a time-based fallback. This is a
hardware entropy source used for SSH ephemeral material and first-boot host-key
creation. The kernel persists the host seed and exposes it only to SSHD.

`src/user/crypto/hmac_drbg.c` adds an application-side HMAC-DRBG using the
SHA-256/HMAC primitives. `zx_hmac_drbg_init()` seeds it through `zx_random()`,
and `zx_hmac_drbg_generate()` limits each request to 64 KiB and reseeds from
the OS after 1 MiB of output. Seed-material entry points support reproducible
algorithm checks. Build the freestanding crypto objects with `make crypto`.
The SSHD app uses this DRBG for SSH packet padding, ephemeral Curve25519 keys,
and cryptographic session setup.

`src/user/crypto/ssh_packet.c` adds RFC 4253 binary packet framing and the
`hmac-sha2-256` and `hmac-sha2-512` MACs, including OpenSSH's encrypt-then-MAC
variants. It applies SSH length and padding fields,
aligns packets to at least eight bytes, obtains padding from HMAC-DRBG, and
authenticates `sequence_number || packet` before exposing decoded payload.
The clear framing entry points cover the initial exchange before NEWKEYS;
MAC-protected framing is available after a caller has negotiated and derived a
key. Packets are bounded to 32 KiB of payload and 35,000 bytes total;
SFTP messages may be reassembled across several such packets up to 64 KiB.

`src/user/crypto/ssh_transport.c` parses CRLF-terminated SSH identification
lines and encodes/decodes `SSH_MSG_KEXINIT`. The parser handles bounded server
banner lines and validates all ten algorithm/language name-lists, the cookie,
the guess flag, and the reserved field. Its negotiation helper chooses each
required common algorithm in client preference order and reports when the
peer's optimistic first choice must be discarded. The selected key exchange
must still verify that the host-key type supports its required operation.
`src/user/crypto/x25519.c` implements X25519 and rejects an all-zero shared
secret. `src/user/crypto/ssh_kex.c` generates ephemeral Curve25519 keys using
HMAC-DRBG, computes the `curve25519-sha256` exchange hash, and derives the six
RFC 4253 transport key streams. The shared-secret `mpint` encoding follows
RFC 8731. These components are linked into SSHD and exercised by the live
OpenSSH check. `ed25519.c` implements RFC 8032 signing from a 32-byte seed; the
kernel supplies the persistent seed to SSHD through a restricted syscall.

`src/user/crypto/sha512.c` supplies incremental SHA-512 with a 128-bit message
length counter and clears its working context after finalization. `make
test-crypto` checks the empty and `abc` known-answer vectors, streamed updates,
and the padding transition around a 128-byte block boundary. It is also used by
the Ed25519 host-key signing path.

The E1000 driver currently polls its rings synchronously; interrupt-driven
network I/O and additional NIC models are also future work.
