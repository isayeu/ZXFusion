#!/usr/bin/env python3
"""Decode ZX Fusion's ZXG1 DCS stream into a .scr and/or PPM image."""

import argparse
import re
import sys

FRAME_RE = re.compile(
    rb"\x1bPZXG1;([A-Z]+);([0-9]+);([0-9]+):([0-9A-Fa-f]*)\x1b\\"
)
SCREEN_SIZE = 6912
BITMAP_SIZE = 6144
ATTR_SIZE = 768

PALETTE = (
    (0, 0, 0), (0, 0, 205), (205, 0, 0), (205, 0, 205),
    (0, 205, 0), (0, 205, 205), (205, 205, 0), (205, 205, 205),
    (0, 0, 0), (0, 0, 255), (255, 0, 0), (255, 0, 255),
    (0, 255, 0), (0, 255, 255), (255, 255, 0), (255, 255, 255),
)


def apply_frame(screen, udg, operation, offset, length, payload):
    if len(payload) != length:
        raise ValueError(f"{operation}: length says {length}, got {len(payload)}")
    if operation == "FB":
        if offset + length > SCREEN_SIZE:
            raise ValueError("FB outside 6912-byte screen")
        screen[offset:offset + length] = payload
    elif operation == "WB":
        if offset + length > BITMAP_SIZE:
            raise ValueError("WB outside bitmap")
        screen[offset:offset + length] = payload
    elif operation == "WA":
        if offset + length > ATTR_SIZE:
            raise ValueError("WA outside attributes")
        screen[BITMAP_SIZE + offset:BITMAP_SIZE + offset + length] = payload
    elif operation == "UDG":
        if offset >= 21 or length != 8:
            raise ValueError("invalid UDG record")
        udg[offset] = payload
    elif operation in {"CL", "BD", "ST", "MD", "FR", "PX"}:
        # State-only records are valid and do not alter the SCR framebuffer.
        return


def bitmap_offset(x_byte, y):
    return ((y & 0xC0) << 5) | ((y & 7) << 8) | ((y & 0x38) << 2) | x_byte


def write_ppm(path, screen):
    with open(path, "wb") as output:
        output.write(b"P6\n256 192\n255\n")
        for y in range(192):
            for x in range(256):
                bitmap = screen[bitmap_offset(x // 8, y)]
                attribute = screen[BITMAP_SIZE + (y // 8) * 32 + x // 8]
                ink = attribute & 7
                paper = (attribute >> 3) & 7
                if attribute & 0x40:
                    ink += 8
                    paper += 8
                colors = PALETTE[ink]
                paper_colors = PALETTE[paper]
                if (bitmap >> (7 - (x & 7))) & 1:
                    output.write(bytes(colors))
                else:
                    output.write(bytes(paper_colors))


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stream", nargs="?", default="-", help="ZXG1 stream, or - for stdin")
    parser.add_argument("--scr", help="write a standard 6912-byte SCR file")
    parser.add_argument("--ppm", help="write a 256x192 PPM preview")
    args = parser.parse_args(argv)
    raw = sys.stdin.buffer.read() if args.stream == "-" else open(args.stream, "rb").read()
    screen = bytearray(SCREEN_SIZE)
    udg = [bytearray(8) for _ in range(21)]
    count = 0
    for match in FRAME_RE.finditer(raw):
        operation = match.group(1).decode("ascii")
        offset = int(match.group(2))
        length = int(match.group(3))
        payload = bytes.fromhex(match.group(4).decode("ascii"))
        apply_frame(screen, udg, operation, offset, length, payload)
        count += 1
    if not count:
        raise SystemExit("no ZXG1 records found")
    if args.scr:
        with open(args.scr, "wb") as output:
            output.write(screen)
    if args.ppm:
        write_ppm(args.ppm, screen)
    if not args.scr and not args.ppm:
        sys.stdout.write(f"decoded {count} ZXG1 records\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
