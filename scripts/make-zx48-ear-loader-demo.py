#!/usr/bin/env python3
"""Generate a TAP/TZX with a small custom EAR loader.

The BASIC program uses the ROM to load a CODE block and then calls it.  The
Z80 routine bypasses ROM LD-BYTES and reads port 0xFE directly; it sets the
border blue when it starts and green after it has observed eight EAR edges
from the following tape block.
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


def integral(value: int) -> bytes:
    assert 0 <= value <= 65535
    return bytes([0x00, 0x00, value & 0xFF, (value >> 8) & 0xFF, 0x00])


def header(kind: int, name: bytes, length: int, field1: int,
           field2: int) -> bytes:
    data = bytes([0x00, kind]) + name.ljust(10) + length.to_bytes(2, "little")
    data += field1.to_bytes(2, "little") + field2.to_bytes(2, "little")
    return data + bytes([checksum(data)])


def data_block(data: bytes) -> bytes:
    payload = bytes([0xFF]) + data
    return payload + bytes([checksum(payload)])


def jr(code: bytearray, opcode: int, target: int) -> None:
    offset = target - (len(code) + 2)
    assert -128 <= offset < 128
    code += bytes([opcode, offset & 0xFF])


def loader_code() -> bytes:
    code = bytearray()
    code += bytes([0xF3])                   # DI
    code += bytes([0x3E, 0x01, 0xD3, 0xFE])  # LD A,1: OUT (FEh),A (blue)
    code += bytes([0xDB, 0xFE, 0xE6, 0x40, 0x4F])  # initial EAR level -> C
    code += bytes([0x06, 0x00])             # LD B,0: edge counter
    loop = len(code)
    code += bytes([0xDB, 0xFE, 0xE6, 0x40, 0xB9])  # IN A,(FEh); AND 40h; CP C
    jr(code, 0x28, loop)                    # JR Z,loop
    code += bytes([0x4F, 0x04, 0x78, 0xFE, 0x08])  # LD C,A; INC B; LD A,B; CP 8
    jr(code, 0x38, loop)                    # JR C,loop
    code += bytes([0x3E, 0x04, 0xD3, 0xFE])  # LD A,4: OUT (FEh),A (green)
    done = len(code)
    jr(code, 0x18, done)                    # JR done
    return bytes(code)


def main() -> None:
    # Tokenized BASIC:
    #   10 LOAD "" CODE
    #   20 RANDOMIZE USR 32768
    line10 = bytes([0xEF, 0x20, 0x22, 0x22, 0x20, 0xAF, 0x0D])
    number = b"32768" + bytes([0x0E]) + integral(32768)
    line20 = bytes([0xF9, 0x20, 0xC0, 0x20]) + number + bytes([0x0D])
    program = (b"\x00\x0A" + len(line10).to_bytes(2, "little") + line10 +
               b"\x00\x14" + len(line20).to_bytes(2, "little") + line20 +
               b"\x00\x00")

    code = loader_code()
    assert len(code) == 32
    payloads = [
        # Autostart line 10 chains the CODE load directly after the BASIC load,
        # before the following waveform block can pass.
        header(0x00, b"EARLOAD", len(program), 10, len(program)),
        data_block(program),
        header(0x03, b"EARCODE", len(code), 0x8000, 0x8000),
        data_block(code),
        data_block(bytes([0x55, 0xAA, 0x00, 0x00])),
    ]
    tap = b"".join(tap_block(payload) for payload in payloads)
    (VDISK / "EARLOAD.TAP").write_bytes(tap)

    tzx = bytearray(b"ZXTape!\x1a\x01\x14")
    for payload in payloads:
        tzx += bytes([0x10])
        tzx += (1000).to_bytes(2, "little")
        tzx += len(payload).to_bytes(2, "little")
        tzx += payload
    (VDISK / "EARLOAD.TZX").write_bytes(tzx)
    print(f"EARLOAD.TAP: {len(tap)} bytes, program={len(program)}, "
          f"loader={len(code)}")
    print(f"EARLOAD.TZX: {len(tzx)} bytes")


if __name__ == "__main__":
    main()
