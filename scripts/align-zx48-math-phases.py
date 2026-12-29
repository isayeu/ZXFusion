#!/usr/bin/env python3
"""Align host math checkpoints with labelled ZX48 FP-CALC snapshots.

Matches require a verbatim five-byte accumulator in a monotonic ROM snapshot.
When a DEEP trace carries semantic ROM phase labels, candidates are restricted
to the corresponding phase; legacy ``phase=fp-calc`` fixtures remain usable as
a conservative fallback.  This is diagnostic output, never an oracle pass.
"""
from __future__ import annotations

import argparse
import json
import pathlib
import re

HOST = re.compile(
    r"^op=([0-9A-F]{2}) phase=([a-z-]+) step=([0-9]+) "
    r"kind=([a-z-]+) value=([0-9A-F]{10})$")
ROM = re.compile(
    r"^op=([0-9A-F]{2}) phase=([^ ]+) eppc=([0-9A-F]{4}) "
    r"pc=([0-9A-F]{4}) npc=([0-9A-F]{4}) sp=([0-9A-F]{4}) "
    r"(?:hl=([0-9A-F]{4}) )?stkend=([0-9A-F]{4}) stack=([0-9A-F:]+)$"
)
NAMES = {1: "SIN", 2: "COS", 3: "TAN", 4: "ATN", 5: "LN", 6: "EXP"}
ROM_OPERATOR = {
    # L300F is the calculator's SUBTRACT entry. L303E is part of the
    # addition implementation and is not the dispatch target for literal +03.
    "sub": 0x300F, "mul": 0x30CA, "div": 0x31AF, "add": 0x3014,
    "int": 0x36AF, "abs": 0x346A, "neg": 0x346E,
    "restack": 0x3297,
}
# These host states mirror direct ROM register/stack transformations rather
# than calculator dispatches. Keep the exception tied to the exact source
# operation and PC so a repeated value at an unrelated stack boundary cannot
# satisfy it. LN's first state is X' after ``LD (HL),$80`` at L3720.
DIRECT_STATE_PC = {
    (5, "range-reduction", 4): 0x3720,
}


def rom_phase(snapshot):
    """Derive a phase for legacy deep traces written as fp-calc."""
    pc = snapshot["pc"]
    # A value encountered while parsing BASIC source is not an FP-CALC
    # checkpoint for the target function. Keep the calculator implementation
    # and public math routines, but reject earlier parser/number-conversion PCs.
    if not (0x2F00 <= pc <= 0x3832):
        return "non-math"
    if 0x3449 <= pc <= 0x3469 or 0x34E9 <= pc <= 0x34F8:
        return "series"
    if 0x36C4 <= pc <= 0x36EF or 0x3713 <= pc <= 0x3782 \
            or 0x37B5 <= pc <= 0x37D9 or 0x37E2 <= pc <= 0x3832:
        return "range-reduction"
    if 0x36F0 <= pc <= 0x3712:
        return "exponent-scaling"
    return snapshot["phase"]


def host_rows(path: pathlib.Path):
    rows = []
    for line in path.read_text().splitlines():
        m = HOST.fullmatch(line)
        if not m:
            raise SystemExit(f"malformed host checkpoint: {line!r}")
        rows.append((int(m[1], 16), m[2], int(m[3]), m[4],
                     bytes.fromhex(m[5])))
    return rows


def rom_rows(path: pathlib.Path):
    rows = []
    for line in path.read_text().splitlines()[2:]:
        m = ROM.fullmatch(line)
        if not m:
            raise SystemExit(f"malformed ROM trace: {line!r}")
        cells = bytes.fromhex(m[9].replace(":", ""))
        if len(cells) < 5:
            raise SystemExit("ROM snapshot is too short")
        rows.append({
            "op": int(m[1], 16), "phase": m[2], "eppc": int(m[3], 16),
            "pc": int(m[4], 16), "npc": int(m[5], 16),
            "sp": int(m[6], 16), "hl": int(m[7], 16) if m[7] else None,
            "stkend": int(m[8], 16),
            "stack": cells,
            # Function traces are anchored at STKBOT by zx48_log.c. The
            # current 256-byte deep record retains the same anchor; arithmetic
            # traces include an explicit ``base`` field and are not used here.
            "base": int(re.search(r"(?:^| )base=([0-9A-F]{4})(?: |$)", line)[1], 16)
                    if re.search(r"(?:^| )base=([0-9A-F]{4})(?: |$)", line)
                    else 0x5C63,
        })
    pending_operator = None
    for row in rows:
        if row["pc"] == 0x33A1:
            pending_operator = row["npc"]
        elif row["pc"] == 0x0028 and row["npc"] in ROM_OPERATOR.values():
            # FP-CALC literal streams execute from the RST $28 interpreter;
            # these dispatches do not pass through the BASIC CALCULATE entry
            # at L33A1 and used to lose their arithmetic operator identity.
            pending_operator = row["npc"]
        elif row["pc"] in ROM_OPERATOR.values():
            # Keep the outer dispatch target across nested helpers. For
            # example MUL enters at 30CA, then calls RE-STACK at 3297 before
            # returning to 3365; overwriting 30CA with 3297 mislabeled the
            # multiplication result as a stack-promotion result. Direct
            # function DEFB streams have no pending L33A1 target, so their
            # first recognized operator entry still becomes the label.
            if pending_operator is None:
                pending_operator = row["pc"]
        elif row["pc"] == 0x3365:
            row["operator"] = pending_operator
            pending_operator = None
        else:
            row["operator"] = None
    return rows


def is_calculator_result_boundary(snapshots, index):
    """Accept only the re-entry boundary after an FP-CALC operation.

    STK-DATA also returns to RE_ENTRY, but that snapshot is an operand push,
    not the result of a host arithmetic checkpoint. Its final instruction is
    ``33C5 -> 3365``; exclude it so equal constants cannot masquerade as an
    operation result (for example EXP(1)'s 1/LN(2) operand matching MUL's
    output by coincidence).
    """
    snapshot = snapshots[index]
    if snapshot["pc"] != 0x3365 or index == 0:
        return False
    previous = snapshots[index - 1]
    return not (previous["pc"] == 0x33C5 and previous["npc"] == 0x3365)


def align(host, rom):
    result = {}
    for op, name in NAMES.items():
        # A zero accumulator is a valid result (especially during SIN/COS
        # range reduction). The explicit marker kind, not its zero payload,
        # distinguishes phase events from numeric checkpoints.
        wanted = [row for row in host if row[0] == op and row[3] != "marker"]
        snapshots = [row for row in rom if row["op"] == op]
        phase_snapshot_counts = {}
        for snap in snapshots:
            phase = rom_phase(snap)
            phase_snapshot_counts[phase] = phase_snapshot_counts.get(phase, 0) + 1
        candidate_indices = []
        for _op, phase, step, kind, value in wanted:
            expected_operator = ROM_OPERATOR.get(kind)
            direct_pc = DIRECT_STATE_PC.get((_op, phase, step)) \
                if kind == "state" else None
            candidates = set()
            for ri, snap in enumerate(snapshots):
                snapshot_phase = rom_phase(snap)
                if snapshot_phase != "fp-calc" and phase in {
                    "series", "range-reduction", "exponent-scaling"
                } and snapshot_phase != phase:
                    continue
                # Host arithmetic checkpoints are emitted after an operation.
                # Match them at the ROM calculator's RE_ENTRY boundary, not
                # while the next literal is merely being pushed. A small,
                # explicit direct-state map handles ROM instructions such as
                # LN's exponent normalization at L3720.
                if direct_pc is not None:
                    if snap["pc"] != direct_pc:
                        continue
                elif phase != "input" and not is_calculator_result_boundary(snapshots, ri):
                    continue
                if (expected_operator is not None and
                        snap.get("operator") != expected_operator):
                    continue
                # The five bytes at STKEND-5 are the current calculator
                # accumulator. Searching the whole RAM window admits stale
                # operands and even BASIC source bytes as false matches.
                offset = snap["stkend"] - snap["base"] - 5
                if (0 <= offset <= len(snap["stack"]) - 5 and
                        snap["stack"][offset:offset + 5] == value):
                    candidates.add(ri)
            candidate_indices.append(candidates)

        # A greedy first-fit can consume a late, ambiguous "state" match and
        # move past dozens of exact series operations. Solve the ordered
        # one-to-one alignment globally so ambiguous checkpoints are skipped
        # when that yields a longer, still-monotonic sequence.
        host_count = len(wanted)
        rom_count = len(snapshots)
        dp = [[0] * (rom_count + 1) for _ in range(host_count + 1)]
        for hi in range(host_count - 1, -1, -1):
            row = dp[hi]
            below = dp[hi + 1]
            candidates = candidate_indices[hi]
            for ri in range(rom_count - 1, -1, -1):
                matched = below[ri + 1] + 1 if ri in candidates else 0
                row[ri] = max(matched, below[ri], row[ri + 1])

        matches = []
        hi = ri = 0
        while hi < host_count and ri < rom_count:
            if (ri in candidate_indices[hi] and
                    dp[hi][ri] == dp[hi + 1][ri + 1] + 1):
                _op, phase, step, kind, value = wanted[hi]
                snap = snapshots[ri]
                offset = snap["stkend"] - snap["base"] - 5
                matches.append((hi, ri, offset, phase, step, kind,
                                value.hex(), snap))
                hi += 1
                ri += 1
            elif dp[hi][ri + 1] >= dp[hi + 1][ri]:
                ri += 1
            else:
                hi += 1
        result[name] = {
            "alignment_method": "maximum ordered one-to-one matching",
            "host_checkpoints": len(wanted),
            "host_operator_checkpoints": sum(row[3] in ROM_OPERATOR for row in wanted),
            "operator_checked_matches": sum(match[5] in ROM_OPERATOR
                                             for match in matches),
            "rom_snapshots": len(snapshots),
            "rom_phase_snapshot_counts": phase_snapshot_counts,
            "exact_monotonic_matches": len(matches),
            "match_ratio": (len(matches) / len(wanted)) if wanted else 1.0,
            "matches": [
                {"host_index": a, "rom_index": b, "stack_offset": c,
                 "phase": d, "step": e, "kind": f,
                 "value": g, "rom_phase": rom_phase(h),
                 "rom_eppc": f"{h['eppc']:04X}",
                 "rom_pc": f"{h['pc']:04X}", "rom_npc": f"{h['npc']:04X}",
                 "rom_operator": (f"{h['operator']:04X}"
                                  if h.get("operator") is not None else None),
                 "rom_sp": f"{h['sp']:04X}",
                 "rom_stkend": f"{h['stkend']:04X}"}
                for a, b, c, d, e, f, g, h in matches
            ],
            "phase_pc_map": phase_pc_map(matches),
            "status": "exact" if len(matches) == len(wanted) else "partial",
        }
    return result


def phase_pc_map(matches):
    """Summarize concrete ROM addresses reached by matched host phases."""
    grouped = {}
    for _hi, _ri, _off, phase, _step, _kind, _value, snap in matches:
        bucket = grouped.setdefault(phase, {})
        key = f"{snap['pc']:04X}/{snap['npc']:04X}"
        bucket[key] = bucket.get(key, 0) + 1
    return {
        phase: [{"pc": key.split("/")[0], "npc": key.split("/")[1],
                 "matches": count}
                for key, count in sorted(values.items())]
        for phase, values in sorted(grouped.items())
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("host", type=pathlib.Path)
    parser.add_argument("rom", type=pathlib.Path)
    parser.add_argument("--operation", choices=tuple(NAMES.values()), required=True)
    parser.add_argument("--json", type=pathlib.Path)
    args = parser.parse_args()
    selected = next(op for op, name in NAMES.items() if name == args.operation)
    report = {args.operation: align(
        [row for row in host_rows(args.host) if row[0] == selected],
        [row for row in rom_rows(args.rom) if row["op"] == selected],
    )[args.operation]}
    if args.json:
        args.json.write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps({name: {k: value for k, value in data.items()
                            if k != "matches"}
                     for name, data in report.items()}, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
