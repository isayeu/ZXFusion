#!/usr/bin/env python3
"""End-to-end VM test for inherited shared-memory mappings.

SHMTEST.ELF creates and maps a two-page object, writes a pattern, spawns a
child that maps the inherited handle and modifies the pages, then checks those
changes through the parent mapping and through an unmap/remap cycle.
"""

from __future__ import annotations

import json
import os
import pathlib
import shutil
import signal
import socket
import subprocess
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "shm-vm-test"
APP_EXIT_MARKER = "ZX Fusion: user application pages released"
APP_FAULT_MARKER = "ZX Fusion: user fault recovered"
QCODES = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot"}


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


def type_text(command, text: str) -> None:
    for char in text:
        command("send-key", {"keys": [
            {"type": "qcode", "data": QCODES.get(char, char.lower())}],
            "hold-time": 60})
        time.sleep(0.25)


def safe_rmtree(path: pathlib.Path) -> None:
    resolved = path.resolve()
    base = OUT.resolve()
    if resolved != base and base not in resolved.parents:
        raise RuntimeError(f"refusing to remove {resolved}")
    if resolved.exists():
        shutil.rmtree(resolved)


def wait_for(vm, debug_log: pathlib.Path, predicate, timeout: float) -> None:
    deadline = time.time() + timeout
    while time.time() < deadline:
        if vm.poll() is not None:
            raise RuntimeError("VM exited before the expected stage")
        if debug_log.exists() and predicate(debug_log.read_text(errors="replace")):
            return
        time.sleep(0.1)
    raise TimeoutError("timed out waiting for the expected debug-log state")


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
                          cwd=ROOT, env=env, stdout=log_file,
                          stderr=log_file, start_new_session=True)
    sock = None
    command = None
    try:
        wait_for(vm, debug_log, lambda text:
                 "persistent HOME mounted as FAT16" in text and
                 "SSH ED25519 PUBLIC KEY AUTH ENABLED" in text, 90)
        time.sleep(1.5)
        deadline = time.time() + 20
        while not qmp_path.exists() and time.time() < deadline:
            time.sleep(0.1)
        sock, command = qmp_connect(qmp_path)
        type_text(command, "run /usr/bin/shmtest.elf\n")
        wait_for(vm, debug_log, lambda text:
                 APP_EXIT_MARKER in text or APP_FAULT_MARKER in text, 30)
        log = debug_log.read_text(errors="replace")
        if APP_FAULT_MARKER in log or APP_EXIT_MARKER not in log:
            raise AssertionError("SHMTEST.ELF did not exit normally")
        time.sleep(0.5)
        try:
            command("quit")
        except Exception:
            pass
        deadline = time.time() + 10
        while time.time() < deadline and vm.poll() is None:
            time.sleep(0.1)
    finally:
        try:
            if sock is not None:
                sock.close()
        finally:
            if vm.poll() is None:
                try:
                    os.killpg(vm.pid, signal.SIGTERM)
                except ProcessLookupError:
                    pass
                try:
                    vm.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    try:
                        os.killpg(vm.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
                    vm.wait()
            log_file.close()

    result_file = OUT / "SHM.TXT"
    subprocess.run([
        "mcopy", "-o", "-i", str(home), "::/SHM.TXT", str(result_file),
    ], check=True)
    expected = (
        b"CREATE=1\n"
        b"MAP=1\n"
        b"ZERO=1\n"
        b"WRITE=1\n"
        b"INHERIT=1\n"
        b"SHARED=1\n"
        b"UNMAP=1\n"
        b"CLOSE=1\n"
    )
    content = result_file.read_bytes()
    if content != expected:
        raise AssertionError(f"unexpected SHM.TXT: {content!r}")
    return {"case": "shared-memory", "create": True, "map": True,
            "zero": True, "write": True, "inherit": True, "shared": True,
            "unmap": True, "close": True}


def main() -> int:
    result = run_case()
    print(json.dumps(result), flush=True)
    print("Shared memory VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
