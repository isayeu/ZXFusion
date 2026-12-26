#!/usr/bin/env python3
"""VM corpus test for the MIT-licensed ZX Dino game.

Loads ZXDINO.Z80 through ZXFM, lets the game finish a no-input run and reach
GAME OVER, waits for its self-playing DEMO, interrupts that demo to verify the
title screen, and then verifies that the idle timeout starts the DEMO again.
The animated cloud layer is deliberately excluded from the golden comparison:
the stable message rows are checked against full golden reference frames.
QEMU PC-speaker audio is also captured and checked for non-silent output.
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
OUT = ROOT / "build" / "zx48-zxdino-vm-test"
GOLDEN_DIR = golden_dir()
GOLDENS = {
    "wait": "ZXDINO_WAIT.PPM",
    "demo": "ZXDINO_DEMO.PPM",
    "over": "ZXDINO_OVER.PPM",
}
MESSAGE_X0 = 64
MESSAGE_X1 = 192
MESSAGE_Y0 = 64
MESSAGE_Y1 = 88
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


def message_region(screen: bytes) -> bytes:
    return b"".join(
        screen[(y * 256 + MESSAGE_X0) * 3:(y * 256 + MESSAGE_X1) * 3]
        for y in range(MESSAGE_Y0, MESSAGE_Y1))


def ppm_bytes(width: int, height: int, pixels: bytes) -> bytes:
    if len(pixels) != width * height * 3:
        raise RuntimeError("ppm size mismatch")
    return b"P6\n%d %d\n255\n" % (width, height) + pixels


def load_golden_messages() -> dict[str, bytes]:
    messages = {}
    for name, filename in GOLDENS.items():
        width, height, pixels = load_ppm(GOLDEN_DIR / filename)
        if width != 256 or height != 192:
            raise RuntimeError(
                f"golden must be 256x192, got {width}x{height}")
        messages[name] = message_region(pixels)
    return messages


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
    out = OUT / "zxdino"
    safe_rmtree(out)
    out.mkdir(parents=True)
    vdisk = out / "vdisk"
    vdisk.mkdir()
    shutil.copy2(game, vdisk / "ZXDINO.Z80")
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

    golden_messages = load_golden_messages()
    state_by_message = {pixels: name
                        for name, pixels in golden_messages.items()}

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
        time.sleep(0.6)

        def capture():
            command("screendump", {"filename": str(frame_path)})
            screen = normalize_screen(frame_path)
            state = state_by_message.get(message_region(screen))
            return state, screen

        def press_space():
            send_key(command, "spc", 80)
            time.sleep(0.6)

        def wait_for_state(expected: str, seconds: float) -> bytes:
            deadline = time.time() + seconds
            while time.time() < deadline:
                state, screen = capture()
                if state == expected:
                    return screen
                time.sleep(0.2)
            raise TimeoutError(f"did not reach {expected} state")

        def save_screen(name: str, screen: bytes) -> None:
            (out / f"{name}.ppm").write_bytes(ppm_bytes(256, 192, screen))

        # The launch key normally starts a run. If the game is on its title or
        # in the attract demo instead, press SPACE to reach a run; keep going
        # until the no-input run reaches GAME OVER.
        deadline = time.time() + 40
        while time.time() < deadline:
            state, screen = capture()
            if state == "over":
                states.append("over")
                save_screen("over", screen)
                break
            if state in ("wait", "demo"):
                press_space()
            time.sleep(0.2)
        else:
            raise TimeoutError("did not reach GAME OVER")

        demo = wait_for_state("demo", 15)
        states.append("demo")
        save_screen("demo", demo)

        press_space()
        wait = wait_for_state("wait", 5)
        states.append("wait")
        save_screen("wait", wait)

        demo = wait_for_state("demo", 15)
        states.append("demo")
        save_screen("demo2", demo)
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
        "case": "zxdino",
        "fixture": "ZXDINO.Z80",
        "states": states,
        "audio_rate": rate,
        "audio_peak": peak,
        "audio_active": active,
    }


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    rom = require(corpus_vdisk("48.ROM"), "external/vdisk/48.ROM")
    game = require(corpus_vdisk("ZXDINO.Z80"), "external/vdisk/ZXDINO.Z80")
    for name, filename in GOLDENS.items():
        require(golden(filename), f"external/golden/{filename}")
    result = run_case(rom, game)
    print(json.dumps(result), flush=True)
    print("ZX48 external corpus VM: 1 case passed", flush=True)


if __name__ == "__main__":
    raise SystemExit(run_main(main))
