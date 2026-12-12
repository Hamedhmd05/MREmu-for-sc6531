/* imgtest.c : décode une image (PNG/GIF/BMP) avec mreimg.c et écrit « w h trans » puis les pixels RGB565 (little-endian) */
#include <stdio.h>
#include <stdlib.h>
#include "mreimg.h"
int main(int argc, char **argv) {
	FILE *f, *o;
	long n;
	uint8_t *b;
	uint16_t *px = NULL;
	int w = 0, h = 0, tr = 0, iw = 0, ih = 0;
	if (argc < 3 || !(f = fopen(argv[1], "rb"))) return 2;
	fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
	b = (uint8_t *)malloc((size_t)n);
	if (fread(b, 1, (size_t)n, f) != (size_t)n) return 2;
	fclose(f);
	if (mre_img_info(b, (int)n, &iw, &ih) < 0) { printf("INFOFAIL\n"); return 1; }
	if (mre_img_decode(b, (int)n, &w, &h, &px, &tr) < 0) { printf("FAIL\n"); return 1; }
	if (w != iw || h != ih) { printf("INFOMISMATCH\n"); return 1; }
	o = fopen(argv[2], "wb");
	fwrite(&w, 4, 1, o); fwrite(&h, 4, 1, o); fwrite(&tr, 4, 1, o); fwrite(px, 2, (size_t)w * h, o);
	fclose(o); free(px); free(b);
	printf("OK %d %d %d\n", w, h, tr);
	return 0;
}
