/* Décompression zlib (RFC 1950/1951) vers un tampon de taille connue. Algorithme de puff.c (zlib), sans allocation. */
#ifndef ZINF_H
#define ZINF_H
#include <stddef.h>
#include <stdint.h>
/* 0 = ok (n octets écrits dans *outlen), <0 = erreur */
int zinf(const uint8_t *src, size_t srclen, uint8_t *dst, size_t dstlen, size_t *outlen);
#endif
