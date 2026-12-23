#!/usr/bin/env python3
"""Generate ZX48 beeper/AY audio diagnostics for the host VM tests.

AUDIOBEP.SNA is a 48K machine without AY.  The .Z80 files preload or write an
AY tone; 48K images enable the extended AY flag, while 128K and +2 images use
all eight pages and the extended hardware mode.  FULLER.Z80 uses the Fuller
Box ports #3F/#5F and its 1.63819 MHz clock.  The beeper loop writes bit 4 of
port 0xFE with a 3507-T-state period (133 DJNZ iterations per half).
"""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VDISK = ROOT / "vdisk"
RAM_START = 0x4000
CODE_START = 0x8000
STACK = 0xFF00

BEEPER_CODE = bytes([
    0xF3,                   # DI
    0x3E, 0x10,             # LD A,10h
    0xD3, 0xFE,             # OUT (FEh),A: bit 4 high
    0x06, 0x85,             # LD B,133
    0x10, 0xFE,             # DJNZ $
    0xAF,                   # XOR A
    0xD3, 0xFE,             # OUT (FEh),A: bit 4 low
    0x06, 0x85,             # LD B,133
    0x10, 0xFE,             # DJNZ $
    0x18, 0xEF              # JR loop
])

IDLE_CODE = bytes([
    0xF3,                   # DI
    0x18, 0xFE              # JR $
])

FULLER_CODE = bytes([
    0xF3,                   # DI
    0x3E, 0x00, 0xD3, 0x3F, # R0 select
    0x3E, 250, 0xD3, 0x5F,  # R0 = 250
    0x3E, 0x01, 0xD3, 0x3F, # R1 select
    0xAF, 0xD3, 0x5F,       # R1 = 0
    0x3E, 0x07, 0xD3, 0x3F, # R7 select
    0x3E, 0xFE, 0xD3, 0x5F, # tone A enabled
    0x3E, 0x08, 0xD3, 0x3F, # R8 select
    0x3E, 15, 0xD3, 0x5F,   # channel A volume
    0x18, 0xFE              # JR $
])

AY_REGS = bytearray(16)
AY_REGS[0] = 250            # tone A period
AY_REGS[7] = 0xFE           # tone A enabled, B/C and noise disabled
AY_REGS[8] = 15             # channel A volume


def memory_with(code: bytes) -> bytearray:
    mem = bytearray(0x10000)
    mem[CODE_START:CODE_START + len(code)] = code
    return mem


def raw_page(page: int, data: bytes) -> bytes:
    assert len(data) == 0x4000
    return b"\xff\xff" + bytes([page]) + data


def z80_header(sp: int) -> bytearray:
    header = bytearray(30)
    header[6:8] = b"\0\0"          # extended header carries the PC
    header[8:10] = sp.to_bytes(2, "little")
    header[12] = 0                 # border 0, no v1 compression flag
    header[27] = 0                 # IFF1
    header[28] = 0                 # IFF2
    header[29] = 1                 # interrupt mode 1 (interrupts disabled)
    return header


def extended_header(hardware_mode: int, ay: bool,
                    eight_pages: bool, fuller: bool) -> bytearray:
    extra = bytearray(55 if eight_pages else 23)
    extra[0:2] = CODE_START.to_bytes(2, "little")
    extra[2] = hardware_mode
    extra[3] = 0                   # port 0x7FFD: bank 0 at 0xC000
    extra[4] = 0                   # no Interface 1 ROM paging
    extra[5] = (0x04 if ay else 0) | (0x40 if fuller else 0)
    extra[6] = 0                   # selected AY register
    extra[7:23] = AY_REGS if ay else bytes(16)
    if eight_pages:
        quarter = 17727
        extra[23:25] = (quarter - 1).to_bytes(2, "little")
        extra[25] = 3              # frame phase 0
    return extra


def z80_file(code: bytes, hardware_mode: int, ay: bool,
             eight_pages: bool, fuller: bool = False) -> bytes:
    header = z80_header(STACK)
    extra = extended_header(hardware_mode, ay, eight_pages, fuller)
    header.extend(len(extra).to_bytes(2, "little"))
    header.extend(extra)
    if eight_pages:
        banks = [bytearray(0x4000) for _ in range(8)]
        banks[2][0:len(code)] = code
        for bank in range(8):
            header.extend(raw_page(3 + bank, bytes(banks[bank])))
    else:
        mem = memory_with(code)
        header.extend(raw_page(8, bytes(mem[0x4000:0x8000])))
        header.extend(raw_page(4, bytes(mem[0x8000:0xC000])))
        header.extend(raw_page(5, bytes(mem[0xC000:0x10000])))
    return bytes(header)


def beeper_sna() -> bytes:
    mem = memory_with(BEEPER_CODE)
    mem[STACK] = 0x00              # 48K SNA stores PC on the emulated stack.
    mem[STACK + 1] = CODE_START >> 8
    header = bytearray(27)
    header[19] = 0                 # interrupts disabled
    header[23:25] = STACK.to_bytes(2, "little")
    header[25] = 1
    header[26] = 0
    return bytes(header) + bytes(mem[RAM_START:])


def main() -> None:
    fixtures = {
        "AUDIOBEP.SNA": beeper_sna(),
        "AY48.Z80": z80_file(IDLE_CODE, 0, True, False),
        "FULLER.Z80": z80_file(FULLER_CODE, 0, True, False, True),
        "AY128.Z80": z80_file(IDLE_CODE, 4, True, True),
        "AYP2.Z80": z80_file(IDLE_CODE, 12, True, True),
        "MIX48.Z80": z80_file(BEEPER_CODE, 0, True, False),
        "MIX128.Z80": z80_file(BEEPER_CODE, 4, True, True),
        "MIXP2.Z80": z80_file(BEEPER_CODE, 12, True, True),
    }
    for name, content in fixtures.items():
        VDISK.joinpath(name).write_bytes(content)
        print(f"{name}: {len(content)} bytes")


if __name__ == "__main__":
    main()
