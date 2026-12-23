#!/usr/bin/env python3
"""Generate a tiny BASIC TAP/TZX pair for ZX48 pulse loading.

The program is ``10 BORDER 2``.  The header uses the Spectrum no-autostart
value, so the file both proves that loading completed (normal border) and
that RUN executes the loaded program (red border).  Both files are
project-owned fixtures used to exercise the opt-in PULSE and TZX waveform
paths and the EAR bit delivered by the runtime.
"""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VDISK = ROOT / "vdisk"


def checksum(data: bytes) -> int:
    value = 0
    for byte in data:
        value ^= byte
    return value


def tap_block(payload: bytes) -> bytes:
    return len(payload).to_bytes(2, "little") + payload


def main() -> None:
    # Tokenized Spectrum BASIC: 10 BORDER 2, then the empty program marker.
    # The number keeps the ASCII spelling followed by 0x0E and the 5-byte
    # integral representation (2 = 00 00 02 00 00), as the ROM's parser
    # uses the hidden value during execution.
    program = bytes([
        0x00, 0x0A, 0x09, 0x00,
        0xE7, 0x32, 0x0E, 0x00, 0x00, 0x02, 0x00, 0x00, 0x0D,
        0x00, 0x00,
    ])
    header = bytearray([
        0x00, 0x00,                 # flag, BASIC program type
    ])
    header += b"PULSEBAS  "        # ten-byte tape name
    header += len(program).to_bytes(2, "little")
    header += (0x8000).to_bytes(2, "little")  # no autostart
    header += len(program).to_bytes(2, "little")
    payloads = [
        bytes(header) + bytes([checksum(header)]),
        bytes([0xFF]) + program + bytes([checksum(bytes([0xFF]) + program)]),
    ]

    tap = b"".join(tap_block(payload) for payload in payloads)
    (VDISK / "PULSEBAS.TAP").write_bytes(tap)

    tzx = bytearray(b"ZXTape!\x1a\x01\x14")
    for payload in payloads:
        tzx += bytes([0x10])         # standard-speed data block
        tzx += (1000).to_bytes(2, "little")
        tzx += len(payload).to_bytes(2, "little")
        tzx += payload
    (VDISK / "PULSEBAS.TZX").write_bytes(tzx)
    print(f"PULSEBAS.TAP: {len(tap)} bytes")
    print(f"PULSEBAS.TZX: {len(tzx)} bytes")


if __name__ == "__main__":
    main()
