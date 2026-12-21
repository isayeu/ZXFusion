# Z80 CPU core provenance

The `z80.c` and `z80.h` files were imported from
[`superzazu/z80`](https://github.com/superzazu/z80), commit
`d64fe10a2274e5e40019b1086bf7d8990cbc5f23`, copyright Nicolas
Allemand. They are distributed under the MIT license in [`LICENSE`](LICENSE).

ZX Fusion changes the I/O callbacks to pass the full 16-bit Z80 port address,
needed for Spectrum keyboard row selection, and excludes host `stdio` debug
calls in the freestanding guest build. It also adds a one-shot INT pulse API
and an optional live INT callback for the Spectrum ULA, corrects the
instruction delay after `EI`, and accounts for IM0 interrupt acknowledge
without double-counting the supplied instruction's cycles or R increment. The
original source is not from Fuse.
