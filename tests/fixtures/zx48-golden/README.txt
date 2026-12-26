Z80DEMO.PPM is the normalized 256x192 RGB golden frame for the project-owned
Z80DEMO.TAP, Z80DEMO.SNA, Z80DEMO.Z80 and Z80V3.Z80 fixtures.

Only Z80DEMO.PPM is part of the core repository. The frames listed below
belong to the optional external corpus and are expected under
`external/golden/` (see `external/README.md`). Tests print `SKIP:` when the
required frames are absent.

ROM48.PPM, ROM128.PPM, ROMPLUS2.PPM and ROMPLUS3.PPM are normalized 256x192
boot screens for the optional external 48.ROM, 128.ROM, PLUS2.ROM and PLUS3.ROM
images.
The +3 paging diagnostic is checked by a separate VM test:
`python3 scripts/test-zx48-plus3-vm.py`.

ZXDINO_WAIT.PPM, ZXDINO_DEMO.PPM and ZXDINO_OVER.PPM are normalized 256x192
reference frames for the MIT-licensed external ZXDINO.Z80 game. Its clouds animate and
the HUD changes, so the VM test compares only the stable message rows from
these frames (x=64..191, y=64..87). The test checks the title ("START - ANY
KEY"), the self-playing DEMO, GAME OVER, the automatic DEMO restart and
non-silent PC-speaker audio:

    python3 scripts/test-zx48-zxdino-vm.py

ZXSNAKE_MENU.PPM and ZXSNAKE_OVER.PPM are other normalized 256x192 reference
frames and belong to the MIT TAP game `ZXSNAKE.TAP` in the external corpus. The test compares the
whole menu frame and only the non-flashing "PRESS ANY KEY" row of the GAME OVER
screen, because "GAME OVER!" uses the Spectrum flash attribute:

    python3 scripts/test-zx48-zxsnake-vm.py

The test waits for the demo's red border, samples the Spectrum display area
from a QEMU screendump and compares it with this file:

    python3 scripts/test-zx48-golden-vm.py

To refresh it after a reviewed rendering change, run:

    python3 scripts/test-zx48-golden-vm.py --update-golden

The update is rejected unless all four formats produce the same screen.

The four ROM boot screens are checked independently:

    python3 scripts/test-zx48-rom-vm.py
    python3 scripts/test-zx48-rom-vm.py --update-golden

FDCHELLO.PPM, FDCSAVE.PPM, FDCPROMPT.PPM and FDCFORMAT.PPM are normalized
+3 BASIC screens from the uPD765A FDC test. FDCHELLO is the 0 OK result of
LOAD "A:HELLO.BAS" from the optional external HELLO.DSK; FDCSAVE is the 0 OK
result after SAVE "A:COPY.BAS"; FDCPROMPT is the "Disk is already formatted"
prompt of FORMAT "A:"; FDCFORMAT is the 0 OK result after formatting. The test
also extracts the rewritten /HOME disk images after ZX48 exits and checks for
the new COPY.BAS directory entry, then for the cleared names and 0xE5 fill of
the formatted image:

    python3 scripts/test-zx48-fdc-vm.py
    python3 scripts/test-zx48-fdc-vm.py --update-golden
