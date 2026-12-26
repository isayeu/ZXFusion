# ZX Snake license

`external/vdisk/ZXSNAKE.TAP` is the ZX Spectrum 48K TAP release of **zxSnake**, a Snake
game by Marek Piotrowski.

- Source: https://github.com/marekpiotrowskimp/zx-snake
- TAP SHA-256:
  `54b035f8128dffe2453820822f38b9284c68327e20496341ccc9e61d7a8042d4`
- Upstream license: MIT (`LICENSE` in the repository)

The TAP belongs to the optional external corpus. It is not part of the core
repository or the ZX Fusion runtime. The game uses the 48K ROM `BEEP` routine for its menu
and game-over music; the VM test supplies `48.ROM` in its temporary HOME image.

`scripts/test-zx48-zxsnake-vm.py` loads the TAP through ZXFM, checks the menu,
plays a no-input QAOP session to GAME OVER, presses a key to return to the
menu and checks captured PC-speaker audio.

## MIT License

Copyright (c) 2026 Marek Piotrowski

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
