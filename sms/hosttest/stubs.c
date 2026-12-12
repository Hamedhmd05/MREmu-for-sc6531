/* Host-side stubs of the FPDoom system layer, to run the SMS Plus port on a
 * PC without a phone: scripted key presses, simulated clock, PPM screenshots.
 *
 *   ./smsplus_host direct ROM [w h]   start a ROM directly (USB mode)
 *   ./smsplus_host browser [w h]      game list, using ./games/sms etc. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "syscode.h"

struct sys_data sys_data;
void keytrn_init(void);
void lcd_appinit(void);
int port_main(int argc, char **argv);	/* main() of port_main.c */

static uint16_t *fbuf;
static uint64_t now_us;
static unsigned presents;
static const char *prefix;

enum { K_UP = 4, K_DOWN = 5, K_LEFT = 6, K_RIGHT = 7, K_CENTER = 0x0d,
	K_LSOFT = 8, K_RSOFT = 9 };
enum { DOWN, UP, SHOT, END };
struct ev { uint32_t t; int type, key, power; };

static const struct ev script_direct[] = {
	{ 300, SHOT }, { 500, DOWN, K_RIGHT }, { 1000, SHOT },
	{ 1500, UP, K_RIGHT }, { 1600, DOWN, K_LEFT }, { 1700, SHOT },
	{ 1800, UP, K_LEFT },
	{ 2000, DOWN, K_CENTER }, { 2400, UP, K_CENTER },	/* button 1 */
	{ 2600, SHOT }, { 8000, END },
};
static const struct ev script_browser[] = {
	{ 300, SHOT },					/* 0: Master System list */
	{ 400, DOWN, K_DOWN }, { 450, UP, K_DOWN },
	{ 600, SHOT },					/* 1: 2nd entry (long name) */
	{ 2000, SHOT },					/* 2: name scrolled */
	{ 2100, DOWN, K_RIGHT }, { 2150, UP, K_RIGHT },	/* Game Gear tab */
	{ 2400, SHOT },					/* 3 */
	{ 2500, DOWN, K_CENTER }, { 2550, UP, K_CENTER },	/* play */
	{ 4000, SHOT },					/* 4: in game */
	{ 4500, DOWN, K_DOWN, 1 }, { 5800, UP, K_DOWN, 1 },	/* Power+Down: exit */
	{ 6200, SHOT },					/* 5: back in the list */
	{ 6300, DOWN, K_LEFT }, { 6350, UP, K_LEFT },
	{ 6500, DOWN, K_DOWN }, { 6550, UP, K_DOWN },
	{ 6700, DOWN, K_DOWN }, { 6750, UP, K_DOWN },	/* wrap */
	{ 6900, DOWN, K_CENTER }, { 6950, UP, K_CENTER },	/* play SMS game */
	{ 8000, SHOT },					/* 6 */
	{ 8200, DOWN, K_DOWN, 1 }, { 9500, UP, K_DOWN, 1 },
	{ 9800, SHOT },					/* 7: list again */
	{ 10000, DOWN, K_LSOFT }, { 10050, UP, K_LSOFT },	/* quit */
};
static const struct ev *script;
static unsigned script_len, next_ev, shot_num;

void sys_framebuffer(void *base) { fbuf = base; }
void sys_start(void) {}
void sys_wait_refresh(void) {}
uint32_t sys_timer_ms(void) { return (uint32_t)(now_us / 1000); }
void sys_wait_ms(uint32_t d) { now_us += (uint64_t)d * 1000; }
void sys_wait_us(uint32_t d) { now_us += d; }
int sys_getkeymap(uint8_t *dest) {
	int i; for (i = 0; i < 64; i++) dest[i] = i;
	return 1; /* has center key */
}

static void shot(void) {
	unsigned w = sys_data.display.w2, h = sys_data.display.h2, i;
	char name[64]; FILE *f;
	sprintf(name, "%s%u.ppm", prefix, shot_num++);
	f = fopen(name, "wb");
	fprintf(f, "P6\n%u %u\n255\n", w, h);
	for (i = 0; i < w * h; i++) {
		unsigned c = fbuf[i];
		fputc((c >> 11) << 3, f);
		fputc((c >> 5 & 63) << 2, f);
		fputc((c & 31) << 3, f);
	}
	fclose(f);
	fprintf(stderr, "shot %s at t=%ums (presents so far: %u)\n",
			name, sys_timer_ms(), presents);
}

int sys_event(int *rkey) {
	uint32_t ms = sys_timer_ms();
	while (next_ev < script_len && script[next_ev].t <= ms) {
		const struct ev *e = &script[next_ev++];
		if (e->type == SHOT) { shot(); continue; }
		if (e->type == END) {
			fprintf(stderr, "done: %u presents in %u ms (simulated) = %.1f fps\n",
					presents, ms, presents * 1000.0 / ms);
			exit(0);
		}
		*rkey = sys_data.keytrn[e->power][e->key];
		return e->type == DOWN ? EVENT_KEYDOWN : EVENT_KEYUP;
	}
	return EVENT_END;
}

void sys_start_refresh(void) { presents++; }

int main(int argc, char **argv) {
	char *args[3];
	int n = 0, w = 320, h = 240, direct;
	if (argc < 2) goto usage;
	direct = !strcmp(argv[1], "direct");
	if (direct) { if (argc < 3) goto usage; n = 3; } else n = 2;
	if (argc >= n + 2) { w = atoi(argv[n]); h = atoi(argv[n + 1]); }
	prefix = direct ? "direct" : "browser";
	script = direct ? script_direct : script_browser;
	script_len = direct ? sizeof(script_direct) / sizeof(*script_direct) :
			sizeof(script_browser) / sizeof(*script_browser);
	sys_data.display.w1 = w; sys_data.display.h1 = h;
	sys_data.scaler = 0;
	lcd_appinit();
	keytrn_init();
	args[0] = "smsplus"; args[1] = direct ? argv[2] : 0; args[2] = 0;
	n = port_main(direct ? 2 : 1, args);
	fprintf(stderr, "program returned %d at t=%ums, %u presents\n",
			n, sys_timer_ms(), presents);
	return 0;
usage:
	fprintf(stderr, "usage: %s direct ROM [w h] | browser [w h]\n", argv[0]);
	return 1;
}
