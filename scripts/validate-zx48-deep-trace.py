#!/usr/bin/env python3
"""Validate the labelled per-instruction ZX48 FP-CALC diagnostic trace."""
from __future__ import annotations
import pathlib, re, sys

HEADER = "ZX48 ROM calculator trace"
ROW = re.compile(
    r"^op=([0-9A-F]{2}) phase=([a-z-]+) eppc=([0-9A-F]{4}) "
    r"pc=([0-9A-F]{4}) npc=([0-9A-F]{4}) sp=([0-9A-F]{4}) "
    r"(?:hl=([0-9A-F]{4}) )?stkend=([0-9A-F]{4}) stack=([0-9A-F:]+)$")

def main(path: pathlib.Path) -> int:
    lines = path.read_text().splitlines()
    if len(lines) < 3 or lines[0] != HEADER or "phase" not in lines[1]:
        raise SystemExit("not a labelled ZX48 deep trace")
    rows = []
    for line in lines[2:]:
        match = ROW.fullmatch(line)
        if not match:
            raise SystemExit(f"malformed deep trace record: {line!r}")
        stack = bytes.fromhex(match[9].replace(":", ""))
        if len(stack) not in (64, 256):
            raise SystemExit("deep trace record must contain 64 or 256 stack bytes")
        rows.append(match)
    if not rows:
        raise SystemExit("deep trace contains no FP-CALC instructions")
    pcs = [int(row[4], 16) for row in rows]
    transitions = sum(a != b for a, b in zip(pcs, pcs[1:]))
    print({"records": len(rows), "first_pc": hex(pcs[0]),
           "last_pc": hex(pcs[-1]), "pc_transitions": transitions,
           "operation": int(rows[0][1], 16)})
    return 0

if __name__ == "__main__":
    raise SystemExit(main(pathlib.Path(sys.argv[1])))
