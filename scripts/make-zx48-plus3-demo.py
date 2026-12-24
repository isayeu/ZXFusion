#!/usr/bin/env python3
"""Generate a project-owned 64 KiB +3 paging diagnostic ROM.

The ROM boots in the normal +2A/+3 map, checks ROM bank selection through the
two paging ports, switches into special all-RAM mode and verifies the four
bank slots, then sets the border green on success and red on failure.
"""

from __future__ import annotations

import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[1]


class Assembler:
    def __init__(self, origin: int) -> None:
        self.origin = origin
        self.data = bytearray()
        self.labels: dict[str, int] = {}
        self.patches: list[tuple[int, str]] = []

    def emit(self, *values: int) -> None:
        self.data.extend(values)

    def label(self, name: str) -> None:
        self.labels[name] = self.origin + len(self.data)

    def jp(self, name: str, condition: bool = False) -> None:
        self.emit(0xC2 if condition else 0xC3)
        self.patches.append((len(self.data), name))
        self.emit(0, 0)

    def set_port(self, port: int, value: int) -> None:
        self.emit(0x3E, value, 0x01, port & 0xFF, (port >> 8) & 0xFF,
                  0xED, 0x79)

    def check_byte(self, address: int, expected: int) -> None:
        self.emit(0x3A, address & 0xFF, (address >> 8) & 0xFF)
        self.emit(0xFE, expected)
        self.jp("fail", True)

    def finish(self) -> bytes:
        for offset, name in self.patches:
            if name not in self.labels:
                raise KeyError(name)
            target = self.labels[name]
            self.data[offset:offset + 2] = target.to_bytes(2, "little")
        return bytes(self.data)


def build_routine() -> bytes:
    asm = Assembler(0x4000)

    # Normal mode: all four ROM banks must be selectable independently.
    for port7ffd, port1ffd, expected in (
        (0x00, 0x00, 0x10),
        (0x10, 0x00, 0x11),
        (0x00, 0x04, 0x12),
        (0x10, 0x04, 0x13),
    ):
        asm.set_port(0x1FFD, port1ffd)
        asm.set_port(0x7FFD, port7ffd)
        asm.check_byte(0x0100, expected)

    # Special mode configuration 2: banks 4, 5, 6, 3 in slots 0..3.
    asm.set_port(0x1FFD, 0x00)
    asm.set_port(0x7FFD, 0x00)
    asm.set_port(0x1FFD, 0x05)
    for address, value in ((0x0100, 0xA4), (0x8100, 0xA6), (0xC100, 0xA3)):
        asm.emit(0x3E, value, 0x32, address & 0xFF, (address >> 8) & 0xFF)
    for address, value in ((0x0100, 0xA4), (0x8100, 0xA6), (0xC100, 0xA3)):
        asm.check_byte(address, value)

    # Leaving special mode must restore the latched 0x7FFD top bank.
    asm.set_port(0x1FFD, 0x00)
    asm.set_port(0x7FFD, 0x07)
    asm.emit(0x3E, 0xB7, 0x32, 0x00, 0xC1)
    asm.check_byte(0xC100, 0xB7)

    asm.set_port(0x00FE, 0x04)  # green border: pass
    asm.emit(0x18, 0xFE)        # JR $
    asm.label("fail")
    asm.set_port(0x00FE, 0x02)  # red border: fail
    asm.emit(0x18, 0xFE)
    return asm.finish()


def main() -> None:
    routine = build_routine()
    boot = Assembler(0x0000)
    boot.emit(0xF3)                  # DI
    boot.emit(0x31, 0xFE, 0x7F)      # LD SP,7FFE
    boot.emit(0x21, 0x00, 0x02)      # LD HL,0200
    boot.emit(0x11, 0x00, 0x40)      # LD DE,4000
    boot.emit(0x01, len(routine) & 0xFF, len(routine) >> 8)  # LD BC,len
    boot.emit(0xED, 0xB0)            # LDIR
    boot.emit(0xC3, 0x00, 0x40)      # JP 4000
    boot_code = boot.finish()

    banks = [bytearray(16384) for _ in range(4)]
    banks[0][:len(boot_code)] = boot_code
    banks[0][0x0200:0x0200 + len(routine)] = routine
    for bank in range(4):
        banks[bank][0x0100] = 0x10 + bank
    rom = b"".join(banks)
    output = ROOT / "vdisk" / "PLUS3PG.ROM"
    output.write_bytes(rom)
    print(f"wrote {output.relative_to(ROOT)} ({len(rom)} bytes, routine {len(routine)})")


if __name__ == "__main__":
    main()
