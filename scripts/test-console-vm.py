#!/usr/bin/env python3
"""End-to-end VM test for local text virtual consoles.

Boots the kernel shell with two HOME directories, switches between consoles
with Ctrl+Alt+F1/F2 and the shell CONSOLE command, verifies that screen
contents survive switching, and checks that each console keeps its own
current directory.
"""

from __future__ import annotations

import json
import os
import pathlib
import shutil
import socket
import subprocess
import time
from collections import Counter

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "console-vm-test"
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


def key_event(command, qcode: str, down: bool) -> None:
    command("input-send-event", {"events": [
        {"type": "key", "data": {
            "down": down,
            "key": {"type": "qcode", "data": qcode},
        }}]})


def send_combo(command, keys: list[str]) -> None:
    for key in keys:
        key_event(command, key, True)
    time.sleep(0.06)
    for key in reversed(keys):
        key_event(command, key, False)
    time.sleep(0.2)


def type_text(command, text: str) -> None:
    for char in text:
        send_key(command, QCODES.get(char, char.lower()), 50)
        time.sleep(0.25)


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
    for name, directory, marker in (
        ("a", "A", b"MARKER A\n"),
        ("b", "B", b"MARKER B\n"),
    ):
        subprocess.run(["mmd", "-i", str(path), f"::/{directory}"], check=True)
        source = OUT / f"marker-{name}.txt"
        source.write_bytes(marker)
        subprocess.run(["mcopy", "-o", "-i", str(path), str(source),
                        f"::/{directory}/MARK.TXT"], check=True)


def extract(home: pathlib.Path, path: str, out: pathlib.Path) -> bytes | None:
    target = out / path.replace("/", "_")
    result = subprocess.run(
        ["mcopy", "-o", "-i", str(home), f"::{path}", str(target)],
        capture_output=True, text=True)
    if result.returncode != 0:
        return None
    return target.read_bytes()


def load_ppm(path: pathlib.Path):
    data = path.read_bytes()
    magic, dimensions, maximum, pixels = data.split(b"\n", 3)
    if magic != b"P6" or maximum != b"255":
        raise RuntimeError(f"unexpected PPM format in {path}")
    width, height = map(int, dimensions.split())
    if len(pixels) != width * height * 3:
        raise RuntimeError(f"truncated screendump {path}")
    return width, height, pixels


def content(path: pathlib.Path) -> bytes:
    width, height, pixels = load_ppm(path)
    top = 92
    bottom = min(height - 100, 700)
    if bottom <= top:
        raise RuntimeError("console is too small for the screen comparison")
    return b"".join(pixels[y * width * 3:(y + 1) * width * 3]
                    for y in range(top, bottom))


def ink_count(path: pathlib.Path) -> int:
    width, height, pixels = load_ppm(path)
    top = 92
    bottom = min(height - 100, 700)
    counts = Counter()
    for y in range(top, bottom):
        row = pixels[y * width * 3:(y + 1) * width * 3]
        for offset in range(0, len(row), 3):
            counts[row[offset:offset + 3]] += 1
    if not counts:
        return 0
    background = counts.most_common(1)[0][0]
    return sum(counts.values()) - counts[background]


def capture(command, path: pathlib.Path) -> None:
    time.sleep(0.35)
    command("screendump", {"filename": str(path)})


def wait_for_debug(path: pathlib.Path, marker: str, timeout: float = 20.0) -> None:
    deadline = time.time() + timeout
    while time.time() < deadline:
        if path.exists() and marker in path.read_text(errors="replace"):
            return
        time.sleep(0.1)
    raise TimeoutError(f"timed out waiting for debug marker {marker!r}")


def run_case() -> dict:
    if OUT.exists():
        safe_rmtree(OUT)
    OUT.mkdir(parents=True)
    vdisk = OUT / "vdisk"
    vdisk.mkdir()
    home = OUT / "home.img"
    make_home(home)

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
    vm = subprocess.Popen(
        ["scripts/run-qemu.sh", str(ROOT / "build" / "ZXFusion.img")],
        cwd=ROOT, env=env, stdout=log_file, stderr=log_file,
        start_new_session=True)
    sock = None
    command = None
    try:
        deadline = time.time() + 90
        while time.time() < deadline:
            if vm.poll() is not None:
                raise RuntimeError(f"VM exited before boot; inspect {qemu_log}")
            if debug_log.exists():
                boot_text = debug_log.read_text(errors="replace")
                if ("persistent HOME mounted as FAT16" in boot_text and
                        "SSH ED25519 PUBLIC KEY AUTH ENABLED" in boot_text):
                    break
            time.sleep(0.1)
        else:
            raise TimeoutError("timed out waiting for boot")
        time.sleep(1.5)
        deadline = time.time() + 20
        while not qmp_path.exists() and time.time() < deadline:
            time.sleep(0.1)
        sock, command = qmp_connect(qmp_path)

        type_text(command, "clear\n")
        time.sleep(0.5)
        type_text(command, "cd /home/a\n")
        time.sleep(0.4)
        type_text(command, "cat mark.txt\n")
        time.sleep(1.2)
        capture(command, OUT / "one.ppm")

        send_combo(command, ["ctrl", "alt", "f2"])
        type_text(command, "clear\n")
        time.sleep(0.5)
        type_text(command, "cd /home/b\n")
        time.sleep(0.4)
        type_text(command, "cat mark.txt\n")
        time.sleep(1.2)
        capture(command, OUT / "two.ppm")

        send_combo(command, ["ctrl", "alt", "f1"])
        capture(command, OUT / "one-back.ppm")
        send_combo(command, ["ctrl", "alt", "f2"])
        capture(command, OUT / "two-back.ppm")

        send_combo(command, ["ctrl", "alt", "f1"])
        type_text(command, "console 2\n")
        time.sleep(0.5)
        send_combo(command, ["ctrl", "alt", "f1"])
        type_text(command, "cp mark.txt proof.txt\n")
        time.sleep(0.5)
        send_combo(command, ["ctrl", "alt", "f2"])
        send_key(command, "up", 60)
        time.sleep(0.1)
        send_key(command, "ret", 60)
        time.sleep(0.5)
        type_text(command, "cp mark.txt out.txt\n")
        time.sleep(0.5)
        send_combo(command, ["ctrl", "alt", "f1"])
        type_text(command, "cp mark.txt out.txt\n")
        time.sleep(0.5)
        type_text(command, "help\n")
        time.sleep(0.5)
        type_text(command, "help\n")
        time.sleep(0.6)
        capture(command, OUT / "scroll-live.ppm")
        send_key(command, "pgup", 80)
        capture(command, OUT / "scroll-up.ppm")
        send_key(command, "pgdn", 80)
        capture(command, OUT / "scroll-back.ppm")
        capture(command, OUT / "pre-app.ppm")
        type_text(command, "zxfm\n")
        wait_for_debug(debug_log, "entering user application from shell")
        time.sleep(0.6)
        send_key(command, "esc", 60)
        wait_for_debug(debug_log, "user application pages released")
        time.sleep(0.4)
        capture(command, OUT / "app-live.ppm")
        send_key(command, "pgup", 80)
        capture(command, OUT / "app-scroll.ppm")
        send_key(command, "pgdn", 80)
        capture(command, OUT / "app-back.ppm")
    finally:
        try:
            if sock is not None and command is not None:
                try:
                    command("quit")
                except Exception:
                    pass
                sock.close()
        finally:
            try:
                os.killpg(os.getpgid(vm.pid), 15)
                vm.wait(timeout=10)
            except Exception:
                try:
                    os.killpg(os.getpgid(vm.pid), 9)
                except Exception:
                    pass
            log_file.close()

    log = debug_log.read_text(errors="replace")
    if "virtual console storage unavailable" in log:
        raise AssertionError("virtual console storage was not allocated")
    if "cannot read shell history file" in log or \
            "shell history write failed" in log:
        raise AssertionError("per-console history files were not writable")
    if log.count("active console 1") < 3 or log.count("active console 2") < 3:
        raise AssertionError("not all console switches were recorded")

    one = content(OUT / "one.ppm")
    two = content(OUT / "two.ppm")
    one_back = content(OUT / "one-back.ppm")
    two_back = content(OUT / "two-back.ppm")
    if one == two:
        raise AssertionError("console markers were not distinct")
    if one != one_back or two != two_back:
        raise AssertionError("console screen was not preserved across switching")
    live = content(OUT / "scroll-live.ppm")
    scrolled = content(OUT / "scroll-up.ppm")
    restored = content(OUT / "scroll-back.ppm")
    if live == scrolled or live != restored:
        raise AssertionError("console scrollback did not preserve the live screen")
    app_live = content(OUT / "app-live.ppm")
    app_scroll = content(OUT / "app-scroll.ppm")
    app_back = content(OUT / "app-back.ppm")
    if app_live == app_scroll or app_live != app_back:
        raise AssertionError("shell scrollback was lost across an application")
    if ink_count(OUT / "app-live.ppm") * 2 < ink_count(OUT / "pre-app.ppm"):
        raise AssertionError("shell screen was not restored after an application")

    working = OUT / "extract"
    working.mkdir()
    a_out = extract(home, "/A/OUT.TXT", working)
    b_out = extract(home, "/B/OUT.TXT", working)
    if a_out != b"MARKER A\n" or b_out != b"MARKER B\n":
        raise AssertionError("consoles did not keep independent directories")
    a_proof = extract(home, "/A/PROOF.TXT", working)
    b_proof = extract(home, "/B/PROOF.TXT", working)
    if a_proof != b"MARKER A\n" or b_proof is not None:
        raise AssertionError("command history leaked between consoles")
    return {"case": "console", "command_switch": True,
            "keyboard_switch": True, "screen_preserved": True,
            "cwd_isolated": True, "history_isolated": True,
            "scrollback": True, "scrollback_app": True,
            "screen_restored": True}


def main() -> int:
    result = run_case()
    print(json.dumps(result), flush=True)
    print("Text console VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
