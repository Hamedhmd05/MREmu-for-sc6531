/*
 * fplynx - émulateur Atari Lynx pour les téléphones à puce Spreadtrum (fpdoom).
 * Le cœur d'émulation est Handy (voir lxwrap.cpp) ; ce fichier gère la plateforme :
 * écran, touches, choix de ROM, menu, vitesse.
 *
 *   fplynx.bin [rom.lnx]     sans argument : sélecteur de ROM (dossier /lynx, sinon la racine)
 *
 * Touches en jeu : directions (ou 2/4/6/8) | A : centre ou 5 | B : soft gauche, 1 ou 0
 *                  Option 1 : 7 | Option 2 : 9 | Pause : * | # : écran ajusté / pixels 1:1
 *                  Soft droite : menu (reprendre, rotation, états, reset, quitter)
 *                  Power + soft droite : quitter tout de suite
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "syscode.h"
#include "microfat.h"
#include "lxwrap.h"

/* fournies par la libc de fpdoom, mais pas toujours déclarées en C99 strict */
extern char *strdup(const char *);
extern int strcasecmp(const char *, const char *);

#ifdef LX_HOST_TEST
#include "fatfile.h"
#else
#if !defined(LIBC_SDIO) || LIBC_SDIO < 3
#error "fplynx doit etre compile avec LIBC_SDIO=3 (mode carte SD)"
#endif
extern fatdata_t fatdata_glob;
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

/* attend une touche (bloquant) : renvoie le code KEYPAD ; quitte si Power + soft droite */
static int wait_key(void) {
	for (;;) {
		int key = 0, type;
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

/* ---------- affichage de l'image Lynx ---------- */

#define LX_W 160
static int disp_mode;		/* 0 : ajusté à l'écran, 1 : pixels 1:1 (rogné si trop grand) */
static int bl_w, bl_h, bl_dw, bl_dh, bl_ox, bl_oy;
static uint16_t *xmap, *ymap;

static void blit_setup(int w, int h) {
	int x, y, sx0 = 0, sy0 = 0;
	bl_w = w;
	bl_h = h;
	if (disp_mode) {
		bl_dw = w < SW ? w : SW;
		bl_dh = h < SH ? h : SH;
		sx0 = (w - bl_dw) / 2;
		sy0 = (h - bl_dh) / 2;
		for (x = 0; x < bl_dw; x++) xmap[x] = (uint16_t)(sx0 + x);
		for (y = 0; y < bl_dh; y++) ymap[y] = (uint16_t)(sy0 + y);
	} else {
		if ((long)w * SH >= (long)h * SW) { bl_dw = SW; bl_dh = (int)((long)h * SW / w); }
		else { bl_dh = SH; bl_dw = (int)((long)w * SH / h); }
		if (bl_dw < 1) bl_dw = 1;
		if (bl_dh < 1) bl_dh = 1;
		for (x = 0; x < bl_dw; x++) xmap[x] = (uint16_t)((long)x * w / bl_dw);
		for (y = 0; y < bl_dh; y++) ymap[y] = (uint16_t)((long)y * h / bl_dh);
	}
	bl_ox = (SW - bl_dw) / 2;
	bl_oy = (SH - bl_dh) / 2;
	clear_screen();
}

/* ratio : valeur affichée en haut à gauche (0 = rien) */
static void blit(const uint16_t *src, int w, int h, int force) {
	int x, y;
	if (force || w != bl_w || h != bl_h) blit_setup(w, h);
	for (y = 0; y < bl_dh; y++) {
		const uint16_t *s = src + (size_t)ymap[y] * LX_W;
		uint16_t *d = fb + (size_t)(bl_oy + y) * SW + bl_ox;
		for (x = 0; x < bl_dw; x++) d[x] = s[xmap[x]];
	}
}

/* ---------- boutons ---------- */

static unsigned buttons(void) {
	unsigned m = 0;
	if (keydown[KEYPAD_UP] || keydown[KEYPAD_2]) m |= LX_UP;
	if (keydown[KEYPAD_DOWN] || keydown[KEYPAD_8]) m |= LX_DOWN;
	if (keydown[KEYPAD_LEFT] || keydown[KEYPAD_4]) m |= LX_LEFT;
	if (keydown[KEYPAD_RIGHT] || keydown[KEYPAD_6]) m |= LX_RIGHT;
	if (keydown[KEYPAD_CENTER] || keydown[KEYPAD_5]) m |= LX_A;
	if (keydown[KEYPAD_LSOFT] || keydown[KEYPAD_1] || keydown[KEYPAD_0]) m |= LX_B;
	if (keydown[KEYPAD_7]) m |= LX_OPT1;
	if (keydown[KEYPAD_9]) m |= LX_OPT2;
	if (keydown[KEYPAD_STAR]) m |= LX_PAUSE;
	return m;
}

/* ---------- menu en jeu ---------- */

static int fskip_auto = 1, show_meter;
static char rom_path[LX_PATH];

static const char *rot_names[] = { "Auto", "None", "90 right", "180", "90 left" };

/* renvoie 1 pour quitter l'émulateur */
static int game_menu(void) {
	int sel = 0, quit = 0;
	char status[64] = "";
	enum { M_RESUME, M_DISPLAY, M_ROT, M_SKIP, M_METER, M_SAVE, M_LOAD, M_RESET, M_EXIT, M_N };
	for (;;) {
		int i, key;
		char line[64], path[LX_PATH];
		FRAME_BEGIN();
		clear_screen();
		draw_title("fplynx menu");
		for (i = 0; i < M_N; i++) {
			switch (i) {
			case M_RESUME: snprintf(line, sizeof(line), "Resume"); break;
			case M_DISPLAY: snprintf(line, sizeof(line), "Screen: %s", disp_mode ? "1:1 pixels" : "Fit"); break;
			case M_ROT: snprintf(line, sizeof(line), "Rotation: %s", rot_names[lx_rotation()]); break;
			case M_SKIP: snprintf(line, sizeof(line), "Frameskip: %s", fskip_auto ? "Auto" : "Off"); break;
			case M_METER: snprintf(line, sizeof(line), "Speed meter: %s", show_meter ? "On" : "Off"); break;
			case M_SAVE: snprintf(line, sizeof(line), "Save state"); break;
			case M_LOAD: snprintf(line, sizeof(line), "Load state"); break;
			case M_RESET: snprintf(line, sizeof(line), "Reset game"); break;
			default: snprintf(line, sizeof(line), "Quit to list"); break;
			}
			draw_str(0, 2 + i, line, cols, C_FG, i == sel ? C_SEL : C_BG);
		}
		draw_str(0, rows - 2, status, cols, C_DIR, C_BG);
		draw_softkeys("", "OK", "Back");
		FRAME_END();
		key = wait_key();
		status[0] = 0;
		if (key == KEYPAD_UP) sel = sel ? sel - 1 : M_N - 1;
		else if (key == KEYPAD_DOWN) sel = sel + 1 < M_N ? sel + 1 : 0;
		else if (key == KEYPAD_RSOFT) break;
		else if (key == KEYPAD_CENTER || key == KEYPAD_LEFT || key == KEYPAD_RIGHT || key == KEYPAD_LSOFT) {
			int dir = key == KEYPAD_LEFT ? -1 : 1;
			switch (sel) {
			case M_RESUME: return 0;
			case M_DISPLAY: disp_mode = !disp_mode; break;
			case M_ROT: lx_set_rotation((lx_rotation() + dir + 5) % 5); break;
			case M_SKIP: fskip_auto = !fskip_auto; break;
			case M_METER: show_meter = !show_meter; break;
			case M_SAVE:
				lx_sibling(rom_path, "STA", path, sizeof(path));
				snprintf(status, sizeof(status), "%s", lx_save_state(path) ? lx_error() : "State saved");
				break;
			case M_LOAD:
				lx_sibling(rom_path, "STA", path, sizeof(path));
				if (lx_load_state(path)) snprintf(status, sizeof(status), "%s", lx_error());
				else return 0;
				break;
			case M_RESET: lx_reset(); return 0;
			default: quit = 1; break;
			}
			if (quit) return 1;
		}
	}
	return 0;
}

/* ---------- partie ---------- */

static void quit_app(int code) {
	lx_close();
	free(xmap);
	free(ymap);
	free(fb_mem);
	exit(code);
}

/* joue la ROM ; 1 = quitter l'application, 0 = retour au sélecteur */
static int play(const char *path) {
	uint32_t t0, emu_ms = 0, acc = 0, last_cyc, meter_t, meter_emu, skipped = 0, total = 0;
	int skip = 0, nskip = 0, force = 1, menu_req = 0, i, pct = 0;
	if (lx_open(path)) {
		message("Cannot start this ROM:", lx_error());
		return 0;
	}
	snprintf(rom_path, sizeof(rom_path), "%s", path);
	memset(keydown, 0, sizeof(keydown));
	t0 = sys_timer_ms();
	last_cyc = (uint32_t)lx_cycles();
	meter_t = t0;
	meter_emu = 0;
	for (;;) {
		int type, key = 0, w, h, frame;
		const uint16_t *img;
		uint32_t now, cyc, real;
		while ((type = sys_event(&key)) != EVENT_END) {
			key &= 0x7fff;
			if (type == EVENT_QUIT || (type == EVENT_KEYDOWN && key == 0x100)) { lx_close(); return 1; }
			if (key >= 64) continue;
			if (type == EVENT_KEYDOWN) {
				keydown[key] = 1;
				if (key == KEYPAD_RSOFT) menu_req = 1;
				if (key == KEYPAD_HASH) { disp_mode = !disp_mode; force = 1; }
			} else if (type == EVENT_KEYUP) {
				keydown[key] = 0;
			}
		}
		if (menu_req) {
			menu_req = 0;
			for (i = 0; i < 64; i++) keydown[i] = 0;
			lx_buttons(0);
			if (game_menu()) { lx_close(); return 0; }
			force = 1;
			img = lx_frame(&w, &h);
			FRAME_BEGIN();
			blit(img, w, h, 1);
			FRAME_END();
			force = 0;
			emu_ms = 0;		/* l'heure réelle repart du temps émulé */
			t0 = sys_timer_ms();
			last_cyc = (uint32_t)lx_cycles();
			acc = 0;
			meter_t = t0;
			meter_emu = 0;
			continue;
		}
		lx_buttons(buttons());
		frame = lx_run_frame(skip);
		cyc = (uint32_t)lx_cycles();
		acc += cyc - last_cyc;
		last_cyc = cyc;
		emu_ms += acc / LX_CYCLES_PER_MS;
		acc %= LX_CYCLES_PER_MS;
		total++;
		if (frame && !skip) {
			img = lx_frame(&w, &h);
			FRAME_BEGIN();
			blit(img, w, h, force);
			force = 0;
			if (show_meter) {
				char b[16];
				snprintf(b, sizeof(b), "%3d%% -%u", pct, (unsigned)skipped);
				for (i = 0; b[i]; i++) put_char(i * FONT_W, 0, b[i], C_DIR, C_BG);
			}
			FRAME_END();
		}
		/* cadence : le Lynx tourne à 16 MHz ; on attend si on est en avance, on saute des images si en retard */
		now = sys_timer_ms();
		real = now - t0;
		if (emu_ms > real) {
			uint32_t d = emu_ms - real;
			sys_wait_ms(d > 20 ? 20 : d);
			skip = 0;
			nskip = 0;
		} else {
			uint32_t lag = real - emu_ms;
			if (lag > 1000) {		/* trop en retard : on repart de maintenant */
				t0 = now - emu_ms;
				skip = 0;
			} else if (fskip_auto && lag > 25 && nskip < 3) {
				skip = 1;
				nskip++;
				skipped++;
			} else {
				skip = 0;
				nskip = 0;
			}
		}
		if (now - meter_t >= 1000) {
			uint32_t dr = now - meter_t;
			pct = (int)((emu_ms - meter_emu) * 100 / (dr ? dr : 1));
			meter_t = now;
			meter_emu = emu_ms;
			skipped = 0;
		}
	}
}

/* ---------- sélecteur de ROM ---------- */

typedef struct { char name[64]; int dir; } pent_t;
static pent_t *pl;
static int pn, pcap;

static int pk_ext(const char *n) {
	const char *e = strrchr(n, '.');
	if (!e) return 0;
	return !strcasecmp(e, ".lnx") || !strcasecmp(e, ".lyx") || !strcasecmp(e, ".o");
}

static int pk_cb(void *data, fat_entry_t *p, const char *name) {
	int dir = (p->entry.attr & FAT_ATTR_DIR) != 0;
	(void)data;
	if (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2]))) return 0;
	if (p->entry.attr & (FAT_ATTR_HID | FAT_ATTR_SYS)) return 0;
	if (!dir && !pk_ext(name)) return 0;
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
	if (!clust) return;
	fat_enum_name(&fatdata_glob, clust, pk_cb, NULL);
	if (pn > 1) qsort(pl, (size_t)pn, sizeof(pent_t), pk_cmp);
}

static void path_up(char *p) {
	char *s = strrchr(p, '/');
	if (s && s != p) *s = 0;
	else strcpy(p, "/");
}

/* choisit une ROM ; renvoie 1 si choisie (dans out), 0 pour quitter */
static int pick_rom(char *out, int outsize) {
	static char cwd[LX_PATH] = "/lynx";
	int sel = 0, top = 0;
	if (!fat_dir_clust(&fatdata_glob, cwd)) strcpy(cwd, "/");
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
		if (!n) draw_str(0, 2, " no .lnx / .lyx / .o here", cols, C_SFG, C_BG);
		draw_softkeys("", "Play", "Exit");
		FRAME_END();
		key = wait_key();
		if (key == KEYPAD_UP && n) sel = sel ? sel - 1 : n - 1;
		else if (key == KEYPAD_DOWN && n) sel = sel + 1 < n ? sel + 1 : 0;
		else if (key == KEYPAD_1) sel = sel > vis ? sel - vis : 0;
		else if (key == KEYPAD_3 && n) sel = sel + vis < n ? sel + vis : n - 1;
		else if (key == KEYPAD_LEFT) { if (up) { path_up(cwd); pk_load(cwd); sel = top = 0; } }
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
				} else {
					snprintf(out, (size_t)outsize, "%s%s%s", cwd, cwd[a - 1] == '/' ? "" : "/", e->name);
					return 1;
				}
			}
		} else if (key == KEYPAD_RSOFT) return 0;
	}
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
	xmap = malloc((size_t)(SW + 1) * sizeof(uint16_t));
	ymap = malloc((size_t)(SH + 1) * sizeof(uint16_t));
	if (!fb_mem || !xmap || !ymap) { fprintf(stderr, "!!! malloc failed\n"); exit(1); }
	fb = (uint16_t *)(((intptr_t)fb_mem + 31) & ~(intptr_t)31);
	memset(fb, 0, bytes);
	sys_framebuffer(fb);
	sys_start();
	clear_screen();
}

int main(int argc, char **argv) {
	char path[LX_PATH];
	setup();
	if (argc > 1 && argv[1] && argv[1][0]) {
		snprintf(path, sizeof(path), "%s", argv[1]);
		(void)play(path);
		quit_app(0);
	}
	if (!fatdata_glob.root) {
		message("SD card not available.", "");
		quit_app(0);
	}
	while (pick_rom(path, sizeof(path))) {
		if (play(path)) break;
	}
	quit_app(0);
	return 0;
}
