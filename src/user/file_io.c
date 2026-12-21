#include "zxos.h"

/* Preserve the whole-file SDK contract while using process-owned handles.
 * Atomic replacement remains a separate operation; do not turn it into
 * truncate/write, which would expose incomplete files to other readers. */
int zx_read_file(const char *path, char *buffer, zx_size_t capacity) {
    if (!buffer || !capacity || capacity > ZX_SYS_READ_MAX) return -1;
    int fd = zx_file_open(path, ZX_O_READ);
    if (fd < 0) return -1;
    long long length = zx_file_seek(fd, 0, ZX_SEEK_END);
    if (length < 0 || (zx_size_t)length > capacity || zx_file_seek(fd, 0, ZX_SEEK_SET) < 0) {
        zx_file_close(fd); return -1;
    }
    unsigned int offset = 0;
    while (offset < (unsigned int)length) {
        unsigned int count = (unsigned int)length - offset;
        if (count > ZX_FILE_IO_MAX) count = ZX_FILE_IO_MAX;
        int read = zx_file_read(fd, buffer + offset, count);
        if (read <= 0) { zx_file_close(fd); return -1; }
        offset += (unsigned int)read;
    }
    if (zx_file_close(fd) < 0) return -1;
    return (int)offset;
}
