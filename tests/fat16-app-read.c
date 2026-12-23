#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/kernel/vfs.h"
#include "../src/abi/syscall.h"

static FILE *disk;

unsigned int ahci_disk_count(void) { return 1; }
int ahci_read_sector_on(unsigned int device, zx_u64 lba, void *buffer) {
    return device == 0 && !fseek(disk, (long)(lba * 512u), SEEK_SET) &&
        fread(buffer, 1, 512, disk) == 512;
}
int ahci_write_sector_on(unsigned int device, zx_u64 lba, const void *buffer) {
    (void)device; (void)lba; (void)buffer;
    return 0;
}
int ahci_flush_cache(void) { return fflush(disk) == 0; }

int main(int argc, char **argv) {
    unsigned char image[512 * 1024];
    zx_u32 size = 0;
    assert(argc == 2);
    disk = fopen(argv[1], "rb");
    assert(disk && vfs_init());
    int app_ok = vfs_read_app("/USR/BIN/SSHD.ELF", image, sizeof(image), &size);
    assert(app_ok);
    int app_short = vfs_read_app("/USR/BIN/SSHD", image, sizeof(image), &size);
    assert(app_short);
    assert(size > 64 && image[0] == 0x7f && image[1] == 'E' &&
           image[2] == 'L' && image[3] == 'F');
    assert(vfs_read_app("/USR/BIN/ZX48.ELF", image, sizeof(image), &size));
    assert(size > 64 && image[0] == 0x7f && image[1] == 'E' &&
           image[2] == 'L' && image[3] == 'F');
    fclose(disk);
    puts("FAT16 app reads: SSHD.ELF and ZX48.ELF loaded from the system image");
    return 0;
}
