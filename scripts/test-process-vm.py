#!/usr/bin/env python3
"""End-to-end VM regression for foreground process launch and SSHD overlap.

The local shell starts PROCS.ELF, which spawns HELLO.ELF and sleeps between
parent wakeups.  An OpenSSH command is started while that foreground process
is active.  The test then starts HELLO.ELF again, proving that the shell was
returned to after the first managed application exited.
"""

from __future__ import annotations

import json
import os
import pathlib
import shutil
import signal
import socket
import subprocess
import tempfile
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "process-vm-test"
LAUNCH_MARKER = "ZX Fusion: entering user application from shell"
EXIT_MARKER = "ZX Fusion: user application pages released"
FAULT_MARKER = "ZX Fusion: user fault recovered"
QCODES = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot"}


def free_port() -> int:
    with socket.socket() as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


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
            line = stream.readline()
            if not line:
                raise RuntimeError("QMP connection closed")
            obj = json.loads(line)
            if "error" in obj:
                raise RuntimeError(obj)
            if "return" in obj:
                return obj["return"]

    command("qmp_capabilities")
    return sock, command


def type_text(command, text: str) -> None:
    for char in text:
        command("send-key", {"keys": [{"type": "qcode",
                                         "data": QCODES.get(char, char.lower())}],
                              "hold-time": 60})
        time.sleep(0.18)


def wait_for(vm, log: pathlib.Path, predicate, timeout: float) -> None:
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if vm.poll() is not None:
            raise RuntimeError("VM exited before the expected process stage")
        if log.exists() and predicate(log.read_text(errors="replace")):
            return
        time.sleep(0.05)
    raise TimeoutError("timed out waiting for process debug-log state")


def run_case() -> dict:
    if OUT.exists():
        shutil.rmtree(OUT)
    OUT.mkdir(parents=True)
    vdisk = OUT / "vdisk"
    vdisk.mkdir()
    home = OUT / "home.img"
    subprocess.run(["truncate", "-s", "64M", str(home)], check=True)
    subprocess.run(["mkfs.fat", "-F", "16", "-n", "ZXHOME", str(home)],
                   check=True, stdout=subprocess.DEVNULL)
    qmp_path = OUT / "qmp.sock"
    debug_log = OUT / "debug.log"
    serial_log = OUT / "serial.log"
    qemu_log = OUT / "qemu.log"
    ssh_port = free_port()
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
        "ZXFUSION_SSH_HOST_PORT": str(ssh_port),
        "ZXFUSION_NET_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_HOST_PORT": str(free_port()),
        "ZXFUSION_SSH_REMOTE_DYNAMIC_HOST_PORT": str(free_port()),
    })
    log_file = open(qemu_log, "w")
    vm = subprocess.Popen(["scripts/run-qemu.sh", str(ROOT / "build" / "ZXFusion.img")],
                          cwd=ROOT, env=env, stdout=log_file, stderr=log_file,
                          start_new_session=True)
    sock = None
    command = None
    try:
        wait_for(vm, debug_log, lambda text:
                 "persistent HOME mounted as FAT16" in text and
                 "SSH ED25519 PUBLIC KEY AUTH ENABLED" in text, 90)
        deadline = time.monotonic() + 20
        while not qmp_path.exists() and time.monotonic() < deadline:
            time.sleep(0.1)
        sock, command = qmp_connect(qmp_path)
        baseline_launches = debug_log.read_text(errors="replace").count(LAUNCH_MARKER)
        baseline_exits = debug_log.read_text(errors="replace").count(EXIT_MARKER)
        type_text(command, "run /usr/bin/procs.elf\n")
        wait_for(vm, debug_log, lambda text:
                 text.count(LAUNCH_MARKER) >= baseline_launches + 1, 15)

        # Keep the SSH request in flight while PROCS.ELF is in its sleep loop.
        ssh_process = None
        ssh_result = None
        try:
            askpass = OUT / "askpass"
            askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
            askpass.chmod(0o700)
            ssh_process = subprocess.Popen(
                ["setsid", "-w", "ssh", "-T", "-F", "/dev/null", "-p", str(ssh_port),
                 "-o", "ConnectTimeout=5", "-o", "ControlMaster=no",
                 "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                 "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=password",
                 "-o", "PubkeyAuthentication=no", "zx@127.0.0.1", "help"],
                stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                text=True, env={**env, "DISPLAY": os.environ.get("DISPLAY", ":0"),
                              "SSH_ASKPASS": str(OUT / "askpass"),
                              "SSH_ASKPASS_REQUIRE": "force", "ZXFUSION_SSH_PASSWORD": "zx"},
                start_new_session=True)
            while ssh_process.poll() is None:
                text = debug_log.read_text(errors="replace")
                if text.count(EXIT_MARKER) > baseline_exits:
                    break
                time.sleep(0.05)
            stdout, stderr = ssh_process.communicate(timeout=10)
            ssh_result = (ssh_process.returncode, stdout, stderr)
        finally:
            if ssh_process is not None and ssh_process.poll() is None:
                ssh_process.kill()
                ssh_process.wait()
        if ssh_result is None or ssh_result[0] != 0:
            detail = "" if ssh_result is None else ssh_result[2]
            raise AssertionError(f"SSHD was unavailable during PROCS.ELF: {detail!r}")
        if "ZX Fusion system shell (zx administrator)" not in ssh_result[1]:
            raise AssertionError(f"unexpected SSH output: {ssh_result[1]!r}")
        wait_for(vm, debug_log, lambda text:
                 text.count(EXIT_MARKER) >= baseline_exits + 1, 20)
        log = debug_log.read_text(errors="replace")
        if FAULT_MARKER in log:
            raise AssertionError("PROCS.ELF faulted")

        # A second foreground launch proves the shell was restored after PROCS.
        launches = log.count(LAUNCH_MARKER)
        exits = log.count(EXIT_MARKER)
        type_text(command, "run /usr/bin/hello.elf\n")
        wait_for(vm, debug_log, lambda text:
                 text.count(LAUNCH_MARKER) >= launches + 1 and
                 text.count(EXIT_MARKER) >= exits + 1, 15)
        log = debug_log.read_text(errors="replace")
        if FAULT_MARKER in log or log.count(LAUNCH_MARKER) < launches + 1:
            raise AssertionError("HELLO.ELF did not run after shell recovery")
        return {"case": "processes", "procs_spawned_child": True,
                "sshd_during_foreground": True, "shell_recovered": True}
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
                try:
                    os.killpg(vm.pid, signal.SIGTERM)
                    vm.wait(timeout=5)
                except Exception:
                    try:
                        os.killpg(vm.pid, signal.SIGKILL)
                    except ProcessLookupError:
                        pass
            log_file.close()


def main() -> int:
    print(json.dumps(run_case()), flush=True)
    print("Process lifecycle VM: 1 case passed", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
