# ZX Dino license

`external/vdisk/ZXDINO.Z80` is the compiled ZX Spectrum 48K snapshot of **ZX Dino**, a
small dinosaur runner in the style of the Chrome offline game.

- Author: Kukovnikov Bonifas
- Source: https://github.com/foxweb/zxdino
- Snapshot SHA-256:
  `7ae8b7f32b2283048afba6bb666fd939125cba73279fa06bace15b312ec8f12e`
- Upstream license: MIT (`LICENSE` in the repository)

The snapshot belongs to the optional external corpus and is not part of the
core repository or the ZX Fusion runtime. The upstream repository declares the
MIT License for its contents and has no separate third-party asset exception.

The test `scripts/test-zx48-zxdino-vm.py` loads the snapshot through ZXFM and
checks its GAME OVER, title and self-playing DEMO states plus captured PC
speaker audio.

## MIT License

Copyright © 2026 Kukovnikov Bonifas

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
