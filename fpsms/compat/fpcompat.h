/* Inclus de force (-include) devant chaque fichier du cœur : remplace ce que la libc de fpdoom pourrait ne pas fournir. */
#ifndef FPCOMPAT_H
#define FPCOMPAT_H
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
static inline void *fp_calloc(size_t n, size_t s) {
	void *p = malloc(n * s);
	if (p) memset(p, 0, n * s);
	return p;
}
extern int strcasecmp(const char *, const char *);
#define calloc fp_calloc
static inline int fp_memcmp(const void *a, const void *b, size_t n) {
	const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
	while (n--) { if (*x != *y) return *x < *y ? -1 : 1; x++; y++; }
	return 0;
}
#define memcmp fp_memcmp
#undef abs
#define abs(v) ((v) < 0 ? -(v) : (v))	/* pas de dépendance à la libc (le mode freestanding génère un appel) */
#define abort() exit(1)
#define assert(x) ((void)0)
#ifndef CHAR_BIT
#define CHAR_BIT 8
#endif
#ifndef INT_MAX
#define INT_MAX __INT_MAX__
#endif
#ifndef UINT_MAX
#define UINT_MAX (INT_MAX * 2U + 1U)
#endif
#endif
