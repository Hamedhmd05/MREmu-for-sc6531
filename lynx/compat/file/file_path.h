#ifndef COMPAT_FILE_PATH_H
#define COMPAT_FILE_PATH_H
#include <stdio.h>
#include <string.h>
#ifdef LX_HOST_TEST
extern "C" FILE *lx_host_fopen(const char *path, const char *mode);
#define LX_FOPEN2 lx_host_fopen
#else
#define LX_FOPEN2 fopen
#endif
static inline int path_is_valid(const char *p) {
	FILE *f = LX_FOPEN2(p, "rb");
	if (!f) return 0;
	fclose(f);
	return 1;
}
/* remplace le nom de fichier de base par rel : "dir/a.img" + "b.o" -> "dir/b.o" */
static inline void fill_pathname_resolve_relative(char *out, const char *base, const char *rel, size_t size) {
	const char *s = strrchr(base, '/');
	size_t n = s ? (size_t)(s - base) + 1 : 0;
	if (n >= size) n = size - 1;
	memcpy(out, base, n);
	strncpy(out + n, rel, size - n - 1);
	out[size - 1] = 0;
}
#endif
