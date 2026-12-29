# ZX Fusion filesystem layout

ZX Fusion uses one root namespace. Its layout follows common Unix/Linux
conventions while the current on-disk implementation remains a small FAT16
filesystem, not a Linux filesystem or POSIX environment.
The storage stack is part of the modern general-purpose OS track; a block
cache, asynchronous I/O, journaling, ownership/permissions and newer
filesystems are on the roadmap.

| Path | Purpose |
| --- | --- |
| `/EFI/BOOT/BOOTX64.EFI` | UEFI removable-media boot entry |
| `/BOOT/KERNEL.BIN` | Kernel loaded by the UEFI entry point |
| `/USR/BIN` | Native system applications: BASIC, ZXFM, DRAW, SSHD, and utilities |
| `/ETC/HOSTNAME` | System hostname configuration, shown by `hostname` |
| `/HOME` | Writable user programs and BASIC array data |
| `/MNT/VDISK` | Read-only FAT16 snapshot of the host `vdisk/` directory in QEMU |
| `/TMP` | Reserved for temporary files |
| `/VAR/LOG/SHELL.HST` | Persistent shell command history for console 1 |
| `/VAR/LOG/SHELL2.HST` | Persistent shell command history for console 2 |
| `/VAR/LOG/SHELL3.HST` | Persistent shell command history for console 3 |
| `/VAR/LOG/SSHD.LOG` | Persistent SSH protocol and client activity log; created on first SSHD event |
| `/VAR/LIB/ZXFM/DELTEST` | Disposable ZXFM file-operation fixtures |

The system disk is FAT16. Names are case-insensitive and limited to the FAT
8.3 format. The current filesystem does not implement Unix ownership,
permissions, symbolic links, or separate mount namespaces. `/MNT/VDISK` is a
kernel-managed mount point; `/VDISK` remains a compatibility alias for older
programs. New programs and documentation should use `/MNT/VDISK`.

`make image` retains migration of selected legacy `/APPS` files and shell
history into the current hierarchy. Existing `/HOME` trees move in full to a
separate persistent disk as described below. The QEMU VDisk itself is rebuilt from the host `vdisk/` folder on each
launch and stays read-only in the guest.

## Persistent HOME and VFS

The default QEMU setup now attaches three disks: the GPT system image at disk 0,
the disposable read-only VDisk snapshot at disk 1, and a persistent FAT16 user
volume at disk 2 mounted at `/HOME`. The default user volume is
`build/ZXFusion.home.img` (256 MiB). For a custom `example.img`, it is
`example.home.img`; `ZXFUSION_HOME_IMAGE` overrides this path.

`prepare-home.sh`, called by the image builder and launcher, creates this volume
only when missing. It copies the complete old `/HOME` tree, including nested
folders and snapshots, and retains the source image as `.pre-home-migration`.
An existing user volume is never formatted. `make image` publishes the new
system image only after building it successfully and leaves the HOME disk intact.
Stop the VM before migration/rebuilding. Back up both images while the VM is
stopped; copying only the system image no longer backs up user files.

The legacy two-disk configuration can still use `/HOME` inside the system disk.
If a third disk is attached but invalid, storage initialization fails rather than
silently switching to a different HOME. Mount roots cannot be removed or renamed.

`src/kernel/vfs.c` owns mount resolution and process-owned file handles. FAT16
is its first driver, accessed through an operation table. Ordinary native apps
may open writable handles under `/HOME`; SSHD retains its existing system-file
policy. Host-key and password files remain unavailable through generic handles.
Paths accept up to 256 bytes including the terminator across VFS, shell, ZXFM and SSH. FAT16 mutation operations create the complete UTF-16 LFN chain (with checksum and generated 8.3 alias), and lookup preserves Unicode normalization and case-folding. Long-name create, lookup, rename, copy and delete are covered by `make test-vfs-storage`.
File handles are closed when the owning process is reaped. Concurrent readers
are supported; a writer exclusively opens a path. Replacement, deletion and
renaming of open paths (or their parent directories) are rejected.

Streaming handles support files beyond the whole-file buffers, with up to
64 KiB per read/write call. Seek stays within the existing file; sparse files
are not supported. Whole-file SDK reads and atomic replacement now allow up to
2 MiB; ZXFM F4 uses a 2 MiB buffer, while the F3 text preview and SFTP/shell
transfers use streaming handles. Files larger than 2 MiB still need a streaming
editor. Writes
are synchronous. FAT16 has no journal and does not
guarantee recovery from power loss or partial hardware writes. This is still a
single-CPU kernel implementation, not an SMP-safe VFS or full POSIX filesystem.

Run `make test-vfs-storage` for isolated migration, streaming I/O and FAT
consistency checks. `make file-io-app` builds `build/FDTEST.ELF` for syscall checks
in a disposable VM; run it twice to check automatic handle cleanup on exit.

`make clean` removes compiled artifacts but retains disk images and migration
backups. Remove an image explicitly only when its data is no longer needed.
