#!/usr/bin/env python3
"""VM audio test: capture ZX48 beeper/AY/mixed PCM through QEMU.

Requires build/ZXFusion.img and the generated fixtures (run
scripts/make-zx48-audio-demo.py first).  Each selected case starts a fresh VM,
launches its snapshot via ZXFM, lets the audio settle, quits, and inspects the
QEMU WAV capture for the expected AY and beeper fundamentals.  AC'97 cases also
check that user PCM was actually accepted; fallback cases require its absence.
"""

import json
import math
import os
import pathlib
import shutil
import socket
import struct
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
BASE_OUT = ROOT / "build" / "zx48-audio-vm-test"

FRAME_48 = 69888
FRAME_128 = 70908
AY48_FREQ = 1750000.0 / (16.0 * 250.0)
AY128_FREQ = 1773450.0 / (16.0 * 250.0)
AYFULLER_FREQ = 1638190.0 / (16.0 * 250.0)
BEEP48_FREQ = (FRAME_48 * 50.0) / 3507.0
BEEP128_FREQ = (FRAME_128 * 50.0) / 3507.0

CASES = {
    "beep": {
        "snapshot": "AUDIOBEP.SNA", "model": 48, "pcm": "ac97",
        "expect_ay": False, "expect_beeper": True,
    },
    "ay48": {
        "snapshot": "AY48.Z80", "model": 48, "pcm": "ac97",
        "expect_ay": True, "expect_beeper": False,
    },
    "ay128": {
        "snapshot": "AY128.Z80", "model": 128, "pcm": "ac97",
        "expect_ay": True, "expect_beeper": False,
    },
    "ayp2": {
        "snapshot": "AYP2.Z80", "model": 128, "pcm": "ac97",
        "expect_ay": True, "expect_beeper": False,
    },
    "fuller": {
        "snapshot": "FULLER.Z80", "model": 48, "pcm": "ac97",
        "expect_ay": True, "expect_beeper": False,
        "ay_freq": AYFULLER_FREQ,
    },
    "mix48": {
        "snapshot": "MIX48.Z80", "model": 48, "pcm": "ac97",
        "expect_ay": True, "expect_beeper": True,
    },
    "mix128": {
        "snapshot": "MIX128.Z80", "model": 128, "pcm": "ac97",
        "expect_ay": True, "expect_beeper": True,
    },
    "mixp2": {
        "snapshot": "MIXP2.Z80", "model": 128, "pcm": "ac97",
        "expect_ay": True, "expect_beeper": True,
    },
    "fallback-beep": {
        "snapshot": "AUDIOBEP.SNA", "model": 48, "pcm": "none",
        "expect_ay": False, "expect_beeper": True,
    },
    "fallback-ay": {
        "snapshot": "AY48.Z80", "model": 48, "pcm": "none",
        "expect_ay": True, "expect_beeper": False,
    },
}

QCODES = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot", "-": "minus"}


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


def send_text(command, text):
    for char in text:
        command("send-key", {"keys": [
            {"type": "qcode", "data": QCODES.get(char, char.lower())}],
            "hold-time": 40})
        time.sleep(0.07)
    time.sleep(0.25)


def launch_count(log_path):
    if not log_path.exists():
        return 0
    return log_path.read_text(errors="replace").count(
        "entering user application from shell")


def safe_rmtree(path):
    resolved = path.resolve()
    base = BASE_OUT.resolve()
    if resolved == base or base not in resolved.parents:
        raise RuntimeError(f"refusing to remove {resolved}")
    if resolved.exists():
        shutil.rmtree(resolved)


def read_qemu_wav(path):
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
            raw = data[body:] if (size == 0 or body + size > len(data)) \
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


def hann_window(length):
    return [0.5 - 0.5 * math.cos(2.0 * math.pi * i / (length - 1))
            for i in range(length)]


def goertzel_amplitude(windowed, window_sum, rate, frequency):
    omega = 2.0 * math.pi * frequency / rate
    coefficient = 2.0 * math.cos(omega)
    first = second = 0.0
    for sample in windowed:
        current = sample + coefficient * first - second
        second = first
        first = current
    power = first * first + second * second - coefficient * first * second
    return 2.0 * math.sqrt(max(power, 0.0)) / window_sum


def best_window(samples, rate, seconds=0.25, lookback=1.5):
    length = int(rate * seconds)
    if len(samples) < length:
        raise RuntimeError("capture is too short")
    start = max(0, len(samples) - int(rate * lookback))
    segment = samples[start:]
    hop = max(1, int(rate * 0.05))
    best_rms = -1.0
    best = segment[-length:]
    for offset in range(0, len(segment) - length + 1, hop):
        part = segment[offset:offset + length]
        total = sum(value * value for value in part)
        rms = math.sqrt(total / length)
        if rms > best_rms:
            best_rms = rms
            best = part
    return best, best_rms


def band_amplitude(samples, rate, center):
    window = hann_window(len(samples))
    window_sum = sum(window)
    windowed = [sample * weight for sample, weight in zip(samples, window)]
    best = 0.0
    for offset in range(-8, 9):
        amplitude = goertzel_amplitude(
            windowed, window_sum, rate, center + offset)
        if amplitude > best:
            best = amplitude
    return best


def run_case(name, case):
    out = BASE_OUT / name
    safe_rmtree(out)
    out.mkdir(parents=True)
    snapshot = ROOT / "vdisk" / case["snapshot"]
    if not snapshot.exists():
        raise RuntimeError(
            f"vdisk/{case['snapshot']} is missing; run "
            "python3 scripts/make-zx48-audio-demo.py")
    image = ROOT / "build" / "ZXFusion.img"
    if not image.exists():
        raise RuntimeError("build/ZXFusion.img is missing; run make image")
    vdisk = out / "vdisk"
    vdisk.mkdir()
    shutil.copy2(snapshot, vdisk / snapshot.name)

    capture = out / "capture.wav"
    debug_log = out / "debug.log"
    serial_log = out / "serial.log"
    qemu_log = out / "qemu.log"
    qmp_path = out / "qmp.sock"
    home_copy = out / "home.img"
    home = ROOT / "build" / "ZXFusion.home.img"
    env = dict(os.environ)
    env.update({
        "HEADLESS": "1",
        "ZXFUSION_VDISK_DIR": str(vdisk),
        "ZXFUSION_AUDIO_DRIVER": "wav",
        "ZXFUSION_AUDIO_WAV": str(capture),
        "ZXFUSION_PCM_DEVICE": case["pcm"],
        "ZXFUSION_QMP_SOCKET": str(qmp_path),
        "ZXFUSION_DEBUG_LOG": str(debug_log),
        "ZXFUSION_SERIAL_LOG": str(serial_log),
        "ZXFUSION_SSH_HOST_PORT": str(free_port()),
        "ZXFUSION_NET_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT": str(free_port()),
    })
    if home.exists():
        shutil.copy2(home, home_copy)
    else:
        subprocess.run(["truncate", "-s", "256M", str(home_copy)], check=True)
        subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME",
                        str(home_copy)], check=True,
                       stdout=subprocess.DEVNULL)
    subprocess.run(["mdel", "-i", str(home_copy), "::/ZXFM.STA"],
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   check=False)
    env["ZXFUSION_HOME_IMAGE"] = str(home_copy)

    log_file = open(qemu_log, "w")
    vm = subprocess.Popen(["scripts/run-qemu.sh", str(image)], cwd=ROOT,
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
        send_text(command, "cd /mnt/vdisk\n")
        send_text(command, "zxfm\n")
        deadline = time.time() + 20
        while launch_count(debug_log) <= count and time.time() < deadline:
            time.sleep(0.1)
        if launch_count(debug_log) <= count:
            raise TimeoutError("ZXFM did not launch")
        time.sleep(0.5)
        send_text(command, "\n")
        deadline = time.time() + 20
        while launch_count(debug_log) <= count + 1 and time.time() < deadline:
            time.sleep(0.1)
        if launch_count(debug_log) <= count + 1:
            raise TimeoutError("ZX48 did not launch from ZXFM")
        time.sleep(2.0)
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
                vm.terminate()
                try:
                    vm.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    vm.kill()
            log_file.close()
            # The copied HOME image is only needed while the VM runs.
            if home_copy.exists():
                home_copy.unlink()
            home_lock = home_copy.with_name(home_copy.name + ".lock")
            if home_lock.exists():
                home_lock.unlink()

    rate, samples = read_qemu_wav(capture)
    window, rms = best_window(samples, rate)
    ay_freq = case.get("ay_freq",
                       AY48_FREQ if case["model"] == 48 else AY128_FREQ)
    beep_freq = BEEP48_FREQ if case["model"] == 48 else BEEP128_FREQ
    ay_amp = band_amplitude(window, rate, ay_freq)
    beep_amp = band_amplitude(window, rate, beep_freq)
    debug_text = debug_log.read_text(errors="replace") \
        if debug_log.exists() else ""
    pcm_accepted = "AC97 PCM user samples accepted" in debug_text
    if case["pcm"] == "ac97":
        if not pcm_accepted:
            raise AssertionError(f"{name}: AC'97 PCM was not accepted")
    elif pcm_accepted:
        raise AssertionError(f"{name}: unexpected AC'97 PCM in fallback case")
    if case["expect_ay"]:
        if ay_amp < 1000.0:
            raise AssertionError(f"{name}: AY tone missing (amp={ay_amp:.1f})")
    else:
        if ay_amp >= 500.0:
            raise AssertionError(f"{name}: unexpected AY tone (amp={ay_amp:.1f})")
    if case["expect_beeper"]:
        if beep_amp < 800.0:
            raise AssertionError(
                f"{name}: beeper tone missing (amp={beep_amp:.1f})")
    else:
        if beep_amp >= 500.0:
            raise AssertionError(
                f"{name}: unexpected beeper tone (amp={beep_amp:.1f})")
    return {
        "case": name,
        "snapshot": case["snapshot"],
        "pcm": case["pcm"],
        "ay_frequency": round(ay_freq, 2),
        "beeper_frequency": round(beep_freq, 2),
        "ay_amplitude": round(ay_amp, 1),
        "beeper_amplitude": round(beep_amp, 1),
        "window_rms": round(rms, 1),
        "captured_samples": len(samples),
        "pcm_accepted": pcm_accepted,
    }


def main():
    names = sys.argv[1:] or list(CASES)
    unknown = [name for name in names if name not in CASES]
    if unknown:
        raise SystemExit("unknown cases: " + ", ".join(unknown))
    BASE_OUT.mkdir(parents=True, exist_ok=True)
    results = []
    for name in names:
        print(f"--- {name} ---", flush=True)
        result = run_case(name, CASES[name])
        results.append(result)
        print(json.dumps(result), flush=True)
        (BASE_OUT / "results.json").write_text(
            json.dumps(results, indent=2) + "\n")
    print(f"ZX48 audio VM: {len(results)} cases passed", flush=True)


if __name__ == "__main__":
    main()
