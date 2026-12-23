#!/usr/bin/env python3
"""End-to-end VM test for the ZXFM F4 ASCII text editor.

Boots with a fresh FAT16 /HOME containing EDIT.TXT with content "hello",
launches ZXFM, opens the file with F4, appends text, inserts a second line,
saves with F2, exits with Esc and checks the bytes written back to the image.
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
OUT = ROOT / "build" / "zxfm-editor-vm-test"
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


def run_case() -> dict:
    out = OUT
    if out.exists():
        safe_rmtree(out)
    out.mkdir(parents=True)
    vdisk = out / "vdisk"
    vdisk.mkdir()
    home = out / "home.img"
    make_home(home)
    source = out / "EDIT.TXT"
    source.write_bytes(b"hello")
    subprocess.run(["mcopy", "-o", "-i", str(home), str(source),
                    "::/EDIT.TXT"], check=True)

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
        command("screendump", {"filename": str(out / "editor.ppm")})
        time.sleep(1.0)
        command("screendump", {"filename": str(out / "editor2.ppm")})
        if (out / "editor.ppm").read_bytes() != \
                (out / "editor2.ppm").read_bytes():
            raise AssertionError("editor screen changed while idle")
        send_key(command, "end", 80)
        time.sleep(0.1)
        type_text(command, " world")
        send_key(command, "ret", 80)
        type_text(command, "second line")
        time.sleep(1.0)
        send_key(command, "f2", 80)
        time.sleep(2.0)
        command("screendump", {"filename": str(out / "saved.ppm")})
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

    result = out / "EDIT.TXT"
    subprocess.run(["mcopy", "-o", "-i", str(home), "::/EDIT.TXT",
                    str(result)], check=True)
    expected = b"hello world\nsecond line"
    actual = result.read_bytes()
    if actual != expected:
        raise AssertionError(
            f"edited text mismatch: expected {expected!r}, got {actual!r} "
            f"(inspect {out})")
    return {"case": "edit", "file": "EDIT.TXT", "bytes": len(actual),
            "saved": True}


def main() -> None:
    print("--- edit ---", flush=True)
    result = run_case()
    print(json.dumps(result), flush=True)
    print("ZXFM editor VM: 1 cases passed", flush=True)


if __name__ == "__main__":
    main()
