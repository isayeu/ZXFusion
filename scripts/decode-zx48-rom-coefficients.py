#!/usr/bin/env python3
"""Decode the compact series literals embedded in the ZX48 ROM.

The ROM's STK-DATA routine stores each coefficient as a lead byte followed by
one to four mantissa bytes.  The lead byte supplies the byte count and the
low-six-bit exponent; the expanded five-byte Spectrum float is what the
calculator actually rounds at each series step.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

SERIES = {
    "EXP": (0x36D6, 8),
    "LN": (0x3752, 12),
    "SIN": (0x37BF, 6),
    "ATN": (0x3803, 12),
}


def decode_literals(data: bytes, offset: int, count: int) -> list[bytes]:
    values: list[bytes] = []
    cursor = offset
    for _ in range(count):
        first = data[cursor]
        cursor += 1
        mantissa_count = (first >> 6) + 1
        exponent = first & 0x3F
        if exponent == 0:
            exponent = data[cursor]
            cursor += 1
        expanded_exponent = (exponent + 0x50) & 0xFF
        mantissa = data[cursor:cursor + mantissa_count]
        cursor += mantissa_count
        values.append(bytes([expanded_exponent]) + mantissa +
                      bytes(4 - mantissa_count))
    return values


def spectrum_to_q16(value: bytes) -> int:
    if value[0] == 0:
        number = int.from_bytes(value[1:3], "little", signed=True)
        return number * 65536
    mantissa = (0x80000000 | ((value[1] & 0x7F) << 24) |
                (value[2] << 16) | (value[3] << 8) | value[4])
    shift = value[0] - 144
    result = mantissa << shift if shift >= 0 else mantissa >> -shift
    return -result if value[1] & 0x80 else result


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("rom", type=Path)
    parser.add_argument("-o", "--output", type=Path)
    args = parser.parse_args()
    rom = args.rom.read_bytes()
    if len(rom) < 0x4000:
        raise SystemExit("ZX48 ROM must be at least 16 KiB")
    result = {"format": "ZX48 compact STK-DATA", "rom_size": len(rom),
              "series": {}}
    for name, (address, count) in SERIES.items():
        expanded = decode_literals(rom, address, count)
        result["series"][name] = {
            "address": f"0x{address:04X}",
            "count": count,
            "expanded": [item.hex().upper() for item in expanded],
            "q16": [spectrum_to_q16(item) for item in expanded],
        }
    encoded = json.dumps(result, indent=2, sort_keys=True) + "\n"
    if args.output:
        args.output.write_text(encoded, encoding="utf-8")
    else:
        print(encoded, end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
