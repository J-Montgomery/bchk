#ifndef BCHK_SUMMARY_LIBC_H
#define BCHK_SUMMARY_LIBC_H

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <wchar.h>

#include "borrowck.h"

void *OWNER malloc(size_t size);
void *OWNER calloc(size_t count, size_t size) INIT(return(null));
void *OWNER aligned_alloc(size_t alignment, size_t size);
DESTROY void *OWNER realloc(void *OWNER p, size_t size) INVALIDATE(p);
DESTROY void free(void *OWNER p);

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
size_t strlen(const char *BORROW s);
int strcmp(const char *BORROW lhs, const char *BORROW rhs);
int strncmp(const char *BORROW lhs, const char *BORROW rhs, size_t n);
double strtod(const char *BORROW nptr,
              char *MUT_BORROW *MUT_BORROW endptr);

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
int putchar(int c);
int ferror(FILE *BORROW stream);
size_t fread(void *MUT_BORROW ptr, size_t size, size_t nmemb,
             FILE *MUT_BORROW stream) BYTE_FILL(ptr, 0, size);

int gettimeofday(struct timeval *MUT_BORROW tp, void *BORROW tzp);

int printf(const char *BORROW format, ...) TRUST GLOBALS(writes(stdout[0]));
int fprintf(FILE *MUT_BORROW stream, const char *BORROW format, ...) TRUST;
int sprintf(char *MUT_BORROW dest, const char *BORROW format, ...) TRUST;
int snprintf(char *MUT_BORROW dest, size_t size, const char *BORROW format, ...) TRUST;

int scanf(const char *BORROW format, ...) TRUST GLOBALS(writes(stdin[0]));
int fscanf(FILE *MUT_BORROW stream, const char *BORROW format, ...) TRUST;
int sscanf(const char *BORROW input, const char *BORROW format, ...) TRUST;

double fabs(double arg);
double floor(double arg);
double atan2(double y, double x);
long double atan2l(long double y, long double x);
double cos(double x);
double exp(double x);
double log(double x);
double log10(double x);
double pow(double x, double y);
double sin(double x);
double sqrt(double x);
double tan(double x);
#endif
