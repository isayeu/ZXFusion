#!/usr/bin/env python3
"""Audit TAP block structure and ZX48 fast-loader checksum behavior.

Without a log, the tool reports every block's offset, payload length, flag and
whole-payload XOR checksum.  With --log it also matches ZX48 LD-BYTES journal
rows to blocks and distinguishes:

* a genuinely bad block checksum (DE covers the whole payload);
* a short request (DE+2 < TAP length), where ROM LD-BYTES reads DE data bytes
  and the following checksum byte; the remaining payload bytes belong to the
  same physical block and are not part of that call;
* a short physical block (DE+2 > TAP length).
"""

import argparse
import json
import pathlib
import shlex
import sys


def xor_bytes(data):
    value = 0
    for byte in data:
        value ^= byte
    return value


def parse_tap(path):
    data = pathlib.Path(path).read_bytes()
    blocks = []
    offset = 0
    error = None
    while offset + 2 <= len(data):
        length = int.from_bytes(data[offset:offset + 2], "little")
        payload_start = offset + 2
        payload_end = payload_start + length
        if payload_end > len(data):
            error = f"truncated block at offset {offset}"
            break
        payload = data[payload_start:payload_end]
        blocks.append({
            "index": len(blocks),
            "offset": offset,
            "length": length,
            "flag": payload[0] if payload else None,
            "data_length": max(0, length - 2),
            "full_parity": xor_bytes(payload),
            "payload": payload,
        })
        offset = payload_end
        if length == 0:
            error = f"zero-length block at offset {payload_start - 2}"
            break
    if error is None and offset != len(data):
        error = f"trailing bytes at offset {offset}"
    return blocks, len(data), error


def parse_log(path):
    events = []
    for line in pathlib.Path(path).read_text(errors="replace").splitlines():
        fields = {}
        mode = None
        for token in shlex.split(line):
            if "=" in token:
                key, value = token.split("=", 1)
                fields[key] = value
            elif token in ("LOAD", "VERIFY"):
                mode = token
        if "read" not in fields or "offset" not in fields:
            continue
        event = {
            "read": int(fields["read"]),
            "mode": mode or "LOAD",
            "offset": int(fields["offset"], 0),
            "size": int(fields.get("size", "0"), 0),
            "ix": fields.get("ix", ""),
            "de": int(fields.get("de", "0"), 0),
            "remaining": int(fields.get("left", "0"), 0),
            "want": fields.get("want", ""),
            "got": fields.get("got", ""),
            "caller": fields.get("caller", ""),
            "result": fields.get("result", ""),
        }
        events.append(event)
    return events


def analyze_events(blocks, events):
    by_offset = {block["offset"]: block for block in blocks}
    results = []
    for event in events:
        block = by_offset.get(event["offset"])
        record = dict(event)
        if block is None:
            record["classification"] = "no-block-at-offset"
            record["adapter_parity"] = None
            record["surplus"] = None
            results.append(record)
            continue
        payload = block["payload"]
        de = event["de"]
        length = block["length"]
        record["block_length"] = length
        record["block_data_length"] = block["data_length"]
        record["block_full_parity"] = block["full_parity"]
        record["surplus"] = length - (de + 2)
        if de + 1 < length:
            adapter_parity = payload[0] ^ xor_bytes(payload[1:1 + de]) ^ payload[1 + de]
            record["adapter_checksum_offset"] = event["offset"] + 2 + 1 + de
            record["adapter_parity"] = adapter_parity
        else:
            record["adapter_checksum_offset"] = None
            record["adapter_parity"] = None
        if de + 2 == length:
            record["classification"] = "checksum-bad" if block["full_parity"] else "ok"
        elif de + 2 < length:
            if block["full_parity"] == 0 and record["adapter_parity"]:
                record["classification"] = "short-request-extra-bytes"
            elif block["full_parity"] == 0:
                record["classification"] = "short-request-valid-inner-checksum"
            else:
                record["classification"] = "short-request-and-block-checksum-bad"
        else:
            record["classification"] = "short-block"
        results.append(record)
    return results


def summarize(blocks, physical_error, events, records):
    bad_blocks = [block for block in blocks if block["full_parity"] != 0]
    summary = {
        "blocks": len(blocks),
        "bad_checksum_blocks": [
            {"index": block["index"], "offset": block["offset"],
             "length": block["length"], "parity": block["full_parity"]}
            for block in bad_blocks
        ],
        "physical_error": physical_error,
    }
    if events is not None:
        summary["requests"] = len(events)
        summary["requests_by_classification"] = {}
        for record in records:
            key = record["classification"]
            summary["requests_by_classification"][key] = \
                summary["requests_by_classification"].get(key, 0) + 1
        summary["request_checksum_mismatches"] = [
            record for record in records
            if record.get("result") == "CHECKSUM"
        ]
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tap", type=pathlib.Path)
    parser.add_argument("--log", type=pathlib.Path,
                        help="ZX48 journal to match against TAP blocks")
    parser.add_argument("--strict", action="store_true",
                        help="exit nonzero on bad whole-block checksums")
    parser.add_argument("--json", action="store_true",
                        help="emit a machine-readable report")
    args = parser.parse_args()

    blocks, size, physical_error = parse_tap(args.tap)
    events = parse_log(args.log) if args.log else None
    records = analyze_events(blocks, events) if events is not None else []
    summary = summarize(blocks, physical_error, events, records)
    report = {
        "file": str(args.tap),
        "size": size,
        "physical_error": physical_error,
        "summary": summary,
        "blocks": [
            {key: value for key, value in block.items() if key != "payload"}
            for block in blocks
        ],
        "requests": records if events is not None else [],
    }
    if args.json:
        print(json.dumps(report, indent=2))
    else:
        print(f"{args.tap}: {size} bytes, {len(blocks)} blocks")
        if physical_error:
            print(f"  STRUCTURE ERROR: {physical_error}")
        for block in blocks:
            parity = "OK" if block["full_parity"] == 0 else \
                f"BAD 0x{block['full_parity']:02x}"
            print(f"  block {block['index']:2d} off={block['offset']:6d} "
                  f"len={block['length']:5d} flag=0x{block['flag']:02x} "
                  f"data={block['data_length']:5d} xor={parity}")
        if events is not None:
            print(f"log: {args.log} ({len(events)} requests)")
            for record in records:
                adapter = "n/a" if record["adapter_parity"] is None else \
                    f"0x{record['adapter_parity']:02x}"
                print(f"  read {record['read']:2d} off={record['offset']:6d} "
                      f"de={record['de']:5d} len={record.get('block_length', 0):5d} "
                      f"surplus={record['surplus']} "
                      f"adapter_xor={adapter} "
                      f"full_xor=0x{record.get('block_full_parity', 0):02x} "
                      f"class={record['classification']} "
                      f"result={record['result']}")
            if summary["requests_by_classification"]:
                print("  classes: " + ", ".join(
                    f"{key}={value}" for key, value in
                    sorted(summary["requests_by_classification"].items())))
        print("summary: " + json.dumps({
            "blocks": summary["blocks"],
            "bad_checksum_blocks": len(summary["bad_checksum_blocks"]),
            "physical_error": summary["physical_error"],
            **({"request_checksum_mismatches":
                len(summary["request_checksum_mismatches"])}
               if events is not None else {}),
        }))
    if physical_error or (args.strict and summary["bad_checksum_blocks"]):
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
