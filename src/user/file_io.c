#include "zxos.h"

/* Internal non-blocking syscall; public zx_wait() below polls via zx_sleep. */
int zx_wait_once(int pid, zx_process_status *status);

int zx_wait(int pid, zx_process_status *status) {
    if (pid < 0) pid = 0;
    for (;;) {
        int result = zx_wait_once(pid, status);
        if (result != 0) return result;
        (void)zx_sleep(1);
    }
}

int zx_get_argv_string(unsigned int index, char *buffer, zx_size_t capacity) {
    char arguments[256];
    if (!buffer || capacity == 0) return -1;
    int length = zx_get_argv(arguments, sizeof(arguments));
    if (length < 0) return -1;
    unsigned int total = (unsigned int)length;
    unsigned int offset = 0;
    unsigned int current = 0;
    while (offset + 1 < total) {
        unsigned int string_length = 0;
        while (offset + string_length < total &&
               arguments[offset + string_length])
            ++string_length;
        if (current == index) {
            if (string_length == 0) return 0;
            if ((zx_size_t)string_length + 1 > capacity) return -1;
            for (unsigned int i = 0; i < string_length; ++i)
                buffer[i] = arguments[offset + i];
            buffer[string_length] = '\0';
            return (int)string_length;
        }
        if (offset + string_length >= total) break;
        offset += string_length + 1;
        ++current;
    }
    return 0;
}

/* Preserve the whole-file SDK contract while using process-owned handles.
 * Atomic replacement remains a separate operation; do not turn it into
 * truncate/write, which would expose incomplete files to other readers. */
int zx_read_file(const char *path, char *buffer, zx_size_t capacity) {
    if (!buffer || !capacity || capacity > ZX_SYS_READ_LARGE_MAX) return -1;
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
