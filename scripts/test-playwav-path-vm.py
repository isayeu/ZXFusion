#!/usr/bin/env python3
"""VM check: the shell's PLAYWAV PATH argument reaches the player.

The test VDISK contains only ALT.WAV (no default PCMTEST.WAV). The graphical
shell is driven through QMP; success is the kernel's AC97 sample-acceptance
log entry, which can only happen if PLAYWAV opened the explicit path.
"""
import json
import math
import os
import pathlib
import shutil
import socket
import struct
import subprocess
import time
import wave

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "playwav-path-vm-test"


def free_port():
    sock = socket.socket()
    sock.bind(("127.0.0.1", 0))
    port = sock.getsockname()[1]
    sock.close()
    return port


def qmp_connect(path):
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


QCODES = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot", "-": "minus"}


def send_text(command, text):
    for char in text:
        key = QCODES.get(char, char.lower())
        command("send-key", {"keys": [{"type": "qcode", "data": key}],
                             "hold-time": 40})
        time.sleep(0.07)
    time.sleep(0.3)


def write_tone(path):
    rate = 44100
    frames = bytearray()
    for index in range(rate // 2):
        sample = int(8192 * math.sin(2 * math.pi * 440 * index / rate))
        frames.extend(struct.pack("<h", sample))
    with wave.open(str(path), "wb") as output:
        output.setparams((1, 2, rate, 0, "NONE", ""))
        output.writeframes(bytes(frames))


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    vdisk = OUT / "vdisk"
    if vdisk.exists():
        shutil.rmtree(vdisk)
    vdisk.mkdir()
    write_tone(vdisk / "ALT.WAV")
    image = ROOT / "build" / "ZXFusion.img"
    if not image.exists():
        raise SystemExit("build/ZXFusion.img is missing; run make image")
    qmp_path = OUT / "qmp.sock"
    debug_log = OUT / "debug.log"
    serial_log = OUT / "serial.log"
    qemu_log = OUT / "qemu.log"
    capture = OUT / "capture.wav"
    for path in (qmp_path, debug_log, serial_log, qemu_log, capture):
        if path.exists():
            path.unlink()
    env = dict(os.environ)
    env.update({
        "HEADLESS": "1",
        "ZXFUSION_VDISK_DIR": str(vdisk),
        "ZXFUSION_AUDIO_DRIVER": "wav",
        "ZXFUSION_AUDIO_WAV": str(capture),
        "ZXFUSION_PCM_DEVICE": "ac97",
        "ZXFUSION_QMP_SOCKET": str(qmp_path),
        "ZXFUSION_DEBUG_LOG": str(debug_log),
        "ZXFUSION_SERIAL_LOG": str(serial_log),
        "ZXFUSION_SSH_HOST_PORT": str(free_port()),
        "ZXFUSION_NET_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT": str(free_port()),
    })
    home = ROOT / "build" / "ZXFusion.home.img"
    if home.exists():
        home_copy = OUT / "home.img"
        if home_copy.exists():
            home_copy.unlink()
        shutil.copy2(home, home_copy)
        env["ZXFUSION_HOME_IMAGE"] = str(home_copy)
    log_file = open(qemu_log, "w")
    vm = subprocess.Popen(["scripts/run-qemu.sh", str(image)], cwd=ROOT,
                          env=env, stdout=log_file, stderr=log_file)
    sock = None
    succeeded = False
    try:
        deadline = time.time() + 90
        while time.time() < deadline:
            if vm.poll() is not None:
                raise RuntimeError("VM exited before boot; inspect qemu.log")
            if debug_log.exists() and "persistent HOME mounted as FAT16" in debug_log.read_text(errors="replace"):
                break
            time.sleep(0.1)
        else:
            raise TimeoutError("timed out waiting for boot")
        time.sleep(1.0)
        deadline = time.time() + 20
        while not qmp_path.exists() and time.time() < deadline:
            time.sleep(0.1)
        sock, command = qmp_connect(qmp_path)
        send_text(command, "playwav /mnt/vdisk/alt.wav\n")
        deadline = time.time() + 20
        accepted = False
        while time.time() < deadline:
            if debug_log.exists() and "AC97 PCM user samples accepted" in debug_log.read_text(errors="replace"):
                accepted = True
                break
            time.sleep(0.1)
        if not accepted:
            raise AssertionError("explicit PLAYWAV path did not reach the AC97 sink")
        # Wait for the application to finish its bounded playback.
        deadline = time.time() + 20
        while time.time() < deadline:
            text = debug_log.read_text(errors="replace") if debug_log.exists() else ""
            if "user application exited" in text:
                break
            time.sleep(0.1)
        else:
            raise TimeoutError("PLAYWAV did not exit")
        succeeded = True
        print("PLAYWAV path VM: explicit WAV path reached the AC97 sink")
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
                vm.terminate()
                try:
                    vm.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    vm.kill()
            log_file.close()
    if succeeded:
        print("PLAYWAV path VM passed")


if __name__ == "__main__":
    main()
