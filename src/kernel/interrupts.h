#ifndef ZX_FUSION_INTERRUPTS_H
#define ZX_FUSION_INTERRUPTS_H

#include "../boot/bootinfo.h"

void interrupts_init(void);
void irq_dispatch(zx_u64 vector);
zx_u64 timer_ticks(void);
int keyboard_pop_scancode(unsigned char *scancode);
int pc_speaker_beep(unsigned int frequency_hz, unsigned int duration_ticks);

#endif
