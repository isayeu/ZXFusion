#!/usr/bin/env python3
"""Boot eight times and verify the kernel's randomized load base."""

from __future__ import annotations

import json
import os
import pathlib
import re
import shutil
import signal
import socket
import subprocess
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "kaslr-vm-test"
BOOT_COUNT = 8
BASE_MIN = 0x200000
BASE_MAX = 0x3F0000
BASE_STEP = 0x10000
KASLR_RE = re.compile(r"kernel KASLR base=0x([0-9A-Fa-f]+)")


def free_port() -> int:
    sock = socket.socket()
    sock.bind(("127.0.0.1", 0))
    port = sock.getsockname()[1]
    sock.close()
    return port


def safe_rmtree(path: pathlib.Path) -> None:
    resolved = path.resolve()
    base = OUT.resolve()
    if resolved != base and base not in resolved.parents:
        raise RuntimeError(f"refusing to remove {resolved}")
    if resolved.exists():
        shutil.rmtree(resolved)


def boot_once(index: int) -> int:
    folder = OUT / f"boot{index}"
    folder.mkdir(parents=True)
    vdisk = folder / "vdisk"
    vdisk.mkdir()
    home = folder / "home.img"
    subprocess.run(["truncate", "-s", "64M", str(home)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(home)],
                   check=True, stdout=subprocess.DEVNULL)
    debug_log = folder / "debug.log"
    qemu_log = folder / "qemu.log"
    env = dict(os.environ)
    env.update({
        "HEADLESS": "1",
        "ZXFUSION_VDISK_DIR": str(vdisk),
        "ZXFUSION_AUDIO_DRIVER": "none",
        "ZXFUSION_PCM_DEVICE": "none",
        "ZXFUSION_QMP_SOCKET": str(folder / "qmp.sock"),
        "ZXFUSION_DEBUG_LOG": str(debug_log),
        "ZXFUSION_SERIAL_LOG": str(folder / "serial.log"),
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
    try:
        deadline = time.time() + 60
        while time.time() < deadline:
            if vm.poll() is not None:
                raise RuntimeError(f"boot{index}: VM exited during boot")
            if debug_log.exists():
                text = debug_log.read_text(errors="replace")
                if "persistent HOME mounted as FAT16" in text:
                    break
            time.sleep(0.1)
        else:
            raise TimeoutError(f"boot{index}: timed out waiting for the shell")
        match = KASLR_RE.search(debug_log.read_text(errors="replace"))
        if match is None:
            raise AssertionError(f"boot{index}: kernel KASLR base was not logged")
        return int(match.group(1), 16)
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
    if OUT.exists():
        safe_rmtree(OUT)
    OUT.mkdir(parents=True)
    bases = [boot_once(index) for index in range(BOOT_COUNT)]
    for base in bases:
        if (base < BASE_MIN or base > BASE_MAX or
                (base - BASE_MIN) % BASE_STEP != 0):
            raise AssertionError(f"unexpected kernel base: {base:#x}")
    distinct = len(set(bases))
    if distinct < 2:
        raise AssertionError(f"kernel base did not randomize: {bases}")
    result = {"case": "kernel-kaslr", "boots": BOOT_COUNT,
              "distinct": distinct, "randomized": True,
              "bases": [f"{base:#x}" for base in bases]}
    print(json.dumps(result), flush=True)
    print("Kernel KASLR VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
