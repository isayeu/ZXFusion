#!/usr/bin/env python3
"""Check the legacy probe and an OpenSSH login/command over the QEMU port forward."""

import argparse
import os
import pathlib
import re
import select
import shutil
import socket
import struct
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


def check_sftp_fsetstat_resize(ssh: str, setsid: str, host: str, port: int,
                               timeout: float, environment: dict[str, str],
                               path: str) -> None:
    """Drive raw SFTP packets to exercise FSETSTAT growth and truncation."""
    process = subprocess.Popen(
        [
            setsid, "-w", ssh, "-T", "-s", "-F", "/dev/null", "-p", str(port),
            "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
            "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
            "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=password",
            "-o", "PubkeyAuthentication=no", f"zx@{host}", "sftp",
        ],
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        env=environment, bufsize=0,
    )
    assert process.stdin is not None and process.stdout is not None
    input_fd = process.stdin.fileno()
    output_fd = process.stdout.fileno()

    def read_exact(count: int) -> bytes:
        data = b""
        while len(data) < count:
            ready, _, _ = select.select([output_fd], [], [], timeout + 5)
            if not ready:
                raise TimeoutError("SFTP resize response timed out")
            part = os.read(output_fd, count - len(data))
            if not part:
                raise EOFError("SFTP server closed the channel")
            data += part
        return data

    def receive() -> bytes:
        length = struct.unpack(">I", read_exact(4))[0]
        if length > 1 << 20:
            raise RuntimeError(f"oversized SFTP response: {length}")
        return read_exact(length)

    def send(payload: bytes) -> None:
        packet = struct.pack(">I", len(payload)) + payload
        while packet:
            written = os.write(input_fd, packet)
            if written <= 0:
                raise RuntimeError("SFTP request write failed")
            packet = packet[written:]

    def string(value: bytes) -> bytes:
        return struct.pack(">I", len(value)) + value

    def request(payload: bytes, identifier: int, expected_type: int) -> bytes:
        send(payload)
        response = receive()
        if (len(response) < 5 or response[0] != expected_type or
                struct.unpack(">I", response[1:5])[0] != identifier):
            raise RuntimeError(
                f"unexpected SFTP response type/id: "
                f"{response[:5]!r}, expected {expected_type}/{identifier}")
        return response

    try:
        send(b"\x01" + struct.pack(">I", 3))
        version = receive()
        if (len(version) < 5 or version[0] != 2 or
                struct.unpack(">I", version[1:5])[0] != 3):
            raise RuntimeError(f"unexpected SFTP version response: {version!r}")

        identifier = 1
        response = request(
            bytes([3]) + struct.pack(">I", identifier) + string(path.encode()) +
            struct.pack(">I", 3) + struct.pack(">I", 0),
            identifier, 102)
        handle_length = struct.unpack(">I", response[5:9])[0]
        if not 0 < handle_length <= 16:
            raise RuntimeError(f"invalid SFTP handle length: {handle_length}")
        handle = response[9:9 + handle_length]

        def status_request(payload: bytes, request_id: int, action: str) -> None:
            response = request(payload, request_id, 101)
            if len(response) < 9:
                raise RuntimeError(f"short SFTP status response for {action}")
            code = struct.unpack(">I", response[5:9])[0]
            if code != 0:
                raise RuntimeError(f"SFTP {action} failed with status {code}")

        identifier += 1
        status_request(
            bytes([10]) + struct.pack(">I", identifier) + string(handle) +
            struct.pack(">I", 1) + struct.pack(">Q", 50000),
            identifier, "FSETSTAT growth")

        identifier += 1
        response = request(
            bytes([8]) + struct.pack(">I", identifier) + string(handle),
            identifier, 105)
        if len(response) < 17 or not (struct.unpack(">I", response[5:9])[0] & 1):
            raise RuntimeError("SFTP FSTAT omitted the file size after growth")
        if struct.unpack(">Q", response[9:17])[0] != 50000:
            raise RuntimeError("SFTP FSETSTAT did not grow the file to 50000 bytes")

        identifier += 1
        status_request(
            bytes([10]) + struct.pack(">I", identifier) + string(handle) +
            struct.pack(">I", 1) + struct.pack(">Q", 20000),
            identifier, "FSETSTAT truncation")

        identifier += 1
        response = request(
            bytes([8]) + struct.pack(">I", identifier) + string(handle),
            identifier, 105)
        if len(response) < 17 or not (struct.unpack(">I", response[5:9])[0] & 1):
            raise RuntimeError("SFTP FSTAT omitted the file size after truncation")
        if struct.unpack(">Q", response[9:17])[0] != 20000:
            raise RuntimeError("SFTP FSETSTAT did not truncate the file to 20000 bytes")

        identifier += 1
        status_request(
            bytes([4]) + struct.pack(">I", identifier) + string(handle),
            identifier, "CLOSE")
    finally:
        try:
            process.stdin.close()
        except Exception:
            pass
        try:
            process.wait(timeout=timeout + 5)
        except subprocess.TimeoutExpired:
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=5)
        for stream in (process.stdout, process.stderr):
            try:
                stream.close()
            except Exception:
                pass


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
        gcm128_command = [
            setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
            "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
            "-o", "Ciphers=aes128-gcm@openssh.com",
            "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
            "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=password",
            "-o", "PubkeyAuthentication=no", f"zx@{host}", "help",
        ]
        gcm128_result = subprocess.run(
            gcm128_command, capture_output=True, text=True,
            timeout=timeout + 10, env=environment, check=False,
        )
        gcm256_command = [
            setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
            "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
            "-o", "Ciphers=aes256-gcm@openssh.com",
            "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
            "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=password",
            "-o", "PubkeyAuthentication=no", f"zx@{host}", "help",
        ]
        gcm256_result = subprocess.run(
            gcm256_command, capture_output=True, text=True,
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
       "cat: file missing or binary" not in private_file_probe.stdout or \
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
    if gcm128_result.returncode != 0 or "ZX Fusion system shell (zx administrator)" not in gcm128_result.stdout:
        raise RuntimeError(
            "OpenSSH AES-128-GCM session failed: "
            f"{gcm128_result.returncode}, {gcm128_result.stderr.strip()}"
        )
    print("SSHD OpenSSH AES-128-GCM session OK")
    if gcm256_result.returncode != 0 or "ZX Fusion system shell (zx administrator)" not in gcm256_result.stdout:
        raise RuntimeError(
            "OpenSSH AES-256-GCM session failed: "
            f"{gcm256_result.returncode}, {gcm256_result.stderr.strip()}"
        )
    print("SSHD OpenSSH AES-256-GCM session OK")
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
            ("aes256-gcm@openssh.com", None),
            ("aes128-gcm@openssh.com", None),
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
        cat_source = pathlib.Path(temporary) / "catbig.txt"
        cat_source.write_bytes(b"".join(
            f"ZX Fusion large cat line {line:04d}\n".encode("ascii")
            for line in range(1400)))
        cp_source = pathlib.Path(temporary) / "cp-source.txt"
        cp_target = pathlib.Path(temporary) / "cp-target.txt"
        mv_source = pathlib.Path(temporary) / "mv-source.txt"
        mv_target = pathlib.Path(temporary) / "mv-target.txt"
        cp_source.write_bytes(b"ZX Fusion cp overwrite source\n")
        cp_target.write_bytes(b"old cp target\n")
        mv_source.write_bytes(b"ZX Fusion mv overwrite source\n")
        mv_target.write_bytes(b"old mv target\n")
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
                   "rm /HOME/CATBIG.TXT\n"
                   "rm /HOME/CPOVER.SRC\n"
                   "rm /HOME/CPOVER.DST\n"
                   "rm /HOME/MVOVER.SRC\n"
                   "rm /HOME/MVOVER.DST\n"
                   "rm /HOME/SFTPTEST.DIR/SFTPTEST.TXT\n"
                   "rmdir /HOME/SFTPTEST.DIR\n"
                   f"put {upload_source} /HOME/SFTPTEST.TXT\n"
                   f"put {cat_source} /HOME/CATBIG.TXT\n"
                   f"put {cp_source} /HOME/CPOVER.SRC\n"
                   f"put {cp_target} /HOME/CPOVER.DST\n"
                   f"put {mv_source} /HOME/MVOVER.SRC\n"
                   f"put {mv_target} /HOME/MVOVER.DST\n"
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
        cat_ssh = subprocess.run(
            [
                setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
                "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=password",
                "-o", "PubkeyAuthentication=no", f"zx@{host}",
                "cat /HOME/CATBIG.TXT",
            ],
            capture_output=True, timeout=timeout + 30,
            env=sftp_environment, check=False,
        )
        expected_cat = cat_source.read_bytes().replace(b"\n", b"\r\n")
        if cat_ssh.returncode != 0 or cat_ssh.stdout != expected_cat:
            raise RuntimeError(
                "OpenSSH large cat stream failed: "
                f"status={cat_ssh.returncode}, bytes={len(cat_ssh.stdout)}/"
                f"{len(expected_cat)}, stderr={cat_ssh.stderr!r}"
            )
        check_sftp_fsetstat_resize(ssh, setsid, host, port, timeout,
                                   sftp_environment, "/HOME/CATBIG.TXT")
        def shell_exec(command):
            return subprocess.run(
                [
                    setsid, "-w", ssh, "-T", "-F", "/dev/null", "-p", str(port),
                    "-o", f"ConnectTimeout={timeout}", "-o", "ControlMaster=no",
                    "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                    "-o", "LogLevel=ERROR", "-o", "PreferredAuthentications=password",
                    "-o", "PubkeyAuthentication=no", f"zx@{host}", command,
                ],
                capture_output=True, timeout=timeout + 20,
                env=sftp_environment, check=False,
            )
        cp_result = shell_exec("cp /HOME/CPOVER.SRC /HOME/CPOVER.DST")
        if cp_result.returncode != 0 or b"done" not in cp_result.stdout:
            raise RuntimeError(
                "OpenSSH shell cp overwrite failed: "
                f"status={cp_result.returncode}, stdout={cp_result.stdout!r}, "
                f"stderr={cp_result.stderr!r}"
            )
        cp_cat = shell_exec("cat /HOME/CPOVER.DST")
        if cp_cat.returncode != 0 or cp_cat.stdout != cp_source.read_bytes().replace(
                b"\n", b"\r\n"):
            raise RuntimeError(
                "OpenSSH shell cp did not overwrite the destination: "
                f"status={cp_cat.returncode}, stdout={cp_cat.stdout!r}"
            )
        mv_result = shell_exec("mv /HOME/MVOVER.SRC /HOME/MVOVER.DST")
        if mv_result.returncode != 0 or b"done" not in mv_result.stdout:
            raise RuntimeError(
                "OpenSSH shell mv overwrite failed: "
                f"status={mv_result.returncode}, stdout={mv_result.stdout!r}, "
                f"stderr={mv_result.stderr!r}"
            )
        mv_cat = shell_exec("cat /HOME/MVOVER.DST")
        if mv_cat.returncode != 0 or mv_cat.stdout != mv_source.read_bytes().replace(
                b"\n", b"\r\n"):
            raise RuntimeError(
                "OpenSSH shell mv did not overwrite the destination: "
                f"status={mv_cat.returncode}, stdout={mv_cat.stdout!r}"
            )
        mv_source_gone = shell_exec("cat /HOME/MVOVER.SRC")
        if mv_source_gone.returncode == 0 or \
                b"cat: file missing or binary" not in mv_source_gone.stdout:
            raise RuntimeError(
                "OpenSSH shell mv left the source behind: "
                f"status={mv_source_gone.returncode}, stdout={mv_source_gone.stdout!r}"
            )
        ip_result = shell_exec("ip -c a")
        if (ip_result.returncode != 0 or b"eth0" not in ip_result.stdout or
                b"inet " not in ip_result.stdout):
            raise RuntimeError(
                "OpenSSH shell ip -c a failed: "
                f"status={ip_result.returncode}, stdout={ip_result.stdout!r}, "
                f"stderr={ip_result.stderr!r}"
            )
        ping_result = shell_exec("ping 10.0.2.2")
        if ping_result.returncode != 0 or b"PING " not in ping_result.stdout:
            raise RuntimeError(
                "OpenSSH shell ping failed: "
                f"status={ping_result.returncode}, stdout={ping_result.stdout!r}, "
                f"stderr={ping_result.stderr!r}"
            )
        hostname_ping = shell_exec("ping nonexistent.invalid")
        if (hostname_ping.returncode == 0 or
                b"usage:" in hostname_ping.stdout.lower()):
            raise RuntimeError(
                "OpenSSH shell hostname ping was not parsed as a hostname: "
                f"status={hostname_ping.returncode}, stdout={hostname_ping.stdout!r}"
            )
        shell_exec("rm /HOME/ARGS.TXT")
        args_run = shell_exec("run /USR/BIN/ARGS.ELF alpha beta")
        if args_run.returncode != 0:
            raise RuntimeError(
                "OpenSSH run with argv failed: "
                f"status={args_run.returncode}, stdout={args_run.stdout!r}, "
                f"stderr={args_run.stderr!r}"
            )
        args_cat = shell_exec("cat /HOME/ARGS.TXT")
        expected_args = (
            "ARGV:\r\n"
            "/USR/BIN/ARGS.ELF\r\n"
            "alpha\r\n"
            "beta\r\n"
            "ENV:\r\n"
            "HOME=/HOME\r\n"
            "PATH=/USR/BIN\r\n"
            "USER=zx\r\n"
        ).encode()
        if args_cat.returncode != 0 or args_cat.stdout != expected_args:
            raise RuntimeError(
                "OpenSSH run did not pass argc/argv to the child: "
                f"status={args_cat.returncode}, stdout={args_cat.stdout!r}"
            )
        print("SSHD OpenSSH run argv OK")
        scp_source = pathlib.Path(temporary) / "scp-source.bin"
        scp_download = pathlib.Path(temporary) / "scp-download.bin"
        scp_source.write_bytes(b"ZX Fusion OpenSSH scp round trip\n" + bytes(range(256)) * 19)
        scp_legacy_source = pathlib.Path(temporary) / "scp-legacy-source.bin"
        scp_legacy_download = pathlib.Path(temporary) / "scp-legacy-download.bin"
        scp_legacy_source.write_bytes(
            b"ZX Fusion OpenSSH scp -O round trip\n" + bytes(range(256)) * 160)
        scp_legacy_dir_source = pathlib.Path(temporary) / "SCPLEG2.BIN"
        scp_legacy_dir_download = pathlib.Path(temporary) / "scp-legacy-dir-download.bin"
        scp_legacy_dir_source.write_bytes(
            b"ZX Fusion OpenSSH scp -O directory target\n" + bytes(range(256)) * 33)
        scp_recursive_source = pathlib.Path(temporary) / "SCPREC"
        scp_recursive_source.mkdir()
        (scp_recursive_source / "FILE1.TXT").write_bytes(
            b"ZX Fusion recursive scp file one\n" + bytes(range(256)) * 9)
        (scp_recursive_source / "FILE2.BIN").write_bytes(
            b"ZX Fusion recursive scp file two\n" + bytes(range(256)) * 43)
        (scp_recursive_source / "SUBDIR").mkdir()
        (scp_recursive_source / "SUBDIR" / "DEEP.TXT").write_bytes(
            b"ZX Fusion recursive scp deep file\n" + bytes(range(256)) * 5)
        scp_recursive_download = pathlib.Path(temporary) / "scprec-download"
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
        scp_legacy_options = ["-O", *scp_options]
        scp_legacy_upload = subprocess.run(
            [setsid, "-w", scp, "-p", *scp_legacy_options,
             str(scp_legacy_source), f"zx@{host}:/HOME/SCPLEG.BIN"],
            capture_output=True, text=True, timeout=timeout + 20,
            env=sftp_environment, check=False,
        )
        scp_legacy_download_result = subprocess.run(
            [setsid, "-w", scp, "-p", *scp_legacy_options,
             f"zx@{host}:/HOME/SCPLEG.BIN", str(scp_legacy_download)],
            capture_output=True, text=True, timeout=timeout + 20,
            env=sftp_environment, check=False,
        )
        scp_legacy_dir_upload = subprocess.run(
            [setsid, "-w", scp, "-p", *scp_legacy_options,
             str(scp_legacy_dir_source), f"zx@{host}:/HOME"],
            capture_output=True, text=True, timeout=timeout + 20,
            env=sftp_environment, check=False,
        )
        scp_legacy_dir_download_result = subprocess.run(
            [setsid, "-w", scp, "-p", *scp_legacy_options,
             f"zx@{host}:/HOME/SCPLEG2.BIN", str(scp_legacy_dir_download)],
            capture_output=True, text=True, timeout=timeout + 20,
            env=sftp_environment, check=False,
        )
        scp_recursive_upload = subprocess.run(
            [setsid, "-w", scp, "-p", "-r", *scp_legacy_options,
             str(scp_recursive_source), f"zx@{host}:/HOME"],
            capture_output=True, text=True, timeout=timeout + 30,
            env=sftp_environment, check=False,
        )
        scp_recursive_download_result = subprocess.run(
            [setsid, "-w", scp, "-p", "-r", *scp_legacy_options,
             f"zx@{host}:/HOME/SCPREC", str(scp_recursive_download)],
            capture_output=True, text=True, timeout=timeout + 30,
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
            ], input=("rm /HOME/SCPTEST.BIN\n"
                      "rm /HOME/CATBIG.TXT\n"
                      "rm /HOME/CPOVER.SRC\n"
                      "rm /HOME/CPOVER.DST\n"
                      "rm /HOME/MVOVER.SRC\n"
                      "rm /HOME/MVOVER.DST\nquit\n"),
            capture_output=True,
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
        if (scp_legacy_upload.returncode != 0 or
                scp_legacy_download_result.returncode != 0 or
                not scp_legacy_download.is_file() or
                scp_legacy_download.read_bytes() != scp_legacy_source.read_bytes()):
            raise RuntimeError(
                "OpenSSH scp -O file upload/download failed: "
                f"put={scp_legacy_upload.returncode}:{scp_legacy_upload.stderr!r} "
                f"get={scp_legacy_download_result.returncode}:"
                f"{scp_legacy_download_result.stderr!r} "
                f"cleanup={cleanup.returncode}:{cleanup.stderr!r}"
            )
        if (scp_legacy_dir_upload.returncode != 0 or
                scp_legacy_dir_download_result.returncode != 0 or
                not scp_legacy_dir_download.is_file() or
                scp_legacy_dir_download.read_bytes() != scp_legacy_dir_source.read_bytes()):
            raise RuntimeError(
                "OpenSSH scp -O directory-target upload/download failed: "
                f"put={scp_legacy_dir_upload.returncode}:"
                f"{scp_legacy_dir_upload.stderr!r} "
                f"get={scp_legacy_dir_download_result.returncode}:"
                f"{scp_legacy_dir_download_result.stderr!r}"
            )
        def directory_files(root: pathlib.Path) -> dict[str, bytes]:
            return {
                str(path.relative_to(root)): path.read_bytes()
                for path in root.rglob("*") if path.is_file()
            }
        if (scp_recursive_upload.returncode != 0 or
                scp_recursive_download_result.returncode != 0 or
                not scp_recursive_download.is_dir() or
                directory_files(scp_recursive_download) !=
                directory_files(scp_recursive_source)):
            raise RuntimeError(
                "OpenSSH scp -O recursive upload/download failed: "
                f"put={scp_recursive_upload.returncode}:"
                f"{scp_recursive_upload.stderr!r} "
                f"get={scp_recursive_download_result.returncode}:"
                f"{scp_recursive_download_result.stderr!r}"
            )
    print("SSHD OpenSSH SFTP v3 directory listing/download OK")
    print("SSHD OpenSSH SFTP >32 KiB create/upload/readback/rename/remove/mkdir/rmdir OK")
    print("SSHD OpenSSH SFTP FSETSTAT >32 KiB resize OK")
    print("SSHD OpenSSH large cat stream OK")
    print("SSHD OpenSSH shell cp/mv overwrite OK")
    print("SSHD OpenSSH shell ip -c a and hostname ping OK")
    print("SSHD OpenSSH scp upload/download byte-for-byte round trip OK")
    print("SSHD OpenSSH scp -O file upload/download byte-for-byte round trip OK")
    print("SSHD OpenSSH scp -O directory-target upload/download OK")
    print("SSHD OpenSSH scp -O recursive upload/download OK")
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
