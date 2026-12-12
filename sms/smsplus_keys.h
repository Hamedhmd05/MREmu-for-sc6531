#ifndef SMSPLUS_KEYS_H
#define SMSPLUS_KEYS_H

/* logical keys, shared by keytrn.c (stage 1) and port_main.c (stage 2) */
enum {
	SK_NONE,
	SK_UP, SK_DOWN, SK_LEFT, SK_RIGHT,
	SK_B1, SK_B2,
	SK_START,	/* GG: start, SMS: pause */
	/* Game Gear / SMS have no such buttons, these are emulator commands */
	SK_RESET,	/* hold 1 sec: console reset */
	SK_EXIT,	/* hold 1 sec: save SRAM and exit */
	SK_SAVE,	/* save SRAM now */
	SK_MENU,	/* Power+0: open emulator menu */
	/* game list only */
	SK_PGUP, SK_PGDN,
	SK_COUNT
};

#endif
