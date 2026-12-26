#!/usr/bin/env python3
"""End-to-end VM test for ZX48 opt-in TAP/TZX pulse loading.

The test boots the kernel shell, starts ZX48 without a startup path, enters
PULSE or TZX, mounts a project-owned fixture, types LOAD "" into the Spectrum
BASIC ROM, and then RUNs the loaded program.  PULSEBAS sets the border red;
EARLOAD loads a CODE block and runs a custom Z80 routine that reads port 0xFE
directly and changes the border to green after observing the waveform.
"""

import json
import os
import pathlib
import shutil
import socket
import subprocess
import sys
import time

from corpus import require, run_main, vdisk as corpus_vdisk

ROOT = pathlib.Path(__file__).resolve().parents[1]
BASE_OUT = ROOT / "build" / "zx48-pulse-vm-test"

CASES = {
    "pulse": {
        "command": "PULSE", "fixture": "PULSEBAS.TAP",
        "expected": 2, "auto_run": False, "load_wait": 25.0,
        "after_run": 1.5,
    },
    "tzx": {
        "command": "TZX", "fixture": "PULSEBAS.TZX",
        "expected": 2, "auto_run": False, "load_wait": 25.0,
        "after_run": 1.5,
    },
    "earload-pulse": {
        "command": "PULSE", "fixture": "EARLOAD.TAP",
        "expected": 4, "auto_run": True, "load_wait": 30.0,
        "after_run": 0.0,
    },
    "earload-tzx": {
        "command": "TZX", "fixture": "EARLOAD.TZX",
        "expected": 4, "auto_run": True, "load_wait": 30.0,
        "after_run": 0.0,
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


def send_key(command, qcode, hold=60):
    command("send-key", {"keys": [
        {"type": "qcode", "data": qcode}], "hold-time": hold})


def key_event(command, qcode, down):
    command("input-send-event", {"events": [
        {"type": "key", "data": {
            "down": bool(down),
            "key": {"type": "qcode", "data": qcode},
        }}
    ]})


def type_text(command, text):
    for char in text:
        send_key(command, QCODES.get(char, char.lower()), 50)
        time.sleep(0.05)


def type_quote(command):
    # PC Control is SYMBOL SHIFT in the Spectrum input matrix; P carries '"'.
    key_event(command, "ctrl", True)
    time.sleep(0.04)
    key_event(command, "p", True)
    time.sleep(0.08)
    key_event(command, "p", False)
    time.sleep(0.04)
    key_event(command, "ctrl", False)
    time.sleep(0.06)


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


def load_ppm(path):
    data = path.read_bytes()
    magic, dimensions, maximum, pixels = data.split(b"\n", 3)
    if magic != b"P6" or maximum != b"255":
        raise RuntimeError(f"unexpected screendump format in {path}")
    width, height = map(int, dimensions.split())
    if len(pixels) != width * height * 3:
        raise RuntimeError(f"truncated screendump {path}")
    return width, height, pixels


def pixel(pixels, width, x, y):
    offset = (y * width + x) * 3
    return pixels[offset], pixels[offset + 1], pixels[offset + 2]


def border_colour(path):
    width, height, pixels = load_ppm(path)
    scale = min(width // 256, height // 192)
    top = (height - 192 * scale) // 2
    rgb = pixel(pixels, width, width // 2, max(0, top // 2))
    # Spectrum colour code bits: 0=blue, 1=red, 2=green.
    colour = (1 if rgb[2] > 0x80 else 0) | \
             (2 if rgb[0] > 0x80 else 0) | \
             (4 if rgb[1] > 0x80 else 0)
    return colour, rgb


def run_case(name):
    config = CASES[name]
    command_name = config["command"]
    fixture_name = config["fixture"]
    expected = config["expected"]
    out = BASE_OUT / name
    safe_rmtree(out)
    out.mkdir(parents=True)
    image = ROOT / "build" / "ZXFusion.img"
    if not image.exists():
        raise RuntimeError("build/ZXFusion.img is missing; run make image")
    vdisk = out / "vdisk"
    vdisk.mkdir()
    for fixture in ("48.ROM", fixture_name):
        if fixture == "48.ROM":
            source = require(corpus_vdisk("48.ROM"),
                             "external/vdisk/48.ROM")
        else:
            source = ROOT / "vdisk" / fixture
            if not source.exists():
                raise RuntimeError(f"vdisk/{fixture} is missing")
        shutil.copy2(source, vdisk / fixture)
    home = ROOT / "build" / "ZXFusion.home.img"
    home_copy = out / "home.img"
    if home.exists():
        shutil.copy2(home, home_copy)
    else:
        subprocess.run(["truncate", "-s", "256M", str(home_copy)], check=True)
        subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME",
                        str(home_copy)], check=True,
                       stdout=subprocess.DEVNULL)
    qmp_path = out / "qmp.sock"
    debug_log = out / "debug.log"
    serial_log = out / "serial.log"
    qemu_log = out / "qemu.log"
    env = dict(os.environ)
    env.update({
        "HEADLESS": "1",
        "ZXFUSION_VDISK_DIR": str(vdisk),
        "ZXFUSION_AUDIO_DRIVER": "none",
        "ZXFUSION_PCM_DEVICE": "none",
        "ZXFUSION_QMP_SOCKET": str(qmp_path),
        "ZXFUSION_DEBUG_LOG": str(debug_log),
        "ZXFUSION_SERIAL_LOG": str(serial_log),
        "ZXFUSION_HOME_IMAGE": str(home_copy),
        "ZXFUSION_SSH_HOST_PORT": str(free_port()),
        "ZXFUSION_NET_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT": str(free_port()),
    })
    log_file = open(qemu_log, "w")
    vm = subprocess.Popen(["scripts/run-qemu.sh", str(image)], cwd=ROOT,
                          env=env, stdout=log_file, stderr=log_file)
    sock = None
    command = None
    observations = []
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

        def capture(label):
            path = out / f"{label}.ppm"
            command("screendump", {"filename": str(path)})
            colour, rgb = border_colour(path)
            observations.append({"state": label, "colour": colour,
                                 "rgb": list(rgb)})
            return colour

        count = launch_count(debug_log)
        type_text(command, "run zx48\n")
        deadline = time.time() + 15
        while launch_count(debug_log) <= count and time.time() < deadline:
            time.sleep(0.1)
        if launch_count(debug_log) <= count:
            capture("shell-failure")
            raise TimeoutError("ZX48 did not launch from the shell")
        time.sleep(0.5)
        type_text(command, command_name + "\n")
        time.sleep(0.5)
        type_text(command, "/mnt/vdisk/" + fixture_name.lower() + "\n")
        time.sleep(3.0)
        before = capture("basic")
        if before == expected:
            raise AssertionError(
                f"border was already {expected} before RUN; loading may have "
                "executed the test program")

        # K-mode keyword J enters LOAD; the extra space is harmless.  Two
        # SYMBOL SHIFT+P chords produce the quoted empty tape name.
        send_key(command, "j", 80)
        time.sleep(0.1)
        send_key(command, "spc", 60)
        time.sleep(0.1)
        type_quote(command)
        type_quote(command)
        send_key(command, "ret", 80)
        time.sleep(config["load_wait"])
        loaded = capture("loaded")
        if config["auto_run"]:
            if loaded != expected:
                raise AssertionError(
                    f"{name}: expected border {expected} after the chain "
                    f"load, got {loaded} (before={before})")
            return {"case": name, "command": command_name,
                    "fixture": fixture_name, "expected": expected,
                    "auto_run": True, "before": before,
                    "loaded": loaded, "ran": loaded,
                    "observations": observations}
        if loaded == expected:
            raise AssertionError(
                f"border became {expected} before RUN; the test program "
                "started early")
        # K-mode keyword R enters RUN; an extra space is accepted.
        send_key(command, "r", 80)
        time.sleep(0.1)
        send_key(command, "spc", 60)
        send_key(command, "ret", 80)
        time.sleep(config["after_run"])
        ran = capture("ran")
        if ran != expected:
            raise AssertionError(
                f"{name}: expected border {expected} after RUN, got {ran} "
                f"(before={before}, loaded={loaded})")
        return {"case": name, "command": command_name,
                "fixture": fixture_name, "expected": expected,
                "auto_run": False,
                "before": before,
                "loaded": loaded, "ran": ran, "observations": observations}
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
            if home_copy.exists():
                home_copy.unlink()
            home_lock = home_copy.with_name(home_copy.name + ".lock")
            if home_lock.exists():
                home_lock.unlink()


def main():
    names = sys.argv[1:] or list(CASES)
    unknown = [name for name in names if name not in CASES]
    if unknown:
        raise SystemExit("unknown cases: " + ", ".join(unknown))
    require(corpus_vdisk("48.ROM"), "external/vdisk/48.ROM")
    BASE_OUT.mkdir(parents=True, exist_ok=True)
    results = []
    for name in names:
        print(f"--- {name} ---", flush=True)
        result = run_case(name)
        results.append(result)
        print(json.dumps(result), flush=True)
        (BASE_OUT / "results.json").write_text(
            json.dumps(results, indent=2) + "\n")
    print(f"ZX48 pulse VM: {len(results)} cases passed", flush=True)


if __name__ == "__main__":
    raise SystemExit(run_main(main))
