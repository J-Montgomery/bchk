#ifndef BCHK_SUMMARY_LIBC_H
#define BCHK_SUMMARY_LIBC_H

#include <stddef.h>

#include "borrowck.h"

void *OWNER malloc(size_t size);
void *OWNER calloc(size_t count, size_t size);
void *OWNER aligned_alloc(size_t alignment, size_t size);
DESTROY void free(void *OWNER p);
DESTROY void free_sized(void *OWNER p, size_t size);
DESTROY void free_aligned_sized(void *OWNER p, size_t alignment,
                                size_t size);

#endif
