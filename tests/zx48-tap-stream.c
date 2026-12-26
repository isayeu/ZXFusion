#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Include the runtime to exercise its actual LOAD/VERIFY and bank mapping.
 * Unused UI/syscall sections are discarded by the host link. */
#include "../src/user/zx48.c"

static unsigned char image[400000];
static unsigned int image_size, cursor, read_calls, fault_after;
static int opened, cancelled;
static zx48_load_event last_event;

int zx_file_open(const char *path, unsigned int flags) {
    (void)path;
    assert(flags == ZX_O_READ && !opened);
    opened = 1;
    cursor = read_calls = 0;
    return 3;
}
int zx_file_close(int fd) {
    assert(fd == 3 && opened);
    opened = 0;
    return 0;
}
long long zx_file_seek(int fd, long long offset, unsigned int whence) {
    assert(fd == 3 && opened);
    long long next = offset + (whence == ZX_SEEK_END ? image_size :
                              whence == ZX_SEEK_CUR ? cursor : 0);
    if (next < 0 || next > image_size) return -1;
    cursor = (unsigned int)next;
    return next;
}
int zx_file_read(int fd, void *buffer, unsigned int length) {
    assert(fd == 3 && opened && length <= ZX_FILE_IO_MAX);
    if (fault_after && ++read_calls >= fault_after) return -1;
    if (length > image_size - cursor) length = image_size - cursor;
    if (length > 13) length = 13; /* Realistic short successful reads. */
    memcpy(buffer, image + cursor, length);
    cursor += length;
    return (int)length;
}
int zx_check_break(void) { return cancelled; }
void zx48_log_block(const zx48_load_event *event) { last_event = *event; }

static void reset_image(void) {
    assert(!opened);
    memset(&machine, 0, sizeof(machine));
    machine.tape_stream.fd = -1;
    image_size = cursor = read_calls = fault_after = 0;
    cancelled = 0;
}

static void append_block(unsigned int length, unsigned char seed) {
    assert(length >= 2 && length <= 65535 && image_size + length + 2 <= sizeof(image));
    image[image_size++] = (unsigned char)length;
    image[image_size++] = (unsigned char)(length >> 8);
    unsigned char parity = 0;
    for (unsigned int i = 0; i + 1 < length; ++i) {
        unsigned char value = i == 0 ? 255 : (unsigned char)(seed + i);
        image[image_size++] = value;
        parity ^= value;
    }
    image[image_size++] = parity;
}

static int mount_image(void) {
    return zx48_tap_stream_open(&machine.tape_stream, "TEST.TAP", machine.file,
                                sizeof(machine.file));
}

static void stream_cases(void) {
    reset_image();
    for (unsigned int i = 0; i < 6; ++i) append_block(65535, (unsigned char)i);
    assert(image_size > 262144 && mount_image() == 0);
    assert(machine.tape_stream.size == image_size && cursor == 0);
    zx48_tap_block block;
    unsigned int memory_position = 0;
    for (unsigned int i = 0; i < 6; ++i) {
        zx48_tap_block reference;
        assert(zx48_tap_next(image, image_size, &memory_position, &reference) == 1);
        assert(zx48_tap_stream_next(&machine.tape_stream, &block) == 1);
        assert(block.length == reference.length);
        assert(!memcmp(block.bytes, reference.bytes, block.length));
    }
    assert(zx48_tap_stream_next(&machine.tape_stream, &block) == 0);
    assert(zx48_tap_stream_rewind(&machine.tape_stream) == 0);
    fault_after = read_calls + 3;
    assert(zx48_tap_stream_next(&machine.tape_stream, &block) == -1);
    assert(machine.tape_stream.position == 0);
    fault_after = 0;
    assert(zx48_tap_stream_next(&machine.tape_stream, &block) == 1);
    zx48_tap_stream_close(&machine.tape_stream);
    --image_size; /* Truncated payload is rejected before launch. */
    assert(mount_image() == -1 && !opened);
    reset_image();
    append_block(2, 0);
    cancelled = 1;
    assert(mount_image() == -1 && !opened);
    cancelled = 0;
    image[0] = 1;
    assert(mount_image() == -1 && !opened);
    image_size = 0;
    assert(mount_image() == -1 && !opened);
}

static void corpus_vdisk_path(char *buffer, size_t size, const char *name) {
    const char *root = getenv("ZXFUSION_CORPUS_DIR");
    if (!root || !*root) root = "external";
    snprintf(buffer, size, "%s/vdisk/%s", root, name);
}

static void prepare_rom(int model, int verify) {
    reset_image();
    append_block(6, 40); /* Four payload bytes, flag and parity. */
    assert(mount_image() == 0);
    machine.tape_size = image_size;
    machine.mode128 = model != 0;
    machine.mode_plus2 = model == 2;
    machine.mode_plus3 = model == 3;
    machine.paging = 0x13; /* ROM 1 and RAM bank 3. */
    machine.port1ffd = model == 3 ? 0x04 : 0; /* ROM 3 on +3. */
    char path[4096];
    corpus_vdisk_path(path, sizeof(path),
                      model == 3 ? "PLUS3.ROM" :
                      model == 2 ? "PLUS2.ROM" :
                      model == 1 ? "128.ROM" : "48.ROM");
    FILE *rom = fopen(path, "rb");
    assert(rom);
    size_t size = model == 3 ? 4 * 16384 : model ? 2 * 16384 : 16384;
    void *destination = model ? (void *)machine.rom128 : machine.memory;
    assert(fread(destination, 1, size, rom) == size);
    fclose(rom);
    machine.cpu.pc = 0x0556;
    machine.cpu.sp = 0x8000;
    memory_write(&machine, 0x8000, 0x34);
    memory_write(&machine, 0x8001, 0x12);
    machine.cpu.ix = 0xc000;
    machine.cpu.e = 4;
    machine.cpu.a = 255;
    machine.cpu.cf = !verify;
}

static void runtime_cases(void) {
    for (int model = 0; model < 4; ++model) {
        prepare_rom(model, 0);
        if (model) {
            machine.paging = 3; /* Same PC in ROM 0 must not consume TAP. */
            machine.port1ffd = 0;
            assert(fast_load_tape(&machine) == 0);
            assert(machine.tape_stream.position == 0);
            machine.paging = 0x13;
            machine.port1ffd = model == 3 ? 0x04 : 0;
        }
        assert(fast_load_tape(&machine) == 1 && machine.cpu.cf);
        assert(machine.cpu.pc == 0x1234 && machine.cpu.sp == 0x8002);
        assert(machine.cpu.ix == 0xc004 && machine.cpu.e == 0);
        for (unsigned int i = 0; i < 4; ++i)
            assert(memory_read(&machine, (uint16_t)(0xc000 + i)) == 41 + i);
        if (model) assert(machine.ram128[0][0] == 0 && machine.ram128[3][0] == 41);
        assert(!strcmp(last_event.result, "OK"));
        assert(zx48_tap_stream_rewind(&machine.tape_stream) == 0);
        machine.cpu.pc = 0x0556;
        machine.cpu.sp = 0x8000;
        machine.cpu.ix = 0xc000;
        machine.cpu.e = 4;
        machine.cpu.a = 255;
        machine.cpu.cf = 0;
        memory_write(&machine, 0xc001, 99);
        assert(fast_load_tape(&machine) == 1 && !machine.cpu.cf);
        assert(!strcmp(last_event.result, "VERIFY"));
        assert(memory_read(&machine, 0xc001) == 99);
        machine.cpu.pc = 0x0556;
        assert(fast_load_tape(&machine) == 1 && machine.tape_failed == 2);
        zx48_tap_stream_close(&machine.tape_stream);
    }
    prepare_rom(1, 0);
    machine.rom128[1][0x556] ^= 1;
    assert(fast_load_tape(&machine) == 1 && machine.tape_failed == 5);
    assert(machine.tape_stream.position == 0);
    zx48_tap_stream_close(&machine.tape_stream);
}

int main(void) {
    stream_cases();
    runtime_cases();
    puts("ZX48 streaming TAP: large files, short reads, errors, rewind, 48K/128K/+2/+3 LOAD/VERIFY passed");
    return 0;
}
