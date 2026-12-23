Z80DEMO.PPM is the normalized 256x192 RGB golden frame for the project-owned
Z80DEMO.TAP, Z80DEMO.SNA, Z80DEMO.Z80 and Z80V3.Z80 fixtures.

The test waits for the demo's red border, samples the Spectrum display area
from a QEMU screendump and compares it with this file:

    python3 scripts/test-zx48-golden-vm.py

To refresh it after a reviewed rendering change, run:

    python3 scripts/test-zx48-golden-vm.py --update-golden

The update is rejected unless all four formats produce the same screen.
