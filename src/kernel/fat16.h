#ifndef ZX_FUSION_FAT16_H
#define ZX_FUSION_FAT16_H

#include "../boot/bootinfo.h"

#define ZX_PATH_MAX 256u
#define ZX_NAME_MAX 256u

int fat16_init(void);
int fat16_select_volume(unsigned int disk);
int fat16_file_size(const char *path, zx_u32 *size);
int fat16_read_at(const char *path, zx_u32 offset, void *buffer, zx_u32 size);
int fat16_write_at(const char *path, zx_u32 offset, const void *buffer, zx_u32 size);
int fat16_resize_file(const char *path, zx_u32 size);
int fat16_vdisk_available(void);
int fat16_read_app(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size);
int fat16_read_fixed_file(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size);
int fat16_write_fixed_file(const char *path, const void *buffer, zx_u32 size);
int fat16_replace_file(const char *path, const void *buffer, zx_u32 size);
int fat16_set_file_metadata(const char *path, unsigned int flags,
                            unsigned int mode, unsigned int access_time,
                            unsigned int modification_time);
int fat16_read_file(const char *path, void *buffer, zx_u32 capacity, zx_u32 *size);
int fat16_list_directory(const char *path, char *names, unsigned char *is_directory,
                         zx_u32 *file_sizes, zx_u32 max_entries);
int fat16_directory_exists(const char *path);
int fat16_get_space(const char *path, zx_u32 *free_bytes, zx_u32 *total_bytes);
int fat16_copy_file(const char *source, const char *destination);
int fat16_move_file(const char *source, const char *destination);
int fat16_rename_path(const char *source, const char *destination);
int fat16_create_directory(const char *path);
int fat16_delete_path(const char *path);

int fat16_copy_metadata(unsigned int source_disk, const char *source,
                        unsigned int destination_disk, const char *destination);

#endif
