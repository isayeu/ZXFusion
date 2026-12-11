# ZX Fusion BASIC compatibility

This matrix tracks the ZX Fusion BASIC against the 48K Sinclair ZX Spectrum
manual, especially Appendix C. “Implemented” means available in the interpreter;
it does not imply full Sinclair syntax or timing compatibility.

Reference: [Sinclair ZX Spectrum BASIC Programming, Appendix C](https://www.worldofspectrum.net/ZXBasicManual/zxmanappc.html)

## Implemented

| Area | Current support | Limits |
| --- | --- | --- |
| Program editing | Numbered lines, replacement/deletion, `LIST [line]`, `NEW` | 320 lines; 575 characters per line; 1024 expanded execution statements |
| Execution | Colon-separated `LET`, `PRINT`, `INPUT`, `IF ... THEN`, `GOTO`/`GO TO`, `GOSUB`/`GO SUB`, `RETURN`, `FOR`, `NEXT`, `STOP`, `CONTINUE`, `PAUSE`, `BEEP`, `RANDOMIZE`, `REM`, `END`, `RUN` | GOSUB targets may be expressions; `COPY` is accepted as a no-op because ZX Fusion has no printer. BEEP uses the PC speaker; duration is quantized to 10 ms PIT ticks. PAUSE timing is PIT-based, not cycle-identical to Spectrum |
| Data and files | `DATA`, numeric/string `READ`, `RESTORE [line]`, `LOAD`, `SAVE` | BASIC source files up to 32 KiB; the filesystem replaces cassette behavior |
| Graphics | `BORDER`, `CLS`, `INK`, `PAPER`, `OVER`, `FLASH`, `PLOT`, `DRAW`, `CIRCLE`, `POINT(x,y)`, `PRINT AT row,column` | `PRINT AT` renders on the ZX 32×24 character grid; FLASH swaps ink/paper during key polling; BRIGHT, INVERSE, TAB and native UDG definitions are not implemented |
| Expressions | Up-to-15-character numeric and `$` string names, string concatenation/slicing, unary signs, arithmetic, integer `^`, comparisons, `AND`, `OR`, `NOT`; `ABS`, `INT`, `SGN`, `SQR`, `RND`, `LEN`, `CODE`, `VAL`, `CHR$`, `STR$`, `INKEY$`, numeric `DEF FN` | `INKEY$` reports the currently held printable key so sequential key tests see the same press; special-key strings are not implemented. 64 variable names; Q16.16 fixed-point has less range/precision than Spectrum's 5-byte floating point. RND uses the canonical 16-bit Spectrum sequence; DEF FN uses single-letter parameters and supports 8 nested calls |
| Arrays | `DIM` and numeric arrays up to 4 dimensions; fixed-length string arrays, row/character/slice references; scalar and array targets in `LET`, `INPUT`, `READ` | Zero-based Spectrum bounds; up to 1600 total elements per array; fixed strings are limited to 63 characters |

## Remaining compatibility work

1. Native UDG character definitions and exact decoding of Spectrum character
   tokens. Some imported BASIC listings use custom-glyph markers that currently
   become readable ASCII stand-ins rather than their original glyphs.
2. Exact Spectrum `PRINT` spacing/newline behavior, `BRIGHT`, `INVERSE`, and
   `TAB`.
3. Full `INKEY$` control-key semantics and remaining `GOSUB`/`RETURN` edge
   cases. Ctrl+C interrupts a running program; `CONTINUE` resumes
   at the interrupted statement.
4. Full Spectrum floating-point range and precision, trigonometric functions,
   `PI`, and negative exponents.

Hardware-specific commands such as `PEEK`, `POKE`, `IN`, `OUT`, `USR`,
`LOAD/SAVE CODE`, `SCREEN$`, `CAT`, `OPEN#`, `CLOSE#`, `ERASE`, `FORMAT`,
`MOVE`, `VERIFY`, `LPRINT`, and `LLIST` need ZX Fusion equivalents rather than
direct reuse of Spectrum hardware addresses. `COPY` currently does nothing.
