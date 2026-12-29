#!/usr/bin/env python3
"""Align host checkpoints against ROM traces using the ROM's actual input.

The ROM expression may round PI/n or another literal differently from the host
source expression. This helper extracts the five-byte input checkpoint from a
DEEP trace and passes it byte-for-byte to the host evaluator alongside its
Q16.16 side value. The current production path consumes raw bytes for
SIN/COS/TAN/ATN/LN/EXP consume the original five-byte ROM argument.
"""
from __future__ import annotations
import argparse, os, pathlib, re, subprocess
ROM = re.compile(r"^op=([0-9A-F]{2}) phase=\S+ .* pc=([0-9A-F]{4}) npc=([0-9A-F]{4}) .* stkend=([0-9A-F]{4}) stack=([0-9A-F:]+)$")
OPS={"SIN":1,"COS":2,"TAN":3,"ATN":4,"LN":5,"EXP":6}

def spectrum_q16(raw: bytes) -> int:
    if raw[0] == 0:
        # ROM short integer: exponent, sign marker, two's-complement value
        # (little-endian), trailing zero. The sign marker is not part of the
        # integer word.
        return int.from_bytes(raw[2:4], 'little', signed=True) * 65536
    mant = 0x80000000 | ((raw[1] & 0x7f)<<24) | (raw[2]<<16) | (raw[3]<<8) | raw[4]
    shift = raw[0] - 144
    value = mant << shift if shift >= 0 else mant >> -shift
    return -value if raw[1] & 0x80 else value

def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('rom',type=pathlib.Path); ap.add_argument('--operation',required=True,choices=OPS)
    ap.add_argument('--host',type=pathlib.Path,default=pathlib.Path('build/test-basic-numeric'))
    ap.add_argument('--output',type=pathlib.Path)
    a=ap.parse_args()
    wanted=f"{OPS[a.operation]:02X}"
    argument=None
    entry_pc={"SIN":"37B5","COS":"37AA","TAN":"37DA","ATN":"37E2","LN":"3713","EXP":"36C4"}[a.operation]
    for line in a.rom.read_text().splitlines():
        m=ROM.match(line)
        if m and m.group(1)==wanted and (m.group(2)==entry_pc or m.group(3)==entry_pc):
            stack=bytes.fromhex(m.group(5).replace(':',''))
            offset=int(m.group(4),16)-0x5C63
            if 5 <= offset <= len(stack):
                raw=stack[offset-5:offset]
                argument=spectrum_q16(raw); break
    if argument is None: raise SystemExit('ROM input checkpoint not found')
    trace=pathlib.Path('build/rom-math')/(a.operation.lower()+'-host-common.trace')
    env=os.environ.copy(); env.update(ZX_BASIC_MATH_ONLY=a.operation,ZX_BASIC_MATH_ARG=str(argument),ZX_BASIC_MATH_ARG_BYTES=raw.hex(),ZX_BASIC_MATH_TRACE=str(trace))
    subprocess.run([str(a.host)],env=env,check=True)
    cmd=['python3','scripts/align-zx48-math-phases.py',str(trace),str(a.rom),'--operation',a.operation]
    if a.output: cmd += ['--json',str(a.output)]
    subprocess.run(cmd,check=True)
    print(f'{a.operation}: ROM input={raw.hex()} Q16.16={argument}')
if __name__=='__main__': main()
