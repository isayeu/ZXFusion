# ZX Fusion BASIC compatibility

This matrix tracks the ZX Fusion BASIC against the 48K Sinclair ZX Spectrum
manual, especially Appendix C. “Implemented” means available in the interpreter;
it does not imply full Sinclair syntax or timing compatibility.

Reference: [Sinclair ZX Spectrum BASIC Programming, Appendix C](https://www.worldofspectrum.net/ZXBasicManual/zxmanappc.html)

## Implemented

| Area | Current support | Limits |
| --- | --- | --- |
| Program editing | Numbered lines, replacement/deletion, `LIST`/`LLIST [line]`, `NEW` | 320 lines; 575 characters per line; 1024 expanded execution statements |
| Execution | Colon-separated `LET`, `PRINT`/`LPRINT`, `INPUT`, `IF ... THEN`, `GOTO`/`GO TO`, `GOSUB`/`GO SUB`, indexed `ON ... GOTO`/`ON ... GOSUB`, `RETURN`, `FOR`, `NEXT`, `STOP`, `CONTINUE`, `PAUSE`, `BEEP`, `RANDOMIZE`, `ERASE`, `REM`, `END`, `RUN`, restricted `PEEK`/`POKE` | `RUN [line]` clears variables and starts at the selected line, including when used inside a running program. GOTO and GOSUB targets accept numeric expressions (rounded to the nearest line number); missing exact line numbers continue at the next existing line. As a ZX Fusion extension, `IF condition THEN` also accepts a numeric line-target expression. `ON` uses one-based branch selection; selector values outside the target list continue at the following statement. RETURN restores the caller's active FOR-loop depth so loops opened only inside a subroutine do not leak into its caller. `PEEK` reads Spectrum bitmap bytes (16384–22527), UDG bitmaps, tracked attribute bytes, `FRAMES` at 23672–23674 (approximated by the 50 Hz system clock), and `ATTR_P` at 23693; bitmap reads use the kernel's live display buffer without switching video modes. Unsupported hardware memory addresses raise an illegal-argument error. `POKE` writes only to the 21 safe UDG character bitmaps, not arbitrary memory. `COPY` is accepted as a no-op because ZX Fusion has no printer. BEEP uses the PC speaker; duration is quantized to 10 ms PIT ticks. PAUSE timing is PIT-based, not cycle-identical to Spectrum |
| Data and files | `DATA`, numeric/string `READ`, `RESTORE [line]`, `LOAD`, `SAVE` | `LOAD` accepts numbered text BASIC, raw tokenized Spectrum program blocks, and BASIC programs in standard `.TAP` header/data pairs with verified XOR checksums; for a Spectrum header it imports the declared BASIC program area and skips saved variables. The filesystem replaces cassette behavior. Spectrum tape headers and machine-code/array blocks are not imported. Binary NUL strings are not imported. |
| Graphics and printing | `BORDER`, `CLS`, `INK`, `PAPER`, `BRIGHT`, `INVERSE`, `OVER`, `FLASH`, `PLOT`, `DRAW`, `CIRCLE`, `POINT(x,y)`, `ATTR(row,column)`, `SCREEN$(row,column)`, `PRINT AT row,column`, UDG characters, 16 mosaic characters | Screen `PRINT` keeps a 32×24 cursor across statements; supports comma zones, semicolon joining, apostrophe line breaks, trailing-separator behavior, `TAB`, empty items, Spectrum numeric spacing, and inline/persistent print attributes. `ATTR` returns the tracked Spectrum attribute byte (INK, PAPER, BRIGHT, FLASH) for a character cell; attributes are tracked for BASIC output and are not read back from arbitrary pixels. `PRINT AT` stays in the current display mode: high-resolution console by default, ZX bitmap text grid after a graphics command. `SCREEN$` uses zero-based coordinates and reads BASIC's tracked character cells, following its clear, cursor positioning, and scrolling; pixel-only graphics are not decoded back into characters. String controls support comma (6), backspace (8), clear (12), enter (13), ink/paper/flash/bright/inverse/over (16–21), AT (22), and TAB (23). `INK/PAPER 8` mean transparent and 9 mean contrast in PRINT; colors 10–15 are a ZX Fusion extension. `PRINT #0` through `PRINT #3` and `LPRINT` are accepted and share the active console because ZX Fusion has no separate Spectrum channels or printer; dynamically opened streams are not implemented. Strings cannot contain NUL bytes with the current representation. `USR "A"` through `USR "U"` address the safe UDG area, and `POKE` defines the 8×8 glyphs referenced by `"\a"` through `"\u"`. |
| Expressions | Up-to-15-character numeric and `$` string names, string concatenation/slicing, unary signs, arithmetic, integer and positive-base fractional `^`, decimal and `BIN` integer literals, decimal literals with `E` exponents, comparisons, `AND`, `OR`, `NOT`; `ABS`, `INT`, `SGN`, `SQR`, `SIN`, `COS`, `TAN`, `ASN`, `ACS`, `ATN`, `EXP`, `LN`, `PI`, `RND`, `LEN`, `CODE`, `VAL`, `VAL$`, `CHR$`, `STR$`, `INKEY$`, numeric `DEF FN` | `BIN` accepts a non-negative 16-bit binary integer up to 65535, with or without a separating space after `BIN`. Trigonometric angles are radians; math uses Q16.16 approximations, so fractional powers inherit the precision limits of `LN`/`EXP`. Fractional powers of negative bases are rejected. `VAL$` evaluates a string expression held in a string value. `INKEY$` is non-blocking and returns a key only when exactly one non-modifier key is held; multiple keys produce an empty string. Enter, Tab, and Backspace preserve their control-character codes; other non-printing platform keys are ignored. PC arrow keys map to Spectrum cursor-key digits (`5`–`8`). 64 variable names; Q16.16 fixed-point has less range/precision than Spectrum's 5-byte floating point. RND uses the canonical 16-bit Spectrum sequence; DEF FN uses single-letter parameters and supports 8 nested calls |
| Arrays | `DIM` and numeric arrays up to 4 dimensions; fixed-length string arrays, row/character/slice references; scalar and array targets in `LET`, `INPUT`, `READ` | Zero-based Spectrum bounds; up to 1600 total elements per array; fixed strings are limited to 63 characters |

## Remaining compatibility work

1. Full Spectrum character compatibility and binary string bytes (the current
   C-string representation cannot carry NUL). Tokenized UDG A-U codes map to
   the corresponding glyph slots, and the 16 2x2 block-graphics codes render
   as Spectrum-style mosaics in the console and graphics text surfaces.
2. Exact Spectrum keyboard matrix / rollover behavior for `INKEY$`, and
   remaining `GOSUB`/`RETURN` edge cases. Ctrl+C interrupts a running program; `CONTINUE` resumes
   at the interrupted statement.
3. Full Spectrum floating-point range and precision, plus exact Spectrum math
   rounding.

Hardware-specific commands such as unsupported `PEEK` addresses, `IN`, `OUT`, numeric machine-code `USR`,
`LOAD/SAVE CODE`, `CAT`, `OPEN#`, `CLOSE#`, `FORMAT`, and
`MOVE` still need ZX Fusion equivalents rather than direct reuse of Spectrum
hardware addresses. `ERASE` removes files through FAT16 and refuses changes
to the read-only VDisk. `COPY` currently does nothing.
