#!/usr/bin/env python3
"""Generate ROM-independent ZX48 keyboard and Kempston input diagnostics.

INPUTJOY.SNA reads Kempston port 0x1F and writes a border colour for the
active direction/fire bit.  INPUTKEY.SNA reads the Spectrum QAOP+Space rows
directly and writes a border colour for the pressed key combination.  Both
programs loop with interrupts disabled and are intended for the deterministic
QMP input test in scripts/test-zx48-input-vm.py.
"""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VDISK = ROOT / "vdisk"
RAM_START = 0x4000
STACK = 0xFF00
TABLE_ADDRESS = 0x8100


def border_table() -> bytes:
    table = [6] * 32
    table[0] = 0
    table[1] = 1
    table[2] = 2
    table[4] = 3
    table[8] = 4
    table[16] = 5
    return bytes(table)


def joy_code() -> bytes:
    prefix = bytes([
        0xF3,                   # DI
        0xDB, 0x1F,             # IN A,(1Fh)
        0xE6, 0x1F,             # AND 1Fh
        0x21, 0x00, 0x81,       # LD HL,8100h
        0x6F,                   # LD L,A
        0x7E,                   # LD A,(HL)
        0xD3, 0xFE,             # OUT (FEh),A
    ])
    jump = 0x8001 - (0x8000 + len(prefix) + 2)
    assert -128 <= jump < 0
    return prefix + bytes([0x18, jump & 0xFF])


def key_code() -> bytes:
    code = bytearray([
        0xF3,                   # DI
        0x06, 0x00,             # LD B,0
    ])
    # Q: row 2, column 0 -> bit 0
    code += bytes([0x3E, 0xFB, 0xDB, 0xFE, 0x2F, 0xE6, 0x01,
                   0xB0, 0x47])
    # A: row 1, column 0 -> bit 1
    code += bytes([0x3E, 0xFD, 0xDB, 0xFE, 0x2F, 0xE6, 0x01,
                   0x87, 0xB0, 0x47])
    # P: row 5, column 0 -> bit 2
    code += bytes([0x3E, 0xDF, 0xDB, 0xFE, 0x2F, 0xE6, 0x01,
                   0x87, 0x87, 0xB0, 0x47])
    # O: row 5, column 1 -> bit 3
    code += bytes([0x3E, 0xDF, 0xDB, 0xFE, 0x2F, 0xE6, 0x02,
                   0x87, 0x87, 0xB0, 0x47])
    # Space: row 7, column 0 -> bit 4
    code += bytes([0x3E, 0x7F, 0xDB, 0xFE, 0x2F, 0xE6, 0x01,
                   0x87, 0x87, 0x87, 0x87, 0xB0, 0x47])
    code += bytes([
        0x21, 0x00, 0x81,       # LD HL,8100h
        0x68,                   # LD L,B
        0x7E,                   # LD A,(HL)
        0xD3, 0xFE,             # OUT (FEh),A
        0xC3, 0x01, 0x80,       # JP 8001h
    ])
    return bytes(code)


def snapshot(code: bytes, table: bytes) -> bytes:
    memory = bytearray(0x10000)
    memory[0x8000:0x8000 + len(code)] = code
    memory[TABLE_ADDRESS:TABLE_ADDRESS + len(table)] = table
    memory[STACK] = 0x00        # 48K SNA stores PC on the emulated stack.
    memory[STACK + 1] = 0x80
    header = bytearray(27)
    header[19] = 0              # interrupts disabled
    header[23:25] = STACK.to_bytes(2, "little")
    header[25] = 1
    header[26] = 0
    image = bytes(header) + bytes(memory[RAM_START:])
    assert len(image) == 49179
    return image


def main() -> None:
    table = border_table()
    fixtures = {
        "INPUTJOY.SNA": snapshot(joy_code(), table),
        "INPUTKEY.SNA": snapshot(key_code(), table),
    }
    for name, content in fixtures.items():
        VDISK.joinpath(name).write_bytes(content)
        print(f"{name}: {len(content)} bytes")


if __name__ == "__main__":
    main()
