#ifndef ZX48_LOG_H
#define ZX48_LOG_H

#include "z80/z80.h"

typedef struct {
    unsigned int offset, length, address, requested, remaining;
    unsigned int expected_flag, actual_flag, caller;
    const char *result;
    int verify;
} zx48_load_event;

void zx48_log_start(const char *path);
void zx48_log_block(const zx48_load_event *event);
/* Returns -1 if the diagnostic file could not be written. */
int zx48_log_finish(unsigned int pc, unsigned int failure);

/* Optional ROM calculator trace.  The trace is enabled only for the
 * ROMMATH.TAP oracle run and records the calculator stack at FP-CALC entry. */
void zx48_math_trace_start(const char *path);
void zx48_math_trace_step(unsigned int pc, unsigned int next_pc,
                          unsigned int sp, unsigned int hl,
                          const unsigned char *memory, const z80 *cpu);
int zx48_math_trace_finish(void);

#endif
