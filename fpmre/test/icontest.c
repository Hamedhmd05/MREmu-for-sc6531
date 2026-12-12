/* test/icontest.c : icontest APPLI.vxp SORTIE.ppm -> écrit l'icône 32x32 extraite (ou dit qu'il n'y en a pas) */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "vxp.h"
#include "mreicon.h"
int main(int c, char **v) {
	FILE *f = fopen(v[1], "rb"); long n; uint8_t *b; vxp_t x; uint16_t ic[1024]; int i;
	if (!f) return 2;
	fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET); b = malloc((size_t)n); if (fread(b, 1, (size_t)n, f) != (size_t)n) return 2;
	if (vxp_parse(&x, b, (size_t)n)) { printf("parse: %s\n", x.err); return 1; }
	vxp_scan_resources(&x);
	if (!mre_icon_from_vxp(&x, ic)) { printf("no icon (%u res)\n", (unsigned)x.res_count); vxp_free(&x); free(b); return 1; }
	if (c > 2) { f = fopen(v[2], "wb"); fprintf(f, "P6 32 32 255\n"); for (i = 0; i < 1024; i++) { unsigned p = ic[i]; int tr = p == 0xF81F; fputc(tr ? 255 : (p >> 11) << 3, f); fputc(tr ? 0 : ((p >> 5) & 63) << 2, f); fputc(tr ? 255 : (p & 31) << 3, f); } fclose(f); }
	printf("icon ok\n"); vxp_free(&x); free(b); return 0;
}
