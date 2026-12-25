#!/usr/bin/env python3
"""End-to-end VM test for BASIC syntax highlighting in the ZXFM F4 editor.

Opens SYNTAX.BAS in the editor and compares the whole editor area with the
reviewed SYNTAX.PPM golden fixture.
"""

from __future__ import annotations

import argparse
import json
import os
import pathlib
import shutil
import socket
import subprocess
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "zxfm-syntax-vm-test"
GOLDEN = ROOT / "tests" / "fixtures" / "zxfm" / "SYNTAX.PPM"
QCODES = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot", "-": "minus"}
EDIT_X = 32
EDIT_Y = 92
EDIT_W = 100 * 12
EDIT_H = 32 * 18

SOURCE = (
    b"10 REM BASIC SYNTAX TEST\n"
    b"20 PRINT \"HELLO, WORLD\"\n"
    b"30 FOR I = 1 TO 3\n"
    b"40 NEXT I\n"
    b"50 IF I > 0 THEN PRINT \"OK\"\n"
    b"60 print \"mixed case\"\n"
    b"70 LET A$ = \"A:B\": REM AFTER COLON\n"
    b"80 ' APOSTROPHE COMMENT\n"
)


def free_port() -> int:
    sock = socket.socket()
    sock.bind(("127.0.0.1", 0))
    port = sock.getsockname()[1]
    sock.close()
    return port


def qmp_connect(path: pathlib.Path):
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    sock.settimeout(10)
    sock.connect(str(path))
    stream = sock.makefile("rwb", buffering=0)

    def read():
        line = stream.readline()
        if not line:
            raise RuntimeError("QMP connection closed")
        return json.loads(line)

    read()

    def command(name, arguments=None):
        stream.write((json.dumps({"execute": name,
                                  "arguments": arguments or {}}) + "\n").encode())
        while True:
            obj = read()
            if "error" in obj:
                raise RuntimeError(obj)
            if "return" in obj:
                return obj["return"]

    command("qmp_capabilities")
    return sock, command


def send_key(command, qcode: str, hold: int = 70) -> None:
    command("send-key", {"keys": [
        {"type": "qcode", "data": qcode}], "hold-time": hold})


def key_event(command, qcode: str, down: bool) -> None:
    command("input-send-event", {"events": [
        {"type": "key", "data": {
            "down": bool(down),
            "key": {"type": "qcode", "data": qcode},
        }}
    ]})


def type_text(command, text: str) -> None:
    for char in text:
        send_key(command, QCODES.get(char, char.lower()), 50)
        time.sleep(0.20)


def launch_count(path: pathlib.Path) -> int:
    if not path.exists():
        return 0
    return path.read_text(errors="replace").count(
        "entering user application from shell")


def safe_rmtree(path: pathlib.Path) -> None:
    resolved = path.resolve()
    base = OUT.resolve()
    if resolved != base and base not in resolved.parents:
        raise RuntimeError(f"refusing to remove {resolved}")
    if resolved.exists():
        shutil.rmtree(resolved)


def make_home(path: pathlib.Path) -> None:
    subprocess.run(["truncate", "-s", "256M", str(path)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(path)],
                   check=True, stdout=subprocess.DEVNULL)


def load_ppm(path: pathlib.Path) -> tuple[int, int, bytes]:
    data = path.read_bytes()
    magic, dimensions, maximum, pixels = data.split(b"\n", 3)
    if magic != b"P6" or maximum != b"255":
        raise RuntimeError(f"unexpected PPM format in {path}")
    width, height = map(int, dimensions.split())
    if len(pixels) != width * height * 3:
        raise RuntimeError(f"truncated screendump {path}")
    return width, height, pixels


def crop_ppm(path: pathlib.Path, x: int, y: int, width: int,
             height: int) -> bytes:
    source_width, source_height, pixels = load_ppm(path)
    if x + width > source_width or y + height > source_height:
        raise RuntimeError(
            f"crop {x},{y} {width}x{height} outside {source_width}x{source_height}")
    out = bytearray()
    for row in range(height):
        start = ((y + row) * source_width + x) * 3
        out.extend(pixels[start:start + width * 3])
    return b"P6\n" + f"{width} {height}\n255\n".encode() + bytes(out)


def run_case(update_golden: bool) -> dict:
    if OUT.exists():
        safe_rmtree(OUT)
    OUT.mkdir(parents=True)
    vdisk = OUT / "vdisk"
    vdisk.mkdir()
    home = OUT / "home.img"
    make_home(home)
    source = OUT / "SYNTAX.BAS"
    source.write_bytes(SOURCE)
    subprocess.run(["mcopy", "-o", "-i", str(home), str(source),
                    "::/SYNTAX.BAS"], check=True)

    qmp_path = OUT / "qmp.sock"
    debug_log = OUT / "debug.log"
    serial_log = OUT / "serial.log"
    qemu_log = OUT / "qemu.log"
    env = dict(os.environ)
    env.update({
        "HEADLESS": "1",
        "ZXFUSION_VDISK_DIR": str(vdisk),
        "ZXFUSION_AUDIO_DRIVER": "none",
        "ZXFUSION_PCM_DEVICE": "none",
        "ZXFUSION_QMP_SOCKET": str(qmp_path),
        "ZXFUSION_DEBUG_LOG": str(debug_log),
        "ZXFUSION_SERIAL_LOG": str(serial_log),
        "ZXFUSION_HOME_IMAGE": str(home),
        "ZXFUSION_SSH_HOST_PORT": str(free_port()),
        "ZXFUSION_NET_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT": str(free_port()),
    })
    log_file = open(qemu_log, "w")
    vm = subprocess.Popen(["scripts/run-qemu.sh", str(ROOT / "build" /
                                                      "ZXFusion.img")],
                          cwd=ROOT, env=env, stdout=log_file, stderr=log_file)
    sock = None
    command = None
    try:
        deadline = time.time() + 90
        while time.time() < deadline:
            if vm.poll() is not None:
                raise RuntimeError(f"VM exited before boot; inspect {qemu_log}")
            if debug_log.exists() and \
                    "persistent HOME mounted as FAT16" in debug_log.read_text(
                        errors="replace"):
                break
            time.sleep(0.1)
        else:
            raise TimeoutError("timed out waiting for boot")
        time.sleep(1.0)
        deadline = time.time() + 20
        while not qmp_path.exists() and time.time() < deadline:
            time.sleep(0.1)
        sock, command = qmp_connect(qmp_path)
        count = launch_count(debug_log)
        type_text(command, "cd /home\n")
        time.sleep(0.25)
        type_text(command, "zxfm\n")
        deadline = time.time() + 15
        while launch_count(debug_log) <= count and time.time() < deadline:
            time.sleep(0.1)
        if launch_count(debug_log) <= count:
            raise TimeoutError("ZXFM did not launch")
        time.sleep(1.5)
        key_event(command, "f4", True)
        time.sleep(0.1)
        key_event(command, "f4", False)
        time.sleep(0.2)
        key_event(command, "f4", False)
        time.sleep(2.0)
        command("screendump", {"filename": str(OUT / "syntax.ppm")})
        send_key(command, "esc")
        time.sleep(0.8)
    finally:
        try:
            if sock is not None and command is not None:
                try:
                    command("quit")
                except Exception:
                    pass
                sock.close()
        finally:
            if vm.poll() is None:
                vm.terminate()
                try:
                    vm.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    vm.kill()
            log_file.close()

    editor_crop = crop_ppm(OUT / "syntax.ppm", EDIT_X, EDIT_Y, EDIT_W, EDIT_H)
    if update_golden:
        GOLDEN.write_bytes(editor_crop)
    else:
        if not GOLDEN.exists():
            raise AssertionError(f"missing golden {GOLDEN}")
        if editor_crop.split(b"\n", 3)[3] != GOLDEN.read_bytes().split(b"\n", 3)[3]:
            raise AssertionError(
                "the BASIC editor highlighting does not match SYNTAX.PPM "
                f"(inspect {OUT / 'syntax.ppm'})")
    return {"case": "zxfm-syntax", "file": "SYNTAX.BAS", "golden": GOLDEN.name}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--update-golden", action="store_true",
                        help="replace SYNTAX.PPM with the current editor crop")
    args = parser.parse_args()
    result = run_case(args.update_golden)
    print(json.dumps(result), flush=True)
    print("ZXFM BASIC syntax highlighting VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
