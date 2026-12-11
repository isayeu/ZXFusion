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
The panel viewport shows 27 entries on the standard 1280x800 QEMU display;
this uses more of the available vertical console area than the earlier 18-row
viewport.

- Arrow keys move the selection in the active panel; Tab switches panels.
- Enter opens a directory or loads a selected `.BAS` file in BASIC. F3 previews
  any file; F4 opens `.BAS` in BASIC for editing.
- F5 copies the selected file to the other panel's current directory, or all
  marked files in the active panel. F6 moves the same selection set. Transfers
  report successful and failed counts; names that already exist are refused.
  F5 can copy a file from `/VDISK`, but writes only to the system FAT16 volume. F6 moves a
  file between directories on the system volume. The destination directory must
  exist and must not already contain a file with the same name. Files are limited
  to 4096 bytes by the current bounded copy buffer.
- F7 opens a centered modal name box; type an 8.3 name, Enter creates it, and Esc
  cancels. Backspace edits the name. `/VDISK` is read-only. The parent directory
  must have a free entry.
- F8 asks for confirmation before deleting the selected file or empty directory.
  Non-empty directories and all items on `/VDISK` are refused; deletion is not
  recursive.
- Space toggles a mark on the selected file. Directories are not marked.
- A marks all files in the active directory, I inverts those marks, and U clears
  marks in the active panel. The footer shows separate mark counts for each
  panel. `>` identifies the active selection and `*` identifies marked files.
- R refreshes the active directory; Esc returns to the shell.

Marks are currently in-memory UI state. Batch operations use all marks in the
active panel; with no marks, F5/F6 use the current row.

The system image includes `/APPS/DELTEST` as a disposable F8 walkthrough: try
deleting `DELETE.ME`, then the empty `EMPTY` directory. `FULL` contains
`KEEP.TXT` and should be refused until that file is removed. In `/APPS/DELTEST`,
mark `COPY1.TXT` and `COPY2.TXT` in the active panel, then press F5; the files
copy to the other panel's current directory.

## Implementation stages

1. **Browser foundation** — independent panel paths, navigation, text preview.
   Complete.
2. **Selection workflow** — per-panel multi-selection, mark all, invert, clear,
   and visible counts. Implemented; verify interactively in QEMU.
3. **File operations** — copy, move, and directory creation are implemented for
   the active row; F5/F6 also operate on marked files, and F8 deletes a file or
   empty directory after confirmation. Next: overwrite confirmation and rename.
4. **Usability** — action menu, file information, sorting, and improved scrolling.

The storage layer allocates FAT16 clusters and directory entries for copies. The
system volume is writable; `/VDISK` remains a read-only host snapshot.

## References

- [Bow Commander on the esxDOS BBS](https://board.esxdos.org/viewtopic.php?id=1083)
- [Calm Commander by its author](https://shrek128.itch.io/calmcommander)
- [GNU Midnight Commander](https://midnight-commander.org/)
