#include "vfs.h"
#include "fat16.h"
#include "fat16.h"
#include "ahci.h"
#include "../abi/syscall.h"
static const zx_vfs_driver fat_driver = {
.select = fat16_select_volume,
.read_app = fat16_read_app,
.read_file = fat16_read_file,
.read_fixed_file = fat16_read_fixed_file,
.write_fixed_file = fat16_write_fixed_file,
.replace_file = fat16_replace_file,
.set_file_metadata = fat16_set_file_metadata,
.list_directory = fat16_list_directory,
.directory_exists = fat16_directory_exists,
.get_space = fat16_get_space,
.create_directory = fat16_create_directory,
.delete_path = fat16_delete_path,
.file_size = fat16_file_size,
.read_at = fat16_read_at,
.write_at = fat16_write_at,
.resize_file = fat16_resize_file,
.move_file = fat16_move_file, .rename_path = fat16_rename_path,
.copy_metadata = fat16_copy_metadata
};

typedef struct { const char *prefix; unsigned int disk; int readonly; const zx_vfs_driver *ops; } mount;
static mount mounts[] = {
    {"/MNT/VDISK", 1, 1, &fat_driver},
    {"/VDISK", 1, 1, &fat_driver},
    {"/HOME", 2, 0, &fat_driver},
    {"/", 0, 0, &fat_driver}
};
static int home_present;
enum { HANDLE_COUNT = 32, OWNER_LIMIT = 8 };
typedef struct { zx_u32 owner, position; unsigned int flags; char path[ZX_PATH_MAX]; } handle;
static handle handles[HANDLE_COUNT];
static int same(const char *a, const char *b) {
    while (*a && *a == *b) { ++a; ++b; } return *a == *b;
}
static int canonical(const char *path, char out[ZX_PATH_MAX]) {
    if (!path || *path != '/') return 0;
    unsigned int n = 0;
    while (*path && n < ZX_PATH_MAX - 1) {
        char c = *path++;
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        if (c == '/' && n && out[n-1] == '/') continue;
        out[n++] = c;
    }
    if (*path) return 0;
    if (n > 1 && out[n-1] == '/') --n;
    out[n] = 0;
    for (unsigned int i = 1; i < n; ++i)
        if (out[i-1] == '/' && out[i] == '.' &&
            (!out[i+1] || out[i+1] == '/' ||
             (out[i+1] == '.' && (!out[i+2] || out[i+2] == '/')))) return 0;
    return 1;
}
static mount *resolve(const char *path, char local[ZX_PATH_MAX]) {
    char name[ZX_PATH_MAX];
    if (!canonical(path, name)) return 0;
    for (unsigned int i = 0; i < sizeof(mounts)/sizeof(mounts[0]); ++i) {
        mount *m = &mounts[i];
        if (m->disk == 2 && !home_present) continue;
        unsigned int n = 0;
        while (m->prefix[n] && m->prefix[n] == name[n]) ++n;
        if (m->prefix[n] || (n > 1 && name[n] && name[n] != '/')) continue;
        const char *p = n == 1 ? name : name + n;
        if (!*p) p = "/";
        unsigned int j = 0;
        do { local[j] = p[j]; } while (p[j++]);
        return m->ops->select(m->disk) ? m : 0;
    }
    return 0;
}
static int busy(const char *path) {
    char name[ZX_PATH_MAX];
    if (!canonical(path, name)) return 1;
    for (unsigned int h = 0; h < HANDLE_COUNT; ++h) {
        if (!handles[h].owner) continue;
        unsigned int i = 0;
        while (name[i] && name[i] == handles[h].path[i]) ++i;
        if (!name[i] && (!handles[h].path[i] || handles[h].path[i] == '/')) return 1;
    }
    return 0;
}
int vfs_init(void) {
    if (!fat16_init()) return 0;
    home_present = ahci_disk_count() > 2;
    if (home_present && !fat16_select_volume(2)) return 0;
    return fat16_select_volume(0);
}
int vfs_vdisk_available(void) { return fat16_select_volume(1); }
int vfs_home_available(void) { return home_present; }
int vfs_read_app(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m) return 0;
 return m->ops->read_app(local, buffer, capacity, size);
}
int vfs_read_file(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m) return 0;
 return m->ops->read_file(local, buffer, capacity, size);
}
int vfs_read_fixed_file(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m) return 0;
 return m->ops->read_fixed_file(local, buffer, capacity, size);
}
int vfs_write_fixed_file(const char *path, const void *buffer, zx_u32 size) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m || m->readonly || local[1] == 0 || busy(path)) return 0;
 return m->ops->write_fixed_file(local, buffer, size);
}
int vfs_replace_file(const char *path, const void *buffer, zx_u32 size) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m || m->readonly || local[1] == 0 || busy(path)) return 0;
 return m->ops->replace_file(local, buffer, size);
}
int vfs_set_file_metadata(const char *path, unsigned int flags, unsigned int mode, unsigned int access_time, unsigned int modification_time) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m || m->readonly || local[1] == 0 || busy(path)) return 0;
 return m->ops->set_file_metadata(local, flags, mode, access_time, modification_time);
}
int vfs_list_directory(const char *path, char *names, unsigned char *is_directory, zx_u32 *file_sizes, zx_u32 max_entries) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m) return -1;
 int count = m->ops->list_directory(local, names, is_directory, file_sizes, max_entries);
 if (count < 0 || m->disk != 0 || !same(local, "/MNT") ||
     !vfs_vdisk_available()) return count;
 for (int i=0; i<count; ++i) if (same(names+i*16,"VDISK/")) return count;
 if ((zx_u32)count < max_entries) {
     static const char name[]="VDISK/";
     for (unsigned int i=0; i<sizeof(name); ++i) names[count*16+i]=name[i];
     is_directory[count]=1; file_sizes[count]=0; ++count;
 }
 return count;
}
int vfs_directory_exists(const char *path) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m) return 0;
 return m->ops->directory_exists(local);
}
int vfs_get_space(const char *path, zx_u32 *free_bytes, zx_u32 *total_bytes) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m) return 0;
 return m->ops->get_space(local, free_bytes, total_bytes);
}
int vfs_create_directory(const char *path) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m || m->readonly || local[1] == 0 || busy(path)) return 0;
 return m->ops->create_directory(local);
}
int vfs_delete_path(const char *path) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m || m->readonly || local[1] == 0 || busy(path)) return 0;
 return m->ops->delete_path(local);
}
int vfs_file_size(const char *path, zx_u32 *size) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m) return 0;
 return m->ops->file_size(local, size);
}
int vfs_read_at(const char *path, zx_u32 offset, void *buffer, zx_u32 size) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m) return -1;
 return m->ops->read_at(local, offset, buffer, size);
}
int vfs_write_at(const char *path, zx_u32 offset, const void *buffer, zx_u32 size) {
 char local[ZX_PATH_MAX]; mount *m = resolve(path, local);
 if (!m || m->readonly || local[1] == 0 || busy(path)) return -1;
 return m->ops->write_at(local, offset, buffer, size);
}

static int copy_file_impl(const char *source, const char *destination, int overwrite) {
    static unsigned char buffer[4096];
    char a[ZX_PATH_MAX], b[ZX_PATH_MAX];
    mount *src = resolve(source, a), *dst = resolve(destination, b);
    zx_u32 size, exists;
    if (!src || !dst || !a[1] || !b[1] || !vfs_file_size(source, &size)) return 0;
    if (overwrite) {
        if (src->disk == dst->disk && src->ops == dst->ops && same(a, b)) return 0;
        if (vfs_directory_exists(destination)) return 0;
    } else if (vfs_file_size(destination, &exists)) {
        return 0;
    }
    if (!vfs_replace_file(destination, 0, 0)) return 0;
    for (zx_u32 offset = 0; offset < size;) {
        zx_u32 count = size - offset;
        if (count > sizeof(buffer)) count = sizeof(buffer);
        if (vfs_read_at(source, offset, buffer, count) != (int)count ||
            vfs_write_at(destination, offset, buffer, count) != (int)count) {
            (void)vfs_delete_path(destination); return 0;
        }
        offset += count;
    }
    if (src->ops == dst->ops && src->ops->copy_metadata &&
        !src->ops->copy_metadata(src->disk, a, dst->disk, b)) {
        (void)vfs_delete_path(destination); return 0;
    }
    return 1;
}

int vfs_copy_file(const char *source, const char *destination) {
    return copy_file_impl(source, destination, 0);
}

int vfs_copy_file_overwrite(const char *source, const char *destination) {
    return copy_file_impl(source, destination, 1);
}

static int move_file_impl(const char *source, const char *destination, int overwrite) {
    char a[ZX_PATH_MAX], b[ZX_PATH_MAX];
    mount *src = resolve(source, a), *dst = resolve(destination, b);
    if (!src || !dst || src->readonly || dst->readonly || !a[1] || !b[1] ||
        busy(source) || busy(destination)) return 0;
    int same_volume = src->disk == dst->disk && src->ops == dst->ops;
    if (same_volume && same(a, b)) return 0;
    if (same_volume) {
        if (overwrite) {
            if (vfs_directory_exists(destination)) return 0;
            zx_u32 exists;
            if (vfs_file_size(destination, &exists) && !vfs_delete_path(destination))
                return 0;
        }
        return src->ops->move_file(a, b);
    }
    return (overwrite ? vfs_copy_file_overwrite(source, destination) :
                        vfs_copy_file(source, destination)) && vfs_delete_path(source);
}

int vfs_move_file(const char *source, const char *destination) {
    return move_file_impl(source, destination, 0);
}

int vfs_move_file_overwrite(const char *source, const char *destination) {
    return move_file_impl(source, destination, 1);
}

int vfs_rename_path(const char *source, const char *destination) {
    char a[ZX_PATH_MAX], b[ZX_PATH_MAX];
    mount *src = resolve(source, a), *dst = resolve(destination, b);
    if (!src || !dst || src->readonly || dst->readonly || !a[1] || !b[1] ||
        busy(source) || busy(destination) || src->disk != dst->disk || src->ops != dst->ops)
        return 0;
    return src->ops->rename_path(a, b);
}
static handle *get_handle(zx_u32 owner, int fd) {
    if (!owner || fd < 3 || fd >= HANDLE_COUNT + 3 || handles[fd-3].owner != owner) return 0;
    return &handles[fd-3];
}
int vfs_open(zx_u32 owner, const char *path, unsigned int flags) {
    char name[ZX_PATH_MAX], local[ZX_PATH_MAX];
    if (!owner || !canonical(path, name) || flags & ~31u || !(flags & 3u) ||
        ((flags & (ZX_O_CREATE | ZX_O_TRUNC | ZX_O_APPEND)) && !(flags & ZX_O_WRITE))) return -1;
    mount *m = resolve(name, local);
    if (!m || ((flags & ZX_O_WRITE) && m->readonly)) return -1;
    int slot = -1; unsigned int count = 0;
    for (unsigned int i = 0; i < HANDLE_COUNT; ++i) {
        if (!handles[i].owner) { if (slot < 0) slot = (int)i; continue; }
        if (handles[i].owner == owner) ++count;
        if (same(handles[i].path, name) && ((handles[i].flags | flags) & ZX_O_WRITE)) return -1;
    }
    if (slot < 0 || count == OWNER_LIMIT) return -1;
    zx_u32 size;
    if (!m->ops->file_size(local, &size)) {
        if (!(flags & ZX_O_CREATE) || !local[1] || !m->ops->replace_file(local, 0, 0)) return -1;
        size = 0;
    } else {
        /* A zero-length write validates the driver's write permission without
         * modifying data, before granting a writable descriptor. */
        if ((flags & ZX_O_WRITE) && m->ops->write_at(local, 0, 0, 0) < 0) return -1;
        if (flags & ZX_O_TRUNC) {
            if (!m->ops->replace_file(local, 0, 0)) return -1;
            size = 0;
        }
    }
    handle *h = &handles[slot];
    h->owner = owner; h->flags = flags; h->position = flags & ZX_O_APPEND ? size : 0;
    for (unsigned int i = 0; i < sizeof(name); ++i) { h->path[i] = name[i]; if (!name[i]) break; }
    return slot + 3;
}
int vfs_read(zx_u32 owner, int fd, void *buffer, zx_u32 size) {
    handle *h = get_handle(owner, fd);
    if (!h || !(h->flags & ZX_O_READ) || size > ZX_FILE_IO_MAX) return -1;
    int count = vfs_read_at(h->path, h->position, buffer, size);
    if (count > 0) h->position += (zx_u32)count;
    return count;
}
int vfs_write(zx_u32 owner, int fd, const void *buffer, zx_u32 size) {
    handle *h = get_handle(owner, fd);
    char local[ZX_PATH_MAX];
    if (!h || !(h->flags & ZX_O_WRITE) || size > ZX_FILE_IO_MAX) return -1;
    mount *m = resolve(h->path, local);
    if (!m || m->readonly) return -1;
    if ((h->flags & ZX_O_APPEND) && !m->ops->file_size(local, &h->position)) return -1;
    int count = m->ops->write_at(local, h->position, buffer, size);
    if (count > 0) h->position += (zx_u32)count;
    return count;
}
int vfs_resize(zx_u32 owner, int fd, zx_u32 size) {
    handle *h = get_handle(owner, fd);
    char local[ZX_PATH_MAX];
    if (!h || !(h->flags & ZX_O_WRITE)) return 0;
    mount *m = resolve(h->path, local);
    if (!m || m->readonly) return 0;
    for (unsigned int i = 0; i < HANDLE_COUNT; ++i)
        if (handles[i].owner && &handles[i] != h && same(handles[i].path, h->path))
            return 0;
    return m->ops->resize_file(local, size);
}

long long vfs_seek(zx_u32 owner, int fd, long long offset, unsigned int whence) {
    handle *h = get_handle(owner, fd);
    zx_u32 size;
    if (!h || whence > ZX_SEEK_END || !vfs_file_size(h->path, &size)) return -1;
    long long base = whence == ZX_SEEK_SET ? 0 : whence == ZX_SEEK_CUR ? h->position : size;
    if (offset < -base || offset > (long long)size - base) return -1;
    h->position = (zx_u32)(base + offset);
    return h->position;
}
int vfs_close(zx_u32 owner, int fd) {
    handle *h = get_handle(owner, fd);
    if (!h) return -1;
    h->owner = 0; return 0;
}
void vfs_close_all(zx_u32 owner) {
    for (unsigned int i = 0; i < HANDLE_COUNT; ++i)
        if (handles[i].owner == owner) handles[i].owner = 0;
}
