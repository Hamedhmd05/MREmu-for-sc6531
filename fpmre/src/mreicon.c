/* mreicon.c - extraction de l'icône d'une appli depuis ses ressources.
 * « AppLogo.img » (et « _VREAppLogo*.img ») = en-tête « VREAPPLOGO09x » + image GIF/PNG complète quelque part après ; on cherche la signature de l'image.
 * Pas de division par une variable (pas de libgcc dans l'édition de liens) : mise à l'échelle par décalages, vers 32x32 (étirée : les logos sont carrés). */
#include <string.h>
#include "mreicon.h"
#include "mreimg.h"

static int ieq(char a, char b) { if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; return a == b; }
static int has(const char *s, const char *sub) {
	size_t n = strlen(sub), i;
	for (; *s; s++) { for (i = 0; i < n && s[i] && ieq(s[i], sub[i]); i++) ; if (i == n) return 1; }
	return 0;
}
/* début d'une image GIF ou PNG dans blob (-1 si aucune) */
static int find_image(const uint8_t *d, uint32_t n) {
	uint32_t i;
	for (i = 0; i + 8 <= n; i++) {
		if (d[i] == 'G' && d[i + 1] == 'I' && d[i + 2] == 'F' && d[i + 3] == '8' && (d[i + 4] == '9' || d[i + 4] == '7') && d[i + 5] == 'a') return (int)i;
		if (d[i] == 0x89 && d[i + 1] == 'P' && d[i + 2] == 'N' && d[i + 3] == 'G' && d[i + 4] == 0x0d && d[i + 5] == 0x0a) return (int)i;
	}
	return -1;
}

int mre_icon_from_vxp(const vxp_t *v, uint16_t *out) {
	uint32_t i;
	int best = -1, bestrank = 99;
	if (!v || !v->res_index) return 0;
	for (i = 0; i < v->res_count; i++) {		/* meilleur candidat : AppLogo.img, puis les autres AppLogo, puis icon*.gif/png */
		const char *nm = v->res_index[i].name;
		int rank = 99;
		if (!nm) continue;
		if (!strcmp(nm, "AppLogo.img")) rank = 0;
		else if (has(nm, "applogo") && !has(nm, "30")) rank = 1;
		else if (has(nm, "applogo")) rank = 2;
		else if (has(nm, "icon") && (has(nm, ".gif") || has(nm, ".png"))) rank = 3;
		if (rank < bestrank && find_image(v->res_index[i].data, v->res_index[i].size) >= 0) { bestrank = rank; best = (int)i; }
	}
	if (best < 0) return 0;
	{
		const uint8_t *d = v->res_index[best].data;
		uint32_t n = v->res_index[best].size;
		int off = find_image(d, n), w, h, tr, x, y;
		uint16_t *px = NULL;
		if (mre_img_decode(d + off, (int)(n - (uint32_t)off), &w, &h, &px, &tr) < 0 || !px || w <= 0 || h <= 0) return 0;
		for (y = 0; y < MRE_ICON_PX; y++) {
			int sy = (int)(((uint32_t)y * (uint32_t)h) >> 5);
			for (x = 0; x < MRE_ICON_PX; x++) {
				int sx = (int)(((uint32_t)x * (uint32_t)w) >> 5);
				out[y * MRE_ICON_PX + x] = px[sy * w + sx];
			}
		}
		{ extern void free(void *); free(px); }
	}
	return 1;
}
