#include <string.h>
#include "syscode.h"

/* Les codes renvoyés à l'application sont les codes KEYPAD d'origine ;
 * Power + RSOFT envoie le code 0x100 (quitter). */
#define X(num, name) KEYPAD_##name = num,
enum { KEYPAD_ENUM(X) };
#undef X

void keytrn_init(void) {
	uint8_t keymap[64];
	int i;

	(void)sys_getkeymap(keymap);
	for (i = 0; i < 64; i++) {
		unsigned a = keymap[i];
		sys_data.keytrn[0][i] = a < 64 ? a : 0;
		sys_data.keytrn[1][i] = a == KEYPAD_RSOFT ? 0x100 : 0;
	}
}
