# Networking

## Current implementation

ZX Fusion currently targets QEMU's emulated Intel 82540EM (`e1000`) adapter.
The kernel finds it on PCI, configures bus mastering and MMIO, initializes
transmit and receive descriptor rings, and reads the adapter MAC address.
The QEMU launcher attaches it to QEMU user-mode networking.

The first IP configuration is fixed to QEMU's default user-mode network:
guest `10.0.2.15/24`, gateway `10.0.2.2`. The shell commands are:

```text
net
ping 10.0.2.2
```

`net` prints the E1000 MAC address. `ping` uses ARP to resolve the local target
or gateway and sends an IPv4 ICMP echo request. The current implementation does
not provide DHCP, DNS, or a general routing table. The TCP API supports one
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
`zx_yield()` cooperatively while waiting. `/USR/BIN/SSHD.ELF` is a temporary
TCP command-service placeholder on guest port 2322, started from any directory
by the `sshd` shell command; it does not implement the SSH protocol. The QEMU
launcher forwards it only to host
`127.0.0.1:2322`. It services up to four clients and prints every received text
request in the ZX Fusion terminal with a client number. Connect from the host
with `nc 127.0.0.1 2322` while the demo is running, then send one command per
line:

```text
HELP       list supported commands
PING       return PONG
STATUS     return ZXFUSION READY
ECHO text  return the text after ECHO
QUIT       return BYE and close this client
```

Run `python3 scripts/sshd-check.py` to send all five commands and check the
replies in one connection. The guest terminal shows the same requests as they
arrive.

Commands are matched without regard to case. The service deliberately accepts
only this small command set; it does not execute shell commands. Non-text and
overlong requests receive an error. Press `Q` or Escape in the guest to stop the
service. A peer FIN reports EOF for receive, while the app may still send
queued response data on that connection before it closes its own side.

When a user app owns the CPU, the kernel's idle shell loop is not running. A
cooperative app can call `zx_net_poll()` to process up to four queued frames;
`zx_yield()` does the same before switching tasks. The E1000 remains polled,
so a CPU-bound app that neither calls these functions nor makes other syscalls
can delay network service.

## SSH roadmap

OpenSSH is not a drop-in executable for this kernel: ZX Fusion does not yet have
a production TCP/IP stack, POSIX process model, libc, or file descriptors.
The current TCP slice supports four simultaneous clients, advertises its real
receive-buffer space, applies backpressure when a queue is full, enforces the
peer's advertised send window, and allows responses after a peer half-closes
its send direction. Application close now uses a bounded FIN handshake and
TIME_WAIT. Sequence-aware window updates are implemented; the next network
blocks are retransmission backoff and congestion control, then a user-space runtime
suitable for an SSH server. The crypto work now includes SHA-256/HMAC, HMAC-DRBG,
SSH packet framing and KEXINIT parsing, X25519, `curve25519-sha256` exchange-hash
construction, and RFC 4253 key expansion in `src/user/crypto/`. The `mpint`
conversion follows RFC 8731's network-byte-order interpretation of X25519's
shared-secret bytes. `make crypto` builds these freestanding objects; these
primitives are not yet linked into a network application. Host-key signing and
verification, cipher implementation and activation, user authentication,
persistent secure host-key storage, and the SSH server state machine remain
unfinished. Any QEMU host forwarding should bind to `127.0.0.1` by default,
rather than exposing an unfinished service to the LAN.

The kernel also exposes `zx_random()` (syscall 52). It checks the CPUID RDRAND
feature bit and obtains each 64-bit word directly from RDRAND, retrying at most
ten times. The request is bounded to 256 bytes and is copied to the application
only after the whole request succeeds; unsupported hardware or repeated
instruction failure returns an error, never a time-based fallback. This is a
hardware entropy source for the next SSH work, not a complete SSH key
management or host-key persistence design.

`src/user/crypto/hmac_drbg.c` adds an application-side HMAC-DRBG using the
SHA-256/HMAC primitives. `zx_hmac_drbg_init()` seeds it through `zx_random()`,
and `zx_hmac_drbg_generate()` limits each request to 64 KiB and reseeds from
the OS after 1 MiB of output. Seed-material entry points support reproducible
algorithm checks. Build the freestanding crypto objects with `make crypto`;
the random generator is not linked into the system image until an application
consumes it.

`src/user/crypto/ssh_packet.c` adds RFC 4253 binary packet framing and the
`hmac-sha2-256` MAC from RFC 6668. It applies SSH length and padding fields,
aligns packets to at least eight bytes, obtains padding from HMAC-DRBG, and
authenticates `sequence_number || packet` before exposing decoded payload.
The clear framing entry points cover the initial exchange before NEWKEYS;
MAC-protected framing is available after a caller has negotiated and derived a
key. Packets are bounded to 32 KiB of payload and 35,000 bytes total.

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
RFC 8731. These components are compiled by `make crypto` and are not yet linked
into the system image or a network app. They do not yet sign or verify the
exchange hash, encrypt packets, or authenticate users.

The E1000 driver currently polls its rings synchronously; interrupt-driven
network I/O and additional NIC models are also future work.
