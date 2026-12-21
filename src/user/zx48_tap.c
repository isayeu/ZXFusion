#include "zx48_tap.h"

static unsigned int little16(const unsigned char *bytes) {
    return (unsigned int)bytes[0] | ((unsigned int)bytes[1] << 8);
}

int zx48_tap_next(const unsigned char *tape, unsigned int size,
                  unsigned int *position, zx48_tap_block *block) {
    if (!tape || !position || !block || *position > size) return -1;
    if (*position == size) return 0;
    if (size - *position < 2) return -1;
    unsigned int length = little16(tape + *position);
    unsigned int start = *position + 2;
    if (length < 2 || length > size - start) return -1;
    block->bytes = tape + start;
    block->length = length;
    *position = start + length;
    return 1;
}

int zx48_tap_validate(const unsigned char *tape, unsigned int size) {
    if (!size) return 0;
    unsigned int position = 0;
    zx48_tap_block block;
    int status;
    while ((status = zx48_tap_next(tape, size, &position, &block)) > 0) { }
    return status == 0;
}

int zx48_load_code_blocks(zx48_tap_reader next, void *context,
                       unsigned char memory[65536], zx48_tap_result *result) {
    if (!next || !memory || !result) return ZX48_TAP_BAD_FORMAT;
    result->entry = 0;
    result->code_blocks = 0;
    unsigned int expected_length = 0;
    unsigned int load_address = 0;
    int pending_code = 0;

    zx48_tap_block item;
    int status;
    while ((status = next(context, &item)) > 0) {
        const unsigned char *block = item.bytes;
        unsigned int block_length = item.length;
        if (!block || block_length < 2) return ZX48_TAP_BAD_FORMAT;

        unsigned char checksum = 0;
        for (unsigned int i = 0; i < block_length; ++i) checksum ^= block[i];
        if (checksum) return ZX48_TAP_BAD_FORMAT;

        if (pending_code) {
            if (block[0] != 0xffu || block_length != expected_length + 2)
                return ZX48_TAP_BAD_FORMAT;
            if (load_address < 0x4000u ||
                expected_length > 0x10000u - load_address)
                return ZX48_TAP_BAD_ADDRESS;
            for (unsigned int i = 0; i < expected_length; ++i)
                memory[load_address + i] = block[1 + i];
            if (result->code_blocks == 0) result->entry = (uint16_t)load_address;
            ++result->code_blocks;
            pending_code = 0;
            continue;
        }

        /* Standard header: flag, type, ten-byte name, data length,
         * load address, parameter 2, checksum. Type 3 denotes CODE. */
        if (block[0] == 0u && block_length == 19u && block[1] == 3u) {
            expected_length = little16(block + 12);
            load_address = little16(block + 14);
            if (expected_length == 0) return ZX48_TAP_BAD_FORMAT;
            pending_code = 1;
        }
    }
    if (status < 0 || pending_code) return ZX48_TAP_BAD_FORMAT;
    return result->code_blocks ? ZX48_TAP_OK : ZX48_TAP_NO_CODE;
}

typedef struct {
    const unsigned char *bytes;
    unsigned int size;
    unsigned int position;
} memory_tape;

static int memory_next(void *context, zx48_tap_block *block) {
    memory_tape *tape = context;
    return zx48_tap_next(tape->bytes, tape->size, &tape->position, block);
}

int zx48_load_code_tap(const unsigned char *tape, unsigned int size,
                       unsigned char memory[65536], zx48_tap_result *result) {
    if (!tape || size < 2) return ZX48_TAP_BAD_FORMAT;
    memory_tape source = { tape, size, 0 };
    return zx48_load_code_blocks(memory_next, &source, memory, result);
}
