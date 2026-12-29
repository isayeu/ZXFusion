#!/usr/bin/env python3
"""Expose an SSH ZXG1 stream as a minimal multi-client RFB 3.8 server."""

import argparse
import os
import socket
import struct
import subprocess
import sys
import threading
import time
import zlib

import zxg1_decode


class ZXState:
    def __init__(self):
        self.screen = bytearray(zxg1_decode.SCREEN_SIZE)
        self.udg = [bytearray(8) for _ in range(21)]
        self.lock = threading.Lock()
        self.generation = 0
        self.dirty_history = []

    @staticmethod
    def _union(left, right):
        if left is None:
            return right
        if right is None:
            return left
        return (min(left[0], right[0]), min(left[1], right[1]),
                max(left[2], right[2]), max(left[3], right[3]))

    @staticmethod
    def _bitmap_rect(offset, length):
        rect = None
        for byte_offset in range(offset, offset + length):
            x_byte = byte_offset & 31
            row = (byte_offset >> 8) & 7
            block = (byte_offset >> 11) & 3
            middle = (byte_offset >> 5) & 0x38
            y = (block << 6) | middle | row
            cell = (x_byte * 8, y, x_byte * 8 + 8, y + 1)
            rect = ZXState._union(rect, cell)
        return rect

    @staticmethod
    def _dirty_rect(operation, offset, length, payload):
        if operation in {"FB", "FR", "CL", "BD", "ST", "MD"}:
            return (0, 0, 256, 192)
        if operation == "WB":
            return ZXState._bitmap_rect(offset, length)
        if operation == "WA":
            x = (offset % 32) * 8
            y = (offset // 32) * 8
            end = offset + length - 1
            return (x, y, (end % 32 + 1) * 8, (end // 32 + 1) * 8)
        if operation == "PX" and len(payload) >= 4:
            x = int.from_bytes(payload[0:2], "little")
            y = int.from_bytes(payload[2:4], "little")
            return (max(0, x - 4), max(0, y - 4),
                    min(256, x + 5), min(192, y + 5))
        return None

    def apply(self, operation, offset, length, payload):
        with self.lock:
            zxg1_decode.apply_frame(self.screen, self.udg, operation,
                                    offset, length, payload)
            self.generation += 1
            rect = self._dirty_rect(operation, offset, length, payload)
            if rect is not None:
                self.dirty_history.append((self.generation, rect))
                if len(self.dirty_history) > 256:
                    self.dirty_history.pop(0)

    def dirty_for(self, last_generation):
        with self.lock:
            current = self.generation
            if last_generation >= current:
                return None, current
            if (not self.dirty_history or
                    last_generation < self.dirty_history[0][0] - 1):
                return (0, 0, 256, 192), current
            rect = None
            for generation, changed in self.dirty_history:
                if generation > last_generation:
                    rect = self._union(rect, changed)
            return rect or (0, 0, 256, 192), current

    def rgb(self, rect=(0, 0, 256, 192)):
        with self.lock:
            screen = bytes(self.screen)
        pixels = bytearray()
        x0, y0, x1, y1 = rect
        for y in range(y0, y1):
            for x in range(x0, x1):
                bitmap = screen[zxg1_decode.bitmap_offset(x // 8, y)]
                attribute = screen[zxg1_decode.BITMAP_SIZE +
                                   (y // 8) * 32 + x // 8]
                ink = attribute & 7
                paper = (attribute >> 3) & 7
                if attribute & 0x40:
                    ink += 8
                    paper += 8
                color = zxg1_decode.PALETTE[ink if
                    (bitmap >> (7 - (x & 7))) & 1 else paper]
                pixels.extend(color)
                pixels.append(0)
        return bytes(pixels)

    def rgb_scaled(self, rect=(0, 0, 256, 192), scale=1):
        """Render an output-space rectangle with nearest-neighbour scaling."""
        if scale == 1:
            return self.rgb(rect)
        source = self.rgb((rect[0] // scale, rect[1] // scale,
                           (rect[2] + scale - 1) // scale,
                           (rect[3] + scale - 1) // scale))
        source_width = (rect[2] + scale - 1) // scale - rect[0] // scale
        pixels = bytearray()
        for y in range(rect[1], rect[3]):
            sy = y // scale - rect[1] // scale
            for x in range(rect[0], rect[2]):
                sx = x // scale - rect[0] // scale
                pixel = (sy * source_width + sx) * 4
                pixels.extend(source[pixel:pixel + 4])
        return bytes(pixels)


def read_exact(sock, size):
    data = bytearray()
    while len(data) < size:
        chunk = sock.recv(size - len(data))
        if not chunk:
            raise EOFError
        data.extend(chunk)
    return bytes(data)


def tight_length(size):
    encoded = bytearray()
    while True:
        byte = size & 0x7f
        size >>= 7
        if size:
            encoded.append(byte | 0x80)
        else:
            encoded.append(byte)
            return bytes(encoded)


def send_update(sock, state, rect=(0, 0, 256, 192), encoding=0, scale=1):
    x, y, width, height = rect[0], rect[1], rect[2] - rect[0], rect[3] - rect[1]
    pixels = state.rgb_scaled(rect, scale)
    header = struct.pack(">BBH", 0, 0, 1)
    if encoding == 7:
        compressed = zlib.compress(pixels, level=6)
        rectangle = struct.pack(">HHHHI", x, y, width, height, 7)
        payload = b"\x0f" + tight_length(len(compressed)) + compressed
        sock.sendall(header + rectangle + payload)
    elif encoding == 6:
        compressed = zlib.compress(pixels, level=6)
        rectangle = struct.pack(">HHHHI", x, y, width, height, 6)
        sock.sendall(header + rectangle + struct.pack(">I", len(compressed)) + compressed)
    else:
        rectangle = struct.pack(">HHHHI", x, y, width, height, 0)
        sock.sendall(header + rectangle + pixels)


def intersect_rect(left, right):
    rect = (max(left[0], right[0]), max(left[1], right[1]),
            min(left[2], right[2]), min(left[3], right[3]))
    return rect if rect[0] < rect[2] and rect[1] < rect[3] else None


def keyboard_to_bytes(key):
    special = {
        0xFF0D: b"\r",       # Return
        0xFF08: b"\x7f",     # BackSpace
        0xFF1B: b"\x1b",     # Escape
        0xFF51: b"\x1b[D",   # Left
        0xFF52: b"\x1b[A",   # Up
        0xFF53: b"\x1b[C",   # Right
        0xFF54: b"\x1b[B",   # Down
        0xFFFF: b"\x1b[3~",  # Delete
    }
    if key in special:
        return special[key]
    if 0 <= key <= 0x10FFFF:
        try:
            return chr(key).encode("utf-8")
        except UnicodeEncodeError:
            return b""
    return b""


def stream_reader(process, state):
    pending = bytearray()
    while True:
        chunk = process.stdout.read(4096)
        if not chunk:
            return
        pending.extend(chunk)
        while True:
            start = pending.find(b"\x1bPZXG1;")
            if start < 0:
                keep = min(len(pending), 7)
                if len(pending) > keep:
                    del pending[:-keep]
                break
            del pending[:start]
            end = pending.find(b"\x1b\\", 2)
            if end < 0:
                break
            frame = bytes(pending[:end + 2])
            del pending[:end + 2]
            try:
                header, encoded = frame[7:-2].split(b":", 1)
                operation, offset, length = header.split(b";", 2)
                payload = bytes.fromhex(encoded.decode("ascii"))
                state.apply(operation.decode("ascii"), int(offset), int(length), payload)
            except (ValueError, UnicodeError):
                continue


def scale_rect(rect, scale):
    return tuple(value * scale for value in rect)


def rfb_session(client, state, process, input_lock, scale=1):
    client.settimeout(0.2)
    client.sendall(b"RFB 003.008\n")
    read_exact(client, 12)
    client.sendall(b"\x01\x01")
    if read_exact(client, 1) != b"\x01":
        return
    client.sendall(struct.pack(">I", 0))
    read_exact(client, 1)  # ClientInit
    name = b"ZX Fusion ZXG1"
    pixel_format = struct.pack(">BBBBHHHBBBxxx", 32, 24, 0, 1,
                               255, 255, 255, 16, 8, 0)
    framebuffer_width = 256 * scale
    framebuffer_height = 192 * scale
    client.sendall(struct.pack(">HH", framebuffer_width, framebuffer_height) + pixel_format +
                   struct.pack(">I", len(name)) + name)
    initial = True
    last_generation = -1
    encoding = 0
    while process.poll() is None:
        try:
            message = client.recv(1)
            if not message:
                return
        except socket.timeout:
            if initial:
                send_update(client, state, (0, 0, framebuffer_width, framebuffer_height), encoding, scale)
                _rect, last_generation = state.dirty_for(-1)
                initial = False
            else:
                rect, current_generation = state.dirty_for(last_generation)
                if rect is not None:
                    send_update(client, state, scale_rect(rect, scale), encoding, scale)
                    last_generation = current_generation
            continue
        kind = message[0]
        if kind == 0:
            read_exact(client, 19)
        elif kind == 2:
            read_exact(client, 1)  # padding
            count = struct.unpack(">H", read_exact(client, 2))[0]
            encodings = struct.unpack(">" + "i" * count,
                                      read_exact(client, count * 4)) if count else ()
            if 7 in encodings:
                encoding = 7
            elif 6 in encodings:
                encoding = 6
        elif kind == 3:
            incremental, x, y, width, height = struct.unpack(">BHHHH", read_exact(client, 9))
            requested = intersect_rect((x, y, x + width, y + height),
                                       (0, 0, framebuffer_width, framebuffer_height))
            if not incremental:
                if requested is not None:
                    send_update(client, state, requested, encoding, scale)
                _rect, last_generation = state.dirty_for(-1)
            else:
                dirty_rect, current_generation = state.dirty_for(last_generation)
                output_dirty = scale_rect(dirty_rect, scale) if dirty_rect else None
                rect = (intersect_rect(output_dirty, requested)
                        if output_dirty and requested else None)
                if rect is not None:
                    send_update(client, state, rect, encoding, scale)
                if rect == output_dirty:
                    last_generation = current_generation
            initial = False
        elif kind == 4:
            down, _padding, key = struct.unpack(">BBI", read_exact(client, 6))
            if down and process.stdin:
                with input_lock:
                    process.stdin.write(keyboard_to_bytes(key))
                    process.stdin.flush()
        elif kind == 5:
            read_exact(client, 5)
        elif kind == 6:
            read_exact(client, 7)
        else:
            return


def _run_client(client, state, process, input_lock, scale):
    try:
        with client:
            rfb_session(client, state, process, input_lock, scale)
    except (ConnectionError, EOFError, OSError):
        return


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target")
    parser.add_argument("command", nargs=argparse.REMAINDER)
    parser.add_argument("-p", "--port", type=int, default=2322)
    parser.add_argument("--listen", default="127.0.0.1")
    parser.add_argument("--rfb-port", type=int, default=5901)
    parser.add_argument("--scale", type=int, choices=range(1, 5), default=1,
                        help="nearest-neighbour framebuffer scale (1-4)")
    parser.add_argument("-i", "--identity")
    args = parser.parse_args(argv)
    ssh = ["ssh", "-tt", "-F", "/dev/null", "-p", str(args.port),
           "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null"]
    if args.identity:
        ssh += ["-i", args.identity]
    ssh.append(args.target)
    ssh.extend(args.command)
    process = subprocess.Popen(ssh, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=subprocess.DEVNULL)
    state = ZXState()
    reader = threading.Thread(target=stream_reader, args=(process, state), daemon=True)
    reader.start()
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as server:
        server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        server.bind((args.listen, args.rfb_port))
        server.listen(8)
        server.settimeout(0.5)
        print(f"ZXG1 RFB bridge listening on {args.listen}:{args.rfb_port}", flush=True)
        input_lock = threading.Lock()
        clients = []
        try:
            while process.poll() is None:
                try:
                    client, _address = server.accept()
                except socket.timeout:
                    continue
                worker = threading.Thread(target=_run_client,
                                          args=(client, state, process, input_lock, args.scale),
                                          daemon=True)
                clients.append(worker)
                worker.start()
            for worker in clients:
                worker.join(timeout=1)
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    process.kill()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
