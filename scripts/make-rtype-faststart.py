#!/usr/bin/env python3
"""Generate local RTYPE fast-start snapshots.

This is a developer experiment, not part of the license-cleared corpus.
RTYPE.TAP is a local compatibility fixture without a documented redistribution
license; the generated snapshots are local test artifacts as well.

The script drives the game's intro through QMP, saves a snapshot at the first
level start, then loads that snapshot, advances the game, and saves a second
snapshot.  The resulting files are written below build/rtype-faststart.
"""

from __future__ import annotations

import json
import os
import pathlib
import shutil
import socket
import subprocess
import time

from corpus import vdisk


ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "rtype-faststart"
IMAGE = ROOT / "build" / "ZXFusion.img"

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


def send_key(command, qcode: str, hold: int = 80) -> None:
    command("send-key", {"keys": [
        {"type": "qcode", "data": qcode}], "hold-time": hold})


def type_text(command, text: str) -> None:
    for char in text:
        send_key(command, QCODES.get(char, char.lower()), 50)
        time.sleep(0.05)


def launch_count(log_path: pathlib.Path) -> int:
    if not log_path.exists():
        return 0
    return log_path.read_text(errors="replace").count(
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


def capture(command, path: pathlib.Path) -> None:
    command("screendump", {"filename": str(path)})


def start_machine(run_dir: pathlib.Path, files: dict[str, pathlib.Path],
                  path: str):
    if run_dir.exists():
        shutil.rmtree(run_dir)
    vdisk = run_dir / "vdisk"
    vdisk.mkdir(parents=True)
    for name, source in files.items():
        shutil.copy2(source, vdisk / name)
    home = run_dir / "home.img"
    make_home(home)
    qmp_path = run_dir / "qmp.sock"
    debug_log = run_dir / "debug.log"
    serial_log = run_dir / "serial.log"
    qemu_log = run_dir / "qemu.log"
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
    vm = subprocess.Popen(["scripts/run-qemu.sh", str(IMAGE)], cwd=ROOT,
                          env=env, stdout=log_file, stderr=log_file)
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
        type_text(command, "run zx48\n")
        deadline = time.time() + 15
        while launch_count(debug_log) <= count and time.time() < deadline:
            time.sleep(0.1)
        if launch_count(debug_log) <= count:
            raise TimeoutError("ZX48 did not launch")
        time.sleep(0.5)
        type_text(command, path + "\n")
        return vm, sock, command, log_file, home
    except Exception:
        if sock is not None:
            sock.close()
        if vm.poll() is None:
            vm.terminate()
            try:
                vm.wait(timeout=10)
            except subprocess.TimeoutExpired:
                vm.kill()
        log_file.close()
        raise


def stop_machine(vm, sock, command, log_file) -> None:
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


def extract_snapshot(home: pathlib.Path, destination: pathlib.Path) -> None:
    listing = subprocess.run(
        ["mdir", "-b", "-i", str(home), "::/"], check=True,
        capture_output=True, text=True).stdout
    names = []
    for line in listing.splitlines():
        line = line.strip()
        if not line.startswith("::/"):
            continue
        name = line[3:]
        upper = name.upper()
        if upper.endswith(".SNA") and upper.startswith("SNAP"):
            names.append((0, name))
        elif upper.endswith(".TMP") and upper.startswith("ZXF"):
            names.append((1, name))
    if not names:
        raise RuntimeError("no snapshot file found in the guest home image")
    names.sort()
    name = names[0][1]
    temporary = destination.with_suffix(destination.suffix + ".tmp")
    subprocess.run(["mcopy", "-o", "-i", str(home), f"::/{name}",
                    str(temporary)], check=True)
    if temporary.stat().st_size != 49179:
        raise RuntimeError(f"unexpected snapshot size for {name}: "
                           f"{temporary.stat().st_size}")
    temporary.replace(destination)
    print(f"  extracted {name} -> {destination.relative_to(ROOT)}")


def stage_start() -> pathlib.Path:
    run_dir = OUT / "stage1-run"
    vm, sock, command, log_file, home = start_machine(
        run_dir,
        {"rtype.tap": vdisk("RTYPE.TAP"),
         "48.ROM": vdisk("48.ROM")},
        "/mnt/vdisk/rtype.tap")
    try:
        # The title screen waits for input and appears only after the long
        # specification/credits sequence.
        time.sleep(75.0)
        capture(command, OUT / "title.ppm")
        send_key(command, "spc", 100); time.sleep(1.0)
        send_key(command, "ret", 100); time.sleep(1.0)
        time.sleep(2.0)
        send_key(command, "ret", 100); time.sleep(1.0)
        time.sleep(3.0)
        time.sleep(3.0)
        send_key(command, "spc", 100); time.sleep(1.0)
        send_key(command, "ret", 100); time.sleep(1.0)
        time.sleep(2.0)
        capture(command, OUT / "start.ppm")
        send_key(command, "f5", 80)
        time.sleep(5.0)
    finally:
        stop_machine(vm, sock, command, log_file)
    result = OUT / "RTYPE_START.SNA"
    extract_snapshot(home, result)
    return result


def stage_play(start: pathlib.Path) -> pathlib.Path:
    run_dir = OUT / "stage2-run"
    vm, sock, command, log_file, home = start_machine(
        run_dir,
        {"rtype.sna": start,
         "48.ROM": vdisk("48.ROM")},
        "/mnt/vdisk/rtype.sna")
    try:
        # The level-start state runs without replaying the specification,
        # title and cracker sequence.
        time.sleep(8.0)
        capture(command, OUT / "play.ppm")
        send_key(command, "f5", 80)
        time.sleep(5.0)
    finally:
        stop_machine(vm, sock, command, log_file)
    result = OUT / "RTYPE_PLAY.SNA"
    extract_snapshot(home, result)
    return result


def main() -> None:
    if not IMAGE.exists():
        raise SystemExit("build/ZXFusion.img is missing; run make image")
    if not vdisk("RTYPE.TAP").exists():
        raise SystemExit("optional RTYPE.TAP is missing; see external/README.md")
    if not vdisk("48.ROM").exists():
        raise SystemExit("optional 48.ROM is missing; see external/README.md")
    if OUT.exists():
        safe_rmtree(OUT)
    OUT.mkdir(parents=True)
    print("RTYPE fast-start: generating level-start snapshot...")
    start = stage_start()
    print("RTYPE fast-start: generating in-play snapshot...")
    play = stage_play(start)
    # Keep small evidence files but drop the large temporary images.
    for name in ("stage1-run", "stage2-run"):
        run_dir = OUT / name
        if run_dir.exists():
            shutil.rmtree(run_dir, ignore_errors=True)
    print(f"RTYPE fast-start ready: {start.relative_to(ROOT)} and "
          f"{play.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
