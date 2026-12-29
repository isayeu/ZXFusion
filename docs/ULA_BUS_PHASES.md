# Z80 internal bus phases and ULA test coverage

This inventory maps every `bus_idle()` site in `src/user/z80/z80.c` to its
instruction family and the strongest current regression. Internal T-states
advance `bus_cyc`, but they do not call `memory_wait`; ULA contention is
therefore sampled only at actual memory MREQs. Recheck this inventory whenever
a `bus_idle()` site is added, removed, or moved.

## Coverage map

| Source area / operation | Internal phase represented | Regression coverage | Status |
| --- | --- | --- | --- |
| `cond_call`, `cond_ret`, `cond_jr`; unconditional `JR`; `CALL`, `RST`, `PUSH` | Internal T-states before stack or next fetch/write phases | `make test-z80-internal-wait`; `rastert`, `rastert128` | Covered |
| Interrupt acknowledge: NMI, IM0, IM1, IM2 | Acknowledge time before execution or stack/vector reads | `make test-z80-internal-wait`, `make test-zx48-interrupts`; exact stack/vector MREQ phases and frame boundaries | Covered on host |
| `LDI/LDD`; `LDIR/LDDR`, `CPIR/CPDR` | 2T transfer gap and 5T repeat interval | `make test-z80-block-repeat-wait`; exact read/write MREQ phases for both directions | Covered on host |
| `INI/IND`; `INIR/INDR`; `OUTI/OUTD`; `OTIR/OTDR` | Block-I/O internal T and repeat interval | `make test-z80-block-repeat-wait`; exact memory and I/O callback phases | Covered on host |
| `EX (SP),HL` | 1T after second read, 2T after second write | `make test-z80-internal-wait`; `rastert`/`rastert128` stack mix | Covered |
| `INC/DEC (HL)`; CB modify/BIT `(HL)` | 1T read-cycle tail and 1T between read and write for modify | `make test-z80-internal-wait`, exact callback phases and total T-states | Covered on host |
| `INC/DEC (IX/IY+d)` | Address-generation internal states and 6T read-to-write interval | `make test-z80-internal-wait`, exact callback phases and total T-states | Covered on host; +3 MREQ case added |
| `LD (IX/IY+d),n` | Displacement/immediate fetches and 2T before write | `make test-z80-internal-wait`, exact callback phases and total T-states | Covered on host |
| `LD (IX/IY+d),r` | Displacement read, 5 internal T, then write | `make test-z80-internal-wait`, IX and IY exact callback phases and total T-states | Covered on host |
| `EX (SP),IX/IY` | 1T after second read and 2T after second write | `make test-z80-internal-wait`, exact IX/IY phases; IY +3 MREQ case added | Covered on host |
| DDCB/FDCB memory modify vs BIT | 5T final-opcode cycle, 4T data read, optional final write | `make test-z80-internal-wait`, DDCB modify and FDCB BIT exact callback phases and total T-states | Covered on host |
| RLD/RRD | 4T between memory read and write | `make test-z80-internal-wait` | Covered on host |

## Full current `bus_idle()` inventory checked (2026-12-29)

`tests/z80-internal-wait.c` now asserts the memory callback phase sequence for
both `INC (IX+0)` and `DEC (IY+0)`, `LD (IX+1),n`, and `EX (SP),IX/IY`.
It also runs the indexed read-modify-write and `EX (SP),IY` cases with the +3
contention helper enabled and starts them at a phase chosen to make the actual
contended MREQ cross the +3 delay pattern. These checks ensure that internal
states advance the ULA phase but do not themselves request WAIT; only memory
callbacks can receive the MREQ-only delay.

The host assertions pass with:

```sh
make test-z80-internal-wait
```

## Register-store and DDCB/FDCB phases (2026-12-29)

The Zilog manual lists indexed register stores as 19T with the bus sequence
`4,4,3,5,3`; the displacement byte is read before the 5T address-generation
interval. The core had performed that internal interval first, moving the
displacement MREQ from T=8 to T=13 while preserving the total instruction
length. The implementation now computes the effective address before idling,
and the host test asserts the IX and IY write phases `0,4,8,16`.

The manual lists DDCB/FDCB modifying operations as 23T (`4,4,3,5,4,3`) and
BIT as 20T (`4,4,3,5,4`). The final opcode and operand MREQs therefore begin at
T=11 and T=16; a modifying write begins at T=20. The core now represents the
extra T in both the final-opcode and data-read cycles as internal bus time.
Tests assert DDCB `RES 0,(IX+d),B` callbacks at `0,4,8,11,16,20` and FDCB
`BIT 1,(IY+d)` callbacks at `0,4,8,11,16`, as well as 23T/20T totals and
result semantics. The prior model placed the data read at T=15 and shifted the
extra read-cycle time to the end of the instruction; total cycles alone did
not catch this phase error.

The independent timing references agree on the documented instruction totals
and cycle decomposition. No upstream Z80 or Fuse code was copied; this change
is specific to the local MREQ callback model.

## Block I/O and completed bus-idle inventory

The official Zilog manual specifies INI/IND and OUTI/OUTD as 16T sequences
`4,5,3,4`; repeating forms add a final 5T. The old implementation modeled the
input I/O phase as 4T plus a further 4T idle before the RAM write, placing the
write MREQ at T=16 and making `bus_cyc` exceed `cyc`. Both output forms omitted
the 5T second-opcode-fetch tail. The core now models
the opcode tail, 3T input-port transfer, 4T RAM-write cycle, and corresponding
output ordering. Host tests check IN/OUT callback phases at T=9/T=12 and all
eight repeat variants (`LDIR/LDDR/CPIR/CPDR/INIR/INDR/OTIR/OTDR`).

All current `bus_idle()` call sites are represented in the coverage map above.
`make test-z80-internal-wait` covers branch/stack, interrupt, HL/CB, indexed,
DDCB/FDCB, exchange, and RLD/RRD phases. `make test-z80-block-repeat-wait`
covers block transfer and block I/O phases. Timing/floating-bus tests cover
ULA boundaries, and VM raster capture covers 48K/128K/+3. Re-run these tests
when adding or moving a `bus_idle()` call.

The +3 VM path is covered by `RASTERP3.Z80` and
`make test-zx48-raster-vm-plus3`. The test uses an extended 55-byte +3
snapshot, the local 64 KiB `PLUS3.ROM`, and an independent 129T-window/gate-
array contention model; the captured raster boundary matched 5/5 frames.
Exact host assertions cover every current `bus_idle()` group in the inventory.

## Reference material

- The [Zilog Z80 CPU User Manual](https://www.robkalmeijer.nl/techniek/electronica/datasheets/z/z80_cpu.pdf)
  documents instruction M-cycles and T-states; it is the timing baseline for
  identifying internal intervals. Indexed loads/stores and DDCB/FDCB cycle
  breakdowns were checked against this manual.
- [Fuse](https://github.com/fuse-emulator/fuse) and its
  [Spectrum timing implementation](https://github.com/fuse-emulator/fuse/blob/master/spectrum.c)
  are independent behavioral references for Spectrum ULA timing. Fuse is GPL;
  this review used it as reference only and copied no source.
- The [chips Z80 instruction timing article](https://floooh.github.io/2021/12/06/z80-instruction-timing.html)
  explains why an instruction must be decomposed into its bus phases instead
  of treated as one total cycle count.
- The [Sinclair Wiki contended-I/O page](https://sinclair.wiki.zxnet.co.uk/wiki/Contended_I/O)
  describes the +3 distinction between MREQ contention and uncontented I/O
  cycles. The project-specific +3 delay sequence and 129T window are recorded
  in `src/user/zx48_timing.h` and independently exercised by host tests.
