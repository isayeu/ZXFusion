#!/usr/bin/env python3
"""Generate the freestanding Unicode NFKD/case-fold lookup table."""
import unicodedata
import sys

SPECIAL = {
    0x00c6: "ae", 0x00e6: "ae", 0x0152: "oe", 0x0153: "oe",
    0x0132: "ij", 0x0133: "ij", 0x00de: "th", 0x00fe: "th",
    0x00df: "ss", 0x1e9e: "ss",
    # Latin letters whose compatibility decomposition is not supplied by
    # Unicode but which have long-standing Spectrum/FAT transliterations.
    0x0110: "d", 0x0111: "d", 0x0131: "i",
    0x0141: "l", 0x0142: "l", 0x0166: "t", 0x0167: "t",
}

def folded(codepoint):
    text = SPECIAL.get(codepoint, chr(codepoint))
    text = unicodedata.normalize("NFKD", text).casefold()
    text = unicodedata.normalize("NFKD", text)
    # FAT lookup is intentionally accent-insensitive, matching the historical
    # ZX Spectrum file-name behaviour. NFKD exposes accents as combining marks;
    # discard those marks after decomposition while retaining base characters.
    return tuple(ord(ch) for ch in text
                 if not unicodedata.category(ch).startswith("M"))

def main(path):
    entries, blob = [], []
    for codepoint in range(0x110000):
        value = folded(codepoint)
        if value == (codepoint,):
            continue
        offset = len(blob)
        blob.extend(value)
        entries.append((codepoint, offset, len(value)))
    with open(path, "w", encoding="ascii") as out:
        out.write("#include <stdint.h>\n#include \"unicode_fold.h\"\n")
        out.write("typedef struct { uint32_t code, offset; uint16_t length; } fold_entry;\n")
        out.write("static const uint32_t fold_blob[] = {\n")
        for i in range(0, len(blob), 12):
            out.write("    " + ", ".join(f"0x{x:x}u" for x in blob[i:i + 12]) + ",\n")
        out.write("};\nstatic const fold_entry fold_entries[] = {\n")
        for code, offset, length in entries:
            out.write(f"    {{0x{code:x}u, {offset}u, {length}u}},\n")
        out.write("};\n")
        out.write("zx_u32 zx_unicode_fold(zx_u32 codepoint, zx_u32 *output, zx_u32 capacity) {\n")
        out.write("    if (!output || !capacity) return 0;\n")
        out.write("    zx_u32 lo = 0, hi = sizeof(fold_entries) / sizeof(fold_entries[0]);\n")
        out.write("    while (lo < hi) { zx_u32 mid = lo + (hi - lo) / 2;\n")
        out.write("        if (fold_entries[mid].code < codepoint) lo = mid + 1; else hi = mid; }\n")
        out.write("    if (lo == sizeof(fold_entries) / sizeof(fold_entries[0]) ||\n")
        out.write("        fold_entries[lo].code != codepoint) { output[0] = codepoint; return 1; }\n")
        out.write("    zx_u32 length = fold_entries[lo].length; if (length > capacity) return 0;\n")
        out.write("    for (zx_u32 i = 0; i < length; ++i) output[i] = fold_blob[fold_entries[lo].offset + i];\n")
        out.write("    return length;\n}\n")

if __name__ == "__main__":
    main(sys.argv[1])
