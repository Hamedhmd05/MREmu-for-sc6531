/*
 * mrert.c - runtime MRE natif (jalon 1) : l'appli .vxp tourne telle quelle sur le processeur ARM de la puce, et ce
 * fichier fournit les fonctions « vm_* » qu'elle demande par leur nom via vm_get_sym_entry().
 *
 * Les comportements (couches, tampons « canvas », timers périodiques, messages CREATE puis PAINT, disposition de
 * démarrage des applis ADS) suivent MREmu (XimikBoda, GPL-2.0), qui sert de référence.
 *
 * Premier jalon : mémoire, callbacks (système, touches, stylet), timers, couches graphiques et primitives de
 * dessin 16 bits (rectangle, ligne, point, texte ASCII), heure. Toute autre fonction demandée est RÉSOLUE VERS UN
 * STUB (qui renvoie 0, ou -1 pour vm_file_*) et son nom est écrit dans le journal affiché à l'écran : c'est ce qui
 * indique les fonctions à ajouter ensuite.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mre.h"
#include "mrefix.h"
#include "mreaudio.h"
#include "mreimg.h"

static const uint8_t font_data[] = {
#include "font8x16.h"
};

/* ---------- état ---------- */

#define MAX_TIMERS 16
#define MAX_LAYERS 16			/* SDK : MAX_LAYER = 16 */
#define CANVAS_HDR 32			/* VM_CANVAS_DATA_OFFSET : signature (12) + propriétés d'image (20) */
#define STACK_SIZE (64 * 1024)
#define MAXPATH 260

typedef struct { void *cb; uint32_t interval, last; int active; } timer_t_;
typedef struct { uint8_t *mem, *px; int x, y, w, h, trans, own; } layer_t;

static struct {
	int sw, sh;
	mre_hooks_t hooks;
	vxp_t *vxp;
	uint8_t *region_raw, *region;
	size_t region_size;
	uint8_t *heap_lo, *heap_hi;
	uint8_t *stack_mem;
	uint32_t stack_top;
	uint32_t sb;			/* r9 des applis ADS */
	int ads, running, exit_req, depth, paint_pending, cache_sync;
	void *cb_sys, *cb_key, *cb_pen;
	timer_t_ timers[MAX_TIMERS];
	layer_t layers[MAX_LAYERS];
	int nlayers, active_layer, old_layer;	/* old_layer : poignée + 1 de la couche de l'ancienne API (0 = aucune) */
	uint16_t pen565;
	int clip_on, cx1, cy1, cx2, cy2;
	uint16_t *screen;
	uint32_t rng;
	char log[MRE_LOG_LINES][44];
	int nlog;
	int crashed;
	int dirty, min_present_ms;	/* limiteur d'images : affichage différé si le précédent est trop récent */
	uint32_t last_present;
} R;

/* affichage : plusieurs flush par image de jeu (couches, HUD) bloquaient chaque fois le processeur jusqu'à la fin du rafraîchissement de l'écran ;
 * si le dernier affichage date de moins de min_present_ms, on le diffère (dirty) : mre_poll / mre_attn l'afficheront dès que possible */
static void do_present(void) {
	uint32_t now = R.hooks.ticks ? R.hooks.ticks() : 0;
	if (R.min_present_ms > 0 && R.last_present && (int32_t)(now - R.last_present) < R.min_present_ms) { R.dirty = 1; return; }
	R.last_present = now;
	R.dirty = 0;
	if (R.hooks.present) R.hooks.present(R.screen, R.sw, R.sh);
}
void mre_set_frame_cap(int ms) { R.min_present_ms = ms < 0 ? 0 : ms; }
int mre_frame_cap(void) { return R.min_present_ms; }
void mre_present_now(void) { R.last_present = 0; do_present(); }
uint32_t mre_ticks(void) { return R.hooks.ticks ? R.hooks.ticks() : 0; }

uint32_t mre_prof[4];
const char *mre_last_fn = "";
const char *mre_prev_fn[2] = { "", "" };
unsigned mre_ncalls;
void mre_attn(void) {
	static int busy_logged;
	if (mre_ncalls < 2048) busy_logged = 0;
	else if (mre_ncalls >= 300000u && !busy_logged) {	/* 300000 appels d'API sans image ni retour à la boucle : l'appli tourne en rond autour de cette fonction */
		char b[44];
		busy_logged = 1;
		snprintf(b, sizeof(b), "busy: %.34s", mre_last_fn);
		mre_log(b);
	}
	if (R.dirty) do_present();
	if (R.depth > 0 && R.hooks.attn && R.hooks.attn()) {
		mre_log("stopped by key (app looping)");
		R.exit_req = 1; R.running = 0; R.depth = 0;
		mre_abort();
	}
}
int mre_in_app(void) { return R.depth > 0; }
/* regs : r4..r14 de l'appli (11 mots), puis r0, r1, r2, r3, r12, pc (6 mots) ; NULL si inconnus */
static void log_app_addr(const char *tag, uint32_t a) {
	char b[44];
	vxp_t *v = mre_get_current_vxp();
	uint32_t base = v ? (uint32_t)(uintptr_t)v->region : 0, off = (a & ~1u) - base;
	if (v && off < v->region_size) snprintf(b, sizeof(b), "%s=%08X app+%X", tag, (unsigned)a, (unsigned)off);
	else snprintf(b, sizeof(b), "%s=%08X", tag, (unsigned)a);
	mre_log(b);
}
extern uint32_t mre_fault_spsr;
static uint8_t crash_dump[3072];
static unsigned crash_dump_n;
/* [a, a+len) dans la région de l'appli ? */
static int sp_ok(vxp_t *cv, uint32_t cbase, uint32_t a, uint32_t len) { return cv && a >= cbase && (uint64_t)a + len <= (uint64_t)cbase + cv->region_size; }
static void crash_put(unsigned *n, const void *p, unsigned len) { if (*n + len <= sizeof(crash_dump)) { memcpy(crash_dump + *n, p, len); *n += len; } }
void mre_crash(uint32_t fsr, uint32_t far, uint32_t pc, const uint32_t *regs) {
	char b[44];
	vxp_t *cv = mre_get_current_vxp();
	uint32_t cbase = cv ? (uint32_t)(uintptr_t)cv->region : 0, coff = (pc & ~1u) - cbase;
	int pc_in = cv && coff < cv->region_size && coff >= 16;
	if (fsr == 0xfff) snprintf(b, sizeof(b), "UNDEF instruction");
	else snprintf(b, sizeof(b), "%s fsr=%03X far=%08X", (fsr & 0x100) ? "PREFETCH" : "ABORT", (unsigned)(fsr & 0x1ff), (unsigned)far);
	mre_log(b);
	log_app_addr("pc", pc);
	{	/* derniers appels d'API : la fonction qui a renvoyé la mauvaise valeur est souvent l'une d'elles */
		snprintf(b, sizeof(b), "api=%.34s", mre_last_fn); mre_log(b);
		snprintf(b, sizeof(b), "  <%.18s <%.18s", mre_prev_fn[0], mre_prev_fn[1]); mre_log(b);
	}
	snprintf(b, sizeof(b), "cpsr=%08X %s", (unsigned)mre_fault_spsr, (mre_fault_spsr & 0x20) ? "Thumb" : "ARM"); mre_log(b);
	if (pc_in) {	/* octets autour de pc (si pc est dans la mémoire de l'appli : code chargé dans le tas par exemple) */
		const uint32_t *w = (const uint32_t *)(uintptr_t)(pc & ~3u);
		snprintf(b, sizeof(b), "[pc-8]=%08X %08X", (unsigned)w[-2], (unsigned)w[-1]); mre_log(b);
		snprintf(b, sizeof(b), "[pc]=%08X %08X", (unsigned)w[0], (unsigned)w[1]); mre_log(b);
	}
	if (regs) {
		uint32_t sp = regs[9];
		snprintf(b, sizeof(b), "r8=%08X r9=%08X", (unsigned)regs[4], (unsigned)regs[5]); mre_log(b);
		snprintf(b, sizeof(b), "r10=%08X r11=%08X", (unsigned)regs[6], (unsigned)regs[7]); mre_log(b);
		snprintf(b, sizeof(b), "r12=%08X", (unsigned)regs[8]); mre_log(b);
		snprintf(b, sizeof(b), "r0=%08X r1=%08X", (unsigned)regs[11], (unsigned)regs[12]); mre_log(b);
		snprintf(b, sizeof(b), "r2=%08X r3=%08X", (unsigned)regs[13], (unsigned)regs[14]); mre_log(b);
		snprintf(b, sizeof(b), "r4=%08X r5=%08X", (unsigned)regs[0], (unsigned)regs[1]); mre_log(b);
		snprintf(b, sizeof(b), "r6=%08X r7=%08X", (unsigned)regs[2], (unsigned)regs[3]); mre_log(b);
		log_app_addr("lr", regs[10]);
		snprintf(b, sizeof(b), "sp=%08X", (unsigned)sp); mre_log(b);
		if (R.stack_mem && sp >= (uint32_t)(uintptr_t)R.stack_mem && sp + 16 <= (uint32_t)(uintptr_t)R.stack_mem + STACK_SIZE) {
			const uint32_t *st = (const uint32_t *)(uintptr_t)sp;
			snprintf(b, sizeof(b), "[sp]=%08X %08X", (unsigned)st[0], (unsigned)st[1]); mre_log(b);
			snprintf(b, sizeof(b), "     %08X %08X", (unsigned)st[2], (unsigned)st[3]); mre_log(b);
		}
	}
	{	/* vidage binaire v3 (écrit sur la carte par main.c) :
		 * en-tête de 24 mots ; octets autour de pc (256 avant, 512 après) ; pile (512 octets) ; bloc [adresse][256 octets] à r9 (données RWPI de l'extension) ;
		 * puis jusqu'à 4 fenêtres [adresse][longueur][octets] autour des adresses de retour trouvées dans la pile (appelants : instruction « bl/blx » juste avant) */
		uint32_t hdr[24], i, sp = regs ? regs[9] : 0, r9 = regs ? regs[5] : 0, z[65], nwin = 0, wa[4], wl[4];
		unsigned n = 0, k = 0, sl = 0;
		memset(hdr, 0, sizeof(hdr));
		hdr[0] = 0x52435046u;	/* "FPCR" */
		hdr[1] = 3; hdr[2] = cbase; hdr[3] = cv ? (uint32_t)cv->region_size : 0; hdr[4] = cv ? (uint32_t)cv->reserved : 0;
		hdr[5] = pc; hdr[6] = mre_fault_spsr; hdr[7] = fsr; hdr[8] = far;
		if (regs) { for (i = 0; i < 9; i++) hdr[9 + i] = regs[i]; hdr[18] = regs[9]; hdr[19] = regs[10]; }
		if (pc_in) { uint32_t lo = coff >= 256 ? coff - 256 : 0, hi = coff + 512; if (hi > cv->region_size) hi = (uint32_t)cv->region_size; k = hi - lo; hdr[20] = lo; hdr[21] = k; }
		if (sp_ok(cv, cbase, sp, 512)) sl = 512; else if (sp_ok(cv, cbase, sp, 256)) sl = 256;
		if (sl) for (i = 0; i < sl / 4 && nwin < 4; i++) {
			uint32_t w = ((const uint32_t *)(uintptr_t)sp)[i], a = w & ~1u;
			int isbl = 0;
			if (!sp_ok(cv, cbase, a - 96, 128) || a < cbase + 8) continue;
			if (w & 1) { uint16_t h1 = *(const uint16_t *)(uintptr_t)(a - 4), h2 = *(const uint16_t *)(uintptr_t)(a - 2); isbl = ((h1 & 0xf800) == 0xf000 && (h2 & 0xe800) == 0xe800) || (h2 & 0xff80) == 0x4780; }
			else { uint32_t o = *(const uint32_t *)(uintptr_t)(a - 4); isbl = ((o & 0x0f000000) == 0x0b000000) || ((o & 0x0ffffff0) == 0x012fff30); }
			if (isbl) { uint32_t b0 = (a - 96) & ~3u, j; for (j = 0; j < nwin; j++) if (wa[j] == b0) break; if (j == nwin) { wa[nwin] = b0; wl[nwin] = 128; nwin++; } }
		}
		hdr[22] = sl; hdr[23] = nwin;
		crash_dump_n = 0;
		crash_put(&n, hdr, sizeof(hdr));
		if (k) crash_put(&n, cv->region + hdr[20], k);
		if (sl) crash_put(&n, (const void *)(uintptr_t)sp, sl);
		memset(z, 0, sizeof(z));
		if (sp_ok(cv, cbase, r9, 256)) { z[0] = r9; memcpy(&z[1], (const void *)(uintptr_t)r9, 256); }
		crash_put(&n, z, sizeof(z));
		for (i = 0; i < nwin; i++) { uint32_t hw[2]; hw[0] = wa[i]; hw[1] = wl[i]; crash_put(&n, hw, 8); crash_put(&n, (const void *)(uintptr_t)wa[i], wl[i]); }
		crash_dump_n = n;
	}
	R.crashed = 1;
	R.exit_req = 1; R.running = 0; R.depth = 0;
	mre_abort();
}
int mre_crashed(void) { return R.crashed; }
/* faute de donnée sur une adresse « 0x8xxxx » dans une extension .mrp : pointeur non relocalisé (voir mrefix.h) ; corrige et laisse le stub reprendre l'instruction.
 * regs : disposition de mre_crash (r4..r11, r12, sp, lr, puis r0..r3, r12, pc empilés par le stub d'exception). 1 = corrigé, 0 = vraie erreur. */
int mre_try_fixup(uint32_t fsr, uint32_t far, uint32_t pc, uint32_t *regs) {
	static int nfix;
	vxp_t *cv = mre_get_current_vxp();
	int n;
	char b[44];
	if (!cv || !regs || (fsr & 0x100) || nfix >= 8) return 0;
	n = mre_fix_ext_ptrs(cv->region, (uint32_t)(uintptr_t)cv->region, (uint32_t)cv->region_size, pc, far, &regs[11], &regs[0], regs[5]);
	if (n <= 0) return 0;
	regs[15] = regs[8];		/* r12 : la copie du stub est celle qui est restaurée */
	nfix++;
	snprintf(b, sizeof(b), "fixup: %d ptrs @%08X", n, (unsigned)far); mre_log(b);
	return 1;
}
const uint8_t *mre_crash_dump(unsigned *n) { *n = crash_dump_n; return crash_dump_n ? crash_dump : NULL; }
static int default_cache_sync = 1;

/* ---------- journal ---------- */

void mre_log(const char *s) {
	int i;
	if (R.nlog == MRE_LOG_LINES) {
		for (i = 1; i < MRE_LOG_LINES; i++) memcpy(R.log[i - 1], R.log[i], sizeof(R.log[0]));
		R.nlog--;
	}
	snprintf(R.log[R.nlog], sizeof(R.log[0]), "%s", s);
	R.nlog++;
	if (R.hooks.log_changed) R.hooks.log_changed();
}
void mre_log_str(const char *s, const char *arg) {
	char b[44];
	snprintf(b, sizeof(b), "%s%s", s, arg ? arg : "(null)");
	mre_log(b);
}
void mre_log_hex(const char *s, uint32_t v) {
	char b[44];
	snprintf(b, sizeof(b), "%s%08X", s, (unsigned)v);
	mre_log(b);
}
int mre_log_count(void) { return R.nlog; }
const char *mre_log_line(int i) { return i >= 0 && i < R.nlog ? R.log[i] : ""; }

void mre_set_cache_sync(int on) { default_cache_sync = on ? 1 : 0; R.cache_sync = default_cache_sync; }
int mre_cache_sync(void) { return default_cache_sync; }

/* ---------- appel de l'appli ---------- */

static uint32_t guest(void *fn, uint32_t a0, uint32_t a1, uint32_t a2) {
	uint32_t r;
	if (!fn) return 0;
	int base;
	R.depth++;
	base = R.depth == 1;
	r = mre_call(fn, R.sb, base ? R.stack_top : 0, a0, a1, a2, 0);
	if (base) R.depth = 0;		/* après une sortie d'urgence (mre_abort) les appels imbriqués n'ont pas décrémenté */
	else R.depth--;
	return r;
}
uint32_t mre_guest_call(void *fn, uint32_t a0, uint32_t a1, uint32_t a2) { return guest(fn, a0, a1, a2); }
int mre_pick(int mode, const char *start, int type, char *out, int outsize) {
	int r;
	if (!R.hooks.pick) return 0;
	r = R.hooks.pick(mode, start, type, out, outsize);
	mre_present_now();		/* l'interface hôte a recouvert l'écran de l'appli */
	R.paint_pending = 1;		/* et l'appli doit se redessiner */
	return r;
}

/* ---------- tas de l'appli (vm_malloc) ---------- */

typedef struct { uint32_t size, used; } hblk_t;

static void heap_init(uint8_t *lo, uint8_t *hi) {
	hblk_t *b;
	R.heap_lo = (uint8_t *)(((uintptr_t)lo + 7) & ~(uintptr_t)7);
	R.heap_hi = hi;
	b = (hblk_t *)R.heap_lo;
	b->size = (uint32_t)(hi - R.heap_lo) - 8;
	b->used = 0;
}

static void *h_alloc(uint32_t n) {
	uint8_t *p = R.heap_lo;
	n = (n + 7) & ~7u;
	if (!n) n = 8;
	while (p && p + 8 <= R.heap_hi) {
		hblk_t *b = (hblk_t *)p;
		if (!b->used) {
			for (;;) {		/* fusionne les blocs libres qui se suivent */
				uint8_t *nx = p + 8 + b->size;
				if (nx + 8 <= R.heap_hi && !((hblk_t *)nx)->used) b->size += 8 + ((hblk_t *)nx)->size;
				else break;
			}
			if (b->size >= n) {
				if (b->size >= n + 16) {
					hblk_t *r = (hblk_t *)(p + 8 + n);
					r->size = b->size - n - 8;
					r->used = 0;
					b->size = n;
				}
				b->used = 1;
				return p + 8;
			}
		}
		p += 8 + b->size;
	}
	return NULL;
}

static int in_heap(void *ptr) { return (uint8_t *)ptr >= R.heap_lo + 8 && (uint8_t *)ptr < R.heap_hi; }

static void h_free(void *ptr) {
	if (ptr && in_heap(ptr)) ((hblk_t *)((uint8_t *)ptr - 8))->used = 0;
}

/* ---------- API : système ---------- */

static void *vm_malloc(int size) { MRE_TRACE("vm_malloc");
	void *p = size > 0 ? h_alloc((uint32_t)size) : NULL;
	if (size > 0 && !p) {		/* tas de l'appli épuisé : les 4 premiers échecs sont affichés */
		static int nfail;
		if (nfail++ < 4) mre_log_hex("malloc FAIL ", (uint32_t)size);
	}
	return p;
}
void *mre_app_malloc(int size) { return vm_malloc(size); }
static void *vm_calloc(int size) { MRE_TRACE("vm_calloc"); void *p = vm_malloc(size); if (p) memset(p, 0, (size_t)size); return p; }
static void vm_free(void *p) { MRE_TRACE("vm_free"); h_free(p); }
static void *vm_realloc(void *p, int size) { MRE_TRACE("vm_realloc");
	void *q;
	uint32_t old;
	if (!p) return vm_malloc(size);
	if (!in_heap(p) || size <= 0) return NULL;
	old = ((hblk_t *)((uint8_t *)p - 8))->size;
	if ((uint32_t)size <= old) return p;
	q = h_alloc((uint32_t)size);
	if (!q) return NULL;
	memcpy(q, p, old);
	h_free(p);
	return q;
}
static int vm_get_tick_count(void) { MRE_TRACE("vm_get_tick_count"); return (int)R.hooks.ticks(); }
static void vm_reg_sysevt_callback(void *f) { MRE_TRACE("vm_reg_sysevt_callback"); R.cb_sys = f; }
static void vm_reg_keyboard_callback(void *f) { MRE_TRACE("vm_reg_keyboard_callback"); R.cb_key = f; }
static void vm_reg_pen_callback(void *f) { MRE_TRACE("vm_reg_pen_callback"); R.cb_pen = f; }
static int vm_create_timer(unsigned ms, void *cb) { MRE_TRACE("vm_create_timer");
	int i;
	for (i = 0; i < MAX_TIMERS; i++)
		if (!R.timers[i].active) {
			R.timers[i].cb = cb;
			R.timers[i].interval = ms ? ms : 1;
			R.timers[i].last = R.hooks.ticks();
			R.timers[i].active = 1;
			return i + 1;
		}
	return -1;
}
static int vm_delete_timer(int id) { MRE_TRACE("vm_delete_timer");
	if (id < 1 || id > MAX_TIMERS || !R.timers[id - 1].active) return -1;
	R.timers[id - 1].active = 0;
	return 0;
}
static void vm_exit_app(void) { MRE_TRACE("vm_exit_app"); R.exit_req = 1; }
static unsigned vm_get_mre_total_mem_size(void) { MRE_TRACE("vm_get_mre_total_mem_size"); return (unsigned)R.region_size; }

typedef struct { int year, mon, day, hour, min, sec; } vm_time_t;
static int vm_get_time(vm_time_t *t) { MRE_TRACE("vm_get_time");		/* pas d'horloge civile : date fixe + durée depuis le démarrage */
	uint32_t s = R.hooks.ticks() / 1000;
	if (!t) return -1;
	t->year = 2024; t->mon = 1; t->day = 1;
	t->hour = (int)((s / 3600) % 24); t->min = (int)((s / 60) % 60); t->sec = (int)(s % 60);
	return 0;
}
static int vm_get_curr_utc(unsigned *utc) { MRE_TRACE("vm_get_curr_utc"); if (!utc) return -1; *utc = 1704067200u + R.hooks.ticks() / 1000; return 0; }
static void mre_srand(unsigned s) { R.rng = s ? s : 1; }
static int mre_rand(void) { R.rng = R.rng * 1103515245u + 12345u; return (int)((R.rng >> 16) & 0x7fff); }

/* chaînes UCS-2 : le SDK renvoie un VMINT (pas un pointeur) ; comme MREmu : -1 si un pointeur est nul, sinon le nombre de caractères */
static int vm_wstrlen(const uint16_t *s) { MRE_TRACE("vm_wstrlen"); int n = 0; if (!s) return -1; while (s[n]) n++; return n; }
static int vm_wstrcpy(uint16_t *d, const uint16_t *s) { MRE_TRACE("vm_wstrcpy"); int i = 0; if (!d || !s) return -1; while ((d[i] = s[i]) != 0) i++; return i; }
static int vm_wstrcat(uint16_t *d, const uint16_t *s) { MRE_TRACE("vm_wstrcat"); int n; if (!d || !s) return -1; n = vm_wstrlen(d); return vm_wstrcpy(d + n, s); }
static int vm_wstrncpy(uint16_t *d, const uint16_t *s, int n) { MRE_TRACE("vm_wstrncpy"); int i; if (!d || !s) return -1; for (i = 0; i < n && (d[i] = s[i]) != 0; i++) ; return i; }
static int vm_wstrcmp(const uint16_t *a, const uint16_t *b) { MRE_TRACE("vm_wstrcmp"); if (!a || !b) return -1; while (*a && *a == *b) { a++; b++; } return (int)*a - (int)*b; }

/* ---------- API : graphisme ---------- */

static int vm_graphic_get_screen_width(void) { MRE_TRACE("vm_graphic_get_screen_width"); return R.sw; }
static int vm_graphic_get_screen_height(void) { MRE_TRACE("vm_graphic_get_screen_height"); return R.sh; }
static int vm_graphic_get_bits_per_pixel(void) { MRE_TRACE("vm_graphic_get_bits_per_pixel"); return 2; }

/* Disposition des propriétés d'image (20 octets après la signature de 12) : deux versions existent.
 *  SDK (struct frame_prop de vmgraph_sdk.h, alignement naturel) : flag@0 is_resize@1 left@2 top@4 width@6 height@8 delay@10 trans_idx@12 trans565@14 taille@16
 *  MREmu (structure « packed » de Canvas.h)                     : flag@0 left@1 top@3 width@5 height@7 delay@9 trans_idx@11 trans32@12 taille@16
 * flag = 1 si la couleur de transparence est active. Réglable (touche 6 de l'écran d'informations) : -DMRE_PROP_SDK pour le défaut SDK. */
#ifdef MRE_PROP_SDK
static int prop_sdk = 1;
#else
static int prop_sdk = 0;
#endif
static int magenta_key = 1;	/* option : 0xF81F (magenta) est toujours transparent dans les sources de blt */
void mre_set_magenta(int on) { magenta_key = on ? 1 : 0; }
int mre_magenta(void) { return magenta_key; }
void mre_set_prop_sdk(int on) { prop_sdk = on ? 1 : 0; }
int mre_prop_sdk(void) { return prop_sdk; }
static const uint8_t cf_bpp[4] = { 2, 3, 4, 4 };	/* 16 bits, B,G,R, B,G,R,A, PB,PG,PR,A */
#define P_W (prop_sdk ? 6 : 5)
#define P_H (prop_sdk ? 8 : 7)
#define P_T (prop_sdk ? 14 : 12)
#define P_TI (prop_sdk ? 12 : 11)	/* octet « trans_color_index » : 1 = les pixels 0xF81F sont transparents (PNG/GIF avec alpha) */
static void prop_put16(uint8_t *p, int off, int v) { p[off] = (uint8_t)v; p[off + 1] = (uint8_t)(v >> 8); }
static void prop_set_trans(uint8_t *p, int trans) {
	prop_put16(p, P_T, trans);
	if (!prop_sdk) prop_put16(p, P_T + 2, trans >> 16);
	p[0] = 1;
}
static void canvas_header(uint8_t *mem, int w, int h, int trans) {
	uint8_t *p = mem;
	uint32_t isz = (uint32_t)w * (uint32_t)h * 2;
	memset(mem, 0, CANVAS_HDR);
	memcpy(p, "MTKCANVAS", 9);
	p[9] = 1;			/* nombre d'images */
	p[10] = 0xFF;
	p[11] = 0;			/* VM_GRAPHIC_COLOR_FORMAT_16 */
	p += 12;
	prop_put16(p, P_W, w); prop_put16(p, P_H, h);
	prop_put16(p, 16, (int)(isz & 0xFFFF)); prop_put16(p, 18, (int)(isz >> 16));
	if (trans != -1) prop_set_trans(p, trans);
}

static int mre_img_decode_t(const uint8_t *img, int len, int *w, int *h, uint16_t **px, int *tr) {
	uint32_t t0 = mre_ticks();
	int r = mre_img_decode(img, len, w, h, px, tr);
	mre_prof[3] += mre_ticks() - t0;
	return r;
}
static int vm_graphic_create_layer_ex(int x, int y, int w, int h, int trans, int mode, uint8_t *buf) { MRE_TRACE("vm_graphic_create_layer_ex");
	layer_t *l;
	(void)mode;
	int slot;
	if (w <= 0 || h <= 0 || w > 1024 || h > 1024) return -1;
	for (slot = 0; slot < R.nlayers && R.layers[slot].px; slot++) ;	/* emplacement libéré en premier : les poignées ne sont plus une pile */
	if (slot >= MAX_LAYERS) { mre_log("layers full"); return -1; }
	l = &R.layers[slot];
	if (buf) {		/* tampon fourni par l'appli, avec en-tête canvas devant les pixels */
		l->mem = buf - CANVAS_HDR;
		if (memcmp(l->mem, "MTKCANVAS", 9)) { l->mem = buf; if (memcmp(l->mem, "MTKCANVAS", 9)) return -1; }
		l->px = l->mem + CANVAS_HDR;
		l->own = 0;
	} else {
		l->mem = (uint8_t *)malloc((size_t)CANVAS_HDR + (size_t)w * h * 2);
		if (!l->mem) return -1;
		canvas_header(l->mem, w, h, trans);
		memset(l->mem + CANVAS_HDR, 0, (size_t)w * h * 2);
		l->px = l->mem + CANVAS_HDR;
		l->own = 1;
	}
	l->x = x; l->y = y; l->w = w; l->h = h; l->trans = trans;
	if (slot == R.nlayers) R.nlayers++;
	return slot;
}
static int vm_graphic_create_layer(int x, int y, int w, int h, int trans) { MRE_TRACE("vm_graphic_create_layer");
	return vm_graphic_create_layer_ex(x, y, w, h, trans, 0, NULL);
}
static int vm_graphic_delete_layer(int handle) { MRE_TRACE("vm_graphic_delete_layer");
	if (handle < 0 || handle >= R.nlayers || !R.layers[handle].px) return -1;
	if (R.layers[handle].own) free(R.layers[handle].mem);
	memset(&R.layers[handle], 0, sizeof(R.layers[handle]));	/* suppression dans n'importe quel ordre */
	while (R.nlayers > 0 && !R.layers[R.nlayers - 1].px) R.nlayers--;
	if (R.active_layer >= R.nlayers) R.active_layer = R.nlayers ? R.nlayers - 1 : 0;
	return 0;
}
static int vm_graphic_active_layer(int handle) { MRE_TRACE("vm_graphic_active_layer");
	if (handle < 0 || handle >= R.nlayers || !R.layers[handle].px) return -1;
	R.active_layer = handle;
	return 0;
}
static uint8_t *vm_graphic_get_layer_buffer(int handle) { MRE_TRACE("vm_graphic_get_layer_buffer");
	return handle >= 0 && handle < R.nlayers ? R.layers[handle].px : NULL;
}
static int vm_graphic_clear_layer_bg(int handle) { MRE_TRACE("vm_graphic_clear_layer_bg");
	layer_t *l;
	int i, n;
	if (handle < 0 || handle >= R.nlayers || !R.layers[handle].px || R.layers[handle].trans == -1) return -1;
	l = &R.layers[handle];
	n = l->w * l->h;
	for (i = 0; i < n; i++) ((uint16_t *)(void *)l->px)[i] = (uint16_t)l->trans;
	return 0;
}
static int vm_graphic_translate_layer(int handle, int tx, int ty) { MRE_TRACE("vm_graphic_translate_layer");
	if (handle < 0 || handle >= R.nlayers) return -1;
	R.layers[handle].x = tx;
	R.layers[handle].y = ty;
	return 0;
}
static void vm_graphic_set_clip(int x1, int y1, int x2, int y2) { MRE_TRACE("vm_graphic_set_clip"); R.clip_on = 1; R.cx1 = x1; R.cy1 = y1; R.cx2 = x2; R.cy2 = y2; }
static void vm_graphic_reset_clip(void) { MRE_TRACE("vm_graphic_reset_clip"); R.clip_on = 0; }

typedef struct { unsigned c565, c888; } vm_graphic_color;
static int vm_graphic_setcolor(vm_graphic_color *c) { MRE_TRACE("vm_graphic_setcolor"); if (!c) return -1; R.pen565 = (uint16_t)c->c565; return 0; }

/* en-tête canvas d'un tampon : soit le tampon de pixels (en-tête 32 octets devant), soit le canvas lui-même (poignée renvoyée
 * par vm_graphic_create_canvas / vm_graphic_get_canvas_buffer, comme MREmu find_canvas_signature) */
static uint8_t *canvas_hdr(uint8_t *buf, uint8_t **px) {
	if (!buf) return NULL;
	if (!memcmp(buf, "MTKCANVAS", 9)) { *px = buf + CANVAS_HDR; return buf; }	/* d'abord la poignée : un canvas alloué par l'hôte n'a rien devant lui */
	if (!memcmp(buf - CANVAS_HDR, "MTKCANVAS", 9)) { *px = buf; return buf - CANVAS_HDR; }
	return NULL;
}

/* un tampon de dessin porte un en-tête canvas qui donne sa largeur et sa hauteur */
static uint16_t *buf_info(uint8_t *buf, int *w, int *h) {
	uint8_t *px, *hdr = canvas_hdr(buf, &px);
	if (!hdr || hdr[11] != 0) return NULL;		/* hdr[11] = format de couleur : seuls les tampons 16 bits se dessinent */
	*w = hdr[12 + P_W] | (hdr[12 + P_W + 1] << 8);
	*h = hdr[12 + P_H] | (hdr[12 + P_H + 1] << 8);
	if (*w <= 0 || *h <= 0) return NULL;
	return (uint16_t *)(void *)px;
}

/* couleurs de transparence d'un tampon : *tc = clé posée par l'appli (set_trans_color), *tc2 = clé alpha des images décodées (0xF81F).
 * Séparées : un jeu qui appelle set_trans_color après load_image ne doit pas rendre opaques (roses) les pixels transparents du PNG. */
static int buf_trans(uint8_t *buf, uint16_t *tc, uint16_t *tc2) {
	uint8_t *px, *hdr = canvas_hdr(buf, &px), *prop;
	if (!hdr) return 0;
	prop = hdr + 12;
	if (!prop[0] && !prop[P_TI] && !magenta_key) return 0;
	*tc = prop[0] ? (uint16_t)(prop[P_T] | (prop[P_T + 1] << 8)) : (uint16_t)MRE_IMG_TRANS;
	*tc2 = (prop[P_TI] || magenta_key) ? (uint16_t)MRE_IMG_TRANS : *tc;
	return 1;
}

static void put_px(uint16_t *p, int w, int h, int x, int y, uint16_t c) {
	if (x < 0 || y < 0 || x >= w || y >= h) return;
	if (R.clip_on && (x < R.cx1 || y < R.cy1 || x > R.cx2 || y > R.cy2)) return;
	p[y * w + x] = c;
}

static void vm_graphic_set_pixel(uint8_t *buf, int x, int y, unsigned short c) { MRE_TRACE("vm_graphic_set_pixel");
	int w, h;
	uint16_t *p = buf_info(buf, &w, &h);
	if (p) put_px(p, w, h, x, y, c);
}
static unsigned short vm_graphic_get_pixel(uint8_t *buf, int x, int y) { MRE_TRACE("vm_graphic_get_pixel");
	int w, h;
	uint16_t *p = buf_info(buf, &w, &h);
	return p && x >= 0 && y >= 0 && x < w && y < h ? p[y * w + x] : 0;
}
static void vm_graphic_fill_rect(uint8_t *buf, int x, int y, int rw, int rh, unsigned short line, unsigned short back) { MRE_TRACE("vm_graphic_fill_rect");
	int w, h, j, lx = 0, ly = 0, hx, hy, ax, bx, i;
	uint16_t *p = buf_info(buf, &w, &h);
	if (!p || rw <= 0 || rh <= 0) return;
	hx = w - 1; hy = h - 1;
	if (R.clip_on) { if (R.cx1 > lx) lx = R.cx1; if (R.cy1 > ly) ly = R.cy1; if (R.cx2 < hx) hx = R.cx2; if (R.cy2 < hy) hy = R.cy2; }
	ax = x > lx ? x : lx; bx = x + rw - 1 < hx ? x + rw - 1 : hx;
	if (ax > bx) return;
	for (j = y > ly ? y : ly; j <= y + rh - 1 && j <= hy; j++) {
		uint16_t *row = p + (size_t)j * w;
		if (j == y || j == y + rh - 1) { for (i = ax; i <= bx; i++) row[i] = line; continue; }
		for (i = ax; i <= bx; i++) row[i] = back;
		if (x >= ax && x <= bx) row[x] = line;
		if (x + rw - 1 >= ax && x + rw - 1 <= bx) row[x + rw - 1] = line;
	}
}
static void vm_graphic_rect(uint8_t *buf, int x, int y, int rw, int rh, unsigned short c) { MRE_TRACE("vm_graphic_rect");
	int w, h, i;
	uint16_t *p = buf_info(buf, &w, &h);
	if (!p) return;
	for (i = 0; i < rw; i++) { put_px(p, w, h, x + i, y, c); put_px(p, w, h, x + i, y + rh - 1, c); }
	for (i = 0; i < rh; i++) { put_px(p, w, h, x, y + i, c); put_px(p, w, h, x + rw - 1, y + i, c); }
}
static void vm_graphic_line(uint8_t *buf, int x0, int y0, int x1, int y1, unsigned short c) { MRE_TRACE("vm_graphic_line");
	int w, h, dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0, sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
	uint16_t *p = buf_info(buf, &w, &h);
	if (!p) return;
	for (;;) {
		int e2;
		put_px(p, w, h, x0, y0, c);
		if (x0 == x1 && y0 == y1) break;
		e2 = 2 * err;
		if (e2 >= dy) { err += dy; x0 += sx; }
		if (e2 <= dx) { err += dx; y0 += sy; }
	}
}
/* variantes « _ex » : couche donnée par son numéro, couleur du dernier vm_graphic_setcolor */
static uint8_t *layer_px(int handle) { return handle >= 0 && handle < R.nlayers ? R.layers[handle].px : NULL; }
static void vm_graphic_set_pixel_ex(int handle, int x, int y) { MRE_TRACE("vm_graphic_set_pixel_ex"); vm_graphic_set_pixel(layer_px(handle), x, y, R.pen565); }
static void vm_graphic_line_ex(int handle, int x0, int y0, int x1, int y1) { MRE_TRACE("vm_graphic_line_ex"); vm_graphic_line(layer_px(handle), x0, y0, x1, y1, R.pen565); }
static void vm_graphic_rect_ex(int handle, int x, int y, int rw, int rh) { MRE_TRACE("vm_graphic_rect_ex"); vm_graphic_rect(layer_px(handle), x, y, rw, rh, R.pen565); }
static void vm_graphic_fill_rect_ex(int handle, int x, int y, int rw, int rh) { MRE_TRACE("vm_graphic_fill_rect_ex"); vm_graphic_fill_rect(layer_px(handle), x, y, rw, rh, R.pen565, R.pen565); }

/* découpe commune (source, destination, clip de l'appli) ; renvoie 0 si rien à copier */
static int blt_clip(int dw, int dh, int sw, int sh, int *pxd, int *pyd, int *pxs, int *pys, int *pbw, int *pbh) {
	int xd = *pxd, yd = *pyd, xs = *pxs, ys = *pys, bw = *pbw, bh = *pbh, lx = 0, ly = 0, hx = dw - 1, hy = dh - 1;
	if (bw <= 0 || bh <= 0) return 0;
	if (R.clip_on) { if (R.cx1 > lx) lx = R.cx1; if (R.cy1 > ly) ly = R.cy1; if (R.cx2 < hx) hx = R.cx2; if (R.cy2 < hy) hy = R.cy2; }
	if (xs < 0) { xd -= xs; bw += xs; xs = 0; }
	if (ys < 0) { yd -= ys; bh += ys; ys = 0; }
	if (xs + bw > sw) bw = sw - xs;
	if (ys + bh > sh) bh = sh - ys;
	if (xd < lx) { xs += lx - xd; bw -= lx - xd; xd = lx; }
	if (yd < ly) { ys += ly - yd; bh -= ly - yd; yd = ly; }
	if (xd + bw - 1 > hx) bw = hx - xd + 1;
	if (yd + bh - 1 > hy) bh = hy - yd + 1;
	if (bw <= 0 || bh <= 0) return 0;
	*pxd = xd; *pyd = yd; *pxs = xs; *pys = ys; *pbw = bw; *pbh = bh;
	return 1;
}
/* source 24 bits (B,G,R) ou 32 bits (B,G,R,A / PB,PG,PR,A) vers destination 16 bits, avec mélange alpha */
static void blt_wide(uint8_t *dst, int xd, int yd, uint8_t *src, int xs, int ys, int bw, int bh, int alpha) {
	int dw, dh, sw, sh, x, y, cf;
	uint8_t *spx, *shdr = canvas_hdr(src, &spx);
	uint16_t *d = buf_info(dst, &dw, &dh);
	if (!d || !shdr) return;
	cf = shdr[11] & 3;
	sw = shdr[12 + P_W] | (shdr[12 + P_W + 1] << 8); sh = shdr[12 + P_H] | (shdr[12 + P_H + 1] << 8);
	if (cf == 0 || sw <= 0 || sh <= 0 || !blt_clip(dw, dh, sw, sh, &xd, &yd, &xs, &ys, &bw, &bh)) return;
	for (y = 0; y < bh; y++) {
		const uint8_t *sp = spx + ((size_t)(ys + y) * sw + xs) * cf_bpp[cf];
		uint16_t *dp = d + (size_t)(yd + y) * dw + xd;
		for (x = 0; x < bw; x++, sp += cf_bpp[cf]) {
			int r = sp[2], g = sp[1], b = sp[0], a = cf == 1 ? 255 : sp[3];
			uint16_t o = dp[x];
			if (cf == 3 && a > 0 && a < 255) { r = r * 255 / a; g = g * 255 / a; b = b * 255 / a; if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255; }
			a = a * (alpha + (alpha >> 7)) >> 8;
			if (a <= 0) continue;
			if (a >= 255) { dp[x] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); continue; }
			{ int r2 = (o >> 11) << 3, g2 = ((o >> 5) & 63) << 2, b2 = (o & 31) << 3, ia = 255 - a;
			  r = (r * a + r2 * ia) / 255; g = (g * a + g2 * ia) / 255; b = (b * a + b2 * ia) / 255;
			  dp[x] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); }
		}
	}
}
/* coeur de blt/blt_ex : découpe puis copie par lignes ; alpha 255 = opaque. Les pixels égaux à une clé de transparence de la source sont ignorés. */
static void blt_core(uint8_t *dst, int xd, int yd, uint8_t *src, int xs, int ys, int bw, int bh, int alpha) {
	int dw, dh, sw, sh, x, y, hastr;
	uint16_t *d = buf_info(dst, &dw, &dh), *s = buf_info(src, &sw, &sh), tc = 0, tc2 = 0;
	uint32_t t0 = mre_ticks();
	if (d && !s) { blt_wide(dst, xd, yd, src, xs, ys, bw, bh, alpha); mre_prof[0] += mre_ticks() - t0; return; }
	if (!d || !s || !blt_clip(dw, dh, sw, sh, &xd, &yd, &xs, &ys, &bw, &bh)) return;
	hastr = buf_trans(src, &tc, &tc2);
	for (y = 0; y < bh; y++) {
		const uint16_t *sp = s + (size_t)(ys + y) * sw + xs;
		uint16_t *dp = d + (size_t)(yd + y) * dw + xd;
		if (!hastr && alpha >= 255) { memmove(dp, sp, (size_t)bw * 2); continue; }
		if (alpha >= 255) {		/* sprite à clé de transparence, sans mélange : boucle déroulée */
			if (tc == tc2) {
				for (x = 0; x + 4 <= bw; x += 4) {
					uint16_t a = sp[x], b = sp[x + 1], c = sp[x + 2], e = sp[x + 3];
					if (a != tc) dp[x] = a;
					if (b != tc) dp[x + 1] = b;
					if (c != tc) dp[x + 2] = c;
					if (e != tc) dp[x + 3] = e;
				}
				for (; x < bw; x++) if (sp[x] != tc) dp[x] = sp[x];
			} else {
				for (x = 0; x < bw; x++) { uint16_t c = sp[x]; if (c != tc && c != tc2) dp[x] = c; }
			}
			continue;
		}
		for (x = 0; x < bw; x++) {
			uint16_t c = sp[x];
			if (hastr && (c == tc || c == tc2)) continue;
			if (alpha < 255) {
				int r1, g1, b1, r2, g2, b2, al = alpha + (alpha >> 7), ia = 256 - al;	/* 0..256 : pas de division */
				uint16_t o = dp[x];
				r1 = c >> 11; g1 = (c >> 5) & 63; b1 = c & 31; r2 = o >> 11; g2 = (o >> 5) & 63; b2 = o & 31;
				c = (uint16_t)((((r2 * ia + r1 * al) >> 8) << 11) | (((g2 * ia + g1 * al) >> 8) << 5) | ((b2 * ia + b1 * al) >> 8));
			}
			dp[x] = c;
		}
	}
	mre_prof[0] += mre_ticks() - t0;
}
static void vm_graphic_blt(uint8_t *dst, int xd, int yd, uint8_t *src, int xs, int ys, int bw, int bh, int frame) { MRE_TRACE("vm_graphic_blt");
	(void)frame;
	blt_core(dst, xd, yd, src, xs, ys, bw, bh, 255);
}

/* lettres accentuées (Latin-1) -> lettre de base : la police 8x16 ne couvre que l'ASCII, « é » devenait « ? » */
static const char latin1_base[64] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";
static void vm_graphic_textout_impl(uint8_t *buf, int x, int y, const uint16_t *s, int length, unsigned short color) {
	int w, h, n, lx = 0, ly = 0, hx, hy;
	uint16_t *p = buf_info(buf, &w, &h);
	if (!p || !s) return;
	hx = w - 1; hy = h - 1;
	if (R.clip_on) { if (R.cx1 > lx) lx = R.cx1; if (R.cy1 > ly) ly = R.cy1; if (R.cx2 < hx) hx = R.cx2; if (R.cy2 < hy) hy = R.cy2; }
	for (n = 0; (length < 0 || n < length) && s[n]; n++, x += 8) {
		unsigned ch = s[n];
		const uint8_t *bm;
		int r, c;
		if (x + 7 < lx || x > hx) continue;		/* lettre entièrement hors du cadre */
		if (ch >= 0xC0 && ch <= 0xFF) ch = (uint8_t)latin1_base[ch - 0xC0];
		else if (ch == 0xA0) ch = ' ';
		if (ch < 0x20 || ch > 0x7e) ch = '?';
		bm = font_data + (ch - 0x20) * 16;
		for (r = 0; r < 16; r++) {
			int yy = y + r;
			uint8_t row = bm[r];
			uint16_t *dp;
			if (!row || yy < ly || yy > hy) continue;
			dp = p + (size_t)yy * w;
			for (c = 0; c < 8; c++)
				if (row & (0x80 >> c)) { int xx = x + c; if (xx >= lx && xx <= hx) dp[xx] = color; }
		}
	}
}
static void vm_graphic_textout(uint8_t *buf, int x, int y, const uint16_t *s, int length, unsigned short color) { MRE_TRACE("vm_graphic_textout");
	vm_graphic_textout_impl(buf, x, y, s, length, color);
}
static int vm_graphic_textout_to_layer(int handle, int x, int y, const uint16_t *s, int length) { MRE_TRACE("vm_graphic_textout_to_layer");
	uint8_t *px = layer_px(handle);
	if (!px) return -1;				/* VM_GDI_FAILED */
	vm_graphic_textout_impl(px, x, y, s, length, R.pen565);
	return 0;					/* VM_GDI_SUCCEED */
}
static int vm_graphic_get_character_height(void) { MRE_TRACE("vm_graphic_get_character_height"); return 16; }
static int vm_graphic_get_character_width(unsigned short c) { MRE_TRACE("vm_graphic_get_character_width"); (void)c; return 8; }
static int vm_graphic_get_string_width(const uint16_t *s) { MRE_TRACE("vm_graphic_get_string_width"); return 8 * vm_wstrlen(s); }
static int vm_graphic_get_string_height(const uint16_t *s) { MRE_TRACE("vm_graphic_get_string_height"); (void)s; return 16; }

/* vm_graphic_draw_image_from_file(couche, x, y, nom) : SDK officiel. Pas de décodeur d'image : échec franc (VM_GDI_FAILED),
 * l'appli le sait et passe à autre chose (avant : mauvais ordre des arguments, et le fichier était pris pour la couche). */
/* dessine une image décodée (w x h) dans la couche, mise à l'échelle vers rw x rh (plus proche voisin, sans division par pixel) ; rw/rh <= 0 : taille d'origine */
static int draw_decoded(int handle, int x, int y, const uint16_t *px, int w, int h, int tr, int rw, int rh) {
	int bw, bh, i, j;
	uint16_t *d = buf_info(layer_px(handle), &bw, &bh);
	uint32_t stepx, stepy, fy = 0;
	if (!d) return -1;
	if (rw <= 0 || rh <= 0) { rw = w; rh = h; }
	if (rw > 4096 || rh > 4096) return -1;
	stepx = ((uint32_t)w << 16) / (uint32_t)rw;
	stepy = ((uint32_t)h << 16) / (uint32_t)rh;
	for (j = 0; j < rh; j++, fy += stepy) {
		const uint16_t *row = px + (size_t)(fy >> 16 < (uint32_t)h ? fy >> 16 : (uint32_t)h - 1) * w;
		uint32_t fx = 0;
		if (y + j < 0 || y + j >= bh) continue;
		for (i = 0; i < rw; i++, fx += stepx) {
			uint16_t c = row[fx >> 16 < (uint32_t)w ? fx >> 16 : (uint32_t)w - 1];
			if (tr && c == (uint16_t)MRE_IMG_TRANS) continue;
			put_px(d, bw, bh, x + i, y + j, c);
		}
	}
	return 0;
}
static int draw_mem(int handle, int x, int y, uint8_t *img, int len, int rw, int rh) {
	int w, h, tr, r;
	uint16_t *px = NULL;
	if (!img || mre_img_decode_t(img, len, &w, &h, &px, &tr) < 0) return -8;
	r = draw_decoded(handle, x, y, px, w, h, tr, rw, rh);
	free(px);
	return r;
}
static int vm_graphic_draw_image_from_memory(int handle, int x, int y, uint8_t *img, int len) { MRE_TRACE("vm_graphic_draw_image_from_memory"); return draw_mem(handle, x, y, img, len, 0, 0); }
static int vm_graphic_draw_resized_image_from_memory(int handle, int x, int y, int rw, int rh, uint8_t *img, int len) { MRE_TRACE("vm_graphic_draw_resized_image_from_memory"); return draw_mem(handle, x, y, img, len, rw, rh); }
static int draw_file(int handle, int x, int y, int rw, int rh, const uint16_t *filename) {
	int len = 0, r;
	uint8_t *b = mrefs_read_file(filename, &len);
	if (!b) return -1;
	r = draw_mem(handle, x, y, b, len, rw, rh);
	free(b);
	return r;
}
static int vm_graphic_draw_image_from_file(int handle, int x, int y, const uint16_t *filename) { MRE_TRACE("vm_graphic_draw_image_from_file"); return draw_file(handle, x, y, 0, 0, filename); }
static int vm_graphic_draw_resized_image_from_file(int handle, int x, int y, int rw, int rh, const uint16_t *filename) { MRE_TRACE("vm_graphic_draw_resized_image_from_file"); return draw_file(handle, x, y, rw, rh, filename); }
/* police : une seule police 8x16 ; on mémorise le réglage pour que l'appli n'ait pas d'erreur */
static int font_size_set, font_bold, font_italic, font_underline;
static void vm_graphic_set_font(int size) { MRE_TRACE("vm_graphic_set_font"); font_size_set = size; }
static int vm_font_set_font_style(int bold, int italic, int underline) { MRE_TRACE("vm_font_set_font_style"); font_bold = bold; font_italic = italic; font_underline = underline; return 0; }
static int vm_graphic_is_r2l_state(void) { MRE_TRACE("vm_graphic_is_r2l_state"); return 0; }
static int vm_graphic_is_use_vector_font(void) { MRE_TRACE("vm_graphic_is_use_vector_font"); return 0; }
static int vm_graphic_get_char_baseline_alllang(int size) { MRE_TRACE("vm_graphic_get_char_baseline_alllang"); (void)size; return 13; }
static unsigned vm_graphic_get_char_num_in_width(const uint16_t *string, unsigned width, int checklinebreak, unsigned gap) { MRE_TRACE("vm_graphic_get_char_num_in_width");
	unsigned n = 0, per = 8 + gap;
	(void)checklinebreak;
	if (!string) return 0;
	while (string[n] && (n + 1) * per <= width) n++;
	return n;
}
static void *vm_malloc_topmost(int size) { MRE_TRACE("vm_malloc_topmost"); return vm_malloc(size); }
static void *vm_realloc_topmost(void *p, int size) { MRE_TRACE("vm_realloc_topmost"); return vm_realloc(p, size); }
static int vm_global_get_max_alloc_size(void) { MRE_TRACE("vm_global_get_max_alloc_size"); return (int)((R.heap_hi - R.heap_lo) / 4 * 3); }

/* déclaration anticipée pour vm_graphic_flush_layer */
static int vm_graphic_flush_layer_ex(int *handles, int count, int x1, int y1, int x2, int y2);

/* compose les couches indiquées (dans l'ordre, couleur de transparence respectée) et affiche l'écran */
static int vm_graphic_flush_layer(int *handles, int count) { MRE_TRACE("vm_graphic_flush_layer");
	return vm_graphic_flush_layer_ex(handles, count, 0, 0, R.sw - 1, R.sh - 1);
}

/* version étendue : flush une région rectangulaire seulement */
static int vm_graphic_flush_layer_ex(int *handles, int count, int x1, int y1, int x2, int y2) { MRE_TRACE("vm_graphic_flush_layer_ex");
	int i, first = 1;
	uint32_t t0 = mre_ticks();
	if (!handles || count <= 0) return -1;
	if (x1 < 0) x1 = 0;
	if (y1 < 0) y1 = 0;
	if (x2 >= R.sw) x2 = R.sw - 1;
	if (y2 >= R.sh) y2 = R.sh - 1;
	for (i = 0; i < count; i++) {
		layer_t *l;
		const uint16_t *src;
		int lx, ly, hx, hy, yi, n;
		if (handles[i] < 0 || handles[i] >= R.nlayers || !R.layers[handles[i]].px) continue;
		l = &R.layers[handles[i]];
		if (first) {		/* le fond n'est effacé que si la première couche ne couvre pas tout l'écran */
			first = 0;
			if (!(l->trans == -1 && l->x <= 0 && l->y <= 0 && l->x + l->w >= R.sw && l->y + l->h >= R.sh)) memset(R.screen, 0, (size_t)R.sw * R.sh * 2);
		}
		src = (const uint16_t *)(const void *)l->px;
		lx = l->x > x1 ? l->x : x1; hx = l->x + l->w - 1 < x2 ? l->x + l->w - 1 : x2;
		ly = l->y > y1 ? l->y : y1; hy = l->y + l->h - 1 < y2 ? l->y + l->h - 1 : y2;
		if (lx > hx || ly > hy) continue;
		n = hx - lx + 1;
		for (yi = ly; yi <= hy; yi++) {
			const uint16_t *sp = src + (size_t)(yi - l->y) * l->w + (lx - l->x);
			uint16_t *dp = R.screen + (size_t)yi * R.sw + lx;
			if (l->trans == -1) memcpy(dp, sp, (size_t)n * 2);
			else { uint16_t t = (uint16_t)l->trans; int xi; for (xi = 0; xi < n; xi++) if (sp[xi] != t) dp[xi] = sp[xi]; }
		}
	}
	if (first) memset(R.screen, 0, (size_t)R.sw * R.sh * 2);
	mre_prof[1] += mre_ticks() - t0;
	do_present();
	mre_ncalls = 0;
	return 0;
}
static void vm_graphic_flush_screen(void) { MRE_TRACE("vm_graphic_flush_screen");
	int hs[MAX_LAYERS], i;
	{ int n = 0; for (i = 0; i < R.nlayers; i++) if (R.layers[i].px) hs[n++] = i; if (n) vm_graphic_flush_layer(hs, n); }
}

void mre_repaint(void) { vm_graphic_flush_screen(); }

/* ---------- API : formes (rectangles arrondis, ellipses, polygones), blt_ex, rotation, miroir ---------- */

/* le point (x,y) (relatif au coin du cadre w*h) est-il dans le rectangle de coins arrondis de rayon r ? */
static int rr_inside(int x, int y, int w, int h, int r) {
	int cx, cy;
	if (x < 0 || y < 0 || x >= w || y >= h) return 0;
	if (r <= 0) return 1;
	cx = x < r ? r - 1 - x : x >= w - r ? x - (w - r) : -1;
	cy = y < r ? r - 1 - y : y >= h - r ? y - (h - r) : -1;
	if (cx < 0 || cy < 0) return 1;
	/* centre du quart de cercle : distance au coin de l'arc (rayon r, en demi-pixels) */
	return (2 * cx + 1) * (2 * cx + 1) + (2 * cy + 1) * (2 * cy + 1) <= 4 * r * r;
}
static int el_inside(int x, int y, int w, int h) {
	long long a, b, c;
	if (w <= 0 || h <= 0 || x < 0 || y < 0 || x >= w || y >= h) return 0;
	a = (long long)(2 * x + 1 - w) * h; b = (long long)(2 * y + 1 - h) * w; c = (long long)w * h;
	return a * a + b * b <= c * c;
}
/* kind 0 = rect. arrondi, 1 = ellipse ; fill : plein ou contour (épaisseur fw) */
static void shape(uint8_t *buf, int x, int y, int sw, int sh, int r, int kind, int fill, int fw, uint16_t c) {
	int w, h, i, j;
	uint16_t *p = buf_info(buf, &w, &h);
	if (!p || sw <= 0 || sh <= 0) return;
	if (kind == 0) { if (r > sw / 2) r = sw / 2; if (r > sh / 2) r = sh / 2; }
	if (fw < 1) fw = 1;
	for (j = 0; j < sh; j++)
		for (i = 0; i < sw; i++) {
			int in = kind == 0 ? rr_inside(i, j, sw, sh, r) : el_inside(i, j, sw, sh);
			if (!in) continue;
			if (!fill) {
				int in2 = kind == 0 ? rr_inside(i - fw, j - fw, sw - 2 * fw, sh - 2 * fw, r > fw ? r - fw : 0)
				                    : el_inside(i - fw, j - fw, sw - 2 * fw, sh - 2 * fw);
				if (in2) continue;
			}
			put_px(p, w, h, x + i, y + j, c);
		}
}
static void vm_graphic_roundrect(uint8_t *b, int x, int y, int w, int h, int cw, unsigned short c) { MRE_TRACE("vm_graphic_roundrect"); shape(b, x, y, w, h, cw / 2, 0, 0, 1, c); }
static void vm_graphic_fill_roundrect(uint8_t *b, int x, int y, int w, int h, int cw, unsigned short c) { MRE_TRACE("vm_graphic_fill_roundrect"); shape(b, x, y, w, h, cw / 2, 0, 1, 1, c); }
static void vm_graphic_ellipse(uint8_t *b, int x, int y, int w, int h, unsigned short c) { MRE_TRACE("vm_graphic_ellipse"); shape(b, x, y, w, h, 0, 1, 0, 1, c); }
static void vm_graphic_fill_ellipse(uint8_t *b, int x, int y, int w, int h, unsigned short c) { MRE_TRACE("vm_graphic_fill_ellipse"); shape(b, x, y, w, h, 0, 1, 1, 1, c); }
static void vm_graphic_roundrect_ex(int hd, int x, int y, int w, int h, int fw) { MRE_TRACE("vm_graphic_roundrect_ex"); shape(layer_px(hd), x, y, w, h, fw, 0, 0, 1, R.pen565); }
static void vm_graphic_fill_roundrect_ex(int hd, int x, int y, int w, int h, int fw) { MRE_TRACE("vm_graphic_fill_roundrect_ex"); shape(layer_px(hd), x, y, w, h, fw, 0, 1, 1, R.pen565); }
static void vm_graphic_ellipse_ex(int hd, int x, int y, int w, int h) { MRE_TRACE("vm_graphic_ellipse_ex"); shape(layer_px(hd), x, y, w, h, 0, 1, 0, 1, R.pen565); }
static void vm_graphic_fill_ellipse_ex(int hd, int x, int y, int w, int h) { MRE_TRACE("vm_graphic_fill_ellipse_ex"); shape(layer_px(hd), x, y, w, h, 0, 1, 1, 1, R.pen565); }

typedef struct { int16_t x, y; } gpoint_t;
static void vm_graphic_polygon(int hd, const gpoint_t *pt, int n) { MRE_TRACE("vm_graphic_polygon");
	int i;
	uint8_t *b = layer_px(hd);
	if (!b || !pt || n < 2) return;
	for (i = 0; i < n; i++) vm_graphic_line(b, pt[i].x, pt[i].y, pt[i + 1 < n ? i + 1 : 0].x, pt[i + 1 < n ? i + 1 : 0].y, R.pen565);
}
/* remplissage par lignes (règle pair-impair) */
static void vm_graphic_fill_polygon(int hd, const gpoint_t *pt, int n) { MRE_TRACE("vm_graphic_fill_polygon");
	int w, h, y, i, ymin = 32767, ymax = -32768;
	uint16_t *p = buf_info(layer_px(hd), &w, &h);
	if (!p || !pt || n < 3 || n > 64) return;
	for (i = 0; i < n; i++) { if (pt[i].y < ymin) ymin = pt[i].y; if (pt[i].y > ymax) ymax = pt[i].y; }
	if (ymin < 0) ymin = 0;
	if (ymax >= h) ymax = h - 1;
	for (y = ymin; y <= ymax; y++) {
		int xs[64], k = 0, a, b2;
		for (i = 0; i < n; i++) {
			int x0 = pt[i].x, y0 = pt[i].y, x1 = pt[i + 1 < n ? i + 1 : 0].x, y1 = pt[i + 1 < n ? i + 1 : 0].y;
			if (y0 == y1 || y < (y0 < y1 ? y0 : y1) || y >= (y0 < y1 ? y1 : y0)) continue;
			xs[k++] = x0 + mre_sdiv((x1 - x0) * (y - y0), y1 - y0);
		}
		for (a = 1; a < k; a++) { int v = xs[a]; for (b2 = a - 1; b2 >= 0 && xs[b2] > v; b2--) xs[b2 + 1] = xs[b2]; xs[b2 + 1] = v; }
		for (a = 0; a + 1 < k; a += 2) { int x; for (x = xs[a]; x <= xs[a + 1]; x++) put_px(p, w, h, x, y, R.pen565); }
	}
	for (i = 0; i < n; i++) vm_graphic_line(layer_px(hd), pt[i].x, pt[i].y, pt[i + 1 < n ? i + 1 : 0].x, pt[i + 1 < n ? i + 1 : 0].y, R.pen565);
}

/* blt avec transparence partielle : alpha 0 (invisible) à 255 (opaque) ; la couleur de transparence reste ignorée */
static void vm_graphic_blt_ex(uint8_t *dst, int xd, int yd, uint8_t *src, int xs, int ys, int bw, int bh, int frame, int alpha) { MRE_TRACE("vm_graphic_blt_ex");
	(void)frame;
	if (alpha < 0) alpha = 0;
	if (alpha > 255) alpha = 255;
	blt_core(dst, xd, yd, src, xs, ys, bw, bh, alpha);
}
/* copie tout le canvas source vers (x,y) de la destination, tourné (sens horaire) ou retourné */
static void blit_xform(uint8_t *dst, int x0, int y0, uint8_t *src, int mode, int arg) {
	int dw, dh, sw, sh, ow, oh, ox, oy, lx = 0, ly = 0, hx, hy, ax = 0, bx = 1, cx = 0, ay = 0, by = 0, cy = 1, stepx, stepy, hastr;
	uint16_t *d = buf_info(dst, &dw, &dh), *s = buf_info(src, &sw, &sh), tc = 0, tc2 = 0;
	if (!d || !s) return;
	hastr = buf_trans(src, &tc, &tc2);
	/* image de sortie ox,oy -> source x = ax + bx*ox + cx*oy, y = ay + by*ox + cy*oy */
	ow = sw; oh = sh;
	if (mode == 0) {
		if (arg == 90) { ow = sh; oh = sw; bx = 0; cx = 1; ay = sh - 1; by = -1; cy = 0; }
		else if (arg == 180) { ax = sw - 1; bx = -1; ay = sh - 1; cy = -1; }
		else if (arg == 270) { ow = sh; oh = sw; ax = sw - 1; bx = 0; cx = -1; by = 1; cy = 0; }
	} else if (arg == 0) { ax = sw - 1; bx = -1; }	/* miroir X : droite-gauche */
	else { ay = sh - 1; cy = -1; }				/* miroir Y : haut-bas */
	stepx = by * sw + bx; stepy = cy * sw + cx;
	hx = dw - 1; hy = dh - 1;
	if (R.clip_on) { if (R.cx1 > lx) lx = R.cx1; if (R.cy1 > ly) ly = R.cy1; if (R.cx2 < hx) hx = R.cx2; if (R.cy2 < hy) hy = R.cy2; }
	for (oy = (ly - y0 > 0 ? ly - y0 : 0); oy < oh && y0 + oy <= hy; oy++) {
		int xa = lx - x0 > 0 ? lx - x0 : 0, xb = hx - x0 < ow - 1 ? hx - x0 : ow - 1;
		const uint16_t *sp;
		uint16_t *dp;
		if (xa > xb) break;
		sp = s + (ay * sw + ax) + xa * stepx + oy * stepy;
		dp = d + (size_t)(y0 + oy) * dw + x0 + xa;
		for (ox = xa; ox <= xb; ox++, sp += stepx, dp++) {
			uint16_t c = *sp;
			if (hastr && (c == tc || c == tc2)) continue;
			*dp = c;
		}
	}
}
static void vm_graphic_rotate(uint8_t *buf, int x, int y, uint8_t *src, int frame, int degrees) { MRE_TRACE("vm_graphic_rotate"); (void)frame; blit_xform(buf, x, y, src, 0, degrees); }
static void vm_graphic_mirror(uint8_t *buf, int x, int y, uint8_t *src, int frame, int dir) { MRE_TRACE("vm_graphic_mirror"); (void)frame; blit_xform(buf, x, y, src, 1, dir); }

/* petites fonctions qui complètent le SDK (sans effet visuel supplémentaire) */
static int vm_graphic_flush_layer_non_block(int *handles, int count) { MRE_TRACE("vm_graphic_flush_layer_non_block"); return vm_graphic_flush_layer(handles, count); }
static int vm_graphic_flush_layer_non_block_ex(int *handles, int count, int x1, int y1, int x2, int y2) { MRE_TRACE("vm_graphic_flush_layer_non_block_ex"); return vm_graphic_flush_layer_ex(handles, count, x1, y1, x2, y2); }
static int vm_graphic_get_layer_count(void) { MRE_TRACE("vm_graphic_get_layer_count"); { int i, n = 0; for (i = 0; i < R.nlayers; i++) if (R.layers[i].px) n++; return n; } }
static int vm_graphic_get_layer_buffer_size(int handle) { MRE_TRACE("vm_graphic_get_layer_buffer_size"); return handle >= 0 && handle < R.nlayers ? R.sw * R.sh * 2 : -1; }
static int vm_graphic_get_string_baseline(const uint16_t *s) { MRE_TRACE("vm_graphic_get_string_baseline"); (void)s; return 13; }
static int vm_graphic_textout_by_baseline(uint8_t *buf, int x, int y, const uint16_t *s, int length, unsigned short color, int baseline) { MRE_TRACE("vm_graphic_textout_by_baseline");
	vm_graphic_textout_impl(buf, x, y - (baseline > 0 ? 16 - baseline : 0), s, length, color);
	return 0;
}
static int vm_graphic_textout_to_layer_by_baseline(int hd, int x, int y, const uint16_t *s, int length, int baseline) { MRE_TRACE("vm_graphic_textout_to_layer_by_baseline");
	uint8_t *b = layer_px(hd);
	if (!b) return -1;
	return vm_graphic_textout_by_baseline(b, x, y, s, length, R.pen565, baseline);
}
static int vm_graphic_measure_character(uint16_t c, int *w, int *h) { MRE_TRACE("vm_graphic_measure_character"); (void)c; if (w) *w = 8; if (h) *h = 16; return 0; }
static int vm_graphic_layer_set_trans_color(int hd, int trans) { MRE_TRACE("vm_graphic_layer_set_trans_color");
	uint8_t *px, *hdr;
	if (hd < 0 || hd >= R.nlayers || !(hdr = canvas_hdr(R.layers[hd].px, &px))) return -1;
	prop_set_trans(hdr + 12, trans);
	return 0;
}

/* Registre des canvas : une poignée n'est acceptée que si elle y figure (une valeur d'erreur comme -8, ou un entier au hasard, n'est jamais
 * lue comme une adresse : avant, vm_graphic_get_canvas_buffer(-8) lisait l'adresse 0xFFFFFFF8 et figeait le téléphone).
 * Sur la puce (32 bits) la poignée est l'adresse du canvas ; sur PC (pointeurs de 64 bits) c'est l'indice + 1. */
#define MAX_CANVAS 4096
static uint8_t *canv_tab[MAX_CANVAS];
#ifndef MRE_HOST_TEST
/* index de hachage adresse -> emplacement (sondage linéaire, 0 = vide, -1 = supprimé) : les poignées sont des adresses et h_to_ptr est appelé très souvent */
#define CH_CAP 16384
static int canv_hash[CH_CAP], canv_tomb, canv_next, canv_count;
static unsigned ch_slot(uint32_t addr) { return (addr >> 3) * 2654435761u >> 18 & (CH_CAP - 1); }
static void ch_add(int slot) {
	unsigned k = ch_slot((uint32_t)(uintptr_t)canv_tab[slot]);
	while (canv_hash[k] > 0) k = (k + 1) & (CH_CAP - 1);
	if (canv_hash[k] < 0) canv_tomb--;
	canv_hash[k] = slot + 1;
}
static int ch_find(uint32_t addr) {	/* emplacement ou -1 */
	unsigned k = ch_slot(addr);
	int n;
	for (n = 0; n < CH_CAP && canv_hash[k] != 0; n++, k = (k + 1) & (CH_CAP - 1))
		if (canv_hash[k] > 0 && canv_tab[canv_hash[k] - 1] && (uint32_t)(uintptr_t)canv_tab[canv_hash[k] - 1] == addr) return canv_hash[k] - 1;
	return -1;
}
static void ch_rebuild(void) {
	int i;
	memset(canv_hash, 0, sizeof(canv_hash)); canv_tomb = 0;
	for (i = 0; i < MAX_CANVAS; i++) if (canv_tab[i]) ch_add(i);
}
#endif
static int h_to_handle(uint8_t *m) {
	int i, n;
#ifdef MRE_HOST_TEST
	for (i = 0; i < MAX_CANVAS; i++)
		if (!canv_tab[i]) { canv_tab[i] = m; return i + 1; }
	return 0;
#else
	if (canv_tomb > CH_CAP / 4) ch_rebuild();
	for (n = 0; n < MAX_CANVAS; n++) {
		i = (canv_next + n) % MAX_CANVAS;
		if (!canv_tab[i]) { canv_tab[i] = m; canv_next = i + 1; canv_count++; ch_add(i); return (int)(uintptr_t)m; }
	}
	return 0;
#endif
}
static uint8_t *h_to_ptr(int h) {
#ifdef MRE_HOST_TEST
	return h >= 1 && h <= MAX_CANVAS ? canv_tab[h - 1] : NULL;
#else
	int i;
	if (h == 0) return NULL;
	i = ch_find((uint32_t)h);
	return i >= 0 ? canv_tab[i] : NULL;
#endif
}
static void h_drop(int h) {
#ifdef MRE_HOST_TEST
	if (h >= 1 && h <= MAX_CANVAS) canv_tab[h - 1] = NULL;
#else
	int i = ch_find((uint32_t)h);
	if (i >= 0) {
		unsigned k = ch_slot((uint32_t)h);
		while (canv_hash[k] != i + 1) k = (k + 1) & (CH_CAP - 1);
		canv_hash[k] = -1; canv_tomb++; canv_tab[i] = NULL; canv_count--;
		if (i < canv_next) canv_next = i;
	}
#endif
}
/* Les canvas (images décodées, sprites) sont alloués en mémoire de l'hôte d'abord : ils ne consomment plus le tas de l'appli (malloc FAIL de
 * Gameloft). Repli sur le tas de l'appli si l'hôte manque de mémoire. */
static uint8_t *canvas_alloc(size_t n) {
	uint8_t *m = (uint8_t *)malloc(n);
	return m ? m : (uint8_t *)vm_malloc((int)n);
}
static void canvas_free(uint8_t *m) { if (!m) return; if (in_heap(m)) h_free(m); else free(m); }
/* ---------- API : canvas (SDK : poignée = adresse du canvas alloué dans le tas de l'appli, 0 = échec) ---------- */

static int vm_graphic_create_canvas_cf(int cf, int w, int h) { MRE_TRACE("vm_graphic_create_canvas_cf");
	uint8_t *m;
	size_t px;
	static int nlog;
	cf &= 255;
	if (cf > 3 || w <= 0 || h <= 0 || w > 2048 || h > 2048) return 0;
	px = (size_t)w * h * cf_bpp[cf];		/* l'appli écrit w*h*bpp octets : un tampon 16 bits la ferait déborder */
	m = canvas_alloc(CANVAS_HDR + px);
	if (!m) { mre_log_hex("canvas no mem ", (uint32_t)px); return 0; }
	canvas_header(m, w, h, -1);
	m[11] = (uint8_t)cf;
	memset(m + CANVAS_HDR, 0, px);
	{ int hd = h_to_handle(m);
	  if (!hd) { { char tb_[44]; snprintf(tb_, sizeof(tb_), "canvas table full (%d)", MAX_CANVAS); mre_log(tb_); } canvas_free(m); }
	  if (nlog < 8) { char b[44]; snprintf(b, sizeof(b), "cc cf=%d %dx%d -> %08X", cf, w, h, (unsigned)hd); mre_log(b); nlog++; }
	  return hd; }
}
static int vm_graphic_create_canvas(int w, int h) { MRE_TRACE("vm_graphic_create_canvas"); return vm_graphic_create_canvas_cf(0, w, h); }
static void vm_graphic_release_canvas(int hcanvas) { MRE_TRACE("vm_graphic_release_canvas");
	uint8_t *m = h_to_ptr(hcanvas);
	if (m && !memcmp(m, "MTKCANVAS", 9)) { canvas_free(m); h_drop(hcanvas); }
}
/* MREmu : renvoie la poignée elle-même (début du canvas). Testé : renvoyer l'adresse des pixels (comme le texte du SDK) fait
 * corrompre le tas de Gameloft (« malloc FAIL »). blt/get_pixel/... acceptent les deux formes. */
static uint8_t *vm_graphic_get_canvas_buffer(int hcanvas) { MRE_TRACE("vm_graphic_get_canvas_buffer");
	uint8_t *m = h_to_ptr(hcanvas);
	return m && !memcmp(m, "MTKCANVAS", 9) ? m : NULL;
}
static int vm_graphic_get_canvas_buffer_size(int hcanvas) { MRE_TRACE("vm_graphic_get_canvas_buffer_size");
	uint8_t *px, *m = canvas_hdr(h_to_ptr(hcanvas), &px);
	int w, h;
	if (!m) return -1;
	w = m[12 + P_W] | (m[12 + P_W + 1] << 8); h = m[12 + P_H] | (m[12 + P_H + 1] << 8);
	return CANVAS_HDR + w * h * cf_bpp[m[11] & 3];
}
static uint8_t *vm_graphic_get_img_buffer(int hcanvas, int frame) { MRE_TRACE("vm_graphic_get_img_buffer");
	uint8_t *px, *hdr = canvas_hdr(h_to_ptr(hcanvas), &px);
	return hdr ? px : NULL;	/* une seule image par canvas : l'index de frame (0 ou 1, 1 dans le SDK) est ignoré comme dans MREmu */
}
static int vm_graphic_canvas_set_trans_color(int hcanvas, int trans) { MRE_TRACE("vm_graphic_canvas_set_trans_color");
	uint8_t *px, *hdr = canvas_hdr(h_to_ptr(hcanvas), &px), *p;
	if (!hdr) return -1;
	p = hdr + 12;
	{ static int nlog; if (nlog < 8) { char b[44]; snprintf(b, sizeof(b), "trc h=%08X %04X", (unsigned)hcanvas, (unsigned)trans & 0xFFFF); mre_log(b); nlog++; } }
	if (trans == -1) p[0] = 0;		/* VM_NO_TRANS_COLOR */
	else prop_set_trans(p, trans);
	return 0;
}

/* ---------- API : images (PNG / GIF / BMP ; pas de JPEG) ---------- */

static int canvas_from_pixels(int w, int h, const uint16_t *px, int has_trans) {
	uint8_t *m = canvas_alloc((size_t)CANVAS_HDR + (size_t)w * h * 2);
	int hd;
	if (!m) return 0;
	canvas_header(m, w, h, -1);
	memcpy(m + CANVAS_HDR, px, (size_t)w * h * 2);
	hd = h_to_handle(m);
	if (!hd) { { char tb_[44]; snprintf(tb_, sizeof(tb_), "canvas table full (%d)", MAX_CANVAS); mre_log(tb_); } canvas_free(m); return 0; }
	if (has_trans) { vm_graphic_canvas_set_trans_color(hd, (int)MRE_IMG_TRANS); m[12 + P_TI] = 1; }
	return hd;
}
/* Décodage impossible (format propriétaire, ex. « .png » Gameloft de Nokia 225 qui commencent par 34 01) : un code d'erreur fait planter ces jeux (NULL+6).
 * On renvoie donc une petite image VIDE (16x16 transparente) au bon format, et on le dit une fois dans le journal. */
static int blank_canvas(int cf) {
	int hd;
	size_t px = (size_t)16 * 16 * cf_bpp[cf & 3];
	uint8_t *m = canvas_alloc((size_t)CANVAS_HDR + px);
	if (!m) return 0;
	canvas_header(m, 16, 16, -1);
	m[11] = (uint8_t)(cf & 3);
	memset(m + CANVAS_HDR, 0, px);
	hd = h_to_handle(m);
	if (!hd) { canvas_free(m); return 0; }
	if ((cf & 3) == 0) { uint16_t *q = (uint16_t *)(m + CANVAS_HDR); int i; for (i = 0; i < 256; i++) q[i] = (uint16_t)MRE_IMG_TRANS; vm_graphic_canvas_set_trans_color(hd, (int)MRE_IMG_TRANS); m[12 + P_TI] = 1; }
	return hd;
}
/* VM_GDI_RESULT : -8 = format non géré (JPEG...), -7 = plus de mémoire */
static int vm_graphic_load_image(uint8_t *img, int len) { MRE_TRACE("vm_graphic_load_image");
	int w, h, tr, hd;
	uint16_t *px = NULL;
	if (mre_img_decode_t(img, len, &w, &h, &px, &tr) < 0) {
		char b[44];
		snprintf(b, sizeof(b), "img fail %02X%02X%02X%02X n=%d", len > 3 ? img[0] : 0, len > 3 ? img[1] : 0, len > 3 ? img[2] : 0, len > 3 ? img[3] : 0, len);
		mre_log(b);
		hd = blank_canvas(0);
		return hd ? hd : -8;
	}
	hd = canvas_from_pixels(w, h, px, tr);
	free(px);
	{ static int nlog; if (nlog < 6) { char b[44]; snprintf(b, sizeof(b), "img %dx%d n=%d h=%08X", w, h, len, (unsigned)hd); mre_log(b); nlog++; } }
	if (!hd) mre_log_hex("img no heap ", (uint32_t)(w * h * 2));
	return hd ? hd : -7;
}
/* cf est un VMUINT8 : on masque. 24 bits = B,G,R ; 32 bits = B,G,R,A (alpha 0 pour les pixels transparents) ; PARGB = prémultiplié. */
static int vm_graphic_load_image_cf(int cf, uint8_t *img, int len) { MRE_TRACE("vm_graphic_load_image_cf");
	int w, h, tr, hd, i;
	uint16_t *px = NULL;
	uint8_t *m, *o;
	static int nlog;
	cf &= 255;
	if (cf == 0 || cf > 3) return vm_graphic_load_image(img, len);
	if (mre_img_decode_t(img, len, &w, &h, &px, &tr) < 0) {
		char b[44];
		snprintf(b, sizeof(b), "imgcf fail %02X%02X%02X%02X n=%d", len > 3 ? img[0] : 0, len > 3 ? img[1] : 0, len > 3 ? img[2] : 0, len > 3 ? img[3] : 0, len);
		mre_log(b);
		hd = blank_canvas(cf);
		return hd ? hd : -8;
	}
	m = canvas_alloc((size_t)CANVAS_HDR + (size_t)w * h * cf_bpp[cf]);
	if (!m) { free(px); mre_log_hex("img no mem ", (uint32_t)(w * h * cf_bpp[cf])); return -7; }
	canvas_header(m, w, h, -1);
	m[11] = (uint8_t)cf;
	o = m + CANVAS_HDR;
	for (i = 0; i < w * h; i++, o += cf_bpp[cf]) {
		uint16_t c = px[i];
		int r = (c >> 11) << 3, g = ((c >> 5) & 63) << 2, b = (c & 31) << 3, a = (tr && c == (uint16_t)MRE_IMG_TRANS) ? 0 : 255;
		r |= r >> 5; g |= g >> 6; b |= b >> 5;
		if (cf == 3 && a == 0) r = g = b = 0;
		o[0] = (uint8_t)b; o[1] = (uint8_t)g; o[2] = (uint8_t)r;
		if (cf != 1) o[3] = (uint8_t)a;
	}
	free(px);
	hd = h_to_handle(m);
	if (!hd) { { char tb_[44]; snprintf(tb_, sizeof(tb_), "canvas table full (%d)", MAX_CANVAS); mre_log(tb_); } canvas_free(m); return -7; }
	if (nlog < 4) { char b[44]; snprintf(b, sizeof(b), "img_cf cf=%d %dx%d", cf, w, h); mre_log(b); nlog++; }
	return hd;
}
/* renvoie les propriétés de l'image (struct frame_prop) : c'est le bloc de propriétés de l'en-tête du canvas */
static uint8_t *vm_graphic_get_img_property(int hcanvas, int frame) { MRE_TRACE("vm_graphic_get_img_property");
	uint8_t *px, *hdr = canvas_hdr(h_to_ptr(hcanvas), &px);	/* frame : VMUINT8 -> l'appli ADS peut laisser des bits hauts non nuls */
	static int nlog;
	if (nlog < 6) { char b[44]; int w = 0, h = 0; if (hdr) buf_info(hdr, &w, &h); snprintf(b, sizeof(b), "prop h=%08X %dx%d f%d", (unsigned)hcanvas, w, h, frame); mre_log(b); nlog++; }
	return hdr ? hdr + 12 : NULL;	/* Gameloft demande la frame 1 : renvoyer NULL ici faisait figer le jeu sur l'écran de chargement */
}
static int vm_graphic_get_frame_number(int hcanvas) { MRE_TRACE("vm_graphic_get_frame_number"); uint8_t *px; return canvas_hdr(h_to_ptr(hcanvas), &px) ? 1 : 0; }
static int vm_graphic_get_img_property_ex(const uint8_t *img, int len, int *prop) { MRE_TRACE("vm_graphic_get_img_property_ex");
	int w, h;
	if (!prop || mre_img_info(img, len, &w, &h) < 0) return -8;
	prop[0] = w; prop[1] = h;
	return 0;
}

/* ---------- ancienne API graphique (tampon d'écran unique) : une couche plein écran créée à la demande ---------- */
static int old_layer_get(void) {
	if (!R.old_layer) {
		int hd = vm_graphic_create_layer(0, 0, R.sw, R.sh, -1);
		if (hd < 0) return -1;
		R.old_layer = hd + 1;
	}
	return R.old_layer - 1;
}
static uint8_t *vm_graphic_get_buffer(void) { MRE_TRACE("vm_graphic_get_buffer"); int hd = old_layer_get(); return hd < 0 ? NULL : layer_px(hd); }
static void vm_graphic_flush_buffer(void) { MRE_TRACE("vm_graphic_flush_buffer"); int hd = R.old_layer - 1; if (R.old_layer) vm_graphic_flush_layer(&hd, 1); }
static void vm_initialize_screen_buffer(void) { MRE_TRACE("vm_initialize_screen_buffer"); (void)old_layer_get(); }
static void vm_graphic_lock(void) { MRE_TRACE("vm_graphic_lock"); (void)old_layer_get(); }
static void vm_graphic_unlock(void) { MRE_TRACE("vm_graphic_unlock"); vm_graphic_flush_buffer(); }
/* tas de l'appli : global et « non caché » = même tas */
static void *vm_global_malloc(unsigned size) { MRE_TRACE("vm_global_malloc"); return vm_malloc((int)size); }
static void vm_global_free(void *p) { MRE_TRACE("vm_global_free"); vm_free(p); }
static void *vm_malloc_nc(int size) { MRE_TRACE("vm_malloc_nc"); return vm_malloc(size); }


/* ---------- anciennes fonctions « vm_dd_* » (SDK 2.x, jeux ADS comme Rambo) : mêmes effets que vm_graphic_* ---------- */
static void vm_dd_initialize_clip_rect(void) { MRE_TRACE("vm_dd_initialize_clip_rect"); R.clip_on = 0; }
static void vm_dd_reset_clip(void) { MRE_TRACE("vm_dd_reset_clip"); R.clip_on = 0; }
static void vm_dd_set_clip(int x, int y, int w, int h) { MRE_TRACE("vm_dd_set_clip"); R.clip_on = 1; R.cx1 = x; R.cy1 = y; R.cx2 = x + w - 1; R.cy2 = y + h - 1; }
static void vm_dd_clean(uint8_t *buf, unsigned short color) { MRE_TRACE("vm_dd_clean"); vm_graphic_fill_rect(buf, 0, 0, R.sw, R.sh, color, color); }
static void vm_dd_copy(uint8_t *buf, int xd, int yd, uint8_t *src, int xs, int ys, int w, int h, int frame, int dir) {
	MRE_TRACE("vm_dd_copy");
	(void)dir; (void)frame;		/* direction (miroir/rotation) non gérée : copie simple */
	vm_graphic_blt(buf, xd, yd, src, xs, ys, w, h, 1);
}
static uint8_t *vm_dd_load_image(uint8_t *img, int len) { MRE_TRACE("vm_dd_load_image"); int h = vm_graphic_load_image(img, len); return h > 0 ? (uint8_t *)(uintptr_t)h : NULL; }
static uint8_t *vm_dd_get_img_property(uint8_t *img, uint8_t frame) { MRE_TRACE("vm_dd_get_img_property"); return vm_graphic_get_img_property((int)(uintptr_t)img, frame); }
static int vm_dd_get_frame_number(uint8_t *img) { MRE_TRACE("vm_dd_get_frame_number"); return vm_graphic_get_frame_number((int)(uintptr_t)img); }
static void vm_dd_active_layer(int handle) { MRE_TRACE("vm_dd_active_layer"); vm_graphic_active_layer(handle); }
/* « flood » : l'image est répétée (pavage) sur tout l'écran à partir de (x, y) */
static void vm_dd_img_flood(uint8_t *buf, int xd, int yd, uint8_t *src, int w, int h, int frame) {
	int x, y, x0, y0;
	MRE_TRACE("vm_dd_img_flood");
	(void)frame;
	if (w <= 0 || h <= 0) return;
	x0 = xd - ((xd + w - 1) / w) * w; y0 = yd - ((yd + h - 1) / h) * h;
	for (y = y0; y < R.sh; y += h) for (x = x0; x < R.sw; x += w) vm_graphic_blt(buf, x, y, src, 0, 0, w, h, 1);
}
static void vm_dd_flood_4_regional(uint8_t *buf, int xd, int yd, uint8_t *src, int w, int h, int frame) { MRE_TRACE("vm_dd_flood_4_regional"); vm_dd_img_flood(buf, xd, yd, src, w, h, frame); }
static void vm_dd_blt_all_cutting_frames(uint8_t *buf, uint8_t *src, int xn, int yn, int w, int h) {
	int i, j;
	MRE_TRACE("vm_dd_blt_all_cutting_frames");
	for (j = 0; j < yn; j++) for (i = 0; i < xn; i++) vm_graphic_blt(buf, i * w, j * h, src, i * w, j * h, w, h, 1);
}

/* ---------- résolution des noms ---------- */


static int stub_zero(void) { return 0; }
static int stub_minus1(void) { return -1; }

typedef mre_api_t api_t;
#define A(n) { #n, (void *)n }
static const api_t api_table[] = {
	A(vm_dd_initialize_clip_rect), A(vm_dd_reset_clip), A(vm_dd_set_clip), A(vm_dd_clean), A(vm_dd_copy), A(vm_dd_load_image), A(vm_dd_get_img_property),
	A(vm_dd_get_frame_number), A(vm_dd_active_layer), A(vm_dd_img_flood), A(vm_dd_flood_4_regional), A(vm_dd_blt_all_cutting_frames),
	A(vm_malloc), A(vm_calloc), A(vm_realloc), A(vm_free), A(vm_get_tick_count),
	A(vm_reg_sysevt_callback), A(vm_reg_keyboard_callback), A(vm_reg_pen_callback),
	A(vm_create_timer), A(vm_delete_timer), { "vm_create_timer_ex", (void *)vm_create_timer }, { "vm_delete_timer_ex", (void *)vm_delete_timer },
	A(vm_exit_app), A(vm_get_mre_total_mem_size), A(vm_get_time), A(vm_get_curr_utc),
	{ "srand", (void *)mre_srand }, { "rand", (void *)mre_rand },
	A(vm_wstrlen), A(vm_wstrcpy), A(vm_wstrcat), A(vm_wstrncpy), A(vm_wstrcmp),
	A(vm_graphic_get_screen_width), A(vm_graphic_get_screen_height), A(vm_graphic_get_bits_per_pixel),
	A(vm_graphic_create_layer), A(vm_graphic_create_layer_ex), A(vm_graphic_delete_layer), A(vm_graphic_active_layer),
	A(vm_graphic_get_layer_buffer), A(vm_graphic_clear_layer_bg), A(vm_graphic_translate_layer),
	A(vm_graphic_set_clip), A(vm_graphic_reset_clip), A(vm_graphic_setcolor),
	A(vm_graphic_set_pixel), A(vm_graphic_get_pixel), A(vm_graphic_fill_rect), A(vm_graphic_rect), A(vm_graphic_line),
	A(vm_graphic_set_pixel_ex), A(vm_graphic_line_ex), A(vm_graphic_rect_ex), A(vm_graphic_fill_rect_ex),
	A(vm_graphic_textout), A(vm_graphic_textout_to_layer), A(vm_graphic_blt), A(vm_graphic_get_character_height), A(vm_graphic_get_character_width),
	A(vm_graphic_get_string_width), A(vm_graphic_get_string_height),
	A(vm_graphic_draw_image_from_file), A(vm_graphic_draw_resized_image_from_memory), A(vm_graphic_draw_resized_image_from_file),
	A(vm_graphic_set_font), A(vm_font_set_font_style), A(vm_graphic_is_r2l_state), A(vm_graphic_is_use_vector_font),
	A(vm_graphic_get_char_baseline_alllang), A(vm_graphic_get_char_num_in_width),
	A(vm_malloc_topmost), A(vm_realloc_topmost), A(vm_global_get_max_alloc_size),
	A(vm_graphic_load_image), A(vm_graphic_load_image_cf), A(vm_graphic_get_img_property), A(vm_graphic_get_frame_number),
	A(vm_graphic_get_img_property_ex), A(vm_graphic_draw_image_from_memory),
	A(vm_graphic_get_buffer), A(vm_graphic_flush_buffer), A(vm_initialize_screen_buffer), A(vm_graphic_lock), A(vm_graphic_unlock),
	A(vm_global_malloc), A(vm_global_free), A(vm_malloc_nc),
	A(vm_graphic_roundrect), A(vm_graphic_fill_roundrect), A(vm_graphic_ellipse), A(vm_graphic_fill_ellipse),
	A(vm_graphic_roundrect_ex), A(vm_graphic_fill_roundrect_ex), A(vm_graphic_ellipse_ex), A(vm_graphic_fill_ellipse_ex),
	A(vm_graphic_polygon), A(vm_graphic_fill_polygon), A(vm_graphic_blt_ex), A(vm_graphic_rotate), A(vm_graphic_mirror),
	A(vm_graphic_flush_layer_non_block), A(vm_graphic_flush_layer_non_block_ex), A(vm_graphic_get_layer_count), A(vm_graphic_get_layer_buffer_size),
	A(vm_graphic_get_string_baseline), A(vm_graphic_textout_by_baseline), A(vm_graphic_textout_to_layer_by_baseline),
	A(vm_graphic_measure_character), A(vm_graphic_layer_set_trans_color),
	A(vm_graphic_create_canvas), A(vm_graphic_create_canvas_cf), A(vm_graphic_release_canvas), A(vm_graphic_get_canvas_buffer),
	A(vm_graphic_get_canvas_buffer_size), A(vm_graphic_get_img_buffer), A(vm_graphic_canvas_set_trans_color),
	A(vm_graphic_flush_layer), A(vm_graphic_flush_layer_ex), A(vm_graphic_flush_screen),
};

/* fonction que l'appli appelle pour obtenir les autres */
static void *mre_get_sym_entry(const char *name) {
	size_t i;
	if (!name) return NULL;
	for (i = 0; i < sizeof(api_table) / sizeof(api_table[0]); i++)
		if (!strcmp(name, api_table[i].name)) return api_table[i].fn;
	for (i = 0; i < (size_t)mrefs_table_n; i++)
		if (!strcmp(name, mrefs_table[i].name)) return mrefs_table[i].fn;
	for (i = 0; i < (size_t)mreext_table_n; i++)
		if (!strcmp(name, mreext_table[i].name)) return mreext_table[i].fn;
	mre_log_str("? ", name);		/* fonction pas encore faite : visible à l'écran */
	return (!strncmp(name, "vm_file_", 8) || !strncmp(name, "vm_find_", 8)) ? (void *)stub_minus1 : (void *)stub_zero;
}

/* ---------- cycle de vie ---------- */

void mre_init(int sw, int sh, const mre_hooks_t *hooks) {
	memset(&R, 0, sizeof(R));
	R.sw = sw;
	R.sh = sh;
	R.hooks = *hooks;
	R.screen = (uint16_t *)malloc((size_t)sw * sh * 2);
	R.rng = 1;
	R.cache_sync = default_cache_sync;
}

static void free_layers(void) {
	int i;
	for (i = 0; i < MAX_CANVAS; i++) if (canv_tab[i]) { canvas_free(canv_tab[i]); canv_tab[i] = NULL; }
	for (i = 0; i < R.nlayers; i++) if (R.layers[i].px && R.layers[i].own) free(R.layers[i].mem);
	memset(R.layers, 0, sizeof(R.layers));
	R.nlayers = 0;
}

void mre_shutdown(void) {
	mre_audio_shutdown();
	if (R.running && R.cb_sys) {
		R.running = 0;
		guest(R.cb_sys, MRE_MSG_QUIT, 0, 0);
	}
	mrefs_shutdown();
	free_layers();
	memset(canv_tab, 0, sizeof(canv_tab));
#ifndef MRE_HOST_TEST
	memset(canv_hash, 0, sizeof(canv_hash)); canv_tomb = 0; canv_next = 0; canv_count = 0;
#endif
	free(R.screen);
	free(R.stack_mem);
	if (R.region_raw) free(R.region_raw);
	R.screen = NULL; R.stack_mem = NULL; R.region_raw = NULL;
	R.running = 0;
}

vxp_t *mre_get_current_vxp(void) {
	return R.vxp;
}

static int start_common(void) {
	R.stack_mem = (uint8_t *)malloc(STACK_SIZE + 16);
	if (!R.stack_mem) { mre_log("No memory for stack"); return -1; }
	R.stack_top = (uint32_t)(uintptr_t)(((uintptr_t)R.stack_mem + STACK_SIZE) & ~(uintptr_t)7);
	return 0;
}

int mre_start_vxp(vxp_t *v) {
	uint32_t *args, *sp;
	void *entry;
	R.vxp = v;
	R.region = v->region;
	R.region_size = v->region_size;
	R.ads = v->is_ads;
	heap_init(v->region + v->reserved, v->region + v->region_size);
	if (start_common()) return -1;
	R.sb = v->is_ads ? (uint32_t)(uintptr_t)(v->region + v->data_base_off) : 0;
	entry = (void *)(v->region + (v->entry_off & ~1u) + (v->entry_off & 1u));
	if (R.cache_sync) { mre_log("Syncing caches"); mre_sync_caches(); }
	mre_log_hex("Entry at ", (uint32_t)(uintptr_t)entry);
	if (v->is_ads) {
		/* même convention que MREmu : 5 mots sous r9 (pile, vm_get_sym_entry, tas, fin du tas, taille de pile) */
		args = (uint32_t *)(void *)(v->region + v->data_base_off - 0x80);
		sp = (uint32_t *)(uintptr_t)(R.stack_top - 8);
		sp[0] = 0;
		sp[1] = (uint32_t)(uintptr_t)mre_idle_addr();
		args[0] = (uint32_t)(uintptr_t)sp;
		args[1] = (uint32_t)(uintptr_t)mre_get_sym_entry;
		args[2] = (uint32_t)(uintptr_t)(v->region + v->heap_base_off);
		args[3] = (uint32_t)(uintptr_t)(v->region + v->heap_limit_off);
		args[4] = v->stack_size;
		mre_log("ADS start...");
		R.depth++;
		mre_call(entry, R.sb, (uint32_t)(uintptr_t)sp, 0, 0, 0, 0);
		R.depth--;
	} else {
		mre_log("GCC start...");
		R.depth++;
		mre_call(entry, 0, R.stack_top, (uint32_t)(uintptr_t)mre_get_sym_entry, 0, 0, 0);
		R.depth--;
	}
	mre_log("Entry returned");
	R.running = 1;
	guest(R.cb_sys, MRE_MSG_CREATE, 0, 0);
	R.paint_pending = 1;
	return 0;
}

int mre_start_entry(void *entry, size_t region_size) {
	R.region_size = region_size;
	R.region_raw = (uint8_t *)malloc(region_size);
	if (!R.region_raw) return -1;
	R.region = R.region_raw;
	heap_init(R.region, R.region + region_size);
	if (start_common()) return -1;
	R.depth++;
	((void (*)(void *))entry)((void *)mre_get_sym_entry);		/* PC : entrée de type GCC, pointeurs de la taille du PC */
	R.depth--;
	R.running = 1;
	guest(R.cb_sys, MRE_MSG_CREATE, 0, 0);
	R.paint_pending = 1;
	return 0;
}

void mre_request_exit(void) { R.exit_req = 1; }
int mre_running(void) { return R.running && !R.exit_req; }

void mre_poll(void) {
	int i;
	mre_ncalls = 0;
	if (R.dirty) do_present();
	uint32_t now = R.hooks.ticks();
	mre_audio_pump();
	if (!R.running) return;
	{	/* fins de lecture : cb(événement) dans l'appli */
		void *acb; int a0, a1;
		while (mre_audio_next_event(&acb, &a0, &a1) && !R.exit_req) guest(acb, (uint32_t)a0, (uint32_t)a1, 0);
	}
	mreext_poll();
	if (R.paint_pending) {
		R.paint_pending = 0;
		guest(R.cb_sys, MRE_MSG_PAINT, 0, 0);
	}
	for (i = 0; i < MAX_TIMERS && !R.exit_req; i++) {
		timer_t_ *t = &R.timers[i];
		if (t->active && (int32_t)(now - t->last) >= (int32_t)t->interval) {
			t->last = now;
			guest(t->cb, (uint32_t)(i + 1), 0, 0);
		}
	}
}

void mre_key(int event, int vmkey) {
	if (R.running && R.cb_key) guest(R.cb_key, (uint32_t)event, (uint32_t)vmkey, 0);
}
