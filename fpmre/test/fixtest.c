/* test/fixtest.c : mre_fix_ext_ptrs() sur une mémoire d'appli simulée (extension MRPGCMAP chargée à une adresse quelconque) */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "mrefix.h"
int main(void) {
	uint32_t va = 0x04080800, size = 0x200000, base = va + 0x4a338, r9 = va + 0x1e0000, r03[4] = { 0x9cab8, 0x04111174, 0, 0 }, r412[9] = { 0, 0x80080000, 0, 0x04bad000, 0, 0x04ed9ac, 0, 0x7db, 0x400000df };
	uint8_t *reg = calloc(1, size);
	int n, bad = 0;
	uint32_t w, t[3] = { 0, 0x9cab8, 0x9cabc };
	memcpy(reg + (base - va), "MRPGCMAP", 8);
	memcpy(reg + (r9 - va), t, 12);
	n = mre_fix_ext_ptrs(reg, va, size, base + 0x1996a, 0x9cab8, r03, r412, r9);
	memcpy(&w, reg + (r9 - va) + 4, 4);
	printf("corrigés : %d ; r0=%08x [r9+4]=%08x [r9+8]=", n, r03[0], w);
	memcpy(&w, reg + (r9 - va) + 8, 4); printf("%08x\n", w);
	if (r03[0] != base + 8 + 0x1cab8 || n != 3) bad = 1;
	memcpy(&w, reg + (r9 - va) + 4, 4); if (w != base + 8 + 0x1cab8) bad = 1;
	memcpy(&w, reg + (r9 - va) + 8, 4); if (w != base + 8 + 0x1cabc) bad = 1;
	if (r03[1] != 0x04111174 || r412[1] != 0x80080000 || r412[8] != 0x400000df) bad = 1;		/* le reste est intact */
	if (mre_fix_ext_ptrs(reg, va, size, base + 0x1996a, 0x12345678, r03, r412, r9) != 0) bad = 1;	/* autre adresse : rien */
	memset(reg + (base - va), 0, 8);
	if (mre_fix_ext_ptrs(reg, va, size, base + 0x1996a, 0x9cab8, r03, r412, r9) != 0) bad = 1;		/* pas d'en-tête : rien */
	puts(bad ? "ÉCHEC" : "OK");
	free(reg);
	return bad;
}
