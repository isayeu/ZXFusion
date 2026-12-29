#!/usr/bin/env python3
"""VM check for BASIC BEEP duration and PAUSE completion.

The test opens a native BASIC program through ZXFM, runs two 0.125-second
BEEPs separated by a PAUSE, and reads the captured PC-speaker WAV.  QEMU's
PC-speaker capture omits silence, so the two tones add up to one measurement;
the second tone only appears if PAUSE returned.  Fractional duration conversion
is also covered by make test-basic-numeric.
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
OUT = ROOT / "build" / "basic-beep-vm-test"
QCODES = {
    " ": "spc",
    "\n": "ret",
    "/": "slash",
    ".": "dot",
    "-": "minus",
    ",": "comma",
}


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


def send_key(command, qcode: str, hold: int = 50) -> None:
    command("send-key", {"keys": [
        {"type": "qcode", "data": qcode}], "hold-time": hold})


def type_text(command, text: str) -> None:
    for char in text:
        send_key(command, QCODES.get(char, char.lower()), 45)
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


def read_qemu_wav(path: pathlib.Path):
    data = path.read_bytes()
    if data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise RuntimeError("not a RIFF/WAVE capture")
    position = 12
    fmt = None
    raw = None
    while position + 8 <= len(data):
        chunk = data[position:position + 4]
        size = int.from_bytes(data[position + 4:position + 8], "little")
        body = position + 8
        if chunk == b"fmt ":
            fmt = struct.unpack_from("<HHIIHH", data, body)
        elif chunk == b"data":
            raw = data[body:] if size == 0 or body + size > len(data) \
                else data[body:body + size]
            break
        position = body + size + (size & 1)
    if fmt is None or raw is None:
        raise RuntimeError("capture lacks fmt/data chunks")
    if fmt[1] != 2 or fmt[2] != 44100 or fmt[5] != 16:
        raise RuntimeError(f"unexpected capture format: {fmt}")
    frames = len(raw) // 4
    values = struct.unpack("<" + "h" * (frames * 2), raw[:frames * 4])
    return fmt[2], list(values[0::2])


def wait_for_launch(log_path: pathlib.Path, count: int) -> None:
    deadline = time.time() + 20
    while launch_count(log_path) <= count and time.time() < deadline:
        time.sleep(0.1)
    if launch_count(log_path) <= count:
        raise TimeoutError("application did not launch")


def run_case() -> dict:
    out = OUT / "beep"
    safe_rmtree(out)
    out.mkdir(parents=True)
    vdisk = out / "vdisk"
    vdisk.mkdir()
    (vdisk / "BEEPTEST.BAS").write_text(
        '10 BEEP 0.125,0\n20 PAUSE 25\n30 BEEP 0.125,0\n')

    home = out / "home.img"
    subprocess.run(["truncate", "-s", "256M", str(home)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(home)],
                   check=True, stdout=subprocess.DEVNULL)

    qmp_path = out / "qmp.sock"
    debug_log = out / "debug.log"
    serial_log = out / "serial.log"
    qemu_log = out / "qemu.log"
    capture = out / "beep.wav"
    env = dict(os.environ)
    env.update({
        "HEADLESS": "1",
        "ZXFUSION_VDISK_DIR": str(vdisk),
        "ZXFUSION_HOME_IMAGE": str(home),
        "ZXFUSION_AUDIO_DRIVER": "wav",
        "ZXFUSION_AUDIO_WAV": str(capture),
        "ZXFUSION_PCM_DEVICE": "none",
        "ZXFUSION_QMP_SOCKET": str(qmp_path),
        "ZXFUSION_DEBUG_LOG": str(debug_log),
        "ZXFUSION_SERIAL_LOG": str(serial_log),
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

        count = launch_count(debug_log)
        type_text(command, "cd /mnt/vdisk\n")
        type_text(command, "zxfm\n")
        wait_for_launch(debug_log, count)
        time.sleep(0.8)
        # ZXFM starts with /HOME active and /MNT on the other panel. Switch
        # to /MNT, open +VDISK, then open BEEPTEST.BAS. Enter on the empty
        # /HOME row does not select or launch the test program.
        send_key(command, "tab", 80)
        send_key(command, "ret", 80)
        time.sleep(0.8)
        send_key(command, "ret", 80)
        # Opening a .BAS file from ZXFM starts the resident BASIC workflow,
        # not another shell-launched ELF, so the kernel's shell-launch marker
        # does not advance. The audio capture below proves the program ran.
        time.sleep(1.5)
        type_text(command, "run\n")
        time.sleep(2.0)
        command("screendump", {"filename": str(out / "final.ppm")})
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
                    vm.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    vm.terminate()
                    try:
                        vm.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        vm.kill()
            log_file.close()
            if home.exists():
                home.unlink()
            lock = home.with_name(home.name + ".lock")
            if lock.exists():
                lock.unlink()

    rate, samples = read_qemu_wav(capture)
    active = [index for index, value in enumerate(samples)
              if abs(value) > 64]
    if not active:
        raise AssertionError("no PC-speaker BEEP audio captured")
    duration = (active[-1] - active[0] + 1) / rate
    if not 0.20 <= duration <= 0.30:
        raise AssertionError(
            f"two 125 ms BEEPs produced {duration:.3f} s of tone")
    return {
        "case": "beep-pause",
        "fixture": "BEEPTEST.BAS",
        "audio_rate": rate,
        "audio_duration": duration,
        "audio_peak": max(abs(value) for value in samples),
    }


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    result = run_case()
    print(json.dumps(result), flush=True)
    print("BASIC BEEP/PAUSE VM: 1 case passed", flush=True)


if __name__ == "__main__":
    main()
