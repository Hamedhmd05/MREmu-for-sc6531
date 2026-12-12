/*
 * lxwrap.cpp - enveloppe de l'émulateur Lynx (cœur Handy de K. Wilkins, via libretro-handy, licence zlib).
 * Tout le C++ est ici : main.c ne voit que l'interface C de lxwrap.h.
 *
 * - Pas de BIOS : le cœur utilise sa ROM de démarrage de secours (HLE), aucun fichier protégé requis.
 * - Pas de son : gAudioEnabled reste à FALSE (aucune API audio connue sur la plateforme).
 * - Image en RGB565, 160 pixels de pitch, 102x160 ou 160x102 selon la rotation.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "system.h"
#include "lxwrap.h"

#ifndef CART_ROTATE_RIGHT
#define CART_ROTATE_RIGHT 2
#endif

#define LX_W 160
#define LX_H 102
#define LX_CYCLE_CAP (HANDY_SYSTEM_FREQ / 30)

static CSystem *lynx = NULL;
static uint16_t *frame_buf = NULL;	/* 160 x 160 : assez pour l'image tournée */
static int frame_ready = 0;
static int rot_mode = 0;		/* demandé : 0 auto, 1 aucune, 2 droite, 3 bas, 4 gauche */
static int rot_cur = MIKIE_NO_ROTATE;
static int fw = LX_W, fh = LX_H;
static const char *last_err = "";

/* journal du cœur : on garde seulement le dernier message d'erreur (pas de vsnprintf requis) */
void handy_log(enum retro_log_level level, const char *format, ...) {
	if (level == RETRO_LOG_ERROR) last_err = format;
}

const char *lx_error(void) { return last_err; }

static UBYTE *display_cb(ULONG objref) {
	(void)objref;
	frame_ready = 1;
	return (UBYTE *)frame_buf;
}

static void apply_rotation(void) {
	if (!lynx) return;
	if (rot_mode == 0) {
		switch (lynx->CartGetRotate()) {
		case CART_ROTATE_LEFT: rot_cur = MIKIE_ROTATE_L; break;
		case CART_ROTATE_RIGHT: rot_cur = MIKIE_ROTATE_R; break;
		default: rot_cur = MIKIE_NO_ROTATE; break;
		}
	} else {
		static const int m[4] = { MIKIE_NO_ROTATE, MIKIE_ROTATE_R, MIKIE_ROTATE_B, MIKIE_ROTATE_L };
		rot_cur = m[(rot_mode - 1) & 3];
	}
	if (rot_cur == MIKIE_ROTATE_R || rot_cur == MIKIE_ROTATE_L) { fw = LX_H; fh = LX_W; }
	else { fw = LX_W; fh = LX_H; }
	lynx->DisplaySetAttributes(rot_cur, MIKIE_PIXEL_FORMAT_16BPP_565, LX_W * 2, display_cb, 0);
}

void lx_set_rotation(int mode) {
	rot_mode = mode < 0 ? 0 : mode > 4 ? 4 : mode;
	apply_rotation();
}

int lx_rotation(void) { return rot_mode; }

/* "/lynx/Long Game.lnx" + "eep" -> "/lynx/LONGG7F.eep" (8.3 : l'écriture FAT ne gère pas les noms longs) */
void lx_sibling(const char *rom, const char *ext, char *out, int size) {
	const char *base = strrchr(rom, '/');
	const char *dot;
	char name[16];
	int n = 0, i, len;
	unsigned h = 5381;
	base = base ? base + 1 : rom;
	dot = strrchr(base, '.');
	len = dot ? (int)(dot - base) : (int)strlen(base);
	for (i = 0; i < len; i++) h = h * 33 + (unsigned char)base[i];
	for (i = 0; i < len && n < 8; i++) {
		unsigned c = (unsigned char)base[i];
		if (c >= 'a' && c <= 'z') c -= 32;
		if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_') name[n++] = (char)c;
	}
	if (len > n || n == 0) {	/* nom modifié ou trop long : 5 caractères + 3 chiffres de somme */
		static const char hex[] = "0123456789ABCDEF";
		if (n > 5) n = 5;
		name[n++] = hex[(h >> 8) & 15];
		name[n++] = hex[(h >> 4) & 15];
		name[n++] = hex[h & 15];
	}
	name[n] = 0;
	{
		int dirlen = (int)(base - rom);
		if (dirlen + n + 1 + (int)strlen(ext) + 1 > size) { out[0] = 0; return; }
		memcpy(out, rom, (size_t)dirlen);
		memcpy(out + dirlen, name, (size_t)n);
		out[dirlen + n] = '.';
		strcpy(out + dirlen + n + 1, ext);
	}
}

void lx_close(void) {
	if (lynx) {
		lynx->SaveEEPROM();
		delete lynx;
		lynx = NULL;
	}
}

/* ouvre le fichier avec la même fonction que le cœur, pour vérifier l'en-tête avant de le lui confier */
#ifdef LX_HOST_TEST
extern "C" FILE *lx_host_fopen(const char *path, const char *mode);
#define LX_OPEN lx_host_fopen
#else
#define LX_OPEN fopen
#endif

int lx_open(const char *path) {
	FILE *f;
	unsigned char h[16];
	long size;
	char eep[256];
	lx_close();
	last_err = "";
	f = LX_OPEN(path, "rb");
	if (!f) { last_err = "Cannot open file"; return -1; }
	memset(h, 0, sizeof(h));
	fseek(f, 0, SEEK_END);
	size = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (fread(h, 1, sizeof(h), f) < 10 && size < 10) { fclose(f); last_err = "File too small"; return -2; }
	fclose(f);
	if (!(memcmp(h, "LYNX", 4) == 0 || memcmp(h + 6, "BS93", 4) == 0 ||
	      size == 128 * 1024 || size == 256 * 1024 || size == 512 * 1024)) {
		last_err = "Not a Lynx ROM";
		return -2;
	}
	if (!frame_buf) {
		frame_buf = (uint16_t *)malloc(LX_W * LX_W * 2);
		if (!frame_buf) { last_err = "Out of memory"; return -3; }
	}
	memset(frame_buf, 0, LX_W * LX_W * 2);
	lx_sibling(path, "EEP", eep, sizeof(eep));
	gAudioEnabled = FALSE;
	gAudioBufferPointer = 0;
	lynx = new CSystem(path, NULL, 0, NULL, true, eep);
	if (!lynx) { last_err = "Out of memory"; return -3; }
	apply_rotation();
	return 0;
}

/* les directions suivent l'écran tourné (mêmes tables que libretro-handy) */
void lx_buttons(unsigned mask) {
	unsigned r = mask & (LX_A | LX_B | LX_OPT1 | LX_OPT2 | LX_PAUSE);
	unsigned u = mask & LX_UP, d = mask & LX_DOWN, l = mask & LX_LEFT, rt = mask & LX_RIGHT;
	if (!lynx) return;
	switch (rot_cur) {
	case MIKIE_ROTATE_R:
		if (rt) r |= BUTTON_DOWN;
		if (l) r |= BUTTON_UP;
		if (u) r |= BUTTON_RIGHT;
		if (d) r |= BUTTON_LEFT;
		break;
	case MIKIE_ROTATE_L:
		if (rt) r |= BUTTON_UP;
		if (l) r |= BUTTON_DOWN;
		if (u) r |= BUTTON_LEFT;
		if (d) r |= BUTTON_RIGHT;
		break;
	case MIKIE_ROTATE_B:
		if (rt) r |= BUTTON_LEFT;
		if (l) r |= BUTTON_RIGHT;
		if (u) r |= BUTTON_DOWN;
		if (d) r |= BUTTON_UP;
		break;
	default:
		if (rt) r |= BUTTON_RIGHT;
		if (l) r |= BUTTON_LEFT;
		if (u) r |= BUTTON_UP;
		if (d) r |= BUTTON_DOWN;
		break;
	}
	lynx->SetButtonData(r);
}

int lx_run_frame(int skip) {
	ULONG start;
	if (!lynx) return 0;
	gSkipFrame = skip ? TRUE : FALSE;
	frame_ready = 0;
	start = gSystemCycleCount;
	while (!frame_ready && gSystemCycleCount - start < LX_CYCLE_CAP) lynx->Update();
	gAudioBufferPointer = 0;
	return frame_ready;
}

const unsigned short *lx_frame(int *w, int *h) {
	*w = fw;
	*h = fh;
	return frame_buf;
}

unsigned long lx_cycles(void) { return (unsigned long)gSystemCycleCount; }

void lx_reset(void) {
	if (!lynx) return;
	lynx->Reset();
	apply_rotation();
}

int lx_save_state(const char *path) {
	FILE *f;
	LSS_FILE fp;
	size_t size;
	UBYTE *buf;
	int ok;
	if (!lynx) return -1;
	size = lynx->ContextSize();
	buf = (UBYTE *)malloc(size);
	if (!buf) { last_err = "Out of memory"; return -1; }
	fp.memptr = buf;
	fp.index = 0;
	fp.index_limit = (ULONG)size;
	fp.nul_stream = 0;
	if (!lynx->ContextSave(&fp)) { free(buf); last_err = "Cannot save state"; return -1; }
	f = LX_OPEN(path, "wb");
	if (!f) { free(buf); last_err = "Cannot write state file"; return -1; }
	ok = fwrite(buf, 1, size, f) == size;
	fclose(f);
	free(buf);
	if (!ok) { last_err = "Cannot write state file"; return -1; }
	return 0;
}

int lx_load_state(const char *path) {
	FILE *f;
	LSS_FILE fp;
	size_t size;
	UBYTE *buf;
	int ok;
	if (!lynx) return -1;
	size = lynx->ContextSize();
	f = LX_OPEN(path, "rb");
	if (!f) { last_err = "No saved state"; return -1; }
	buf = (UBYTE *)malloc(size);
	if (!buf) { fclose(f); last_err = "Out of memory"; return -1; }
	ok = fread(buf, 1, size, f) == size;
	fclose(f);
	if (!ok) { free(buf); last_err = "Saved state does not match"; return -1; }
	fp.memptr = buf;
	fp.index = 0;
	fp.index_limit = (ULONG)size;
	fp.nul_stream = 0;
	ok = lynx->ContextLoad(&fp);
	free(buf);
	if (!ok) { last_err = "Saved state does not match this ROM"; return -1; }
	apply_rotation();
	return 0;
}
