#!/usr/bin/env python3
"""Run an SSH PTY session, pass its output through, and decode ZXG1 frames."""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import re

import zxg1_decode

FRAME_RE = re.compile(
    rb"\x1bPZXG1;([A-Z]+);([0-9]+);([0-9]+):([0-9A-Fa-f]*)\x1b\\"
)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", help="SSH target, for example zx@127.0.0.1")
    parser.add_argument("command", nargs=argparse.REMAINDER,
                        help="optional command after --, for example run /usr/bin/demo.elf")
    parser.add_argument("-p", "--port", type=int, default=2322)
    parser.add_argument("-i", "--identity")
    parser.add_argument("--capture", help="save raw PTY output")
    parser.add_argument("--scr", help="save the last decoded ZX screen")
    parser.add_argument("--ppm", help="save the last decoded ZX screen as PPM")
    parser.add_argument("--sixel", action="store_true",
                        help="pipe the decoded PPM to img2sixel when available")
    parser.add_argument("--live-sixel", action="store_true",
                        help="render each complete FB frame during the SSH session")
    args = parser.parse_args(argv)

    command = ["ssh", "-tt", "-F", "/dev/null", "-p", str(args.port),
               "-o", "StrictHostKeyChecking=no",
               "-o", "UserKnownHostsFile=/dev/null"]
    if args.identity:
        command += ["-i", args.identity]
    command.append(args.target)
    command.extend(args.command)
    process = subprocess.Popen(command, stdin=sys.stdin, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT)
    captured = bytearray()
    pending = bytearray()
    live_screen = bytearray(zxg1_decode.SCREEN_SIZE)
    live_udg = [bytearray(8) for _ in range(21)]
    live_fb_bytes = 0
    sixel = shutil.which("img2sixel") if args.live_sixel else None
    if args.live_sixel and not sixel:
        print("zxg1: --live-sixel requested but img2sixel is not installed",
              file=sys.stderr)

    def render_live_frame():
        if not sixel:
            return
        with tempfile.NamedTemporaryFile(prefix="zxg1-live-", suffix=".ppm",
                                         delete=False) as ppm:
            ppm_path = ppm.name
        try:
            zxg1_decode.write_ppm(ppm_path, live_screen)
            subprocess.run([sixel, ppm_path], check=False)
        finally:
            os.unlink(ppm_path)

    def consume_live(chunk):
        nonlocal pending, live_fb_bytes
        pending.extend(chunk)
        while True:
            start = pending.find(b"\x1bPZXG1;")
            if start < 0:
                # Keep a possible partial escape introducer for the next read.
                keep = min(len(pending), 7)
                if len(pending) > keep:
                    sys.stdout.buffer.write(pending[:-keep])
                    del pending[:-keep]
                return
            if start:
                sys.stdout.buffer.write(pending[:start])
                del pending[:start]
            end = pending.find(b"\x1b\\", 2)
            if end < 0:
                return
            frame = bytes(pending[:end + 2])
            del pending[:end + 2]
            match = FRAME_RE.fullmatch(frame)
            if not match:
                sys.stdout.buffer.write(frame)
                continue
            operation = match.group(1).decode("ascii")
            offset = int(match.group(2))
            length = int(match.group(3))
            payload = bytes.fromhex(match.group(4).decode("ascii"))
            try:
                zxg1_decode.apply_frame(live_screen, live_udg, operation,
                                         offset, length, payload)
            except ValueError as error:
                print(f"\nzxg1: {error}", file=sys.stderr)
                continue
            if operation == "FB":
                if offset == 0:
                    live_fb_bytes = 0
                live_fb_bytes += length
                if live_fb_bytes >= zxg1_decode.SCREEN_SIZE:
                    render_live_frame()

    assert process.stdout is not None
    while True:
        chunk = process.stdout.read1(4096)
        if not chunk:
            break
        captured.extend(chunk)
        if args.live_sixel:
            consume_live(chunk)
        else:
            sys.stdout.buffer.write(chunk)
        sys.stdout.buffer.flush()
    if args.live_sixel and pending:
        sys.stdout.buffer.write(pending)
        sys.stdout.buffer.flush()
    status = process.wait()
    if args.capture:
        with open(args.capture, "wb") as output:
            output.write(captured)

    if not (args.scr or args.ppm or args.sixel):
        return status
    with tempfile.NamedTemporaryFile(prefix="zxg1-", suffix=".bin", delete=False) as raw:
        raw.write(captured)
        raw_path = raw.name
    try:
        ppm_path = args.ppm
        if args.sixel and not ppm_path:
            ppm = tempfile.NamedTemporaryFile(prefix="zxg1-", suffix=".ppm", delete=False)
            ppm_path = ppm.name
            ppm.close()
        decode_args = [raw_path]
        if args.scr:
            decode_args += ["--scr", args.scr]
        if ppm_path:
            decode_args += ["--ppm", ppm_path]
        try:
            zxg1_decode.main(decode_args)
        except SystemExit as error:
            if str(error):
                print(f"zxg1: {error}", file=sys.stderr)
            return status or 1
        if args.sixel:
            sixel = shutil.which("img2sixel")
            if not sixel:
                print("zxg1: img2sixel not found; PPM was written instead",
                      file=sys.stderr)
            else:
                subprocess.run([sixel, ppm_path], check=False)
        return status
    finally:
        os.unlink(raw_path)
        if args.sixel and not args.ppm and ppm_path:
            os.unlink(ppm_path)


if __name__ == "__main__":
    raise SystemExit(main())
