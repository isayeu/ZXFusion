# ZXFM: interface direction and development plan

ZXFM is ZX Fusion's own native file manager. It is not a port of Midnight
Commander or of a Spectrum file manager. Its interface and implementation are
being developed for ZX Fusion's x86-64 ABI, graphics API, and FAT16 volume.

## Interface references

- **Bow Commander** is the main reference for the basic workflow: two independent
  panels, keyboard operation, and useful file tasks without requiring a mouse.
  It targets a ZX Spectrum 128K with DivMMC/esxDOS, so its program and storage
  code are not directly portable to ZX Fusion.
- **Calm Commander** is the feature reference for later stages: selection by
  groups, a clear action/help UI, viewers, and configurable shortcuts. It targets
  ZX Spectrum Next and NextZXOS; its implementation is also platform-specific.
- **GNU Midnight Commander** is a general reference for the two-panel workflow
  and command-oriented file management. Its Unix terminal, subshell, and virtual
  filesystem assumptions do not match ZX Fusion.

These projects are references for interaction and feature choices. ZXFM does
not copy their source code.

## Current interaction

Run `ZXFM` from any shell directory (`RUN ZXFM` remains supported). ZXFM uses
the high-resolution OS console, not the 256x192 Spectrum bitmap mode. Its layout
follows Midnight Commander's visual conventions: blue panel field, cyan
directory names, a yellow active selection, a status row, and a bottom action
bar. It uses the checked `zx_console_draw_at` API to paint panel spans while the
kernel retains control of framebuffer access.
Files ending in `.WAV`, `.OGG` or `.STC` are identified as audio fixtures.
Enter on one launches it in `PLAYWAV` and returns to the same panels when
playback ends; F3 shows its audio type. ZXFM never loads these containers into
its text viewer.
Files ending in `.ELF` are labeled `APP`. Enter runs the application as a
foreground child of ZXFM, waits for it and then resets the native console and
redraws both panels. F3 identifies it as a native application instead of
opening it as text, and F4 refuses to edit it.

Use `PLAYWAV PATH` from the shell, or `PLAYWAV` with the optional external
`/MNT/VDISK/PCMTEST.WAV` sample; the explicit path is consumed by the player.
The player accepts integer PCM 8/16/24/32-bit, 32-bit IEEE-float and
`WAVE_FORMAT_EXTENSIBLE` WAV files, mono/stereo, 22.05/44.1/48 kHz, and Ogg
Vorbis streams (1-8 channels, 8-192 kHz, same-format chained seekable files),
converts mono or multi-channel audio to mono by averaging channels, and streams
bounded blocks to the AC'97 44.1 kHz
device. Ogg Vorbis is decoded by the bundled fixed-point Tremor decoder. Press
Ctrl+C to stop. 8-bit PCM is unsigned; 16/24/32-bit PCM is signed little
endian. Conversion from 24-bit or 32-bit PCM discards the low sample byte/word;
float samples are clamped to [-1,1]. 48 kHz input passes through a 63-tap
anti-alias FIR low-pass filter before downsampling; 22.05 kHz is linearly
interpolated to 44.1 kHz and 44.1 kHz passes through. Compressed (non-PCM) WAV is unsupported; the format and data headers must fit
within the first 4096 bytes.
The player validates RIFF bounds, frame alignment and byte rate, waits for DMA
completion, and clears queued audio when cancelled or on a read error.
STC (ST Song Compiler / Sound Tracker) modules are played natively by a port of
ReVerieTracker's `stcformat`/`stcengine` (MIT). The engine produces AY register
writes per 50 Hz frame for the existing 44.1 kHz AY mixer; playback runs one
complete pass and Ctrl+C cancels it. AC'97 is required; there is no PC-speaker
fallback for STC. ZXFM labels `.STC` items as `STC` and F3 identifies them as
an AY music module.
The panel viewport shows 27 entries on the standard 1280x800 QEMU display and
keeps up to 512 directory entries in memory, so scrolling can browse beyond
the visible rows. Directories with more than 512 entries are currently capped.
Entries are sorted with directories first, then names alphabetically, ignoring
ASCII letter case.

- Arrow keys move the selection in the active panel; Tab switches panels.
- Enter opens a directory, runs a selected `.ELF` application (returning to
  ZXFM after its exit status is collected), loads a selected `.BAS` file in BASIC, mounts a
  `.TAP` in ZX48 with automatic direct block loading, runs
  a `.SNA`/`.Z80` snapshot, displays a 6912-byte `.SCR` screen, plays a
  `.WAV`/`.OGG`/`.STC` file in PLAYWAV, boots a
  16 KiB 48K, 32 KiB 128K or 64 KiB +3 `.ROM`, or boots a `.DSK` +3 floppy
  image in the separate ZX48 Spectrum process. Escape exits ZX48 and returns
  to ZXFM with both panel directories and selections restored. F3 previews text
  files and identifies binary TAP, snapshot, screen, +3 DSK, ELF and
  48K/128K/+2/+3 ROM images; F4 opens an ASCII
  text or `.BAS` file in the full-screen editor, while F4 on a `.TAP` still
  opens the native BASIC importer for editing/loading.
  BASIC-loader TAPs automatically submit LOAD to the original 48K ROM after
  initialization; ROM reads are supplied from file blocks without cassette
  timing. CODE-only TAPs retain direct launch. Enter on a `.DSK` boots
  `PLUS3.ROM` with the uPD765A controller and image attached; writable images
  are saved when ZX48 exits. No manual LOAD command is
  needed. Machine-code loaders embedded in BASIC lines must use ZX48, not
  the native BASIC importer. Custom EAR-reading routines can use ZX48's
  explicit `PULSE`/`TZX` waveform modes.
- F3 previews a regular file as text through a streaming handle, showing the
  first 19 lines; the preview no longer loads the whole file into the 256 KiB
  buffer. Specialized TAP, snapshot, screen, ROM, DSK and audio files keep their
  identification screens.
- F9 shows the selected item's name, kind, and size in bytes. For a directory
  it reports the aggregate size of all files below it. If the recursive scan
  reaches the per-directory 512-entry listing limit, it reports
  `SIZE: UNAVAILABLE` rather than an incomplete total.
- F10 opens the `ACTIONS` menu: View, Edit, Copy, Move, Rename, New Dir, Delete,
  Info, Refresh and Quit. Up/Down changes the highlighted action, Enter runs it,
  and Esc cancels. Each menu entry invokes the same operation as its direct key.
- F4 opens the full-screen ASCII editor. Arrow keys, Home/End, PageUp/PageDown,
  Enter, Backspace and Delete edit and navigate; Insert or F6 toggles
  insert/overwrite mode; F2 saves, F8 performs Save As, F3 searches, F5 jumps to
  a line, F7 finds the next match, F9 shows help and Esc exits with an
  unsaved-change prompt. Ctrl+Z undoes and Ctrl+Y redoes up to 256 editing
  operations, including insertions, deletions and overwrite replacements.
  Shift+arrows select text; Ctrl+Insert copies, Shift+Insert pastes and
  Shift+Delete cuts. Typing, Enter, Backspace or Delete replaces or removes an
  active selection, and Esc clears it. The clipboard holds up to 64 KiB. For
  `.BAS` files the editor highlights BASIC keywords in yellow, quoted strings in
  cyan and `REM`/apostrophe comments in green. Save As accepts an 8.3 name in the
  same directory,
  switches the active path after writing, and asks before replacing a different
  existing file. Tabs, LF and CRLF are handled; files with non-ASCII/control
  bytes or mixed line endings are rejected. Files outside `/HOME` open
  read-only, so the editor refuses to save them until they are copied to
  `/HOME`. The edit buffer is 2 MiB; larger files remain available through the
  streaming F3 viewer. UTF-8/cyrillic input is not implemented yet.
- F2 renames the selected file or directory in place. Enter a new 8.3 name in
  the centered dialog. `/MNT/VDISK` is read-only; an existing destination name is
  never overwritten.
- F5 copies the selected file to the other panel's current directory, or all
  marked files in the active panel. F6 moves the same selection set. If a
  destination file already exists, ZXFM asks `OVERWRITE EXISTING FILE?`; Y
  replaces it, while N or Esc skips it without changing either file. Directories
  are not overwritten. Transfers report successful, failed and skipped counts.
  F5 can copy a file from `/MNT/VDISK`, but writes only to the system FAT16 volume. F6 moves a
  file between directories on the system volume. The destination directory must
  exist. Files are copied in 4 KiB chunks and can be larger than 32 KiB; empty
  files are supported.
- F7 opens a centered modal name box; type an 8.3 name, Enter creates it, and Esc
  cancels. Backspace edits the name. `/MNT/VDISK` is read-only. The parent directory
  must have a free entry.
- F8 asks for confirmation before deleting the selected file or directory.
  Directories are deleted recursively after an explicit `DELETE DIRECTORY AND
  CONTENTS?` confirmation; all items on `/MNT/VDISK` are refused.
- Space toggles a mark on the selected file. Directories are not marked.
- A marks all files in the active directory, I inverts those marks, and U clears
  marks in the active panel. The footer shows separate mark counts for each
  panel. `>` identifies the active selection and `*` identifies marked files.
- R refreshes the active directory; Esc returns to the shell.

Panel paths, the selected files and marked filenames are saved to
`/HOME/ZXFM.STA` when ZXFM exits normally or starts a program. A fresh launch
restores that session, resolving selections and marks by filename; marks still
apply only to files and are cleared by directory navigation as before. Delete
`/HOME/ZXFM.STA` to reset the saved session. The state file is hidden from
ZXFM's own directory listing; the shell and SFTP still see it.

Batch operations use all marks in the active panel; with no marks, F5/F6 use
the current row.

The system image includes `/VAR/LIB/ZXFM/DELTEST` as a disposable F8 walkthrough: try
deleting `DELETE.ME`, then the empty `EMPTY` directory. `FULL` and its nested
`KEEP.TXT` can be removed recursively after confirmation. In `/VAR/LIB/ZXFM/DELTEST`,
mark `COPY1.TXT` and `COPY2.TXT` in the active panel, then press F5; the files
copy to the other panel's current directory.

## Implementation stages

1. **Browser foundation** — independent panel paths, navigation, text preview.
   Complete.
2. **Selection workflow** — per-panel multi-selection, mark all, invert, clear,
   and visible counts. Implemented; verify interactively in QEMU.
3. **File operations** — rename, copy, move, directory creation, and delete are
   implemented for the active row; F5/F6 also operate on marked files, prompt
   before overwriting existing destination files, and F8 deletes a file or a
   directory with its contents after confirmation.
4. **Usability** — file information (F9, including aggregate directory size),
   alphabetical sorting, viewport scrolling and the F10 action menu are
   implemented.
5. **Editor and launch workflows** — F3 streaming preview, the F4 editor with
   undo/redo, search, selection and Save As, BASIC syntax highlighting, the TAP
   importer, and direct launch of ELF, TAP, SNA/Z80, ROM, DSK and audio files
   are implemented.
6. **Session state and batch actions** — the F10 action menu, saved panel
   paths, selections, marks and batch copy/move/delete are implemented.
   Large-directory support (the 512-entry listing cap) and UTF-8/cyrillic
   editing remain open.

The storage layer allocates FAT16 clusters and directory entries for copies. The
system volume is writable; `/MNT/VDISK` remains a read-only host snapshot.

## References

- [Bow Commander on the esxDOS BBS](https://board.esxdos.org/viewtopic.php?id=1083)
- [Calm Commander by its author](https://shrek128.itch.io/calmcommander)
- [GNU Midnight Commander](https://midnight-commander.org/)

### Large TAP images

Enter on a TAP uses ZX48's streaming loader and is not subject to the 256 KiB
whole-file limit. Snapshot preflight limits still apply. F4 on a TAP continues
to use the native BASIC importer with its existing size and format constraints.
