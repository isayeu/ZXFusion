#!/usr/bin/env python3
"""VM input test for ZX48 keyboard profiles and Kempston.

Launches the project-generated INPUTJOY.SNA / INPUTKEY.SNA diagnostics through
ZXFM, sends deterministic QMP key-down/key-up events, and samples the Spectrum
border from QEMU screendumps.  The diagnostics encode the active input state as
a border colour, so a complete screen frame is the golden reference.
"""

import json
import os
import pathlib
import shutil
import socket
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
BASE_OUT = ROOT / "build" / "zx48-input-vm-test"

CASES = {
    "joy": "INPUTJOY.SNA",
    "key": "INPUTKEY.SNA",
}

QCODES = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot", "-": "minus"}


def free_port(used=None):
    """Return a currently free port, avoiding ports already selected for QEMU."""
    used = used if used is not None else set()
    while True:
        sock = socket.socket()
        sock.bind(("127.0.0.1", 0))
        port = sock.getsockname()[1]
        sock.close()
        if port not in used:
            used.add(port)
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


def send_key(command, qcode, hold=80):
    command("send-key", {"keys": [
        {"type": "qcode", "data": qcode}], "hold-time": hold})


def key_event(command, qcode, down):
    command("input-send-event", {"events": [
        {"type": "key", "data": {
            "down": bool(down),
            "key": {"type": "qcode", "data": qcode},
        }}
    ]})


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
    snapshot_name = CASES[name]
    out = BASE_OUT / name
    safe_rmtree(out)
    out.mkdir(parents=True)
    snapshot = ROOT / "vdisk" / snapshot_name
    if not snapshot.exists():
        raise RuntimeError(
            f"vdisk/{snapshot_name} is missing; run "
            "python3 scripts/make-zx48-input-demo.py")
    image = ROOT / "build" / "ZXFusion.img"
    if not image.exists():
        raise RuntimeError("build/ZXFusion.img is missing; run make image")
    vdisk = out / "vdisk"
    vdisk.mkdir()
    shutil.copy2(snapshot, vdisk / snapshot.name)

    home = ROOT / "build" / "ZXFusion.home.img"
    home_copy = out / "home.img"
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
    qmp_path = out / "qmp.sock"
    debug_log = out / "debug.log"
    serial_log = out / "serial.log"
    qemu_log = out / "qemu.log"
    env = dict(os.environ)
    ports = set()
    env.update({
        "HEADLESS": "1",
        "ZXFUSION_VDISK_DIR": str(vdisk),
        "ZXFUSION_AUDIO_DRIVER": "none",
        "ZXFUSION_PCM_DEVICE": "none",
        "ZXFUSION_QMP_SOCKET": str(qmp_path),
        "ZXFUSION_DEBUG_LOG": str(debug_log),
        "ZXFUSION_SERIAL_LOG": str(serial_log),
        "ZXFUSION_HOME_IMAGE": str(home_copy),
        "ZXFUSION_SSH_HOST_PORT": str(free_port(ports)),
        "ZXFUSION_NET_HOST_PORT": str(free_port(ports)),
        "ZXFUSION_SSH_REMOTE_HOST_PORT": str(free_port(ports)),
        "ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT": str(free_port(ports)),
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
        count = launch_count(debug_log)
        for char in "cd /mnt/vdisk\n":
            send_key(command, QCODES.get(char, char.lower()), 50)
            time.sleep(0.05)
        time.sleep(0.3)
        for char in "zxfm\n":
            send_key(command, QCODES.get(char, char.lower()), 50)
            time.sleep(0.07)
        time.sleep(0.25)
        deadline = time.time() + 20
        while launch_count(debug_log) <= count and time.time() < deadline:
            time.sleep(0.1)
        if launch_count(debug_log) <= count:
            raise TimeoutError("ZXFM did not launch")
        time.sleep(0.5)
        send_key(command, "ret", 80)
        deadline = time.time() + 20
        while launch_count(debug_log) <= count + 1 and time.time() < deadline:
            time.sleep(0.1)
        if launch_count(debug_log) <= count + 1:
            raise TimeoutError("ZX48 did not launch from ZXFM")
        time.sleep(1.0)

        def capture(label):
            path = out / f"{label}.ppm"
            command("screendump", {"filename": str(path)})
            colour, rgb = border_colour(path)
            observations.append({"state": label, "colour": colour,
                                 "rgb": list(rgb)})
            return colour

        def expect(label, expected):
            colour = capture(label)
            if colour != expected:
                raise AssertionError(
                    f"{name}/{label}: expected border {expected}, "
                    f"got {colour} (rgb={observations[-1]['rgb']})")

        expect("initial", 0)
        if name == "joy":
            for qcode, label, expected in (
                    ("up", "up", 4), ("down", "down", 3),
                    ("left", "left", 2), ("right", "right", 1),
                    ("spc", "fire", 5)):
                key_event(command, qcode, True)
                time.sleep(0.2)
                expect(label, expected)
                key_event(command, qcode, False)
                time.sleep(0.15)
                expect(label + "-release", 0)
        else:
            # Cursor profile: arrows synthesize 5/8/6/7, not QAOP keys.
            key_event(command, "up", True)
            time.sleep(0.2)
            expect("cursor-up", 0)
            key_event(command, "up", False)
            time.sleep(0.15)
            key_event(command, "q", True)
            time.sleep(0.2)
            expect("cursor-q", 1)
            key_event(command, "q", False)
            time.sleep(0.15)
            expect("cursor-q-release", 0)
            for _ in range(4):
                key_event(command, "f8", True)
                time.sleep(0.12)
                key_event(command, "f8", False)
                time.sleep(0.2)
            expect("qaop", 0)
            for qcode, label, expected in (
                    ("up", "qaop-up", 1), ("down", "qaop-down", 2),
                    ("left", "qaop-left", 4), ("right", "qaop-right", 3),
                    ("spc", "qaop-fire", 5)):
                key_event(command, qcode, True)
                time.sleep(0.2)
                expect(label, expected)
                key_event(command, qcode, False)
                time.sleep(0.15)
                expect(label + "-release", 0)
        return {"case": name, "snapshot": snapshot_name,
                "observations": observations}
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
    BASE_OUT.mkdir(parents=True, exist_ok=True)
    results = []
    for name in names:
        print(f"--- {name} ---", flush=True)
        result = run_case(name)
        results.append(result)
        print(json.dumps(result), flush=True)
        (BASE_OUT / "results.json").write_text(
            json.dumps(results, indent=2) + "\n")
    print(f"ZX48 input VM: {len(results)} cases passed", flush=True)


if __name__ == "__main__":
    main()
