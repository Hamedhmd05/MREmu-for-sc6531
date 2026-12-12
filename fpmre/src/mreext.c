/* mreext.c - fonctions du SDK MRE ajoutées après coup : formatage (vm_sprintf !), chaînes, sélecteurs de fichiers, informations système,
 * tableaux dynamiques, ressources. Chaque fonction suit le prototype du SDK officiel (tools/check_sdk_api.py le vérifie).
 * Les fonctions qui ont besoin de l'état interne (couches, canvas) sont dans mrert.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include "mre.h"

#define MAXPATH 260

/* ---------- formatage ---------- */

/* les applis GCC/RVCT du SDK redirigent sprintf / sscanf vers ces fonctions : sans elles le texte formaté (« step: 12 ») restait vide */
static int vm_sprintf(char *buf, const char *fmt, ...) { MRE_TRACE("vm_sprintf");
	va_list a;
	int n;
	if (!buf || !fmt) return -1;
	va_start(a, fmt);
	n = vsnprintf(buf, 2048, fmt, a);
	va_end(a);
	return n;
}

/* vm_wsprintf / vm_vwsprintf : format en UCS-2 ; %s attend une chaîne UCS-2, %d %u %x %X %c %o ont leur sens habituel (drapeaux, largeur, précision acceptés) */
static int wfmt(uint16_t *out, int size, const uint16_t *fmt, va_list ap) {
	int o = 0, max = size > 0 ? size - 1 : 0;
	if (!out || !fmt || size <= 0) return -1;
	while (*fmt && o < max) {
		char spec[16], tmp[48];
		int k = 0, width = 0, prec = -1, longmod = 0, i;
		if (*fmt != '%') { out[o++] = *fmt++; continue; }
		fmt++;
		if (*fmt == '%') { out[o++] = '%'; fmt++; continue; }
		spec[k++] = '%';
		while ((*fmt == '-' || *fmt == '+' || *fmt == ' ' || *fmt == '0' || *fmt == '#') && k < 6) spec[k++] = (char)*fmt++;
		while (*fmt >= '0' && *fmt <= '9') { width = width * 10 + (*fmt - '0'); if (k < 10) spec[k++] = (char)*fmt; fmt++; }
		if (*fmt == '.') { fmt++; prec = 0; while (*fmt >= '0' && *fmt <= '9') prec = prec * 10 + (*fmt++ - '0'); }
		while (*fmt == 'l' || *fmt == 'h') { longmod = 1; fmt++; }
		(void)longmod;
		if (*fmt == 's' || *fmt == 'S') {
			const uint16_t *s = va_arg(ap, const uint16_t *);
			int n = 0, pad;
			if (!s) s = (const uint16_t *)(const void *)L"";
			while (s[n] && (prec < 0 || n < prec)) n++;
			pad = width > n ? width - n : 0;
			if (spec[1] != '-') for (i = 0; i < pad && o < max; i++) out[o++] = ' ';
			for (i = 0; i < n && o < max; i++) out[o++] = s[i];
			if (spec[1] == '-') for (i = 0; i < pad && o < max; i++) out[o++] = ' ';
			fmt++;
		} else if (*fmt && strchr("diuxXocp", (char)*fmt)) {
			spec[k++] = *fmt == 'p' ? 'x' : (char)*fmt;
			spec[k] = 0;
			snprintf(tmp, sizeof(tmp), spec, va_arg(ap, int));
			for (i = 0; tmp[i] && o < max; i++) out[o++] = (uint8_t)tmp[i];
			fmt++;
		} else {
			if (*fmt) fmt++;
		}
	}
	out[o] = 0;
	return o;
}
static int vm_vwsprintf(uint16_t *outstr, int size, const uint16_t *fmt, va_list args) { MRE_TRACE("vm_vwsprintf"); return wfmt(outstr, size, fmt, args); }
static int vm_wsprintf(uint16_t *outstr, int size, const uint16_t *fmt, ...) { MRE_TRACE("vm_wsprintf");
	va_list a;
	int n;
	va_start(a, fmt);
	n = wfmt(outstr, size, fmt, a);
	va_end(a);
	return n;
}

/* sscanf minimal : %d %i %u %x %c %s %n %%, espaces ; renvoie le nombre de champs lus (pas de %f) */
static int vm_sscanf(const char *str, const char *fmt, ...) { MRE_TRACE("vm_sscanf");
	va_list ap;
	int count = 0;
	const char *s = str;
	if (!str || !fmt) return -1;
	va_start(ap, fmt);
	while (*fmt) {
		if (*fmt == ' ' || *fmt == '\t' || *fmt == '\n') { while (*s == ' ' || *s == '\t' || *s == '\n') s++; fmt++; continue; }
		if (*fmt != '%') { if (*s != *fmt) break; s++; fmt++; continue; }
		fmt++;
		if (*fmt == '%') { if (*s != '%') break; s++; fmt++; continue; }
		while (*fmt == 'l' || *fmt == 'h') fmt++;
		if (*fmt == 'd' || *fmt == 'i' || *fmt == 'u' || *fmt == 'x' || *fmt == 'X') {
			int base = (*fmt == 'x' || *fmt == 'X') ? 16 : 10, neg = 0, any = 0;
			long v = 0;
			while (*s == ' ' || *s == '\t' || *s == '\n') s++;
			if (*s == '-' || *s == '+') { neg = *s == '-'; s++; }
			for (;; s++) {
				int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : 99;
				if (d >= base) break;
				v = v * base + d; any = 1;
			}
			if (!any) break;
			*va_arg(ap, int *) = (int)(neg ? -v : v);
			count++; fmt++;
		} else if (*fmt == 's') {
			char *d = va_arg(ap, char *);
			while (*s == ' ' || *s == '\t' || *s == '\n') s++;
			if (!*s) break;
			while (*s && *s != ' ' && *s != '\t' && *s != '\n') *d++ = *s++;
			*d = 0; count++; fmt++;
		} else if (*fmt == 'c') {
			char *d = va_arg(ap, char *);
			if (!*s) break;
			*d = *s++; count++; fmt++;
		} else if (*fmt == 'n') {
			*va_arg(ap, int *) = (int)(s - str); fmt++;
		} else break;
	}
	va_end(ap);
	return count;
}

static int lc(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int vm_string_equals_ignore_case(const char *a, const char *b) { MRE_TRACE("vm_string_equals_ignore_case");
	if (!a || !b) return -1;
	for (; *a && *b; a++, b++) if (lc((uint8_t)*a) != lc((uint8_t)*b)) return -1;
	return *a == *b ? 0 : -1;
}
static int vm_wstrcmp_ignore_case(const uint16_t *a, const uint16_t *b) { MRE_TRACE("vm_wstrcmp_ignore_case");
	if (!a || !b) return -1;
	for (; *a && *b; a++, b++) { int x = *a < 128 ? lc(*a) : *a, y = *b < 128 ? lc(*b) : *b; if (x != y) return x - y; }
	return (int)*a - (int)*b;
}
static int wlen(const uint16_t *s) { int n = 0; while (s[n]) n++; return n; }
static int vm_wstarts_with(const uint16_t *a, const uint16_t *b) { MRE_TRACE("vm_wstarts_with");	/* 0 = a commence par b */
	if (!a || !b) return -1;
	for (; *b; a++, b++) if (*a != *b) return 1;
	return 0;
}
static int vm_wends_with(const uint16_t *a, const uint16_t *b) { MRE_TRACE("vm_wends_with");
	int la, lb;
	if (!a || !b) return -1;
	la = wlen(a); lb = wlen(b);
	return lb <= la && !memcmp(a + la - lb, b, (size_t)lb * 2) ? 0 : 1;
}
static int vm_ends_with(const char *a, const char *b) { MRE_TRACE("vm_ends_with");
	size_t la, lb;
	if (!a || !b) return -1;
	la = strlen(a); lb = strlen(b);
	return lb <= la && !memcmp(a + la - lb, b, lb) ? 0 : 1;
}
static void vm_lower_case(char *dst, char *src) { MRE_TRACE("vm_lower_case"); if (!dst || !src) return; for (; (*dst = (char)lc((uint8_t)*src)); dst++, src++) ; }
static void vm_upper_case(char *dst, char *src) { MRE_TRACE("vm_upper_case"); if (!dst || !src) return; for (; *src; dst++, src++) *dst = (char)(*src >= 'a' && *src <= 'z' ? *src - 32 : *src); *dst = 0; }
static int vm_safe_wstrcpy(uint16_t *dest, int size, uint16_t *src) { MRE_TRACE("vm_safe_wstrcpy");	/* même comportement que MREmu */
	int count;
	if (!dest || !src) return -1;
	for (count = 0; (dest[count] = src[count]) && count < size; ++count) ;
	if (count == size) dest[--count] = 0;
	return count;
}
static int strtoi(char *s) { MRE_TRACE("strtoi"); long v = 0; int any = 0; if (!s) return -1; for (; *s >= '0' && *s <= '9'; s++) { v = v * 10 + (*s - '0'); any = 1; } return any ? (int)v : -1; }
/* dossier d'un chemin complet (jusqu'au dernier « \\ » inclus), comme le SDK : 0 = ok, -1 = pas de séparateur */
static int vm_get_path(const uint16_t *fullpath, uint16_t *path) { MRE_TRACE("vm_get_path");
	int i, p = -1;
	if (!fullpath || !path || !fullpath[0]) return -1;
	for (i = 0; fullpath[i]; i++) if (fullpath[i] == '\\') p = i;
	if (p < 0) return -1;
	for (i = 0; i <= p; i++) path[i] = fullpath[i];
	path[p + 1] = 0;
	return 0;
}
static void vm_get_filename(uint16_t *path, uint16_t *filename) { MRE_TRACE("vm_get_filename");
	int i, last = -1;
	if (!path || !filename) return;
	for (i = 0; path[i]; i++) if (path[i] == '\\' || path[i] == '/') last = i;
	for (i = last + 1; path[i]; i++) *filename++ = path[i];
	*filename = 0;
}
static void vm_tmp_filename(char *prefix, char *filename) { MRE_TRACE("vm_tmp_filename");
	static unsigned seq;
	if (!filename) return;
	snprintf(filename, 128, "%.100s%08x.tmp", prefix ? prefix : "", (unsigned)(mre_ticks() + 7919u * ++seq));
}

/* ---------- système, disque ---------- */

typedef struct { int year, mon, day, hour, min, sec; } xtime_t;
static int vm_file_get_modify_time(const uint16_t *filename, xtime_t *t) { MRE_TRACE("vm_file_get_modify_time");
	char p[MAXPATH];
	if (!filename || !t) return -1;
	if (!mrefs_exists(filename, p, sizeof(p))) return -1;
	t->year = 2024; t->mon = 1; t->day = 1; t->hour = 0; t->min = 0; t->sec = 0;	/* pas d'horloge civile : même date fixe que vm_get_time */
	return 0;
}
static int vm_get_disk_info(const char *drv_name, uint8_t *info, int flags) { MRE_TRACE("vm_get_disk_info");	/* vm_fs_disk_info : 84 octets */
	uint32_t *w = (uint32_t *)(void *)info;
	(void)flags;
	if (!info) return -1;
	memset(info, 0, 84);
	info[24] = (uint8_t)(drv_name && drv_name[0] ? (drv_name[0] & ~0x20) : 'E');		/* DriveLetter */
	w[7] = 0x12345678u;					/* SerialNumber */
	w[9] = 32;						/* FATType */
	w[10] = 2;						/* FATCount */
	w[12] = 512;						/* BytesPerSector */
	w[13] = 64;						/* SectorsPerCluster : clusters de 32 Ko */
	w[14] = 4u * 1024 * 1024 * 1024 / (512 * 64);		/* TotalClusters (valeur indicative) */
	w[16] = 256u * 1024 * 1024 / (512 * 64);		/* FreeClusters : même 256 Mo que vm_get_disk_free_space */
	w[20] = w[16];						/* LargestFreeChain */
	return 0;
}
static int vm_is_support_keyborad(void) { MRE_TRACE("vm_is_support_keyborad"); return 1; }
static int vm_is_support_pen_touch(void) { MRE_TRACE("vm_is_support_pen_touch"); return 0; }	/* pas d'écran tactile : les applis choisissent l'interface à touches */
static int vm_srv_sensor_is_available(int type) { MRE_TRACE("vm_srv_sensor_is_available"); (void)type; return 0; }
static float vm_get_sys_time_zone(void) { MRE_TRACE("vm_get_sys_time_zone"); return 0.0f; }
static unsigned vm_get_sys_property(int key, char *value, unsigned len) { MRE_TRACE("vm_get_sys_property"); (void)key; if (value && len) value[0] = 0; return 0; }
static int vm_get_operator(void) { MRE_TRACE("vm_get_operator"); return 0; }
static void vm_app_log(char *info) { MRE_TRACE("vm_app_log"); if (info) mre_log_str("app: ", info); }
static void vm_finalize_screen_buffer(void) { MRE_TRACE("vm_finalize_screen_buffer"); }
static int vm_pmng_get_current_handle(void) { MRE_TRACE("vm_pmng_get_current_handle"); return 1; }
static int vm_post_msg(int phandle, unsigned msg_id, int wparam, int lparam) { MRE_TRACE("vm_post_msg"); (void)phandle; (void)msg_id; (void)wparam; (void)lparam; return 0; }
static void vm_reg_msg_proc(int proc) { MRE_TRACE("vm_reg_msg_proc"); (void)proc; }
static int vm_appmgr_is_installed(uint16_t *path, int install_id) { MRE_TRACE("vm_appmgr_is_installed"); (void)path; (void)install_id; return 0; }
static int vm_open_wap_url(uint16_t *url) { MRE_TRACE("vm_open_wap_url"); (void)url; return -1; }
static int vm_set_active_sim_card(int card_id) { MRE_TRACE("vm_set_active_sim_card"); (void)card_id; return 0; }
static int vm_sim_card_count(void) { MRE_TRACE("vm_sim_card_count"); return 1; }
static int vm_sim_get_prefer_sim_card(void) { MRE_TRACE("vm_sim_get_prefer_sim_card"); return 1; }
static int vm_soc_get_host_by_name(int apn, const char *host, void *result, void *callback) { MRE_TRACE("vm_soc_get_host_by_name"); (void)apn; (void)host; (void)result; (void)callback; return -1; }

/* ---------- tableaux dynamiques (vm_dyn_array_t) ---------- */

/* même disposition que struct _vm_dyn_array_t du SDK (les applis lisent count et ptr directement) */
typedef struct { int block_size, init_size, inc_size, count, capacity; uint8_t *ptr; } dyn_t;
static dyn_t *vm_create_dyn_array(int init_size, int inc_size, int block_size) { MRE_TRACE("vm_create_dyn_array");
	dyn_t *d;
	if (block_size <= 0 || init_size < 0 || inc_size <= 0) return NULL;
	d = (dyn_t *)calloc(1, sizeof(*d));
	if (!d) return NULL;
	d->block_size = block_size; d->init_size = init_size; d->inc_size = inc_size;
	d->capacity = init_size ? init_size : inc_size;
	d->ptr = (uint8_t *)malloc((size_t)d->capacity * block_size);
	if (!d->ptr) { free(d); return NULL; }
	return d;
}
static int vm_dyn_array_add(dyn_t *d, void *data) { MRE_TRACE("vm_dyn_array_add");
	if (!d || !data) return -1;
	if (d->count == d->capacity) {
		uint8_t *n = (uint8_t *)realloc(d->ptr, (size_t)(d->capacity + d->inc_size) * d->block_size);
		if (!n) return -1;
		d->ptr = n; d->capacity += d->inc_size;
	}
	memcpy(d->ptr + (size_t)d->count * d->block_size, data, (size_t)d->block_size);
	return d->count++;
}
static int vm_dyn_array_del(dyn_t *d, int idx) { MRE_TRACE("vm_dyn_array_del");
	if (!d || idx < 0 || idx >= d->count) return -1;
	memmove(d->ptr + (size_t)idx * d->block_size, d->ptr + (size_t)(idx + 1) * d->block_size, (size_t)(d->count - idx - 1) * d->block_size);
	d->count--;
	return 0;
}
static int vm_dyn_array_del_all(dyn_t *d) { MRE_TRACE("vm_dyn_array_del_all"); if (!d) return -1; d->count = 0; return 0; }
static void vm_free_dyn_array(dyn_t *d) { MRE_TRACE("vm_free_dyn_array"); if (d) { free(d->ptr); free(d); } }

/* ---------- sélecteurs de fichiers / dossiers ----------
 * Dans le vrai MRE, le gestionnaire de fichiers du système prend l'écran et le résultat arrive par callback. Ici : l'interface de fpmre s'ouvre par-dessus
 * l'appli (modale, dans l'appel), puis le callback est appelé juste après le retour de l'appli à la boucle (comme un événement asynchrone).
 * Annulation : callback(NULL, 0). Chemins en UCS-2 « e:\dossier\fichier » comme partout dans le SDK. */
static int sel_pending, sel_len;
static int sel_kind;
static void *sel_cb;
static uint16_t sel_w[MAXPATH];

static int sel_start(int mode, int type, const uint16_t *folder, void *cb) {
	char start[MAXPATH] = "/", out[MAXPATH] = "";
	int ok;
	if (!cb && mode != 3) return -6;				/* VM_SELECTOR_ERR_PARAM */
	if (sel_pending) return -3;				/* déjà une sélection en cours : « no resource » */
	if (folder && folder[0] && mrefs_map(folder, start, sizeof(start)) < -1) strcpy(start, "/");
	ok = mre_pick(mode, start, type, out, sizeof(out));
	if (mode == 3) return 0;					/* parcours seul : rien à renvoyer */
	sel_len = 0;
	if (ok > 0) { mrefs_unmap(out, sel_w, MAXPATH); sel_len = wlen(sel_w); }
	sel_kind = ok > 0;
	sel_cb = cb;
	sel_pending = 1;
	return 0;
}
static int vm_selector_run(int type, const uint16_t *folder_path, void *callback) { MRE_TRACE("vm_selector_run"); return sel_start(1, type, folder_path, callback); }
static int vm_folder_browser_run(int type, const uint16_t *folder_path) { MRE_TRACE("vm_folder_browser_run"); return sel_start(3, type, folder_path, NULL); }
static int vm_folder_selector_run(const uint16_t *start_folder_path, int style, void *callback) { MRE_TRACE("vm_folder_selector_run"); (void)style; return sel_start(2, 0, start_folder_path, callback); }

/* appelé par mre_poll : livre le résultat à l'appli */
void mreext_poll(void) {
	void *cb;
	if (!sel_pending) return;
	sel_pending = 0;
	cb = sel_cb;
	if (cb) mre_guest_call(cb, sel_kind ? (uint32_t)(uintptr_t)sel_w : 0u, (uint32_t)(sel_kind ? sel_len : 0), 0);
}

#define A(n) { #n, (void *)n }
const mre_api_t mreext_table[] = {
	A(vm_sprintf), A(vm_wsprintf), A(vm_vwsprintf), A(vm_sscanf),
	A(vm_string_equals_ignore_case), A(vm_wstrcmp_ignore_case), A(vm_wstarts_with), A(vm_wends_with), A(vm_ends_with),
	A(vm_lower_case), A(vm_upper_case), A(vm_safe_wstrcpy), A(strtoi), A(vm_get_filename), A(vm_get_path), A(vm_tmp_filename),
	A(vm_file_get_modify_time), A(vm_get_disk_info),
	A(vm_is_support_keyborad), A(vm_is_support_pen_touch), A(vm_srv_sensor_is_available), A(vm_get_sys_time_zone), A(vm_get_sys_property),
	A(vm_get_operator), A(vm_app_log), A(vm_finalize_screen_buffer), A(vm_pmng_get_current_handle), A(vm_post_msg), A(vm_reg_msg_proc),
	A(vm_appmgr_is_installed), A(vm_open_wap_url), A(vm_set_active_sim_card), A(vm_sim_card_count), A(vm_sim_get_prefer_sim_card),
	A(vm_soc_get_host_by_name),
	A(vm_create_dyn_array), A(vm_dyn_array_add), A(vm_dyn_array_del), A(vm_dyn_array_del_all), A(vm_free_dyn_array),
	A(vm_selector_run), A(vm_folder_browser_run), A(vm_folder_selector_run),
};
const int mreext_table_n = (int)(sizeof(mreext_table) / sizeof(mreext_table[0]));
