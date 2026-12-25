#ifndef ZX_VFS_H
#define ZX_VFS_H
#include "../boot/bootinfo.h"
/* Driver paths are local to the selected volume. Kernel calls are serialized
 * on the current single CPU; SMP requires locking this interface. */
typedef struct {
int (*select)(unsigned int volume);
int (*read_app)(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size);
int (*read_file)(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size);
int (*read_fixed_file)(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size);
int (*write_fixed_file)(const char *path, const void *buffer, zx_u32 size);
int (*replace_file)(const char *path, const void *buffer, zx_u32 size);
int (*set_file_metadata)(const char *path, unsigned int flags, unsigned int mode, unsigned int access_time, unsigned int modification_time);
int (*list_directory)(const char *path, char *names, unsigned char *is_directory, zx_u32 *file_sizes, zx_u32 max_entries);
int (*directory_exists)(const char *path);
int (*get_space)(const char *path, zx_u32 *free_bytes, zx_u32 *total_bytes);
int (*create_directory)(const char *path);
int (*delete_path)(const char *path);
int (*file_size)(const char *path, zx_u32 *size);
int (*read_at)(const char *path, zx_u32 offset, void *buffer, zx_u32 size);
int (*write_at)(const char *path, zx_u32 offset, const void *buffer, zx_u32 size);
int (*resize_file)(const char *path, zx_u32 size);
int (*move_file)(const char *, const char *);
int (*rename_path)(const char *, const char *);
/* Optional native metadata transfer between two volumes of this driver. */
int (*copy_metadata)(unsigned int, const char *, unsigned int, const char *);
} zx_vfs_driver;
int vfs_init(void);
int vfs_vdisk_available(void);
int vfs_home_available(void);
int vfs_read_app(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size);
int vfs_read_file(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size);
int vfs_read_fixed_file(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size);
int vfs_write_fixed_file(const char *path, const void *buffer, zx_u32 size);
int vfs_replace_file(const char *path, const void *buffer, zx_u32 size);
int vfs_set_file_metadata(const char *path, unsigned int flags, unsigned int mode, unsigned int access_time, unsigned int modification_time);
int vfs_list_directory(const char *path, char *names, unsigned char *is_directory, zx_u32 *file_sizes, zx_u32 max_entries);
int vfs_directory_exists(const char *path);
int vfs_get_space(const char *path, zx_u32 *free_bytes, zx_u32 *total_bytes);
int vfs_create_directory(const char *path);
int vfs_delete_path(const char *path);
int vfs_file_size(const char *path, zx_u32 *size);
int vfs_read_at(const char *path, zx_u32 offset, void *buffer, zx_u32 size);
int vfs_write_at(const char *path, zx_u32 offset, const void *buffer, zx_u32 size);
int vfs_copy_file(const char *, const char *);
int vfs_move_file(const char *, const char *);
int vfs_copy_file_overwrite(const char *, const char *);
int vfs_move_file_overwrite(const char *, const char *);
int vfs_rename_path(const char *, const char *);
int vfs_open(zx_u32 owner, const char *path, unsigned int flags);
int vfs_read(zx_u32 owner, int fd, void *buffer, zx_u32 size);
int vfs_write(zx_u32 owner, int fd, const void *buffer, zx_u32 size);
int vfs_resize(zx_u32 owner, int fd, zx_u32 size);
long long vfs_seek(zx_u32 owner, int fd, long long offset, unsigned int whence);
int vfs_close(zx_u32 owner, int fd);
void vfs_close_all(zx_u32 owner);
#endif
