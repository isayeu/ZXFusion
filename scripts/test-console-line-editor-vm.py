#!/usr/bin/env python3
"""VM regression for the local shell line editor.

The test compares the rendered result of edited input with the same command
typed directly.  This verifies the actual keyboard path, including QMP -> PS/2
translation, rather than only testing the editor data structure on the host.
"""

from __future__ import annotations

import os
import pathlib
import shutil
import socket
import subprocess
import json
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "console-line-editor-vm"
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


def send_key(command, qcode: str, hold: int = 60) -> None:
    command("send-key", {"keys": [{"type": "qcode", "data": qcode}],
                          "hold-time": hold})


def type_text(command, text: str) -> None:
    for char in text:
        send_key(command, QCODES.get(char, char.lower()), 50)
        time.sleep(0.25)


def load_ppm(path: pathlib.Path) -> tuple[int, int, bytes]:
    data = path.read_bytes()
    magic, dimensions, maximum, pixels = data.split(b"\n", 3)
    if magic != b"P6" or maximum != b"255":
        raise RuntimeError(f"unexpected PPM format in {path}")
    width, height = map(int, dimensions.split())
    if len(pixels) != width * height * 3:
        raise RuntimeError(f"truncated screendump {path}")
    return width, height, pixels


def content(path: pathlib.Path) -> bytes:
    width, height, pixels = load_ppm(path)
    # Compare only the active prompt row.  Previous commands can remain in the
    # transcript if a QMP Enter arrives during the next polling tick; the line
    # editor itself is always rendered at this fixed bottom-row location.
    top = max(0, height - 50)
    bottom = height
    left = 32
    right = min(width, 112)  # omit the blinking cursor cell after the text
    return b"".join(pixels[y * width * 3 + left * 3:
                           y * width * 3 + right * 3]
                    for y in range(top, bottom))


def capture(command, path: pathlib.Path) -> None:
    time.sleep(0.7)
    command("screendump", {"filename": str(path)})


def run_case() -> dict:
    out = ROOT / "build" / "console-line-editor-vm"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    vdisk = out / "vdisk"
    vdisk.mkdir()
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
        "ZXFUSION_SSH_HOST_PORT": str(free_port()),
        "ZXFUSION_NET_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT": str(free_port()),
    })
    log_file = open(qemu_log, "w")
    vm = subprocess.Popen(
        ["scripts/run-qemu.sh", str(ROOT / "build" / "ZXFusion.img")],
        cwd=ROOT, env=env, stdout=log_file, stderr=log_file,
        start_new_session=True)
    sock = None
    command = None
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
        deadline = time.time() + 20
        while not qmp_path.exists() and time.time() < deadline:
            time.sleep(0.1)
        sock, command = qmp_connect(qmp_path)

        type_text(command, "clear\n")
        type_text(command, "pwd")
        capture(command, out / "pwd-direct.ppm")

        type_text(command, "clear\n")
        type_text(command, "pw")
        send_key(command, "tab", 60)
        time.sleep(0.35)
        capture(command, out / "pwd-tab.ppm")
        send_key(command, "ret", 60)
        time.sleep(0.35)

        type_text(command, "clear\n")
        type_text(command, "echo x")
        capture(command, out / "echo-direct.ppm")

        type_text(command, "clear\n")
        type_text(command, "echo ax")
        send_key(command, "left", 60)
        time.sleep(0.2)
        send_key(command, "backspace", 60)
        time.sleep(0.2)
        capture(command, out / "echo-edited.ppm")
        send_key(command, "ret", 60)
        time.sleep(0.35)

        type_text(command, "clear\n")
        type_text(command, "cat /mnt/vdisk/readme.txt")
        capture(command, out / "file-direct.ppm")

        type_text(command, "clear\n")
        type_text(command, "cat /mnt/vdisk/read")
        send_key(command, "tab", 60)
        time.sleep(0.35)
        capture(command, out / "file-tab.ppm")
        send_key(command, "ret", 60)
        time.sleep(0.35)
    finally:
        try:
            if sock is not None and command is not None:
                try:
                    command("quit")
                except Exception:
                    pass
                sock.close()
        finally:
            try:
                os.killpg(os.getpgid(vm.pid), 15)
                vm.wait(timeout=10)
            except Exception:
                try:
                    os.killpg(os.getpgid(vm.pid), 9)
                except Exception:
                    pass
            log_file.close()

    if content(out / "pwd-direct.ppm") != content(out / "pwd-tab.ppm"):
        raise AssertionError("pw<Tab> did not produce the same command as pwd")
    if content(out / "echo-direct.ppm") != content(out / "echo-edited.ppm"):
        raise AssertionError("arrow/Backspace editing did not produce echo x")
    if content(out / "file-direct.ppm") != content(out / "file-tab.ppm"):
        raise AssertionError("file<Tab> did not produce the same command as the full path")
    return {"case": "line-editor", "tab_completion": True,
            "file_completion": True,
            "left_arrow": True, "backspace": True}


def main() -> int:
    print(run_case(), flush=True)
    print("Text line editor VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
