#!/usr/bin/env python3
"""End-to-end VM test for the ZXFM F10 action menu.

Prepares the same DIR/KEEP tree as the F9 size check, opens the action menu,
compares its modal crop with MENU.PPM, selects INFO and compares the resulting
information modal with the reviewed SIZE.PPM fixture.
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
OUT = ROOT / "build" / "zxfm-menu-vm-test"
MENU_GOLDEN = ROOT / "tests" / "fixtures" / "zxfm" / "MENU.PPM"
INFO_GOLDEN = ROOT / "tests" / "fixtures" / "zxfm" / "SIZE.PPM"
QCODES = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot", "-": "minus"}
MODAL_X = 32 + 26 * 12
MODAL_Y = 92 + 8 * 18
MODAL_W = 48 * 12
MENU_H = 14 * 18
INFO_H = 7 * 18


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


def prepare_tree(out: pathlib.Path, home: pathlib.Path) -> None:
    (out / "A.TXT").write_bytes(b"a" * 100)
    (out / "B.TXT").write_bytes(b"b" * 200)
    (out / "C.TXT").write_bytes(b"c" * 300)
    (out / "KEEP.TXT").write_bytes(b"keep")
    for path in ("::/DIR", "::/DIR/SUB"):
        subprocess.run(["mmd", "-i", str(home), path], check=True)
    copies = {
        "A.TXT": "::/DIR/A.TXT",
        "B.TXT": "::/DIR/B.TXT",
        "C.TXT": "::/DIR/SUB/C.TXT",
        "KEEP.TXT": "::/KEEP.TXT",
    }
    for name, target in copies.items():
        subprocess.run(["mcopy", "-o", "-i", str(home), str(out / name),
                        target], check=True)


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
    prepare_tree(OUT, home)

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
        send_key(command, "f10")
        time.sleep(0.8)
        command("screendump", {"filename": str(OUT / "menu.ppm")})
        for _ in range(7):
            send_key(command, "down")
            time.sleep(0.12)
        send_key(command, "ret")
        time.sleep(1.0)
        command("screendump", {"filename": str(OUT / "info.ppm")})
        send_key(command, "ret")
        time.sleep(0.3)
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

    menu_crop = crop_ppm(OUT / "menu.ppm", MODAL_X, MODAL_Y, MODAL_W, MENU_H)
    if update_golden:
        MENU_GOLDEN.write_bytes(menu_crop)
    else:
        if not MENU_GOLDEN.exists():
            raise AssertionError(f"missing golden {MENU_GOLDEN}")
        if menu_crop.split(b"\n", 3)[3] != MENU_GOLDEN.read_bytes().split(b"\n", 3)[3]:
            raise AssertionError(
                "the F10 action menu does not match MENU.PPM (inspect "
                f"{OUT / 'menu.ppm'})")

    info_crop = crop_ppm(OUT / "info.ppm", MODAL_X, MODAL_Y, MODAL_W, INFO_H)
    if not INFO_GOLDEN.exists():
        raise AssertionError(f"missing golden {INFO_GOLDEN}")
    if info_crop.split(b"\n", 3)[3] != INFO_GOLDEN.read_bytes().split(b"\n", 3)[3]:
        raise AssertionError(
            "the action-menu INFO modal does not match SIZE.PPM (inspect "
            f"{OUT / 'info.ppm'})")
    return {"case": "zxfm-menu", "menu": MENU_GOLDEN.name,
            "info": INFO_GOLDEN.name}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--update-golden", action="store_true",
                        help="replace MENU.PPM with the current modal crop")
    args = parser.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    result = run_case(args.update_golden)
    print(json.dumps(result), flush=True)
    print("ZXFM action menu VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
