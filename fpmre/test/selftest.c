/* Vérifie le chargeur (vxp.c, zinf.c) sur des fichiers .vxp : sans écran. Sortie lisible par tools/test_mre.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vxp.h"
static uint8_t *slurp(const char *p, size_t *n) {
	FILE *f = fopen(p, "rb"); uint8_t *b;
	if (!f) return NULL;
	fseek(f, 0, SEEK_END); *n = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
	b = (uint8_t *)malloc(*n); if (fread(b, 1, *n, f) != *n) { free(b); b = NULL; } fclose(f); return b;
}
int main(int argc, char **argv) {
	int i;
	for (i = 1; i < argc; i++) {
		size_t n; uint8_t *b = slurp(argv[i], &n); vxp_t v; uint32_t w0, w1;
		if (!b) { printf("%s: lecture impossible\n", argv[i]); continue; }
		if (vxp_parse(&v, b, n)) { printf("%s: parse: %s\n", argv[i], v.err); free(b); continue; }
		printf("%s: name=%s ads=%d zip=%d mem=%u type=%u\n", argv[i], v.name, v.is_ads, v.zipped, v.mem_kb, v.file_type);
		if (vxp_load(&v)) { printf("%s: load: %s\n", argv[i], v.err); vxp_free(&v); free(b); continue; }
		memcpy(&w0, v.region, 4); memcpy(&w1, v.region + 4, 4);
		printf("%s: entry_off=%#x data_base=%#x heap=%#x..%#x reserved=%#x w0=%08x w1=%08x\n", argv[i], v.entry_off, v.data_base_off, v.heap_base_off, v.heap_limit_off, v.reserved, w0, w1);
		if (!v.is_ads) {
			uint32_t r0, r1, r2, r3, r4; memcpy(&r0, v.region + 0x40, 4); memcpy(&r1, v.region + 0x44, 4); memcpy(&r2, v.region + 0x48, 4); memcpy(&r3, v.region + 0x4c, 4); memcpy(&r4, v.region + 0x50, 4);
			printf("%s: reloc: rel=%s abs=%s glob=%08x weak=%08x gd=%08x\n", argv[i], r0 == (uint32_t)(uintptr_t)v.region + 0x100 ? "ok" : "FAUX", r1 == (uint32_t)(uintptr_t)v.region + 0x80 ? "ok" : "FAUX", r2, r3, r4);
		} else {
			printf("%s: rw_copy=%s\n", argv[i], v.region[(v.zipped ? v.z_org_ro : v.ro_size) + 5] == 5 ? "octet 5 = 5 (ok)" : "FAUX");
		}
		{ uint32_t k; printf("%s: res=%u", argv[i], (unsigned)v.res_count); for (k = 0; k < v.res_count; k++) printf(" %s:%u:%02x", v.res_index[k].name, (unsigned)v.res_index[k].size, v.res_index[k].data[0]); printf("\n"); }
		vxp_free(&v); free(b);
	}
	return 0;
}
