/* exttest.c - flux des sélecteurs du SDK (vm_selector_run, vm_folder_selector_run, vm_folder_browser_run) avec une interface simulée */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "mre.h"

static int pick_mode, pick_type, pick_ret, pick_calls;
static char pick_start[260], pick_out[260];
static void *cb_got; static uint32_t cb_a0, cb_a1;
static int fails;
void mre_log(const char *s) { (void)s; }
void mre_log_str(const char *s, const char *a) { (void)s; (void)a; }
void mre_log_hex(const char *s, uint32_t v) { (void)s; (void)v; }
uint32_t mre_ticks(void) { return 1234; }
const char *mre_last_fn; unsigned mre_ncalls;
void mre_attn(void) {}
int mre_pick(int mode, const char *start, int type, char *out, int outsize) {
	pick_mode = mode; pick_type = type; pick_calls++; snprintf(pick_start, sizeof(pick_start), "%s", start);
	if (pick_ret > 0) snprintf(out, (size_t)outsize, "%s", pick_out);
	return pick_ret;
}
uint32_t mre_guest_call(void *fn, uint32_t a0, uint32_t a1, uint32_t a2) { (void)a2; cb_got = fn; cb_a0 = a0; cb_a1 = a1; return 0; }
int mrefs_map(const uint16_t *w, char *out, int size) { int i = 0; (void)size; if (w[0] && w[1] == ':') w += 2; for (; w[i] && i < 200; i++) out[i] = w[i] == '\\' ? '/' : (char)w[i]; out[i] = 0; return 'e'; }
void mrefs_unmap(const char *p, uint16_t *w, int max) { int i = 0; w[i++] = 'e'; w[i++] = ':'; for (; *p && i < max - 1; p++) w[i++] = *p == '/' ? '\\' : (uint16_t)*p; w[i] = 0; }
int mrefs_exists(const uint16_t *w, char *out, int size) { (void)w; (void)out; (void)size; return 1; }

#include "../src/mreext.c"
#define CHECK(c, m) do { if (!(c)) { printf("ECHEC: %s\n", m); fails++; } } while (0)
static void *find(const char *n) { int i; for (i = 0; i < mreext_table_n; i++) if (!strcmp(mreext_table[i].name, n)) return mreext_table[i].fn; return NULL; }

int main(void) {
	int (*sel)(int, const uint16_t *, void *) = find("vm_selector_run");
	int (*fsel)(const uint16_t *, int, void *) = find("vm_folder_selector_run");
	int (*fbr)(int, const uint16_t *) = find("vm_folder_browser_run");
	uint16_t start[16] = { 'e', ':', '\\', 'm', 'u', 's', 'i', 'c', '\\', 0 };
	int cb_marker, r;
	CHECK(sel && fsel && fbr, "sélecteurs dans la table");
	/* sélection d'un fichier : l'interface est modale, le callback arrive au poll suivant avec le chemin UCS-2 */
	pick_ret = 1; strcpy(pick_out, "/music/song.mp3");
	r = sel(2, start, &cb_marker);
	CHECK(r == 0 && pick_mode == 1 && pick_type == 2 && !strcmp(pick_start, "/music/"), "démarrage dans le bon dossier, mode fichier");
	CHECK(cb_got == NULL, "callback pas encore appelé (asynchrone)");
	mreext_poll();
	CHECK(cb_got == &cb_marker && cb_a1 == 17 && cb_a0 != 0 && sel_w[0] == 'e' && sel_w[3] == 'm', "callback(chemin UCS-2, longueur)");
	CHECK(sel_w[16] == '3' && sel_w[17] == 0, "chemin complet terminé par 0");
	/* annulation : callback(NULL, 0) */
	cb_got = NULL; pick_ret = 0;
	r = sel(0, NULL, &cb_marker);
	mreext_poll();
	CHECK(r == 0 && cb_got == &cb_marker && cb_a0 == 0 && cb_a1 == 0 && !strcmp(pick_start, "/"), "annulation : callback(NULL, 0)");
	/* sélecteur de dossier */
	cb_got = NULL; pick_ret = 1; strcpy(pick_out, "/photos");
	r = fsel(start, 0, &cb_marker);
	mreext_poll();
	CHECK(r == 0 && pick_mode == 2 && cb_got == &cb_marker && cb_a1 == 9, "sélecteur de dossier");
	/* paramètre invalide, double appel, parcours seul */
	CHECK(sel(0, NULL, NULL) == -6, "callback NULL : erreur de paramètre");
	pick_ret = 1; sel(0, NULL, &cb_marker);
	CHECK(sel(0, NULL, &cb_marker) == -3, "deuxième sélection pendant la première : refusée");
	mreext_poll();
	cb_got = NULL;
	r = fbr(0, start);
	mreext_poll();
	CHECK(r == 0 && pick_mode == 3 && cb_got == NULL, "parcours de dossier : pas de callback");
	printf(fails ? "exttest: %d échec(s)\n" : "exttest: ok\n", fails);
	return fails != 0;
}
