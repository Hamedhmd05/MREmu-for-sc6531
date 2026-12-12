/* Banc de test hôte de fplynx : maquette FAT (shim/), clavier scripté, horloge virtuelle, captures d'écran.
 * Jeton du script (séparés par des espaces) :
 *   press:KEY:MS   appui de MS ms      down:KEY / up:KEY   appui / relâchement
 *   wait:MS        attendre (temps virtuel)      snap:nom   enregistre nom.raw (RGB565, w h en tête)
 * Fin du script = événement quitter. */
#define _GNU_SOURCE
#define FM_SHIM 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define LX_HOST_TEST 1
#include "microfat.h"
#define main fplynx_main
#include "../src/main.c"
#undef main

struct sys_data sys_data;
static uint32_t vnow = 1000, block_until, up_time;
static char *script_pos;
static int pending_up = -1;
static char shotdir[256] = ".";

FILE *lx_host_fopen(const char *path, const char *mode) { return fat_fopen(path, mode); }

uint32_t sys_timer_ms(void) { return vnow; }
void sys_wait_ms(uint32_t d) { vnow += d; }
void sys_start(void) {}
void sys_framebuffer(void *b) { (void)b; }
void sys_wait_refresh(void) {}
void sys_start_refresh(void) {}

static void snap(const char *name) {
	char path[400];
	FILE *f;
	snprintf(path, sizeof(path), "%s/%s.raw", shotdir, name);
	f = fopen(path, "wb");
	if (!f) return;
	fwrite(&SW, 4, 1, f); fwrite(&SH, 4, 1, f);
	fwrite(fb, 2, (size_t)SW * SH, f);
	fclose(f);
}

static const struct { const char *n; int k; } keys[] = {
	{"UP", KEYPAD_UP}, {"DOWN", KEYPAD_DOWN}, {"LEFT", KEYPAD_LEFT}, {"RIGHT", KEYPAD_RIGHT},
	{"OK", KEYPAD_CENTER}, {"LSOFT", KEYPAD_LSOFT}, {"RSOFT", KEYPAD_RSOFT}, {"STAR", KEYPAD_STAR},
	{"HASH", KEYPAD_HASH}, {"DIAL", KEYPAD_DIAL},
	{"0", KEYPAD_0}, {"1", KEYPAD_1}, {"2", KEYPAD_2}, {"3", KEYPAD_3}, {"4", KEYPAD_4},
	{"5", KEYPAD_5}, {"6", KEYPAD_6}, {"7", KEYPAD_7}, {"8", KEYPAD_8}, {"9", KEYPAD_9},
};

static int keycode(const char *n) {
	size_t i;
	for (i = 0; i < sizeof(keys) / sizeof(*keys); i++) if (!strcmp(n, keys[i].n)) return keys[i].k;
	fprintf(stderr, "TOUCHE INCONNUE: %s\n", n);
	exit(3);
}

int sys_event(int *rkey) {
	for (;;) {
		char *tok;
		if (pending_up >= 0 && (int32_t)(vnow - up_time) >= 0) { *rkey = pending_up; pending_up = -1; return EVENT_KEYUP; }
		if ((int32_t)(vnow - block_until) < 0) return EVENT_END;
		while (script_pos && *script_pos == ' ') script_pos++;
		if (!script_pos || !*script_pos) return EVENT_QUIT;
		tok = script_pos;
		while (*script_pos && *script_pos != ' ') script_pos++;
		if (*script_pos) *script_pos++ = 0;
		if (!strncmp(tok, "snap:", 5)) { snap(tok + 5); continue; }
		if (!strncmp(tok, "wait:", 5)) { block_until = vnow + (uint32_t)atoi(tok + 5); continue; }
		if (!strncmp(tok, "down:", 5)) { *rkey = keycode(tok + 5); return EVENT_KEYDOWN; }
		if (!strncmp(tok, "up:", 3)) { *rkey = keycode(tok + 3); return EVENT_KEYUP; }
		if (!strncmp(tok, "press:", 6)) {
			char *c = strchr(tok + 6, ':');
			uint32_t ms = 80;
			if (c) { *c++ = 0; ms = (uint32_t)atoi(c); }
			*rkey = keycode(tok + 6);
			pending_up = *rkey;
			up_time = vnow + ms;
			block_until = up_time + 1;
			return EVENT_KEYDOWN;
		}
		fprintf(stderr, "JETON INCONNU: %s\n", tok);
		exit(3);
	}
}

int main(int argc, char **argv) {
	int w = 240, h = 320;
	if (argc < 3) { fprintf(stderr, "usage: %s dossier_carte \"script\" [shotdir] [w h] [-- args]\n", argv[0]); return 1; }
	snprintf(shim_root, sizeof(shim_root), "%s", argv[1]);
	if (argc > 3) snprintf(shotdir, sizeof(shotdir), "%s", argv[3]);
	if (argc > 5) { w = atoi(argv[4]); h = atoi(argv[5]); }
	{
		static uint8_t sectors[1024 + 64];
		fatdata_glob.buf = (uint8_t *)(((uintptr_t)sectors + 31) & ~(uintptr_t)31);
		if (fat_init(&fatdata_glob, 0)) { fprintf(stderr, "fat_init\n"); return 2; }
	}
	sys_data.display.w1 = sys_data.display.w2 = (uint16_t)w;
	sys_data.display.h1 = sys_data.display.h2 = (uint16_t)h;
	script_pos = strdup(argv[2]);
	{
		char *rom = getenv("LX_ROM");		/* variable d'environnement : chemin de ROM passé comme argument */
		char *av[3] = { argv[0], rom, NULL };
		return fplynx_main(rom ? 2 : 1, av);
	}
}
