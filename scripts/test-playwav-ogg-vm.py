#!/usr/bin/env python3
"""VM check: Ogg Vorbis playback through PLAYWAV and ZXFM.

Fixtures are decoded with a host build of the same vendored Tremor source;
PLAYWAV's multi-channel average downmix and 48k FIR/44.1k resampler reference
are reproduced independently in Python. Chained OGG links use distinct serial
numbers and the same rate/channels. The shell path is checked with PCM
comparison and the ZXFM Enter path is checked through the AC97 acceptance log.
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

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "playwav-ogg-vm-test"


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


def log_count(path, text):
    return path.read_text(errors="replace").count(text) if path.exists() else 0


def trunc_div(a, b):
    return -((-a) // b) if a < 0 else a // b


def fir_coeffs():
    source = (ROOT / "src/user/playwav.c").read_text()
    block = source.split("playwav_fir[PLAYWAV_FIR_TAPS] = {", 1)[1].split("};", 1)[0]
    return [int(x) for x in block.replace("\n", " ").split(",") if x.strip()]


def lowpass(samples):
    coeffs = fir_coeffs()
    taps = len(coeffs)
    history = [0] * taps
    position = 0
    primed = False
    output = []
    for sample in samples:
        if not primed:
            history = [sample] * taps
            position = 0
            primed = True
        history[position] = sample
        total = 0
        index = position
        for tap in coeffs:
            total += tap * history[index]
            index = index - 1 if index > 0 else taps - 1
        position = (position + 1) % taps
        output.append(trunc_div(total + 16384, 32768) if total >= 0
                      else -trunc_div(-total + 16384, 32768))
    return output


def resample(samples, rate):
    count = len(samples) * 44100 // rate
    output = []
    last = (len(samples) - 1) * 44100
    for index in range(count):
        value = index * rate
        if value > last:
            output.append(samples[-1])
            continue
        source = value // 44100
        remainder = value % 44100
        if remainder == 0:
            output.append(samples[source])
            continue
        first = samples[source]
        second = samples[source + 1]
        scaled = (second - first) * remainder
        rounded = (trunc_div(scaled + 22050, 44100) if scaled >= 0
                   else -trunc_div(-scaled + 22050, 44100))
        output.append(first + rounded)
    return output


def tone_stream(stream):
    result = []
    zeros = []
    for sample in stream:
        if abs(sample) <= 256:
            zeros.append(sample)
        else:
            if len(zeros) > 64:
                zeros = []
            result.extend(zeros)
            zeros = []
            result.append(sample)
    if len(zeros) <= 64:
        result.extend(zeros)
    return result


def fixture_reference(fixture):
    decoder = ROOT / "build" / "host-oggdecode"
    result = subprocess.run([str(decoder), str(ROOT / "vdisk" / fixture)],
                            capture_output=True, check=True)
    channels, rate, total = (int(part) for part in
                             result.stderr.decode().strip().split())
    values = struct.unpack("<" + "h" * (len(result.stdout) // 2), result.stdout)
    if channels == 1:
        mono = list(values)
    else:
        mono = [trunc_div(sum(values[index:index + channels]), channels)
                for index in range(0, len(values), channels)]
    assert len(mono) == total
    if rate == 48000:
        mono = lowpass(mono)
    return {"channels": channels, "rate": rate, "total": total,
            "pcm": mono, "reference": resample(mono, rate)}


def start_vm(name, fixtures):
    folder = OUT / name
    if folder.exists():
        shutil.rmtree(folder)
    folder.mkdir(parents=True)
    vdisk = folder / "vdisk"
    vdisk.mkdir()
    for fixture in fixtures:
        shutil.copy2(ROOT / "vdisk" / fixture, vdisk / fixture)
    debug_log = folder / "debug.log"
    serial_log = folder / "serial.log"
    qemu_log = folder / "qemu.log"
    capture = folder / "capture.wav"
    qmp_path = folder / "qmp.sock"
    image = ROOT / "build" / "ZXFusion.img"
    if not image.exists():
        raise SystemExit("build/ZXFusion.img is missing; run make image")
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
        home_copy = folder / "home.img"
        shutil.copy2(home, home_copy)
        subprocess.run(["mdel", "-i", str(home_copy), "::/ZXFM.STA"],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       check=False)
        env["ZXFUSION_HOME_IMAGE"] = str(home_copy)
    log_file = open(qemu_log, "w")
    vm = subprocess.Popen(["scripts/run-qemu.sh", str(image)], cwd=ROOT,
                          env=env, stdout=log_file, stderr=log_file)
    try:
        deadline = time.time() + 90
        while time.time() < deadline:
            if vm.poll() is not None:
                raise RuntimeError(f"VM exited before boot; inspect {qemu_log}")
            if debug_log.exists() and "persistent HOME mounted as FAT16" in \
                    debug_log.read_text(errors="replace"):
                break
            time.sleep(0.1)
        else:
            raise TimeoutError("timed out waiting for boot")
        time.sleep(1.0)
        deadline = time.time() + 20
        while not qmp_path.exists() and time.time() < deadline:
            time.sleep(0.1)
        if not qmp_path.exists():
            raise TimeoutError("QMP socket did not appear")
        sock, command = qmp_connect(qmp_path)
    except Exception:
        try:
            if vm.poll() is None:
                vm.terminate()
                try:
                    vm.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    vm.kill()
        finally:
            log_file.close()
        raise
    return {"folder": folder, "vm": vm, "sock": sock, "command": command,
            "debug_log": debug_log, "capture": capture, "log_file": log_file}


def stop_vm(state):
    try:
        try:
            state["command"]("quit")
        except Exception:
            pass
        state["sock"].close()
    finally:
        vm = state["vm"]
        if vm.poll() is None:
            vm.terminate()
            try:
                vm.wait(timeout=10)
            except subprocess.TimeoutExpired:
                vm.kill()
        state["log_file"].close()


def capture_levels(capture):
    data = capture.read_bytes()
    if len(data) <= 44:
        return [], 0
    payload = data[44:]
    count = len(payload) // 4
    values = struct.unpack("<" + "h" * (count * 2), payload[:count * 4])
    left = values[::2]
    right = values[1::2]
    return left, right


def run_shell_case(name, fixture, shell_path, reference):
    state = start_vm(name, [fixture])
    debug_log = state["debug_log"]
    capture = state["capture"]
    try:
        before_accepted = log_count(debug_log, "AC97 PCM user samples accepted")
        before_exit = log_count(debug_log, "user application exited")
        send_text(state["command"], f"playwav {shell_path}\n")
        deadline = time.time() + 30
        while time.time() < deadline:
            if log_count(debug_log, "AC97 PCM user samples accepted") > before_accepted:
                break
            time.sleep(0.1)
        else:
            raise AssertionError(f"{name}: AC97 samples were not accepted")
        deadline = time.time() + 30
        while time.time() < deadline:
            if log_count(debug_log, "user application exited") > before_exit:
                break
            time.sleep(0.1)
        else:
            raise TimeoutError(f"{name}: PLAYWAV did not exit")
        time.sleep(0.7)
        left = []
    finally:
        stop_vm(state)
    left, right = capture_levels(capture)
    assert left, f"{name}: empty capture"
    assert left == right, f"{name}: capture channels differ"
    expected = tone_stream(reference["reference"])
    observed = tone_stream(left)
    mismatches = sum(a != b for a, b in zip(expected, observed))
    result = {"case": name, "fixture": fixture, "channels": reference["channels"],
              "rate": reference["rate"], "frames": reference["total"],
              "captured_frames": len(left), "expected_tone": len(expected),
              "observed_tone": len(observed), "mismatches": mismatches,
              "peak": max(map(abs, observed), default=0)}
    print(json.dumps(result), flush=True)
    assert len(expected) == len(observed) and mismatches == 0, result
    return result


def run_zxfm_case(name, fixture):
    state = start_vm(name, [fixture])
    debug_log = state["debug_log"]
    try:
        count = log_count(debug_log, "entering user application from shell")
        send_text(state["command"], "cd /mnt/vdisk\n")
        send_text(state["command"], "zxfm\n")
        deadline = time.time() + 20
        while time.time() < deadline:
            if log_count(debug_log, "entering user application from shell") > count:
                break
            time.sleep(0.1)
        else:
            raise TimeoutError(f"{name}: ZXFM did not launch")
        time.sleep(0.6)
        count = log_count(debug_log, "entering user application from shell")
        exits = log_count(debug_log, "user application exited")
        accepted = log_count(debug_log, "AC97 PCM user samples accepted")
        state["command"]("send-key", {"keys": [{"type": "qcode", "data": "ret"}],
                                      "hold-time": 40})
        deadline = time.time() + 30
        while time.time() < deadline:
            if (log_count(debug_log, "entering user application from shell") > count
                    and log_count(debug_log, "AC97 PCM user samples accepted") > accepted):
                break
            time.sleep(0.1)
        else:
            raise AssertionError(f"{name}: ZXFM did not launch OGG playback")
        deadline = time.time() + 30
        while time.time() < deadline:
            if log_count(debug_log, "user application exited") >= exits + 2:
                break
            time.sleep(0.1)
        else:
            raise TimeoutError(f"{name}: OGG playback did not exit")
        time.sleep(0.5)
        result = {"case": name, "fixture": fixture, "zxfm_launch": True,
                  "ac97_accepted": True}
        print(json.dumps(result), flush=True)
        return result
    finally:
        stop_vm(state)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    subprocess.run(["make", "build/host-oggdecode"], cwd=ROOT, check=True)
    results = []
    for name, fixture, shell_path in (
            ("ogg-44k-mono", "OGGTEST.OGG", "/mnt/vdisk/oggtest.ogg"),
            ("ogg-48k-stereo", "OGG48.OGG", "/mnt/vdisk/ogg48.ogg"),
            ("ogg-8k-stereo", "OGG8K.OGG", "/mnt/vdisk/ogg8k.ogg"),
            ("ogg-44k-6ch", "OGG6CH.OGG", "/mnt/vdisk/ogg6ch.ogg"),
            ("ogg-44k-chained", "OGGCHAIN.OGG", "/mnt/vdisk/oggchain.ogg")):
        reference = fixture_reference(fixture)
        results.append(run_shell_case(name, fixture, shell_path, reference))
    results.append(run_zxfm_case("zxfm-ogg", "OGGTEST.OGG"))
    (OUT / "results.json").write_text(json.dumps(results, indent=2))
    print("PLAYWAV OGG VM: shell playback and ZXFM launch passed")


if __name__ == "__main__":
    main()
