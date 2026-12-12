/* Inclus de force (-include) devant chaque fichier du cœur Handy : remplace ce que la libc de
 * fpdoom pourrait ne pas fournir (calloc, strlcpy, strlcat). */
#ifndef FPCOMPAT_H
#define FPCOMPAT_H
#include <stdlib.h>
#include <string.h>
static inline void *fp_calloc(size_t n, size_t s) {
	void *p = malloc(n * s);
	if (p) memset(p, 0, n * s);
	return p;
}
static inline size_t fp_strlcpy(char *d, const char *s, size_t n) {
	size_t l = strlen(s);
	if (n) { size_t c = l < n - 1 ? l : n - 1; memcpy(d, s, c); d[c] = 0; }
	return l;
}
static inline size_t fp_strlcat(char *d, const char *s, size_t n) {
	size_t dl = strlen(d);
	if (dl >= n) return n + strlen(s);
	return dl + fp_strlcpy(d + dl, s, n - dl);
}
#define calloc fp_calloc
#define strlcpy fp_strlcpy
#define strlcat fp_strlcat
#endif
