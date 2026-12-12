#include <string.h>
#include "syscode.h"
#include "smsplus_keys.h"

#define X(num, name) KEYPAD_##name = num,
enum { KEYPAD_ENUM(X) };
#undef X

void keytrn_init(void) {
	uint8_t keymap[64]; uint16_t rkeymap[64];
	static const uint16_t keys[] = {
#define KEY(name, k) KEYPAD_##name, SK_##k,
		KEY(UP, UP) KEY(DOWN, DOWN) KEY(LEFT, LEFT) KEY(RIGHT, RIGHT)
		KEY(2, UP) KEY(5, DOWN) KEY(4, LEFT) KEY(6, RIGHT)

		KEY(CENTER, B1) KEY(DIAL, B1)
		KEY(STAR, B1) KEY(0, B1) KEY(HASH, B1)
		KEY(7, B2) KEY(8, B2) KEY(9, B2)
		KEY(1, PGUP) KEY(3, PGDN)	/* game list */

		KEY(LSOFT, B2)
		KEY(RSOFT, START)

		KEY(VOLUP, B1) KEY(VOLDOWN, B2)
		KEY(PLUS, START)
	};
	/* held together with the power button (phones with few keys) */
	static const uint16_t keys_power[] = {
		KEY(LSOFT, START)
		KEY(DIAL, EXIT)
		KEY(UP, RESET)
		KEY(DOWN, EXIT)
		KEY(LEFT, B2)
		KEY(RIGHT, START)
		KEY(CENTER, B2)
		KEY(0, MENU)	/* Power+0: open emulator menu */
#undef KEY
	};
	int i, flags = sys_getkeymap(keymap);

#define FILL_RKEYMAP(keys) \
	memset(rkeymap, 0, sizeof(rkeymap)); \
	for (i = 0; i < (int)sizeof(keys) / 2; i += 2) \
		rkeymap[keys[i]] = keys[i + 1];

	FILL_RKEYMAP(keys)
	/* no center key: d-pad up/down are button 1 (2/5 still move) */
	if (!(flags & 1)) {
		rkeymap[KEYPAD_UP] = SK_B1;
		rkeymap[KEYPAD_DOWN] = SK_B1;
	}

#define FILL_KEYTRN(j) \
	for (i = 0; i < 64; i++) { \
		unsigned a = keymap[i]; \
		sys_data.keytrn[j][i] = a < 64 ? rkeymap[a] : 0; \
	}

	FILL_KEYTRN(0)
	FILL_RKEYMAP(keys_power)
	FILL_KEYTRN(1)
#undef FILL_RKEYMAP
#undef FILL_KEYTRN
}
