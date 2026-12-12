/*
 * fpmre - lanceur d'applications MRE (.vxp, MediaTek Runtime Environment) pour les téléphones à puce Spreadtrum (fpdoom).
 * L'appli ARM tourne directement sur le processeur ; mrert.c fournit les fonctions « vm_* » qu'elle demande.
 * JALON 1 : voir README.md (peu de fonctions d'API, journal des fonctions manquantes affiché à l'écran).
 *
 *   fpmre.bin [appli.vxp]     sans argument : sélecteur (dossier /mre, sinon la racine)
 *
 * Écran d'informations : OK = lancer, soft droite = retour, 5 = synchronisation des caches (On/Off)
 * En appli : touches transmises à l'appli ; DIAL (touche d'appel) = menu ; Power + soft droite = quitter tout de suite
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "syscode.h"
#include "microfat.h"
#include "mre.h"
#include "mreaudio.h"
#include "mreicon.h"

/* fournies par la libc de fpdoom, mais pas toujours déclarées en C99 strict */
extern char *strdup(const char *);
extern int strcasecmp(const char *, const char *);

#ifdef MRE_HOST_TEST
#include "fatfile.h"
#define MRE_FOPEN fat_fopen
void hostapp_entry(void *get_sym);		/* test/hostapp.c : fausse appli écrite en C pour le PC */
#else
#if !defined(LIBC_SDIO) || LIBC_SDIO < 3
#error "fpmre doit etre compile avec LIBC_SDIO=3 (mode carte SD)"
#endif
extern fatdata_t fatdata_glob;
#define MRE_FOPEN fopen
#endif

#define X(num, name) KEYPAD_##name = num,
enum { KEYPAD_ENUM(X) };
#undef X

#define FONT_W 8
#define FONT_H 16
static const uint8_t font_data[] = {
#include "font8x16.h"
};

#define FPMRE_VERSION "0.5.25"

/* ---------- thèmes (palettes d'après ui_mockups/07_themes.html) ---------- */
#define RGB565(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
#define HX(h) RGB565(((h) >> 16) & 255, ((h) >> 8) & 255, (h) & 255)
typedef struct { const char *name; uint16_t bg, header, card, icon, badge, border, text, muted, accent, danger, success, warn; } theme_t;
#define NTHEMES 8
static const theme_t themes[NTHEMES] = {
	{ "Cyan",     HX(0x0d0d1a), HX(0x111111), HX(0x1a1a2e), HX(0x2a2a3e), HX(0x333333), HX(0x333333), HX(0xeeeeee), HX(0x888888), HX(0x00bcd4), HX(0xff6b6b), HX(0x4caf50), HX(0xffeb3b) },
	{ "Amber",    HX(0x1a1205), HX(0x1a1205), HX(0x2a1f0a), HX(0x3a2f0f), HX(0x3a2f0f), HX(0x5a3a10), HX(0xffe0a0), HX(0xaa8844), HX(0xffb300), HX(0xff6b6b), HX(0x8bc34a), HX(0xffeb3b) },
	{ "Green",    HX(0x051a05), HX(0x0a2a0a), HX(0x0a2a0a), HX(0x0f3a0f), HX(0x1a3a1a), HX(0x2a5a2a), HX(0xa0ffa0), HX(0x55aa55), HX(0x00ff44), HX(0xff6b6b), HX(0x4caf50), HX(0xffeb3b) },
	{ "Blue",     HX(0x050a1a), HX(0x0a1a2a), HX(0x0a1a2a), HX(0x0f2a3a), HX(0x1a2a3a), HX(0x2a4a5a), HX(0xa0d0ff), HX(0x5588aa), HX(0x0088ff), HX(0xff6b6b), HX(0x4caf50), HX(0xffeb3b) },
	{ "Mono",     HX(0x000000), HX(0x000000), HX(0x111111), HX(0x222222), HX(0x222222), HX(0x333333), HX(0xffffff), HX(0x888888), HX(0xffffff), HX(0xff0000), HX(0x00ff00), HX(0xffff00) },
	{ "Contrast", HX(0x000000), HX(0x000000), HX(0x000000), HX(0x111111), HX(0x000000), HX(0xffffff), HX(0xffffff), HX(0xcccccc), HX(0xffff00), HX(0xff0000), HX(0x00ff00), HX(0xffff00) },
	{ "Retro",    HX(0x000000), HX(0x000000), HX(0x001100), HX(0x002200), HX(0x002200), HX(0x00ff00), HX(0x00ff00), HX(0x008800), HX(0x00ff00), HX(0xff0000), HX(0x00ff00), HX(0xffff00) },
	{ "Purple",   HX(0x0a051a), HX(0x1a0a2a), HX(0x1a0a2a), HX(0x2a0f3a), HX(0x2a0f3a), HX(0x5a2a7a), HX(0xe0a0ff), HX(0x8855aa), HX(0xbb00ff), HX(0xff6b6b), HX(0x4caf50), HX(0xffeb3b) },
};
static int ui_theme, ui_grid, quick_run;
static const theme_t *th = &themes[0];

#define C_BG (th->bg)
#define C_FG (th->text)
#define C_DIR (th->accent)
#define C_SEL (th->icon)
#define C_TBG (th->header)
#define C_TFG (th->text)
#define C_SBG (th->card)
#define C_SFG (th->muted)
#define C_ERR (th->danger)
#define LX_PATH 256
#define HDR_H 20

static int SW, SH, cols, rows, xoff, yoff;
static uint16_t *fb;
static void *fb_mem;

#define FRAME_BEGIN() sys_wait_refresh()
#define FRAME_END() sys_start_refresh()

/* ---------- texte ---------- */

static void put_char(int x, int y, int ch, unsigned fg, unsigned bg) {
	const uint8_t *bm;
	int r, c;
	if (ch < 0x20 || ch > 0x7e) ch = '?';
	bm = font_data + (ch - 0x20) * FONT_H;
	for (r = 0; r < FONT_H; r++) {
		uint16_t *p = fb + (size_t)(y + r) * SW + x;
		unsigned bits = bm[r];
		for (c = 0; c < FONT_W; c++, bits <<= 1)
			p[c] = (uint16_t)((bits & 0x80) ? fg : bg);
	}
}

static void draw_str(int col, int row, const char *s, int width, unsigned fg, unsigned bg) {
	int i, x, y;
	if (col + width > cols) width = cols - col;
	if (width <= 0 || row < 0 || row >= rows) return;
	x = xoff + col * FONT_W;
	y = yoff + row * FONT_H;
	for (i = 0; i < width; i++, x += FONT_W) {
		int ch = *s ? (unsigned char)*s++ : ' ';
		put_char(x, y, ch, fg, bg);
	}
}

/* ---------- primitives en pixels (découpées à l'écran) ---------- */

static void px_fill(int x, int y, int w, int h, unsigned c) {
	if (x < 0) { w += x; x = 0; }
	if (y < 0) { h += y; y = 0; }
	if (x + w > SW) w = SW - x;
	if (y + h > SH) h = SH - y;
	if (w <= 0 || h <= 0) return;
	for (; h > 0; h--, y++) {
		uint16_t *p = fb + (size_t)y * SW + x;
		int i;
		for (i = 0; i < w; i++) p[i] = (uint16_t)c;
	}
}
static void px_frame(int x, int y, int w, int h, unsigned c) {
	px_fill(x, y, w, 1, c); px_fill(x, y + h - 1, w, 1, c);
	px_fill(x, y, 1, h, c); px_fill(x + w - 1, y, 1, h, c);
}
static void px_round(int x, int y, int w, int h, unsigned c) {		/* rectangle aux coins coupés */
	px_fill(x + 1, y, w - 2, h, c);
	px_fill(x, y + 1, w, h - 2, c);
}
static void px_char(int x, int y, int ch, unsigned fg, int bg) {
	const uint8_t *bm;
	int r, c;
	if (x <= -FONT_W || x >= SW || y <= -FONT_H || y >= SH) return;
	if (ch < 0x20 || ch > 0x7e) ch = '?';
	bm = font_data + (ch - 0x20) * FONT_H;
	for (r = 0; r < FONT_H; r++) {
		unsigned bits = bm[r];
		int yy = y + r;
		if (yy < 0 || yy >= SH) continue;
		for (c = 0; c < FONT_W; c++, bits <<= 1) {
			int xx = x + c;
			if (xx < 0 || xx >= SW) continue;
			if (bits & 0x80) fb[(size_t)yy * SW + xx] = (uint16_t)fg;
			else if (bg >= 0) fb[(size_t)yy * SW + xx] = (uint16_t)bg;
		}
	}
}
static int px_text(int x, int y, const char *s, unsigned fg, int bg, int maxch) {	/* renvoie la largeur dessinée */
	int n = 0;
	for (; *s && (maxch < 0 || n < maxch); s++, n++, x += FONT_W) px_char(x, y, (unsigned char)*s, fg, bg);
	return n * FONT_W;
}
static void px_text_c(int cx, int y, const char *s, unsigned fg, int bg) {
	int w = (int)strlen(s) * FONT_W;
	if (w > SW) w = SW;
	px_text(cx - w / 2, y, s, fg, bg, SW / FONT_W);
}
static void px_text_big(int x, int y, const char *s, int scale, unsigned fg) {		/* texte agrandi (écran de démarrage, icônes) */
	for (; *s; s++, x += FONT_W * scale) {
		int ch = (unsigned char)*s, r, c;
		const uint8_t *bm;
		if (ch < 0x20 || ch > 0x7e) ch = '?';
		bm = font_data + (ch - 0x20) * FONT_H;
		for (r = 0; r < FONT_H; r++)
			for (c = 0; c < FONT_W; c++)
				if (bm[r] & (0x80 >> c)) px_fill(x + c * scale, y + r * scale, scale, scale, fg);
	}
}
static void ellipsis(char *dst, size_t sz, const char *s, int maxch) {		/* « nom très lo.. » */
	int n = (int)strlen(s);
	if (maxch < 3) maxch = 3;
	if ((size_t)maxch >= sz) maxch = (int)sz - 1;
	if (n <= maxch) snprintf(dst, sz, "%s", s);
	else snprintf(dst, sz, "%.*s..", maxch - 2, s);
}

static void clear_screen(void) { px_fill(0, 0, SW, SH, th->bg); }

/* barre du haut : titre à gauche (tronqué par la gauche pour un chemin), information à droite */
static void ui_header(const char *left, const char *right) {
	char b[LX_PATH + 4];
	int rw = right ? (int)strlen(right) * FONT_W + 8 : 0, maxch = (SW - 12 - rw) / FONT_W, n = (int)strlen(left);
	px_fill(0, 0, SW, HDR_H, th->header);
	px_fill(0, HDR_H - 1, SW, 1, th->accent);
	if (maxch < 4) maxch = 4;
	if (n > maxch && n < LX_PATH) { snprintf(b, sizeof(b), "..%s", left + n - (maxch - 2)); left = b; }
	px_text(6, 2, left, th->text, -1, maxch);
	if (right) px_text(SW - 6 - (rw - 8), 2, right, th->muted, -1, -1);
}
static void draw_title(const char *text) { ui_header(text, NULL); }

static void draw_softkeys(const char *l, const char *c, const char *r) {
	int y = SH - HDR_H, cl = (int)strlen(c) * FONT_W, rl = (int)strlen(r) * FONT_W;
	px_fill(0, y, SW, HDR_H, th->header);
	px_fill(0, y, SW, 1, th->border);
	px_text(6, y + 2, l, th->muted, -1, -1);
	px_text((SW - cl) / 2, y + 2, c, th->accent, -1, -1);
	px_text(SW - 6 - rl, y + 2, r, th->muted, -1, -1);
}

/* icône d'un fichier ou d'un dossier : carré arrondi, lettre colorée selon l'extension ; kind 0 fichier, 1 dossier, 2 dossier parent */
static void ui_icon(int x, int y, int s, int kind, const char *name) {
	unsigned col = th->accent;
	const char *e = name ? strrchr(name, '.') : NULL;
	px_round(x, y, s, s, th->icon);
	if (kind == 1 || kind == 2) {
		int bw = s * 2 / 3, bh = s / 2, bx = x + (s - bw) / 2, by = y + (s - bh) / 2 + 2, k;
		px_fill(bx, by - 3, bw / 2, 4, th->warn);
		px_fill(bx, by, bw, bh, th->warn);
		if (kind == 2) for (k = 0; k < 4; k++) px_fill(x + s / 2 - k, by + 3 + k, 2 * k + 1, 1, th->icon);	/* flèche vers le haut */
		return;
	}
	if (e && !strcasecmp(e, ".vre")) col = th->success;
	else if (e && !strcasecmp(e, ".axf")) col = th->warn;
	else if (e && strcasecmp(e, ".vxp")) col = th->muted;
	{
		int ch = name && name[0] ? (unsigned char)name[0] : '#';
		if (ch >= 'a' && ch <= 'z') ch -= 32;
		if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9'))) ch = '#';
		px_char(x + (s - FONT_W) / 2, y + (s - FONT_H) / 2 - 2, ch, col, -1);
		px_fill(x + 4, y + s - 5, s - 8, 2, col);
	}
}


/* ---------- icônes des applis : cache /mre/icons/Ixxxxxxxx.ico ----------
 * fichier : « FPI1 », taille du .vxp, 1 (icône) ou 0 (pas d'icône), puis 32x32 pixels RGB565 (0xF81F = transparent).
 * L'icône est lue dans la ressource « AppLogo.img » de l'appli (mreicon.c) quand on ouvre l'appli ou avec « Scan icons » du menu. */
#define ICON_MAGIC 0x31495046u
#define ICON_SLOTS 20
typedef struct { uint32_t key; int8_t state; uint16_t px[MRE_ICON_PX * MRE_ICON_PX]; } icon_slot_t;	/* state : 1 = icône, 2 = « pas d'icône », 3 = pas de fichier */
static icon_slot_t icon_slot[ICON_SLOTS];
static int icon_next, icon_dir_state;

static uint32_t icon_key(const char *path) {
	uint32_t h = 2166136261u;
	for (; *path; path++) h = (h ^ (uint8_t)(*path >= 'A' && *path <= 'Z' ? *path + 32 : *path)) * 16777619u;
	return h ? h : 1;
}
static void icon_mkdir(void) {
	unsigned c;
	if (icon_dir_state) return;
	if (fat_dir_clust(&fatdata_glob, "/mre/icons")) { icon_dir_state = 1; return; }
	c = fat_dir_clust(&fatdata_glob, "/mre");
	icon_dir_state = 2;
	if (c && fat_make_dir(&fatdata_glob, c, "icons")) {
		fat_flush_buf1(&fatdata_glob); fat_flush_buf2(&fatdata_glob);
		if (fat_dir_clust(&fatdata_glob, "/mre/icons")) icon_dir_state = 1;
	}
}
static void icon_file(char *b, size_t n, uint32_t key) {
	snprintf(b, n, icon_dir_state == 1 ? "/mre/icons/I%08X.ico" : "/mre/I%08X.ico", (unsigned)key);
}
static icon_slot_t *icon_slot_for(uint32_t key) {
	int i;
	for (i = 0; i < ICON_SLOTS; i++) if (icon_slot[i].state && icon_slot[i].key == key) return &icon_slot[i];
	i = icon_next; icon_next = (icon_next + 1) % ICON_SLOTS;
	icon_slot[i].key = key; icon_slot[i].state = 0;
	return &icon_slot[i];
}
/* pixels de l'icône de l'appli (NULL si inconnue) ; lit le fichier de cache au premier appel */
static const uint16_t *icon_get(const char *path, uint32_t size) {
	uint32_t key = icon_key(path), hd[3];
	icon_slot_t *s = icon_slot_for(key);
	if (!s->state) {
		char fn[40];
		FILE *f;
		s->state = 3;
		if (!icon_dir_state && fat_dir_clust(&fatdata_glob, "/mre/icons")) icon_dir_state = 1;
		icon_file(fn, sizeof(fn), key);
		f = MRE_FOPEN(fn, "rb");
		if (f) {
			if (fread(hd, 1, 12, f) == 12 && hd[0] == ICON_MAGIC && hd[1] == size) {
				if (hd[2] == 1 && fread(s->px, 1, sizeof(s->px), f) == sizeof(s->px)) s->state = 1;
				else if (hd[2] == 0) s->state = 2;
			}
			fclose(f);
		}
	}
	return s->state == 1 ? s->px : NULL;
}
/* écrit le cache (px = NULL : « cette appli n'a pas d'icône ») */
static void icon_store(const char *path, uint32_t size, const uint16_t *px) {
	uint32_t key = icon_key(path), hd[3];
	icon_slot_t *s = icon_slot_for(key);
	char fn[40];
	FILE *f;
	icon_mkdir();
	icon_file(fn, sizeof(fn), key);
	hd[0] = ICON_MAGIC; hd[1] = size; hd[2] = px ? 1 : 0;
	f = MRE_FOPEN(fn, "wb");
	if (f) { fwrite(hd, 1, 12, f); if (px) fwrite(px, 1, MRE_ICON_PX * MRE_ICON_PX * 2, f); fclose(f); }
	if (px) { memcpy(s->px, px, sizeof(s->px)); s->state = 1; } else s->state = 2;
}
/* appli dont les ressources sont lues : crée l'icône si le cache n'en a pas */
static void icon_ensure(const char *path, const vxp_t *v, uint32_t size) {
	uint16_t px[MRE_ICON_PX * MRE_ICON_PX];
	uint32_t key = icon_key(path);
	icon_slot_t *s = icon_slot_for(key);
	(void)icon_get(path, size);
	if (s->state == 1 || s->state == 2) return;
	icon_store(path, size, mre_icon_from_vxp(v, px) ? px : NULL);
}
/* lit le .vxp entier, en tire l'icône et la met en cache : 1 = icône, 0 = pas d'icône, -1 = impossible (mémoire, lecture) */
static int icon_scan_file(const char *path, uint32_t size) {
	FILE *f;
	uint8_t *b;
	vxp_t v;
	uint16_t px[MRE_ICON_PX * MRE_ICON_PX];
	int r;
	if (size < 64 || size > 8 * 1024 * 1024) return -1;
	b = (uint8_t *)malloc(size);
	if (!b) return -1;
	f = MRE_FOPEN(path, "rb");
	if (!f || fread(b, 1, size, f) != size) { if (f) fclose(f); free(b); return -1; }
	fclose(f);
	if (vxp_parse(&v, b, size)) { free(b); icon_store(path, size, NULL); return 0; }
	vxp_scan_resources(&v);
	r = mre_icon_from_vxp(&v, px);
	icon_store(path, size, r ? px : NULL);
	vxp_free(&v);
	free(b);
	return r;
}
static uint32_t icon_recip(int s) { return s == 28 ? 74898u : s == 36 ? 58254u : s == 40 ? 52429u : 65536u; }	/* (32 << 16) / s, sans division */
/* comme ui_icon, mais avec la vraie icône de l'appli si elle est connue */
static void ui_icon_app(int x, int y, int s, int kind, const char *name, const char *path, uint32_t size) {
	const uint16_t *ic = NULL;
	const char *e = name ? strrchr(name, '.') : NULL;
	if (kind == 0 && path && e && (!strcasecmp(e, ".vxp") || !strcasecmp(e, ".vre"))) ic = icon_get(path, size);
	if (!ic) { ui_icon(x, y, s, kind, name); return; }
	{
		uint32_t rc = icon_recip(s);
		int xx, yy;
		px_round(x, y, s, s, th->icon);
		for (yy = 0; yy < s; yy++) {
			int py = y + yy;
			const uint16_t *row = ic + ((((uint32_t)yy * rc) >> 16) * MRE_ICON_PX);
			if (py < 0 || py >= SH) continue;
			for (xx = 0; xx < s; xx++) {
				int pxx = x + xx;
				uint16_t c = row[((uint32_t)xx * rc) >> 16];
				if (c == 0xF81Fu || pxx < 0 || pxx >= SW) continue;
				fb[(size_t)py * SW + pxx] = c;
			}
		}
	}
}

/* taille lisible : 512 B, 12.3 KB, 1.4 MB */
static void fmt_size(char *b, size_t n, uint32_t s) {
	if (s < 1024) snprintf(b, n, "%u B", (unsigned)s);
	else if (s < 1024 * 1024) snprintf(b, n, "%u.%u KB", (unsigned)(s >> 10), (unsigned)(((s & 1023) * 10) >> 10));
	else snprintf(b, n, "%u.%u MB", (unsigned)(s >> 20), (unsigned)((((s & 0xfffff) >> 10) * 10) >> 10));
}


/* ---------- touches ---------- */

static uint8_t keydown[64];

static void quit_app(int code);
static int h_pick(int mode, const char *start, int type, char *out, int outsize);
static int frame_cap_ms = 30;	/* écart minimal entre deux affichages (0 = aucun) : réglage de l'écran d'informations, touche 8 */

/* ---------- protection contre les gels ----------
 * 1. plantage de l'appli (accès mémoire invalide, instruction illégale) : l'appli est arrêtée, adresse du plantage dans le journal.
 *    Avant : le framework bouclait indéfiniment -> il fallait retirer la batterie. Hors appli : redémarrage immédiat (0,5 s).
 * 2. appli qui boucle sur des appels d'API : appuyer sur la touche de sortie (celle qui quitte fpmre) l'arrête, même si la boucle d'événements ne tourne plus.
 * 3. appli figée sans appeler l'API : chien de garde matériel (option « Watchdog », écran d'informations, touche 7) : redémarrage après 30 s. */
#define WDG_TICKS (30 * 32768u)
#ifndef MRE_HOST_TEST
/* chien de garde « à nourrir » : sys_wdg_reset() (syscode.c) déclenche un reset et ne revient jamais ; ces fonctions arment le même compteur avec un long délai,
 * le rechargent, puis l'arrêtent. Séquence identique (verrou 0xe551, CTRL = CNT_EN | RST_EN, chargement HAUT puis BAS comme le pilote Linux sprd_wdt).
 * Définies ici (et non dans syscode.c) pour ne rien changer au code partagé de fpdoom. */
#if defined(CHIP) && CHIP
#define _chip CHIP
#else
extern int _chip;
#endif
void adi_write_or(uint32_t addr, uint32_t val);	/* défini dans syscode.c, non déclaré dans syscode.h */
static uint32_t wdg_base(void) { return _chip == 1 ? 0x82001040 : 0x82001480; }
static void wdg_load(uint32_t wdg, unsigned val) {
	adi_write(wdg + 0x20, 0xe551);		/* UNLOCK */
	adi_write(wdg + 4, val >> 16);		/* LOAD_HIGH */
	adi_write(wdg + 0, val & 0xffff);	/* LOAD_LOW : recharge le compteur */
}
static void mre_wdg_start(unsigned val) {
	uint32_t wdg = wdg_base();
	if (_chip == 1) { adi_write_or(0x82001408, 4); adi_write_or(0x82001410, 4); }
	else { adi_write(0x820010e0, 4); adi_write(0x820010e4, 2); }
	adi_write(wdg + 0x20, 0xe551);
	adi_write_or(wdg + 8, 9);
	wdg_load(wdg, val);
	adi_write_or(wdg + 8, 2);
	adi_write(wdg + 0x20, ~0xe551);
}
static void mre_wdg_feed(unsigned val) { uint32_t wdg = wdg_base(); wdg_load(wdg, val); adi_write(wdg + 0x20, ~0xe551); }
static void mre_wdg_stop(void) {
	uint32_t wdg = wdg_base();
	adi_write(wdg + 0x20, 0xe551);
	adi_write(wdg + 8, adi_read(wdg + 8) & ~(9u | 2u));
	adi_write(wdg + 0x20, ~0xe551);
}
#else
static void mre_wdg_start(unsigned val) { (void)val; }
static void mre_wdg_feed(unsigned val) { (void)val; }
static void mre_wdg_stop(void) {}
#endif
static int wdg_on, wdg_armed;
static uint32_t wdg_t, loop_t;
static void wdg_feed_if_due(void) {
	uint32_t n;
	if (!wdg_armed) return;
	n = sys_timer_ms();
	if ((int32_t)(n - wdg_t) >= 1000) { wdg_t = n; mre_wdg_feed(WDG_TICKS); }
}
static struct { int type, key; } evq[32];
static int evq_w, evq_r;
static int next_event(int *key) {
	if (evq_r != evq_w) { int t = evq[evq_r].type; *key = evq[evq_r].key; evq_r = (evq_r + 1) & 31; return t; }
	return sys_event(key);
}
/* appelé par mre toutes les 1024 appels d'API : recharge le chien de garde ; renvoie 1 pour arrêter l'appli */
static int h_attn(void) {
	int type, key = 0, quit = 0;
	wdg_feed_if_due();
	while ((type = sys_event(&key)) != EVENT_END) {
		int k = key & 0x7fff;
		if ((type == EVENT_QUIT || (type == EVENT_KEYDOWN && k == 0x100)) && (int32_t)(sys_timer_ms() - loop_t) > 1500) { quit = 1; continue; }
		if (((evq_w + 1) & 31) != evq_r) { evq[evq_w].type = type; evq[evq_w].key = key; evq_w = (evq_w + 1) & 31; }
	}
	return quit;
}
#ifndef MRE_HOST_TEST
void mre_except_c(uint32_t fsr, uint32_t far, uint32_t pc, const uint32_t *regs) {	/* appelé par mre_except_tramp / mre_undef_tramp (mrecall.c) */
	if (mre_in_app()) { if (mre_try_fixup(fsr, far, pc, (uint32_t *)regs)) return; mre_crash(fsr, far, pc, regs); }
	sys_wdg_reset(SYS_RESET_DELAY);
}
static void install_handlers(void) {
	volatile uint32_t *p = (volatile uint32_t *)((uint8_t *)CHIPRAM_ADDR + 0x19000);
	p[0x24 / 4] = (uint32_t)(intptr_t)&mre_except_tramp;
	p[0x28 / 4] = (uint32_t)(intptr_t)&mre_undef_tramp;
	clean_invalidate_dcache();
	invalidate_icache();
}
#endif

/* attend une touche (bloquant) : renvoie le code KEYPAD ; quitte si Power + soft droite */
static int wait_key(void) {
	for (;;) {
		int key = 0, type;
		wdg_feed_if_due();
		while ((type = sys_event(&key)) != EVENT_END) {
			key &= 0x7fff;
			if (type == EVENT_QUIT || (type == EVENT_KEYDOWN && key == 0x100)) quit_app(0);
			if (type == EVENT_KEYDOWN) return key;
		}
		sys_wait_ms(10);
	}
}



/* ---------- affichage ---------- */

/* journal en surimpression : 0 = non, 1 = toujours, 2 = auto (défaut : seulement les 8 s qui suivent une nouvelle ligne : redessiner 6 lignes
 * de texte à chaque image ralentit les jeux) */
static int overlay_on = 2, app_active;
static uint32_t overlay_until;
static int overlay_visible(void) { return overlay_on == 1 || (overlay_on == 2 && (int32_t)(overlay_until - sys_timer_ms()) > 0); }

/* les dernières lignes du journal, en bas de l'écran (utile pour voir où une appli s'arrête) */
static void draw_overlay(void) {
	int n = mre_log_count(), lines = n < 6 ? n : 6, i;
	for (i = 0; i < lines; i++) draw_str(0, rows - lines + i, mre_log_line(n - lines + i), cols, C_DIR, C_BG);
}

/* statistiques d'affichage (visibles avec Log overlay = On) : images/s et temps passé à attendre l'écran (LCD) */
static uint32_t st_t0, st_frames, st_wait, st_fps, st_waitms;
static int pink_fix = 1;		/* pink=1 : le magenta pur (0xF81F) qui reste dans l'image finale devient noir (couleur « transparente » oubliée par l'appli : cadre rose) */
static void strip_magenta(uint16_t *p, size_t n) {
	uint32_t *q = (uint32_t *)p;
	size_t m = n >> 1, i;
	for (i = 0; i < m; i++) {
		uint32_t v = q[i], lo = v & 0xffffu, hi = v >> 16;
		if (lo == 0xF81Fu || hi == 0xF81Fu) { if (lo == 0xF81Fu) lo = 0; if (hi == 0xF81Fu) hi = 0; q[i] = lo | (hi << 16); }
	}
	if ((n & 1) && p[n - 1] == 0xF81Fu) p[n - 1] = 0;
}
static uint32_t st_prof[4];		/* ms par seconde : blt, composition, fichiers, décodage (surimpression « Log overlay: Always ») */
static void h_present(const uint16_t *scr, int w, int h) {
	int y, n = w < SW ? w : SW;
	uint32_t t = sys_timer_ms();
	FRAME_BEGIN();
	st_wait += sys_timer_ms() - t;
	if (w == SW && h <= SH) memcpy(fb, scr, (size_t)w * h * 2);
	else for (y = 0; y < h && y < SH; y++) memcpy(fb + (size_t)y * SW, scr + (size_t)y * w, (size_t)n * 2);
	if (pink_fix) { if (w == SW && h <= SH) strip_magenta(fb, (size_t)w * h); else for (y = 0; y < h && y < SH; y++) strip_magenta(fb + (size_t)y * SW, (size_t)n); }
	st_frames++;
	wdg_feed_if_due();
	if ((int32_t)(t - st_t0) >= 1000) { int pi; st_fps = st_frames; st_waitms = st_wait; st_frames = st_wait = 0; st_t0 = t; for (pi = 0; pi < 4; pi++) { st_prof[pi] = mre_prof[pi]; mre_prof[pi] = 0; } }
	if (overlay_visible()) draw_overlay();
	if (overlay_on == 1) {
		char b[40];
		snprintf(b, sizeof(b), "%ufps lcd%ums", (unsigned)st_fps, (unsigned)st_waitms); draw_str(0, 0, b, cols, C_DIR, C_BG);
		snprintf(b, sizeof(b), "blt%u cmp%u io%u dec%u", (unsigned)st_prof[0], (unsigned)st_prof[1], (unsigned)st_prof[2], (unsigned)st_prof[3]); draw_str(0, 1, b, cols, C_DIR, C_BG);
	}
	FRAME_END();
}
static void h_log(void) {
	overlay_until = sys_timer_ms() + 8000;
	if (!app_active || !overlay_on) return;
	FRAME_BEGIN();
	draw_overlay();
	FRAME_END();
}
static uint32_t h_ticks(void) { return sys_timer_ms(); }

/* ---------- écran d'informations ---------- */



/* ---------- touches : téléphone -> VM_KEY_* ---------- */

/* ---------- réglages mémorisés (/mre/fpmre.cfg) et vitesse du processeur ---------- */
#define CFG_PATH "/mre/fpmre.cfg"
static int cpu_sel_boot = -1, cpu_choice;		/* cpu_choice : 0 = fréquence du démarrage, sinon rang dans cpu_opt */
static int cpu_opt[4], cpu_opt_n;			/* sélecteurs plus lents que celui du démarrage (>= 100 MHz) */
#ifndef MRE_HOST_TEST
#define MEM4(a) (*(volatile uint32_t *)(a))
static uint32_t cpu_reg(void) { return _chip == 3 ? 0x8b000040u : 0x8b00004cu; }
static unsigned cpu_x10(int sel) {			/* MHz x 10, mêmes tables que get_cpu_freq de syscode.c (multiples de 2,6 MHz) */
	static const uint8_t t1[4] = { 10, 40, 80, 80 }, t2[4] = { 10, 80, 96, 120 }, t3[4] = { 10, 80, 40, 60 };
	const uint8_t *t = _chip == 1 ? t1 : _chip == 3 ? t3 : t2;
	return (unsigned)t[sel & 3] * 26;
}
static int cpu_get_sel(void) { return (int)(MEM4(cpu_reg()) & 3); }
static void cpu_set_sel(int sel) { MEM4(cpu_reg()) = (MEM4(cpu_reg()) & ~3u) | (uint32_t)(sel & 3); }
#else
static unsigned cpu_x10(int sel) { return sel == 0 ? 260 : sel == 1 ? 2080 : 1560; }
static int cpu_get_sel(void) { return 1; }
static void cpu_set_sel(int sel) { (void)sel; }
#endif
static void cpu_init_options(void) {
	int s;
	cpu_sel_boot = cpu_get_sel();
	cpu_opt_n = 0;
	for (s = 0; s < 4; s++) {
		unsigned f = cpu_x10(s);
		int dup = 0, i;
		for (i = 0; i < cpu_opt_n; i++) if (cpu_x10(cpu_opt[i]) == f) dup = 1;
		if (!dup && f < cpu_x10(cpu_sel_boot) && f >= 1000) cpu_opt[cpu_opt_n++] = s;
	}
	cpu_choice = 0;
}
static void cpu_apply(void) { cpu_set_sel(cpu_choice > 0 && cpu_choice <= cpu_opt_n ? cpu_opt[cpu_choice - 1] : cpu_sel_boot); }
static unsigned cpu_cur_x10(void) { return cpu_x10(cpu_choice > 0 && cpu_choice <= cpu_opt_n ? cpu_opt[cpu_choice - 1] : cpu_sel_boot); }

static int wt_on;		/* wt=1 dans fpmre.cfg : RAM en write-through pendant l'appli (code natif chargé en mémoire) */
static void cfg_save(void) {
	char b[240];
	FILE *f;
	int n = snprintf(b, sizeof(b), "theme=%d\nview=%d\nframe=%d\nwdg=%d\noverlay=%d\ncache=%d\nmagenta=%d\nprops=%d\ncpu=%d\nwt=%d\npink=%d\n",
		ui_theme, ui_grid, frame_cap_ms, wdg_on, overlay_on, mre_cache_sync(), mre_magenta(), mre_prop_sdk(), (int)(cpu_cur_x10() / 10), wt_on, pink_fix);
	f = MRE_FOPEN(CFG_PATH, "wb");
	if (!f) return;
	fwrite(b, 1, (size_t)n, f);
	fclose(f);
}
static void cfg_load(void) {
	char b[256], *p;
	FILE *f = MRE_FOPEN(CFG_PATH, "rb");
	size_t n;
	if (!f) return;
	n = fread(b, 1, sizeof(b) - 1, f);
	fclose(f);
	b[n] = 0;
	for (p = b; *p;) {
		char *eq = strchr(p, '='), *nl = strchr(p, '\n');
		int v;
		if (!eq || (nl && eq > nl)) { if (!nl) break; p = nl + 1; continue; }
		v = atoi(eq + 1);
		if (!strncmp(p, "theme=", 6)) ui_theme = v >= 0 && v < NTHEMES ? v : 0;
		else if (!strncmp(p, "view=", 5)) ui_grid = v ? 1 : 0;
		else if (!strncmp(p, "frame=", 6)) frame_cap_ms = v == 20 || v == 30 || v == 50 ? v : 0;
		else if (!strncmp(p, "wdg=", 4)) wdg_on = v ? 1 : 0;
		else if (!strncmp(p, "overlay=", 8)) overlay_on = v >= 0 && v <= 2 ? v : 2;
		else if (!strncmp(p, "cache=", 6)) mre_set_cache_sync(v ? 1 : 0);
		else if (!strncmp(p, "wt=", 3)) wt_on = v ? 1 : 0;
		else if (!strncmp(p, "pink=", 5)) pink_fix = v ? 1 : 0;
		else if (!strncmp(p, "magenta=", 8)) mre_set_magenta(v ? 1 : 0);
		else if (!strncmp(p, "props=", 6)) mre_set_prop_sdk(v ? 1 : 0);
		else if (!strncmp(p, "cpu=", 4)) { int i; for (i = 0; i < cpu_opt_n; i++) if ((int)(cpu_x10(cpu_opt[i]) / 10) == v) cpu_choice = i + 1; }
		if (!nl) break;
		p = nl + 1;
	}
	th = &themes[ui_theme];
}

/* ---------- fenêtres : menu contextuel, boîte d'erreur, réglages ---------- */

/* menu contextuel sur l'écran courant (redessiné par bg s'il est donné) ; renvoie l'index choisi ou -1 */
static int ui_popup(const char *title, const char *const *items, int n, int *selp, void (*bg)(void)) {
	int sel = selp ? *selp : 0, bw = SW - 24 < 196 ? SW - 24 : 196, ih = 26, bh = 26 + n * ih + 6, bx, by;
	if (bw < 100) bw = SW - 4;
	bx = (SW - bw) / 2;
	by = (SH - bh) / 2;
	if (by < HDR_H) by = HDR_H;
	if (by + bh > SH - HDR_H) by = SH - HDR_H - bh;
	if (by < 0) by = 0;
	for (;;) {
		int i, key;
		FRAME_BEGIN();
		if (bg) bg();
		px_fill(bx - 2, by - 2, bw + 4, bh + 4, th->bg);
		px_round(bx, by, bw, bh, th->card);
		px_frame(bx, by, bw, bh, th->accent);
		px_text(bx + 8, by + 4, title, th->accent, -1, (bw - 16) / FONT_W);
		px_fill(bx + 6, by + 22, bw - 12, 1, th->border);
		for (i = 0; i < n; i++) {
			int yy = by + 26 + i * ih;
			if (i == sel) px_fill(bx + 4, yy, bw - 8, ih - 2, th->accent);
			px_text(bx + 12, yy + 4, items[i], i == sel ? th->bg : th->text, -1, (bw - 24) / FONT_W);
		}
		FRAME_END();
		key = wait_key();
		if (key == KEYPAD_UP) sel = sel ? sel - 1 : n - 1;
		else if (key == KEYPAD_DOWN) sel = sel + 1 < n ? sel + 1 : 0;
		else if (key == KEYPAD_CENTER || key == KEYPAD_LSOFT) { if (selp) *selp = sel; return sel; }
		else if (key == KEYPAD_RSOFT) { if (selp) *selp = sel; return -1; }
	}
}

/* boîte de message : kind 0 erreur (rouge), 1 avertissement (jaune), 2 information (accent) */
static void ui_dialog(int kind, const char *title, const char *l1, const char *l2) {
	unsigned col = kind == 0 ? th->danger : kind == 1 ? th->warn : th->accent;
	const char *msgs[2];
	int bw = SW - 16 < 216 ? SW - 16 : 216, per = (bw - 20) / FONT_W, bh, bx, by, i;
	msgs[0] = l1; msgs[1] = l2;
	bh = 78 + 2 * 18 + 30;
	if (bh > SH - 2 * HDR_H - 4) bh = SH - 2 * HDR_H - 4;
	bx = (SW - bw) / 2;
	by = HDR_H + (SH - 2 * HDR_H - bh) / 2;
	FRAME_BEGIN();
	clear_screen();
	ui_header("fpmre", NULL);
	px_round(bx, by, bw, bh, th->card);
	px_frame(bx, by, bw, bh, col);
	px_round(bx + bw / 2 - 16, by + 8, 32, 32, col);
	px_text_big(bx + bw / 2 - 8, by + 8, kind == 0 ? "x" : "!", 2, th->bg);
	{ char t[48]; ellipsis(t, sizeof(t), title, per); px_text_c(bx + bw / 2, by + 46, t, col, -1); }
	for (i = 0; i < 2; i++) {
		char t[LX_PATH];
		if (!msgs[i] || !msgs[i][0]) continue;
		ellipsis(t, sizeof(t), msgs[i], per);
		px_text_c(bx + bw / 2, by + 70 + i * 18, t, i == 0 ? th->text : th->muted, -1);
	}
	px_round(bx + bw / 2 - 28, by + bh - 30, 56, 22, th->accent);
	px_text_c(bx + bw / 2, by + bh - 27, "OK", th->bg, -1);
	draw_softkeys("", "OK", "");
	FRAME_END();
	(void)wait_key();
}

static void setting_value(int k, char *v, size_t n) {
	switch (k) {
	case 0: snprintf(v, n, "%s", th->name); break;
	case 1: snprintf(v, n, "%s", ui_grid ? "Grid" : "List"); break;
	case 2: if (frame_cap_ms) snprintf(v, n, "%d ms", frame_cap_ms); else snprintf(v, n, "Off"); break;
	case 3: snprintf(v, n, "%s", wdg_on ? "On" : "Off"); break;
	case 4: snprintf(v, n, "%s", overlay_on == 1 ? "On" : overlay_on == 2 ? "Auto" : "Off"); break;
	case 5: snprintf(v, n, "%s", mre_cache_sync() ? "On" : "Off"); break;
	case 6: snprintf(v, n, "%s", mre_magenta() ? "On" : "Off"); break;
	case 7: snprintf(v, n, "%s", mre_prop_sdk() ? "SDK" : "MREmu"); break;
	case 8:
		if (cpu_choice == 0) snprintf(v, n, "Boot %u MHz", cpu_cur_x10() / 10);
		else snprintf(v, n, "%u MHz", cpu_cur_x10() / 10);
		break;
	default: snprintf(v, n, "440 Hz"); break;
	}
}
static void setting_change(int k, int dir) {
	switch (k) {
	case 0: ui_theme = (ui_theme + dir + NTHEMES) % NTHEMES; th = &themes[ui_theme]; break;
	case 1: ui_grid = !ui_grid; break;
	case 2: frame_cap_ms = dir > 0 ? (frame_cap_ms == 0 ? 20 : frame_cap_ms == 20 ? 30 : frame_cap_ms == 30 ? 50 : 0)
					      : (frame_cap_ms == 0 ? 50 : frame_cap_ms == 50 ? 30 : frame_cap_ms == 30 ? 20 : 0); break;
	case 3: wdg_on = !wdg_on; break;
	case 4: overlay_on = (overlay_on + dir + 3) % 3; break;
	case 5: mre_set_cache_sync(!mre_cache_sync()); break;
	case 6: mre_set_magenta(!mre_magenta()); break;
	case 7: mre_set_prop_sdk(!mre_prop_sdk()); break;
	case 8:
		cpu_choice = (cpu_choice + dir + cpu_opt_n + 1) % (cpu_opt_n + 1);
		cpu_apply();
		break;
	default: break;
	}
}

#define NSETTINGS 10
static void audio_test_screen(void) {
	static uint8_t wav[44 + 3200];
	static int prepared;
	int type, key = 0, failed = 0;
	if (!prepared) {
		unsigned i;
		memcpy(wav, "RIFF", 4); wav[4] = 0xA4; wav[5] = 0x0C; wav[6] = wav[7] = 0;
		memcpy(wav + 8, "WAVEfmt ", 8);
		wav[16] = 16; wav[17] = wav[18] = wav[19] = 0;
		wav[20] = 1; wav[21] = 0; wav[22] = 1; wav[23] = 0;
		wav[24] = 0x80; wav[25] = 0x3E; wav[26] = wav[27] = 0;
		wav[28] = 0x00; wav[29] = 0x7D; wav[30] = wav[31] = 0;
		wav[32] = 2; wav[33] = 0; wav[34] = 16; wav[35] = 0;
		memcpy(wav + 36, "data", 4); wav[40] = 0x80; wav[41] = 0x0C; wav[42] = wav[43] = 0;
		{
			unsigned phase = 0;
			for (i = 0; i < 1600; i++) {
				int16_t sample = phase < 8000u ? 12000 : -12000;
				wav[44 + i * 2] = (uint8_t)sample;
				wav[45 + i * 2] = (uint8_t)((uint16_t)sample >> 8);
				phase += 440u;
				if (phase >= 16000u) phase -= 16000u;
			}
		}
		prepared = 1;
	}
	if (mre_audio_play(wav, sizeof(wav), 0, NULL, NULL) < 0) {
		ui_dialog(0, "Audio test", "Cannot start test tone", "");
		return;
	}
	FRAME_BEGIN();
	clear_screen();
	ui_header("Audio test", "B310E / speaker");
	px_text_c(SW / 2, SH / 2 - 24, "440 Hz test tone", th->accent, -1);
	px_text_c(SW / 2, SH / 2, "Press any key to stop", th->text, -1);
	draw_softkeys("", "Stop", "");
	FRAME_END();
	for (;;) {
		wdg_feed_if_due();
		mre_audio_pump();
		if (!mre_audio_playing()) { failed = 1; break; }
		while ((type = sys_event(&key)) != EVENT_END) {
			if (type == EVENT_QUIT || type == EVENT_KEYDOWN) goto stop_test;
		}
		sys_wait_ms(4);
	}
stop_test:
	mre_audio_shutdown();
	ui_dialog(failed ? 1 : 2, "Audio test", failed ? "Audio backend stopped" : "Test stopped", failed ? "See snd: lines in the log" : "");
}

static void settings_screen(void) {
	static const char *const labels[NSETTINGS] = { "Theme", "View", "Frame cap", "Watchdog 30s", "Log overlay", "Cache sync", "Magenta key", "Img props", "CPU speed", "Test speaker" };
	int sel = 0;
	for (;;) {
		int i, key, vis = (SH - 2 * HDR_H - 4) / 24, top;
		if (vis < 1) vis = 1;
		top = sel >= vis ? sel - vis + 1 : 0;
		FRAME_BEGIN();
		clear_screen();
		ui_header("Settings", th->name);
		for (i = 0; i < vis && top + i < NSETTINGS; i++) {
			int k = top + i, y = HDR_H + 4 + i * 24, vl;
			char v[32];
			setting_value(k, v, sizeof(v));
			vl = (int)strlen(v) * FONT_W;
			if (k == sel) { px_fill(0, y, SW, 22, th->card); px_fill(0, y, 3, 22, th->accent); }
			px_text(10, y + 3, labels[k], th->text, -1, (SW - 22 - vl) / FONT_W);
			px_text(SW - 8 - vl, y + 3, v, k == sel ? th->accent : th->muted, -1, -1);
		}
		draw_softkeys("", "Change", "Back");
		FRAME_END();
		key = wait_key();
		if (key == KEYPAD_UP) sel = sel ? sel - 1 : NSETTINGS - 1;
		else if (key == KEYPAD_DOWN) sel = sel + 1 < NSETTINGS ? sel + 1 : 0;
		else if (key == KEYPAD_LEFT) { if (sel == 9) audio_test_screen(); else setting_change(sel, -1); }
		else if (key == KEYPAD_RIGHT || key == KEYPAD_CENTER) { if (sel == 9) audio_test_screen(); else setting_change(sel, 1); }
		else if (key == KEYPAD_RSOFT || key == KEYPAD_LSOFT) { cfg_save(); return; }
	}
}

/* écran de démarrage (ui_mockups/06_splash) */
static void ui_splash(void) {
	static const char *const steps[4] = { "Display ... OK", "SD card ... OK", "Heap ... OK", "Loading apps ..." };
	int i, n = 12, sc = SW >= 200 ? 3 : 2;
	for (i = 0; i <= n; i++) {
		int bw = SW * 2 / 3, bx = (SW - bw) / 2, by = SH * 3 / 4, k, shown = i / 3 + 1;
		FRAME_BEGIN();
		clear_screen();
		px_text_big((SW - 5 * FONT_W * sc) / 2, SH / 5, "FPMRE", sc, th->accent);
		px_text_c(SW / 2, SH / 5 + FONT_H * sc + 6, "MRE app launcher", th->text, -1);
		px_text_c(SW / 2, SH / 5 + FONT_H * sc + 26, "v" FPMRE_VERSION, th->muted, -1);
		for (k = 0; k < shown && k < 4; k++) px_text_c(SW / 2, SH / 2 + 10 + k * 18, steps[k], th->muted, -1);
		px_frame(bx, by, bw, 8, th->border);
		px_fill(bx + 1, by + 1, (bw - 2) * i / n, 6, th->accent);
		FRAME_END();
		sys_wait_ms(50);
	}
}

static void message(const char *l1, const char *l2) { ui_dialog(0, l1, l2, ""); }

/* ---------- détails d'une appli, journal, menu en jeu, message ---------- */
static int info_screen(const vxp_t *v, const char *path) {
	const char *base = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
	for (;;) {
		int key, y, k;
		char t[LX_PATH], line[48];
		struct { const char *label; char val[40]; } rows[4];
		FRAME_BEGIN();
		clear_screen();
		ui_header(path, NULL);
		y = HDR_H + 6;
		px_round(6, y, SW - 12, 56, th->card);
		ui_icon_app(14, y + 8, 40, 0, base, path, (uint32_t)(v->orig_size ? v->orig_size : v->size));
		ellipsis(t, sizeof(t), v->name[0] ? v->name : "(no name)", (SW - 70) / FONT_W);
		px_text(62, y + 8, t, th->accent, -1, -1);
		{
			const char *tn = v->is_ads ? "ADS" : "GCC";
			int bw = (int)strlen(tn) * FONT_W + 10;
			px_round(62, y + 30, bw, 18, v->is_ads ? th->success : th->warn);
			px_text(67, y + 31, tn, th->bg, -1, -1);
			if (v->zipped) px_text(62 + bw + 6, y + 31, "zip", th->muted, -1, -1);
		}
		rows[0].label = "File";
		snprintf(rows[0].val, sizeof(rows[0].val), "%u bytes", (unsigned)v->size);
		rows[1].label = "Memory";
		snprintf(rows[1].val, sizeof(rows[1].val), "%u KB asked", (unsigned)v->mem_kb);
		rows[2].label = v->is_ads ? "Image" : "Entry";
		if (v->is_ads) snprintf(rows[2].val, sizeof(rows[2].val), "RO %u RW %u ZI %u", (unsigned)(v->zipped ? v->z_org_ro : v->ro_size), (unsigned)(v->zipped ? v->z_org_rw : v->rw_size), (unsigned)v->zi_size);
		else snprintf(rows[2].val, sizeof(rows[2].val), "%08X", (unsigned)v->e_entry);
		rows[3].label = "Heap";
		snprintf(rows[3].val, sizeof(rows[3].val), "%u KB + image", (unsigned)v->mem_kb);
		y += 64;
		for (k = 0; k < 4; k++, y += 20) {
			px_text(10, y, rows[k].label, th->muted, -1, -1);
			ellipsis(line, sizeof(line), rows[k].val, (SW - 84) / FONT_W);
			px_text(74, y, line, th->text, -1, -1);
		}
		y += 6;
		px_text_c(SW / 2, y, "Menu = settings", th->muted, -1);
		px_text_c(SW / 2, y + 18, "Crash: app stopped, see log", th->muted, -1);
		draw_softkeys("Settings", "Run", "Back");
		FRAME_END();
		key = wait_key();
		if (key == KEYPAD_CENTER) return 1;
		else if (key == KEYPAD_LSOFT) settings_screen();
		else if (key == KEYPAD_RSOFT) return 0;
	}
}
static void show_log(const char *title) {
	int n = mre_log_count(), vis = (SH - 2 * HDR_H) / FONT_H, top;
	char hr[24];
	if (vis < 1) vis = 1;
	top = n > vis ? n - vis : 0;		/* les dernières lignes (plantage) d'abord ; haut/bas pour remonter */
	snprintf(hr, sizeof(hr), "%d lines", n);
	for (;;) {
		int i, key;
		FRAME_BEGIN();
		clear_screen();
		ui_header(title, hr);
		for (i = 0; i < vis && top + i < n; i++) {
			const char *l = mre_log_line(top + i);
			unsigned col = th->text;
			if (l[0] == '?') col = th->warn;
			else if (l[0] == '>') col = th->muted;
			else if (!strncmp(l, "ABORT", 5) || !strncmp(l, "PREFETCH", 8) || !strncmp(l, "UNDEF", 5)) col = th->danger;
			else if (!strncmp(l, "pc=", 3) || !strncmp(l, "lr=", 3)) col = th->accent;
			px_text(4, HDR_H + 2 + i * FONT_H, l, col, -1, (SW - 8) / FONT_W);
		}
		draw_softkeys("", "OK", "");
		FRAME_END();
		key = wait_key();
		if (key == KEYPAD_UP && top > 0) top--;
		else if (key == KEYPAD_DOWN && top + vis < n) top++;
		else if (key == KEYPAD_CENTER || key == KEYPAD_LSOFT || key == KEYPAD_RSOFT) return;
	}
}
/* l'appli a planté : fenêtre « crash » avec adresse, registres et début de pile (ui_mockups/05_error_dialog, écran critique) */
/* vidage du dernier plantage sur la carte (registres, octets autour de pc, pile) : à m'envoyer avec la photo */
static void save_crash_dump(void) {
	unsigned n = 0;
	const uint8_t *d = mre_crash_dump(&n);
	FILE *f;
	if (!d || !n) return;
	f = MRE_FOPEN("/mre/fpmre_crash.bin", "wb");
	if (!f) f = MRE_FOPEN("/fpmre_crash.bin", "wb");
	if (!f) return;
	fwrite(d, 1, n, f);
	fclose(f);
	mre_log("dump: /mre/fpmre_crash.bin");
}

static void ui_crash(void) {
	static const char *const pre[] = { "ABORT", "PREFETCH", "UNDEF", "pc=", "api=", "  <", "lr=", "sp=", "r0=", "r2=", "r4=", "r6=", "[sp]" };
	for (;;) {
		int i, j, key, n = mre_log_count(), shown = 0, y0 = HDR_H + 84, max = (SH - y0 - HDR_H - 8) / FONT_H;
		FRAME_BEGIN();
		clear_screen();
		ui_header("fpmre", "crash");
		px_round(SW / 2 - 16, HDR_H + 8, 32, 32, th->danger);
		px_text_big(SW / 2 - 8, HDR_H + 8, "!", 2, th->bg);
		px_text_c(SW / 2, HDR_H + 46, "App crashed", th->danger, -1);
		px_text_c(SW / 2, HDR_H + 64, "The app was stopped.", th->muted, -1);
		px_round(6, y0 - 2, SW - 12, SH - y0 - HDR_H - 2, th->card);
		for (i = 0; i < n && shown < max; i++) {
			const char *l = mre_log_line(i);
			for (j = 0; j < (int)(sizeof(pre) / sizeof(pre[0])); j++)
				if (!strncmp(l, pre[j], strlen(pre[j]))) {
					px_text(12, y0 + shown * FONT_H, l, j < 3 ? th->danger : j < 6 ? th->accent : th->text, -1, (SW - 24) / FONT_W);
					shown++;
					break;
				}
		}
		draw_softkeys("Log", "OK", "");
		FRAME_END();
		key = wait_key();
		if (key == KEYPAD_LSOFT) show_log("Log");
		else if (key == KEYPAD_CENTER || key == KEYPAD_RSOFT) return;
	}
}

static int vmkey(int key) {
	switch (key) {
	case KEYPAD_UP: return MRE_KEY_UP;
	case KEYPAD_DOWN: return MRE_KEY_DOWN;
	case KEYPAD_LEFT: return MRE_KEY_LEFT;
	case KEYPAD_RIGHT: return MRE_KEY_RIGHT;
	case KEYPAD_CENTER: return MRE_KEY_OK;
	case KEYPAD_LSOFT: return MRE_KEY_LEFT_SOFTKEY;
	case KEYPAD_RSOFT: return MRE_KEY_RIGHT_SOFTKEY;
	case KEYPAD_STAR: return MRE_KEY_STAR;
	case KEYPAD_HASH: return MRE_KEY_POUND;
	case KEYPAD_0: return '0';
	case KEYPAD_1: return '1';
	case KEYPAD_2: return '2';
	case KEYPAD_3: return '3';
	case KEYPAD_4: return '4';
	case KEYPAD_5: return '5';
	case KEYPAD_6: return '6';
	case KEYPAD_7: return '7';
	case KEYPAD_8: return '8';
	case KEYPAD_9: return '9';
	default: return 0;
	}
}

/* menu de l'émulateur (touche d'appel) : 1 = quitter l'appli */

/* ---------- exécution ---------- */

static int app_menu(void) {
	int sel = 0;
	for (;;) {
		char l1[32], l2[32];
		const char *items[5];
		int r;
		snprintf(l1, sizeof(l1), "Log overlay: %s", overlay_on == 1 ? "On" : overlay_on == 2 ? "Auto" : "Off");
		snprintf(l2, sizeof(l2), "Magenta key: %s", mre_magenta() ? "On" : "Off");
		items[0] = "Resume"; items[1] = l1; items[2] = l2; items[3] = "View log"; items[4] = "Quit app";
		r = ui_popup("fpmre menu", items, 5, &sel, NULL);
		if (r <= 0) return 0;
		if (r == 1) overlay_on = (overlay_on + 1) % 3;
		else if (r == 2) mre_set_magenta(!mre_magenta());
		else if (r == 3) show_log("Log");
		else if (r == 4) return 1;
	}
}

static void quit_app(int code);

/* 1 = quitter l'application, 0 = retour au sélecteur */
static int run_app(const char *path) {
	int wt_applied = 0;
	FILE *f;
	long n;
	uint8_t *buf;
	vxp_t v;
	mre_hooks_t hooks;
	int quit_all = 0, i;
	uint32_t down_t[64], rep_t[64];
	f = MRE_FOPEN(path, "rb");
	if (!f) { message("Cannot open file", path); return 0; }
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	buf = n > 0 && n < 8 * 1024 * 1024 ? (uint8_t *)malloc((size_t)n) : NULL;
	if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(buf); message("Cannot read file", ""); return 0; }
	fclose(f);
	if (vxp_parse(&v, buf, (size_t)n)) { message("Not a usable .vxp", v.err); free(buf); return 0; }
	vxp_scan_resources(&v);
	icon_ensure(path, &v, (uint32_t)n);
	if (!quick_run && !info_screen(&v, path)) { free(buf); return 0; }
	quick_run = 0;
	if (vxp_load(&v)) { message("Cannot load the app", v.err); free(buf); return 0; }
	if (vxp_detach(&v) == 0) { free(buf); buf = NULL; }		/* le fichier .vxp n'est plus gardé en RAM : seules les ressources sont copiées */
	mre_set_app_path(path);
	hooks.present = h_present;
	hooks.log_changed = h_log;
	hooks.ticks = h_ticks;
	hooks.attn = h_attn;
	hooks.pick = h_pick;
	mre_init(SW, SH, &hooks);
	mre_set_frame_cap(frame_cap_ms);
	memset(keydown, 0, sizeof(keydown));
	memset(down_t, 0, sizeof(down_t));
	memset(rep_t, 0, sizeof(rep_t));
	FRAME_BEGIN();
	clear_screen();
	FRAME_END();
	app_active = 1;
	evq_r = evq_w = 0;
	loop_t = wdg_t = sys_timer_ms();
	if (wdg_on) { mre_wdg_start(WDG_TICKS); wdg_armed = 1; }
	if (wt_on) wt_applied = mre_ram_writethrough(1);
#ifdef MRE_HOST_TEST
	if (getenv("MRE_HOSTAPP")) mre_start_entry((void *)hostapp_entry, 256 * 1024);
	else
#endif
	mre_start_vxp(&v);
	if (wt_applied) mre_log("RAM write-through on");
	while (mre_running()) {
		int type, key = 0;
		uint32_t now = sys_timer_ms();
		loop_t = now;
		wdg_feed_if_due();
		while ((type = next_event(&key)) != EVENT_END) {
			key &= 0x7fff;
			if (type == EVENT_QUIT || (type == EVENT_KEYDOWN && key == 0x100)) { quit_all = 1; break; }
			if (key >= 64) continue;
			if (type == EVENT_KEYDOWN && key == KEYPAD_DIAL) {
				if (app_menu()) { mre_request_exit(); break; }
				mre_repaint();
			} else if (type == EVENT_KEYDOWN) {
				int vk = vmkey(key);
				if (vk && !keydown[key]) {
					keydown[key] = 1;
					down_t[key] = rep_t[key] = now;
					mre_key(MRE_KEY_EVENT_DOWN, vk);
				}
			} else if (type == EVENT_KEYUP && keydown[key]) {
				keydown[key] = 0;
				mre_key(MRE_KEY_EVENT_UP, vmkey(key));
			}
		}
		if (quit_all) break;
		for (i = 0; i < 64; i++)		/* répétition : après 400 ms puis toutes les 130 ms */
			if (keydown[i] && (int32_t)(now - down_t[i]) > 400 && (int32_t)(now - rep_t[i]) > 130) {
				rep_t[i] = now;
				mre_key(MRE_KEY_EVENT_REPEAT, vmkey(i));
			}
		mre_poll();
		sys_wait_ms(4);
	}
	app_active = 0;
	mre_shutdown();
	if (wt_applied) { mre_ram_writethrough(0); wt_applied = 0; }
	if (wdg_armed) { mre_wdg_stop(); wdg_armed = 0; }
	vxp_free(&v);
	free(buf);
	if (!quit_all) { if (mre_crashed()) { save_crash_dump(); ui_crash(); } else show_log("App closed"); }
	return quit_all;
}

/* ---------- sélecteur de ROM ---------- */

typedef struct { char name[64]; int dir; uint32_t size; } pent_t;
static pent_t *pl;
static int pn, pcap;

static int pk_mode, pk_type;	/* mode : 0 appli (.vxp/.vre), 1 fichier, 2 dossier, 3 parcours ; type (mode 1) : 0 tous, 1 images, 2 texte */
static int pk_ext(const char *n) {
	const char *e = strrchr(n, '.');
	if (pk_mode == 3 || (pk_mode == 1 && pk_type == 0)) return 1;
	if (!e) return 0;
	if (pk_mode == 1) {
		if (pk_type == 2) return !strcasecmp(e, ".txt");
		return !strcasecmp(e, ".png") || !strcasecmp(e, ".jpg") || !strcasecmp(e, ".jpeg") || !strcasecmp(e, ".gif") || !strcasecmp(e, ".bmp");
	}
	return !strcasecmp(e, ".vxp") || !strcasecmp(e, ".vre");
}

static int pk_cb(void *data, fat_entry_t *p, const char *name) {
	int dir = (p->entry.attr & FAT_ATTR_DIR) != 0;
	(void)data;
	if (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2]))) return 0;
	if (p->entry.attr & (FAT_ATTR_HID | FAT_ATTR_SYS)) return 0;
	if (!dir && (pk_mode == 2 || !pk_ext(name))) return 0;
	if (strlen(name) >= sizeof(pl[0].name)) return 0;
	if (pn >= 1024) return 1;
	if (pn == pcap) {
		int nc = pcap ? pcap * 2 : 64;
		pent_t *np = realloc(pl, (size_t)nc * sizeof(pent_t));
		if (!np) return 1;
		pl = np;
		pcap = nc;
	}
	snprintf(pl[pn].name, sizeof(pl[pn].name), "%s", name);
	pl[pn].dir = dir;
	pl[pn].size = dir ? 0 : p->entry.size;
	pn++;
	return 0;
}

static int pk_cmp(const void *a, const void *b) {
	const pent_t *x = a, *y = b;
	if (x->dir != y->dir) return y->dir - x->dir;
	return strcasecmp(x->name, y->name);
}

static void pk_load(const char *dir) {
	unsigned clust = fat_dir_clust(&fatdata_glob, dir);
	pn = 0;
	/* clust == 0 est valide pour la racine "/" sur FAT12/16 */
	if (clust == 0 && strcmp(dir, "/") != 0) return;
	fat_enum_name(&fatdata_glob, clust, pk_cb, NULL);
	if (pn > 1) qsort(pl, (size_t)pn, sizeof(pent_t), pk_cmp);
}

static void path_up(char *p) {
	char *s = strrchr(p, '/');
	if (s && s != p) *s = 0;
	else strcpy(p, "/");
}

/* ---------- sélecteur : liste ou grille (ui_mockups/01, 02, 04, 08) ---------- */
static const char *pc_cwd;
static int pc_sel, pc_top, pc_n, pc_up, pc_mode;
static int pk_ih(void) { return ui_grid ? 72 : 34; }
static int pk_vis(void) { int v = (SH - 2 * HDR_H - 18) / pk_ih(); return v < 1 ? 1 : v; }
static int pk_percol(void) { return ui_grid ? (SW >= 180 ? 3 : 2) : 1; }
/* « Scan icons » : lit chaque .vxp/.vre du dossier qui n'a pas encore d'icône en cache (touche quelconque = arrêt) */
static void icon_scan_all(const char *cwd) {
	int i, done = 0, found = 0, total = 0, stopped = 0;
	for (i = 0; i < pn; i++) { const char *e = strrchr(pl[i].name, '.'); if (!pl[i].dir && e && (!strcasecmp(e, ".vxp") || !strcasecmp(e, ".vre"))) total++; }
	for (i = 0; i < pn && !stopped; i++) {
		char fp[LX_PATH], l1[48];
		const char *e = strrchr(pl[i].name, '.');
		int key = 0, type;
		if (pl[i].dir || !e || (strcasecmp(e, ".vxp") && strcasecmp(e, ".vre"))) continue;
		snprintf(fp, sizeof(fp), "%s%s%s", cwd, strcmp(cwd, "/") ? "/" : "", pl[i].name);
		FRAME_BEGIN();
		clear_screen();
		ui_header("Scan icons", NULL);
		snprintf(l1, sizeof(l1), "%d / %d", done + 1, total);
		px_text_c(SW / 2, SH / 2 - 24, l1, th->accent, -1);
		{ char t[48]; ellipsis(t, sizeof(t), pl[i].name, (SW - 8) / FONT_W); px_text_c(SW / 2, SH / 2, t, th->text, -1); }
		px_text_c(SW / 2, SH / 2 + 30, "Any key: stop", th->muted, -1);
		FRAME_END();
		if (!icon_get(fp, pl[i].size) && icon_slot_for(icon_key(fp))->state == 3) { if (icon_scan_file(fp, pl[i].size) == 1) found++; }
		done++;
		wdg_feed_if_due();
		while ((type = sys_event(&key)) != EVENT_END) if (type == EVENT_KEYDOWN) stopped = 1;
	}
	{ char l2[40]; snprintf(l2, sizeof(l2), "%d icon%s", found, found == 1 ? "" : "s"); message(stopped ? "Stopped" : "Scan done", l2); }
}

static void pk_item(int k, int *kind, const char **name, uint32_t *size) {
	if (pc_up && k == 0) { *kind = 2; *name = ".."; *size = 0; }
	else { const pent_t *e = &pl[k - pc_up]; *kind = e->dir ? 1 : 0; *name = e->name; *size = e->size; }
}
static const char *pk_full(char *b, size_t n, const char *nm) {
	snprintf(b, n, "%s%s%s", pc_cwd, strcmp(pc_cwd, "/") ? "/" : "", nm);
	return b;
}
static void pk_draw_item(int x, int y, int w, int h, int k, int sel) {
	int kind;
	const char *nm;
	uint32_t sz;
	char t[72], meta[40], ex[8], fp[LX_PATH];
	pk_item(k, &kind, &nm, &sz);
	if (!ui_grid) {
		if (sel) { px_fill(x, y, w, h, th->card); px_fill(x, y, 3, h, th->accent); }
		ui_icon_app(x + 8, y + 3, 28, kind, nm, pk_full(fp, sizeof(fp), nm), sz);
		ellipsis(t, sizeof(t), kind == 2 ? "Parent folder" : nm, (w - 52) / FONT_W);
		px_text(x + 44, y + 2, t, th->text, -1, -1);
		if (kind == 0) {
			const char *e = strrchr(nm, '.');
			char s[24];
			int i = 0;
			if (e) for (e++; *e && i < 4; e++) ex[i++] = (*e >= 'a' && *e <= 'z') ? (char)(*e - 32) : *e;
			ex[i] = 0;
			fmt_size(s, sizeof(s), sz);
			snprintf(meta, sizeof(meta), "%s  %s", ex[0] ? ex : "FILE", s);
		} else snprintf(meta, sizeof(meta), "%s", kind == 2 ? "Up one level" : "Folder");
		px_text(x + 44, y + 17, meta, sel ? th->accent : th->muted, -1, (w - 52) / FONT_W);
		if (!sel) px_fill(x + 8, y + h - 1, w - 16, 1, th->border);
	} else {
		int is = 36;
		if (sel) { px_round(x + 1, y, w - 2, h, th->card); px_frame(x + 1, y, w - 2, h, th->accent); }
		ui_icon_app(x + (w - is) / 2, y + 6, is, kind, nm, pk_full(fp, sizeof(fp), nm), sz);
		ellipsis(t, sizeof(t), kind == 2 ? "Up" : nm, (w - 4) / FONT_W);
		px_text_c(x + w / 2, y + 6 + is + 4, t, sel ? th->text : th->muted, -1);
	}
}
static void pk_draw(void) {
	int ih = pk_ih(), vis = pk_vis(), pc = pk_percol(), cw = SW / pc, r, c, y0 = HDR_H + 2;
	char hr[32];
	clear_screen();
	snprintf(hr, sizeof(hr), "%d item%s", pc_n - pc_up, pc_n - pc_up == 1 ? "" : "s");
	ui_header(pc_cwd, hr);
	if (!pc_n) px_text_c(SW / 2, y0 + 40, pc_mode == 0 ? "No .vxp/.vre here" : "Empty folder", th->muted, -1);
	for (r = 0; r < vis; r++)
		for (c = 0; c < pc; c++) {
			int k = (pc_top + r) * pc + c;
			if (k >= pc_n) break;
			pk_draw_item(c * cw, y0 + r * ih, cw, ih - (ui_grid ? 2 : 0), k, k == pc_sel);
		}
	if (pc_n) {		/* bandeau du bas : nom complet et taille */
		int kind, by = SH - HDR_H - 18;
		const char *nm;
		uint32_t sz;
		char t[72], s[24] = "";
		pk_item(pc_sel, &kind, &nm, &sz);
		px_fill(0, by, SW, 18, th->header);
		px_fill(0, by, SW, 1, th->border);
		if (kind == 0) fmt_size(s, sizeof(s), sz);
		ellipsis(t, sizeof(t), nm, (SW - 12 - (int)strlen(s) * FONT_W) / FONT_W);
		px_text(6, by + 1, t, th->muted, -1, -1);
		px_text(SW - 6 - (int)strlen(s) * FONT_W, by + 1, s, th->accent, -1, -1);
	}
	draw_softkeys(pc_mode == 2 ? "Select" : pc_mode == 0 ? "Menu" : "", pc_mode == 3 ? "" : "Open", pc_mode == 0 ? "Exit" : "Cancel");
}
/* ouvre l'élément sélectionné : renvoie 1 si un fichier est choisi (dans out), 0 sinon (dossier ouvert / remonté) */
static int pk_enter(char *cwd, int mode, char *out, int outsize) {
	const pent_t *e;
	size_t a;
	if (!pc_n) return 0;
	if (pc_up && pc_sel == 0) { path_up(cwd); pk_load(cwd); pc_sel = pc_top = 0; return 0; }
	e = &pl[pc_sel - pc_up];
	a = strlen(cwd);
	if (a + strlen(e->name) + 2 >= (size_t)outsize) return 0;
	if (e->dir) {
		if (cwd[a - 1] != '/') strcat(cwd, "/");
		strcat(cwd, e->name);
		pk_load(cwd);
		pc_sel = pc_top = 0;
		return 0;
	}
	if (mode == 3) return 0;
	snprintf(out, (size_t)outsize, "%s%s%s", cwd, cwd[a - 1] == '/' ? "" : "/", e->name);
	return 1;
}
/* sélecteur : cwd = dossier de départ (mis à jour) ; renvoie 1 si choisi (dans out), 0 pour quitter ; mode 2 : soft gauche « Select » choisit le dossier courant ;
 * mode 0 (applis) : soft gauche = menu (ouvrir, lancer directement, réglages, vue) ; # change de vue, * remonte d'un dossier */
static int pick_in(char *cwd, int mode, int type, char *out, int outsize) {
	int msel = 0;
	unsigned clust;
	pk_mode = mode; pk_type = type;
	clust = fat_dir_clust(&fatdata_glob, cwd);
	if (clust == 0 && strcmp(cwd, "/") != 0) strcpy(cwd, "/");
	pk_load(cwd);
	pc_cwd = cwd; pc_mode = mode; pc_sel = pc_top = 0;
	for (;;) {
		int pc, vis, key, row;
		pc_up = strcmp(cwd, "/") != 0;
		pc_n = pn + pc_up;
		pc = pk_percol();
		vis = pk_vis();
		if (pc_sel >= pc_n) pc_sel = pc_n ? pc_n - 1 : 0;
		row = pc_sel / pc;
		if (row < pc_top) pc_top = row;
		if (row >= pc_top + vis) pc_top = row - vis + 1;
		FRAME_BEGIN();
		pk_draw();
		FRAME_END();
		key = wait_key();
		if (key == KEYPAD_UP && pc_n) {
			if (pc == 1) pc_sel = pc_sel ? pc_sel - 1 : pc_n - 1;
			else if (pc_sel - pc >= 0) pc_sel -= pc;
		} else if (key == KEYPAD_DOWN && pc_n) {
			if (pc == 1) pc_sel = pc_sel + 1 < pc_n ? pc_sel + 1 : 0;
			else pc_sel = pc_sel + pc < pc_n ? pc_sel + pc : (pc_sel / pc < (pc_n - 1) / pc ? pc_n - 1 : pc_sel);
		} else if (key == KEYPAD_1) pc_sel = pc_sel > vis * pc ? pc_sel - vis * pc : 0;
		else if (key == KEYPAD_3 && pc_n) pc_sel = pc_sel + vis * pc < pc_n ? pc_sel + vis * pc : pc_n - 1;
		else if (key == KEYPAD_LEFT) {
			if (pc > 1) { if (pc_sel > 0) pc_sel--; }
			else if (pc_up) { path_up(cwd); pk_load(cwd); pc_sel = pc_top = 0; }
		} else if (key == KEYPAD_RIGHT) {
			if (pc > 1) { if (pc_sel + 1 < pc_n) pc_sel++; }
			else if (pk_enter(cwd, mode, out, outsize)) return 1;
		} else if (key == KEYPAD_STAR) { if (pc_up) { path_up(cwd); pk_load(cwd); pc_sel = pc_top = 0; } }
		else if (key == KEYPAD_HASH) { ui_grid = !ui_grid; cfg_save(); }
		else if (key == KEYPAD_LSOFT && mode == 2) { snprintf(out, (size_t)outsize, "%s", cwd); return 1; }
		else if (key == KEYPAD_LSOFT && mode == 0) {
			const char *items[5];
			int r;
			items[0] = "Open"; items[1] = "Run now"; items[2] = "Settings"; items[3] = ui_grid ? "List view" : "Grid view"; items[4] = "Scan icons";
			r = ui_popup("Menu", items, 5, &msel, pk_draw);
			if (r == 0 || r == 1) {
				quick_run = r == 1;
				if (pk_enter(cwd, mode, out, outsize)) return 1;
				quick_run = 0;
			} else if (r == 2) settings_screen();
			else if (r == 3) { ui_grid = !ui_grid; cfg_save(); }
			else if (r == 4) icon_scan_all(cwd);
		} else if ((key == KEYPAD_CENTER || key == KEYPAD_LSOFT) && pc_n) {
			if (pk_enter(cwd, mode, out, outsize)) return 1;
		} else if (key == KEYPAD_RSOFT) return 0;
	}
}

/* choisit une ROM (dossier mémorisé d'un appel à l'autre) */
static int pick_app(char *out, int outsize) {
	static char cwd[LX_PATH] = "/mre";
	return pick_in(cwd, 0, 0, out, outsize);
}

/* sélecteurs du SDK demandés par l'appli (vm_selector_run...) : même interface, au-dessus de l'écran de l'appli */
static int h_pick(int mode, const char *start, int type, char *out, int outsize) {
	char cwd[LX_PATH];
	int r;
	unsigned clust;
	snprintf(cwd, sizeof(cwd), "%s", start && start[0] ? start : "/");
	clust = fat_dir_clust(&fatdata_glob, cwd);
	if (clust == 0 && strcmp(cwd, "/") != 0) strcpy(cwd, "/");
	r = pick_in(cwd, mode, type, out, outsize);
	pk_mode = 0;
	return r;
}


/* ---------- démarrage ---------- */

static void setup(void) {
	struct sys_display *d = &sys_data.display;
	size_t bytes;
	SW = d->w2;
	SH = d->h2;
	cols = SW / FONT_W;
	rows = SH / FONT_H;
	xoff = (SW - cols * FONT_W) / 2;
	yoff = (SH - rows * FONT_H) / 2;
	bytes = (size_t)SW * SH * 2;
	fb_mem = malloc(bytes + 31);
	if (!fb_mem) { fprintf(stderr, "!!! malloc failed\n"); exit(1); }
	fb = (uint16_t *)(((intptr_t)fb_mem + 31) & ~(intptr_t)31);
	memset(fb, 0, bytes);
	sys_framebuffer(fb);
	sys_start();
#ifndef MRE_HOST_TEST
	install_handlers();
#endif
	clear_screen();
}

static void quit_app(int code) {
	free(fb_mem);
	exit(code);
}

int main(int argc, char **argv) {
	char path[LX_PATH];
	setup();
	if (argc > 1 && argv[1] && argv[1][0]) {
		cpu_init_options();
		cfg_load();
		cpu_apply();
		snprintf(path, sizeof(path), "%s", argv[1]);
		(void)run_app(path);
		quit_app(0);
	}
	if (!fatdata_glob.root) {
		message("SD card not available.", "");
		quit_app(0);
	}
	cpu_init_options();
	cfg_load();
	cpu_apply();
	ui_splash();
	while (pick_app(path, sizeof(path))) {
		if (run_app(path)) break;
	}
	quit_app(0);
	return 0;
}
