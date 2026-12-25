#include "zxos.h"

#define TEST_CHILDREN 7

static char status[32];

static unsigned int append_text(unsigned int offset, const char *text) {
    while (*text && offset + 1 < sizeof(status))
        status[offset++] = *text++;
    return offset;
}

static unsigned int append_decimal(unsigned int offset, unsigned int value) {
    char digits[10];
    unsigned int count = 0;
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value && count < sizeof(digits));
    while (count && offset + 1 < sizeof(status))
        status[offset++] = digits[--count];
    return offset;
}

void zx_main(void) {
    unsigned int started = 0;
    for (unsigned int i = 0; i < TEST_CHILDREN; ++i) {
        int pid = zx_spawn("/USR/BIN/HELLO.ELF");
        if (pid > 0) ++started;
    }
    unsigned int length = append_text(0, "SPAWNED ");
    length = append_decimal(length, started);
    length = append_text(length, "\n");
    status[length] = '\0';
    (void)zx_replace_file("/HOME/SLOTS.TXT", status, length);
    (void)zx_sleep(100);
}
