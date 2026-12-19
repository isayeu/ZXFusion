# ZX Spectrum ROM images

ZX Fusion includes these original Spectrum ROM images in `vdisk/` for use with
its ZX48 emulator. They are **not licensed under ZX Fusion's MIT License** or
under Fuse's GPL. Amstrad retains the copyright in the original ROM code.

| File in ZX Fusion | Source in Fuse 1.9.1 | Size | SHA-256 |
| --- | --- | ---: | --- |
| `vdisk/48.ROM` | `roms/48.rom` | 16,384 bytes | `d55daa439b673b0e3f5897f99ac37ecb45f974d1862b4dadb85dec34af99cb42` |
| `vdisk/128.ROM` | `roms/128-0.rom` followed by `roms/128-1.rom`, without changing either bank | 32,768 bytes | `c1ff621d7910105d4ee45c31e9fd8fd0d79a545c78b66c69a562ee1ffbae8d72` |
| `vdisk/PLUS2.ROM` | `roms/plus2-0.rom` followed by `roms/plus2-1.rom`, without changing either bank | 32,768 bytes | `dae0690d8b433ea22b76b62520341f784071dbde0d02f50af0e3fd20fc6bca4a` |

Source: the unmodified ROM files in the [Fuse 1.9.1 source archive](https://sourceforge.net/projects/fuse-emulator/files/fuse/1.9.1/), also available in the installed Fuse ROM package. The 128K and +2 images are byte-for-byte concatenations of their two 16 KiB banks so ZX48 can load each as one file. The copyright messages inside the ROMs have not been altered.

The source bank hashes are `3ba308f23b9471d13d9ba30c23030059a9ce5d4b317b85b86274b132651d1425` for `128-0.rom`, `8d93c3342321e9d1e51d60afcd7d15f6a7afd978c231b43435a7c0757c60b9a3` for `128-1.rom`, `51dc881d1d3e8242972390224e7cfd8650987d9a620e086aca9dfdf6988fcbf1` for `plus2-0.rom`, and `ae6d95f1e6d16c3d1c947b77e6087952f3204b7930c6cadae3769289a1f5a1b9` for `plus2-1.rom` (SHA-256).

In his [31 August 1999 statement for Amstrad](https://groups.google.com/g/comp.sys.amstrad.8bit/c/HtpBU2Bzv_U/m/HhNDSU3MksAJ), Cliff Lawson permitted emulator authors to distribute Spectrum ROM images while preserving the copyright messages. Amstrad requested an acknowledgement that it permits redistribution but retains copyright, and said that no charge may be made for the ROM code itself. Fuse records the applicable terms for these source files in its [ROM copyright notice](https://github.com/fuse-emulator/fuse/blob/master/roms/README.copyright), including its restriction on embedding ROMs in hardware.

This permission is specific to the original Spectrum ROMs and their use with emulators. It is not a general free software license. Redistribution of ZX Fusion's own MIT-licensed code does not transfer MIT rights to these ROM files. Keep this notice with any copy of the bundled ROMs.
