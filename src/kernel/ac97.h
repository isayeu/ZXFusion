#ifndef ZX_AC97_H_
#define ZX_AC97_H_

/* Probe and initialize the PCI AC'97 PCM-out stream. */
int ac97_probe(void);
int ac97_init(void);
int ac97_pcm_write(const void *samples, unsigned int sample_count);
int ac97_pcm_pending(void);
void ac97_pcm_stop(void);
unsigned int ac97_irq_line(void);
void ac97_irq(void);

#endif
