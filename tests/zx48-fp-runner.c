#include <stdio.h>
#include <string.h>
#include "../src/user/include/zx48_fp.h"

static int parse(const char *text, uint8_t bytes[5]) {
    if (strlen(text) != 10) return -1;
    for (unsigned int i = 0; i < 5; ++i) {
        unsigned int value;
        if (sscanf(text + i * 2, "%2x", &value) != 1) return -1;
        bytes[i] = (uint8_t)value;
    }
    return 0;
}

int main(int argc, char **argv) {
    if (argc != 4) return 2;
    uint8_t left_bytes[5], right_bytes[5], result_bytes[5];
    zx48_fp left, right, result;
    if (parse(argv[2], left_bytes) || parse(argv[3], right_bytes)) return 2;
    zx48_fp_from_bytes(&left, left_bytes);
    zx48_fp_from_bytes(&right, right_bytes);
    int status;
    if (!strcmp(argv[1], "ADD")) status = zx48_fp_add(&left, &right, &result);
    else if (!strcmp(argv[1], "SUB")) status = zx48_fp_sub(&left, &right, &result);
    else if (!strcmp(argv[1], "MUL")) status = zx48_fp_mul(&left, &right, &result);
    else if (!strcmp(argv[1], "DIV")) status = zx48_fp_div(&left, &right, &result);
    else return 2;
    if (status) return 3;
    zx48_fp_to_bytes(&result, result_bytes);
    for (unsigned int i = 0; i < 5; ++i) printf("%02X", result_bytes[i]);
    putchar('\n');
    return 0;
}
