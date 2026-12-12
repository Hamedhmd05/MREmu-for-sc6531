#include <string.h>
#include "mrefix.h"

#define LINK_BASE 0x80000u
#define LINK_SPAN 0x40000u		/* une extension fait moins de 256 Ko */

static uint8_t *at(uint8_t *region, uint32_t va0, uint32_t size, uint32_t va, uint32_t len) {
	if (va < va0 || (uint64_t)(va - va0) + len > size) return NULL;
	return region + (va - va0);
}
static int fixv(uint32_t *v, uint32_t delta) {
	if (*v >= LINK_BASE && *v < LINK_BASE + LINK_SPAN) { *v += delta; return 1; }
	return 0;
}

int mre_fix_ext_ptrs(uint8_t *region, uint32_t region_va, uint32_t region_size, uint32_t pc, uint32_t far,
		uint32_t *r0_3, uint32_t *r4_12, uint32_t r9) {
	uint32_t a, lim, delta, i, n = 0;
	uint8_t *p;
	if (far < LINK_BASE || far >= LINK_BASE + LINK_SPAN) return 0;
	/* l'extension qui contient pc : on remonte jusqu'à son en-tête « MRPGCMAP » (au plus 1 Mo en arrière) */
	a = pc & ~3u;
	lim = a - region_va > 0x100000u ? a - 0x100000u : region_va;
	for (;; a -= 4) {
		p = at(region, region_va, region_size, a, 8);
		if (!p) return 0;
		if (!memcmp(p, "MRPGCMAP", 8)) break;
		if (a <= lim) return 0;
	}
	delta = a + 8 - LINK_BASE;
	if (r0_3) for (i = 0; i < 4; i++) n += (uint32_t)fixv(&r0_3[i], delta);
	if (r4_12) for (i = 0; i < 9; i++) n += (uint32_t)fixv(&r4_12[i], delta);
	p = at(region, region_va, region_size, r9, 256);
	if (p) for (i = 0; i < 64; i++) { uint32_t w; memcpy(&w, p + 4 * i, 4); if (fixv(&w, delta)) { memcpy(p + 4 * i, &w, 4); n++; } }
	return (int)n;
}
