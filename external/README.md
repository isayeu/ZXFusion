# Optional external ZX Spectrum corpus

This directory contains an optional local collection of third-party ZX Spectrum
assets used by the ZX48 compatibility tests. It is deliberately excluded from
the MIT-licensed core repository. The files are not required to build or boot
ZX Fusion; they are needed only for the tests and manual checks that exercise
original ROMs, commercial-style game content, +3 disk images and reference
captures.

The core repository keeps project-owned fixtures, generated diagnostics and
test programs in `vdisk/`. This external corpus is overlaid as follows:

- `external/vdisk/` is merged into the read-only `/MNT/VDISK` snapshot by
  `scripts/run-qemu.sh` when the default `vdisk/` directory is used.
- `external/golden/` contains golden frames for tests that compare screens
  produced by external ROMs, games or +3 disk images.
- `external/plus3/HELLO.DSK` is the Apache-2.0 +3DOS test disk used by the FDC
  tests.

Set `ZXFUSION_CORPUS_DIR` to use a different corpus root. Tests that depend on
missing files print `SKIP:` and exit successfully instead of failing.

## Runtime files in `external/vdisk/`

### Spectrum ROMs

Place the original `48.ROM`, `128.ROM`, `PLUS2.ROM` and `PLUS3.ROM` images
here. Their copyright status, sources and hashes are documented in
[`docs/ROM_LICENSE.md`](../docs/ROM_LICENSE.md). They are not MIT-licensed.

### Games and third-party fixtures

- `ZXDINO.Z80` — MIT-licensed ZX Dino snapshot. Source and license:
  [`docs/ZXDINO_LICENSE.md`](../docs/ZXDINO_LICENSE.md).
- `ZXSNAKE.TAP` — MIT-licensed zxSnake TAP. Source and license:
  [`docs/ZXSNAKE_LICENSE.md`](../docs/ZXSNAKE_LICENSE.md).
- `ZXDIAG.TAP` — ZX Spectrum Diagnostics, LGPL-3.0-or-later. Upstream:
  <https://github.com/marinus-lab/zx-diagnostics>.
- `ZQLOAD48.TAP`, `ZQLOAD128.TAP` — ZQloader images by Daan Scherft, MIT.
  Upstream: <https://github.com/oxidaan/zqloader>.
- `PCMTEST.WAV` — CC0 1.0 audio sample from
  <https://commons.wikimedia.org/wiki/File:Sample2.wav>.
- `SNAKE10.TAP`, `SPACE10.TAP`, `ZZZNAKE.TAP` — free BASIC 10Liner fixtures
  with terms on their respective source pages:
  <https://bunsen.itch.io/snake-by-mcphail>,
  <https://bunsen.itch.io/space-by-ignacobo> and
  <https://bunsen.itch.io/zzznake-sinclair-zx-spectrum-by-azimov>.

### Local fixtures without a redistribution license

These files are kept outside the core repository because their redistribution
terms are not documented:

- `RTYPE.TAP` — local R-Type compatibility fixture. See
  [`docs/RTYPE_VM_CHECK.md`](../docs/RTYPE_VM_CHECK.md).
- `ACDC_Variations.stc` — local third-party Sound Tracker module.
- `3DGOLF.BAS`, `ogg.ogg`, `snake.bas` — legacy local fixtures with no
  documented provenance in the core repository.

Do not publish these files or derived captures without confirming the rights.

## Golden frames in `external/golden/`

The core tree keeps only project-owned golden frames (currently
`tests/fixtures/zx48-golden/Z80DEMO.PPM`). The following external golden
frames are expected here:

- `ROM48.PPM`, `ROM128.PPM`, `ROMPLUS2.PPM`, `ROMPLUS3.PPM` — boot screens of
  the external ROMs.
- `ZXDINO_WAIT.PPM`, `ZXDINO_DEMO.PPM`, `ZXDINO_OVER.PPM` — ZX Dino states.
- `ZXSNAKE_MENU.PPM`, `ZXSNAKE_OVER.PPM` — zxSnake states.
- `FDCHELLO.PPM`, `FDCSAVE.PPM`, `FDCPROMPT.PPM`, `FDCFORMAT.PPM` — +3 FDC
  screens.

`test-zx48-rom-vm.py --update-golden` and
`test-zx48-fdc-vm.py --update-golden` can regenerate their own frames into this
directory when the required ROMs and `HELLO.DSK` are present. The ZX Dino and
zxSnake frames are fixed reference captures; copy them from an existing
corpus.

## The +3 disk

Place `HELLO.DSK` in `external/plus3/`. It is the Apache-2.0 fixture described
in [`docs/PLUS3_DISK_LICENSE.md`](../docs/PLUS3_DISK_LICENSE.md); the license
text remains in `tests/fixtures/plus3/LICENSE`.

## Tests that use the external corpus

VM tests print `SKIP:` when a required file is absent:

- `test-zx48-rom-vm.py`
- `test-zx48-golden-vm.py`
- `test-zx48-zxdino-vm.py`
- `test-zx48-zxsnake-vm.py`
- `test-zx48-fdc-vm.py`
- `test-zx48-16k-vm.py`
- `test-zx48-pulse-vm.py`
- `test-zx48-plus3-snapshot-vm.py`

Host targets `make test-basic-snake`, `make test-basic-space`,
`make test-zx48-fdc`, `make test-zx48-pulse-rom` and
`make test-zx48-tap-stream` use the same corpus and print `SKIP:` when their
inputs are missing.
