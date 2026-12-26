# +3DOS test disk license

`external/plus3/HELLO.DSK` is the `hello.dsk` test fixture from
[ha1tch/plus3](https://github.com/ha1tch/plus3) at commit
`b7eeb82ecd492e9a7ceb9a21a0a239862a8d5c13`, renamed to an 8.3 path. The
upstream repository describes it as a disk written by a physical ZX Spectrum
+3 and ships it with `ALOUETTE.BAS` and `HELLO.BAS`. Its creator field names
"ZenZX". Both projects are Apache-2.0 licensed; the full license is kept in
[`tests/fixtures/plus3/LICENSE`](../tests/fixtures/plus3/LICENSE).

The image is not part of the core repository; it is expected in the optional
external corpus at `external/plus3/HELLO.DSK`. It is used by the FDC host test
and the +3 ROM VM test as a
license-cleared, known-good +3DOS disk; the VM test also saves `COPY.BAS` and
checks that the modified image is persisted, then formats another copy and
checks the 0xE5 fill. It is not part of the emulated ROM set.
