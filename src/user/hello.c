#include "zxos.h"

void zx_main(void) {
    static const char message[] = "HELLO FROM A NATIVE ZX APP";
    zx_write(message, sizeof(message) - 1);
}
