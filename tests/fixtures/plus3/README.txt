HELLO.DSK is the `hello.dsk` test fixture from
https://github.com/ha1tch/plus3, commit
b7eeb82ecd492e9a7ceb9a21a0a239862a8d5c13, renamed for the 8.3 VFS path.
The upstream project describes it as a disk written by a physical
ZX Spectrum +3; it contains ALOUETTE.BAS and HELLO.BAS. The image's creator
field names "ZenZX". plus3 and ZenZX are distributed under the Apache
License 2.0, whose text is in the adjacent LICENSE file.

The image is not stored in the core repository. Place it in the optional
external corpus at `external/plus3/HELLO.DSK`; see `external/README.md`.

The fixture is used by tests/zx48-fdc.c and scripts/test-zx48-fdc-vm.py to
verify uPD765 sector reads and writes, FORMAT TRACK, the +3 ROM FDC probe,
+3DOS program loading, saving a copy, formatting the image and persisting the
+modified disk image.
