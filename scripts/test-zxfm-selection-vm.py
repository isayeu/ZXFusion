#!/usr/bin/env python3
"""End-to-end VM test for ZXFM editor selection and clipboard operations.

Selects text with Shift+arrows, copies with Ctrl+Insert, pastes with
Shift+Insert, cuts with Shift+Delete and replaces a selection by typing.
"""

from __future__ import annotations

import json
import os
import pathlib
import shutil
import socket
import subprocess
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "zxfm-selection-vm-test"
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


def send_key(command, qcode: str, hold: int = 70) -> None:
    command("send-key", {"keys": [
        {"type": "qcode", "data": qcode}], "hold-time": hold})


def send_combo(command, first: str, second: str, hold: int = 90) -> None:
    command("send-key", {"keys": [
        {"type": "qcode", "data": first},
        {"type": "qcode", "data": second}], "hold-time": hold})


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
        time.sleep(0.30)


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


def select_right(command, count: int) -> None:
    for _ in range(count):
        send_combo(command, "shift", "right")
        time.sleep(0.32)


def run_case() -> dict:
    if OUT.exists():
        safe_rmtree(OUT)
    OUT.mkdir(parents=True)
    vdisk = OUT / "vdisk"
    vdisk.mkdir()
    home = OUT / "home.img"
    make_home(home)
    source = OUT / "EDIT.TXT"
    source.write_bytes(b"abcdef")
    subprocess.run(["mcopy", "-o", "-i", str(home), str(source),
                    "::/EDIT.TXT"], check=True)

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
            time.sleep(0.32)
        else:
            raise TimeoutError("timed out waiting for boot")
        time.sleep(1.0)
        deadline = time.time() + 20
        while not qmp_path.exists() and time.time() < deadline:
            time.sleep(0.32)
        sock, command = qmp_connect(qmp_path)
        count = launch_count(debug_log)
        type_text(command, "cd /home\n")
        time.sleep(0.55)
        type_text(command, "zxfm\n")
        deadline = time.time() + 15
        while launch_count(debug_log) <= count and time.time() < deadline:
            time.sleep(0.32)
        if launch_count(debug_log) <= count:
            raise TimeoutError("ZXFM did not launch")
        time.sleep(1.5)
        key_event(command, "f4", True)
        time.sleep(0.32)
        key_event(command, "f4", False)
        time.sleep(0.45)
        key_event(command, "f4", False)
        time.sleep(2.0)

        # Select and copy "abc".
        send_key(command, "home", 80)
        time.sleep(0.32)
        select_right(command, 3)
        command("screendump", {"filename": str(OUT / "selection.ppm")})
        send_combo(command, "ctrl", "insert")
        time.sleep(0.55)

        # Paste at end, cut the leading "abc", paste again at end.
        send_key(command, "end", 80)
        time.sleep(0.32)
        send_combo(command, "shift", "insert")
        time.sleep(0.55)
        send_key(command, "home", 80)
        time.sleep(0.32)
        select_right(command, 3)
        send_combo(command, "shift", "delete")
        time.sleep(0.55)
        send_key(command, "end", 80)
        time.sleep(0.32)
        send_combo(command, "shift", "insert")
        time.sleep(0.55)

        # Replace the leading "def" by typing "x" over a selection.
        send_key(command, "home", 80)
        time.sleep(0.32)
        select_right(command, 3)
        type_text(command, "x")
        time.sleep(0.45)
        send_key(command, "f2", 80)
        time.sleep(1.0)
        command("screendump", {"filename": str(OUT / "saved.ppm")})
        send_key(command, "esc", 80)
        time.sleep(1.0)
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

    edited = OUT / "EDIT.TXT"
    subprocess.run(["mcopy", "-o", "-i", str(home), "::/EDIT.TXT",
                    str(edited)], check=True)
    actual = edited.read_bytes()
    if actual != b"xabcabc":
        raise AssertionError(
            f"selection/clipboard result {actual!r}, expected b'xabcabc'")
    return {"case": "zxfm-selection", "file": "EDIT.TXT", "bytes": len(actual),
            "clipboard": True}


def main() -> int:
    result = run_case()
    print(json.dumps(result), flush=True)
    print("ZXFM editor selection/clipboard VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
