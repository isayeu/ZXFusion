#ifndef ZX_OGG_STDIO_H
#define ZX_OGG_STDIO_H
#include <stddef.h>
typedef struct zx_ogg_file FILE;
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define EOF (-1)
FILE *fopen(const char *path, const char *mode);
int fclose(FILE *file);
size_t fread(void *pointer, size_t size, size_t count, FILE *file);
int fseek(FILE *file, long offset, int whence);
long ftell(FILE *file);
#endif
