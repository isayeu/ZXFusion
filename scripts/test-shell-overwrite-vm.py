#!/usr/bin/env python3
"""End-to-end VM test for local shell cp/mv overwrite behaviour.

Boots the kernel shell with a fresh FAT16 /HOME containing source and target
files. The shell copies and moves over existing destination files; the host
then checks the resulting bytes and that the moved source disappeared.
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
OUT = ROOT / "build" / "shell-overwrite-vm-test"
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
        time.sleep(0.14)


def safe_rmtree(path: pathlib.Path) -> None:
    resolved = path.resolve()
    base = OUT.resolve()
    if resolved != base and base not in resolved.parents:
        raise RuntimeError(f"refusing to remove {resolved}")
    if resolved.exists():
        shutil.rmtree(resolved)


def make_home(path: pathlib.Path, files: dict[str, bytes]) -> None:
    subprocess.run(["truncate", "-s", "256M", str(path)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(path)],
                   check=True, stdout=subprocess.DEVNULL)
    for name, content in files.items():
        source = OUT / ("upload-" + name)
        source.write_bytes(content)
        subprocess.run(["mcopy", "-o", "-i", str(path), str(source), f"::/{name}"],
                       check=True)


def extract(home: pathlib.Path, name: str, out: pathlib.Path) -> bytes | None:
    target = out / name
    result = subprocess.run(["mcopy", "-o", "-i", str(home), f"::/{name}", str(target)],
                            capture_output=True, text=True)
    if result.returncode != 0:
        return None
    return target.read_bytes()


def run_case() -> dict:
    if OUT.exists():
        safe_rmtree(OUT)
    OUT.mkdir(parents=True)
    vdisk = OUT / "vdisk"
    vdisk.mkdir()
    home = OUT / "home.img"
    files = {
        "CP.SRC": b"new cp\n",
        "CP.DST": b"old cp\n",
        "MV.SRC": b"new mv\n",
        "MV.DST": b"old mv\n",
    }
    make_home(home, files)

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
        time.sleep(1.5)
        deadline = time.time() + 20
        while not qmp_path.exists() and time.time() < deadline:
            time.sleep(0.1)
        sock, command = qmp_connect(qmp_path)
        type_text(command, "cp /home/cp.src /home/cp.dst\n")
        time.sleep(0.8)
        type_text(command, "mv /home/mv.src /home/mv.dst\n")
        time.sleep(0.8)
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
    cp_source = extract(home, "CP.SRC", working)
    cp_destination = extract(home, "CP.DST", working)
    mv_source = extract(home, "MV.SRC", working)
    mv_destination = extract(home, "MV.DST", working)
    if cp_source != b"new cp\n" or cp_destination != b"new cp\n":
        raise AssertionError("local shell cp did not overwrite the destination")
    if mv_source is not None:
        raise AssertionError("local shell mv left the source behind")
    if mv_destination != b"new mv\n":
        raise AssertionError("local shell mv did not overwrite the destination")
    return {"case": "shell-overwrite", "cp": "overwritten", "mv": "overwritten"}


def main() -> int:
    result = run_case()
    print(json.dumps(result), flush=True)
    print("Shell cp/mv overwrite VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
