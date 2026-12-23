/* Minimal C runtime used by the vendored Tremor/libogg sources.
 * The decoder needs allocation, sorting, string helpers, errno and a few
 * stdio symbols (the latter only to satisfy unused vorbisfile entry points;
 * PLAYWAV uses ov_open_callbacks with its own ZX file callbacks). */

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <errno.h>

#define OGG_HEAP_SIZE (2u * 1024u * 1024u)
#define OGG_HEAP_ALIGN 16u

typedef struct ogg_heap_block {
    size_t size;
    struct ogg_heap_block *next;
    struct ogg_heap_block *prev;
    unsigned int free;
} ogg_heap_block;

static unsigned char ogg_heap[OGG_HEAP_SIZE] __attribute__((aligned(16)));
static ogg_heap_block *ogg_heap_head;
static int ogg_heap_ready;

static void ogg_heap_init(void) {
    if (ogg_heap_ready) return;
    ogg_heap_head = (ogg_heap_block *)ogg_heap;
    ogg_heap_head->size = OGG_HEAP_SIZE - sizeof(ogg_heap_block);
    ogg_heap_head->next = 0;
    ogg_heap_head->prev = 0;
    ogg_heap_head->free = 1;
    ogg_heap_ready = 1;
}

static size_t ogg_heap_align(size_t size) {
    if (size > (size_t)-1 - (OGG_HEAP_ALIGN - 1u)) return 0;
    return (size + OGG_HEAP_ALIGN - 1u) & ~(size_t)(OGG_HEAP_ALIGN - 1u);
}

static void ogg_heap_split(ogg_heap_block *block, size_t need) {
    if (block->size < need + sizeof(ogg_heap_block) + OGG_HEAP_ALIGN) return;
    ogg_heap_block *next = (ogg_heap_block *)
        ((unsigned char *)block + sizeof(ogg_heap_block) + need);
    next->size = block->size - need - sizeof(ogg_heap_block);
    next->next = block->next;
    next->prev = block;
    next->free = 1;
    if (next->next) next->next->prev = next;
    block->size = need;
    block->next = next;
}

void *malloc(size_t size) {
    ogg_heap_init();
    size_t need = ogg_heap_align(size);
    if (need == 0) need = OGG_HEAP_ALIGN;
    for (ogg_heap_block *block = ogg_heap_head; block; block = block->next) {
        if (!block->free || block->size < need) continue;
        ogg_heap_split(block, need);
        block->free = 0;
        return (void *)((unsigned char *)block + sizeof(ogg_heap_block));
    }
    return 0;
}

void free(void *pointer) {
    if (!pointer) return;
    ogg_heap_block *block = (ogg_heap_block *)
        ((unsigned char *)pointer - sizeof(ogg_heap_block));
    block->free = 1;
    if (block->next && block->next->free) {
        ogg_heap_block *next = block->next;
        block->size += sizeof(ogg_heap_block) + next->size;
        block->next = next->next;
        if (block->next) block->next->prev = block;
    }
    if (block->prev && block->prev->free) {
        ogg_heap_block *previous = block->prev;
        previous->size += sizeof(ogg_heap_block) + block->size;
        previous->next = block->next;
        if (previous->next) previous->next->prev = previous;
    }
}

void *realloc(void *pointer, size_t size) {
    if (!pointer) return malloc(size);
    if (size == 0) {
        free(pointer);
        return 0;
    }
    size_t need = ogg_heap_align(size);
    if (need == 0) need = OGG_HEAP_ALIGN;
    ogg_heap_block *block = (ogg_heap_block *)
        ((unsigned char *)pointer - sizeof(ogg_heap_block));
    if (block->size >= need) return pointer;
    if (block->next && block->next->free &&
        block->size + sizeof(ogg_heap_block) + block->next->size >= need) {
        ogg_heap_block *next = block->next;
        block->size += sizeof(ogg_heap_block) + next->size;
        block->next = next->next;
        if (block->next) block->next->prev = block;
        ogg_heap_split(block, need);
        return pointer;
    }
    void *replacement = malloc(size);
    if (!replacement) return 0;
    size_t copy = block->size < size ? block->size : size;
    memcpy(replacement, pointer, copy);
    free(pointer);
    return replacement;
}

void *calloc(size_t count, size_t size) {
    if (count != 0 && size > (size_t)-1 / count) return 0;
    size_t total = count * size;
    void *pointer = malloc(total);
    if (pointer) memset(pointer, 0, total);
    return pointer;
}

static void ogg_swap(unsigned char *left, unsigned char *right, size_t size) {
    for (size_t i = 0; i < size; ++i) {
        unsigned char temporary = left[i];
        left[i] = right[i];
        right[i] = temporary;
    }
}

static void ogg_sift(unsigned char *base, size_t root, size_t end, size_t size,
                     int (*compare)(const void *, const void *)) {
    while (root * 2u + 1u < end) {
        size_t child = root * 2u + 1u;
        if (child + 1u < end &&
            compare(base + (child + 1u) * size, base + child * size) > 0)
            ++child;
        if (compare(base + root * size, base + child * size) >= 0) return;
        ogg_swap(base + root * size, base + child * size, size);
        root = child;
    }
}

void qsort(void *base, size_t count, size_t size,
           int (*compare)(const void *, const void *)) {
    if (!base || !compare || count < 2u || size == 0) return;
    unsigned char *bytes = (unsigned char *)base;
    for (size_t start = count / 2u; start > 0; --start)
        ogg_sift(bytes, start - 1u, count, size, compare);
    for (size_t end = count; end > 1u; --end) {
        ogg_swap(bytes, bytes + (end - 1u) * size, size);
        ogg_sift(bytes, 0, end - 1u, size, compare);
    }
}

void *memset(void *destination, int value, size_t count) {
    unsigned char *bytes = (unsigned char *)destination;
    for (size_t i = 0; i < count; ++i) bytes[i] = (unsigned char)value;
    return destination;
}

void *memmove(void *destination, const void *source, size_t count) {
    unsigned char *to = (unsigned char *)destination;
    const unsigned char *from = (const unsigned char *)source;
    if (to < from) {
        for (size_t i = 0; i < count; ++i) to[i] = from[i];
    } else if (to > from) {
        for (size_t i = count; i > 0; --i) to[i - 1u] = from[i - 1u];
    }
    return destination;
}

int memcmp(const void *left, const void *right, size_t count) {
    const unsigned char *a = (const unsigned char *)left;
    const unsigned char *b = (const unsigned char *)right;
    for (size_t i = 0; i < count; ++i) {
        if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    }
    return 0;
}

void *memchr(const void *pointer, int value, size_t count) {
    const unsigned char *bytes = (const unsigned char *)pointer;
    for (size_t i = 0; i < count; ++i)
        if (bytes[i] == (unsigned char)value) return (void *)(bytes + i);
    return 0;
}

size_t strlen(const char *text) {
    size_t length = 0;
    while (text[length]) ++length;
    return length;
}

int strcmp(const char *left, const char *right) {
    while (*left && *left == *right) { ++left; ++right; }
    return (unsigned char)*left < (unsigned char)*right ? -1 :
           (unsigned char)*left > (unsigned char)*right ? 1 : 0;
}

int strncmp(const char *left, const char *right, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        unsigned char a = (unsigned char)left[i];
        unsigned char b = (unsigned char)right[i];
        if (a != b) return a < b ? -1 : 1;
        if (a == 0) break;
    }
    return 0;
}

char *strcpy(char *destination, const char *source) {
    char *result = destination;
    while ((*destination++ = *source++) != 0) {}
    return result;
}

char *strncpy(char *destination, const char *source, size_t count) {
    size_t i = 0;
    for (; i < count && source[i]; ++i) destination[i] = source[i];
    for (; i < count; ++i) destination[i] = 0;
    return destination;
}

char *strcat(char *destination, const char *source) {
    char *end = destination + strlen(destination);
    while ((*end++ = *source++) != 0) {}
    return destination;
}

char *strchr(const char *text, int value) {
    for (;; ++text) {
        if (*text == (char)value) return (char *)text;
        if (*text == 0) return 0;
    }
}

char *strrchr(const char *text, int value) {
    const char *last = 0;
    for (;; ++text) {
        if (*text == (char)value) last = text;
        if (*text == 0) return (char *)last;
    }
}

int abs(int value) { return value < 0 ? -value : value; }
long labs(long value) { return value < 0 ? -value : value; }

int toupper(int value) {
    return value >= 'a' && value <= 'z' ? value - 'a' + 'A' : value;
}

int tolower(int value) {
    return value >= 'A' && value <= 'Z' ? value - 'A' + 'a' : value;
}

int isalpha(int value) {
    return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z');
}

int isdigit(int value) { return value >= '0' && value <= '9'; }
int isspace(int value) {
    return value == ' ' || value == '\t' || value == '\n' ||
           value == '\r' || value == '\f' || value == '\v';
}

int errno;

FILE *fopen(const char *path, const char *mode) {
    (void)path; (void)mode; return 0;
}

int fclose(FILE *file) { (void)file; return -1; }

size_t fread(void *pointer, size_t size, size_t count, FILE *file) {
    (void)pointer; (void)size; (void)count; (void)file; return 0;
}

int fseek(FILE *file, long offset, int whence) {
    (void)file; (void)offset; (void)whence; return -1;
}

long ftell(FILE *file) { (void)file; return -1; }
