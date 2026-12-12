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

#define C_BG 0x0000
#define C_FG 0xFFFF
#define C_DIR 0xFFE0
#define C_SEL 0x021F
#define C_TBG 0x0010
#define C_TFG 0xFFFF
#define C_SBG 0x2104
#define C_SFG 0xC618
#define C_ERR 0xF800
#define LX_PATH 256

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

static void clear_screen(void) {
	size_t i, n = (size_t)SW * SH;
	for (i = 0; i < n; i++) fb[i] = C_BG;
}

static void draw_title(const char *text) {
	char b[LX_PATH + 4];
	int n = (int)strlen(text);
	if (n > cols && cols > 3 && n < LX_PATH) {
		snprintf(b, sizeof(b), "..%s", text + n - (cols - 2));
		text = b;
	}
	draw_str(0, 0, text, cols, C_TFG, C_TBG);
}

static void draw_softkeys(const char *l, const char *c, const char *r) {
	int row = rows - 1, cl = (int)strlen(c), rl = (int)strlen(r);
	draw_str(0, row, "", cols, C_TFG, C_TBG);
	draw_str(0, row, l, cols, C_TFG, C_TBG);
	draw_str((cols - cl) / 2, row, c, cl, C_TFG, C_TBG);
	draw_str(cols - rl, row, r, rl, C_TFG, C_TBG);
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
	if (mre_in_app()) mre_crash(fsr, far, pc, regs);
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

static void message(const char *l1, const char *l2) {
	FRAME_BEGIN();
	clear_screen();
	draw_title("fplynx");
	draw_str(0, 2, l1, cols, C_ERR, C_BG);
	draw_str(0, 3, l2, cols, C_FG, C_BG);
	draw_softkeys("", "OK", "");
	FRAME_END();
	(void)wait_key();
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
static void h_present(const uint16_t *scr, int w, int h) {
	int y, n = w < SW ? w : SW;
	uint32_t t = sys_timer_ms();
	FRAME_BEGIN();
	st_wait += sys_timer_ms() - t;
	if (w == SW && h <= SH) memcpy(fb, scr, (size_t)w * h * 2);
	else for (y = 0; y < h && y < SH; y++) memcpy(fb + (size_t)y * SW, scr + (size_t)y * w, (size_t)n * 2);
	st_frames++;
	wdg_feed_if_due();
	if ((int32_t)(t - st_t0) >= 1000) { st_fps = st_frames; st_waitms = st_wait; st_frames = st_wait = 0; st_t0 = t; }
	if (overlay_visible()) draw_overlay();
	if (overlay_on == 1) { char b[40]; snprintf(b, sizeof(b), "%ufps lcd%ums", (unsigned)st_fps, (unsigned)st_waitms); draw_str(0, 0, b, cols, C_DIR, C_BG); }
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

static int info_screen(const vxp_t *v, const char *path) {
	char line[96];
	for (;;) {
		int key;
		FRAME_BEGIN();
		clear_screen();
		draw_title(path);
		draw_str(0, 2, v->name[0] ? v->name : "(no name)", cols, C_DIR, C_BG);
		snprintf(line, sizeof(line), "Type: %s%s", v->is_ads ? "ADS (ARM, RVCT)" : "GCC", v->zipped ? ", zip" : "");
		draw_str(0, 3, line, cols, C_FG, C_BG);
		snprintf(line, sizeof(line), "File: %u bytes", (unsigned)v->size);
		draw_str(0, 4, line, cols, C_FG, C_BG);
		snprintf(line, sizeof(line), "Memory asked: %u KB", (unsigned)v->mem_kb);
		draw_str(0, 5, line, cols, C_FG, C_BG);
		if (v->is_ads) snprintf(line, sizeof(line), "ER_RO %u RW %u ZI %u", (unsigned)(v->zipped ? v->z_org_ro : v->ro_size), (unsigned)(v->zipped ? v->z_org_rw : v->rw_size), (unsigned)v->zi_size);
		else snprintf(line, sizeof(line), "Entry %08X", (unsigned)v->e_entry);
		draw_str(0, 6, line, cols, C_FG, C_BG);
		snprintf(line, sizeof(line), "Cache sync: %s (5)", mre_cache_sync() ? "On" : "Off");
		draw_str(0, 8, line, cols, C_SFG, C_BG);
		snprintf(line, sizeof(line), "Img props: %s (6)", mre_prop_sdk() ? "SDK" : "MREmu");
		draw_str(0, 9, line, cols, C_SFG, C_BG);
		snprintf(line, sizeof(line), "Watchdog 30s: %s (7)", wdg_on ? "On" : "Off");
		draw_str(0, 10, line, cols, C_SFG, C_BG);
		if (frame_cap_ms) snprintf(line, sizeof(line), "Frame cap: %dms (8)", frame_cap_ms);
		else snprintf(line, sizeof(line), "Frame cap: Off (8)");
		draw_str(0, 11, line, cols, C_SFG, C_BG);
		draw_str(0, 13, "Runs the app natively.", cols, C_SFG, C_BG);
		draw_str(0, 14, "Crash: app is stopped,", cols, C_SFG, C_BG);
		draw_str(0, 15, "see the log (pc=...).", cols, C_SFG, C_BG);
		draw_softkeys("", "Run", "Back");
		FRAME_END();
		key = wait_key();
		if (key == KEYPAD_5) mre_set_cache_sync(!mre_cache_sync());
		else if (key == KEYPAD_6) mre_set_prop_sdk(!mre_prop_sdk());
		else if (key == KEYPAD_7) wdg_on = !wdg_on;
		else if (key == KEYPAD_8) frame_cap_ms = frame_cap_ms == 0 ? 20 : frame_cap_ms == 20 ? 30 : frame_cap_ms == 30 ? 50 : 0;
		else if (key == KEYPAD_CENTER || key == KEYPAD_LSOFT) return 1;
		else if (key == KEYPAD_RSOFT) return 0;
	}
}

static void show_log(const char *title) {
	int i, n = mre_log_count();
	FRAME_BEGIN();
	clear_screen();
	draw_title(title);
	for (i = 0; i < n; i++) draw_str(0, 1 + i, mre_log_line(i), cols, C_FG, C_BG);
	draw_softkeys("", "OK", "");
	FRAME_END();
	(void)wait_key();
}

/* ---------- touches : téléphone -> VM_KEY_* ---------- */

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
static int app_menu(void) {
	int sel = 0;
	for (;;) {
		char l1[40];
		int key;
		FRAME_BEGIN();
		clear_screen();
		draw_title("fpmre menu");
		draw_str(0, 2, "Resume", cols, C_FG, sel == 0 ? C_SEL : C_BG);
		snprintf(l1, sizeof(l1), "Log overlay: %s", overlay_on == 1 ? "On" : overlay_on == 2 ? "Auto" : "Off");
		draw_str(0, 3, l1, cols, C_FG, sel == 1 ? C_SEL : C_BG);
		snprintf(l1, sizeof(l1), "Magenta transp: %s", mre_magenta() ? "On" : "Off");
		draw_str(0, 4, l1, cols, C_FG, sel == 2 ? C_SEL : C_BG);
		draw_str(0, 5, "View log", cols, C_FG, sel == 3 ? C_SEL : C_BG);
		draw_str(0, 6, "Quit app", cols, C_FG, sel == 4 ? C_SEL : C_BG);
		draw_softkeys("", "OK", "Back");
		FRAME_END();
		key = wait_key();
		if (key == KEYPAD_UP) sel = sel ? sel - 1 : 4;
		else if (key == KEYPAD_DOWN) sel = sel < 4 ? sel + 1 : 0;
		else if (key == KEYPAD_RSOFT) return 0;
		else if (key == KEYPAD_CENTER || key == KEYPAD_LSOFT) {
			if (sel == 0) return 0;
			if (sel == 1) overlay_on = (overlay_on + 1) % 3;
			if (sel == 2) mre_set_magenta(!mre_magenta());
			if (sel == 3) show_log("Log");
			if (sel == 4) return 1;
		}
	}
}

/* ---------- exécution ---------- */

static void quit_app(int code);

/* 1 = quitter l'application, 0 = retour au sélecteur */
static int run_app(const char *path) {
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
	if (!info_screen(&v, path)) { free(buf); return 0; }
	if (vxp_load(&v)) { message("Cannot load the app", v.err); free(buf); return 0; }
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
#ifdef MRE_HOST_TEST
	if (getenv("MRE_HOSTAPP")) mre_start_entry((void *)hostapp_entry, 256 * 1024);
	else
#endif
	mre_start_vxp(&v);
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
				if (app_menu()) break;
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
	if (wdg_armed) { mre_wdg_stop(); wdg_armed = 0; }
	vxp_free(&v);
	free(buf);
	if (!quit_all) show_log("App closed");
	return quit_all;
}

/* ---------- sélecteur de ROM ---------- */

typedef struct { char name[64]; int dir; } pent_t;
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

/* sélecteur : cwd = dossier de départ (mis à jour) ; renvoie 1 si choisi (dans out), 0 pour quitter ; mode 2 : LSOFT « Select » choisit le dossier courant */
static int pick_in(char *cwd, int mode, int type, char *out, int outsize) {
	int sel = 0, top = 0;
	pk_mode = mode; pk_type = type;
	unsigned clust = fat_dir_clust(&fatdata_glob, cwd);
	if (clust == 0 && strcmp(cwd, "/") != 0) strcpy(cwd, "/");
	pk_load(cwd);
	for (;;) {
		int vis = rows - 2, i, key, n = pn + (strcmp(cwd, "/") ? 1 : 0), up = strcmp(cwd, "/") != 0;
		if (sel >= n) sel = n ? n - 1 : 0;
		if (sel < top) top = sel;
		if (sel >= top + vis) top = sel - vis + 1;
		FRAME_BEGIN();
		clear_screen();
		draw_title(cwd);
		for (i = 0; i < vis; i++) {
			int k = top + i;
			char line[80];
			if (k >= n) break;
			if (up && k == 0) snprintf(line, sizeof(line), "..");
			else snprintf(line, sizeof(line), "%s%s", pl[k - up].name, pl[k - up].dir ? "/" : "");
			draw_str(0, 1 + i, line, cols, (up && k == 0) || pl[k - up].dir ? C_DIR : C_FG, k == sel ? C_SEL : C_BG);
		}
		if (!n) draw_str(0, 2, mode == 0 ? " no .vxp/.vre here" : " empty", cols, C_SFG, C_BG);
		draw_softkeys(mode == 2 ? "Select" : "", mode == 3 ? "" : "Open", mode == 0 ? "Exit" : "Cancel");
		FRAME_END();
		key = wait_key();
		if (key == KEYPAD_UP && n) sel = sel ? sel - 1 : n - 1;
		else if (key == KEYPAD_DOWN && n) sel = sel + 1 < n ? sel + 1 : 0;
		else if (key == KEYPAD_1) sel = sel > vis ? sel - vis : 0;
		else if (key == KEYPAD_3 && n) sel = sel + vis < n ? sel + vis : n - 1;
		else if (key == KEYPAD_LEFT) { if (up) { path_up(cwd); pk_load(cwd); sel = top = 0; } }
		else if (key == KEYPAD_LSOFT && mode == 2) { snprintf(out, (size_t)outsize, "%s", cwd); return 1; }
		else if ((key == KEYPAD_CENTER || key == KEYPAD_RIGHT || key == KEYPAD_LSOFT) && n) {
			if (up && sel == 0) { path_up(cwd); pk_load(cwd); sel = top = 0; }
			else {
				pent_t *e = &pl[sel - up];
				size_t a = strlen(cwd);
				if (a + strlen(e->name) + 2 >= (size_t)outsize) continue;
				if (e->dir) {
					if (cwd[a - 1] != '/') strcat(cwd, "/");
					strcat(cwd, e->name);
					pk_load(cwd);
					sel = top = 0;
				} else if (mode != 3) {
					snprintf(out, (size_t)outsize, "%s%s%s", cwd, cwd[a - 1] == '/' ? "" : "/", e->name);
					return 1;
				}
			}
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
		snprintf(path, sizeof(path), "%s", argv[1]);
		(void)run_app(path);
		quit_app(0);
	}
	if (!fatdata_glob.root) {
		message("SD card not available.", "");
		quit_app(0);
	}
	while (pick_app(path, sizeof(path))) {
		if (run_app(path)) break;
	}
	quit_app(0);
	return 0;
}
