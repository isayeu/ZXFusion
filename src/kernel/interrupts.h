#ifndef ZX_FUSION_INTERRUPTS_H
#define ZX_FUSION_INTERRUPTS_H

#include "../boot/bootinfo.h"

void interrupts_init(void);
void interrupts_enable_irq(unsigned int line);
zx_u64 irq_dispatch(zx_u64 vector, zx_u64 frame_pointer);
zx_u64 timer_ticks(void);
int system_timer_is_hpet(void);
zx_u64 scheduler_tick(zx_u64 frame_pointer);
int keyboard_pop_scancode(unsigned char *scancode);
int pc_speaker_beep(unsigned int frequency_hz, unsigned int duration_ticks);
int pc_speaker_beep_us(unsigned int frequency_hz, unsigned int duration_us);
int pc_speaker_tone(unsigned int frequency_hz);

#endif
