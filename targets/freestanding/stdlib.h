/* Minimal freestanding <stdlib.h> for ViNext wasm capsules (v9.1). */
#ifndef _VN_STDLIB_H
#define _VN_STDLIB_H
#include <stddef.h>
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
void *malloc(size_t n);
void free(void *p);
void *calloc(size_t a, size_t b);
void *realloc(void *p, size_t n);
int abs(int v);
long labs(long v);
int atoi(const char *s);
long atol(const char *s);
long strtol(const char *s, char **end, int base);
long long strtoll(const char *s, char **end, int base);
unsigned long strtoul(const char *s, char **end, int base);
unsigned long long strtoull(const char *s, char **end, int base);
void qsort(void *b, size_t n, size_t w, int (*cmp)(const void *, const void *));
_Noreturn void abort(void);
_Noreturn void exit(int code);
#endif
