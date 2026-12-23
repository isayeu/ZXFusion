# Vendored OGG Vorbis decoder

This directory contains the Xiph.Org **Tremor** fixed-point Vorbis decoder
(`libvorbisidec`) and the Ogg framing/bitreader pieces of **libogg** used by
ZX Fusion's PLAYWAV application.

## Pinned sources

- Tremor: commit `820fb3237ea81af44c9cc468c8b4e20128e3e5ad`
  (`https://gitlab.xiph.org/xiph/tremor.git`)
- libogg: commit `06a5e0262cdc28aa4ae6797627a783b5010440f0`
  (`https://github.com/xiph/ogg.git`)

## License

Both projects are distributed under the BSD-style Xiph.Org license. The
original license texts are kept in `COPYING` (Tremor) and `COPYING.libogg`
(libogg). The decoder is integer-only and does not require a math library.

## Freestanding integration

The upstream files are compiled with ZX Fusion's freestanding user-space
flags. Minimal C-library declarations and implementations needed by the
vendored code live in `compat/` and `ogg_runtime.c`; `ogg_decode.c` provides
the streaming API used by `src/user/playwav.c`. The two utility headers
`ivorbisfile.h` and `ivorbiscodec.h` are the upstream public API headers.
