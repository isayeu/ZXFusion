#include "zxos.h"

#define REPORT_MAX 128

static char report[REPORT_MAX];

static unsigned int append_text(unsigned int offset, const char *text) {
    while (*text && offset + 1 < sizeof(report))
        report[offset++] = *text++;
    return offset;
}

static unsigned int append_digit(unsigned int offset, int value) {
    if (offset + 1 < sizeof(report))
        report[offset++] = value ? '1' : '0';
    return offset;
}

static void append_result(unsigned int *offset, const char *name, int value) {
    *offset = append_text(*offset, name);
    *offset = append_text(*offset, "=");
    *offset = append_digit(*offset, value);
    *offset = append_text(*offset, "\n");
}

void zx_main(void) {
    unsigned char *a = (unsigned char *)zx_alloc(8192);
    unsigned char *b = (unsigned char *)zx_alloc(4096);
    zx_size_t address_a = (zx_size_t)a;
    zx_size_t address_b = (zx_size_t)b;

    int alloc_ok = a && b &&
        (address_a & 4095u) == 0 && (address_b & 4095u) == 0;
    int nonoverlap_ok = a && b &&
        (address_a + 8192u <= address_b ||
         address_b + 4096u <= address_a);
    int write_ok = alloc_ok;
    if (alloc_ok) {
        for (unsigned int i = 0; i < 8192; ++i) a[i] = 0xA5;
        for (unsigned int i = 0; i < 4096; ++i) b[i] = 0x5A;
        for (unsigned int i = 0; i < 8192; ++i)
            if (a[i] != 0xA5) write_ok = 0;
        for (unsigned int i = 0; i < 4096; ++i)
            if (b[i] != 0x5A) write_ok = 0;
    }

    int free_ok = a && zx_free(a, 8192) == 0;
    int double_free_ok = a && zx_free(a, 8192) == -1;
    unsigned char *c = free_ok ? (unsigned char *)zx_alloc(8192) : 0;
    int reuse_ok = c && c == a;
    unsigned char local = 0;
    int invalid_ok = zx_free(&local, 4096) == -1 &&
        zx_alloc(2u * 1024u * 1024u) == 0;

    if (b) (void)zx_free(b, 4096);
    if (c) (void)zx_free(c, 8192);

    unsigned int used = 0;
    append_result(&used, "ALLOC", alloc_ok);
    append_result(&used, "NONOVERLAP", nonoverlap_ok);
    append_result(&used, "WRITE", write_ok);
    append_result(&used, "FREE", free_ok && double_free_ok);
    append_result(&used, "REUSE", reuse_ok);
    append_result(&used, "INVALID", invalid_ok);
    (void)zx_replace_file("/HOME/HEAP.TXT", report, used);
    zx_exit();
}
