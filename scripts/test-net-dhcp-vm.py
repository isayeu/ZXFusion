#!/usr/bin/env python3
"""End-to-end VM test for DHCP configuration and on-link routing.

Boots with a custom QEMU user-mode network, checks the DHCP lease in the debug
log and queries the kernel status endpoint through its host port forward to
verify that the guest actually uses the leased address.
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
OUT = ROOT / "build" / "net-dhcp-vm-test"
LEASE_IP = "192.168.77.90"
LEASE_LINE = (
    "ZX Fusion: DHCP lease ip=192.168.77.90 mask=255.255.255.0 "
    "gateway=192.168.77.2 dns=192.168.77.3"
)
CONFIG_LINE = "ZX Fusion: network config dhcp"
NET_EXTRA = ",net=192.168.77.0/24,dhcpstart=192.168.77.90,host=192.168.77.2,dns=192.168.77.3"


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


def query_status(port: int, timeout: float) -> bytes:
    with socket.create_connection(("127.0.0.1", port), timeout=timeout) as client:
        client.settimeout(timeout)
        client.sendall(b"STATUS\n")
        data = bytearray()
        while b"\n" not in data:
            part = client.recv(256)
            if not part:
                break
            data.extend(part)
        return bytes(data)


def main() -> int:
    if OUT.exists():
        safe_rmtree(OUT)
    OUT.mkdir(parents=True)
    vdisk = OUT / "vdisk"
    vdisk.mkdir()
    home = OUT / "home.img"
    make_home(home)

    qmp_path = OUT / "qmp.sock"
    debug_log = OUT / "debug.log"
    serial_log = OUT / "serial.log"
    qemu_log = OUT / "qemu.log"
    net_port = free_port()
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
        "ZXFUSION_NET_HOST_PORT": str(net_port),
        "ZXFUSION_SSH_REMOTE_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT": str(free_port()),
        "ZXFUSION_NET_EXTRA": NET_EXTRA,
    })
    log_file = open(qemu_log, "w")
    vm = subprocess.Popen(["scripts/run-qemu.sh", str(ROOT / "build" /
                                                      "ZXFusion.img")],
                          cwd=ROOT, env=env, stdout=log_file, stderr=log_file)
    sock = None
    command = None
    try:
        deadline = time.time() + 90
        lease_seen = False
        while time.time() < deadline:
            if vm.poll() is not None:
                raise RuntimeError(f"VM exited before boot; inspect {qemu_log}")
            if debug_log.exists():
                text = debug_log.read_text(errors="replace")
                if LEASE_LINE in text and CONFIG_LINE in text:
                    lease_seen = True
                if "persistent HOME mounted as FAT16" in text and lease_seen:
                    break
            time.sleep(0.1)
        else:
            raise TimeoutError("timed out waiting for DHCP lease and boot")
        if not lease_seen:
            raise AssertionError(
                "DHCP lease or /ETC/NETWORK.CFG processing line missing from debug log")

        response = b""
        deadline = time.time() + 30
        while time.time() < deadline:
            try:
                response = query_status(net_port, 2.0)
            except (TimeoutError, ConnectionError, OSError):
                time.sleep(0.2)
                continue
            if response.startswith(b"ZXFUSION/1 READY IP="):
                break
            time.sleep(0.2)
        expected = f"ZXFUSION/1 READY IP={LEASE_IP} ".encode()
        if not response.startswith(expected):
            raise AssertionError(
                f"status endpoint returned {response!r}, expected prefix {expected!r}")

        deadline = time.time() + 20
        while not qmp_path.exists() and time.time() < deadline:
            time.sleep(0.1)
        sock, command = qmp_connect(qmp_path)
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

    print(json.dumps({"case": "net-dhcp", "lease": LEASE_IP,
                      "routing": "on-link/default"}), flush=True)
    print("Network DHCP VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
