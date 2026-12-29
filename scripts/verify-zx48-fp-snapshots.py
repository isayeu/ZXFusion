#!/usr/bin/env python3
"""Check concrete ZX48 FP-CALC operation snapshots against zx48_fp fixtures.

The DEEP trace records the call boundary as npc=3014 (ADD/SUB) or npc=30CA
(MUL).  The two operands are the ten bytes immediately below STKEND; the
result is the five bytes below STKEND after the return to the dispatcher.
This deliberately checks only boundaries present in the captured oracle.
"""
from __future__ import annotations
import pathlib
import subprocess
import sys

BASE = 0x5C63
CASES = {
    ("zx48-sin-deep.trace", "30CA"): ("MUL", "0000000000", "7e22f9836e", "0000000000"),
    ("zx48-sin-deep.trace", "3014"): ("ADD", "0000000000", "8000000000", "8000000000"),
    ("zx48-exp-deep.trace", "30CA"): ("MUL", "8100000000", "8138aa3b29", "8138aa3b29"),
}
ARITHMETIC_CASES = {
    "zx48-add-rom-fp.trace": [
        ("ADD", "0000020000", "0000030000", "0000050000"),
        ("ADD", "00fff9ff00", "0000030000", "00fffcff00"),
        ("ADD", "8140000000", "8208000000", "8268000000"),
        ("ADD", "8140000000", "8100000000", "8220000000"),
        # 0.5 + one low mantissa bit, aligned one exponent down. ROM's
        # SHIFT_FP carries the discarded bit back through ADD_BACK.
        ("ADD", "8100000000", "8000000001", "8140000001"),
        ("ADD", "8100000000", "8080000001", "8000000000"),
        ("ADD", "0000ffff00", "0000010000", "9100000000"),
        # Documented ROM bug: -65536 remains the invalid short encoding.
        ("ADD", "00ff180200", "00ffe8fd00", "00ff000000"),
    ],
    "zx48-mul-rom-fp.trace": [
        ("MUL", "0000070000", "0000090000", "00003f0000"),
        ("MUL", "00fff9ff00", "0000090000", "00ffc1ff00"),
        ("MUL", "00002c0100", "00002c0100", "912fc80000"),
        ("MUL", "810ccccccd", "8126666666", "81370a3d70"),
        ("MUL", "0100000000", "8000000000", "0100000000"),
        ("MUL", "0100000000", "8100000000", "0100000000"),
        ("MUL", "ff7fffffff", "8100000000", "ff7fffffff"),
        ("MUL", "0100000000", "7f00000000", "0000000000"),
        ("MUL", "ff7fffffff", "8200000000", "OVERFLOW"),
    ],
    "zx48-div-rom-fp.trace": [
        ("DIV", "0000010000", "0000020000", "8000000000"),
        ("DIV", "0000010000", "0000030000", "7f2aaaaaaa"),
        ("DIV", "0000010000", "00000a0000", "7d4ccccccc"),
        ("DIV", "0000010000", "0000e80300", "7703126e97"),
        ("DIV", "8100000000", "8420000000", "7d4ccccccc"),
        ("DIV", "0100000000", "8200000000", "0100000000"),
        ("DIV", "9e6b79a2d4", "9e6e6b2800", "807cd6e9f1"),
        # Exact low-exponent edge behavior from the ROM: exponent zero is
        # normalized to the smallest positive float for these two inputs.
        ("DIV", "0100000000", "8100000000", "0100000000"),
        ("DIV", "0100000000", "8140000000", "0100000000"),
        # Remainder/guard boundaries: exact division, 2R just below and above
        # D (the 33rd quotient bit), and a remainder close to D.
        ("DIV", "8100000000", "8100000000", "8100000000"),
        ("DIV", "8100000000", "8100078adc", "807ff0eb2b"),
        ("DIV", "8100000000", "810015975c", "807fd4d88f"),
        ("DIV", "8100000000", "8160c18d71", "8011cb2a9a"),
    ],
    "zx48-div-f7-rom-fp.trace": [
        ("DIV", "ff7fffffff", "8200000000", "fe7fffffff"),
    ],
    "zx48-div-f8-rom-fp.trace": [
        ("DIV", "ff7fffffff", "8000000000", "OVERFLOW:314F"),
    ],
    "zx48-div-f10-rom-fp.trace": [
        ("DIV", "0100000000", "8240000000", "0000000000"),
    ],
    "zx48-div-zero-rom-fp.trace": [
        ("DIV", "0000010000", "0000000000", "DIVZERO"),
    ],
    "zx48-div-overflow-rom-fp.trace": [
        ("DIV", "8100000000", "0100000000", "OVERFLOW"),
    ],
}

DIV_GUARD_REMAINDER_CASES = [
    # left, right, expected normalized remainder, expected 2R-D
    ("8100000000", "8100000000", 0x00000000, -0x80000000),
    ("8100000000", "8100078adc", 0x4003b90c, -0x18c4),
    ("8100000000", "810015975c", 0x400ad39c, 0x0fdc),
    ("8100000000", "8160c18d71", 0xe0c16006, 0xe0c1329b),
]


def mantissa(raw: str) -> int:
    value = bytes.fromhex(raw)
    return (0x80000000 | ((value[1] & 0x7f) << 24) |
            (value[2] << 16) | (value[3] << 8) | value[4])


def check_div_guard_remainder_inputs() -> None:
    for left, right, expected_remainder, expected_twice_minus_divisor in DIV_GUARD_REMAINDER_CASES:
        lm, rm = mantissa(left), mantissa(right)
        shift = 31 if lm >= rm else 32
        remainder = (lm << shift) % rm
        twice_minus_divisor = 2 * remainder - rm
        if (remainder != expected_remainder or
                twice_minus_divisor != expected_twice_minus_divisor):
            raise SystemExit(
                f"invalid DIV guard fixture {left}/{right}: "
                f"remainder={remainder:08X}, 2R-D={twice_minus_divisor:+X}")
    print("DIV guard/remainder inputs verified: zero, below/above 33rd-bit "
          "threshold, and remainder near divisor")


def rows(path: pathlib.Path):
    for line in path.read_text().splitlines():
        if not line.startswith("op="):
            continue
        fields = {part.split("=", 1)[0]: part.split("=", 1)[1]
                  for part in line.split() if "=" in part}
        fields["stack"] = bytes.fromhex(fields["stack"].replace(":", ""))
        yield fields


def check(path: pathlib.Path, target: str, expected, runner: pathlib.Path):
    records = list(rows(path))
    for index, record in enumerate(records):
        if record.get("npc") != target:
            continue
        stkend = int(record["stkend"], 16)
        off = stkend - BASE
        operands = (record["stack"][off - 10:off - 5].hex(),
                    record["stack"][off - 5:off].hex())
        for after in records[index + 1:index + 30]:
            if after.get("pc") != "3365":
                continue
            after_end = int(after["stkend"], 16) - BASE
            result = after["stack"][after_end - 5:after_end].hex()
            computed = subprocess.check_output(
                [str(runner), expected[0], operands[0], operands[1]],
                text=True).strip().lower()
            if computed != result:
                raise SystemExit(
                    f"{path.name} npc={target}: zx48_fp produced {computed}, "
                    f"ROM produced {result}; operands={operands}")
            print(f"{path.name} {expected[0]} snapshot MATCH: "
                  f"{operands[0]} {operands[1]} -> {result}")
            return
    raise SystemExit(f"no completed npc={target} operation in {path}")


def check_arithmetic(path: pathlib.Path, vectors, runner: pathlib.Path):
    records = list(rows(path))
    seen = set()
    for index, record in enumerate(records):
        operands = (record["stack"][-10:-5].hex(), record["stack"][-5:].hex())
        for operation, left, right, expected in vectors:
            target = {"ADD": "3014", "MUL": "30CA", "DIV": "31AF"}[operation]
            if record.get("npc") != target:
                continue
            if operands != (left, right):
                continue
            if record.get("base") is not None and (
                    int(record["base"], 16) + len(record["stack"]) !=
                    int(record["stkend"], 16)):
                raise SystemExit(f"invalid STKEND window in {path.name} record {index}")
            if expected == "DIVZERO" or expected.startswith("OVERFLOW"):
                if operation == "DIV":
                    error_pc = ("31B7" if expected == "DIVZERO" else
                                expected.split(":", 1)[1]
                                if ":" in expected else "3143")
                    error_index = next((k for k in range(index + 1,
                                                         min(index + 128, len(records)))
                                        if (records[k].get("pc"),
                                            records[k].get("npc")) ==
                                        (error_pc, "31AD")), None)
                    process = subprocess.run(
                        [str(runner), operation, left, right], text=True,
                        stdout=subprocess.PIPE, stderr=subprocess.PIPE)
                    if error_index is None or process.returncode != 3:
                        raise SystemExit(
                            f"{path.name}: ROM/host {expected} result mismatch "
                            f"for {left}/{right}")
                    seen.add((operation, left, right))
                    print(f"{path.name} DIV {expected} error path MATCH "
                          f"(PC={records[error_index]['pc']} -> "
                          f"{records[error_index]['npc']})")
                    continue
                passes = sum(item.get("pc") == "312E"
                             for item in records[index + 1:])
                if operation == "MUL" and passes != 33:
                    raise SystemExit(
                        f"{path.name}: overflowing MUL captured {passes} of 33 passes")
                process = subprocess.run(
                    [str(runner), operation, left, right], text=True,
                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
                expected_status = 2 if expected == "DIVZERO" else 3
                if process.returncode != expected_status:
                    raise SystemExit(
                        f"{path.name}: host MUL overflow status="
                        f"{process.returncode}, expected status {expected_status}")
                seen.add((operation, left, right))
                print(f"{path.name} {operation} exceptional status MATCH: "
                      f"{left} {right} ({expected})")
                continue
            # A full MUL spends 33 ROM loop passes between its dispatcher call
            # and return; its result boundary is therefore farther away than
            # the short-integer add/multiply path.
            ret_index = next((k for k in range(index + 1,
                                               min(index + 512, len(records)))
                              if records[k].get("pc") == "3365"), None)
            if ret_index is None:
                continue
            after = records[ret_index]
            result = after["stack"][-5:].hex()
            if result != expected:
                raise SystemExit(
                    f"{path.name} ROM vector {operation} {left} {right}: "
                    f"trace says {result}, fixture says {expected}")
            computed = subprocess.check_output(
                [str(runner), operation, left, right], text=True).strip().lower()
            if computed != result:
                raise SystemExit(
                    f"{path.name}: zx48_fp produced {computed}, ROM produced "
                    f"{result}; operands={left},{right}")
            seen.add((operation, left, right))
            print(f"{path.name} {operation} MATCH: {left} {right} -> {result}")
            if operation == "MUL" and (left, right) in {
                    ("00002c0100", "00002c0100"),
                    ("810ccccccd", "8126666666"),
                    ("0100000000", "8000000000"),
                    ("0100000000", "8100000000"),
                    ("0100000000", "7f00000000"),
                    ("ff7fffffff", "8100000000")}:
                passes = sum(item.get("pc") == "312E"
                             for item in records[index + 1:ret_index + 1])
                if passes != 33:
                    raise SystemExit(
                        f"{path.name}: ROM MUL {left} {right} captured "
                        f"{passes} of 33 shift/add passes")
                print(f"{path.name} MUL 33-pass register trace MATCH: "
                      f"{left} {right}")
            if operation == "DIV":
                loop = records[index + 1:ret_index + 1]
                starts = sum(item.get("pc") == "31D2" for item in loop)
                shifts = sum(item.get("pc") == "31DB" for item in loop)
                subtract = sum(item.get("pc") == "31E8" and
                               item.get("npc") == "31F9" for item in loop)
                restore = sum(item.get("pc") == "31E8" and
                              item.get("npc") == "31EA" for item in loop)
                subn_only = sum(item.get("pc") == "31E0" and
                                item.get("npc") == "31F2" for item in loop)
                wrong = sum(item.get("pc") == "31FF" and
                            item.get("npc") == "31E2" for item in loop)
                exits = sum(item.get("pc") == "31FF" and
                            item.get("npc") == "3201" for item in loop)
                if starts < 32 or shifts < 32:
                    raise SystemExit(
                        f"{path.name}: DIV captured {starts} quotient and "
                        f"{shifts} dividend shift checkpoints")
                if wrong != 1 or exits != 1:
                    raise SystemExit(
                        f"{path.name}: DIV 31FF trace mismatch; expected one "
                        f"repeat to DIV_START and one exit, got {wrong}/{exits}")
                print(f"{path.name} DIV loop MATCH: {starts} quotient and "
                      f"{shifts} dividend-shift checkpoints, {subtract} "
                      f"trial-subtract, {restore} trial-restore, "
                      f"{subn_only} lost-high-bit branches; ROM 31FF repeat "
                      f"captured (one missing 34th dividend shift)")
    missing = [(op, a, b) for op, a, b, _ in vectors
               if (op, a, b) not in seen]
    if missing:
        raise SystemExit(f"missing ROM arithmetic vectors in {path.name}: {missing}")


def verify_div_branch_classes(path: pathlib.Path) -> None:
    records = list(rows(path))
    classes = set()
    for index, record in enumerate(records):
        if record.get("npc") != "31AF":
            continue
        end = next((k for k in range(index + 1,
                                    min(index + 512, len(records)))
                    if records[k].get("pc") == "3365"), None)
        if end is None:
            continue
        loop = records[index + 1:end + 1]
        if any(item.get("pc") == "31E8" and item.get("npc") == "31F9"
               for item in loop):
            classes.add("trial-subtract")
        if any(item.get("pc") == "31E8" and item.get("npc") == "31EA"
               for item in loop):
            classes.add("trial-restore")
        if any(item.get("pc") == "31E0" and item.get("npc") == "31F2"
               for item in loop):
            classes.add("lost-high-bit")
        for item in loop:
            pair = (item.get("pc"), item.get("npc"))
            if pair not in {("31E0", "31F2"), ("31E8", "31F9"),
                            ("31E8", "31EA")}:
                continue
            if "af" not in item:
                raise SystemExit(f"{path.name}: missing AF at DIV branch {pair}")
            carry = int(item["af"], 16) & 1
            expected_carry = 0 if pair == ("31E8", "31F9") else 1
            if carry != expected_carry:
                raise SystemExit(
                    f"{path.name}: carry mismatch at DIV branch {pair}: "
                    f"AF={item['af']}")
    required = {"trial-subtract", "trial-restore", "lost-high-bit"}
    absent = required - classes
    if absent:
        raise SystemExit(
            f"{path.name}: ROM DIV branch classes not captured: "
            f"{', '.join(sorted(absent))}")
    print("DIV ROM branch-class coverage MATCH: trial subtract, restore, "
          "and lost-high-bit/SUBN_ONLY paths")


def main() -> int:
    root = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path("build/rom-math/autooracle")
    runner = pathlib.Path(sys.argv[2]) if len(sys.argv) > 2 else pathlib.Path("build/test-zx48-fp-runner")
    arithmetic_only = "--arithmetic-only" in sys.argv
    require_div_branches = "--require-div-branches" in sys.argv
    check_div_guard_remainder_inputs()
    if not arithmetic_only:
        for (name, target), expected in CASES.items():
            check(root / name, target, expected, runner)
    for name, vectors in ARITHMETIC_CASES.items():
        operation = name.removeprefix("zx48-").split("-", 1)[0]
        fresh = root / f"zx48-{operation}-deep.trace"
        if name == "zx48-div-zero-rom-fp.trace":
            fresh = root / "zx48-div-i5-deep.trace"
        elif name == "zx48-div-overflow-rom-fp.trace":
            fresh = root / "zx48-div-f4-deep.trace"
        elif name == "zx48-div-f7-rom-fp.trace":
            fresh = root / "zx48-div-f7-deep.trace"
        elif name == "zx48-div-f8-rom-fp.trace":
            fresh = root / "zx48-div-f8-deep.trace"
        elif name == "zx48-div-f10-rom-fp.trace":
            fresh = root / "zx48-div-f10-deep.trace"
        fixture = pathlib.Path("tests/data") / name
        source = fresh if fresh.exists() else fixture
        check_arithmetic(source, vectors, runner)
        if require_div_branches and name == "zx48-div-rom-fp.trace" and source == fresh:
            # Branch PCs are emitted only by the current QEMU logger. Requiring
            # these classes here keeps the offline fixture check usable while
            # making the end-to-end ROM capture prove both restoring branches.
            verify_div_branch_classes(source)
    if require_div_branches and not (root / "zx48-div-deep.trace").exists():
        raise SystemExit("fresh ZX48 DIV trace is required for branch checking")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
