#!/usr/bin/env python3
"""End-to-end VM test for ACPI reboot and poweroff.

Boots the default image with a fresh HOME, runs ``reboot`` from the local shell,
waits for the VM to boot a second time, then runs ``shutdown`` and requires the
QEMU process to exit.  The debug log must also report that ACPI poweroff and the
reset register were parsed.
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
OUT = ROOT / "build" / "acpi-vm-test"
BOOT_MARKER = "persistent HOME mounted as FAT16"
ACPI_MARKER = "ZX Fusion: ACPI tables found; poweroff ready; reset register ready; HPET ready"
HPET_MARKER = "ZX Fusion: HPET timer active at 100 Hz"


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
    keys = {" ": "spc", "\n": "ret"}
    for char in text:
        command("send-key", {"keys": [
            {"type": "qcode", "data": keys.get(char, char.lower())}],
            "hold-time": 60})
        time.sleep(0.15)


def safe_rmtree(path: pathlib.Path) -> None:
    resolved = path.resolve()
    base = OUT.resolve()
    if resolved != base and base not in resolved.parents:
        raise RuntimeError(f"refusing to remove {resolved}")
    if resolved.exists():
        shutil.rmtree(resolved)


def wait_for_marker(vm, debug_log: pathlib.Path, marker: str, count: int,
                    timeout: float) -> None:
    deadline = time.time() + timeout
    while time.time() < deadline:
        if vm.poll() is not None:
            raise RuntimeError("VM exited before the expected boot stage")
        if debug_log.exists() and \
                debug_log.read_text(errors="replace").count(marker) >= count:
            return
        time.sleep(0.1)
    raise TimeoutError(f"timed out waiting for {count} x {marker!r}")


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
        wait_for_marker(vm, debug_log, BOOT_MARKER, 1, 90)
        time.sleep(1.0)
        deadline = time.time() + 20
        while not qmp_path.exists() and time.time() < deadline:
            time.sleep(0.1)
        sock, command = qmp_connect(qmp_path)

        type_text(command, "reboot\n")
        wait_for_marker(vm, debug_log, "UEFI loader started", 2, 30)
        wait_for_marker(vm, debug_log, BOOT_MARKER, 2, 90)
        time.sleep(1.0)

        type_text(command, "shutdown\n")
        deadline = time.time() + 20
        while time.time() < deadline and vm.poll() is None:
            time.sleep(0.1)
        if vm.poll() is None:
            raise TimeoutError("QEMU did not exit after ACPI shutdown")
        if vm.returncode != 0:
            raise AssertionError(f"QEMU exited with status {vm.returncode}")

        log = debug_log.read_text(errors="replace")
        if ACPI_MARKER not in log:
            raise AssertionError(
                f"ACPI poweroff/reset parsing not reported: {ACPI_MARKER!r}")
        if HPET_MARKER not in log:
            raise AssertionError(
                f"HPET system timer not reported: {HPET_MARKER!r}")
        if log.count("UEFI loader started") < 2 or log.count(BOOT_MARKER) < 2:
            raise AssertionError("VM did not reboot into a second instance")
        return {"case": "acpi-power", "reboot": True, "poweroff": True,
                "boots": 2, "hpet": True}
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


def main() -> int:
    result = run_case()
    print(json.dumps(result), flush=True)
    print("ACPI power VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
