#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/kernel/vfs.h"
#include "../src/abi/syscall.h"

static FILE *disks[3];
static unsigned int disk_count = 3;
unsigned int ahci_disk_count(void) { return disk_count; }
int ahci_read_sector_on(unsigned int disk, zx_u64 lba, void *buffer) {
    return disk < 3 && !fseek(disks[disk], (long)(lba * 512), SEEK_SET) &&
        fread(buffer, 1, 512, disks[disk]) == 512;
}
int ahci_write_sector_on(unsigned int disk, zx_u64 lba, const void *buffer) {
    assert(disk != 1);
    return disk < 3 && !fseek(disks[disk], (long)(lba * 512), SEEK_SET) &&
        fwrite(buffer, 1, 512, disks[disk]) == 512;
}
int ahci_flush_cache(void) {
    for (unsigned int i = 0; i < 3; ++i) if (fflush(disks[i])) return 0;
    return 1;
}
int main(int argc, char **argv) {
    assert(argc == 4);
    for (int i = 0; i < 3; ++i) { disks[i] = fopen(argv[i+1], "r+b"); assert(disks[i]); }
    assert(vfs_init() && vfs_home_available() && vfs_vdisk_available());
    assert(vfs_create_directory("/HOME/VFSCHECK"));
    const char *path = "/HOME/VFSCHECK/LARGE.BIN";
    unsigned char data[4096], out[4096];
    int fd = vfs_open(11, path, ZX_O_READ | ZX_O_WRITE | ZX_O_CREATE);
    assert(fd >= 3);
    assert(vfs_read(12, fd, out, 1) == -1);
    assert(vfs_open(12, path, ZX_O_READ) == -1);
    assert(!vfs_delete_path(path));
    assert(!vfs_rename_path("/HOME/VFSCHECK", "/HOME/RENAMED"));
    assert(!vfs_replace_file(path, "bad", 3));
    for (unsigned int page = 0; page < 80; ++page) {
        for (unsigned int i = 0; i < sizeof(data); ++i) data[i] = (unsigned char)(page + i);
        assert(vfs_write(11, fd, data, sizeof(data)) == sizeof(data));
    }
    assert(vfs_seek(11, fd, 0, ZX_SEEK_END) == 327680);
    assert(vfs_seek(11, fd, 1, ZX_SEEK_END) == -1);
    assert(vfs_seek(11, fd, -327681, ZX_SEEK_CUR) == -1);
    assert(vfs_seek(11, fd, 0, ZX_SEEK_SET) == 0);
    for (unsigned int page = 0; page < 80; ++page) {
        assert(vfs_read(11, fd, out, sizeof(out)) == sizeof(out));
        for (unsigned int i = 0; i < sizeof(out); ++i) assert(out[i] == (unsigned char)(page + i));
    }
    assert(vfs_read(11, fd, out, 1) == 0);
    assert(vfs_seek(11, fd, 509, ZX_SEEK_SET) == 509);
    assert(vfs_write(11, fd, "across sector", 13) == 13);
    assert(vfs_seek(11, fd, 509, ZX_SEEK_SET) == 509);
    assert(vfs_read(11, fd, out, 13) == 13 && !memcmp(out, "across sector", 13));
    vfs_close_all(11);
    assert(vfs_close(11, fd) == -1);
    assert(vfs_copy_file(path, "/HOME/VFSCHECK/COPY.BIN"));
    assert(!vfs_copy_file(path, "/HOME/VFSCHECK/COPY.BIN"));
    assert(vfs_rename_path(path, "/HOME/VFSCHECK/RENAMED.BIN"));
    assert(vfs_move_file("/HOME/VFSCHECK/RENAMED.BIN", "/TMP/VFSMOVE.BIN"));
    assert(vfs_move_file("/TMP/VFSMOVE.BIN", path));
    assert(vfs_replace_file("/HOME/VFSCHECK/ATOM.BIN", "atomic", 6));
    assert(vfs_replace_file("/HOME/VFSCHECK/ATOM.BIN", "next", 4));
    assert(vfs_open(11, "/MNT/VDISK/FAIL.BIN", ZX_O_WRITE | ZX_O_CREATE) == -1);
    assert(vfs_open(11, "/VDISK/FAIL.BIN", ZX_O_WRITE | ZX_O_CREATE) == -1);
    assert(vfs_init());
    zx_u32 size;
    assert(vfs_file_size(path, &size) && size == 327680);
    fd = vfs_open(11, path, ZX_O_WRITE | ZX_O_APPEND);
    assert(fd >= 3 && vfs_seek(11, fd, 0, ZX_SEEK_SET) == 0);
    assert(vfs_write(11, fd, "!", 1) == 1);
    assert(vfs_close(11, fd) == 0);
    assert(vfs_file_size(path, &size) && size == 327681);
    assert(vfs_set_file_metadata(path, 4, 0444, 0, 0));
    assert(vfs_open(11, path, ZX_O_WRITE) == -1);
    assert(vfs_open(11, path, ZX_O_WRITE | ZX_O_TRUNC) == -1);
    assert(vfs_copy_file(path, "/TMP/READONLY.BIN"));
    assert(vfs_open(11, "/TMP/READONLY.BIN", ZX_O_WRITE) == -1);
    assert(vfs_delete_path("/TMP/READONLY.BIN"));
    assert(vfs_delete_path(path));
    assert(vfs_delete_path("/HOME/VFSCHECK/COPY.BIN"));
    assert(vfs_delete_path("/HOME/VFSCHECK/ATOM.BIN"));
    assert(vfs_delete_path("/HOME/VFSCHECK"));
    disk_count = 2;
    assert(vfs_init() && !vfs_home_available());
    assert(vfs_directory_exists("/HOME"));
    for (int i = 0; i < 3; ++i) fclose(disks[i]);
    puts("VFS PASS: mount routing, owners, busy paths, 320 KiB I/O, seek, copy/move, append, remount, read-only metadata");
}
