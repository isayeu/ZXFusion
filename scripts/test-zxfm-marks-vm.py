#!/usr/bin/env python3
"""End-to-end VM test for ZXFM mark/session persistence.

Runs ZXFM twice against a temporary HOME.  The first run marks a file and
exits; the second run must restore that mark and write it back on exit.  The
saved binary state in /HOME/ZXFM.STA is then parsed.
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

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "zxfm-marks-vm-test"
STATE_PATH = "::/ZXFM.STA"
STATE_SIZE = 16564
STATE_MAGIC = 0x5A584644
STATE_VERSION = 1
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
    stream.readline()

    def command(name, arguments=None):
        stream.write((json.dumps({"execute": name,
                                  "arguments": arguments or {}}) + "\n").encode())
        while True:
            obj = json.loads(stream.readline())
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


def log_count(path: pathlib.Path, marker: str) -> int:
    if not path.exists():
        return 0
    return path.read_text(errors="replace").count(marker)


def safe_rmtree(path: pathlib.Path) -> None:
    resolved = path.resolve()
    base = OUT.resolve()
    if resolved != base and base not in resolved.parents:
        raise RuntimeError(f"refusing to remove {resolved}")
    if resolved.exists():
        shutil.rmtree(resolved)


def run_case() -> dict:
    if OUT.exists():
        safe_rmtree(OUT)
    OUT.mkdir(parents=True)
    vdisk = OUT / "vdisk"
    vdisk.mkdir()
    home = OUT / "home.img"
    subprocess.run(["truncate", "-s", "64M", str(home)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(home)],
                   check=True, stdout=subprocess.DEVNULL)
    for name, payload in (("MARK1.TXT", b"first mark\n"),
                          ("MARK2.TXT", b"second mark\n")):
        source = OUT / name
        source.write_bytes(payload)
        subprocess.run(["mcopy", "-o", "-i", str(home), str(source),
                        f"::/{name}"], check=True)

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

        type_text(command, "cd /home\n")
        time.sleep(0.25)
        launches = log_count(debug_log, "entering user application from shell")
        type_text(command, "zxfm\n")
        deadline = time.time() + 15
        while (log_count(debug_log, "entering user application from shell") <=
               launches and time.time() < deadline):
            time.sleep(0.1)
        if log_count(debug_log, "entering user application from shell") <= launches:
            raise TimeoutError("ZXFM did not launch the first time")
        time.sleep(1.5)
        send_key(command, "spc", 80)
        time.sleep(0.5)
        exits = log_count(debug_log, "user application exited")
        send_key(command, "esc", 80)
        deadline = time.time() + 10
        while (log_count(debug_log, "user application exited") <= exits and
               time.time() < deadline):
            time.sleep(0.1)
        if log_count(debug_log, "user application exited") <= exits:
            raise TimeoutError("ZXFM did not exit the first time")
        time.sleep(0.5)

        launches = log_count(debug_log, "entering user application from shell")
        type_text(command, "zxfm\n")
        deadline = time.time() + 15
        while (log_count(debug_log, "entering user application from shell") <=
               launches and time.time() < deadline):
            time.sleep(0.1)
        if log_count(debug_log, "entering user application from shell") <= launches:
            raise TimeoutError("ZXFM did not launch the second time")
        time.sleep(1.5)
        exits = log_count(debug_log, "user application exited")
        send_key(command, "esc", 80)
        deadline = time.time() + 10
        while (log_count(debug_log, "user application exited") <= exits and
               time.time() < deadline):
            time.sleep(0.1)
        if log_count(debug_log, "user application exited") <= exits:
            raise TimeoutError("ZXFM did not exit the second time")
        time.sleep(0.5)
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

    state_file = OUT / "STATE"
    subprocess.run([
        "mcopy", "-o", "-i", str(home), STATE_PATH, str(state_file),
    ], check=True)
    state = state_file.read_bytes()
    if len(state) != STATE_SIZE:
        raise AssertionError(
            f"unexpected ZXFM state size {len(state)}, expected {STATE_SIZE}")
    magic, version, active_panel = struct.unpack_from("<III", state, 0)
    paths = [state[12:76].split(b"\0", 1)[0],
             state[76:140].split(b"\0", 1)[0]]
    selected = [state[140:156].split(b"\0", 1)[0],
                state[156:172].split(b"\0", 1)[0]]
    marked_count = struct.unpack_from("<II", state, 172)
    mark0 = state[180:196].split(b"\0", 1)[0]
    if (magic != STATE_MAGIC or version != STATE_VERSION or
            active_panel != 0 or paths[0].upper() != b"/HOME" or
            paths[1].upper() != b"/MNT" or selected[0] != b"MARK1.TXT" or
            marked_count != (1, 0) or mark0 != b"MARK1.TXT"):
        raise AssertionError(
            "saved ZXFM session did not preserve the restored mark: "
            f"magic={magic:#x} version={version} active={active_panel} "
            f"paths={paths!r} selected={selected!r} counts={marked_count} "
            f"mark={mark0!r}")
    return {"case": "zxfm-marks", "mark": "MARK1.TXT", "state": "ZXFM.STA"}


def main() -> int:
    result = run_case()
    print(json.dumps(result), flush=True)
    print("ZXFM marks persistence VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
