#!/usr/bin/env python3
"""VM test for the +3 uPD765A floppy controller.

Boots the bundled +3 ROM with the Apache-2.0 licensed +3DOS test disk,
selects +3 BASIC, loads A:HELLO.BAS, saves A:COPY.BAS and formats A: through
+3DOS, comparing the resulting screens with checked-in golden frames and
+checking the modified disk image and its persistence.
"""

from __future__ import annotations

import argparse
import json
import os
import pathlib
import shutil
import socket
import subprocess
import sys
import time

from corpus import golden_dir, plus3, require, run_main, vdisk as corpus_vdisk

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "zx48-fdc-vm-test"
GOLDEN = golden_dir() / "FDCHELLO.PPM"
GOLDEN_SAVE = golden_dir() / "FDCSAVE.PPM"
GOLDEN_FORMAT_PROMPT = golden_dir() / "FDCPROMPT.PPM"
GOLDEN_FORMAT = golden_dir() / "FDCFORMAT.PPM"
QCODES = {
    " ": "spc",
    "\n": "ret",
    "/": "slash",
    ".": "dot",
    "-": "minus",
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


def send_combo(command, first: str, second: str, hold: int = 90) -> None:
    command("send-key", {"keys": [
        {"type": "qcode", "data": first},
        {"type": "qcode", "data": second}], "hold-time": hold})


def type_text(command, text: str) -> None:
    for char in text:
        send_key(command, QCODES.get(char, char.lower()), 60)
        time.sleep(0.16)


def type_upper(command, text: str) -> None:
    for char in text:
        send_combo(command, "shift", char.lower())
        time.sleep(0.18)


def load_ppm(path: pathlib.Path) -> tuple[int, int, bytes]:
    data = path.read_bytes()
    magic, dimensions, maximum, pixels = data.split(b"\n", 3)
    if magic != b"P6" or maximum != b"255":
        raise RuntimeError(f"unexpected PPM format in {path}")
    width, height = map(int, dimensions.split())
    if len(pixels) != width * height * 3:
        raise RuntimeError(f"truncated screendump {path}")
    return width, height, pixels


def normalize_screen(path: pathlib.Path) -> bytes:
    width, height, pixels = load_ppm(path)
    scale = min(width // 256, height // 192)
    if scale < 1:
        raise RuntimeError(f"screen too small: {width}x{height}")
    left = (width - 256 * scale) // 2
    top = (height - 192 * scale) // 2
    out = bytearray()
    for y in range(192):
        for x in range(256):
            offset = ((top + y * scale + scale // 2) * width +
                      left + x * scale + scale // 2) * 3
            out.extend(pixels[offset:offset + 3])
    return bytes(out)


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


def type_load_command(command) -> None:
    type_text(command, "load ")
    send_combo(command, "ctrl", "p")
    time.sleep(0.25)
    type_upper(command, "a")
    send_combo(command, "ctrl", "z")
    time.sleep(0.25)
    type_upper(command, "hello")
    send_combo(command, "ctrl", "m")
    time.sleep(0.25)
    type_upper(command, "bas")
    send_combo(command, "ctrl", "p")


def type_format_command(command) -> None:
    type_text(command, "format ")
    send_combo(command, "ctrl", "p")
    time.sleep(0.25)
    type_upper(command, "a")
    send_combo(command, "ctrl", "z")
    time.sleep(0.25)
    send_combo(command, "ctrl", "p")


def type_save_command(command) -> None:
    type_text(command, "save ")
    send_combo(command, "ctrl", "p")
    time.sleep(0.25)
    type_upper(command, "a")
    send_combo(command, "ctrl", "z")
    time.sleep(0.25)
    type_upper(command, "copy")
    send_combo(command, "ctrl", "m")
    time.sleep(0.25)
    type_upper(command, "bas")
    send_combo(command, "ctrl", "p")


def wait_for_screen(command, frame_path: pathlib.Path, expected: bytes,
                    timeout: float = 35.0) -> bool:
    deadline = time.time() + timeout
    while time.time() < deadline:
        command("screendump", {"filename": str(frame_path)})
        if normalize_screen(frame_path) == expected:
            return True
        time.sleep(1.0)
    return False


def shutdown_and_extract(vm, sock, command, home: pathlib.Path,
                         out: pathlib.Path) -> bytes:
    send_key(command, "esc")
    time.sleep(8.0)
    try:
        command("quit")
    except Exception:
        pass
    sock.close()
    try:
        vm.wait(timeout=15)
    except subprocess.TimeoutExpired:
        vm.terminate()
        try:
            vm.wait(timeout=10)
        except subprocess.TimeoutExpired:
            vm.kill()
    saved = out / "saved.dsk"
    subprocess.run(["mcopy", "-i", str(home), "::/HELLO.DSK", str(saved)],
                   check=True)
    return saved.read_bytes()


def run_case(mode: str, update_golden: bool) -> dict:
    names = {"read": "fdc-hello", "write": "fdc-save", "format": "fdc-format"}
    if mode not in names:
        raise ValueError(f"unknown FDC case: {mode}")
    name = names[mode]
    out = OUT / name
    safe_rmtree(out)
    out.mkdir(parents=True)
    vdisk = out / "vdisk"
    vdisk.mkdir()
    shutil.copy2(require(corpus_vdisk("PLUS3.ROM"),
                         "external/vdisk/PLUS3.ROM"),
                 vdisk / "PLUS3.ROM")
    fixture = require(plus3("HELLO.DSK"), "external/plus3/HELLO.DSK")

    home = out / "home.img"
    subprocess.run(["truncate", "-s", "256M", str(home)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(home)],
                   check=True, stdout=subprocess.DEVNULL)
    if mode == "read":
        shutil.copy2(fixture, vdisk / "HELLO.DSK")
        disk_path = "/mnt/vdisk/hello.dsk"
    else:
        subprocess.run(["mcopy", "-i", str(home), str(fixture),
                        "::HELLO.DSK"], check=True)
        disk_path = "/home/hello.dsk"

    qmp_path = out / "qmp.sock"
    debug_log = out / "debug.log"
    serial_log = out / "serial.log"
    qemu_log = out / "qemu.log"
    env = dict(os.environ)
    env.update({
        "HEADLESS": "1",
        "ZXFUSION_VDISK_DIR": str(vdisk),
        "ZXFUSION_HOME_IMAGE": str(home),
        "ZXFUSION_AUDIO_DRIVER": "none",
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
        type_text(command, "run zx48\n")
        deadline = time.time() + 20
        while launch_count(debug_log) <= count and time.time() < deadline:
            time.sleep(0.1)
        if launch_count(debug_log) <= count:
            raise TimeoutError("ZX48 did not launch")
        time.sleep(0.8)
        type_text(command, disk_path + "\n")
        time.sleep(3.5)

        send_key(command, "down")
        time.sleep(0.3)
        send_key(command, "ret")
        time.sleep(1.8)

        frame_path = out / "current.ppm"
        if mode == "format":
            type_format_command(command)
            time.sleep(0.3)
            send_key(command, "ret")
            if update_golden:
                time.sleep(8.0)
                command("screendump", {"filename": str(frame_path)})
                GOLDEN_FORMAT_PROMPT.write_bytes(b"P6\n256 192\n255\n" +
                                                 normalize_screen(frame_path))
            else:
                expected_prompt = GOLDEN_FORMAT_PROMPT.read_bytes().split(
                    b"\n", 3)[3]
                if not wait_for_screen(command, frame_path, expected_prompt):
                    raise AssertionError(
                        "the +3 FDC format did not reach the already-formatted "
                        f"prompt (last frame saved as {frame_path})")
            send_key(command, "y")
            time.sleep(0.3)
            if update_golden:
                time.sleep(15.0)
                command("screendump", {"filename": str(frame_path)})
                GOLDEN_FORMAT.write_bytes(b"P6\n256 192\n255\n" +
                                          normalize_screen(frame_path))
            else:
                expected_format = GOLDEN_FORMAT.read_bytes().split(
                    b"\n", 3)[3]
                if not wait_for_screen(command, frame_path, expected_format,
                                       timeout=45.0):
                    raise AssertionError(
                        "the +3 FDC format did not reach the 0 OK screen "
                        f"(last frame saved as {frame_path})")
                shutil.copy2(frame_path, out / "result.ppm")
            data = shutdown_and_extract(vm, sock, command, home, out)
            sock = None
            command = None
            if b"HELLO" in data or b"COPY" in data:
                raise AssertionError(
                    "the formatted disk still contains HELLO.BAS or COPY.BAS")
            if data.count(b"\xe5") < 180000:
                raise AssertionError(
                    "the formatted disk was not filled with the 0xE5 pattern")
            return {"case": name, "fixture": "HELLO.DSK",
                    "result": "FORMAT cleared HELLO/COPY; 0xE5 fill persisted",
                    "golden": GOLDEN_FORMAT.name}

        type_load_command(command)
        time.sleep(0.3)
        send_key(command, "ret")
        expected_load = GOLDEN.read_bytes().split(b"\n", 3)[3]
        if update_golden and mode == "read":
            time.sleep(15.0)
            command("screendump", {"filename": str(frame_path)})
            GOLDEN.write_bytes(b"P6\n256 192\n255\n" +
                               normalize_screen(frame_path))
        elif not wait_for_screen(command, frame_path, expected_load):
            raise AssertionError(
                "the +3 FDC load did not reach the HELLO.BAS 0 OK screen "
                f"(last frame saved as {frame_path})")

        if mode == "read":
            if not update_golden:
                shutil.copy2(frame_path, out / "result.ppm")
            return {"case": name, "fixture": "HELLO.DSK",
                    "result": "0 OK, 0:1", "golden": GOLDEN.name}

        send_key(command, "ret")
        time.sleep(1.0)
        type_save_command(command)
        time.sleep(0.3)
        send_key(command, "ret")

        expected_save = GOLDEN_SAVE.read_bytes().split(b"\n", 3)[3]
        if update_golden:
            time.sleep(15.0)
            command("screendump", {"filename": str(frame_path)})
            GOLDEN_SAVE.write_bytes(b"P6\n256 192\n255\n" +
                                    normalize_screen(frame_path))
        elif not wait_for_screen(command, frame_path, expected_save):
            raise AssertionError(
                "the +3 FDC save did not reach the COPY.BAS 0 OK screen "
                f"(last frame saved as {frame_path})")
        else:
            shutil.copy2(frame_path, out / "result.ppm")

        data = shutdown_and_extract(vm, sock, command, home, out)
        sock = None
        command = None
        if b"HELLO   BAS" not in data or b"COPY    BAS" not in data:
            raise AssertionError(
                "the runtime did not persist the newly saved COPY.BAS entry")
        return {"case": name, "fixture": "HELLO.DSK",
                "result": "COPY.BAS persisted", "golden": GOLDEN_SAVE.name}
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


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--update-golden", action="store_true",
                        help="replace all four FDC PPM goldens")
    args = parser.parse_args()
    require(corpus_vdisk("PLUS3.ROM"), "external/vdisk/PLUS3.ROM")
    require(plus3("HELLO.DSK"), "external/plus3/HELLO.DSK")
    if args.update_golden:
        golden_dir().mkdir(parents=True, exist_ok=True)
    else:
        for path in (GOLDEN, GOLDEN_SAVE, GOLDEN_FORMAT_PROMPT, GOLDEN_FORMAT):
            require(path, f"external/golden/{path.name}")
    OUT.mkdir(parents=True, exist_ok=True)
    results = [run_case("read", args.update_golden),
               run_case("write", args.update_golden),
               run_case("format", args.update_golden)]
    for result in results:
        print(json.dumps(result), flush=True)
    print("ZX48 FDC VM: +3 ROM probe, uPD765 read/write/format and +3DOS "
          "HELLO.BAS/COPY.BAS persistence passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(run_main(main))
