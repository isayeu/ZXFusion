#!/usr/bin/env python3
"""End-to-end VM test for independent per-console user-space shells."""

from __future__ import annotations

import json
import os
import pathlib
import shutil
import socket
import subprocess
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "console-shell-vm-test"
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


def make_home(path: pathlib.Path) -> None:
    subprocess.run(["truncate", "-s", "256M", str(path)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(path)],
                   check=True, stdout=subprocess.DEVNULL)
    for directory, marker in (("A", b"MARKER A\n"), ("B", b"MARKER B\n")):
        subprocess.run(["mmd", "-i", str(path), f"::/{directory}"], check=True)
        source = OUT / f"marker-{directory}.txt"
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


def wait_for_debug(path: pathlib.Path, marker: str, timeout: float = 20.0) -> None:
    deadline = time.time() + timeout
    while time.time() < deadline:
        if path.exists() and marker in path.read_text(errors="replace"):
            return
        time.sleep(0.1)
    raise TimeoutError(f"timed out waiting for debug marker {marker!r}")


def wait_for_debug_count(path: pathlib.Path, marker: str, count: int,
                         timeout: float = 20.0) -> None:
    deadline = time.time() + timeout
    while time.time() < deadline:
        if path.exists() and path.read_text(errors="replace").count(marker) >= count:
            return
        time.sleep(0.1)
    raise TimeoutError(
        f"timed out waiting for {count} occurrences of debug marker {marker!r}")


def run_case() -> dict:
    if OUT.exists():
        shutil.rmtree(OUT)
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

        type_text(command, "ushell\n")
        wait_for_debug_count(debug_log, "user shell started on console 1", 1)
        time.sleep(0.8)
        type_text(command, "cd /home/a\n")
        type_text(command, "cp mark.txt alive.txt\n")
        time.sleep(0.4)
        send_combo(command, ["ctrl", "alt", "f2"])
        wait_for_debug_count(debug_log, "active console 2", 1)
        time.sleep(0.5)
        type_text(command, "ushell\n")
        wait_for_debug_count(debug_log, "user shell started on console 2", 1)
        time.sleep(0.8)
        type_text(command, "cd /home/b\n")
        type_text(command, "cp mark.txt alive2.txt\n")
        type_text(command, "exit\n")
        wait_for_debug_count(debug_log, "user shell exited on console 2", 1)
        time.sleep(0.5)
        type_text(command, "console 1\n")
        wait_for_debug_count(debug_log, "active console 1", 1)
        time.sleep(0.6)
        type_text(command, "cp mark.txt after.txt\n")
        time.sleep(0.4)
        type_text(command, "zxfm\n")
        time.sleep(1.0)
        send_combo(command, ["ctrl", "alt", "f2"])
        wait_for_debug_count(debug_log, "active console 2", 2)
        time.sleep(0.4)
        send_combo(command, ["ctrl", "alt", "f1"])
        wait_for_debug_count(debug_log, "active console 1", 2)
        time.sleep(0.5)
        send_key(command, "esc", 60)
        time.sleep(1.0)
        type_text(command, "exit\n")
        wait_for_debug_count(debug_log, "user shell exited on console 1", 1)
        time.sleep(0.4)
        type_text(command, "ushell\n")
        wait_for_debug_count(debug_log, "user shell started on console 1", 2)
        time.sleep(0.8)
        type_text(command, "exit\n")
        wait_for_debug_count(debug_log, "user shell exited on console 1", 2)
    finally:
        try:
            if sock is not None:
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

    working = OUT / "extract"
    working.mkdir()
    alive = extract(home, "/A/ALIVE.TXT", working)
    after = extract(home, "/A/AFTER.TXT", working)
    alive2 = extract(home, "/B/ALIVE2.TXT", working)
    wrong = extract(home, "/B/AFTER.TXT", working)
    if alive != b"MARKER A\n" or after != b"MARKER A\n":
        raise AssertionError("console 1 shell did not retain its working directory")
    if alive2 != b"MARKER B\n":
        raise AssertionError("console 2 shell did not keep independent state")
    if wrong is not None:
        raise AssertionError("console state leaked between virtual consoles")
    return {"case": "console-shell", "console1_shell": True,
            "console2_shell": True, "switch_while_running": True,
            "child_pause_resume": True, "resume_cwd": True, "exit": True}


def main() -> int:
    result = run_case()
    print(json.dumps(result), flush=True)
    print("Per-console user shell VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
