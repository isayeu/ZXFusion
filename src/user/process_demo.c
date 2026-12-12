#include "zxos.h"

static void write_line(const char *text) {
    unsigned long length = 0;
    while (text[length]) ++length;
    zx_write(text, length);
}

void zx_main(void) {
    int child = zx_spawn("/USR/BIN/HELLO.ELF");
    if (child < 0) {
        write_line("PROCESS DEMO: SPAWN FAILED\n");
        return;
    }
    write_line("PROCESS DEMO: CHILD STARTED\n");
    for (unsigned int i = 1; i <= 5; ++i) {
        (void)zx_sleep(25);
        write_line("PROCESS DEMO: PARENT RESUMED\n");
    }
}
