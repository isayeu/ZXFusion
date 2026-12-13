# ZX Fusion filesystem layout

ZX Fusion uses one root namespace. Its layout follows common Unix/Linux
conventions while the current on-disk implementation remains a small FAT16
filesystem, not a Linux filesystem or POSIX environment.

| Path | Purpose |
| --- | --- |
| `/EFI/BOOT/BOOTX64.EFI` | UEFI removable-media boot entry |
| `/BOOT/KERNEL.BIN` | Kernel loaded by the UEFI entry point |
| `/USR/BIN` | Native system applications: BASIC, ZXFM, DRAW, SSHD, and utilities |
| `/ETC/HOSTNAME` | System hostname configuration, shown by `hostname` |
| `/HOME` | Writable user programs and BASIC array data |
| `/MNT/VDISK` | Read-only FAT16 snapshot of the host `vdisk/` directory in QEMU |
| `/TMP` | Reserved for temporary files |
| `/VAR/LOG/SHELL.HST` | Persistent shell command history |
| `/VAR/LOG/SSHD.LOG` | Persistent SSH protocol and client activity log; created on first SSHD event |
| `/VAR/LIB/ZXFM/DELTEST` | Disposable ZXFM file-operation fixtures |

The system disk is FAT16. Names are case-insensitive and limited to the FAT
8.3 format. The current filesystem does not implement Unix ownership,
permissions, symbolic links, or separate mount namespaces. `/MNT/VDISK` is a
kernel-managed mount point; `/VDISK` remains a compatibility alias for older
programs. New programs and documentation should use `/MNT/VDISK`.

`make image` migrates the user's saved BASIC program, golf data, BASIC array
data, and shell history from the former `/APPS` and root-level locations into
`/HOME` and `/VAR/LOG`. It then creates the new directory layout in the boot
image. The QEMU VDisk itself is rebuilt from the host `vdisk/` folder on each
launch and stays read-only in the guest.
