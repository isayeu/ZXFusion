# CPU feature detection and fallback limits

ZX Fusion targets x86-64 with long mode and SSE2 as baseline requirements.
Optional CPU features are probed during boot; code and tests must not assume
they are present. The kernel logs the relevant fallback when a feature is
missing.

| Feature | Detection | When present | When unavailable |
| --- | --- | --- | --- |
| NX | CPUID `0x80000001:EDX[20]` | EFER.NXE and page NX bits are enabled; user data/stack and kernel rodata are non-executable, while kernel text is read-only. | NX bits are omitted. User data/stack pages remain executable and W^X cannot make them non-executable, although W+X ELF segments are still rejected and kernel text/rodata remain read-only. |
| SMEP | CPUID leaf 7 `EBX[7]` | CR4.SMEP is enabled; supervisor instruction fetches from user pages fault. | CR4.SMEP remains clear and the kernel logs `CPU lacks SMEP; SMEP not enabled`. Ring-3/user address-space isolation is still enforced, but the additional supervisor-fetch check is absent. |
| SMAP | CPUID leaf 7 `EBX[20]` | CR4.SMAP is enabled; AC is raised only around the syscall copy window. | CR4.SMAP remains clear; supervisor reads/writes of user mappings are not blocked by AC policy. The kernel logs the missing feature. |
| RDRAND | CPUID leaf 1 `ECX[30]` | Stack-guard randomization, `zx_random`, and stack/heap/image ASLR use hardware random words. | `zx_random` fails instead of returning predictable data; stack/heap/image ASLR falls back to per-process counters and the stack canary uses the fixed non-random reset value. The UEFI kernel-layout chooser also falls back to RDTSC mixing. The kernel logs `CPU RDRAND unavailable; random syscall disabled`. |
| HPET | ACPI HPET table plus timer readiness | HPET timer 0 drives the 100 Hz system tick in legacy replacement mode and provides the sub-tick clock. | The kernel uses the PIT at 100 Hz and its sub-tick fallback; the boot log reports `PIT TIMER: 100 HZ`. |
| AVX / XSAVE | CR4.OSXSAVE is intentionally cleared | Unavailable by design: AVX, XSAVE and XRSTOR are outside the ABI. | AVX/XSAVE instructions fault, and CPUID.OSXSAVE reads zero. x87/SSE state is still saved and restored per process. |
| AES-NI / SHA-NI | Not used | Software implementations are always used. | No behavior changes. |
| 5-level paging (LA57) | CR4.LA57 at boot | The kernel refuses the unsafe CR3 switch and halts. | Normal 4-level paging is used. |

KASLR selects one of 32 prelinked kernel layouts at 64 KiB granularity;
user image ASLR additionally randomizes each ELF image inside the 8-12 MiB
window using explicit load relocations. Those mechanisms reduce predictable
addressing but are not a substitute for SMEP/SMAP, NX, or a hardware RNG on
CPUs that provide them.
