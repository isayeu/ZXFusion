#!/usr/bin/env python3
"""Check the temporary SSHD placeholder's TCP command replies."""

import argparse
import socket
import sys


REQUESTS = b"HELP\nPING\nSTATUS\nECHO ZX Fusion\nQUIT\n"
EXPECTED = b"HELP PING STATUS ECHO QUIT\nPONG\nZXFUSION READY\nZX Fusion\nBYE\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1", help="forwarded host address")
    parser.add_argument("--port", type=int, default=2322, help="forwarded TCP port")
    parser.add_argument("--timeout", type=float, default=5.0, help="socket timeout in seconds")
    args = parser.parse_args()

    try:
        with socket.create_connection((args.host, args.port), timeout=args.timeout) as client:
            client.settimeout(args.timeout)
            client.sendall(REQUESTS)
            chunks = []
            while True:
                chunk = client.recv(256)
                if not chunk:
                    break
                chunks.append(chunk)
            response = b"".join(chunks)
    except (TimeoutError, ConnectionError, OSError) as exc:
        print(f"SSHD placeholder connection failed: {exc}", file=sys.stderr)
        return 1

    print("Sent:")
    print(REQUESTS.decode("ascii"), end="")
    print("Received:")
    print(response.decode("ascii", errors="replace"), end="")
    if response != EXPECTED:
        print("SSHD placeholder reply mismatch", file=sys.stderr)
        return 1
    print("SSHD placeholder command protocol OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
