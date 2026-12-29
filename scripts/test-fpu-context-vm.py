#!/usr/bin/env python3
"""Run the fresh FPUTEST.ELF diagnostic in a headless VM."""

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
OUT = ROOT / "build" / "fpu-context-vm-test"
PASS = "ZX Fusion FPUTEST: FPU CONTEXT PASS: LAZY FAULT, IRQ, SYSCALL, SLEEP, AVX OFF"
FAIL = "FPU CONTEXT FAIL"
QCODES = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot"}


def free_port() -> int:
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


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
            line = stream.readline()
            if not line:
                raise RuntimeError("QMP connection closed")
            obj = json.loads(line)
            if "error" in obj:
                raise RuntimeError(obj)
            if "return" in obj:
                return obj["return"]

    command("qmp_capabilities")
    return sock, command


def type_text(command, text: str) -> None:
    for char in text:
        command("send-key", {"keys": [{"type": "qcode",
                                         "data": QCODES.get(char, char.lower())}],
                              "hold-time": 60})
        time.sleep(0.08)


def wait_for(vm, log: pathlib.Path, predicate, timeout: float) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if vm.poll() is not None:
            raise RuntimeError("VM exited before FPU diagnostic completed")
        if log.exists() and predicate(log.read_text(errors="replace")):
            return
        time.sleep(0.05)
    raise TimeoutError("timed out waiting for FPU diagnostic result")


def main() -> int:
    if not (ROOT / "build" / "FPUTEST.ELF").is_file():
        raise RuntimeError("build/FPUTEST.ELF is missing; run make fpu-context-app")
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)
    vdisk = OUT / "vdisk"
    vdisk.mkdir()
    shutil.copy2(ROOT / "build" / "FPUTEST.ELF", vdisk / "FPUTEST.ELF")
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
    vm = subprocess.Popen(["scripts/run-qemu.sh", str(ROOT / "build" / "ZXFusion.img")],
                          cwd=ROOT, env=env, stdout=log_file, stderr=log_file,
                          start_new_session=True)
    sock = None
    command = None
    try:
        wait_for(vm, debug_log, lambda text:
                 "persistent HOME mounted as FAT16" in text and
                 "SSH ED25519 PUBLIC KEY AUTH ENABLED" in text, 90)
        deadline = time.monotonic() + 20
        while not qmp_path.exists() and time.monotonic() < deadline:
            time.sleep(0.1)
        sock, command = qmp_connect(qmp_path)
        type_text(command, "run /mnt/vdisk/fputest.elf\n")
        wait_for(vm, debug_log, lambda text: PASS in text or FAIL in text, 30)
        log = debug_log.read_text(errors="replace")
        if FAIL in log or PASS not in log:
            raise AssertionError("FPUTEST.ELF reported failure")
        return {"case": "fpu-context", "lazy_fault": True, "irq": True,
                "syscall": True, "sleep": True, "avx_off": True}
    finally:
        try:
            if sock is not None:
                try:
                    command("quit")
                except Exception:
                    pass
                sock.close()
        finally:
            if vm.poll() is None:
                try:
                    os.killpg(vm.pid, signal.SIGTERM)
                    vm.wait(timeout=5)
                except Exception:
                    try:
                        os.killpg(vm.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
            log_file.close()


if __name__ == "__main__":
    result = main()
    print(json.dumps(result), flush=True)
    print("FPU context VM: 1 case passed", flush=True)
