#ifndef BCHK_SUMMARY_LIBC_H
#define BCHK_SUMMARY_LIBC_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "borrowck.h"

void *OWNER malloc(size_t size);
void *OWNER calloc(size_t count, size_t size) INIT(return(null));
void *OWNER aligned_alloc(size_t alignment, size_t size);
DESTROY void *OWNER realloc(void *OWNER p, size_t size) INVALIDATE(p);
DESTROY void free(void *OWNER p);
DESTROY void free_sized(void *OWNER p, size_t size);
DESTROY void free_aligned_sized(void *OWNER p, size_t alignment, size_t size);

EXITS void exit(int status);
EXITS void abort(void);
EXITS void _Exit(int status);
EXITS void quick_exit(int status);

typedef int (*bchk_compar)(const void *BORROW lhs, const void *BORROW rhs);
void qsort(void *MUT_BORROW base, size_t nmemb, size_t size, bchk_compar cmp)
    INVOKE(cmp) INVALIDATE(base);
void *BORROW bsearch(const void *BORROW key,
                     const void *BORROW base LIFETIME_BOUND(return),
                     size_t nmemb, size_t size, bchk_compar cmp)
    INVOKE(cmp);

void *BORROW memcpy(void *MUT_BORROW dest LIFETIME_BOUND(return),
                    const void *BORROW src, size_t n) BYTE_COPY(dest, src, n);
void *BORROW memmove(void *MUT_BORROW dest LIFETIME_BOUND(return),
                     const void *BORROW src, size_t n) BYTE_COPY(dest, src, n);
void *BORROW memset(void *MUT_BORROW dest LIFETIME_BOUND(return), int value,
                    size_t n) BYTE_FILL(dest, value, n);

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

extern FILE *MUT_BORROW stdin;
extern FILE *MUT_BORROW stdout;
extern FILE *MUT_BORROW stderr;

FILE *OWNER fopen(const char *BORROW pathname, const char *BORROW mode);
FILE *OWNER tmpfile(void);
DESTROY int fclose(FILE *OWNER stream);
int feof(FILE *BORROW stream);
int fflush(FILE *MUT_BORROW stream);
int fgetc(FILE *MUT_BORROW stream);
int fputc(int c, FILE *MUT_BORROW stream);
int fputs(const char *BORROW s, FILE *MUT_BORROW stream);

int printf(const char *BORROW format, ...) TRUST GLOBALS(writes(stdout[0]));
int fprintf(FILE *MUT_BORROW stream, const char *BORROW format, ...) TRUST;
int sprintf(FILE *MUT_BORROW dest, const char *BORROW format, ...) TRUST;
int snprintf(FILE *MUT_BORROW dest, size_t size, const char *BORROW format, ...) TRUST;

int scanf(const char *BORROW format, ...) TRUST GLOBALS(writes(stdin[0]));
int fscanf(FILE *MUT_BORROW stream, const char *BORROW format, ...) TRUST;
int sscanf(FILE *MUT_BORROW input, const char *BORROW format, ...) TRUST;

double fabs(double arg);
double floor(double arg);
#endif
