#!/usr/bin/env python3
"""VM round-trip test for +2A/+3 .Z80 snapshots.

Boots the bundled PLUS3.ROM, saves a snapshot with F6, checks the v3 55-byte
extension and +3 hardware mode, then loads that snapshot in a second VM and
compares the resumed +3 menu with the normal boot golden.
"""

from __future__ import annotations

import json
import os
import pathlib
import shutil
import socket
import subprocess
import time

from corpus import golden, require, run_main, vdisk as corpus_vdisk

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "zx48-plus3-snapshot-vm-test"
QCODES = {
    " ": "spc",
    "\n": "ret",
    "/": "slash",
    ".": "dot",
    "-": "minus",
}


def load_ppm(path: pathlib.Path):
    data = path.read_bytes()
    magic, dimensions, maximum, pixels = data.split(b"\n", 3)
    if magic != b"P6" or maximum != b"255":
        raise RuntimeError(f"unexpected PPM format in {path}")
    width, height = map(int, dimensions.split())
    if len(pixels) != width * height * 3:
        raise RuntimeError(f"truncated screendump {path}")
    return width, height, pixels


def pixel(pixels: bytes, width: int, x: int, y: int):
    offset = (y * width + x) * 3
    return pixels[offset], pixels[offset + 1], pixels[offset + 2]


def normalize_screen(path: pathlib.Path) -> bytes:
    width, height, pixels = load_ppm(path)
    scale = min(width // 256, height // 192)
    if scale < 1:
        raise RuntimeError(f"screen too small: {width}x{height}")
    left = (width - 256 * scale) // 2
    top = (height - 192 * scale) // 2
    output = bytearray()
    for y in range(192):
        for x in range(256):
            output.extend(pixel(pixels, width,
                                left + x * scale + scale // 2,
                                top + y * scale + scale // 2))
    return bytes(output)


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


def send_key(command, qcode: str, hold: int = 45) -> None:
    command("send-key", {"keys": [
        {"type": "qcode", "data": qcode}], "hold-time": hold})


def type_text(command, text: str) -> None:
    for char in text:
        send_key(command, QCODES.get(char, char.lower()), 45)
        time.sleep(0.05)


def launch(home: pathlib.Path):
    qmp_path = OUT / "qmp.sock"
    debug_log = OUT / "debug.log"
    serial_log = OUT / "serial.log"
    qemu_log = OUT / "qemu.log"
    for path in (qmp_path, debug_log, serial_log, qemu_log):
        if path.exists():
            path.unlink()
    env = dict(os.environ)
    env.update({
        "HEADLESS": "1",
        "ZXFUSION_VDISK_DIR": str(OUT / "vdisk"),
        "ZXFUSION_HOME_IMAGE": str(home),
        "ZXFUSION_AUDIO_DRIVER": "none",
        "ZXFUSION_PCM_DEVICE": "none",
        "ZXFUSION_QMP_SOCKET": str(qmp_path),
        "ZXFUSION_DEBUG_LOG": str(debug_log),
        "ZXFUSION_SERIAL_LOG": str(serial_log),
        "ZXFUSION_SSH_HOST_PORT": str(free_port()),
        "ZXFUSION_NET_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT": str(free_port()),
    })
    log = open(qemu_log, "w")
    vm = subprocess.Popen(["scripts/run-qemu.sh", str(ROOT / "build" /
                                                       "ZXFusion.img")],
                          cwd=ROOT, env=env, stdout=log, stderr=log)
    deadline = time.time() + 90
    while time.time() < deadline:
        if vm.poll() is not None:
            raise RuntimeError("VM exited before boot; inspect qemu.log")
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
    return vm, log, sock, command


def stop(vm, log, sock, command) -> None:
    try:
        try:
            command("quit")
        except Exception:
            pass
        sock.close()
    finally:
        if vm.poll() is None:
            try:
                vm.wait(timeout=5)
            except subprocess.TimeoutExpired:
                vm.terminate()
                try:
                    vm.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    vm.kill()
        log.close()


def wait_for_screen(command, frame: pathlib.Path, golden: bytes,
                    timeout: float = 15.0) -> None:
    deadline = time.time() + timeout
    while time.time() < deadline:
        time.sleep(0.25)
        command("screendump", {"filename": str(frame)})
        if normalize_screen(frame) == golden:
            return
    raise AssertionError("+3 menu did not match the boot golden")


def run_case() -> dict:
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)
    vdisk = OUT / "vdisk"
    vdisk.mkdir()
    shutil.copy2(require(corpus_vdisk("PLUS3.ROM"),
                         "external/vdisk/PLUS3.ROM"),
                 vdisk / "PLUS3.ROM")
    home = OUT / "home.img"
    subprocess.run(["truncate", "-s", "256M", str(home)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(home)],
                   check=True, stdout=subprocess.DEVNULL)

    golden_ppm = require(golden("ROMPLUS3.PPM"),
                         "external/golden/ROMPLUS3.PPM")
    golden_pixels = load_ppm(golden_ppm)[2]
    frame = OUT / "menu.ppm"

    # First VM: boot the +3 menu and save a snapshot with F6.
    vm, log, sock, command = launch(home)
    try:
        type_text(command, "run zx48\n")
        time.sleep(0.6)
        type_text(command, "/mnt/vdisk/plus3.rom\n")
        wait_for_screen(command, frame, golden_pixels)
        send_key(command, "f6")
        time.sleep(1.2)
    finally:
        stop(vm, log, sock, command)

    snapshot = OUT / "snap.z80"
    subprocess.run(["mcopy", "-o", "-i", str(home), "::/SNAP0000.Z80",
                    str(snapshot)], check=True)
    data = snapshot.read_bytes()
    extension = data[30] | (data[31] << 8)
    if extension != 55 or data[34] != 7:
        raise AssertionError(
            f"unexpected +3 snapshot header: extension={extension} "
            f"hardware={data[34]}")

    # Second VM: use the same home image and load the saved snapshot.
    vm, log, sock, command = launch(home)
    try:
        type_text(command, "run zx48\n")
        time.sleep(0.6)
        type_text(command, "/home/snap0000.z80\n")
        wait_for_screen(command, frame, golden_pixels)
    finally:
        stop(vm, log, sock, command)

    if home.exists():
        home.unlink()
    lock = home.with_name(home.name + ".lock")
    if lock.exists():
        lock.unlink()
    return {"case": "plus3-snapshot", "bytes": len(data),
            "extension": extension, "hardware": data[34]}


def main() -> None:
    require(corpus_vdisk("PLUS3.ROM"), "external/vdisk/PLUS3.ROM")
    require(golden("ROMPLUS3.PPM"), "external/golden/ROMPLUS3.PPM")
    result = run_case()
    print(json.dumps(result), flush=True)
    print("ZX48 +2A/+3 snapshot VM: 1 case passed", flush=True)


if __name__ == "__main__":
    raise SystemExit(run_main(main))
