# ZX Fusion BASIC compatibility

This matrix tracks the ZX Fusion BASIC against the 48K Sinclair ZX Spectrum
manual, especially Appendix C. “Implemented” means available in the interpreter;
it does not imply full Sinclair syntax or timing compatibility.

Reference: [Sinclair ZX Spectrum BASIC Programming, Appendix C](https://www.worldofspectrum.net/ZXBasicManual/zxmanappc.html)

## Implemented

| Area | Current support | Limits |
| --- | --- | --- |
| Program editing | Numbered lines, replacement/deletion, `LIST`/`LLIST [line]`, `NEW` | 320 lines; 575 characters per line; 1024 expanded execution statements |
| Execution | Colon-separated `LET`, `PRINT`/`LPRINT`, `INPUT`, `IF ... THEN`, `GOTO`/`GO TO`, `GOSUB`/`GO SUB`, indexed `ON ... GOTO`/`ON ... GOSUB`, `RETURN`, `FOR`, `NEXT [variable]`, `STOP`, `CONTINUE`, `PAUSE`, `BEEP`, `RANDOMIZE`, `ERASE`, `REM`, `END`, `RUN`, `PEEK`/`POKE`, `OUT`, keyboard `IN` | `OUT` accepts 16-bit ports and byte values; port `254` changes the border color, and AY register-select/data ports update all three channels through the shared `zx_ay_mixer` and PCM backend. Other expansion ports are accepted as write-only no-ops. `NEXT` without a variable advances the innermost active FOR loop. `FOR ... STEP 0` is accepted and repeats indefinitely while the initial value is within the loop limit, until Break or the execution safety limit. `RUN [line]` clears variables and starts at the selected line, including when used inside a running program. GOTO and GOSUB targets accept numeric expressions (rounded to the nearest line number); missing exact line numbers continue at the next existing line. GO TO beyond the final line ends execution normally. As a ZX Fusion extension, `IF condition THEN` also accepts a numeric line-target expression. `ON` uses one-based branch selection; selector values outside the target list continue at the following statement. RETURN restores the caller's active FOR-loop depth so loops opened only inside a subroutine do not leak into their caller. `PEEK` reads Spectrum bitmap bytes (16384–22527), UDG bitmaps, live attribute bytes (22528–23295), `FRAMES` at 23672–23674 (approximated by the 50 Hz system clock), and `ATTR_P` at 23693; attribute reads and writes share the live display buffer in native console and graphics modes; POKE recolors existing native glyphs without erasing their shapes. Bitmap reads refer to the ZX graphics bitmap; native console glyphs are not converted into that bitmap. Other 16-bit addresses use a private 64 KiB BASIC memory image; this is not physical kernel memory or a Spectrum ROM image. `POKE` writes the live 6144-byte Spectrum bitmap, screen attribute bytes (22528–23295), the 21 UDG bitmaps, and the private RAM image. `POKE 23693` sets permanent `ATTR_P` colors; ROM-range writes are ignored. Some system variables (notably `FRAMES`) still have special read behavior and are not fully writable. `COPY` is accepted as a no-op because ZX Fusion has no printer. BEEP uses the PC speaker and a blocking microsecond API backed by the HPET/PIT sub-tick clock; fractional durations are no longer quantized to 10 ms. PAUSE aligns to the next 50 Hz frame boundary before counting frames; sub-frame cycle identity with the Spectrum ULA is still approximate |
| Data and files | `DATA`, numeric/string `READ`, `RESTORE [line]`, `LOAD`, `SAVE`, `CAT`, `MOVE`, `OPEN#`, `CLOSE#` | `READ` accepts decimal and `BIN` numeric data and long string items up to the BASIC string limit; Spectrum `INPUT "prompt";variable` and the legacy `INPUT ;"prompt";variable` form are both accepted. `LOAD` accepts numbered text BASIC, raw tokenized Spectrum program blocks, and BASIC programs in standard `.TAP` header/data pairs with verified XOR checksums; for a Spectrum header it imports the declared BASIC program area and skips saved variables. Tokenized lines numbered 0 are accepted, as used by SPACE10.TAP. Multi-program TAP images can select a BASIC header by its recording name with `LOAD "TAPE.TAP";"NAME"`; omitting the selector loads the first BASIC program. `LOAD "file" CODE address[,length]` imports a raw binary into the private 64-KB BASIC RAM image; for a standard TAP CODE header/data pair, `LOAD "file.tap" CODE` uses the declared address and length, verifies both XOR checksums, and copies the payload without sound loading. `SAVE "file" CODE address,length` writes a selected BASIC RAM range as a raw file. `LOAD "file.tap" DATA A()` and `DATA A$()` import standard numeric and fixed-string array TAP blocks after checking dimensions and XOR checksums; numeric elements decode Spectrum 5-byte values. `CAT` lists the current VFS directory with name, size or `DIR`; `MOVE "source" TO "destination"` moves a VFS file. `OPEN #n,"file"` creates a read/write VFS-backed BASIC channel, `CLOSE #n` closes it, `PRINT #n,...` writes formatted output to it, and `INPUT #n;variable` reads a line from it. Channels 0--3 retain the console behavior. The filesystem replaces cassette behavior. Binary NUL strings are not imported yet. |
| Graphics and printing | `BORDER`, `CLS`, `INK`, `PAPER`, `BRIGHT`, `INVERSE`, `OVER`, `FLASH`, `PLOT`, `DRAW`, `CIRCLE`, `POINT(x,y)`, `ATTR(row,column)`, `SCREEN$(row,column)`, `PRINT AT row,column`, UDG characters, 16 mosaic characters | Screen `PRINT` keeps a 32×24 backing cursor across statements; Spectrum `PRINT AT` and the `AT` control byte accept rows 0–21; `SCREEN$` and `ATTR` can read rows 0–23. Columns are 0–31. It supports comma zones, semicolon joining, apostrophe line breaks, trailing-separator behavior, `TAB`, empty items, Spectrum numeric spacing, numeric functions such as `PRINT PEEK 22528`, and temporary inline print attributes. Standalone color statements set the permanent attributes; inline PRINT changes end with that PRINT. Comma zones print spaces with the active attributes, including when wrapping. `PLOT`, `DRAW`, and `CIRCLE` accept the Spectrum per-statement `INK n;` qualifier. `ATTR` returns the live Spectrum attribute byte (INK, PAPER, BRIGHT, FLASH) for a character cell. `PRINT AT` stays in the current display mode: high-resolution console by default, ZX bitmap text grid after a graphics command. `SCREEN$` uses zero-based coordinates and reads BASIC's tracked character cells, following its clear, cursor positioning, and scrolling; pixel-only graphics are not decoded back into characters. String controls support comma (6), backspace (8), clear (12), enter (13), ink/paper/flash/bright/inverse/over (16–21), AT (22), and TAB (23). `INK/PAPER 8` preserve the destination cell color and 9 mean contrast in PRINT; CLS/RUN retain the last permanent color behind a transparent selector. The initial colors are black ink on white paper; colors 10–15 are a ZX Fusion extension. `PRINT #0` through `PRINT #3` use the console; `PRINT #4` through `PRINT #15` use VFS-backed channels. `LPRINT` appends to `/VAR/PRINTER.TXT`; `scripts/zxprint_pdf.py` converts the spool to a PDF on the host. Runtime strings retain embedded NUL bytes through `CHR$`, `LEN`, `CODE`, concatenation, comparisons, slices, `READ`, and ZXDA array save/load/verify. `USR "A"` through `USR "U"` address the safe UDG area, and `POKE` defines the 8×8 glyphs referenced by `"\a"` through `"\u"`. |
| Expressions | Up-to-15-character numeric and `$` string names, string concatenation/slicing, unary signs, arithmetic, integer and positive-base fractional `^`, decimal and `BIN` integer literals, decimal literals with `E` exponents, left-to-right chained comparisons, numeric `AND`/`OR`/`NOT`, string `AND`; `ABS`, `INT`, `SGN`, `SQR`, `SIN`, `COS`, `TAN`, `ASN`, `ACS`, `ATN`, `EXP`, `LN`, `PI`, `RND`, `LEN`, `CODE`, `VAL`, `VAL$`, `CHR$`, `STR$`, `INKEY$`, numeric `DEF FN` | `BIN` accepts a non-negative 16-bit binary integer up to 65535, with or without a separating space after `BIN`. Trigonometric angles are radians. The expression parser retains a five-byte Spectrum FP value alongside its Q16.16 compatibility projection; fractional power, SQR, ASN and ACS now execute the ROM operation sequence using raw FP operations. Seven independent ZX48 ROM display vectors for SQR, ASN, ACS and POWER are checked from tests/data/zx48-special-rom-display.txt; byte-exact result snapshots and broad evaluator parity coverage remain outstanding. Fractional powers of negative bases are rejected. `VAL$` evaluates a string expression held in a string value. `IN` reads active-low Spectrum keyboard matrix rows on even ports (PC Shift and Ctrl map to CAPS and SYMBOL SHIFT); Kempston joystick port `31` and its aliases return active-high right/left/down/up/fire bits from PC arrow or keypad directions and Space/Right Ctrl; other odd ports return 255. The idle EAR bit is approximated as low. `INKEY$` is non-blocking; when several keys are held it returns the first printable key in stable keyboard scan-code order. Enter, Tab, and Backspace preserve their control-character codes; other non-printing platform keys are ignored. PC arrow keys map to Spectrum cursor-key digits (`5`–`8`). The shared port decoder models keyboard matrix ghosting for simultaneous keys, including CAPS SHIFT + B + V appearing as Space. Host-key rollover and `INKEY$` scan timing remain approximate. Host Backspace is translated to the Spectrum ROM DELETE chord (CAPS SHIFT+0), so editing in real ROM BASIC works without a separate PC-specific key. 64 variable names; Q16.16 fixed-point has less range/precision than Spectrum's 5-byte floating point. RND uses the canonical 16-bit Spectrum sequence; DEF FN uses single-letter parameters and supports 8 nested calls |
| Arrays | `DIM` and numeric arrays up to 4 dimensions; fixed-length string arrays, row/character/slice references; scalar and array targets in `LET`, `INPUT`, `READ` | Zero-based Spectrum bounds; up to 1600 total elements per array; fixed strings are limited to 63 characters |

## Remaining compatibility work

1. The binary string block is complete for runtime values: `CHR$(0)`, `LEN`,
   `CODE`, concatenation, comparisons, scalar slices, fixed-string arrays,
   `READ`/`INPUT`, and ZXDA `SAVE`/`LOAD`/`VERIFY` preserve explicit lengths
   and embedded NUL bytes. Remaining work in this area is limited to additional
   font and system-variable compatibility. `FRAMES` (23672-23674) is writable
   through `POKE` and remains stable for subsequent `PEEK`; `POKE 23624` updates
   the border color. `FLAGS` (23613), `TV_FLAG` (23692), `MASK_P` (23694), and
   `P_FLAG` (23695) are also readable and writable; `CHARS` (23606/23607)
   reports the standard ROM-font pointer. Other Spectrum system variables
   remain mapped only where documented.
   Tokenized UDG A-U codes,
   the 16 2x2 block-graphics codes, `£` (0x60), and `©` (0x7F) map to the
   corresponding Spectrum-style glyphs in the console and graphics text
   surfaces.
2. Exact Spectrum keyboard matrix / rollover behavior for `INKEY$`, and
   remaining `GOSUB`/`RETURN` edge cases. Ctrl+C interrupts a running program; `CONTINUE` resumes
   at the interrupted statement.
3. Full Spectrum floating-point range and precision, plus exact Spectrum math
   rounding. The ZXDA storage boundary is complete: numeric arrays use the
   Spectrum five-byte representation (format version 3) on SAVE/LOAD/VERIFY,
   while readers retain ZXDA v1/v2 support; integer, fractional and canonical
   encodings have host regressions. Scalar `+`, `-`, `*` and `/` now call
   byte-level `zx48_fp` operations. Decimal literals build a raw five-byte
   value directly, and raw values pass through unary, parentheses and
   arithmetic chains; scalar/array storage, `INPUT`, FOR/NEXT control frames
   and defined-function arguments use one `basic_number` carrying both raw FP
   and the Q16.16 projection. Numeric array elements keep five-byte values
   through expression reads, `LET`/`READ`/`INPUT`, TAP import and ZXDA v3
   SAVE/LOAD/VERIFY. Integer `^` powers use raw five-byte MUL/DIV or
   `EXP(Y*LN(X))`; `SQR`, `ASN` and `ACS` follow their ROM calculator
   sequences. Numeric parser comparisons now compare the exact five-byte
   operands, and raw results from
   `SIN`/`COS`/`TAN`/`ATN`/`LN`/`EXP` survive into chained arithmetic.
   Decimal literals follow the disassembled `DEC_TO_FP` digit sequence,
   including per-digit fractional operations and E-format power scaling; `0.1`
   matches the saved ROM `1/10` five-byte result. A 36-case raw ROM DEC_TO_FP
   matrix for integers, fractions, E literals, rounding, short-integer
   transition and boundary exponents is stored in
   `tests/data/zx48-dec-to-fp-rom.txt` and checked by `make test-basic-numeric`;
   the DIV-dependent `1E-20` case remains in the open DIV rounding item.
   Exact Spectrum
   numeric comparisons now use the rounded operands, and `ABS`, `INT`, `SGN`,
   `SQR` return rounded results. `LN`/`EXP` and trigonometric functions now
   have round-trip and boundary regressions, and their series sums are
   quantized at each iteration; the sin/cos, ln and exp series use 12, 16 and
   32 terms respectively. `SIN/COS/TAN` reduce arguments by quadrant before
   evaluating the series, with regression coverage at `0`, `PI/2`, `PI` and
   `-PI/2`. Reference tables check the canonical points `SIN(PI/6)`,
   `COS(PI/3)`, `LN(2)`, `EXP(1)` and `ATN(1)`, plus small/medium/large
   arguments (`SIN(0.1)`, `SIN(2)`, `LN(0.5)`, `LN(10)`, `EXP(-1)`,
   `EXP(2)` and `ATN(0.5)`). Domain and boundary regressions cover `LN(0)`,
   negative `LN`, out-of-range `ASN/ACS`, the tangent pole at `PI/2`, and a
   large `ATN` argument. Integer sign boundaries, reciprocal round-trips, and
   mantissa-carry renormalization at exponent boundaries are also covered.
   Canonical byte vectors for zero, ±1, 0.5, and 2.0 are checked directly
   against the Spectrum 5-byte representation. The packing/round-trip
   sub-stage is complete; ROM-identical intermediate arithmetic remains a
   separate task. A fresh host regression on 2026-12-27 passed all current
   numeric vectors (`build/rom-math/basic-numeric.log`, ROM reference hash
   `d55daa439b673b0e3f5897f99ac37ecb45f974d1862b4dadb85dec34af99cb42`).
   This validates the current approximation and domain checks, but does not
   claim bit-for-bit identity with the ROM. `EXP` now uses the ROM-style
   five-byte `1/LN(2)` multiplication before `INT`, then integer/fraction
   range reduction before its series and binary exponent scaling. `EXP` now
   evaluates the fractional `2^W` part with `Z=2*W-1` through the connected
   quantized Chebyshev recurrence. `LN` now
   normalizes the mantissa to `[0.5,1)`, applies the ROM-style lower branch
   adjustment around `0.8`, and evaluates `Z=2.5*X'-3` through the connected
   quantized Chebyshev recurrence. Chained-function regressions also check `SIN²+COS²`,
   and now exercise the `EXP` reduction endpoints (`W=0`, `W≈±1`) and the
   `LN` branch boundaries around `0.8` and `1.6`.
   `SIN/COS` now explicitly use the normalized argument `W=X/(PI/2)`, and
   `ATN` switches to reciprocal reduction at the `|X|=1` boundary. `ATN`'s
   inner approximation now uses a quantized Chebyshev recurrence matching the
   ROM series-generator structure; `SIN/COS` use the same recurrence with the
   ROM sine-ratio coefficient table.
   The Spectrum float adapter follows the ROM binary-fraction convention
   (mantissa divided by 2^32, exponent bias 128).  The compact coefficient
   streams from the bundled 48.ROM are reproducibly expanded by
   `scripts/decode-zx48-rom-coefficients.py` and recorded in
   `tests/data/zx48-rom-coefficients.json`; the active series now consumes the
   expanded five-byte literals and rounds each recurrence step through the
   Spectrum adapter. The legacy external value API still includes Q16.16
   projections, while parser arithmetic and transcendental results retain raw
   bytes. `TAN·COS`, both `LN/EXP` inverse directions, and the odd symmetry of
   `ATN` are covered.
   A real 48.ROM oracle run is now captured by the direct, non-audio
   `ROMMATH.TAP` fixture; values and the screenshot live under
   `build/rom-math/autooracle/`, and the quantized vectors are checked by
   `tests/basic-numeric.c` with zero tolerance. The ROM trace format records
   `PC`, `SP`, `STKEND`, 64 stack bytes, and raw `E-PPC` context (`E-PPC=0x5C49`,
   `STKEND=0x5C65`); captured traces are checked by
   `scripts/compare-zx48-math-trace.py`. The strict phase aligner matches all
   saved checkpoints for one representative input per function; this does not
   claim exhaustive equivalence for every possible input. The host evaluator
   emits `build/basic-math-steps.trace` with explicit `range-reduction`,
   `series`, and `exponent-scaling` checkpoints; the structural validator
   `scripts/validate-basic-math-steps.py` requires all six functions and
   canonical five-byte values. Per-function ROM sessions
   can be generated with `python3 scripts/run-zx48-rom-math-oracle-vm.py --function SIN|COS|TAN|ATN|LN|EXP`;
   their operation marker comes from the session name, never from a BASIC
   `POKE`. Six per-function fixtures are stored under `tests/data/` and are
   checked by `make test-basic-math-alignment`.

Hardware-specific commands such as `OUT`, numeric machine-code `USR`,
`FORMAT`, and screen `COPY` still need ZX Fusion equivalents rather than direct
reuse of Spectrum hardware addresses. `OPEN#`, `CLOSE#`, `PRINT#`, and
`INPUT#` now use VFS-backed descriptors for channels 4--15.
`CAT` lists the current VFS directory and `MOVE "source" TO "destination"`
moves a VFS file. `ERASE` removes files through FAT16 and refuses changes to the
read-only VDisk. `COPY` currently does nothing.
SPACE10.TAP imports its ten numbered lines, initializes its private RAM and
enters its game loop in the host integration test. This is not yet a claim of
full game compatibility: the source eventually reads undefined `G$` in its
line 3 on the idle-keyboard path, and ROM/font redirection through
Spectrum system variables is not emulated. As a reference check, Fuse 1.9.1
in 48K mode also loads this exact TAP and, after `GO TO 1`, displays part of
the game before stopping with `2 Variable not found, 3:7`. This means the
original tape is not a suitable end-to-end pass/fail target without further
analysis of its startup and saved variables. Keyboard matrix behavior follows
the [48K Spectrum port reference](https://worldofspectrum.org/faq/reference/48kreference.htm).
For the remaining numeric phase work we also consult the annotated 48K ROM
disassembly: it identifies `L3449` as the shared Chebyshev series generator,
`L36C4`/`L3713` as EXP/LN, `L37B5` as the SIN entry and `L37E2` as ATN. The
source-derived discrepancies and proposed checks are recorded in
[`docs/ROM_DISASSEMBLY_NOTES.md`](ROM_DISASSEMBLY_NOTES.md). The bundled
`48.ROM` bytes remain the compatibility oracle.
