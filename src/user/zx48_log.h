#ifndef ZX48_LOG_H
#define ZX48_LOG_H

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

#endif
