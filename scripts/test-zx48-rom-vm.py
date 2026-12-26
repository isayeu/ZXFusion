#!/usr/bin/env python3
"""VM boot-screen conformance test for the optional external ZX48 ROMs.

Boots 48.ROM, 128.ROM, PLUS2.ROM and PLUS3.ROM without loading a program,
and also boots 48.ROM in 16K mode via the ROM16 command. It waits until the
picture is stable, normalizes the 256x192 Spectrum display and compares it with
the golden PPM for that model. Use --update-golden to regenerate the four
references after a reviewed renderer or ROM-set change.
"""

from __future__ import annotations

import hashlib
import json
import os
import pathlib
import shutil
import socket
import subprocess
import sys
import time

from corpus import golden_dir, require, run_main, vdisk as corpus_vdisk

ROOT = pathlib.Path(__file__).resolve().parents[1]
BASE_OUT = ROOT / "build" / "zx48-rom-vm-test"
GOLDEN_DIR = golden_dir()
CASES = {
    "rom48": {"fixture": "48.ROM", "golden": "ROM48.PPM"},
    "rom16": {"fixture": "48.ROM", "golden": "ROM48.PPM", "command": "ROM16"},
    "rom128": {"fixture": "128.ROM", "golden": "ROM128.PPM"},
    "romplus2": {"fixture": "PLUS2.ROM", "golden": "ROMPLUS2.PPM"},
    # The real uPD765A probe postpones the +3 menu for a few seconds, so wait
    # past the stable blank/copyright frame before accepting a boot screen.
    "romplus3": {"fixture": "PLUS3.ROM", "golden": "ROMPLUS3.PPM",
                 "settle": 5.0},
}
QCODES = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot", "-": "minus"}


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


def send_key(command, qcode: str, hold: int = 60) -> None:
    command("send-key", {"keys": [
        {"type": "qcode", "data": qcode}], "hold-time": hold})


def type_text(command, text: str) -> None:
    for char in text:
        send_key(command, QCODES.get(char, char.lower()), 50)
        time.sleep(0.05)


def launch_count(log_path: pathlib.Path) -> int:
    if not log_path.exists():
        return 0
    return log_path.read_text(errors="replace").count(
        "entering user application from shell")


def safe_rmtree(path: pathlib.Path) -> None:
    resolved = path.resolve()
    base = BASE_OUT.resolve()
    if resolved != base and base not in resolved.parents:
        raise RuntimeError(f"refusing to remove {resolved}")
    if resolved.exists():
        shutil.rmtree(resolved)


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


def border_colour(path: pathlib.Path):
    width, height, pixels = load_ppm(path)
    scale = min(width // 256, height // 192)
    top = (height - 192 * scale) // 2
    rgb = pixel(pixels, width, width // 2, max(0, top // 2))
    colour = (1 if rgb[2] > 0x80 else 0) | \
             (2 if rgb[0] > 0x80 else 0) | \
             (4 if rgb[1] > 0x80 else 0)
    return colour, rgb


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


def ppm_bytes(width: int, height: int, pixels: bytes) -> bytes:
    if len(pixels) != width * height * 3:
        raise RuntimeError("ppm size mismatch")
    return b"P6\n%d %d\n255\n" % (width, height) + pixels


def bright_fraction(screen: bytes) -> float:
    total = len(screen) // 3
    bright = 0
    for offset in range(0, len(screen), 3):
        if screen[offset] > 128 and screen[offset + 1] > 128 and \
                screen[offset + 2] > 128:
            bright += 1
    return bright / total


def run_case(name: str) -> dict:
    case = CASES[name]
    fixture = case["fixture"]
    out = BASE_OUT / name
    safe_rmtree(out)
    out.mkdir(parents=True)
    vdisk = out / "vdisk"
    vdisk.mkdir()
    shutil.copy2(require(corpus_vdisk(fixture), f"external/vdisk/{fixture}"),
                 vdisk / fixture)
    if fixture != "48.ROM":
        shutil.copy2(require(corpus_vdisk("48.ROM"), "external/vdisk/48.ROM"),
                     vdisk / "48.ROM")
    home = out / "home.img"
    subprocess.run(["truncate", "-s", "256M", str(home)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(home)],
                   check=True, stdout=subprocess.DEVNULL)

    qmp_path = out / "qmp.sock"
    debug_log = out / "debug.log"
    serial_log = out / "serial.log"
    qemu_log = out / "qemu.log"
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
        type_text(command, "run zx48\n")
        deadline = time.time() + 15
        while launch_count(debug_log) <= count and time.time() < deadline:
            time.sleep(0.1)
        if launch_count(debug_log) <= count:
            raise TimeoutError("ZX48 did not launch")
        time.sleep(0.5)
        entry = case.get("command") or "/mnt/vdisk/" + fixture.lower()
        type_text(command, entry + "\n")
        if case.get("settle"):
            time.sleep(case["settle"])

        frame_path = out / "boot.ppm"
        previous = None
        stable = 0
        deadline = time.time() + 15
        while time.time() < deadline:
            time.sleep(0.25)
            command("screendump", {"filename": str(frame_path)})
            colour, _ = border_colour(frame_path)
            if colour != 7:
                previous = None
                stable = 0
                continue
            screen = normalize_screen(frame_path)
            if bright_fraction(screen) < 0.5:
                previous = None
                stable = 0
                continue
            if screen == previous:
                stable += 1
            else:
                stable = 0
            previous = screen
            if stable >= 2:
                break
        else:
            raise AssertionError(
                f"{name}: ROM boot screen did not become stable")
        return {
            "case": name,
            "fixture": fixture,
            "border": 7,
            "sha256": hashlib.sha256(screen).hexdigest(),
            "screen": screen,
        }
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
            if home.exists():
                home.unlink()
            lock = home.with_name(home.name + ".lock")
            if lock.exists():
                lock.unlink()


def main() -> None:
    update = "--update-golden" in sys.argv[1:]
    names = [arg for arg in sys.argv[1:] if arg != "--update-golden"]
    names = names or list(CASES)
    unknown = [name for name in names if name not in CASES]
    if unknown:
        raise SystemExit("unknown cases: " + ", ".join(unknown))
    if update and names != list(CASES):
        raise SystemExit("--update-golden requires all ROM cases")
    for name in names:
        require(corpus_vdisk(CASES[name]["fixture"]),
                f"external/vdisk/{CASES[name]['fixture']}")
    if not update:
        for name in names:
            require(GOLDEN_DIR / CASES[name]["golden"],
                    f"external/golden/{CASES[name]['golden']}")
    BASE_OUT.mkdir(parents=True, exist_ok=True)
    results = []
    screens = []
    for name in names:
        print(f"--- {name} ---", flush=True)
        result = run_case(name)
        screens.append(result.pop("screen"))
        results.append(result)
        print(json.dumps(result), flush=True)
    if update:
        GOLDEN_DIR.mkdir(parents=True, exist_ok=True)
        for name, screen in zip(names, screens):
            golden = GOLDEN_DIR / CASES[name]["golden"]
            golden.write_bytes(ppm_bytes(256, 192, screen))
            print(f"updated {golden.relative_to(ROOT)}", flush=True)
        return
    for name, screen in zip(names, screens):
        golden_path = GOLDEN_DIR / CASES[name]["golden"]
        if not golden_path.exists():
            raise AssertionError(f"missing golden {golden_path}")
        width, height, golden = load_ppm(golden_path)
        if width != 256 or height != 192:
            raise AssertionError(
                f"golden must be 256x192, got {width}x{height}")
        if screen != golden:
            raise AssertionError(f"{name}: screen differs from {golden_path}")
    print(f"ZX48 ROM VM: {len(results)} cases passed", flush=True)


if __name__ == "__main__":
    raise SystemExit(run_main(main))
