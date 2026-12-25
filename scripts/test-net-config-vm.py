#!/usr/bin/env python3
"""End-to-end VM checks for /ETC/NETWORK.CFG.

Runs two boots against a temporary copy of the system image:
1. mode=static with explicit address/netmask/gateway/dns; DHCP must not run.
2. mode=dhcp with a DNS override; the lease must still be acquired.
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
OUT = ROOT / "build" / "net-config-vm-test"
SYSTEM_IMAGE = ROOT / "build" / "ZXFusion.img"
PARTITION_OFFSET = 2048 * 512
NET_EXTRA = (
    ",net=192.168.80.0/24,dhcpstart=192.168.80.90,"
    "host=192.168.80.2,dns=192.168.80.3"
)
STATIC_CONFIG = (
    "mode=static\n"
    "address=192.168.80.90\n"
    "netmask=255.255.255.0\n"
    "gateway=192.168.80.2\n"
    "dns=192.168.80.3\n"
)
DHCP_DNS_CONFIG = "mode=dhcp\ndns=192.168.80.53\n"
RENEW_CONFIG = "mode=dhcp\nrenew_seconds=3\n"
EXPIRY_CONFIG = "mode=dhcp\nlease_seconds=8\nrenew_seconds=100\n"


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
    stream.readline()

    def command(name, arguments=None):
        stream.write((json.dumps({"execute": name,
                                  "arguments": arguments or {}}) + "\n").encode())
        while True:
            obj = json.loads(stream.readline())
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
    subprocess.run(["truncate", "-s", "64M", str(path)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(path)],
                   check=True, stdout=subprocess.DEVNULL)


def write_config(image: pathlib.Path, content: str, directory: pathlib.Path) -> None:
    config = directory / "NETWORK.CFG"
    config.write_text(content)
    subprocess.run([
        "mcopy", "-o", "-i", f"{image}@@{PARTITION_OFFSET}",
        str(config), "::/ETC/NETWORK.CFG",
    ], check=True)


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


def run_boot(system_image: pathlib.Path, home: pathlib.Path, case_dir: pathlib.Path,
             required: list[str], forbidden: list[str], expected_ip: str) -> bytes:
    case_dir.mkdir(parents=True, exist_ok=True)
    vdisk = case_dir / "vdisk"
    vdisk.mkdir()
    qmp_path = case_dir / "qmp.sock"
    debug_log = case_dir / "debug.log"
    serial_log = case_dir / "serial.log"
    qemu_log = case_dir / "qemu.log"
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
    vm = subprocess.Popen(["scripts/run-qemu.sh", str(system_image)],
                          cwd=ROOT, env=env, stdout=log_file, stderr=log_file)
    sock = None
    command = None
    try:
        deadline = time.time() + 90
        text = ""
        while time.time() < deadline:
            if vm.poll() is not None:
                raise RuntimeError(f"VM exited before boot; inspect {qemu_log}")
            if debug_log.exists():
                text = debug_log.read_text(errors="replace")
                if ("persistent HOME mounted as FAT16" in text and
                        all(marker in text for marker in required)):
                    break
            time.sleep(0.1)
        else:
            raise TimeoutError("timed out waiting for boot and network config")
        for marker in required:
            if marker not in text:
                raise AssertionError(f"required log line missing: {marker!r}")
        for marker in forbidden:
            if marker in text:
                raise AssertionError(f"unexpected log line present: {marker!r}")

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
        expected = f"ZXFUSION/1 READY IP={expected_ip} ".encode()
        if not response.startswith(expected):
            raise AssertionError(
                f"status endpoint returned {response!r}, expected prefix {expected!r}")

        deadline = time.time() + 20
        while not qmp_path.exists() and time.time() < deadline:
            time.sleep(0.1)
        sock, command = qmp_connect(qmp_path)
        return response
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


def main() -> int:
    if OUT.exists():
        safe_rmtree(OUT)
    OUT.mkdir(parents=True)
    system_image = OUT / "system.img"
    shutil.copyfile(SYSTEM_IMAGE, system_image)
    home = OUT / "home.img"
    make_home(home)

    write_config(system_image, STATIC_CONFIG, OUT)
    run_boot(
        system_image, home, OUT / "static",
        required=[
            "ZX Fusion: network config static ip=192.168.80.90 "
            "mask=255.255.255.0 gateway=192.168.80.2 dns=192.168.80.3",
        ],
        forbidden=["ZX Fusion: DHCP discover", "ZX Fusion: DHCP lease"],
        expected_ip="192.168.80.90",
    )

    write_config(system_image, DHCP_DNS_CONFIG, OUT)
    run_boot(
        system_image, home, OUT / "dhcp-dns",
        required=[
            "ZX Fusion: DHCP lease ip=192.168.80.90",
            "ZX Fusion: network config dhcp dns=192.168.80.53",
        ],
        forbidden=[],
        expected_ip="192.168.80.90",
    )

    write_config(system_image, RENEW_CONFIG, OUT)
    run_boot(
        system_image, home, OUT / "renew",
        required=[
            "ZX Fusion: DHCP lease ip=192.168.80.90",
            "ZX Fusion: DHCP renew request sent",
            "ZX Fusion: DHCP renew ACK",
        ],
        forbidden=[],
        expected_ip="192.168.80.90",
    )

    write_config(system_image, EXPIRY_CONFIG, OUT)
    run_boot(
        system_image, home, OUT / "expiry",
        required=[
            "ZX Fusion: DHCP lease expired",
            "ZX Fusion: DHCP lease reacquired",
        ],
        forbidden=[],
        expected_ip="192.168.80.90",
    )

    print(json.dumps({"case": "net-config", "static": "192.168.80.90",
                      "dhcp": "192.168.80.90",
                      "dns_override": "192.168.80.53",
                      "renew_seconds": 3, "lease_expiry": True}), flush=True)
    print("Network config VM: 4 cases passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
