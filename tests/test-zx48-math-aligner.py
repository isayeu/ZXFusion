#!/usr/bin/env python3
"""Guard the math aligner's active-stack and one-snapshot-per-step rules."""
import importlib.util
import pathlib
import tempfile

MODULE = pathlib.Path(__file__).resolve().parents[1] / "scripts" / "align-zx48-math-phases.py"
SPEC = importlib.util.spec_from_file_location("zx48_math_aligner", MODULE)
aligner = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(aligner)


def snapshot(top: bytes, *, stale: bytes | None = None, index: int = 0,
             pc: int = 0x3365, npc: int = 0x3369,
             operator: int | None = None):
    stack = bytearray(256)
    if stale is not None:
        stack[12:17] = stale
    stack[200:205] = top
    return {
        "op": 5, "phase": "range-reduction", "pc": pc,
        "npc": npc, "eppc": 0, "sp": 0xFF40,
        "stkend": 0x5C63 + 205, "base": 0x5C63, "stack": bytes(stack),
        "operator": operator,
    }


value = bytes.fromhex("8200000000")
host = [(5, "range-reduction", 1, "state", value),
        (5, "range-reduction", 2, "state", value)]

# A matching value buried in an inactive portion of the stack is not current.
buried = aligner.align(host[:1], [snapshot(bytes(5), stale=value, pc=0x335B),
                                  snapshot(bytes(5), stale=value, index=1)])
assert buried["LN"]["exact_monotonic_matches"] == 0

# A single snapshot cannot satisfy two host checkpoints, even when values repeat.
one = aligner.align(host, [snapshot(bytes(5), pc=0x335B), snapshot(value, index=1)])
assert one["LN"]["exact_monotonic_matches"] == 1

# Separate, ordered calculator states can satisfy both checkpoints.
two = aligner.align(host, [snapshot(bytes(5), pc=0x335B), snapshot(value, index=1),
                           snapshot(value, index=2)])
assert two["LN"]["exact_monotonic_matches"] == 2

# A loaded STK-DATA literal is only an operand, even when its bytes happen to
# equal the following operation's result. The arithmetic return boundary is
# eligible and must be selected instead.
operand = aligner.align(host[:1], [
    snapshot(bytes(5), pc=0x335B),
    snapshot(value, index=1, pc=0x33C5, npc=0x3365),
    snapshot(value, index=2),
])
assert operand["LN"]["exact_monotonic_matches"] == 0
result = aligner.align(host[:1], [
    snapshot(bytes(5), pc=0x335B),
    snapshot(value, index=1, pc=0x34F6, npc=0x30C3, operator=0x30CA),
    snapshot(value, index=2),
])
assert result["LN"]["exact_monotonic_matches"] == 1

# The value alone is not enough: a MUL checkpoint must point to a ROM MUL
# dispatch and cannot be satisfied by an identical value returned from ADD.
mul_host = [(5, "range-reduction", 3, "mul", value)]
wrong_operator = aligner.align(mul_host, [
    snapshot(bytes(5), pc=0x335B),
    snapshot(value, pc=0x3365, operator=0x3014),
])
right_operator = aligner.align(mul_host, [
    snapshot(bytes(5), pc=0x335B),
    snapshot(value, pc=0x3365, operator=0x30CA),
])
assert wrong_operator["LN"]["exact_monotonic_matches"] == 0
assert right_operator["LN"]["exact_monotonic_matches"] == 1

# LN's normalized mantissa is produced by a direct ROM exponent-byte write at
# L3720, not by an FP-CALC result boundary. The mapping is deliberately exact:
# an equal value at another PC must not count as this direct-state checkpoint.
normalized_mantissa = bytes.fromhex("8000000000")
ln_normalize_host = [(5, "range-reduction", 4, "state", normalized_mantissa)]
ln_normalize_rom = aligner.align(ln_normalize_host, [
    snapshot(normalized_mantissa, pc=0x3365),
    snapshot(normalized_mantissa, pc=0x3720),
])
assert ln_normalize_rom["LN"]["exact_monotonic_matches"] == 1
wrong_ln_normalize_pc = aligner.align(ln_normalize_host, [
    snapshot(normalized_mantissa, pc=0x3365),
])
assert wrong_ln_normalize_pc["LN"]["exact_monotonic_matches"] == 0

# SUB dispatches to L300F (literal +03), which then continues into ADD at
# L3014. L303E is not the SUB dispatch target.
sub_host = [(5, "range-reduction", 4, "sub", value)]
wrong_sub_operator = aligner.align(sub_host, [
    snapshot(bytes(5), pc=0x335B),
    snapshot(value, pc=0x3365, operator=0x303E),
])
right_sub_operator = aligner.align(sub_host, [
    snapshot(bytes(5), pc=0x335B),
    snapshot(value, pc=0x3365, operator=0x300F),
])
assert wrong_sub_operator["LN"]["exact_monotonic_matches"] == 0
assert right_sub_operator["LN"]["exact_monotonic_matches"] == 1

# Do not let an ambiguous state that only appears late consume the cursor and
# hide a longer ordered run of exact operator checkpoints.
late_state = bytes.fromhex("8300000000")
mul_value = bytes.fromhex("8400000000")
add_value = bytes.fromhex("8500000000")
ordered_host = [(5, "range-reduction", 1, "state", late_state),
                (5, "series", 2, "mul", mul_value),
                (5, "series", 3, "add", add_value)]
ordered_rom = [snapshot(bytes(5), pc=0x335B),
               snapshot(mul_value, pc=0x3365, operator=0x30CA),
               snapshot(add_value, pc=0x3365, operator=0x3014),
               snapshot(late_state, pc=0x3365, operator=0x303E)]
for row in ordered_rom:
    row["phase"] = "fp-calc"
ordered = aligner.align(ordered_host, ordered_rom)["LN"]
assert ordered["exact_monotonic_matches"] == 2
assert [match["kind"] for match in ordered["matches"]] == ["mul", "add"]

# Zero is a valid numeric checkpoint; only explicit phase markers are skipped.
zero_mul = aligner.align([(5, "range-reduction", 4, "mul", bytes(5))], [
    snapshot(bytes(5), pc=0x335B),
    snapshot(bytes(5), pc=0x3365, operator=0x30CA),
])
assert zero_mul["LN"]["host_checkpoints"] == 1
assert zero_mul["LN"]["exact_monotonic_matches"] == 1

# The ROM trace decoder must carry the operator dispatch at L33A1 through to
# its later RE_ENTRY boundary, rather than relying on a host-provided label.
with tempfile.TemporaryDirectory() as directory:
    trace = pathlib.Path(directory) / "rom.trace"
    trace.write_text(
        "ZX48 ROM calculator trace\nformat=op eppc pc sp stkend stack[64]\n"
        "op=05 phase=fp-calc eppc=0000 pc=339D npc=33A1 sp=FF40 "
        "stkend=5D30 stack=" + ":".join(["00"] * 64) + "\n"
        "op=05 phase=fp-calc eppc=0000 pc=33A1 npc=30CA sp=FF40 "
        "stkend=5D30 stack=" + ":".join(["00"] * 64) + "\n"
        # MUL's dispatch calls RE-STACK internally. That helper must not
        # replace the outer arithmetic target attached to the result.
        "op=05 phase=fp-calc eppc=0000 pc=3297 npc=3298 sp=FF40 "
        "stkend=5D30 stack=" + ":".join(["00"] * 64) + "\n"
        "op=05 phase=fp-calc eppc=0000 pc=30D0 npc=3365 sp=FF40 "
        "stkend=5D30 stack=" + ":".join(["00"] * 64) + "\n"
        "op=05 phase=fp-calc eppc=0000 pc=3365 npc=3369 sp=FF40 "
        "stkend=5D30 stack=" + ":".join(["00"] * 64) + "\n"
        "op=05 phase=fp-calc eppc=0000 pc=0028 npc=300F sp=FF40 "
        "stkend=5D30 stack=" + ":".join(["00"] * 64) + "\n"
        "op=05 phase=fp-calc eppc=0000 pc=300F npc=3014 sp=FF40 "
        "stkend=5D30 stack=" + ":".join(["00"] * 64) + "\n"
        "op=05 phase=fp-calc eppc=0000 pc=30D0 npc=3365 sp=FF40 "
        "stkend=5D30 stack=" + ":".join(["00"] * 64) + "\n"
        "op=05 phase=fp-calc eppc=0000 pc=3365 npc=3369 sp=FF40 "
        "stkend=5D30 stack=" + ":".join(["00"] * 64) + "\n")
    decoded = aligner.rom_rows(trace)
    boundaries = [row["operator"] for row in decoded if row["pc"] == 0x3365]
    assert boundaries == [0x30CA, 0x300F]
print("ZX48 math aligner active-stack/result-boundary checks OK")
