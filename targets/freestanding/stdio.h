/* Minimal freestanding <stdio.h> for ViNext wasm capsules (v9.1). */
#ifndef _VN_STDIO_H
#define _VN_STDIO_H
#include <stddef.h>
#include <stdarg.h>
typedef struct _vn_FILE FILE;
extern FILE *const stdin;
extern FILE *const stdout;
extern FILE *const stderr;
#define EOF (-1)
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
FILE *fopen(const char *p, const char *m);
FILE *fdopen(int fd, const char *m);
int fclose(FILE *f);
int fflush(FILE *f);
int fileno(FILE *f);
int fsync(int fd);
char *fgets(char *s, int n, FILE *f);
int fgetc(FILE *f);
int fputc(int c, FILE *f);
size_t fread(void *p, size_t sz, size_t n, FILE *f);
size_t fwrite(const void *p, size_t sz, size_t n, FILE *f);
int fseek(FILE *f, long o, int w);
long ftell(FILE *f);
int fprintf(FILE *f, const char *fmt, ...);
int printf(const char *fmt, ...);
int puts(const char *s);
int putchar(int c);
int remove(const char *p);
int rename(const char *a, const char *b);
int snprintf(char *b, size_t c, const char *fmt, ...);
int sprintf(char *b, const char *fmt, ...);
int vsnprintf(char *b, size_t c, const char *fmt, va_list ap);
int vsprintf(char *b, const char *fmt, va_list ap);
int sscanf(const char *s, const char *fmt, ...);
#endif
