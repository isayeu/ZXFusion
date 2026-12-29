#!/usr/bin/env python3
"""Convert a ZX Fusion virtual printer spool into a small, dependency-free PDF.

The guest's LPRINT device appends to /VAR/PRINTER.TXT. Copy that file over SSH
or from the VDisk and run this utility on the host:
    python3 scripts/zxprint_pdf.py PRINTER.TXT printer.pdf
"""

from __future__ import annotations

import sys
from pathlib import Path


def pdf_escape(value: str) -> str:
    return value.replace("\\", "\\\\").replace("(", "\\(").replace(")", "\\)")


def make_pdf(lines: list[str]) -> bytes:
    page_lines = 55
    pages = [lines[i : i + page_lines] for i in range(0, len(lines), page_lines)] or [[]]
    objects: list[bytes] = []
    objects.append(b"<< /Type /Catalog /Pages 2 0 R >>")
    page_object_ids = []
    next_id = 4
    for _ in pages:
        page_object_ids.append(next_id + 1)
        next_id += 2
    kids = " ".join(f"{page_id} 0 R" for page_id in page_object_ids)
    objects.append(f"<< /Type /Pages /Kids [{kids}] /Count {len(pages)} >>".encode())
    objects.append(b"<< /Type /Font /Subtype /Type1 /BaseFont /Courier >>")
    for page in pages:
        stream_id = next_id
        content = ["BT", "/F1 9 Tf", "50 760 Td", "11 TL"]
        for line in page:
            content.append(f"({pdf_escape(line[:120])}) Tj T*" )
        content.append("ET")
        stream = "\n".join(content).encode("latin-1", "replace")
        objects.append(
            (f"<< /Length {len(stream)} >>\nstream\n".encode() + stream +
             b"\nendstream")
        )
        objects.append(
            (f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] "
             f"/Resources << /Font << /F1 3 0 R >> >> /Contents {stream_id} 0 R >>").encode()
        )
        next_id += 2

    output = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n")
    offsets = [0]
    for object_id, body in enumerate(objects, 1):
        offsets.append(len(output))
        output.extend(f"{object_id} 0 obj\n".encode())
        output.extend(body)
        output.extend(b"\nendobj\n")
    xref = len(output)
    output.extend(f"xref\n0 {len(objects) + 1}\n".encode())
    output.extend(b"0000000000 65535 f \n")
    for offset in offsets[1:]:
        output.extend(f"{offset:010d} 00000 n \n".encode())
    output.extend(
        f"trailer\n<< /Size {len(objects) + 1} /Root 1 0 R >>\n"
        f"startxref\n{xref}\n%%EOF\n".encode()
    )
    return bytes(output)


def main() -> int:
    if len(sys.argv) != 3:
        print(f"usage: {sys.argv[0]} SPOOL.txt OUTPUT.pdf", file=sys.stderr)
        return 2
    source = Path(sys.argv[1])
    target = Path(sys.argv[2])
    lines = source.read_text(encoding="latin-1").replace("\r\n", "\n").splitlines()
    target.write_bytes(make_pdf(lines))
    print(f"wrote {target} ({len(lines)} spool lines)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
