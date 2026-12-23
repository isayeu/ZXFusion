#!/usr/bin/env python3
"""Generate a small project-owned STC Sound Tracker fixture.

The module holds one AY tone on C-4 for 100 frames (two seconds at 50 Hz).
It has one sample, one ornament and one one-row pattern, all channels present.
"""

from __future__ import annotations

import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "vdisk" / "STCDEMO.STC"


def main() -> None:
    sample_offset = 27
    positions_offset = sample_offset + 99
    sample_number = 1
    sample = bytearray(99)
    sample[0] = sample_number
    for frame in range(32):
        # Volume 15, tone enabled, noise disabled, no tone offset.
        sample[1 + frame * 3] = 0x0F
        sample[2 + frame * 3] = 0x80
        sample[3 + frame * 3] = 0x00
    sample[97] = 1    # loop starts at sample frame 1
    sample[98] = 31   # loop length

    positions = bytearray([0, 1, 0])  # count-1, pattern 1, transpose 0

    ornament = bytearray(33)
    ornament[0] = 0  # ornament 0, 32 zero semitone offsets

    patterns_offset = positions_offset + len(positions) + len(ornament)
    channel0 = bytes([0x61, 0x24, 0xFF])  # sample 1, C-4, end
    channel1 = bytes([0x81, 0xFF])        # empty note, end
    channel2 = bytes([0x81, 0xFF])
    channels_offset = patterns_offset + 7 + 1
    channel_offsets = [
        channels_offset,
        channels_offset + len(channel0),
        channels_offset + len(channel0) + len(channel1),
    ]
    pattern_table = bytearray([1])
    for offset in channel_offsets:
        pattern_table.extend(offset.to_bytes(2, "little"))
    pattern_table.append(0xFF)

    header = bytearray(27)
    header[0] = 100  # frames per row
    header[1:3] = positions_offset.to_bytes(2, "little")
    header[3:5] = (positions_offset + len(positions)).to_bytes(2, "little")
    header[5:7] = patterns_offset.to_bytes(2, "little")
    header[7:25] = b"SONG BY ST COMPILE"
    header[25] = 0x0F
    header[26] = 0x17

    image = bytes(header + sample + positions + ornament + pattern_table +
                  channel0 + channel1 + channel2)
    OUTPUT.write_bytes(image)
    print(f"wrote {OUTPUT.relative_to(ROOT)} ({len(image)} bytes)")


if __name__ == "__main__":
    main()
