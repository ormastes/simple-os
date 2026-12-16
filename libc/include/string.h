/*
 * SimpleOS <string.h> — string and memory operations
 */

#ifndef _SIMPLEOS_STRING_H
#define _SIMPLEOS_STRING_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>

#ifndef NULL
#define NULL ((void *)0)
#endif

/* Memory operations */
void *memcpy(void *dest, const void *src, size_t n);
void *memmove(void *dest, const void *src, size_t n);
void *memset(void *s, int c, size_t n);
int   memcmp(const void *s1, const void *s2, size_t n);
void *memchr(const void *s, int c, size_t n);

/* String length */
size_t strlen(const char *s);
size_t strnlen(const char *s, size_t maxlen);

/* String copy */
char *strcpy(char *dest, const char *src);
char *strncpy(char *dest, const char *src, size_t n);
char *strdup(const char *s);
char *strndup(const char *s, size_t n);

/* String comparison */
int strcmp(const char *s1, const char *s2);
int strncmp(const char *s1, const char *s2, size_t n);
int strcasecmp(const char *s1, const char *s2);
int strncasecmp(const char *s1, const char *s2, size_t n);

/* String concatenation */
char *strcat(char *dest, const char *src);
char *strncat(char *dest, const char *src, size_t n);

/* String search */
char  *strchr(const char *s, int c);
char  *strrchr(const char *s, int c);
char  *strstr(const char *haystack, const char *needle);
char  *strcasestr(const char *haystack, const char *needle);
char  *strtok(char *str, const char *delim);
char  *strtok_r(char *str, const char *delim, char **saveptr);
size_t strspn(const char *s, const char *accept);
/* strpbrk was missing while src/runtime/runtime_native.c:9899 calls it — the
 * implicit declaration made it return int, so the result was then assigned to a
 * `const char *` ("incompatible integer to pointer conversion"), which on a
 * 64-bit target truncates a pointer to 32 bits. That is a miscompile waiting to
 * happen, not merely a warning; it blocked the SimpleOS runtime cross-compile. */
char  *strpbrk(const char *s, const char *accept);
size_t strcspn(const char *s, const char *reject);

/* Reverse memory search */
void *memrchr(const void *s, int c, size_t n);

/* BSD string functions (used by LLVM internals) */
size_t strlcpy(char *dst, const char *src, size_t dstsize);
size_t strlcat(char *dst, const char *src, size_t dstsize);

/* Error string */
char *strerror(int errnum);
int   strerror_r(int errnum, char *buf, size_t buflen);

#ifdef __cplusplus
}
#endif

#endif /* _SIMPLEOS_STRING_H */
