#!/usr/bin/env python3
"""VM smoke test for PLAYWAV STC playback.

Boots a fresh home and runs two cases with the synthetic STCDEMO.STC fixture:
the shell path plays the two-second module to completion, while the ZXFM path
starts it and stops it with Ctrl+C.  Both cases capture QEMU AC'97 audio and
verify that the recording contains non-silent audio.  The STC register stream
itself is covered by the host test `make test-stc-player`.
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
OUT = ROOT / "build" / "playstc-vm-test"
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


def key_event(command, qcode: str, down: bool) -> None:
    command("input-send-event", {"events": [
        {"type": "key", "data": {
            "down": bool(down),
            "key": {"type": "qcode", "data": qcode},
        }}
    ]})


def send_key(command, qcode: str, hold: int = 50) -> None:
    command("send-key", {"keys": [
        {"type": "qcode", "data": qcode}], "hold-time": hold})


def type_text(command, text: str) -> None:
    for char in text:
        send_key(command, QCODES.get(char, char.lower()), 45)
        time.sleep(0.05)


def count_message(path: pathlib.Path, marker: str) -> int:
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


def analyze_wav(path: pathlib.Path) -> dict:
    import struct
    data = path.read_bytes()
    if len(data) < 44 or data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise AssertionError("QEMU did not produce a WAV capture")
    position = 12
    fmt = None
    data_offset = None
    while position + 8 <= len(data):
        chunk = data[position:position + 4]
        size = struct.unpack("<I", data[position + 4:position + 8])[0]
        if chunk == b"fmt ":
            fmt = data[position + 8:position + 8 + size]
        elif chunk == b"data":
            # QEMU leaves the RIFF/data sizes at zero when the capture is
            # stopped, so read the rest of the file instead of trusting size.
            data_offset = position + 8
            break
        position += 8 + size + (size & 1)
    if fmt is None or data_offset is None or len(fmt) < 16:
        raise AssertionError("QEMU WAV capture has no fmt/data chunks")
    format_tag, channels, rate, _byte_rate, _align, bits = \
        struct.unpack("<HHIIHH", fmt[:16])
    if format_tag != 1 or channels != 2 or rate != 44100 or bits != 16:
        raise AssertionError(
            f"unexpected QEMU capture format: tag={format_tag} "
            f"{rate} Hz, {channels} ch, {bits}-bit")
    raw = data[data_offset:]
    frames = len(raw) // 4
    values = struct.unpack("<" + "h" * (frames * 2), raw[:frames * 4])
    samples = values[::2]
    peak = max((abs(value) for value in samples), default=0)
    active = sum(1 for value in samples if abs(value) > 256)
    if peak <= 512 or active < 4410:
        raise AssertionError(
            f"STC capture is silent: {frames} frames, peak={peak}, "
            f"active={active}")
    return {"frames": frames, "seconds": frames / rate, "peak": peak,
            "active": active}


def wait_count(path: pathlib.Path, marker: str, minimum: int,
               timeout: float, message_text: str) -> int:
    deadline = time.time() + timeout
    while time.time() < deadline:
        count = count_message(path, marker)
        if count >= minimum:
            return count
        time.sleep(0.1)
    raise TimeoutError(message_text)


def run_case(mode: str) -> dict:
    out = OUT / mode
    if out.exists():
        safe_rmtree(out)
    out.mkdir(parents=True)
    vdisk = out / "vdisk"
    vdisk.mkdir()
    source = ROOT / "vdisk" / "STCDEMO.STC"
    if not source.exists():
        raise AssertionError(f"missing {source}")
    shutil.copy2(source, vdisk / "T.STC")
    home = out / "home.img"
    subprocess.run(["truncate", "-s", "256M", str(home)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(home)],
                   check=True, stdout=subprocess.DEVNULL)

    qmp_path = out / "qmp.sock"
    debug_log = out / "debug.log"
    serial_log = out / "serial.log"
    qemu_log = out / "qemu.log"
    wav_path = out / "stc.wav"
    env = dict(os.environ)
    env.update({
        "HEADLESS": "1",
        "ZXFUSION_VDISK_DIR": str(vdisk),
        "ZXFUSION_AUDIO_DRIVER": "wav",
        "ZXFUSION_AUDIO_WAV": str(wav_path),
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
    launch_marker = "entering user application from shell"
    exit_marker = "user application exited"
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
        launches = count_message(debug_log, launch_marker)
        exits = count_message(debug_log, exit_marker)
        if mode == "shell":
            type_text(command, "playwav /mnt/vdisk/t.stc\n")
            wait_count(debug_log, launch_marker, launches + 1, 10,
                       "PLAYWAV did not launch from the shell")
        elif mode == "zxfm":
            type_text(command, "cd /mnt/vdisk\n")
            time.sleep(0.2)
            type_text(command, "zxfm\n")
            wait_count(debug_log, launch_marker, launches + 1, 10,
                       "ZXFM did not launch")
            time.sleep(0.8)
            send_key(command, "ret", 80)
            wait_count(debug_log, launch_marker, launches + 2, 10,
                       "ZXFM did not launch PLAYWAV for STC")
        else:
            raise ValueError(mode)
        exits_before_stop = count_message(debug_log, exit_marker)
        time.sleep(0.5)
        command("screendump", {"filename": str(out / "playing.ppm")})
        if mode == "shell":
            wait_count(debug_log, exit_marker, exits + 1, 20,
                       "PLAYWAV did not finish the STC module")
        else:
            key_event(command, "ctrl", True)
            time.sleep(0.05)
            key_event(command, "c", True)
            time.sleep(0.08)
            key_event(command, "c", False)
            time.sleep(0.05)
            key_event(command, "ctrl", False)
            wait_count(debug_log, exit_marker, exits_before_stop + 1, 10,
                       "PLAYWAV did not stop after Ctrl+C")
        command("screendump", {"filename": str(out / "stopped.ppm")})
        time.sleep(0.2)
        try:
            command("quit")
        except Exception:
            pass
    finally:
        try:
            if sock is not None:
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
    result = analyze_wav(wav_path)
    return {"case": mode, "launched": True,
            "completed": mode == "shell", "stopped": mode == "zxfm", **result}


def main() -> None:
    if OUT.exists():
        safe_rmtree(OUT)
    OUT.mkdir(parents=True)
    results = []
    for mode in ("shell", "zxfm"):
        print(f"--- {mode} ---", flush=True)
        result = run_case(mode)
        results.append(result)
        print(json.dumps(result), flush=True)
    print(f"PLAYWAV STC VM: {len(results)} cases passed", flush=True)


if __name__ == "__main__":
    main()
