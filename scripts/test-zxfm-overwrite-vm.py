#!/usr/bin/env python3
"""End-to-end VM test for ZXFM copy/move overwrite confirmation.

Creates two directories in a fresh FAT16 /HOME. The source directory contains
COPY.TXT, KEEP.TXT and MOVE.TXT; the destination directory contains files with
the same names and different contents. F5 overwrites COPY.TXT, F5 on KEEP.TXT
is declined with N, and F6 overwrites and removes source MOVE.TXT.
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
OUT = ROOT / "build" / "zxfm-overwrite-vm-test"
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
    files = {
        "COPY.TXT": b"new copy",
        "KEEP.TXT": b"new keep",
        "MOVE.TXT": b"new move",
    }
    for name, content in files.items():
        (out / ("new-" + name)).write_bytes(content)
    for path in ("::/SRC", "::/DST"):
        subprocess.run(["mmd", "-i", str(home), path], check=True)
    for name in files:
        subprocess.run(["mcopy", "-o", "-i", str(home),
                        str(out / ("new-" + name)), f"::/SRC/{name}"],
                       check=True)
        (out / ("old-" + name)).write_bytes(b"old " + files[name][4:])
        subprocess.run(["mcopy", "-o", "-i", str(home),
                        str(out / ("old-" + name)), f"::/DST/{name}"],
                       check=True)


def extract(home: pathlib.Path, remote: str, out: pathlib.Path) -> bytes | None:
    result = subprocess.run(["mcopy", "-o", "-i", str(home), remote, str(out)],
                            capture_output=True, text=True)
    if result.returncode != 0:
        return None
    return out.read_bytes()


def key_sleep(command, qcode: str, delay: float = 0.25) -> None:
    send_key(command, qcode)
    time.sleep(delay)


def run_case() -> dict:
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
                          cwd=ROOT, env=env, stdout=log_file, stderr=log_file,
                          start_new_session=True)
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
        type_text(command, "cd /home/src\n")
        time.sleep(0.25)
        type_text(command, "zxfm\n")
        deadline = time.time() + 15
        while launch_count(debug_log) <= count and time.time() < deadline:
            time.sleep(0.1)
        if launch_count(debug_log) <= count:
            raise TimeoutError("ZXFM did not launch")
        time.sleep(1.5)

        # Right panel: /MNT -> / -> HOME -> DST; return to the left SRC panel.
        key_sleep(command, "tab")
        key_sleep(command, "backspace")
        for _ in range(3):
            key_sleep(command, "down", 0.15)
        key_sleep(command, "ret")
        key_sleep(command, "ret")
        key_sleep(command, "tab")
        command("screendump", {"filename": str(OUT / "before.ppm")})

        # Overwrite COPY.TXT.
        key_sleep(command, "f5", 0.6)
        command("screendump", {"filename": str(OUT / "copy-confirm.ppm")})
        key_sleep(command, "y", 1.2)
        command("screendump", {"filename": str(OUT / "copy-after.ppm")})

        # Decline overwrite for KEEP.TXT.
        key_sleep(command, "down", 0.2)
        key_sleep(command, "f5", 0.6)
        key_sleep(command, "n", 0.7)

        # Move and overwrite MOVE.TXT.
        key_sleep(command, "down", 0.2)
        key_sleep(command, "f6", 0.6)
        key_sleep(command, "y", 1.5)
        command("screendump", {"filename": str(OUT / "after.ppm")})
        key_sleep(command, "esc", 0.5)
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

    working = OUT / "extract"
    working.mkdir()
    copy_source = extract(home, "::/SRC/COPY.TXT", working / "copy-source")
    copy_dest = extract(home, "::/DST/COPY.TXT", working / "copy-dest")
    keep_source = extract(home, "::/SRC/KEEP.TXT", working / "keep-source")
    keep_dest = extract(home, "::/DST/KEEP.TXT", working / "keep-dest")
    move_source = extract(home, "::/SRC/MOVE.TXT", working / "move-source")
    move_dest = extract(home, "::/DST/MOVE.TXT", working / "move-dest")
    if copy_source != b"new copy" or copy_dest != b"new copy":
        raise AssertionError("COPY.TXT overwrite was not applied")
    if keep_source != b"new keep" or keep_dest != b"old keep":
        raise AssertionError("declined KEEP.TXT overwrite changed a file")
    if move_source is not None:
        raise AssertionError("MOVE.TXT remained in the source directory")
    if move_dest != b"new move":
        raise AssertionError("MOVE.TXT overwrite was not applied")
    return {"case": "zxfm-overwrite", "copy": "confirmed",
            "keep": "declined", "move": "confirmed"}


def main() -> int:
    result = run_case()
    print(json.dumps(result), flush=True)
    print("ZXFM overwrite confirmation VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
