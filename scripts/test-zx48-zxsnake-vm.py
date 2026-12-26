#!/usr/bin/env python3
"""VM corpus test for the MIT-licensed ZX Snake TAP game.

Loads ZXSNAKE.TAP through ZXFM, checks the menu screen, selects QAOP, lets a
no-input run lose all three lives, waits for GAME OVER, then sends a key to
return to the same menu.  The game-over "PRESS ANY KEY" row is compared as a
small golden crop because the "GAME OVER!" row flashes; the menu is checked
as a full 256x192 frame.  QEMU PC-speaker audio is captured and checked for
non-silent output.
"""

from __future__ import annotations

import json
import os
import pathlib
import shutil
import socket
import struct
import subprocess
import time

from corpus import golden, golden_dir, require, run_main, vdisk as corpus_vdisk

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "zx48-zxsnake-vm-test"
GOLDEN_DIR = golden_dir()
MENU_GOLDEN = GOLDEN_DIR / "ZXSNAKE_MENU.PPM"
OVER_GOLDEN = GOLDEN_DIR / "ZXSNAKE_OVER.PPM"
OVER_CROP = (72, 112, 176, 120)  # "PRESS ANY KEY" on character row 14
QCODES = {
    " ": "spc",
    "\n": "ret",
    "/": "slash",
    ".": "dot",
    "-": "minus",
}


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


def send_key(command, qcode: str, hold: int = 50) -> None:
    command("send-key", {"keys": [
        {"type": "qcode", "data": qcode}], "hold-time": hold})


def type_text(command, text: str) -> None:
    for char in text:
        send_key(command, QCODES.get(char, char.lower()), 45)
        time.sleep(0.05)


def launch_count(log_path: pathlib.Path) -> int:
    if not log_path.exists():
        return 0
    return log_path.read_text(errors="replace").count(
        "entering user application from shell")


def safe_rmtree(path: pathlib.Path) -> None:
    resolved = path.resolve()
    base = OUT.resolve()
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


def normalize_screen(path: pathlib.Path) -> bytes:
    from PIL import Image

    image = Image.open(path).convert("RGB")
    width, height = image.size
    scale = min(width // 256, height // 192)
    if scale < 1:
        raise RuntimeError(f"screen too small: {width}x{height}")
    left = (width - 256 * scale) // 2
    top = (height - 192 * scale) // 2
    output = bytearray()
    for y in range(192):
        for x in range(256):
            output.extend(image.getpixel(
                (left + x * scale + scale // 2,
                 top + y * scale + scale // 2)))
    return bytes(output)


def screen_crop(screen: bytes, x0: int, y0: int, x1: int, y1: int) -> bytes:
    return b"".join(
        screen[(y * 256 + x0) * 3:(y * 256 + x1) * 3]
        for y in range(y0, y1))


def ppm_bytes(width: int, height: int, pixels: bytes) -> bytes:
    if len(pixels) != width * height * 3:
        raise RuntimeError("ppm size mismatch")
    return b"P6\n%d %d\n255\n" % (width, height) + pixels


def load_reference(path: pathlib.Path) -> bytes:
    width, height, pixels = load_ppm(path)
    if width != 256 or height != 192:
        raise RuntimeError(f"reference must be 256x192, got {width}x{height}")
    return pixels


def read_qemu_wav(path: pathlib.Path):
    data = path.read_bytes()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise RuntimeError("not a RIFF/WAVE capture")
    position = 12
    fmt = None
    raw = None
    while position + 8 <= len(data):
        chunk = data[position:position + 4]
        size = int.from_bytes(data[position + 4:position + 8], "little")
        body = position + 8
        if chunk == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", data, body)
        elif chunk == b"data":
            raw = data[body:] if size == 0 or body + size > len(data) \
                else data[body:body + size]
            break
        position = body + size + (size & 1)
    if fmt is None or raw is None:
        raise RuntimeError("capture lacks fmt/data chunks")
    if fmt[1] != 2 or fmt[2] != 44100 or fmt[5] != 16:
        raise RuntimeError(f"unexpected capture format: {fmt}")
    frames = len(raw) // 4
    values = struct.unpack("<" + "h" * (frames * 2), raw[:frames * 4])
    return fmt[2], list(values[0::2])


def wait_for_launch(log_path: pathlib.Path, count: int) -> None:
    deadline = time.time() + 20
    while launch_count(log_path) <= count and time.time() < deadline:
        time.sleep(0.1)
    if launch_count(log_path) <= count:
        raise TimeoutError("application did not launch")


def prepare_home(path: pathlib.Path, rom: pathlib.Path) -> None:
    subprocess.run(["truncate", "-s", "256M", str(path)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(path)],
                   check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["mcopy", "-o", "-i", str(path),
                    str(rom), "::/48.ROM"],
                   check=True)


def run_case(rom: pathlib.Path, game: pathlib.Path) -> dict:
    out = OUT / "zxsnake"
    safe_rmtree(out)
    out.mkdir(parents=True)
    vdisk = out / "vdisk"
    vdisk.mkdir()
    shutil.copy2(game, vdisk / "ZXSNAKE.TAP")
    home = out / "home.img"
    prepare_home(home, rom)

    qmp_path = out / "qmp.sock"
    debug_log = out / "debug.log"
    serial_log = out / "serial.log"
    qemu_log = out / "qemu.log"
    audio_path = out / "pcspk.wav"
    frame_path = out / "frame.ppm"
    env = dict(os.environ)
    env.update({
        "HEADLESS": "1",
        "ZXFUSION_VDISK_DIR": str(vdisk),
        "ZXFUSION_HOME_IMAGE": str(home),
        "ZXFUSION_AUDIO_DRIVER": "wav",
        "ZXFUSION_AUDIO_WAV": str(audio_path),
        "ZXFUSION_PCM_DEVICE": "none",
        "ZXFUSION_QMP_SOCKET": str(qmp_path),
        "ZXFUSION_DEBUG_LOG": str(debug_log),
        "ZXFUSION_SERIAL_LOG": str(serial_log),
        "ZXFUSION_SSH_HOST_PORT": str(free_port()),
        "ZXFUSION_NET_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT": str(free_port()),
    })

    menu_reference = load_reference(MENU_GOLDEN)
    over_reference = load_reference(OVER_GOLDEN)
    over_reference_crop = screen_crop(over_reference, *OVER_CROP)

    log_file = open(qemu_log, "w")
    vm = subprocess.Popen(["scripts/run-qemu.sh", str(ROOT / "build" /
                                                       "ZXFusion.img")],
                          cwd=ROOT, env=env, stdout=log_file, stderr=log_file)
    sock = None
    command = None
    states = []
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
        type_text(command, "cd /mnt/vdisk\n")
        type_text(command, "zxfm\n")
        wait_for_launch(debug_log, count)
        time.sleep(0.8)
        count = launch_count(debug_log)
        send_key(command, "ret", 80)
        wait_for_launch(debug_log, count)

        def capture():
            command("screendump", {"filename": str(frame_path)})
            return normalize_screen(frame_path)

        def wait_for_menu(seconds: float) -> bytes:
            deadline = time.time() + seconds
            while time.time() < deadline:
                screen = capture()
                if screen == menu_reference:
                    return screen
                time.sleep(0.25)
            raise TimeoutError("ZX Snake menu did not stabilize")

        def wait_for_gameover(seconds: float) -> bytes:
            deadline = time.time() + seconds
            while time.time() < deadline:
                screen = capture()
                if screen_crop(screen, *OVER_CROP) == over_reference_crop:
                    return screen
                time.sleep(0.25)
            raise TimeoutError("ZX Snake did not reach GAME OVER")

        wait_for_menu(20)
        states.append("menu")

        send_key(command, "1", 80)
        time.sleep(0.5)
        over = wait_for_gameover(40)
        states.append("over")
        (out / "over.ppm").write_bytes(ppm_bytes(256, 192, over))

        # Let the game-over melody finish before wait_key() accepts a press.
        time.sleep(6.0)
        send_key(command, "spc", 80)
        wait_for_menu(15)
        states.append("menu")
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
                try:
                    vm.wait(timeout=5)
                except subprocess.TimeoutExpired:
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

    rate, samples = read_qemu_wav(audio_path)
    peak = max((abs(value) for value in samples), default=0)
    active = sum(1 for value in samples if abs(value) > 64)
    if peak == 0 or active < 1000:
        raise AssertionError(
            f"no beeper audio captured (peak={peak}, active={active})")
    return {
        "case": "zxsnake",
        "fixture": "ZXSNAKE.TAP",
        "states": states,
        "audio_rate": rate,
        "audio_peak": peak,
        "audio_active": active,
    }


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    rom = require(corpus_vdisk("48.ROM"), "external/vdisk/48.ROM")
    game = require(corpus_vdisk("ZXSNAKE.TAP"), "external/vdisk/ZXSNAKE.TAP")
    require(golden("ZXSNAKE_MENU.PPM"), "external/golden/ZXSNAKE_MENU.PPM")
    require(golden("ZXSNAKE_OVER.PPM"), "external/golden/ZXSNAKE_OVER.PPM")
    result = run_case(rom, game)
    print(json.dumps(result), flush=True)
    print("ZX48 external TAP corpus VM: 1 case passed", flush=True)


if __name__ == "__main__":
    raise SystemExit(run_main(main))
