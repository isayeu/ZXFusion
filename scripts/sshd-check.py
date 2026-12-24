#!/usr/bin/env python3
"""Check the legacy probe and an OpenSSH login/command over the QEMU port forward."""

import argparse
import os
import pathlib
import re
import select
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time


REQUESTS = b"HELP\nPING\nSTATUS\nECHO ZX Fusion\nQUIT\n"
EXPECTED = b"HELP PING STATUS ECHO QUIT\nPONG\nZXFUSION READY\nZX Fusion\nBYE\n"
def check_local_port_forward(host: str, port: int, timeout: float,
                             password: str) -> None:
    ssh = shutil.which("ssh")
    if not ssh:
        raise RuntimeError("OpenSSH client is required for the port-forward check")
    payload = b"ZX Fusion direct-tcpip round trip:" + bytes(range(256)) * 16
    response = b"host-echo:" + payload
    listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    listener.bind(("0.0.0.0", 0))
    listener.listen(1)
    listener.settimeout(timeout + 10)
    target_port = listener.getsockname()[1]
    server_errors: list[str] = []

    def serve_target() -> None:
        try:
            connection, _ = listener.accept()
            with connection:
                connection.settimeout(timeout + 10)
                data = bytearray()
                while len(data) < len(payload):
                    part = connection.recv(len(payload) - len(data))
                    if not part:
                        raise RuntimeError("forward target received early EOF")
                    data.extend(part)
                if bytes(data) != payload:
                    raise RuntimeError("forward target received corrupted client data")
                connection.sendall(response)
        except Exception as exc:
            server_errors.append(str(exc))

    server_thread = threading.Thread(target=serve_target, daemon=True)
    server_thread.start()
    local_probe = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    local_probe.bind(("127.0.0.1", 0))
    local_port = local_probe.getsockname()[1]
    local_probe.close()
    ssh_process: subprocess.Popen[str] | None = None
    try:
        with tempfile.TemporaryDirectory(prefix="zxfusion-forward-check-") as temporary:
            askpass = pathlib.Path(temporary) / "askpass"
            askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
            askpass.chmod(0o700)
            environment = os.environ.copy()
            environment.update({
                "DISPLAY": environment.get("DISPLAY", ":0"),
                "SSH_ASKPASS": str(askpass),
                "SSH_ASKPASS_REQUIRE": "force",
                "ZXFUSION_SSH_PASSWORD": password,
            })
            command = [
                ssh, "-N", "-T", "-F", "/dev/null", "-p", str(port),
                "-L", f"127.0.0.1:{local_port}:10.0.2.2:{target_port}",
                "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                "-o", "ExitOnForwardFailure=yes", "-o", "StrictHostKeyChecking=no",
                "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=DEBUG3",
                "-o", "PreferredAuthentications=password", "-o", "PubkeyAuthentication=no",
                f"zx@{host}",
            ]
            ssh_process = subprocess.Popen(
                command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                stderr=subprocess.PIPE, text=True, env=environment,
                start_new_session=True,
            )
            deadline = time.monotonic() + timeout + 12
            probe = None
            last_error: OSError | None = None
            while time.monotonic() < deadline:
                if ssh_process.poll() is not None:
                    error = ssh_process.stderr.read() if ssh_process.stderr else ""
                    raise RuntimeError(f"OpenSSH tunnel exited early: {error.strip()}")
                candidate = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                candidate.settimeout(timeout + 5)
                try:
                    candidate.connect(("127.0.0.1", local_port))
                    probe = candidate
                    break
                except OSError as exc:
                    last_error = exc
                    candidate.close()
                    time.sleep(0.1)
            if probe is None:
                raise RuntimeError(f"OpenSSH local forward did not listen: {last_error}")
            with probe:
                probe.sendall(payload)
                received = bytearray()
                while len(received) < len(response):
                    part = probe.recv(len(response) - len(received))
                    if not part:
                        server_thread.join(timeout + 10)
                        if server_errors:
                            target_result = server_errors[0]
                        elif server_thread.is_alive():
                            target_result = "target server is still waiting for client data"
                        else:
                            target_result = "target server completed without error"
                        if ssh_process.poll() is None:
                            os.killpg(ssh_process.pid, 15)
                            try:
                                ssh_process.wait(timeout=2)
                            except subprocess.TimeoutExpired:
                                os.killpg(ssh_process.pid, 9)
                                ssh_process.wait(timeout=2)
                        ssh_debug = ssh_process.stderr.read() if ssh_process.stderr else ""
                        ssh_tail = "\n".join(ssh_debug.splitlines()[-12:])
                        raise RuntimeError(
                            "SSH forwarded channel closed before target reply; "
                            f"received {len(received)}/{len(response)} bytes; "
                            f"host target: {target_result}; OpenSSH: {ssh_tail}"
                        )
                    received.extend(part)
                if bytes(received) != response:
                    raise RuntimeError("SSH forwarded channel returned corrupted data")
            server_thread.join(timeout + 12)
            if server_thread.is_alive():
                raise RuntimeError("host-side forward target did not finish")
            if server_errors:
                raise RuntimeError(f"host-side forward target failed: {server_errors[0]}")
    finally:
        listener.close()
        if ssh_process is not None and ssh_process.poll() is None:
            try:
                os.killpg(ssh_process.pid, 15)
            except ProcessLookupError:
                pass
            try:
                ssh_process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                os.killpg(ssh_process.pid, 9)
                ssh_process.wait(timeout=5)
        server_thread.join(1)


def check_dns_port_forward(host: str, port: int, target_host: str,
                           target_port: int, timeout: float,
                           password: str) -> None:
    """Verify SSH -L resolves its target hostname inside the guest."""
    ssh = shutil.which("ssh")
    if not ssh:
        raise RuntimeError("OpenSSH client is required for the DNS forward check")
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as reservation:
        reservation.bind(("127.0.0.1", 0))
        local_port = reservation.getsockname()[1]
    process: subprocess.Popen[str] | None = None
    with tempfile.TemporaryDirectory(prefix="zxfusion-dns-forward-") as temporary:
        askpass = pathlib.Path(temporary) / "askpass"
        askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
        askpass.chmod(0o700)
        environment = os.environ.copy()
        environment.update({
            "DISPLAY": environment.get("DISPLAY", ":0"),
            "SSH_ASKPASS": str(askpass),
            "SSH_ASKPASS_REQUIRE": "force",
            "ZXFUSION_SSH_PASSWORD": password,
        })
        command = [
            ssh, "-N", "-T", "-F", "/dev/null", "-p", str(port),
            "-L", f"127.0.0.1:{local_port}:{target_host}:{target_port}",
            "-o", f"ConnectTimeout={timeout}", "-o", "ExitOnForwardFailure=yes",
            "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
            "-o", "LogLevel=DEBUG1", "-o", "PreferredAuthentications=password",
            "-o", "PubkeyAuthentication=no", f"zx@{host}",
        ]
        process = subprocess.Popen(
            command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE, text=True, env=environment,
            start_new_session=True,
        )
        try:
            deadline = time.monotonic() + timeout + 12
            forwarded = None
            while time.monotonic() < deadline:
                if process.poll() is not None:
                    break
                candidate = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                candidate.settimeout(timeout + 5)
                try:
                    candidate.connect(("127.0.0.1", local_port))
                    forwarded = candidate
                    break
                except OSError:
                    candidate.close()
                    time.sleep(0.1)
            if forwarded is None:
                detail = process.stderr.read() if process.poll() is not None and process.stderr else ""
                raise RuntimeError(f"DNS -L local listener failed: {detail.strip()}")
            response = bytearray()
            with forwarded:
                forwarded.settimeout(timeout + 10)
                forwarded.sendall(
                    f"GET / HTTP/1.0\r\nHost: {target_host}\r\n\r\n".encode("ascii"))
                while len(response) < 2048:
                    chunk = forwarded.recv(2048 - len(response))
                    if not chunk:
                        break
                    response.extend(chunk)
            if not response.startswith(b"HTTP/1.") or b" 200 " not in response[:64]:
                detail = process.stderr.read() if process.poll() is not None and process.stderr else ""
                raise RuntimeError(
                    f"DNS -L target returned no HTTP 200 response: {bytes(response[:128])!r}; "
                    f"OpenSSH: {detail.strip()}")
        finally:
            if process.poll() is None:
                try:
                    os.killpg(process.pid, 15)
                except ProcessLookupError:
                    pass
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    os.killpg(process.pid, 9)
                    process.wait(timeout=5)


def check_remote_port_forward(host: str, port: int, remote_port: int,
                              timeout: float, password: str,
                              requested_port: int = 24443) -> None:
    """Verify OpenSSH -R over the forwarded guest listening port."""
    ssh = shutil.which("ssh")
    setsid = shutil.which("setsid")
    if not ssh or not setsid:
        raise RuntimeError("OpenSSH client and setsid are required for remote forwarding")
    payload = b"ZX Fusion forwarded-tcpip round trip:" + bytes(range(256)) * 8
    response = b"host-reply:" + payload
    listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    listener.bind(("0.0.0.0", 0))
    listener.listen(1)
    listener.settimeout(timeout + 10)
    target_port = listener.getsockname()[1]
    server_errors: list[str] = []

    def serve_target() -> None:
        try:
            connection, _ = listener.accept()
            with connection:
                connection.settimeout(timeout + 10)
                data = bytearray()
                while len(data) < len(payload):
                    part = connection.recv(len(payload) - len(data))
                    if not part:
                        raise RuntimeError("remote-forward target received early EOF")
                    data.extend(part)
                if bytes(data) != payload:
                    raise RuntimeError("remote-forward target received corrupted data")
                connection.sendall(response)
        except Exception as exc:
            server_errors.append(str(exc))

    server_thread = threading.Thread(target=serve_target, daemon=True)
    server_thread.start()
    process: subprocess.Popen[str] | None = None
    try:
        with tempfile.TemporaryDirectory(prefix="zxfusion-remote-forward-") as temporary:
            askpass = pathlib.Path(temporary) / "askpass"
            control = str(pathlib.Path(temporary) / "control")
            askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
            askpass.chmod(0o700)
            environment = os.environ.copy()
            environment.update({
                "DISPLAY": environment.get("DISPLAY", ":0"),
                "SSH_ASKPASS": str(askpass),
                "SSH_ASKPASS_REQUIRE": "force",
                "ZXFUSION_SSH_PASSWORD": password,
            })
            command = [
                ssh, "-N", "-T", "-F", "/dev/null", "-p", str(port),
                "-M", "-S", control,
                "-R", f"127.0.0.1:{requested_port}:127.0.0.1:{target_port}",
                "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                "-o", "ExitOnForwardFailure=yes", "-o", "StrictHostKeyChecking=no",
                "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=DEBUG3",
                "-o", "PreferredAuthentications=password", "-o", "PubkeyAuthentication=no",
                f"zx@{host}",
            ]
            process = subprocess.Popen(
                command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                stderr=subprocess.PIPE, text=True, env=environment,
                start_new_session=True,
            )
            deadline = time.monotonic() + timeout + 12
            probe = None
            last_error: OSError | None = None
            while time.monotonic() < deadline:
                if process.poll() is not None:
                    error = process.stderr.read() if process.stderr else ""
                    raise RuntimeError(f"OpenSSH remote tunnel exited early: {error.strip()}")
                candidate = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                candidate.settimeout(timeout + 5)
                try:
                    candidate.connect((host, remote_port))
                    probe = candidate
                    break
                except OSError as exc:
                    last_error = exc
                    candidate.close()
                    time.sleep(0.1)
            if probe is None:
                raise RuntimeError(f"remote forwarded port did not accept connections: {last_error}")
            with probe:
                probe.sendall(payload)
                received = bytearray()
                while len(received) < len(response):
                    try:
                        part = probe.recv(len(response) - len(received))
                    except TimeoutError as exc:
                        if process.poll() is None:
                            os.killpg(process.pid, 15)
                            process.wait(timeout=5)
                        detail = process.stderr.read() if process.stderr else ""
                        raise RuntimeError(
                            "timed out waiting for remote-forward reply; "
                            f"OpenSSH: {' | '.join(detail.splitlines()[-12:])}") from exc
                    if not part:
                        if process.poll() is None:
                            os.killpg(process.pid, 15)
                            process.wait(timeout=5)
                        detail = process.stderr.read() if process.stderr else ""
                        server_thread.join(1)
                        detail_lines = detail.splitlines()
                        relevant = [line for line in detail_lines if
                            "forward" in line.lower() or "connect" in line.lower() or
                            "channel 0" in line.lower() or "error" in line.lower() or
                            "type 94" in line.lower() or "window" in line.lower() or
                            "transferred:" in line.lower()]
                        raise RuntimeError(
                            f"remote forwarded channel closed after {len(received)} bytes; "
                            f"target={server_errors!r}; "
                            f"OpenSSH: {' | '.join(relevant[-24:])}")
                    received.extend(part)
                if bytes(received) != response:
                    raise RuntimeError("remote-forward channel returned corrupted data")
            server_thread.join(timeout + 12)
            if server_thread.is_alive():
                raise RuntimeError("remote-forward target did not finish")
            if server_errors:
                raise RuntimeError(f"remote-forward target failed: {server_errors[0]}")
            cancel = subprocess.run(
                [ssh, "-F", "/dev/null", "-p", str(port), "-S", control,
                 "-O", "cancel", "-R",
                 f"127.0.0.1:{requested_port}:127.0.0.1:{target_port}", f"zx@{host}"],
                capture_output=True, text=True, timeout=timeout + 5,
                env=environment, check=False,
            )
            if cancel.returncode != 0:
                raise RuntimeError(
                    f"OpenSSH could not cancel remote forward: {cancel.stderr.strip()}")
            if requested_port == 0 and process is not None:
                os.killpg(process.pid, 15)
                process.wait(timeout=5)
                detail = process.stderr.read() if process.stderr else ""
                if not re.search(r"Allocated port 30000 for remote forward", detail):
                    raise RuntimeError(
                        "OpenSSH did not report the dynamically allocated guest port; "
                        f"debug output: {' | '.join(detail.splitlines()[-12:])}")
    finally:
        listener.close()
        if process is not None and process.poll() is None:
            try:
                os.killpg(process.pid, 15)
            except ProcessLookupError:
                pass
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid, 9)
                process.wait(timeout=5)
        server_thread.join(1)


def check_openssh(host: str, port: int, timeout: float, password: str,
                  identity: str | None) -> None:
    ssh = shutil.which("ssh")
    setsid = shutil.which("setsid")
    if not ssh or not setsid:
        raise RuntimeError("OpenSSH client and setsid are required for the SSH check")
    with tempfile.TemporaryDirectory(prefix="zxfusion-sshd-check-") as temporary:
        askpass = pathlib.Path(temporary) / "askpass"
        askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
        askpass.chmod(0o700)
        environment = os.environ.copy()
        environment.update({
            "DISPLAY": environment.get("DISPLAY", ":0"),
            "SSH_ASKPASS": str(askpass),
            "SSH_ASKPASS_REQUIRE": "force",
            "ZXFUSION_SSH_PASSWORD": password,
        })
        command = [
            setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
            "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
            "-o", "Ciphers=aes128-ctr",
            "-o", "MACs=hmac-sha2-256",
            "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
            "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=password",
            "-o", "PubkeyAuthentication=no", f"zx@{host}", "help",
        ]
        unknown_argv = [*command[:-1], "zx-command-that-does-not-exist"]
        result = subprocess.run(command, capture_output=True, text=True,
                                timeout=timeout + 10, env=environment, check=False)
        unknown_command = subprocess.run(
            unknown_argv,
            capture_output=True, text=True, timeout=timeout + 10,
            env=environment, check=False,
        )
        aes192_command = [
            setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
            "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
            "-o", "Ciphers=aes192-ctr",
            "-o", "KexAlgorithms=curve25519-sha256@libssh.org",
            "-o", "MACs=hmac-sha2-512-etm@openssh.com",
            "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
            "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=password",
            "-o", "PubkeyAuthentication=no", f"zx@{host}", "help",
        ]
        aes192_result = subprocess.run(
            aes192_command, capture_output=True, text=True,
            timeout=timeout + 10, env=environment, check=False,
        )
        etm256_command = [
            setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
            "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
            "-o", "Ciphers=aes128-ctr",
            "-o", "MACs=hmac-sha2-256-etm@openssh.com",
            "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
            "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=password",
            "-o", "PubkeyAuthentication=no", f"zx@{host}", "help",
        ]
        etm256_result = subprocess.run(
            etm256_command, capture_output=True, text=True,
            timeout=timeout + 10, env=environment, check=False,
        )
    if result.returncode != 0:
        raise RuntimeError(f"OpenSSH command failed ({result.returncode}): {result.stderr.strip()}")
    if "ZX Fusion remote command" in result.stdout or \
       "ZX Fusion system shell (zx administrator)" not in result.stdout:
        raise RuntimeError(f"unexpected OpenSSH command output: {result.stdout!r}")
    print("SSHD OpenSSH AES-128-CTR session OK")
    with tempfile.TemporaryDirectory(prefix="zxfusion-sshd-system-access-") as temporary:
        askpass = pathlib.Path(temporary) / "askpass"
        askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
        askpass.chmod(0o700)
        guard_environment = environment.copy()
        guard_environment["SSH_ASKPASS"] = str(askpass)
        private_file_probe = subprocess.run(
            [
                setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
                "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=password",
                "-o", "PubkeyAuthentication=no", f"zx@{host}",
                "cat /ETC/SSH/PASSWORD",
            ],
            capture_output=True, text=True, timeout=timeout + 10,
            env=guard_environment, check=False,
        )
    if private_file_probe.returncode != 1 or \
       "cat: file missing, binary, or over 1400 bytes" not in private_file_probe.stdout or \
       "zx" in private_file_probe.stdout.lower():
        raise RuntimeError(
            "SSH shell exposed protected SSH credentials: "
            f"{private_file_probe.returncode}, {private_file_probe.stdout!r}, "
            f"{private_file_probe.stderr!r}"
        )
    print("SSHD system tree accessible; SSH credentials remain protected")
    if aes192_result.returncode != 0 or "ZX Fusion system shell (zx administrator)" not in aes192_result.stdout:
        raise RuntimeError(
            "OpenSSH AES-192-CTR/HMAC-SHA-512 session failed: "
            f"{aes192_result.returncode}, {aes192_result.stderr.strip()}"
        )
    print("SSHD OpenSSH AES-192-CTR/HMAC-SHA-512 session OK")
    if etm256_result.returncode != 0 or "ZX Fusion system shell (zx administrator)" not in etm256_result.stdout:
        raise RuntimeError(
            "OpenSSH AES-128-CTR/HMAC-SHA-256-ETM session failed: "
            f"{etm256_result.returncode}, {etm256_result.stderr.strip()}"
        )
    print("SSHD OpenSSH AES-128-CTR/HMAC-SHA-256-ETM session OK")
    if unknown_command.returncode != 127 or "command not found" not in unknown_command.stdout:
        raise RuntimeError(
            "OpenSSH exec did not preserve the remote command's failure status: "
            f"{unknown_command.returncode}, {unknown_command.stdout!r}, "
            f"{unknown_command.stderr!r}"
        )
    with tempfile.TemporaryDirectory(prefix="zxfusion-sshd-env-") as temporary:
        askpass = pathlib.Path(temporary) / "askpass"
        askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
        askpass.chmod(0o700)
        env_environment = environment.copy()
        env_environment.update({"SSH_ASKPASS": str(askpass), "LANG": "ZXFUSION_TEST"})
        env_result = subprocess.run(
            [
                setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
                "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=password",
                "-o", "PubkeyAuthentication=no", "-o", "SendEnv=LANG",
                f"zx@{host}", "env",
            ],
            capture_output=True, text=True, timeout=timeout + 10,
            env=env_environment, check=False,
        )
    if env_result.returncode != 0 or "LANG=ZXFUSION_TEST" not in env_result.stdout:
        raise RuntimeError(
            "OpenSSH LANG env request did not reach the isolated SSH session: "
            f"{env_result.returncode}, {env_result.stdout!r}, {env_result.stderr!r}"
        )
    print("SSHD OpenSSH SendEnv=LANG session request OK")
    check_multiplexed_channels(host, port, timeout, password, ssh, setsid)
    with tempfile.TemporaryDirectory(prefix="zxfusion-sshd-kbdint-") as temporary:
        askpass = pathlib.Path(temporary) / "askpass"
        askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
        askpass.chmod(0o700)
        keyboard_environment = environment.copy()
        keyboard_environment["SSH_ASKPASS"] = str(askpass)
        keyboard_result = subprocess.run(
            [
                setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
                "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=keyboard-interactive",
                "-o", "KbdInteractiveAuthentication=yes", "-o", "PasswordAuthentication=no",
                "-o", "PubkeyAuthentication=no", f"zx@{host}", "help",
            ],
            capture_output=True, text=True, timeout=timeout + 10,
            env=keyboard_environment, check=False,
        )
    if keyboard_result.returncode != 0 or "ZX Fusion system shell (zx administrator)" not in keyboard_result.stdout:
        raise RuntimeError(
            "OpenSSH keyboard-interactive authentication failed: "
            f"{keyboard_result.returncode}, {keyboard_result.stdout!r}, "
            f"{keyboard_result.stderr!r}"
        )
    wrong_keyboard_environment = keyboard_environment.copy()
    wrong_keyboard_environment["ZXFUSION_SSH_PASSWORD"] = password[:1]
    wrong_keyboard_result = subprocess.run(
        [
            setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
            "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
            "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
            "-o", "LogLevel=ERROR", "-o", "NumberOfPasswordPrompts=1",
            "-o", "PreferredAuthentications=keyboard-interactive",
            "-o", "KbdInteractiveAuthentication=yes", "-o", "PasswordAuthentication=no",
            "-o", "PubkeyAuthentication=no", f"zx@{host}", "help",
        ],
        capture_output=True, text=True, timeout=timeout + 10,
        env=wrong_keyboard_environment, check=False,
    )
    if wrong_keyboard_result.returncode == 0 or \
       "Permission denied" not in wrong_keyboard_result.stderr:
        raise RuntimeError(
            "keyboard-interactive accepted a short incorrect password or failed unexpectedly: "
            f"{wrong_keyboard_result.returncode}, {wrong_keyboard_result.stdout!r}, "
            f"{wrong_keyboard_result.stderr!r}"
        )
    print("SSHD OpenSSH keyboard-interactive password authentication OK")
    with tempfile.TemporaryDirectory(prefix="zxfusion-sshd-bad-auth-") as temporary:
        askpass = pathlib.Path(temporary) / "askpass"
        askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
        askpass.chmod(0o700)
        rejected_environment = environment.copy()
        rejected_environment["ZXFUSION_SSH_PASSWORD"] = password + "-wrong"
        rejected_environment["SSH_ASKPASS"] = str(askpass)
        rejected = subprocess.run(
            [
                setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
                "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                "-o", "LogLevel=ERROR", "-o", "NumberOfPasswordPrompts=1",
                "-o", "PreferredAuthentications=password", "-o", "PubkeyAuthentication=no",
                f"zx@{host}", "help",
            ],
            capture_output=True, text=True, timeout=timeout + 10,
            env=rejected_environment, check=False,
        )
    if rejected.returncode == 0 or "Permission denied" not in rejected.stderr:
        raise RuntimeError(
            f"OpenSSH accepted a wrong password or returned an unexpected error "
            f"({rejected.returncode}): {rejected.stdout!r} {rejected.stderr!r}"
        )
    short_password_environment = rejected_environment.copy()
    short_password_environment["ZXFUSION_SSH_PASSWORD"] = password[:1]
    short_password = subprocess.run(
        [
            setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
            "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
            "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
            "-o", "LogLevel=ERROR", "-o", "NumberOfPasswordPrompts=1",
            "-o", "PreferredAuthentications=password", "-o", "PubkeyAuthentication=no",
            f"zx@{host}", "help",
        ],
        capture_output=True, text=True, timeout=timeout + 10,
        env=short_password_environment, check=False,
    )
    if short_password.returncode == 0 or "Permission denied" not in short_password.stderr:
        raise RuntimeError(
            "OpenSSH password authentication accepted a truncated credential: "
            f"{short_password.returncode}, {short_password.stdout!r}, "
            f"{short_password.stderr!r}"
        )
    with tempfile.TemporaryDirectory(prefix="zxfusion-sshd-keepalive-") as temporary:
        askpass = pathlib.Path(temporary) / "askpass"
        askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
        askpass.chmod(0o700)
        keepalive_environment = environment.copy()
        keepalive_environment["SSH_ASKPASS"] = str(askpass)
        keepalive = subprocess.Popen(
            [
                setsid, "-w", ssh, "-tt", "-F", "/dev/null", "-p", str(port),
                "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                "-o", "LogLevel=ERROR", "-o", "ServerAliveInterval=1",
                "-o", "ServerAliveCountMax=2", "-o", "PreferredAuthentications=password",
                "-o", "PubkeyAuthentication=no", f"zx@{host}",
            ],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            text=True, env=keepalive_environment,
        )
        time.sleep(2.5)
        keepalive_stdout, keepalive_stderr = keepalive.communicate(
            input="pwd\nexit\n", timeout=timeout + 10,
        )
    if keepalive.returncode != 0 or "\n/HOME\n" not in keepalive_stdout:
        raise RuntimeError(
            f"OpenSSH global keepalive request disrupted the session "
            f"({keepalive.returncode}): {keepalive_stdout!r} {keepalive_stderr!r}"
        )
    # Keep sending useful shell input after OpenSSH crosses the forced rekey
    # threshold. Seeing a KEXINIT alone does not prove that the NEWKEYS switch
    # and subsequent encrypted packets work.
    rekey_input = "a" * 16000 + "\npwd\nexit\n"
    with tempfile.TemporaryDirectory(prefix="zxfusion-sshd-rekey-") as temporary:
        askpass = pathlib.Path(temporary) / "askpass"
        askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
        askpass.chmod(0o700)
        rekey_environment = environment.copy()
        rekey_environment["SSH_ASKPASS"] = str(askpass)
        for cipher_name, mac_name in (
            ("aes256-ctr", "hmac-sha2-512"),
            ("chacha20-poly1305@openssh.com", None),
        ):
            rekey_command = [
                setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
                "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                "-o", "LogLevel=DEBUG2", "-o", "RekeyLimit=16K",
                "-o", f"Ciphers={cipher_name}",
                "-o", "PreferredAuthentications=password", "-o", "PubkeyAuthentication=no",
            ]
            if mac_name:
                rekey_command.extend(["-o", f"MACs={mac_name}"])
            rekey_command.append(f"zx@{host}")
            rekey_result = subprocess.run(
                rekey_command, input=rekey_input, capture_output=True, text=True,
                timeout=max(timeout + 10, 30), env=rekey_environment, check=False,
            )
            rekey_count = rekey_result.stderr.count("SSH2_MSG_KEXINIT sent")
            if (rekey_result.returncode != 0 or "command not found" not in rekey_result.stdout or
                    "\n/HOME\n" not in rekey_result.stdout or rekey_count < 2 or
                    "kex-strict-c-v00@openssh.com" not in rekey_result.stderr or
                    "kex-strict-s-v00@openssh.com" not in rekey_result.stderr):
                raise RuntimeError(
                    f"OpenSSH {cipher_name} rekey session failed or lost shell output "
                    f"({rekey_result.returncode}, KEXINIT sent={rekey_count}): "
                    f"{rekey_result.stderr.strip()}"
                )
            print(f"SSHD OpenSSH {cipher_name} client-initiated rekey at 16 KiB OK")
    interactive = [
        setsid, "-w", ssh, "-tt", "-F", "/dev/null", "-p", str(port),
        "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
        "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
        "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=password",
        "-o", "PubkeyAuthentication=no", f"zx@{host}",
    ]
    with tempfile.TemporaryDirectory(prefix="zxfusion-sshd-pty-") as temporary:
        askpass = pathlib.Path(temporary) / "askpass"
        askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
        askpass.chmod(0o700)
        interactive_environment = environment.copy()
        interactive_environment["SSH_ASKPASS"] = str(askpass)
        interactive_result = subprocess.run(
            interactive, input="junk\x03pwdx\x7f\ncd /HOME\npwd\nls\ncat /ETC/HOSTNAME\nexit\n",
            capture_output=True, text=True, timeout=timeout + 10,
            env=interactive_environment, check=False,
        )
    if interactive_result.returncode != 0:
        raise RuntimeError(
            f"OpenSSH interactive shell failed ({interactive_result.returncode}): "
            f"{interactive_result.stderr.strip()}"
        )
    for expected in ("ZX Fusion remote shell", "\n/HOME\n", "/HOME", "PROGRAM.BAS",
                     "ZXFUSION" ):
        if expected not in interactive_result.stdout:
            raise RuntimeError(
                f"interactive shell output omitted {expected!r}: "
                f"{interactive_result.stdout!r}"
            )
    if "command not found" in interactive_result.stdout:
        raise RuntimeError(f"PTY Ctrl+C or erase handling left bad input: {interactive_result.stdout!r}")
    with tempfile.TemporaryDirectory(prefix="zxfusion-sshd-eof-") as temporary:
        askpass = pathlib.Path(temporary) / "askpass"
        askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
        askpass.chmod(0o700)
        eof_environment = environment.copy()
        eof_environment["SSH_ASKPASS"] = str(askpass)
        eof_result = subprocess.run(
            interactive, input="\x04", capture_output=True, text=True,
            timeout=timeout + 10, env=eof_environment, check=False,
        )
    if eof_result.returncode != 0:
        raise RuntimeError(
            f"OpenSSH PTY Ctrl+D close failed ({eof_result.returncode}): "
            f"{eof_result.stderr.strip()}"
        )


    sftp = shutil.which("sftp")
    if not sftp:
        raise RuntimeError("OpenSSH sftp client is required for the SFTP check")
    scp = shutil.which("scp")
    if not scp:
        raise RuntimeError("OpenSSH scp client is required for the file-copy check")
    with tempfile.TemporaryDirectory(prefix="zxfusion-sftp-check-") as temporary:
        askpass = pathlib.Path(temporary) / "askpass"
        downloaded = pathlib.Path(temporary) / "PROGRAM.BAS"
        askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
        askpass.chmod(0o700)
        sftp_environment = environment.copy()
        sftp_environment["SSH_ASKPASS"] = str(askpass)
        sftp_result = subprocess.run(
            [
                setsid, "-w", sftp, "-F", "/dev/null", "-P", str(port),
                "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                "-o", "BatchMode=no",
                "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=password",
                "-o", "PubkeyAuthentication=no", f"zx@{host}",
            ],
            input=f"pwd\nls /HOME\nget /HOME/PROGRAM.BAS {downloaded}\nquit\n",
            capture_output=True, text=True, timeout=timeout + 20,
            env=sftp_environment, check=False,
        )
        if sftp_result.returncode != 0 or not downloaded.is_file():
            raise RuntimeError(
                f"OpenSSH SFTP listing/download failed ({sftp_result.returncode}): "
                f"{sftp_result.stdout!r} {sftp_result.stderr!r}"
            )
        reference = pathlib.Path("build/PROGRAM.BAS")
        if reference.is_file() and downloaded.read_bytes() != reference.read_bytes():
            raise RuntimeError("OpenSSH SFTP download differs from /HOME/PROGRAM.BAS")
        private_dir_probe = subprocess.run(
            [
                setsid, "-w", sftp, "-F", "/dev/null", "-P", str(port),
                "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                "-o", "BatchMode=no", "-o", "StrictHostKeyChecking=no",
                "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR",
                "-o", "PreferredAuthentications=password", "-o", "PubkeyAuthentication=no",
                f"zx@{host}",
            ],
            input="ls /ETC/SSH\nquit\n", capture_output=True, text=True,
            timeout=timeout + 10, env=sftp_environment, check=False,
        )
        private_dir_output = private_dir_probe.stdout + private_dir_probe.stderr
        private_dir_error = private_dir_output.lower()
        if "hostkey" not in private_dir_error or "password" not in private_dir_error:
            raise RuntimeError(
                "OpenSSH SFTP could not list the system SSH configuration directory: "
                f"{private_dir_probe.stdout!r} {private_dir_probe.stderr!r}"
            )
        upload_source = pathlib.Path(temporary) / "upload.txt"
        upload_result = pathlib.Path(temporary) / "upload-result.txt"
        upload_source.write_bytes(b"ZX Fusion SFTP upload round trip\r\n" + bytes(range(256)) * 200)
        sftp_write = subprocess.run(
            [
                setsid, "-w", sftp, "-F", "/dev/null", "-P", str(port),
                "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                "-o", "BatchMode=no", "-o", "StrictHostKeyChecking=no",
                "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR",
                "-o", "PreferredAuthentications=password", "-o", "PubkeyAuthentication=no",
                f"zx@{host}",
            ],
            input=("rm /HOME/SFTPTEST.TXT\n"
                   "rm /HOME/SFTPTEST.DIR/SFTPTEST.TXT\n"
                   "rmdir /HOME/SFTPTEST.DIR\n"
                   f"put {upload_source} /HOME/SFTPTEST.TXT\n"
                   "ls -l /HOME/SFTPTEST.TXT\n"
                   "mkdir /HOME/SFTPTEST.DIR\n"
                   "rename /HOME/SFTPTEST.TXT /HOME/SFTPTEST.DIR/SFTPTEST.TXT\n"
                   f"get /HOME/SFTPTEST.DIR/SFTPTEST.TXT {upload_result}\n"
                   "rm /HOME/SFTPTEST.DIR/SFTPTEST.TXT\n"
                   "rmdir /HOME/SFTPTEST.DIR\nquit\n"),
            capture_output=True, text=True, timeout=timeout + 30,
            env=sftp_environment, check=False,
        )
        if (sftp_write.returncode != 0 or not upload_result.is_file() or
                upload_result.read_bytes() != upload_source.read_bytes()):
            raise RuntimeError(
                f"OpenSSH SFTP upload/readback/remove failed ({sftp_write.returncode}): "
                f"{sftp_write.stdout!r} {sftp_write.stderr!r}"
            )
        scp_source = pathlib.Path(temporary) / "scp-source.bin"
        scp_download = pathlib.Path(temporary) / "scp-download.bin"
        scp_source.write_bytes(b"ZX Fusion OpenSSH scp round trip\n" + bytes(range(256)) * 19)
        scp_options = [
            "-F", "/dev/null", "-P", str(port),
            "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
            "-o", "BatchMode=no", "-o", "StrictHostKeyChecking=no",
            "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR",
            "-o", "PreferredAuthentications=password", "-o", "PubkeyAuthentication=no",
        ]
        scp_upload = subprocess.run(
            [setsid, "-w", scp, "-p", *scp_options, str(scp_source),
             f"zx@{host}:/HOME/SCPTEST.BIN"],
            capture_output=True, text=True, timeout=timeout + 20,
            env=sftp_environment, check=False,
        )
        scp_download_result = subprocess.run(
            [setsid, "-w", scp, "-p", *scp_options,
             f"zx@{host}:/HOME/SCPTEST.BIN", str(scp_download)],
            capture_output=True, text=True, timeout=timeout + 20,
            env=sftp_environment, check=False,
        )
        cleanup = subprocess.run(
            [
                setsid, "-w", sftp, "-F", "/dev/null", "-P", str(port),
                "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                "-o", "BatchMode=no", "-o", "StrictHostKeyChecking=no",
                "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR",
                "-o", "PreferredAuthentications=password", "-o", "PubkeyAuthentication=no",
                f"zx@{host}",
            ], input="rm /HOME/SCPTEST.BIN\nquit\n", capture_output=True,
            text=True, timeout=timeout + 15, env=sftp_environment, check=False,
        )
        if (scp_upload.returncode != 0 or scp_download_result.returncode != 0 or
                cleanup.returncode != 0 or not scp_download.is_file() or
                scp_download.read_bytes() != scp_source.read_bytes()):
            raise RuntimeError(
                "OpenSSH scp upload/download failed: "
                f"put={scp_upload.returncode}:{scp_upload.stderr!r} "
                f"get={scp_download_result.returncode}:{scp_download_result.stderr!r} "
                f"cleanup={cleanup.returncode}:{cleanup.stderr!r}"
            )
    print("SSHD OpenSSH SFTP v3 directory listing/download OK")
    print("SSHD OpenSSH SFTP >32 KiB create/upload/readback/rename/remove/mkdir/rmdir OK")
    print("SSHD OpenSSH scp upload/download byte-for-byte round trip OK")
    if identity:
        key_command = [
            ssh, "-T", "-F", "/dev/null", "-p", str(port),
            "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
            "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
            "-o", "LogLevel=ERROR", "-o", "BatchMode=yes",
            "-o", "PreferredAuthentications=publickey", "-o", "PasswordAuthentication=no",
            "-o", "IdentitiesOnly=yes", "-i", identity, f"zx@{host}", "help",
        ]
        key_result = subprocess.run(key_command, capture_output=True, text=True,
                                    timeout=timeout + 10, check=False)
        if key_result.returncode != 0:
            raise RuntimeError(
                f"OpenSSH public-key command failed ({key_result.returncode}): "
                f"{key_result.stderr.strip()}"
            )
        if "ZX Fusion system shell (zx administrator)" not in key_result.stdout:
            raise RuntimeError(f"unexpected public-key command output: {key_result.stdout!r}")
        keygen = shutil.which("ssh-keygen")
        if not keygen:
            raise RuntimeError("OpenSSH ssh-keygen is required for the rejected-key check")
        with tempfile.TemporaryDirectory(prefix="zxfusion-sshd-unlisted-key-") as temporary:
            unlisted_identity = pathlib.Path(temporary) / "unlisted"
            generated = subprocess.run(
                [keygen, "-q", "-t", "ed25519", "-N", "", "-f",
                 str(unlisted_identity)], capture_output=True, text=True,
                timeout=timeout + 5, check=False,
            )
            if generated.returncode != 0:
                raise RuntimeError(f"ssh-keygen failed: {generated.stderr.strip()}")
            rejected = subprocess.run(
                [ssh, "-T", "-F", "/dev/null", "-p", str(port),
                 "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                 "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                 "-o", "LogLevel=ERROR", "-o", "BatchMode=yes",
                 "-o", "PreferredAuthentications=publickey",
                 "-o", "PasswordAuthentication=no", "-o", "IdentitiesOnly=yes",
                 "-i", str(unlisted_identity), f"zx@{host}", "help"],
                capture_output=True, text=True, timeout=timeout + 10, check=False,
            )
            if rejected.returncode == 0:
                raise RuntimeError("SSHD accepted an Ed25519 key outside AUTHKEYS")
def check_multiplexed_channels(host: str, port: int, timeout: float,
                               password: str, ssh: str, setsid: str) -> None:
    """Keep three PTY channels open while a fourth channel runs on one transport."""
    with tempfile.TemporaryDirectory(prefix="zxfusion-sshd-mux-") as temporary:
        control = str(pathlib.Path(temporary) / "control")
        askpass = pathlib.Path(temporary) / "askpass"
        askpass.write_text("#!/bin/sh\nprintf '%s\\n' \"$ZXFUSION_SSH_PASSWORD\"\n")
        askpass.chmod(0o700)
        environment = os.environ.copy()
        environment.update({
            "DISPLAY": environment.get("DISPLAY", ":0"),
            "SSH_ASKPASS": str(askpass),
            "SSH_ASKPASS_REQUIRE": "force",
            "ZXFUSION_SSH_PASSWORD": password,
        })
        base = [
            ssh, "-F", "/dev/null", "-p", str(port),
            "-o", f"ConnectTimeout={timeout}",
            "-o", "StrictHostKeyChecking=no",
            "-o", "UserKnownHostsFile=/dev/null",
            "-o", "LogLevel=ERROR",
            "-o", "PreferredAuthentications=password",
            "-o", "PubkeyAuthentication=no",
        ]
        master = subprocess.run(
            [setsid, "-w", *base, "-MNf", "-S", control,
             "-o", "ControlMaster=yes", "-o", "ControlPersist=60",
             f"zx@{host}"],
            capture_output=True, text=True, timeout=timeout + 10,
            env=environment, check=False,
        )
        if master.returncode != 0:
            raise RuntimeError(f"OpenSSH ControlMaster failed: {master.stderr.strip()}")

        shells: list[subprocess.Popen[bytes]] = []
        try:
            for channel_number in range(1, 4):
                shell = subprocess.Popen(
                    [*base, "-tt", "-S", control, f"zx@{host}"],
                    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                    env=environment,
                )
                shells.append(shell)
                transcript = bytearray()
                deadline = time.monotonic() + timeout + 5
                while b"zx> " not in transcript and time.monotonic() < deadline:
                    ready, _, _ = select.select([shell.stdout], [], [], 0.2)
                    if ready:
                        chunk = os.read(shell.stdout.fileno(), 4096)
                        if not chunk:
                            break
                        transcript.extend(chunk)
                if b"zx> " not in transcript:
                    raise RuntimeError(
                        f"multiplexed PTY channel {channel_number} did not reach the shell prompt: "
                        f"{bytes(transcript)!r}"
                    )

            command = subprocess.run(
                [*base, "-S", control, f"zx@{host}", "echo", "fourth-channel"],
                capture_output=True, text=True, timeout=timeout + 10,
                env=environment, check=False,
            )
            if command.returncode != 0 or "fourth-channel" not in command.stdout:
                raise RuntimeError(
                    "fourth SSH channel failed while three PTY channels remained open: "
                    f"{command.returncode}, {command.stdout!r}, {command.stderr!r}"
                )

            for shell in shells:
                assert shell.stdin is not None
                shell.stdin.write(b"exit\n")
                shell.stdin.flush()
            for shell in shells:
                shell.communicate(timeout=timeout + 10)
                if shell.returncode != 0:
                    raise RuntimeError(
                        f"multiplexed PTY channel failed to close cleanly ({shell.returncode})"
                    )
        finally:
            for shell in shells:
                if shell.poll() is None:
                    shell.kill()
                shell.wait(timeout=5)
            subprocess.run(
                [*base, "-S", control, "-O", "exit", f"zx@{host}"],
                capture_output=True, text=True, timeout=5,
                env=environment, check=False,
            )
    print("SSHD OpenSSH ControlMaster four simultaneous channels OK")

def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1", help="forwarded host address")
    parser.add_argument("--port", type=int, default=2322, help="forwarded TCP port")
    parser.add_argument("--remote-port", type=int, default=24443,
                        help="host-forwarded guest TCP port used by the -R check")
    parser.add_argument("--remote-dynamic-port", type=int, default=24444,
                        help="host-forwarded guest port 30000 used by the -R port-zero check")
    parser.add_argument("--dns-forward-host", default="",
                        help="optional DNS hostname to verify with SSH -L (needs guest network access)")
    parser.add_argument("--dns-forward-port", type=int, default=80,
                        help="TCP port on --dns-forward-host (default: 80)")
    parser.add_argument("--timeout", type=float, default=5.0, help="socket timeout in seconds")
    parser.add_argument("--password", default=os.environ.get("ZXFUSION_SSH_PASSWORD", "zx"),
                        help="password for the development SSH account (default: zx)")
    parser.add_argument("--identity", help="private Ed25519 key matching the configured public key")
    args = parser.parse_args()

    try:
        with socket.create_connection((args.host, args.port), timeout=args.timeout) as client:
            client.settimeout(args.timeout)
            client.sendall(REQUESTS)
            chunks = []
            while True:
                chunk = client.recv(256)
                if not chunk:
                    break
                chunks.append(chunk)
            response = b"".join(chunks)
    except (TimeoutError, ConnectionError, OSError) as exc:
        print(f"SSHD diagnostic probe failed: {exc}", file=sys.stderr)
        return 1

    print("Sent:")
    print(REQUESTS.decode("ascii"), end="")
    print("Received:")
    print(response.decode("ascii", errors="replace"), end="")
    if response != EXPECTED:
        print("SSHD diagnostic reply mismatch", file=sys.stderr)
        return 1
    print("SSHD legacy text diagnostic protocol OK")
    try:
        check_openssh(args.host, args.port, args.timeout, args.password, args.identity)
    except (TimeoutError, ConnectionError, OSError, RuntimeError) as exc:
        print(f"SSHD OpenSSH check failed: {exc}", file=sys.stderr)
        return 1
    print("SSHD OpenSSH password authentication and exec output/exit status OK")
    print("SSHD OpenSSH PTY shell with filesystem-backed pwd/cd/ls/cat OK")
    try:
        check_local_port_forward(args.host, args.port, args.timeout, args.password)
    except (TimeoutError, ConnectionError, OSError, RuntimeError) as exc:
        print(f"SSHD OpenSSH local port forward failed: {exc}", file=sys.stderr)
        return 1
    print("SSHD OpenSSH -L direct-tcpip bidirectional forwarding OK")
    if args.dns_forward_host:
        try:
            check_dns_port_forward(args.host, args.port, args.dns_forward_host,
                                   args.dns_forward_port, args.timeout,
                                   args.password)
        except (TimeoutError, ConnectionError, OSError, RuntimeError) as exc:
            print(f"SSHD OpenSSH -L DNS target failed: {exc}", file=sys.stderr)
            return 1
        print(f"SSHD OpenSSH -L DNS target {args.dns_forward_host} OK")
    try:
        check_remote_port_forward(args.host, args.port, args.remote_port,
                                  args.timeout, args.password)
    except (TimeoutError, ConnectionError, OSError, RuntimeError) as exc:
        print(f"SSHD OpenSSH remote port forward failed: {exc}", file=sys.stderr)
        return 1
    print("SSHD OpenSSH -R forwarded-tcpip bidirectional forwarding OK")
    try:
        check_remote_port_forward(args.host, args.port, args.remote_dynamic_port,
                                  args.timeout, args.password, requested_port=0)
    except (TimeoutError, ConnectionError, OSError, RuntimeError) as exc:
        print(f"SSHD OpenSSH dynamic -R port allocation failed: {exc}", file=sys.stderr)
        return 1
    print("SSHD OpenSSH -R port-zero allocation and bidirectional forwarding OK")
    if args.identity:
        print("SSHD OpenSSH Ed25519 public-key authentication and `help` command OK")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
