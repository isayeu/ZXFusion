#!/usr/bin/env python3
"""Read the ZX Fusion QEMU VM's loopback-only TCP status endpoint."""

import argparse
import socket
import sys


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--udp", action="store_true", help="use the legacy UDP status query")
    args = parser.parse_args()
    address = ("127.0.0.1", 2307)
    try:
        if args.udp:
            with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as client:
                client.settimeout(3.0)
                client.sendto(b"STATUS", address)
                response, _peer = client.recvfrom(256)
        else:
            with socket.create_connection(address, timeout=3.0) as client:
                client.settimeout(3.0)
                client.sendall(b"STATUS\n")
                chunks = []
                while True:
                    chunk = client.recv(256)
                    if not chunk:
                        break
                    chunks.append(chunk)
                response = b"".join(chunks)
    except (TimeoutError, ConnectionError, OSError):
        print("ZX Fusion status query failed; is the VM running?", file=sys.stderr)
        return 1
    print(response.decode("ascii", errors="replace").rstrip())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
