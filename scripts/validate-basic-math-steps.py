#!/usr/bin/env python3
"""Validate host evaluator checkpoint traces.

This is deliberately a structural check.  It verifies that every ROM math
operation has explicit range-reduction and series checkpoints, and that every
checkpoint carries a canonical five-byte value.  A ROM trace is not silently
treated as equivalent: exact host<->ROM alignment is a separate input and is
only enabled when a labelled per-function ROM manifest is supplied.
"""
from __future__ import annotations

import collections
import pathlib
import re
import sys

RECORD = re.compile(
    r"^op=([0-9A-F]{2}) phase=(range-reduction|series|exponent-scaling|input) "
    r"step=([0-9]+) kind=([a-z-]+) value=([0-9A-F]{10})$"
)
OPS = {1: "SIN", 2: "COS", 3: "TAN", 4: "ATN", 5: "LN", 6: "EXP"}


def main(path: pathlib.Path, expected_name: str | None = None) -> int:
    rows = []
    for raw in path.read_text().splitlines():
        match = RECORD.fullmatch(raw)
        if not match:
            raise SystemExit(f"malformed host checkpoint: {raw!r}")
        rows.append((int(match.group(1), 16), match.group(2),
                     int(match.group(3)), match.group(4), match.group(5)))
    if not rows:
        raise SystemExit("host checkpoint trace is empty")
    by_operation = collections.defaultdict(set)
    for operation, phase, _step, _kind, _value in rows:
        if operation not in OPS:
            continue
        by_operation[operation].add(phase)
    missing = {OPS[operation]: {"range-reduction", "series"} - phases
               for operation, phases in by_operation.items()
               if {"range-reduction", "series"} - phases}
    expected_operations = set(OPS) if expected_name is None else {
        next(operation for operation, name in OPS.items() if name == expected_name)
    }
    if set(by_operation) != expected_operations:
        missing["operations"] = set(OPS) - set(by_operation)
    if missing:
        raise SystemExit(f"missing math checkpoints: {missing}")
    print({"records": len(rows), "operations": sorted(OPS.values()),
           "phases": sorted({row[1] for row in rows}),
           "kinds": sorted({row[3] for row in rows})})
    return 0


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        raise SystemExit("usage: validate-basic-math-steps.py TRACE [OPERATION]")
    raise SystemExit(main(pathlib.Path(sys.argv[1]),
                          sys.argv[2] if len(sys.argv) == 3 else None))
