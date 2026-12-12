/*
 * hostapp.c - fausse appli MRE écrite en C pour le PC (comme le simulateur du SDK) : elle obtient les fonctions « vm_* »
 * par leur nom, exactement comme une vraie appli, et sert à tester mrert.c (couches, timers, touches, mémoire, journal).
 */
#include <stdint.h>
#include <string.h>

typedef void *(*get_sym_t)(const char *);
static get_sym_t sym;

#define API(ret, name, args) static ret (*name) args
API(void *, vm_malloc, (int));
API(void, vm_free, (void *));
API(void *, vm_realloc, (void *, int));
API(void, vm_reg_sysevt_callback, (void *));
API(void, vm_reg_keyboard_callback, (void *));
API(int, vm_create_timer, (unsigned, void *));
API(int, vm_graphic_get_screen_width, (void));
API(int, vm_graphic_get_screen_height, (void));
API(int, vm_graphic_create_layer, (int, int, int, int, int));
API(uint8_t *, vm_graphic_get_layer_buffer, (int));
API(void, vm_graphic_fill_rect, (uint8_t *, int, int, int, int, unsigned short, unsigned short));
API(void, vm_graphic_rect, (uint8_t *, int, int, int, int, unsigned short));
API(void, vm_graphic_line, (uint8_t *, int, int, int, int, unsigned short));
API(void, vm_graphic_textout, (uint8_t *, int, int, const uint16_t *, int, unsigned short));
API(int, vm_graphic_flush_layer, (int *, int));
API(void, vm_exit_app, (void));
API(void, vm_graphic_blt, (uint8_t *, int, int, uint8_t *, int, int, int, int, int));
API(unsigned short, vm_graphic_get_pixel, (uint8_t *, int, int));
API(int, vm_get_tick_count, (void));
API(int, vm_foo_bar_not_implemented, (int));
API(int, vm_file_open, (const uint16_t *, int, int));
API(int, vm_midi_play_by_bytes, (void *, int, int, void *));
API(int, vm_file_close, (int));
API(int, vm_file_read, (int, void *, unsigned, unsigned *));
API(int, vm_file_write, (int, void *, unsigned, unsigned *));
API(int, vm_file_seek, (int, int, int));
API(int, vm_file_tell, (int));
API(int, vm_file_getfilesize, (int, unsigned *));
API(int, vm_file_delete, (const uint16_t *));
API(int, vm_file_mkdir, (const uint16_t *));
API(int, vm_file_get_attributes, (const uint16_t *));
API(int, vm_find_first_ext, (const uint16_t *, void *));
API(int, vm_find_next_ext, (int, void *));
API(void, vm_find_close_ext, (int));
API(int, vm_ascii_to_ucs2, (uint16_t *, int, const char *));
API(int, vm_ucs2_to_ascii, (char *, int, const uint16_t *));
API(int, vm_chset_convert, (int, int, const char *, char *, int));
API(int, vm_get_exec_filename, (uint16_t *));
API(int, vm_get_removeable_driver, (void));
typedef struct { int block_size, init_size, inc_size, count, capacity; uint8_t *ptr; } dynt;	/* struct _vm_dyn_array_t du SDK */
API(int, vm_sprintf, (char *, const char *, ...));
API(int, vm_wsprintf, (uint16_t *, int, const uint16_t *, ...));
API(int, vm_sscanf, (const char *, const char *, ...));
API(int, vm_wstarts_with, (const uint16_t *, const uint16_t *));
API(int, vm_ends_with, (const char *, const char *));
API(int, vm_string_equals_ignore_case, (const char *, const char *));
API(void *, vm_create_dyn_array, (int, int, int));
API(int, vm_dyn_array_add, (void *, void *));
API(int, vm_dyn_array_del, (void *, int));
API(void, vm_free_dyn_array, (void *));
API(int, vm_has_sim_card, (void));
API(int, vm_graphic_load_image, (uint8_t *, int));
API(uint8_t *, vm_graphic_get_img_property, (int, uint8_t));
API(uint8_t *, vm_graphic_get_buffer, (void));
API(int, vm_get_language, (void));
API(int, vm_query_operator_code, (char *, unsigned));
API(int, vm_sim_get_active_sim_card, (void));
API(void, vm_graphic_set_pixel, (uint8_t *, int, int, unsigned short));
API(void, vm_graphic_fill_roundrect, (uint8_t *, int, int, int, int, int, unsigned short));
API(void, vm_graphic_fill_ellipse, (uint8_t *, int, int, int, int, unsigned short));
API(void, vm_graphic_rotate, (uint8_t *, int, int, uint8_t *, int, int));
API(void, vm_graphic_mirror, (uint8_t *, int, int, uint8_t *, int, int));
API(void, vm_graphic_blt_ex, (uint8_t *, int, int, uint8_t *, int, int, int, int, int, int));
API(int, vm_graphic_create_canvas, (int, int));
API(void, vm_graphic_release_canvas, (int));
API(uint8_t *, vm_graphic_get_canvas_buffer, (int));
API(int, vm_get_vm_tag, (const uint16_t *, int, void *, int *));
API(char *, vm_get_imei, (void));
API(int, vm_get_language_ssc, (char *));
API(void *, vm_load_resource, (const char *, int *));
API(int, vm_get_res_header, (void));
API(int, vm_file_copy, (const uint16_t *, const uint16_t *, void *));
API(int, vm_wstrlen, (const uint16_t *));
API(int, vm_wstrcpy, (uint16_t *, const uint16_t *));
API(int, vm_wstrcat, (uint16_t *, const uint16_t *));
API(int, vm_wstrcmp, (const uint16_t *, const uint16_t *));
API(int, vm_graphic_flush_layer_ex, (int *, int, int, int, int, int));
API(int, vm_graphic_draw_image_from_file, (int, int, int, const uint16_t *));

static int layer = -1, W, H;
static int bx = 20, by = 60, ticks, color_toggle, mem_ok;
static int exit_after_ok = 0;
static int tests_done, tests_ok;
static char testbits[40];

static void ws(uint16_t *dst, const char *s) { while ((*dst++ = (uint8_t)*s++)) {} }

static void paint(void) {
	uint8_t *buf = vm_graphic_get_layer_buffer(layer);
	uint16_t t[40];
	int hs[1];
	vm_graphic_fill_rect(buf, 0, 0, W, H, 0x0000, 0x001F);			/* fond bleu */
	ws(t, "Hello MRE");
	vm_graphic_textout(buf, 8, 8, t, 9, 0xFFFF);
	ws(t, mem_ok ? "MEM OK" : "MEM FAIL");
	vm_graphic_textout(buf, 8, 28, t, 8, mem_ok ? 0x07E0 : 0xF800);
	vm_graphic_fill_rect(buf, bx, by, 24, 24, 0xFFFF, color_toggle ? 0xF800 : 0xFFE0);
	vm_graphic_rect(buf, 2, 2, W - 4, H - 4, 0xFFFF);
	vm_graphic_line(buf, 0, H - 1, W - 1, H - 40, 0x07FF);
	{ int i; for (i = 0; i < 40; i++) if (testbits[i]) vm_graphic_fill_rect(buf, 8 + i * 8, 124, 6, 12, 0xFFFF, testbits[i] == 1 ? 0x07E0 : 0xF800); }	/* un carré par test : vert = réussi, rouge = raté */
	vm_graphic_fill_rect(buf, 8, 100, 8 + (ticks % 20) * 4, 8, 0x07E0, 0x07E0);	/* barre pilotée par le timer */
	hs[0] = layer;
	vm_graphic_flush_layer(hs, 1);
}

static void on_sys(int msg, int param) {
	(void)param;
	if (msg == 1) paint();		/* VM_MSG_PAINT */
}
static void on_key(int ev, int key) {
	if (ev != 2 && ev != 4) return;		/* DOWN ou REPEAT */
	if (key == -1) by -= 8;
	else if (key == -2) by += 8;
	else if (key == -3) bx -= 8;
	else if (key == -4) bx += 8;
	else if (key == -5) color_toggle = !color_toggle;
	else if (key == -7) { exit_after_ok = 1; vm_exit_app(); return; }
	paint();
}
static void on_timer(int id) {
	(void)id;
	ticks++;
	paint();
}

static void T(int ok) { testbits[tests_done++] = ok ? 1 : 2; tests_ok += ok != 0; }

/* fichiers, dossiers, parcours, conversions : mêmes appels qu'une vraie appli (chemins UCS-2 « e:\... ») */
static void run_system_tests(void) {
	uint16_t dir[64], file[64], pat[64], exec[260], w[32];
	char text[] = "hello mre files", back[64], a[40];
	unsigned n = 0, size = 0;
	int h, i, found = 0;
	static char info[600];
	tests_done = 0; tests_ok = 0; memset(testbits, 0, sizeof(testbits));	/* l'appli peut être relancée plusieurs fois dans le même processus */
	ws(dir, "e:\\data\\sub"); ws(file, "e:\\data\\sub\\TEST.TXT"); ws(pat, "e:\\data\\sub\\*.TXT");
	T(vm_file_mkdir(dir) == 0);							/* 0 : création des dossiers */
	T((vm_file_get_attributes(dir) & 0x10) != 0);					/* 1 : c'est un dossier */
	h = vm_file_open(file, 4, 1);							/* 2 : création en écriture */
	T(h > 0);
	vm_file_write(h, text, (unsigned)strlen(text), &n);
	T(n == strlen(text));								/* 3 : octets écrits */
	vm_file_close(h);
	h = vm_file_open(file, 1, 1);
	T(h > 0);									/* 4 : relecture */
	memset(back, 0, sizeof(back));
	vm_file_getfilesize(h, &size);
	vm_file_read(h, back, 5, &n);
	T(size == strlen(text) && n == 5 && !memcmp(back, "hello", 5));			/* 5 : taille et contenu */
	vm_file_seek(h, 6, 1);
	vm_file_read(h, back, 3, &n);
	T(!memcmp(back, "mre", 3) && vm_file_tell(h) == 9);				/* 6 : seek et tell */
	vm_file_close(h);
	h = vm_find_first_ext(pat, info);
	if (h > 0) { do found++; while (vm_find_next_ext(h, info) == 0); vm_find_close_ext(h); }
	T(found == 1);									/* 7 : parcours avec motif */
	h = vm_find_first_ext(pat, info);
	for (i = 0; i < 8 && h > 0; i++) a[i] = (char)((uint16_t *)info)[i];
	a[8] = 0;
	T(h > 0 && !strcmp(a, "TEST.TXT"));						/* 8 : nom renvoyé en UCS-2 */
	if (h > 0) vm_find_close_ext(h);
	T(vm_file_delete(file) == 0 && vm_file_open(file, 1, 1) < 0);			/* 9 : suppression */
	vm_ascii_to_ucs2(w, sizeof(w), "Abc");
	vm_ucs2_to_ascii(a, sizeof(a), w);
	T(w[0] == 'A' && w[3] == 0 && !strcmp(a, "Abc"));				/* 10 : ASCII <-> UCS-2 */
	{ char u8[16] = { (char)0xC3, (char)0xA9, 0 }, u16[16];				/* é en UTF-8 -> UCS-2 */
	  vm_chset_convert(37, 38, u8, u16, sizeof(u16));
	  T((uint8_t)u16[0] == 0xE9 && u16[1] == 0 && u16[2] == 0 && u16[3] == 0); }	/* 11 : conversion de jeux de caractères */
	vm_get_exec_filename(exec);
	T(exec[0] == 'e' && exec[1] == ':' && exec[2] == '\\');			/* 12 : chemin de l'appli */
	T(vm_get_removeable_driver() == 'e' && vm_has_sim_card() == 0);			/* 13 : lecteurs et SIM */
	{	/* 15-17 : nom long (créé sous un alias 8.3 puis relu), ajout en fin de fichier, MIDI sans erreur */
		uint16_t lf[64];
		int h2;
		ws(lf, "e:\\data\\ds7c136d1e_0.sav");
		h2 = vm_file_open(lf, 4, 1);
		if (h2 > 0) { vm_file_write(h2, "save!", 5, &n); vm_file_close(h2); }
		h2 = vm_file_open(lf, 1, 1);
		memset(back, 0, sizeof(back));
		if (h2 > 0) { vm_file_read(h2, back, 5, &n); vm_file_close(h2); }
		T(h2 > 0 && !memcmp(back, "save!", 5));						/* 15 */
		h2 = vm_file_open(lf, 8, 1);
		if (h2 > 0) { vm_file_write(h2, "+more", 5, &n); vm_file_close(h2); }
		h2 = vm_file_open(lf, 1, 1);
		memset(back, 0, sizeof(back)); size = 0;
		if (h2 > 0) { vm_file_getfilesize(h2, &size); vm_file_read(h2, back, 10, &n); vm_file_close(h2); }
		T(h2 > 0 && size == 10 && !memcmp(back, "save!+more", 10));			/* 16 */
		T(vm_midi_play_by_bytes && vm_midi_play_by_bytes(back, 10, 1, 0) > 0);		/* 17 */
	}
	{	/* 18-23 : signatures du SDK officiel (avant : IMEI/langue écrivaient via un registre non initialisé, copie à l'envers...) */
		char ssc[16], *imei;
		uint16_t c0[8] = { 'e', ':', '\\', 'z', 0 };
		uint16_t s1[32], s2[32], s3[32], d1[64], c1[64];
		int hh, lh = layer, sz = -7;
		imei = vm_get_imei();
		T(imei != 0 && strlen(imei) == 15);								/* 18 : vm_get_imei() renvoie une chaîne */
		memset(ssc, 0x77, sizeof(ssc));
		T(vm_get_language_ssc(ssc) == 0 && !strcmp(ssc, "*#0044#") && ssc[8] == 0x77 && vm_get_language_ssc(0) == -1);	/* 19 */
		{ char tb[8]; int ts = 8; T(vm_load_resource("absent.bin", &sz) == 0 && sz == -7 && vm_get_res_header() == 0 && vm_get_vm_tag(c0, 4, tb, &ts) == -4); }				/* 20 : ressource absente = NULL, taille intacte */
		ws(s1, "e:\\data\\src1.txt"); ws(d1, "e:\\data\\dst1.txt"); ws(c1, "e:\\data\\none.txt");
		hh = vm_file_open(s1, 4, 1);
		if (hh > 0) { vm_file_write(hh, "copy!", 5, &n); vm_file_close(hh); }
		T(vm_file_copy(d1, s1, 0) == 0 && vm_file_copy(d1, s1, 0) == -36 && vm_file_copy(c1, c1, 0) == -19);	/* 21 : (dst, src), codes -36 / -19 */
		hh = vm_file_open(d1, 1, 1); memset(back, 0, sizeof(back));
		if (hh > 0) { vm_file_read(hh, back, 5, &n); vm_file_close(hh); }
		T(hh > 0 && !memcmp(back, "copy!", 5) && vm_file_get_attributes(s1) >= 0);				/* 22 : la destination a le contenu, la source reste */
		vm_file_delete(s1); vm_file_delete(d1);
		ws(s1, "Ab"); ws(s2, "Cd"); s3[0] = 0;
		T(vm_wstrcpy(s3, s1) == 2 && vm_wstrcat(s3, s2) == 2 && vm_wstrlen(s3) == 4 && s3[2] == 'C' && vm_wstrcmp(s1, s1) == 0\
		  && vm_wstrlen(0) == -1 && vm_wstrcpy(0, s1) == -1);							/* 23 : retours entiers (pas des pointeurs), -1 si NULL */
		(void)lh;
	}
	{	/* 24 : vm_sprintf / vm_wsprintf / vm_sscanf (le texte formaté du puzzle restait vide : step:!f) ; 25 : chaînes et tableau dynamique du SDK */
		char buf[64], w[16];
		uint16_t wb[32], wf[16], wx[8];
		int x = 0, v1 = 0, v2 = 0;
		int ia[3] = { 10, 20, 30 }, tmp;
		int *dyn;
		void *da;
		vm_sprintf(buf, "n=%d s=%s h=%04x", 42, "ab", 255);
		ws(wf, "v=%d %s|%3d"); ws(wx, "xy");
		vm_wsprintf(wb, 32, wf, 7, wx, 5);
		vm_ucs2_to_ascii(w, 16, wb);
		x = vm_sscanf("12 ab 0x", "%d %s", &v1, buf + 40);
		T(!strcmp(buf, "n=42 s=ab h=00ff") && !strcmp(w, "v=7 xy|  5") && x == 2 && v1 == 12 && !strcmp(buf + 40, "ab"));
		da = vm_create_dyn_array(2, 2, sizeof(int));
		for (tmp = 0; tmp < 3; tmp++) vm_dyn_array_add(da, &ia[tmp]);
		vm_dyn_array_del(da, 1);
		dyn = (int *)((dynt *)da)->ptr;
		v2 = ((dynt *)da)->count;
		T(v2 == 2 && dyn[0] == 10 && dyn[1] == 30 && vm_ends_with("hello.png", ".png") == 0 && vm_ends_with("hello.png", ".jpg") != 0\
		  && vm_string_equals_ignore_case("AbC", "aBc") == 0 && vm_string_equals_ignore_case("abc", "abd") != 0 && vm_wstarts_with(wf, wf) == 0);
		vm_free_dyn_array(da);
	}
	{	/* 14 : vm_graphic_blt avec couleur de transparence (noir = transparent) */
		int l2 = vm_graphic_create_layer(0, 0, 16, 16, 0x0000);
		uint8_t *s = vm_graphic_get_layer_buffer(l2), *d = vm_graphic_get_layer_buffer(layer);
		vm_graphic_fill_rect(d, 100, 150, 16, 16, 0x001F, 0x001F);			/* destination : bleu */
		vm_graphic_fill_rect(s, 0, 0, 16, 16, 0x0000, 0x0000);			/* source : tout transparent... */
		vm_graphic_fill_rect(s, 4, 4, 8, 8, 0xF800, 0xF800);				/* ... sauf un carré rouge */
		vm_graphic_blt(d, 100, 150, s, 0, 0, 16, 16, 1);
		{ int hc = vm_graphic_create_canvas(8, 8); uint8_t *cb = hc ? vm_graphic_get_canvas_buffer(hc) : 0; int cok = 0;
		  if (cb) { vm_graphic_fill_rect(cb, 0, 0, 8, 8, 0x07E0, 0x07E0); vm_graphic_blt(d, 10, 10, cb, 0, 0, 8, 8, 1);
		            cok = vm_graphic_get_pixel(d, 12, 12) == 0x07E0 && vm_graphic_get_pixel(cb, 3, 3) == 0x07E0; }
		  if (cb) {	/* formes : coins arrondis/ellipse vides aux coins, rotation 90 (6x3 -> 3x6), miroir, alpha */
			int ha = vm_graphic_create_canvas(20, 20), hb = vm_graphic_create_canvas(6, 3), hr = vm_graphic_create_canvas(6, 6);
			uint8_t *a = vm_graphic_get_canvas_buffer(ha), *b = vm_graphic_get_canvas_buffer(hb), *rr = vm_graphic_get_canvas_buffer(hr);
			int ok = a && b && rr;
			if (ok) {
				vm_graphic_fill_roundrect(a, 0, 0, 20, 20, 10, 0xFFFF);
				ok = vm_graphic_get_pixel(a, 0, 0) == 0 && vm_graphic_get_pixel(a, 10, 10) == 0xFFFF && vm_graphic_get_pixel(a, 10, 0) == 0xFFFF;
				vm_graphic_fill_rect(a, 0, 0, 20, 20, 0, 0);
				vm_graphic_fill_ellipse(a, 0, 0, 20, 20, 0x001F);
				ok = ok && vm_graphic_get_pixel(a, 0, 0) == 0 && vm_graphic_get_pixel(a, 10, 10) == 0x001F;
				vm_graphic_set_pixel(b, 0, 0, 0xF800);						/* pixel rouge en haut à gauche d'un 6x3 */
				vm_graphic_rotate(rr, 0, 0, b, 0, 90);					/* 90° horaire : haut-gauche -> haut-DROITE du 3x6 (x = h-1-y = 2) */
				ok = ok && vm_graphic_get_pixel(rr, 2, 0) == 0xF800 && vm_graphic_get_pixel(rr, 0, 0) == 0;
				vm_graphic_fill_rect(rr, 0, 0, 6, 6, 0, 0);
				vm_graphic_mirror(rr, 0, 0, b, 0, 0);					/* miroir X : haut-gauche -> haut-droite (x = 5) */
				ok = ok && vm_graphic_get_pixel(rr, 5, 0) == 0xF800;
				vm_graphic_fill_rect(rr, 0, 0, 6, 6, 0, 0x0000);
				vm_graphic_fill_rect(a, 0, 0, 20, 20, 0xFFFF, 0xFFFF);
				vm_graphic_blt_ex(a, 0, 0, b, 0, 0, 1, 1, 0, 128);			/* alpha 50 % rouge sur blanc : ni blanc ni rouge pur */
				ok = ok && vm_graphic_get_pixel(a, 0, 0) != 0xFFFF && vm_graphic_get_pixel(a, 0, 0) != 0xF800;
			}
			{	/* image BMP 24 bits 2x2 : (0,0) rouge, (1,0) vert ; ligne du bas bleu, blanc */
				static const uint8_t bmp[70] = { 'B','M', 70,0,0,0, 0,0,0,0, 54,0,0,0, 40,0,0,0, 2,0,0,0, 2,0,0,0, 1,0, 24,0, 0,0,0,0, 16,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,
					255,0,0, 255,255,255, 0,0, 0,0,255, 0,255,0, 0,0 };	/* lignes de bas en haut, BGR, 2 octets de remplissage */
				int hi = vm_graphic_load_image((uint8_t *)bmp, 70);
				uint8_t *ib = hi > 0 ? vm_graphic_get_canvas_buffer(hi) : 0;
				uint8_t *pr = hi > 0 ? vm_graphic_get_img_property(hi, 0) : 0;
				ok = ok && ib && pr && pr[5] == 2 && pr[7] == 2 && vm_graphic_get_img_property(hi, 1) == pr && vm_graphic_get_pixel(ib, 0, 0) == 0xF800 && vm_graphic_get_pixel(ib, 1, 0) == 0x07E0\
				     && vm_graphic_get_pixel(ib, 0, 1) == 0x001F && vm_graphic_load_image((uint8_t *)"\xff\xd8\xff\xe0JFIFxxxxxxxxxxxxxxxxxxxxxx", 30) > 0;	/* JPEG / format inconnu : image vide (pas de code d'erreur qui ferait planter l'appli) */
				if (hi > 0) vm_graphic_release_canvas(hi);
			}
			ok = ok && vm_get_language() == 2 && vm_sim_get_active_sim_card() == 1 && vm_graphic_get_buffer() != 0;
			{ char op[8]; ok = ok && vm_query_operator_code(op, 8) == 0 && !strcmp(op, "00000"); }
			cok = cok && ok;
			if (ha) vm_graphic_release_canvas(ha);
			if (hb) vm_graphic_release_canvas(hb);
			if (hr) vm_graphic_release_canvas(hr);
		  }
		  if (hc) vm_graphic_release_canvas(hc);
		  T(cok && vm_graphic_get_pixel(d, 108, 158) == 0xF800 && vm_graphic_get_pixel(d, 101, 151) == 0x001F); }
	}
	{	/* 26 : un .mrp absent de « E:\\mythroad » est retrouvé dans /fpdoom/fpmre/APP (lanceurs iacMrp) ; un autre type de fichier ne l'est pas */
		uint16_t mp[64], tp[64]; char mb[8] = { 0 }; unsigned nr = 0; int mh, ok2;
		ws(mp, "E:\\mythroad\\cookie.mrp"); ws(tp, "E:\\mythroad\\cookie.txt");
		mh = vm_file_open(mp, 1, 1);
		ok2 = mh > 0 && vm_file_read(mh, mb, 4, &nr) >= 0 && nr == 4 && !memcmp(mb, "MRPG", 4);
		if (mh > 0) vm_file_close(mh);
		{ uint16_t ex[260]; int tsz = 0, r1 = -9, r2 = -9; vm_get_exec_filename(ex); r1 = vm_get_vm_tag(ex, 0x13, 0, &tsz); r2 = vm_get_vm_tag(ex, 0x13, mb, &tsz); ok2 = ok2 && (r1 == r2) && (r1 != 1 || tsz > 0); }	/* tampon NULL : même code retour que la lecture complète */
		T(ok2 && (vm_file_get_attributes(mp) & 0x10) == 0 && vm_file_get_attributes(mp) >= 0 && vm_file_open(tp, 1, 1) < 0);
	}
}

void hostapp_entry(void *get_sym_fn) {
	void *a, *b;
	sym = (get_sym_t)get_sym_fn;
#define R(n) n = sym(#n)
	R(vm_malloc); R(vm_free); R(vm_realloc);
	R(vm_reg_sysevt_callback); R(vm_reg_keyboard_callback); R(vm_create_timer);
	R(vm_graphic_get_screen_width); R(vm_graphic_get_screen_height); R(vm_graphic_create_layer);
	R(vm_graphic_get_layer_buffer); R(vm_graphic_fill_rect); R(vm_graphic_rect); R(vm_graphic_line);
	R(vm_graphic_textout); R(vm_graphic_flush_layer); R(vm_exit_app); R(vm_get_tick_count);
	R(vm_graphic_blt); R(vm_graphic_get_pixel); R(vm_foo_bar_not_implemented); R(vm_file_open);
	R(vm_file_close); R(vm_midi_play_by_bytes); R(vm_file_read); R(vm_file_write); R(vm_file_seek); R(vm_file_tell); R(vm_file_getfilesize); R(vm_file_delete);
	R(vm_file_mkdir); R(vm_file_get_attributes); R(vm_find_first_ext); R(vm_find_next_ext); R(vm_find_close_ext);
	R(vm_ascii_to_ucs2); R(vm_ucs2_to_ascii); R(vm_chset_convert); R(vm_get_exec_filename); R(vm_get_removeable_driver); R(vm_has_sim_card);
	R(vm_get_imei); R(vm_graphic_load_image); R(vm_graphic_get_img_property); R(vm_graphic_get_buffer); R(vm_get_language); R(vm_query_operator_code); R(vm_sim_get_active_sim_card); R(vm_graphic_set_pixel); R(vm_graphic_fill_roundrect); R(vm_graphic_fill_ellipse); R(vm_graphic_rotate); R(vm_graphic_mirror); R(vm_graphic_blt_ex); R(vm_graphic_create_canvas); R(vm_graphic_release_canvas); R(vm_graphic_get_canvas_buffer); R(vm_get_vm_tag); R(vm_get_language_ssc); R(vm_load_resource); R(vm_get_res_header); R(vm_file_copy);
	R(vm_sprintf); R(vm_wsprintf); R(vm_sscanf); R(vm_wstarts_with); R(vm_ends_with); R(vm_string_equals_ignore_case);
	R(vm_create_dyn_array); R(vm_dyn_array_add); R(vm_dyn_array_del); R(vm_free_dyn_array);
	R(vm_wstrlen); R(vm_wstrcpy); R(vm_wstrcat); R(vm_wstrcmp); R(vm_graphic_flush_layer_ex); R(vm_graphic_draw_image_from_file);
	W = vm_graphic_get_screen_width();
	H = vm_graphic_get_screen_height();
	layer = vm_graphic_create_layer(0, 0, W, H, -1);
	a = vm_malloc(100); b = vm_malloc(200);
	memset(a, 0x5A, 100);
	vm_free(a);
	a = vm_malloc(80);			/* réutilise le bloc libéré */
	b = vm_realloc(b, 5000);
	mem_ok = a && b && vm_malloc(1 << 30) == 0;
	vm_foo_bar_not_implemented(1);		/* doit être journalisé et renvoyer 0 */
	if (vm_file_open(0, 0, 0) != -1) mem_ok = 0;
	run_system_tests();
	vm_reg_sysevt_callback((void *)on_sys);
	vm_reg_keyboard_callback((void *)on_key);
	vm_create_timer(100, (void *)on_timer);
}
