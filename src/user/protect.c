#include "zxos.h"

void zx_main(void) {
    static const char *const prompt[] = {
        "ZX PROTECTION TEST\n",
        "1 READ KERNEL MEMORY (MUST FAULT)\n",
        "2 WRITE APP CODE (MUST FAULT)\n",
        "3 READ UNMAPPED ADDRESS (MUST FAULT)\n",
        "PRESS 1, 2 OR 3\n"
    };
    for (unsigned int i = 0; i < sizeof(prompt) / sizeof(prompt[0]); ++i) {
        const char *line = prompt[i];
        unsigned int length = 0;
        while (line[length]) ++length;
        zx_write(line, length);
    }

    int key;
    do {
        key = zx_get_key();
    } while (key == 0);

    if (key == '1') {
        volatile unsigned long value = *(volatile unsigned long *)0x200000ULL;
        (void)value;
    } else if (key == '2') {
        volatile unsigned char *code = (volatile unsigned char *)(zx_size_t)&zx_main;
        *code = 0x90;
    } else if (key == '3') {
        volatile unsigned long value =
            *(volatile unsigned long *)0x10000000000ULL;
        (void)value;
    } else {
        static const char cancelled[] = "TEST CANCELLED\n";
        zx_write(cancelled, sizeof(cancelled) - 1);
    }
}
