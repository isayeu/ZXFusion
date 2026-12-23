#ifndef Z80_Z80_H_
#define Z80_Z80_H_

#include <stdint.h>
#include <stdbool.h>

typedef struct z80 z80;
struct z80 {
  uint8_t (*read_byte)(void*, uint16_t);
  void (*write_byte)(void*, uint16_t, uint8_t);
  /* ZX Fusion passes the full Z80 address bus to Spectrum I/O devices. */
  uint8_t (*port_in)(z80*, uint16_t);
  void (*port_out)(z80*, uint16_t, uint8_t);
  /* Optional ULA memory contention hook. It returns extra T-states for a
   * memory bus access at the current cycle phase. */
  unsigned int (*memory_wait)(z80*, uint16_t, bool);
  /* Optional I/O contention hook. The core accounts only extra wait states;
   * the instruction's nominal I/O T-states remain in its timing table. */
  unsigned int (*io_wait)(z80*, uint16_t, bool);
  /* Optional live INT input, sampled at the completed instruction's cycle
   * count. Return true while asserted; provide the bus byte in int_data.
   * Unlike int_pending, this input is never latched for a later EI. */
  bool (*int_line)(z80*);
  void* userdata;

  unsigned long cyc; // cycle count (t-states)
  /* Approximate phase of the memory bus while the current instruction is
   * being evaluated. It lets platform callbacks distinguish successive bus
   * accesses before the instruction's base timing is committed to cyc. */
  unsigned long bus_cyc;
  /* Width of the current memory transaction: 4T opcode fetch or 3T data. */
  unsigned int bus_cycle_width;

  uint16_t pc, sp, ix, iy; // special purpose registers
  uint16_t mem_ptr; // "wz" register
  uint8_t a, b, c, d, e, h, l; // main registers
  uint8_t a_, b_, c_, d_, e_, h_, l_, f_; // alternate registers
  uint8_t i, r; // interrupt vector, memory refresh

  // flags: sign, zero, yf, half-carry, xf, parity/overflow, negative, carry
  bool sf : 1, zf : 1, yf : 1, hf : 1, xf : 1, pf : 1, nf : 1, cf : 1;

  uint8_t iff_delay;
  uint8_t interrupt_mode;
  uint8_t int_data;
  bool iff1 : 1, iff2 : 1;
  bool halted : 1;
  bool int_pending : 1, nmi_pending : 1;
  /* Internal NMOS Z80 Q-latch: previous F after a flag-writing instruction. */
  uint8_t q_latch;
  bool q_modified : 1;
};

void z80_init(z80* const z);
void z80_step(z80* const z);
void z80_debug_output(z80* const z);
void z80_gen_nmi(z80* const z);
void z80_gen_int(z80* const z, uint8_t data);
/* Sample a short INT pulse at the current instruction boundary. Unlike
 * z80_gen_int(), an unaccepted pulse is not left pending for a later EI. */
void z80_pulse_int(z80* const z, uint8_t data);

#endif // Z80_Z80_H_
