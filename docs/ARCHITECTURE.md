# ZX Fusion architecture direction

ZX Fusion has two complementary design targets:

1. **ZX Spectrum compatibility.** Spectrum BASIC programs and, ultimately,
   Spectrum machine-code software should see the behavior of a compatible
   Spectrum environment.
2. **A structured operating system.** The system should organize files,
   applications, processes, and devices through a hierarchy similar in spirit
   to Linux.

The Spectrum target defines the software-visible machine. The Linux reference
defines how users navigate and run the system. ZX Fusion is not a Linux
distribution and this direction does not require the Linux or POSIX ABI.

## System organization

- A single root namespace contains system files, applications, and mounted
  storage volumes. Applications use paths and can be launched by the shell or
  file manager.
- The kernel owns hardware, memory, process scheduling, and system calls.
  User applications use those services through the ZX Fusion SDK.
- Shell commands and interactive tools are ordinary system applications where
  practical, rather than special modes tied to one working directory.
- Spectrum programs should run inside a compatibility environment exposed as a
  process. That keeps Spectrum behavior separate from the kernel while still
  allowing files and lifecycle to follow the host OS model.

These are architectural goals. Current limitations, including the FAT16
filesystem, read-only `/MNT/VDISK` snapshot, partial BASIC compatibility, and lack
of a Z80 emulator, are documented in the relevant subsystem guides.

## Spectrum compatibility path

Compatibility should be measured against documented Spectrum behavior and
programs, not only by using familiar command names. The staged work is:

1. Complete BASIC language, keyboard, screen, graphics, and sound behavior.
2. Define compatible file and tape-image loading and saving without exposing
   host hardware addresses directly to programs.
3. Add a Z80 execution environment with Spectrum memory and I/O behavior so
   machine-code programs can use the expected 48K environment.
4. Extend the model for 128K memory paging and hardware, then use a compatibility
   suite to find remaining timing and peripheral differences.

The first stage is in progress. The BASIC feature matrix is maintained in
[BASIC compatibility](BASIC_COMPATIBILITY.md). No later stage should be
described as implemented until its behavior is available and checked in the
system.

## Linux-inspired system path

The existing shell, path handling, FAT16 volumes, native applications, and
process scheduler are the base for a more complete hierarchy. Future storage
and application work should preserve one path namespace and explicit mount
points. Future compatibility runtimes should remain user processes and use
kernel services for storage, scheduling, and devices.
