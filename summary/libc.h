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

char *OWNER strdup(const char *BORROW s);
char *OWNER strndup(const char *BORROW s, size_t n);

char *BORROW strcpy(char *MUT_BORROW dest LIFETIME_BOUND(return),
                    const char *BORROW src);
char *BORROW strncpy(char *MUT_BORROW dest LIFETIME_BOUND(return),
                     const char *BORROW src, size_t n);
char *BORROW strcat(char *MUT_BORROW dest LIFETIME_BOUND(return),
                    const char *BORROW src);
char *BORROW strchr(const char *BORROW s LIFETIME_BOUND(return), int c);
char *BORROW strrchr(const char *BORROW s LIFETIME_BOUND(return), int c);
char *BORROW strstr(const char *BORROW haystack LIFETIME_BOUND(return),
                    const char *BORROW needle);
char *BORROW strpbrk(const char *BORROW s LIFETIME_BOUND(return),
                     const char *BORROW accept);

char *BORROW getenv(const char *BORROW name) GLOBALS(returns(@env));
char *BORROW strerror(int errnum) GLOBALS(returns(@strerror));

#endif
