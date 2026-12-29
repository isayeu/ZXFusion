#!/usr/bin/env python3
"""Run each PROTECT.ELF memory-fault case in an isolated VM.

Every case must kill only the foreground application, recover the local shell,
and allow a subsequent HELLO.ELF launch.  A fresh HOME image is used per case.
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
OUT = ROOT / "build" / "protection-vm-test"
LAUNCH = "ZX Fusion: entering user application from shell"
EXIT = "ZX Fusion: user application pages released"
FAULT = "ZX Fusion: user fault recovered"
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
        time.sleep(0.18)


def wait_for(vm, log: pathlib.Path, predicate, timeout: float) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if vm.poll() is not None:
            raise RuntimeError("VM exited before protection test stage")
        if log.exists() and predicate(log.read_text(errors="replace")):
            return
        time.sleep(0.05)
    raise TimeoutError("timed out waiting for protection debug-log state")


def run_case(number: int) -> None:
    case_dir = OUT / f"case-{number}"
    case_dir.mkdir(parents=True, exist_ok=True)
    vdisk = case_dir / "vdisk"
    vdisk.mkdir()
    home = case_dir / "home.img"
    subprocess.run(["truncate", "-s", "64M", str(home)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(home)],
                   check=True, stdout=subprocess.DEVNULL)
    qmp_path = case_dir / "qmp.sock"
    debug_log = case_dir / "debug.log"
    serial_log = case_dir / "serial.log"
    qemu_log = case_dir / "qemu.log"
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
        baseline_faults = debug_log.read_text(errors="replace").count(FAULT)
        baseline_launches = debug_log.read_text(errors="replace").count(LAUNCH)
        type_text(command, "run /usr/bin/protect.elf\n")
        wait_for(vm, debug_log, lambda text:
                 text.count(LAUNCH) >= baseline_launches + 1, 15)
        command("send-key", {"keys": [{"type": "qcode", "data": str(number)}],
                              "hold-time": 60})
        wait_for(vm, debug_log, lambda text:
                 text.count(FAULT) >= baseline_faults + 1, 15)
        log = debug_log.read_text(errors="replace")
        if log.count(FAULT) < baseline_faults + 1:
            raise AssertionError(f"fault case {number} did not recover")
        if vm.poll() is not None:
            raise AssertionError(f"kernel/VM exited during fault case {number}")
        launches = log.count(LAUNCH)
        exits = log.count(EXIT)
        type_text(command, "run /usr/bin/hello.elf\n")
        wait_for(vm, debug_log, lambda text:
                 text.count(LAUNCH) >= launches + 1 and
                 text.count(EXIT) >= exits + 1, 15)
        log = debug_log.read_text(errors="replace")
        if log.count(FAULT) != baseline_faults + 1:
            raise AssertionError(f"fault marker changed after recovery in case {number}")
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


def main() -> int:
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)
    for number in (1, 2, 3):
        run_case(number)
    print(json.dumps({"case": "protection", "fault_cases": [1, 2, 3],
                      "shell_recovered": True}), flush=True)
    print("Protection VM: 3 cases passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
