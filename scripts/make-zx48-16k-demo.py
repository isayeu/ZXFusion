#!/usr/bin/env python3
"""Create a 16K .Z80 diagnostic snapshot.

The image sets Spectaculator's hardware-modifier bit 7. Its program reads
0x8000: a 16K machine has no upper RAM and must read 0xFF, while a 48K machine
would read page 4 (all zeros) and fail. The border is green on success and red
on failure. This is a project-owned memory-map diagnostic, not a game fixture.
"""

from __future__ import annotations

import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "vdisk" / "ZX16K.Z80"


def put_word(data: bytearray, offset: int, value: int) -> None:
    data[offset] = value & 0xff
    data[offset + 1] = (value >> 8) & 0xff


def make_snapshot() -> bytes:
    page_size = 16384
    header_size = 32 + 54
    page = bytearray(page_size)
    program = bytes([
        0x3a, 0x00, 0x80,  # LD A,(0x8000)
        0xfe, 0xff,        # CP 0xFF
        0x20, 0x04,        # JR NZ,fail
        0x3e, 0x04,        # LD A,4 (green border)
        0x18, 0x02,        # JR done
        0x3e, 0x02,        # fail: LD A,2 (red border)
        0xd3, 0xfe,        # done: OUT (0xFE),A
        0x76,              # HALT
    ])
    page[0x2000:0x2000 + len(program)] = program

    header = bytearray(header_size)
    put_word(header, 8, 0x7ffe)  # SP
    header[29] = 1               # IM 1
    put_word(header, 30, 54)     # version-3 extension
    put_word(header, 32, 0x6000) # extended PC
    header[34] = 0               # 48K base hardware
    header[37] = 0x81            # bit 7: hardware modifier to 16K
    put_word(header, 55, 17471)  # quarter-frame counter
    header[57] = 3               # frame phase -> cycle 0

    # The standard 48K page set is 8 (0x4000-0x7FFF), 4 (0x8000-0xBFFF),
    # and 5 (0xC000-0xFFFF). The upper two pages are deliberately zero:
    # a 16K model must not read them.
    data = bytearray(header)
    data += b"\xff\xff\x08" + page
    data += b"\xff\xff\x04" + bytes(page_size)
    data += b"\xff\xff\x05" + bytes(page_size)
    return bytes(data)


def main() -> None:
    data = make_snapshot()
    OUTPUT.write_bytes(data)
    print(f"wrote {OUTPUT.relative_to(ROOT)} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
