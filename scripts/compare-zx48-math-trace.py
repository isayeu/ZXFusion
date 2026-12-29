#!/usr/bin/env python3
"""Validate and summarize a ZX48.MATH calculator-stack trace.

The trace is produced only by a ROMMATH.TAP session.  It intentionally keeps
the raw 5-byte cells instead of interpreting them in the guest, so a later
oracle file can compare the actual ROM stack bytes at every FP-CALC entry.
"""
from __future__ import annotations

import argparse
import json
import pathlib
import re
import sys

HEADER = "ZX48 ROM calculator trace"
RECORD = re.compile(
    r"^(?:op=([0-9A-Fa-f]{2}) )?(?:eppc=([0-9A-Fa-f]{4}) )?"
    r"pc=([0-9A-Fa-f]{4}) sp=([0-9A-Fa-f]{4}) "
    r"(?:hl=([0-9A-Fa-f]{4}) )?stkend=([0-9A-Fa-f]{4}) "
    r"stack=([0-9A-Fa-f:]+)$"
)


def read_trace(path: pathlib.Path):
    lines = path.read_text(errors="replace").splitlines()
    if not lines or lines[0] != HEADER:
        raise SystemExit("not a ZX48.MATH trace")
    records = []
    for line in lines[2:]:
        match = RECORD.fullmatch(line)
        if not match:
            raise SystemExit(f"malformed trace record: {line!r}")
        cells = match.group(7).split(":")
        if len(cells) != 64 or any(len(cell) != 2 for cell in cells):
            raise SystemExit("trace record does not contain 64 bytes")
        op = None if match.group(1) is None else int(match.group(1), 16)
        line = None if match.group(2) is None else int(match.group(2), 16)
        hl = None if match.group(5) is None else int(match.group(5), 16)
        records.append((op, line, int(match.group(3), 16), int(match.group(4), 16),
                        hl, int(match.group(6), 16), bytes.fromhex("".join(cells))))
    if not records:
        raise SystemExit("trace contains no FP-CALC entries")
    return records


def main() -> int:
    parser = argparse.ArgumentParser(
        description="validate and compare ZX48 calculator stack traces")
    parser.add_argument("trace", type=pathlib.Path)
    parser.add_argument("oracle", type=pathlib.Path, nargs="?",
                        help="reference trace; compare every byte when supplied")
    parser.add_argument("--write-oracle", type=pathlib.Path, metavar="PATH",
                        help="copy a validated trace as a reference fixture")
    parser.add_argument("--operation", choices=("aggregate", "SIN", "COS",
                        "TAN", "ATN", "LN", "EXP"),
                        help="require a per-function trace marker")
    args = parser.parse_args()
    records = read_trace(args.trace)
    if args.write_oracle:
        args.write_oracle.write_text(args.trace.read_text())
    marked = [record[0] for record in records if record[0] is not None]
    if marked and any(marker > 0x0b for marker in marked):
        raise SystemExit("unknown ROMMATH operation marker")
    if args.operation and args.operation != "aggregate":
        expected_op = {"SIN": 1, "COS": 2, "TAN": 3, "ATN": 4,
                       "LN": 5, "EXP": 6}[args.operation]
        if any(record[0] != expected_op for record in records):
            raise SystemExit(json.dumps({"error": "operation-marker",
                                         "operation": args.operation,
                                         "expected": expected_op}))
    summary = {"records": len(records), "first_pc": hex(records[0][2]),
               "first_stkend": hex(records[0][5]),
               "last_stkend": hex(records[-1][5])}
    if args.oracle:
        expected = read_trace(args.oracle)
        if len(records) != len(expected):
            raise SystemExit(json.dumps({"error": "record-count",
                                         "actual": len(records),
                                         "expected": len(expected)}))
        for index, (actual, want) in enumerate(zip(records, expected)):
            if actual != want:
                fields = ("op", "eppc", "pc", "sp", "hl", "stkend", "stack")
                for field, got, ref in zip(fields, actual, want):
                    if got != ref:
                        detail = {"error": "record-mismatch", "record": index,
                                  "field": field}
                        if field == "stack":
                            detail["offsets"] = [i for i, (a, b) in
                                                 enumerate(zip(got, ref)) if a != b]
                            detail["actual"] = got.hex()
                            detail["expected"] = ref.hex()
                        else:
                            detail["actual"] = hex(got)
                            detail["expected"] = hex(ref)
                        raise SystemExit(json.dumps(detail))
        summary["oracle"] = "match"
    print(summary)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
