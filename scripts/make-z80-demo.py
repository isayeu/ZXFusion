#!/usr/bin/env python3
"""Generate 48K SNA, Z80 and CODE TAP demos with ROM-independent Z80 code."""

from pathlib import Path

RAM_START = 0x4000
CODE_START = 0x8000
STACK = 0xFFFC
ram = bytearray(49152)
ram[0x1800:0x1B00] = bytes([0x07]) * 768

code = bytearray(
    [
        0xF3,              # DI
        0x3E, 0x02,        # LD A,2
        0xD3, 0xFE,        # OUT (FE),A: red border
        0x21, 0x00, 0x40,  # LD HL,4000
        0x36, 0xAA,        # LD (HL),AA
        0x11, 0x01, 0x40,  # LD DE,4001
        0x01, 0xFF, 0x17,  # LD BC,17FF
        0xED, 0xB0,        # LDIR: fill bitmap
        0x21, 0x00, 0x58,  # LD HL,5800
        0x36, 0x4F,        # LD (HL),4F: bright white on blue
        0x11, 0x01, 0x58,  # LD DE,5801
        0x01, 0xFF, 0x02,  # LD BC,02FF
        0xED, 0xB0,        # LDIR: fill attributes
    ]
)
idle = CODE_START + len(code)
code.extend([0xC3, idle & 0xFF, idle >> 8])  # JP idle
ram[CODE_START - RAM_START : CODE_START - RAM_START + len(code)] = code
ram[STACK - RAM_START : STACK - RAM_START + 2] = CODE_START.to_bytes(2, "little")

header = bytearray(27)
header[23:25] = STACK.to_bytes(2, "little")
header[25] = 1  # IM 1, interrupts disabled
snapshot = header + ram
assert len(snapshot) == 49179
vdisk = Path(__file__).resolve().parents[1] / "vdisk"
vdisk.joinpath("Z80DEMO.SNA").write_bytes(snapshot)
# A standalone 256x192 screen dump: 6144 bitmap bytes and 768 attributes.
vdisk.joinpath("Z80DEMO.SCR").write_bytes(bytes([0xAA]) * 6144 + bytes([0x4F]) * 768)


def z80_rle(data: bytes) -> bytes:
    result = bytearray()
    at = 0
    while at < len(data):
        count = 1
        while at + count < len(data) and data[at + count] == data[at] and count < 255:
            count += 1
        if count >= 5 or (data[at] == 0xED and count >= 2):
            result.extend((0xED, 0xED, count, data[at]))
        else:
            result.extend(data[at:at + count])
        at += count
    return bytes(result)


z80_header = bytearray(30)
z80_header[6:8] = CODE_START.to_bytes(2, "little")
z80_header[8:10] = STACK.to_bytes(2, "little")
z80_header[12] = (2 << 1) | 0x20  # Red border, compressed v1 RAM
z80_header[29] = 1               # Interrupt mode 1
vdisk.joinpath("Z80DEMO.Z80").write_bytes(
    z80_header + z80_rle(ram) + b"\x00\xED\xED\x00"
)

# Version 3 uses three 16K pages: compressed screen/upper page and a raw
# middle page. This also exercises the extended-header and raw-page paths.
z80_v3 = bytearray(z80_header)
z80_v3[6:8] = b"\0\0"
z80_v3[12] = 2 << 1
extra = bytearray(54)
extra[0:2] = CODE_START.to_bytes(2, "little")
extra[23:25] = (17472 - 1).to_bytes(2, "little")  # First T-state of frame.
extra[25] = 3
v3 = bytearray(z80_v3 + len(extra).to_bytes(2, "little") + extra)
for page, content, compressed in (
    (8, ram[:16384], True),
    (4, ram[16384:32768], False),
    (5, ram[32768:], True),
):
    block = z80_rle(content) if compressed else bytes(content)
    v3.extend((len(block) if compressed else 0xFFFF).to_bytes(2, "little"))
    v3.append(page)
    v3.extend(block)
vdisk.joinpath("Z80V3.Z80").write_bytes(v3)


def tap_record(payload: bytes) -> bytes:
    checksum = 0
    for byte in payload:
        checksum ^= byte
    data = payload + bytes([checksum])
    return len(data).to_bytes(2, "little") + data


tap_header = (
    bytes([0, 3]) + b"Z80DEMO   " + len(code).to_bytes(2, "little")
    + CODE_START.to_bytes(2, "little") + b"\x00\x80"
)
assert len(tap_header) == 18
tap = tap_record(tap_header) + tap_record(bytes([0xFF]) + code)
vdisk.joinpath("Z80DEMO.TAP").write_bytes(tap)
