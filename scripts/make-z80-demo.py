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


# A compact raster diagnostic for the repeated block-I/O timing path.  It is
# intentionally ROM-independent so ZXFM can launch it directly as a 48K SNA.
# The four instructions are executed in sequence and the final LDIR paints a
# stable screen signature after they have completed.
block_ram = bytearray(49152)
block_code = bytearray(
    [
        0xF3,                    # DI
        0x3E, 0x01, 0xD3, 0xFE,  # red border
        0x21, 0x00, 0x90,        # HL = source
        0x11, 0x00, 0x91,        # DE = destination
        0x01, 0x04, 0x00,        # BC = 4
        0xED, 0xB0,              # LDIR (repeated bus-idle timing)
        0x3E, 0x02, 0xD3, 0xFE,  # stage 2: LDIR completed
        0x21, 0x00, 0x90,        # HL = source again
        0x01, 0x04, 0x00,        # BC = 4
        0x3E, 0x7F,              # A = value absent from source
        0xED, 0xB1,              # CPIR
        0x3E, 0x03, 0xD3, 0xFE,  # stage 3: CPIR completed
        0x21, 0x00, 0x40,        # HL = bitmap
        0x06, 0x04,              # B = 4
        0x0E, 0x00,              # C = 0
        0xED, 0xB2,              # INIR
        0x3E, 0x04, 0xD3, 0xFE,  # stage 4: INIR completed
        0x21, 0x00, 0x40,        # HL = bitmap
        0x06, 0x04,              # B = 4
        0x0E, 0x00,              # C = 0
        0xED, 0xB3,              # OTIR
        0x3E, 0x05, 0xD3, 0xFE,  # stage 5: OTIR completed
        0x21, 0x00, 0x58,        # HL = attributes
        0x36, 0x47,              # bright white on blue
        0x11, 0x01, 0x58,
        0x01, 0xFF, 0x02,
        0xED, 0xB0,              # LDIR: stable completion marker
    ]
)
block_idle = CODE_START + len(block_code)
block_code.extend([0xC3, block_idle & 0xFF, block_idle >> 8])
block_ram[0x1800:0x1B00] = bytes([0x07]) * 768
block_ram[0x5000 - RAM_START:0x5000 - RAM_START + 4] = b"BLOC"
block_ram[0x9000 - RAM_START:0x9000 - RAM_START + 4] = bytes([1, 2, 3, 4])
block_ram[CODE_START - RAM_START:CODE_START - RAM_START + len(block_code)] = block_code
block_ram[STACK - RAM_START:STACK - RAM_START + 2] = CODE_START.to_bytes(2, "little")
block_snapshot = bytearray(27)
block_snapshot[23:25] = STACK.to_bytes(2, "little")
block_snapshot[25] = 1
block_snapshot.extend(block_ram)
assert len(block_snapshot) == 49179
vdisk.joinpath("BLOCKIO.SNA").write_bytes(block_snapshot)


# Raster-sensitive contention diagnostic. An IM2 handler runs every frame,
# paints the border red, calls a long NOP chain in contended RAM (0x6000), then
# paints it blue and returns. The red/blue boundary is a direct measurement of
# how many T-states the contended NOP fetches consumed, and the per-scanline
# border renderer exposes that boundary as coloured bands in the left/right
# border. A host-side reference is provided by tests/zx48-raster.c.
RASTER_MAIN = 0x8000
RASTER_HANDLER = 0x9000
RASTER_CHAIN = 0x6000
RASTER_TAIL = 0x7F00
raster_ram = bytearray(49152)
raster_ram[0x1800:0x1B00] = bytes([0x07]) * 768
raster_main = bytearray(
    [
        0xF3,                # DI
        0x3E, 0x80,          # LD A,80
        0xED, 0x47,          # LD I,A
        0xED, 0x5E,          # IM 2
        0x21, 0xFF, 0x80,    # LD HL,80FF
        0x36, 0x00,          # LD (HL),00
        0x23,                # INC HL
        0x36, 0x90,          # LD (HL),90
        0xAF,                # XOR A
        0xD3, 0xFE,          # OUT (FE),A
        0xFB,                # EI
        0x76,                # HALT  (frame sync)
        0x18, 0xFD,          # JR HALT
    ]
)
raster_ram[RASTER_MAIN - RAM_START:
           RASTER_MAIN - RAM_START + len(raster_main)] = raster_main
raster_handler = bytearray(
    [
        0x3E, 0x02,          # LD A,02
        0xD3, 0xFE,          # OUT (FE),A: red border
        0xCD, 0x00, 0x60,    # CALL 6000: contended NOP chain
        0xFB,                # EI
        0xC9,                # RET
    ]
)
raster_ram[RASTER_HANDLER - RAM_START:
           RASTER_HANDLER - RAM_START + len(raster_handler)] = raster_handler
raster_chain_length = RASTER_TAIL - RASTER_CHAIN
raster_ram[RASTER_CHAIN - RAM_START:
           RASTER_CHAIN - RAM_START + raster_chain_length] = bytes([0x00]) * raster_chain_length
raster_tail = bytearray(
    [
        0x3E, 0x01,          # LD A,01
        0xD3, 0xFE,          # OUT (FE),A: blue border
        0xC9,                # RET
    ]
)
raster_ram[RASTER_TAIL - RAM_START:
           RASTER_TAIL - RAM_START + len(raster_tail)] = raster_tail
raster_ram[STACK - RAM_START:STACK - RAM_START + 2] = RASTER_MAIN.to_bytes(2, "little")
raster_snapshot = bytearray(27)
raster_snapshot[0] = 0x80      # I register for the IM2 vector
raster_snapshot[23:25] = STACK.to_bytes(2, "little")
raster_snapshot[25] = 2        # Interrupt mode 2
raster_snapshot.extend(raster_ram)
assert len(raster_snapshot) == 49179
vdisk.joinpath("RASTER.SNA").write_bytes(raster_snapshot)


# The same raster diagnostic as a 128K snapshot. Bank 5 holds the contended
# NOP chain and the visible screen; fixed bank 2 holds main and the IM2
# handler; the paged bank at 0xC000 is bank 0 so the stack is uncontended.
raster128_bank5 = bytearray(16384)
raster128_bank5[0x1800:0x1B00] = bytes([0x07]) * 768
raster128_bank5[RASTER_CHAIN - 0x4000:
                RASTER_CHAIN - 0x4000 + raster_chain_length] = \
    bytes([0x00]) * raster_chain_length
raster128_bank5[RASTER_TAIL - 0x4000:
                RASTER_TAIL - 0x4000 + len(raster_tail)] = raster_tail
raster128_bank2 = bytearray(16384)
raster128_bank2[RASTER_MAIN - 0x8000:
                RASTER_MAIN - 0x8000 + len(raster_main)] = raster_main
raster128_bank2[RASTER_HANDLER - 0x8000:
                RASTER_HANDLER - 0x8000 + len(raster_handler)] = raster_handler
raster128_bank0 = bytearray(16384)
raster128 = bytearray(27)
raster128[0] = 0x80
raster128[23:25] = (0xFFFC).to_bytes(2, "little")
raster128[25] = 2
raster128.extend(raster128_bank5)
raster128.extend(raster128_bank2)
raster128.extend(raster128_bank0)
raster128.extend(RASTER_MAIN.to_bytes(2, "little"))
raster128.append(0)  # port 0x7FFD: bank 0 at 0xC000, normal screen
raster128.append(0)  # no TR-DOS ROM
for _bank in (1, 3, 4, 6, 7):
    raster128.extend(bytes(16384))
assert len(raster128) == 131103
vdisk.joinpath("RASTER128.SNA").write_bytes(raster128)


# Sub-scanline border diagnostic: the same red/blue program with a chain
# length chosen so the blue write lands at the middle of the right-border
# window of scanline 173 (offset 139, sample 11 of 24).
SUBRAS_TAIL = 0x7F08
subras_ram = bytearray(49152)
subras_ram[0x1800:0x1B00] = bytes([0x07]) * 768
subras_ram[RASTER_MAIN - RAM_START:
           RASTER_MAIN - RAM_START + len(raster_main)] = raster_main
subras_ram[RASTER_HANDLER - RAM_START:
           RASTER_HANDLER - RAM_START + len(raster_handler)] = raster_handler
subras_chain_length = SUBRAS_TAIL - RASTER_CHAIN
subras_ram[RASTER_CHAIN - RAM_START:
           RASTER_CHAIN - RAM_START + subras_chain_length] = \
    bytes([0x00]) * subras_chain_length
subras_ram[SUBRAS_TAIL - RAM_START:
           SUBRAS_TAIL - RAM_START + len(raster_tail)] = raster_tail
subras_ram[STACK - RAM_START:STACK - RAM_START + 2] = \
    RASTER_MAIN.to_bytes(2, "little")
subras_snapshot = bytearray(27)
subras_snapshot[0] = 0x80
subras_snapshot[23:25] = STACK.to_bytes(2, "little")
subras_snapshot[25] = 2
subras_snapshot.extend(subras_ram)
assert len(subras_snapshot) == 49179
vdisk.joinpath("SUBRAS.SNA").write_bytes(subras_snapshot)


# Top-border diagnostic: the chain length places the blue write at line 32,
# offset 99. In the full-frame view the top border shows every scanline, so
# the frame-wide renderer must show the red/blue split across that row.
TOPBORDER_TAIL = 0x6706
topborder_ram = bytearray(49152)
topborder_ram[0x1800:0x1B00] = bytes([0x07]) * 768
topborder_ram[RASTER_MAIN - RAM_START:
               RASTER_MAIN - RAM_START + len(raster_main)] = raster_main
topborder_ram[RASTER_HANDLER - RAM_START:
               RASTER_HANDLER - RAM_START + len(raster_handler)] = raster_handler
topborder_chain_length = TOPBORDER_TAIL - RASTER_CHAIN
topborder_ram[RASTER_CHAIN - RAM_START:
               RASTER_CHAIN - RAM_START + topborder_chain_length] = \
    bytes([0x00]) * topborder_chain_length
topborder_ram[TOPBORDER_TAIL - RAM_START:
               TOPBORDER_TAIL - RAM_START + len(raster_tail)] = raster_tail
topborder_ram[STACK - RAM_START:STACK - RAM_START + 2] = \
    RASTER_MAIN.to_bytes(2, "little")
topborder_snapshot = bytearray(27)
topborder_snapshot[0] = 0x80
topborder_snapshot[23:25] = STACK.to_bytes(2, "little")
topborder_snapshot[25] = 2
topborder_snapshot.extend(topborder_ram)
assert len(topborder_snapshot) == 49179
vdisk.joinpath("TOPBORDER.SNA").write_bytes(topborder_snapshot)


# Raster timing diagnostic with instructions that contain internal T-states:
# CALL/RST/PUSH/POP/RET/DJNZ/JR. The stack lives in contended RAM (0x5EFx) so
# stack writes and reads also exercise the ULA contention phase. RST 0x38 jumps
# to the ROM vector; the VM test supplies a minimal 48.ROM whose 0x0038 byte is
# RET. The NOP chain below 0x7F00 is still the long timing body.
RASTERT_MAIN = 0x8000
RASTERT_HANDLER = 0x9000
RASTERT_ROUTINE = 0x6000
RASTERT_RET = 0x7F00
RASTERT_STACK = 0x5F00
rastert_ram = bytearray(49152)
rastert_ram[0x1800:0x1B00] = bytes([0x07]) * 768
rastert_ram[RASTERT_MAIN - RAM_START:
            RASTERT_MAIN - RAM_START + len(raster_main)] = raster_main
rastert_handler = bytearray(
    [
        0x3E, 0x02,          # LD A,02
        0xD3, 0xFE,          # OUT (FE),A: red border
        0xCD, 0x00, 0x60,    # CALL 6000
        0x3E, 0x01,          # LD A,01
        0xD3, 0xFE,          # OUT (FE),A: blue border
        0xFB,                # EI
        0xC9,                # RET
    ]
)
rastert_ram[RASTERT_HANDLER - RAM_START:
            RASTERT_HANDLER - RAM_START + len(rastert_handler)] = rastert_handler
rastert_routine = bytearray(
    [
        0xCD, 0x00, 0x7F,    # CALL 7F00 (RET)
        0xC5,                # PUSH BC
        0xC1,                # POP BC
        0x06, 0x03,          # LD B,3
        0x10, 0xFE,          # DJNZ $ (3 iterations)
        0xFF,                # RST 38: ROM vector must contain RET
        0x18, 0x00,          # JR next
    ]
)
rastert_ram[RASTERT_ROUTINE - RAM_START:
            RASTERT_ROUTINE - RAM_START + len(rastert_routine)] = rastert_routine
rastert_chain_start = RASTERT_ROUTINE - RAM_START + len(rastert_routine)
rastert_chain_end = RASTERT_RET - RAM_START
rastert_ram[rastert_chain_start:rastert_chain_end] = \
    bytes([0x00]) * (rastert_chain_end - rastert_chain_start)
rastert_ram[RASTERT_RET - RAM_START] = 0xC9
saved_sp = RASTERT_STACK - 2
rastert_ram[saved_sp - RAM_START:
            saved_sp - RAM_START + 2] = RASTERT_MAIN.to_bytes(2, "little")
rastert_snapshot = bytearray(27)
rastert_snapshot[0] = 0x80      # I register for the IM2 vector
rastert_snapshot[23:25] = saved_sp.to_bytes(2, "little")
rastert_snapshot[25] = 2        # Interrupt mode 2
rastert_snapshot.extend(rastert_ram)
assert len(rastert_snapshot) == 49179
vdisk.joinpath("RASTERT.SNA").write_bytes(rastert_snapshot)


# 128K version of RASTERT. The routine and its contended stack live in bank 5,
# while main and the IM2 handler live in fixed bank 2. The paged bank is bank
# 0. RST 0x38 needs a 128K ROM with RET at 0x0038.
rastert128_bank5 = bytearray(16384)
rastert128_bank5[0x1800:0x1B00] = bytes([0x07]) * 768
rastert128_bank5[RASTERT_ROUTINE - 0x4000:
                 RASTERT_ROUTINE - 0x4000 + len(rastert_routine)] = rastert_routine
rastert128_chain_start = RASTERT_ROUTINE - 0x4000 + len(rastert_routine)
rastert128_chain_end = RASTERT_RET - 0x4000
rastert128_bank5[rastert128_chain_start:rastert128_chain_end] = \
    bytes([0x00]) * (rastert128_chain_end - rastert128_chain_start)
rastert128_bank5[RASTERT_RET - 0x4000] = 0xC9
rastert128_bank2 = bytearray(16384)
rastert128_bank2[RASTERT_MAIN - 0x8000:
                 RASTERT_MAIN - 0x8000 + len(raster_main)] = raster_main
rastert128_bank2[RASTERT_HANDLER - 0x8000:
                 RASTERT_HANDLER - 0x8000 + len(rastert_handler)] = rastert_handler
rastert128_bank0 = bytearray(16384)
rastert128 = bytearray(27)
rastert128[0] = 0x80
rastert128[23:25] = RASTERT_STACK.to_bytes(2, "little")
rastert128[25] = 2
rastert128.extend(rastert128_bank5)
rastert128.extend(rastert128_bank2)
rastert128.extend(rastert128_bank0)
rastert128.extend(RASTERT_MAIN.to_bytes(2, "little"))
rastert128.append(0)  # port 0x7FFD: bank 0 at 0xC000, normal screen
rastert128.append(0)  # no TR-DOS ROM
for _bank in (1, 3, 4, 6, 7):
    rastert128.extend(bytes(16384))
assert len(rastert128) == 131103
vdisk.joinpath("RASTERT128.SNA").write_bytes(rastert128)


# +3 ULA raster diagnostic. This is the same IM2/NOP-chain workload in an
# extended 55-byte .Z80 snapshot so ZX48 selects the +2A/+3 machine profile.
# Bank 5 is contended RAM (screen and NOP chain); bank 2 holds the main loop,
# IM2 vector table and handler. The test supplies the project's local PLUS3.ROM.
plus3_banks = [bytearray(16384) for _ in range(8)]
plus3_banks[5][0x1800:0x1B00] = bytes([0x07]) * 768
plus3_banks[5][RASTER_CHAIN - 0x4000:
               RASTER_CHAIN - 0x4000 + raster_chain_length] = \
    bytes([0x00]) * raster_chain_length
plus3_banks[5][RASTER_TAIL - 0x4000:
               RASTER_TAIL - 0x4000 + len(raster_tail)] = raster_tail
plus3_banks[2][RASTER_MAIN - 0x8000:
               RASTER_MAIN - 0x8000 + len(raster_main)] = raster_main
plus3_banks[2][RASTER_HANDLER - 0x8000:
               RASTER_HANDLER - 0x8000 + len(raster_handler)] = raster_handler
plus3_z80 = bytearray(30)
plus3_z80[6:8] = b"\x00\x00"  # extended header stores PC
plus3_z80[8:10] = (0xFFFC).to_bytes(2, "little")
plus3_z80[10] = 0x80
plus3_z80[29] = 2
plus3_extra = bytearray(55)
plus3_extra[0:2] = RASTER_MAIN.to_bytes(2, "little")
plus3_extra[2] = 7  # +2A/+3 128K hardware
plus3_extra[3] = 0  # 7FFD: normal screen, bank 0 at C000
plus3_extra[23:25] = (17727 - 1).to_bytes(2, "little")
plus3_extra[25] = 3  # frame phase field present
plus3_extra[54] = 0  # 1FFD: normal RAM and ROM configuration
plus3_z80.extend(len(plus3_extra).to_bytes(2, "little"))
plus3_z80.extend(plus3_extra)
for bank, content in enumerate(plus3_banks):
    plus3_z80.extend(b"\xff\xff" + bytes([3 + bank]) + content)
vdisk.joinpath("RASTERP3.Z80").write_bytes(plus3_z80)
