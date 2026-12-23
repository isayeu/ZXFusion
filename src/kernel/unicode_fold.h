#ifndef ZX_UNICODE_FOLD_H_
#define ZX_UNICODE_FOLD_H_

#include "../boot/bootinfo.h"

/* Expand one Unicode scalar to its generated NFKD + case-fold sequence. */
zx_u32 zx_unicode_fold(zx_u32 codepoint, zx_u32 *output, zx_u32 capacity);

#endif
