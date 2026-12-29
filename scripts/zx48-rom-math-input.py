#!/usr/bin/env python3
"""Inject the ROM math oracle through QMP (clipboard is not Spectrum input)."""
from __future__ import annotations

import json
import pathlib
import socket
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]
QMP = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build/qmp.sock"
LINES = [
    # ROM keyword mode: P=PRINT. Functions use CAPS SHIFT+SYMBOL SHIFT.
    # Do not spell keywords
    # out letter by letter or the ROM inserts a token followed by text.
    'p "S0=";@SIN@ 0', 'p "S1=";@SIN@ (@PI@/6)',
    'p "S2=";@SIN@ (@PI@/2)', 'p "C1=";@COS@ (@PI@/3)',
    'p "C2=";@COS@ @PI@', 'p "T1=";@TAN@ (@PI@/4)',
    'p "A1=";@ATN@ 1', 'p "A2=";@ATN@ .5',
    'p "L1=";@LN@ 2', 'p "L2=";@LN@ .5',
    'p "E1=";@EXP@ 1', 'p "E2=";@EXP@ (-1)',
]
QCODE = {" ": "spc", "\n": "ret", "/": "slash", ".": "dot", "-": "minus",
         ";": "semicolon", "=": "equal"}

def main() -> int:
    sock = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    sock.settimeout(10)
    sock.connect(str(QMP))
    stream = sock.makefile("rwb", buffering=0)
    def read():
        line = stream.readline()
        if not line:
            raise RuntimeError("QMP connection closed")
        return json.loads(line)
    read()
    def command(name, arguments=None):
        stream.write((json.dumps({"execute": name, "arguments": arguments or {}}) + "\n").encode())
        while True:
            obj = read()
            if "error" in obj:
                raise RuntimeError(obj)
            if "return" in obj:
                return obj["return"]
    command("qmp_capabilities")
    def key(qcode, hold=60):
        command("send-key", {"keys": [{"type": "qcode", "data": qcode}], "hold-time": hold})
        time.sleep(0.04)
    def key_event(qcode, down):
        command("input-send-event", {"events": [{"type": "key", "data": {
            "down": bool(down), "key": {"type": "qcode", "data": qcode}}}]})
    def chord(modifier, qcode, hold=60):
        key_event(modifier, True)
        key_event(qcode, True)
        time.sleep(hold / 1000)
        key_event(qcode, False)
        key_event(modifier, False)
        time.sleep(0.04)
    def rom_function(qcode, hold=100):
        # SIN/COS/TAN/ATN/LN/EXP/PI are extended-key tokens: CAPS SHIFT
        # and SYMBOL SHIFT are held together with the letter.
        command("send-key", {"keys": [{"type": "qcode", "data": "shift"},
                                        {"type": "qcode", "data": "ctrl_r"},
                                        {"type": "qcode", "data": qcode}],
                               "hold-time": hold})
        time.sleep(0.04)
    def text(value):
        # In ROM letter mode, functions are entered with CAPS SHIFT+SYMBOL SHIFT.
        # Markers keep this distinction explicit instead of spelling SIN/COS
        # as ordinary variables.
        functions = {"SIN": "s", "COS": "c", "TAN": "t",
                     "ATN": "a", "LN": "l", "EXP": "e",
                     "PI": "p"}
        i = 0
        while i < len(value):
            if value.startswith("@", i):
                end = value.find("@", i + 1)
                if end > i and value[i + 1:end] in functions:
                    rom_function(functions[value[i + 1:end]])
                    i = end + 1
                    continue
                raise ValueError(f"unknown ROM marker at {i}: {value!r}")
            ch = value[i]
            if ch == '"':
                # Spectrum: SYMBOL SHIFT+P
                chord("ctrl_r", "p")
            elif ch == '(':
                chord("ctrl_r", "9")
            elif ch == ')':
                chord("ctrl_r", "0")
            elif ch == ':':
                # Spectrum: SYMBOL SHIFT+Z
                chord("ctrl_r", "z")
            elif ch == ';':
                # Spectrum: SYMBOL SHIFT+O
                chord("ctrl_r", "o")
            elif ch == '=':
                # Spectrum: SYMBOL SHIFT+L
                chord("ctrl_r", "l")
            elif ch == '.':
                # Spectrum: SYMBOL SHIFT+M
                chord("ctrl_r", "m")
            elif ch == '-':
                # Spectrum: SYMBOL SHIFT+J
                chord("ctrl_r", "j")
            elif ch == '/':
                # Spectrum: SYMBOL SHIFT+V
                chord("ctrl_r", "v")
            else:
                key(QCODE.get(ch, ch.lower()))
            i += 1
    print("QMP connected; ensure ZX48 ROM is at READY> before continuing.")
    # Clear a partially typed ROM line (safe when the READY> line is empty).
    for _ in range(96):
        key("backspace", 20)
    for line in LINES:
        text(line)
        key("ret", 100)
        time.sleep(0.2)
    print("Oracle commands injected; capture the ROM screen now.")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
