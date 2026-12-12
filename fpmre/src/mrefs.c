/*
 * mrefs.c - fichiers, répertoires, conversions de caractères et informations système pour le runtime MRE.
 *
 * Chemins MRE : UCS-2, « lecteur:\dossier\fichier ». Correspondance avec la carte SD de fpdoom :
 *     e:\x\y   ->  /x/y            (le lecteur « carte mémoire » est la racine de la carte SD)
 *     c:\x\y   ->  /mre/c/x/y      (le lecteur « système » est un dossier de la carte)
 *     sans lecteur -> /mre/c/...
 * Lecture et écriture par stdio (fopen...), répertoires et suppression par la bibliothèque FAT, comme fman.
 * L'écriture ne crée que des noms 8.3 (limite de la bibliothèque FAT) ; les échecs sont écrits dans le journal.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "mre.h"
#include "microfat.h"
#include "mreaudio.h"

#ifdef MRE_HOST_TEST
#define FS_FOPEN fat_fopen
#else
#if !defined(LIBC_SDIO) || LIBC_SDIO < 3
#error "fpmre doit etre compile avec LIBC_SDIO=3"
#endif
extern fatdata_t fatdata_glob;
#define FS_FOPEN fopen
#endif
extern int strcasecmp(const char *, const char *);

#define MAXPATH 260
#define MODE_READ 1
#define MODE_WRITE 2
#define MODE_CREATE_ALWAYS_WRITE 4
#define MODE_APPEND 8
#define ATTR_READ_ONLY 0x01
#define ATTR_DIR 0x10
#define ATTR_ARCHIVE 0x20

typedef struct { int year, mon, day, hour, min, sec; } mre_time_t;
typedef struct {			/* vm_fileinfo_ext : 592 octets */
	uint16_t filefullname[MAXPATH];
	char filename[8];
	char extension[3];
	uint8_t attributes;
	mre_time_t create_datetime, modify_datetime;
	uint32_t filesize, drive, stamp;
} fileinfo_ext_t;

static char app_path[MAXPATH];		/* "/mre/x.vxp" */
typedef uint8_t *(*mre_res_provider_t)(int resid, int *len);
static mre_res_provider_t app_res_provider;

void mre_set_app_path(const char *p) {
	snprintf(app_path, sizeof(app_path), "%s", p ? p : "");
	app_res_provider = NULL;	/* un callback d'une ancienne appli ne doit jamais survivre */
}

/* ---------- chemins ---------- */

/* UCS-2 « e:\a\b » -> « /a/b » ; renvoie le lecteur (minuscule) ou 0 */
static int map_path_raw(const uint16_t *w, char *out, int size) {
	int i = 0, o = 0, drive = 0, prefix = 0;
	char tmp[MAXPATH];
	if (!w) return -1;
	if (w[0] && w[1] == ':') { drive = w[0] | 0x20; i = 2; }
	for (; w[i] && o < MAXPATH - 1; i++) {
		unsigned c = w[i];
		if (c == '\\') c = '/';
		else if (c > 0x7e || c < 0x20) c = '_';
		if (c == '/' && o && tmp[o - 1] == '/') continue;		/* pas de « // » */
		tmp[o++] = (char)c;
	}
	tmp[o] = 0;
	prefix = (drive && drive != 'e') || !drive ? 1 : 0;
	if (prefix) snprintf(out, (size_t)size, "/mre/%c%s%s", drive ? drive : 'c', tmp[0] == '/' ? "" : "/", tmp);
	else snprintf(out, (size_t)size, "%s%s", tmp[0] == '/' ? "" : "/", tmp);
	{ size_t n = strlen(out); while (n > 1 && out[n - 1] == '/') out[--n] = 0; }	/* pas de « / » final (sauf la racine) */
	return drive;
}

/* ---------- noms longs ----------
 * La bibliothèque FAT de fpdoom ne sait CRÉER que des noms 8.3. Une appli qui écrit « ds7c136d1e_0.sav » échouerait donc.
 * Pour tout composant de chemin qui n'est pas un nom 8.3 ET qui n'existe pas déjà sur la carte, on utilise un nom court
 * stable calculé à partir du nom complet : « DS7C~A5F.SAV » (4 caractères + ~ + 3 chiffres hexa d'une empreinte + extension).
 * Le même nom donne toujours le même alias, donc l'appli relit ce qu'elle a écrit. Les fichiers déjà présents sous
 * leur nom long (créés sur PC) restent atteignables sous ce nom. */

static int valid83(const char *n) {
	static const char ok[] = "!#$%&'()-@^_`{}~";
	int base = 0, ext = 0, dot = 0;
	if (!strcmp(n, ".") || !strcmp(n, "..")) return 1;
	for (; *n; n++) {
		unsigned c = (uint8_t)*n;
		if (c == '.') { if (dot || !base) return 0; dot = 1; continue; }
		if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c && strchr(ok, (int)c)))) return 0;
		if (dot) ext++; else base++;
	}
	return base >= 1 && base <= 8 && ext <= 3 && !(dot && !ext);
}

static void short_alias(const char *n, char *out) {
	static const char hex[] = "0123456789ABCDEF";
	const char *dot = strrchr(n, '.');
	uint32_t h = 2166136261u;
	size_t i, k = 0, e;
	const char *q;
	for (q = n; *q; q++) { unsigned c = (uint8_t)*q; if (c - 'A' < 26u) c += 32; h = (h ^ c) * 16777619u; }
	for (i = 0; n[i] && (!dot || n + i < dot) && k < 4; i++) {
		unsigned c = (uint8_t)n[i];
		if (c - 'a' < 26u) c -= 32;
		if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')) out[k++] = (char)c;
	}
	if (!k) out[k++] = 'F';
	out[k++] = '~';
	out[k++] = hex[(h >> 8) & 15]; out[k++] = hex[(h >> 4) & 15]; out[k++] = hex[h & 15];
	if (dot) {
		e = 0;
		for (q = dot + 1; *q && e < 3; q++) {
			unsigned c = (uint8_t)*q;
			if (c - 'a' < 26u) c -= 32;
			if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')) { if (!e) out[k++] = '.'; out[k++] = (char)c; e++; }
		}
	}
	out[k] = 0;
}

static int has_wild(const char *n) {		/* strpbrk(n, "*?") : absent de la libc de fpdoom */
	for (; *n; n++) if (*n == '*' || *n == '?') return 1;
	return 0;
}


#ifdef FAT_LFN_CREATE
/* nom créable en entrées LFN par microfat patché : ASCII imprimable, sans caractères interdits, 195 caractères au plus */
static int lfn_ok(const char *n) {
	size_t l = strlen(n), i;
	if (!l || l > 195 || n[0] == ' ' || n[l - 1] == '.' || n[l - 1] == ' ') return 0;
	for (i = 0; i < l; i++) {
		unsigned c = (uint8_t)n[i];
		if (c < 32 || c >= 127 || c == '"' || c == '*' || c == '/' || c == ':' || c == '<' || c == '>' || c == '?' || c == '\\' || c == '|') return 0;
	}
	return 1;
}
#endif

/* remplace les composants longs inexistants de « path » (« /a/b/c ») par leur alias */
static void alias_longnames(char *path, int size) {
	char res[MAXPATH];
	const char *p = path;
	size_t o = 0;
	res[0] = 0;
	while (*p) {
		char comp[MAXPATH];
		size_t n = 0, l;
		while (*p == '/') p++;
		if (!*p) break;
		while (*p && *p != '/' && n < sizeof(comp) - 1) comp[n++] = *p++;
		comp[n] = 0;
		l = strlen(res);
		if (l + 1 + n >= sizeof(res)) return;
		res[l] = '/'; memcpy(res + l + 1, comp, n + 1);
		if (!has_wild(comp) && !valid83(comp) && !fat_find_path(&fatdata_glob, res)) {	/* jamais pour un motif de recherche */
			char al[16];
			short_alias(comp, al);
			res[l + 1] = 0;
			strcat(res, al);
#ifdef FAT_LFN_CREATE
			/* microfat patché (fpdoom_patch/) : les noms longs sont créés pour de vrai ; l'alias n'est gardé que s'il existe déjà
			 * (fichier écrit par une version précédente de fpmre) ou si le nom n'est pas représentable (non ASCII, caractères interdits) */
			if (lfn_ok(comp) && !fat_find_path(&fatdata_glob, res)) { res[l + 1] = 0; strcat(res, comp); }
#endif
		}
		(void)o;
	}
	if (res[0]) snprintf(path, (size_t)size, "%s", res);
}

int map_path(const uint16_t *w, char *out, int size) {
	int d = map_path_raw(w, out, size);
	if (d >= -1) alias_longnames(out, size);
	return d;
}

static void unmap_path(const char *p, uint16_t *w, int max) {
	int n = 0;
	const char *q = p;
	if (!strncmp(p, "/mre/c/", 7) || !strcmp(p, "/mre/c")) { w[n++] = 'c'; w[n++] = ':'; q = p + 6; }
	else { w[n++] = 'e'; w[n++] = ':'; }
	for (; *q && n < max - 1; q++) w[n++] = (*q == '/') ? '\\' : (uint8_t)*q;
	w[n] = 0;
}

static void split_path(const char *path, char *dir, int dsize, char *name, int nsize) {
	const char *s = strrchr(path, '/');
	if (!s || s == path) { snprintf(dir, (size_t)dsize, "/"); snprintf(name, (size_t)nsize, "%s", s ? s + 1 : path); }
	else { snprintf(dir, (size_t)dsize, "%.*s", (int)(s - path), path); snprintf(name, (size_t)nsize, "%s", s + 1); }
}

static int is_dir(const char *path) {
	fat_entry_t *p;
	if (!strcmp(path, "/")) return 1;
	p = fat_find_path(&fatdata_glob, path);
	return p && (p->entry.attr & FAT_ATTR_DIR);
}

static int exists(const char *path) {
	return !strcmp(path, "/") || fat_find_path(&fatdata_glob, path) != NULL;
}


/* Paquets Mythroad (.mrp) : les lanceurs (iacMrp...) les cherchent dans « E:\\mythroad\\nom.mrp » ou « C:\\mythroad\\... ».
 * Si le fichier demandé est absent, on cherche le MÊME nom dans les dossiers habituels (dossier de l'appli, /mythroad, /fpdoom/fpmre/APP...)
 * et on utilise le premier trouvé : un .mrp posé « à côté » de l'appli ou dans APP est donc chargé sans le déplacer. */
static int has_mrp_ext(const char *n) {
	size_t l = strlen(n);
	return l > 4 && n[l - 4] == '.' && (n[l - 3] | 0x20) == 'm' && (n[l - 2] | 0x20) == 'r' && (n[l - 1] | 0x20) == 'p';
}
static int mrp_fallback(char *path, int size) {
	static const char *const dirs[] = { "/mythroad", "/fpdoom/fpmre/APP", "/fpdoom/fpmre", "/APP", "/mre/c/mythroad", "/mre/fs/e/mythroad", "/mre", "/" };
	char dir[MAXPATH], name[MAXPATH], cand[MAXPATH];
	unsigned i;
	if (exists(path)) return 0;
	split_path(path, dir, sizeof(dir), name, sizeof(name));
	if (!has_mrp_ext(name)) return 0;
	if (app_path[0]) {		/* 1) dossier de l'appli lancée */
		char adir[MAXPATH], aname[MAXPATH];
		split_path(app_path, adir, sizeof(adir), aname, sizeof(aname));
		snprintf(cand, sizeof(cand), "%s%s%s", adir, strcmp(adir, "/") ? "/" : "", name);
		if (exists(cand) && !is_dir(cand)) goto found;
	}
	for (i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
		snprintf(cand, sizeof(cand), "%s%s%s", dirs[i], strcmp(dirs[i], "/") ? "/" : "", name);
		if (exists(cand) && !is_dir(cand)) goto found;
	}
	return 0;
found:
	mre_log_str("mrp -> ", cand);
	snprintf(path, (size_t)size, "%s", cand);
	return 1;
}

/* crée les dossiers manquants de path (path = fichier ou dossier, tous les composants sauf le dernier si file) */
static int make_dirs(const char *path, int include_last) {
	char cur[MAXPATH];
	size_t i, n = strlen(path);
	snprintf(cur, sizeof(cur), "%s", path);
	for (i = 1; i <= n; i++) {
		if (cur[i] == '/' || (cur[i] == 0 && include_last)) {
			char saved = cur[i];
			cur[i] = 0;
			if (!exists(cur)) {
				char dir[MAXPATH], name[MAXPATH];
				unsigned parent;
				split_path(cur, dir, sizeof(dir), name, sizeof(name));
				parent = fat_dir_clust(&fatdata_glob, dir);
				/* parent == 0 est valide pour la racine "/" sur FAT12/16 (fatdata->root == 0) */
				if (strcmp(dir, "/") != 0 && parent == 0) { cur[i] = saved; return -1; }
				if (!fat_make_dir(&fatdata_glob, parent, name)) { cur[i] = saved; return -1; }
				fat_flush_buf1(&fatdata_glob);
				fat_flush_buf2(&fatdata_glob);
			}
			cur[i] = saved;
			if (saved == 0) break;
		}
	}
	return 0;
}

static void flush_fat(void) {
	fat_flush_buf1(&fatdata_glob);
	fat_flush_buf2(&fatdata_glob);
}

/* ---------- fichiers ---------- */

#define MAX_FILES 8
static FILE *files[MAX_FILES];
static unsigned char file_read[MAX_FILES];	/* 1 = des octets ont été lus : l'appli a peut-être chargé du code (extensions Mythroad) */

static int new_handle(FILE *f) {
	int i;
	for (i = 0; i < MAX_FILES; i++) if (!files[i]) { files[i] = f; file_read[i] = 0; return i + 1; }
	fclose(f);
	return -1;
}
static FILE *get_file(int h) { return h >= 1 && h <= MAX_FILES ? files[h - 1] : NULL; }

/* écrit dans le journal POURQUOI l'ouverture a échoué : « open <cause> m<mode> <chemin> » */
static void log_open_fail(const char *path, unsigned mode) {
	static char pre[40];
	char dir[MAXPATH], name[MAXPATH];
	const char *why;
	fat_entry_t *e = fat_find_path(&fatdata_glob, path);
	split_path(path, dir, sizeof(dir), name, sizeof(name));
	if (e && (e->entry.attr & FAT_ATTR_DIR)) why = "isdir";
	else if (!e && !valid83(name)) why = "name!8.3";
	else if (!is_dir(dir)) why = "nodir";
	else if (e && mode != MODE_READ && (e->entry.attr & FAT_ATTR_RO)) why = "readonly";
	else {
		void *t = malloc(512);
		if (!t) why = "nomem";
		else { free(t); why = e ? "exists-fail" : (mode == MODE_READ ? "absent" : "create-fail"); }
	}
	snprintf(pre, sizeof(pre), "open %s m%u ", why, mode);
	mre_log_str(pre, path);
}

static int vm_file_open(const uint16_t *name, unsigned mode, unsigned binary) { MRE_TRACE("vm_file_open");
	char path[MAXPATH];
	FILE *f = NULL;
	(void)binary;
	if (!name || map_path(name, path, sizeof(path)) < -1) return -1;

	/* comme MREmu : créer les dossiers parents AVANT d'ouvrir en écriture */
	int write_modes = (mode == MODE_WRITE || mode == MODE_CREATE_ALWAYS_WRITE || mode == MODE_APPEND);
	if (write_modes) {
		make_dirs(path, 0);
	}

	switch (mode) {
	case MODE_READ:
		mrp_fallback(path, sizeof(path));
		f = FS_FOPEN(path, "rb");
		break;
	case MODE_WRITE:		/* lecture-écriture d'un fichier existant, sinon créé */
		if (exists(path)) f = FS_FOPEN(path, "r+b");
		if (!f) f = FS_FOPEN(path, "w+b");
		break;
	case MODE_CREATE_ALWAYS_WRITE:
		f = FS_FOPEN(path, "w+b");
		break;
	case MODE_APPEND:		/* la bibliothèque FAT ne connaît pas le mode « a » : r+b puis fin du fichier */
		if (exists(path)) { f = FS_FOPEN(path, "r+b"); if (f) fseek(f, 0, SEEK_END); }
		else f = FS_FOPEN(path, "w+b");
		break;
	default: return -1;
	}
	if (f) flush_fat();		/* vider les buffers FAT après ouverture réussie */
	if (!f) {
		log_open_fail(path, mode);
		return -2;
	}
	return new_handle(f);
}
static void vm_file_close(int h) { MRE_TRACE("vm_file_close");
	FILE *f = get_file(h);
	if (f) {
		fclose(f); files[h - 1] = NULL; flush_fat();
		/* du code lu dans le tas (ex. « cfunction.ext » des .mrp chargés par iacMrp) doit être visible du cache d'instructions avant d'être exécuté */
		if (file_read[h - 1]) { file_read[h - 1] = 0; mre_sync_caches(); }
	}
}
static int vm_file_read(int h, void *data, unsigned len, unsigned *nread) { MRE_TRACE("vm_file_read");
	FILE *f = get_file(h);
	if (!f || !data || !nread) return -1;
	{ uint32_t t0 = mre_ticks(); *nread = (unsigned)fread(data, 1, len, f); mre_prof[2] += mre_ticks() - t0; }
	if (*nread) file_read[h - 1] = 1;
	return (int)*nread;
}
static int vm_file_write(int h, void *data, unsigned len, unsigned *written) { MRE_TRACE("vm_file_write");
	FILE *f = get_file(h);
	if (!f || !data || !written) return -1;
	*written = (unsigned)fwrite(data, 1, len, f);
	return *written == len ? (int)*written : -1;
}
static int vm_file_commit(int h) { MRE_TRACE("vm_file_commit");
	FILE *f = get_file(h);
	if (!f) return -1;
	fflush(f);
	flush_fat();
	return 0;
}
static int vm_file_seek(int h, int off, int base) { MRE_TRACE("vm_file_seek");
	FILE *f = get_file(h);
	if (!f || base < 1 || base > 3) return -1;
	return fseek(f, off, base == 1 ? SEEK_SET : base == 2 ? SEEK_CUR : SEEK_END) ? -1 : 0;
}
static int vm_file_tell(int h) { MRE_TRACE("vm_file_tell");
	FILE *f = get_file(h);
	return f ? (int)ftell(f) : -1;
}
static int vm_file_is_eof(int h) { MRE_TRACE("vm_file_is_eof");
	FILE *f = get_file(h);
	long cur, end;
	if (!f) return -1;
	cur = ftell(f);
	fseek(f, 0, SEEK_END);
	end = ftell(f);
	fseek(f, cur, SEEK_SET);
	return cur >= end;
}
static int vm_file_getfilesize(int h, unsigned *size) { MRE_TRACE("vm_file_getfilesize");
	FILE *f = get_file(h);
	long cur;
	if (!f || !size) return -1;
	cur = ftell(f);
	fseek(f, 0, SEEK_END);
	*size = (unsigned)ftell(f);
	fseek(f, cur, SEEK_SET);
	return 0;
}
static int vm_file_delete(const uint16_t *name) { MRE_TRACE("vm_file_delete");
	char path[MAXPATH];
	fat_entry_t *p;
	if (map_path(name, path, sizeof(path)) < -1) return -1;
	p = fat_find_path(&fatdata_glob, path);
	if (!p || (p->entry.attr & FAT_ATTR_DIR)) return -1;
	fat_delete_entry(&fatdata_glob, p);
	flush_fat();
	return 0;
}
static int vm_file_rmdir(const uint16_t *name) { MRE_TRACE("vm_file_rmdir");
	char path[MAXPATH];
	fat_entry_t *p;
	unsigned clust;
	if (map_path(name, path, sizeof(path)) < -1) return -1;
	p = fat_find_path(&fatdata_glob, path);
	if (!p || !(p->entry.attr & FAT_ATTR_DIR)) return -1;
	clust = fat_dir_clust(&fatdata_glob, path);
	if (clust && fat_rmdir_check(&fatdata_glob, clust)) return -1;		/* pas vide */
	p = fat_find_path(&fatdata_glob, path);
	if (!p) return -1;
	fat_delete_entry(&fatdata_glob, p);
	flush_fat();
	return 0;
}
static int vm_file_mkdir(const uint16_t *name) { MRE_TRACE("vm_file_mkdir");
	char path[MAXPATH];
	if (map_path(name, path, sizeof(path)) < -1) return -1;
	if (is_dir(path)) return 0;
	return make_dirs(path, 1);
}
/* copie octet par octet (la bibliothèque FAT n'a pas de renommage) : fichiers seulement */
static int copy_file(const char *from, const char *to) {
	FILE *a = FS_FOPEN(from, "rb"), *b;
	char buf[1024];
	size_t n;
	if (!a) return -1;
	make_dirs(to, 0);
	b = FS_FOPEN(to, "wb");
	if (!b) { fclose(a); return -1; }
	while ((n = fread(buf, 1, sizeof(buf), a)) > 0) if (fwrite(buf, 1, n, b) != n) { fclose(a); fclose(b); return -1; }
	fclose(a);
	fclose(b);
	flush_fat();
	return 0;
}
/* SDK : vm_file_copy(dst, src, cb) — la DESTINATION est le premier argument (l'ancienne version les avait inversés) */
static int vm_file_copy(const uint16_t *dst, const uint16_t *src, void *cb) { MRE_TRACE("vm_file_copy");
	char a[MAXPATH], b[MAXPATH];
	(void)cb;
	if (!src || !dst) return -2;
	if (map_path(src, a, sizeof(a)) < -1 || map_path(dst, b, sizeof(b)) < -1) return -3;
	if (!exists(a)) return -19;
	if (exists(b)) return -36;
	return copy_file(a, b) ? -3 : 0;
}
static int vm_file_rename(const uint16_t *src, const uint16_t *dst) { MRE_TRACE("vm_file_rename");
	char a[MAXPATH], b[MAXPATH];
	fat_entry_t *p;
	if (map_path(src, a, sizeof(a)) < -1 || map_path(dst, b, sizeof(b)) < -1) return -1;
	p = fat_find_path(&fatdata_glob, a);
	if (!p || (p->entry.attr & FAT_ATTR_DIR) || exists(b)) return -1;
	if (copy_file(a, b)) return -1;
	p = fat_find_path(&fatdata_glob, a);
	if (p) { fat_delete_entry(&fatdata_glob, p); flush_fat(); }
	return 0;
}
static int vm_file_get_attributes(const uint16_t *name) { MRE_TRACE("vm_file_get_attributes");
	char path[MAXPATH];
	fat_entry_t *p;
	if (map_path(name, path, sizeof(path)) < -1) return -1;
	if (!strcmp(path, "/")) return ATTR_DIR;
	mrp_fallback(path, sizeof(path));
	p = fat_find_path(&fatdata_glob, path);
	if (!p) return -1;
	return (p->entry.attr & FAT_ATTR_DIR) ? ATTR_DIR : ATTR_ARCHIVE;
}
static int vm_file_set_attributes(const uint16_t *name, uint8_t attr) { MRE_TRACE("vm_file_set_attributes"); (void)name; (void)attr; return 0; }

/* ---------- parcours de dossiers ---------- */

typedef struct { char name[64]; uint8_t attr; uint32_t size; } dent_t;
typedef struct { dent_t *e; int n, cap, pos; } find_t;
#define MAX_FINDS 4
static find_t *finds[MAX_FINDS];

static int glob_match(const char *p, const char *s) {
	for (; *p; p++, s++) {
		if (*p == '*') {
			while (p[1] == '*') p++;
			if (!p[1]) return 1;
			for (; *s; s++) if (glob_match(p + 1, s)) return 1;
			return glob_match(p + 1, s);
		}
		if (!*s) return 0;
		if (*p != '?' && ((*p | 0x20) != (*s | 0x20))) return 0;
	}
	return !*s;
}

typedef struct { find_t *f; const char *pat; } enum_ctx_t;
static int enum_cb(void *data, fat_entry_t *p, const char *name) {
	enum_ctx_t *c = (enum_ctx_t *)data;
	find_t *f = c->f;
	if (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2]))) return 0;
	if (strlen(name) >= sizeof(f->e[0].name) || !glob_match(c->pat, name)) return 0;
	if (f->n == f->cap) {
		int nc = f->cap ? f->cap * 2 : 32;
		dent_t *ne = (dent_t *)realloc(f->e, (size_t)nc * sizeof(dent_t));
		if (!ne) return 1;
		f->e = ne;
		f->cap = nc;
	}
	snprintf(f->e[f->n].name, sizeof(f->e[0].name), "%s", name);
	f->e[f->n].attr = (p->entry.attr & FAT_ATTR_DIR) ? ATTR_DIR : ATTR_ARCHIVE;
	f->e[f->n].size = (p->entry.attr & FAT_ATTR_DIR) ? 0 : (uint32_t)p->entry.size;
	f->n++;
	return 0;
}

static void fill_info(fileinfo_ext_t *d, const dent_t *e) {
	int i, n = 0;
	const char *dot = strrchr(e->name, '.');
	memset(d, 0, sizeof(*d));
	for (i = 0; e->name[i] && i < MAXPATH - 1; i++) d->filefullname[i] = (uint8_t)e->name[i];
	memset(d->filename, ' ', 8);
	memset(d->extension, ' ', 3);
	for (i = 0; e->name[i] && &e->name[i] != dot && n < 8; i++) { char c = e->name[i]; d->filename[n++] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
	if (dot) for (i = 0, n = 0; dot[1 + i] && n < 3; i++) { char c = dot[1 + i]; d->extension[n++] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c; }
	d->attributes = e->attr;
	d->create_datetime.year = d->modify_datetime.year = 2024;
	d->create_datetime.mon = d->modify_datetime.mon = 1;
	d->create_datetime.day = d->modify_datetime.day = 1;
	d->filesize = e->size;
	d->drive = 'e';
}

static int vm_find_first_ext(const uint16_t *pathname, fileinfo_ext_t *info) { MRE_TRACE("vm_find_first_ext");
	char path[MAXPATH], dir[MAXPATH], pat[MAXPATH];
	find_t *f;
	enum_ctx_t ctx;
	unsigned clust;
	int h;
	if (!pathname || !info || map_path(pathname, path, sizeof(path)) < -1) return -1;
	if (strchr(path, '*') || strchr(path, '?')) split_path(path, dir, sizeof(dir), pat, sizeof(pat));
	else if (is_dir(path)) { snprintf(dir, sizeof(dir), "%s", path); snprintf(pat, sizeof(pat), "*"); }
	else split_path(path, dir, sizeof(dir), pat, sizeof(pat));
	clust = fat_dir_clust(&fatdata_glob, dir);
	/* clust == 0 est valide pour la racine "/" sur FAT12/16 */
	if (clust == 0 && strcmp(dir, "/") != 0) return -1;
	f = (find_t *)malloc(sizeof(find_t));
	if (!f) return -1;
	memset(f, 0, sizeof(*f));
	ctx.f = f; ctx.pat = pat;
	fat_enum_name(&fatdata_glob, clust, enum_cb, &ctx);
	if (!f->n) { free(f->e); free(f); return -1; }
	for (h = 0; h < MAX_FINDS; h++) if (!finds[h]) break;
	if (h == MAX_FINDS) { free(f->e); free(f); return -1; }
	finds[h] = f;
	fill_info(info, &f->e[f->pos++]);
	return h + 1;
}
static int vm_find_next_ext(int h, fileinfo_ext_t *info) { MRE_TRACE("vm_find_next_ext");
	find_t *f = h >= 1 && h <= MAX_FINDS ? finds[h - 1] : NULL;
	if (!f || !info || f->pos >= f->n) return -1;
	fill_info(info, &f->e[f->pos++]);
	return 0;
}
static void vm_find_close_ext(int h) { MRE_TRACE("vm_find_close_ext");
	find_t *f = h >= 1 && h <= MAX_FINDS ? finds[h - 1] : NULL;
	if (!f) return;
	free(f->e);
	free(f);
	finds[h - 1] = NULL;
}
typedef struct { uint16_t filename[MAXPATH]; int size; } fileinfo_t;
static int vm_find_first(const uint16_t *pathname, fileinfo_t *info) { MRE_TRACE("vm_find_first");
	fileinfo_ext_t e;
	int h = vm_find_first_ext(pathname, &e);
	if (h < 0 || !info) return -1;
	memcpy(info->filename, e.filefullname, sizeof(info->filename));
	info->size = (int)e.filesize;
	return h;
}
static int vm_find_next(int h, fileinfo_t *info) { MRE_TRACE("vm_find_next");
	fileinfo_ext_t e;
	if (!info || vm_find_next_ext(h, &e) < 0) return -1;
	memcpy(info->filename, e.filefullname, sizeof(info->filename));
	info->size = (int)e.filesize;
	return 0;
}
static void vm_find_close(int h) { MRE_TRACE("vm_find_close"); vm_find_close_ext(h); }

/* ---------- lecteurs, appli ---------- */

static int vm_get_removable_driver(void) { MRE_TRACE("vm_get_removable_driver"); return 'e'; }
static int vm_get_system_driver(void) { MRE_TRACE("vm_get_system_driver"); return 'c'; }
static unsigned vm_get_disk_free_space(const uint16_t *drv) { MRE_TRACE("vm_get_disk_free_space"); (void)drv; return 256u * 1024u * 1024u; }
static int vm_get_exec_filename(uint16_t *out) { MRE_TRACE("vm_get_exec_filename");
	if (!out) return -1;
	unmap_path(app_path, out, MAXPATH);
	return 0;
}

/* ---------- caractères ---------- */

enum { CS_ASCII = 1, CS_GB2312 = 25, CS_UTF16LE = 35, CS_UTF8 = 37, CS_UCS2 = 38 };

static int vm_ascii_to_ucs2(uint16_t *dst, int size, const char *src) { MRE_TRACE("vm_ascii_to_ucs2");
	int n = 0, max = size / 2 - 1;
	if (!dst || !src || max < 0) return -1;
	while (src[n] && n < max) { dst[n] = (uint8_t)src[n]; n++; }
	dst[n] = 0;
	return 0;
}
static int vm_ucs2_to_ascii(char *dst, int size, const uint16_t *src) { MRE_TRACE("vm_ucs2_to_ascii");
	int n = 0;
	if (!dst || !src || size < 1) return -1;
	while (src[n] && n < size - 1) { dst[n] = src[n] < 0x80 ? (char)src[n] : '?'; n++; }
	dst[n] = 0;
	return 0;
}
/* GB2312 : seuls les 128 premiers codes (ASCII) sont convertis, le reste devient « ? » (pas de table chinoise) */
static int vm_gb2312_to_ucs2(uint16_t *dst, int size, const char *src) { MRE_TRACE("vm_gb2312_to_ucs2"); return vm_ascii_to_ucs2(dst, size, src); }
static int vm_ucs2_to_gb2312(char *dst, int size, const uint16_t *src) { MRE_TRACE("vm_ucs2_to_gb2312"); return vm_ucs2_to_ascii(dst, size, src); }

static int vm_chset_convert(int from, int to, const char *src, char *dst, int dsize) { MRE_TRACE("vm_chset_convert");
	uint32_t cp;
	int si = 0, di = 0;
	if (!src || !dst || dsize < 2) return -1;
	if (!(from == CS_ASCII || from == CS_GB2312 || from == CS_UTF8 || from == CS_UCS2 || from == CS_UTF16LE)) return -2;
	if (!(to == CS_ASCII || to == CS_GB2312 || to == CS_UTF8 || to == CS_UCS2 || to == CS_UTF16LE)) return -3;
	for (;;) {
		if (from == CS_UCS2 || from == CS_UTF16LE) { cp = (uint8_t)src[si] | ((uint32_t)(uint8_t)src[si + 1] << 8); si += 2; }
		else if (from == CS_UTF8) {
			uint8_t c = (uint8_t)src[si++];
			if (c < 0x80) cp = c;
			else if ((c & 0xE0) == 0xC0) { cp = ((uint32_t)(c & 0x1F) << 6) | ((uint8_t)src[si] & 0x3F); si++; }
			else if ((c & 0xF0) == 0xE0) { cp = ((uint32_t)(c & 0x0F) << 12) | (((uint32_t)(uint8_t)src[si] & 0x3F) << 6) | ((uint8_t)src[si + 1] & 0x3F); si += 2; }
			else cp = '?';
		} else { uint8_t c = (uint8_t)src[si++]; cp = c < 0x80 ? c : '?'; }
		if (to == CS_UCS2 || to == CS_UTF16LE) {
			if (di + 2 > dsize) return -4;
			dst[di++] = (char)(cp & 255); dst[di++] = (char)((cp >> 8) & 255);
		} else if (to == CS_UTF8) {
			if (cp < 0x80) { if (di + 1 > dsize) return -4; dst[di++] = (char)cp; }
			else if (cp < 0x800) { if (di + 2 > dsize) return -4; dst[di++] = (char)(0xC0 | (cp >> 6)); dst[di++] = (char)(0x80 | (cp & 0x3F)); }
			else { if (di + 3 > dsize) return -4; dst[di++] = (char)(0xE0 | (cp >> 12)); dst[di++] = (char)(0x80 | ((cp >> 6) & 0x3F)); dst[di++] = (char)(0x80 | (cp & 0x3F)); }
		} else {
			if (di + 1 > dsize) return -4;
			dst[di++] = cp < 0x80 ? (char)cp : '?';
		}
		if (cp == 0) return 0;
		if (di >= dsize) { if (to == CS_UCS2 || to == CS_UTF16LE) { dst[dsize - 2] = dst[dsize - 1] = 0; } else dst[dsize - 1] = 0; return 0; }
	}
}

/* ---------- réseau (stubs : pas de pile TCP/IP sur le matériel nu) ---------- */

#define MAX_SOCKETS 4
static int sock_used[MAX_SOCKETS] = {0};

/* Pas de pile TCP/IP : toute connexion échoue franchement (valeur négative), comme un téléphone hors réseau. */
static int vm_tcp_connect(const char *host, int port, int apn, void *cb) { MRE_TRACE("vm_tcp_connect");
	(void)host; (void)port; (void)apn; (void)cb;
	mre_log("vm_tcp_connect: no network");
	return -1;
}
static void vm_tcp_close(int handle) { MRE_TRACE("vm_tcp_close"); (void)handle; }
static int vm_tcp_read(int handle, void *buf, int len) { MRE_TRACE("vm_tcp_read"); (void)handle; (void)buf; (void)len; return -1; }
static int vm_tcp_write(int handle, void *buf, int len) { MRE_TRACE("vm_tcp_write"); (void)handle; (void)buf; (void)len; return -1; }
static int vm_udp_create(int port, int apn, void *cb, int loopback) { MRE_TRACE("vm_udp_create"); (void)port; (void)apn; (void)cb; (void)loopback; return -1; }
static int vm_udp_close(int hdl) { MRE_TRACE("vm_udp_close"); (void)hdl; return 0; }
static int vm_udp_sendto(int hdl, const void *buf, int len, const void *addr) { MRE_TRACE("vm_udp_sendto"); (void)hdl; (void)buf; (void)len; (void)addr; return -1; }
static int vm_udp_recvfrom(int hdl, void *buf, int len, void *addr) { MRE_TRACE("vm_udp_recvfrom"); (void)hdl; (void)buf; (void)len; (void)addr; return -1; }

/* ---------- téléphone ---------- */

static int vm_has_sim_card(void) { MRE_TRACE("vm_has_sim_card"); return 0; }
static int vm_sim_max_card_count(void) { MRE_TRACE("vm_sim_max_card_count"); return 1; }
static int vm_get_sim_card_status(int card_id) { MRE_TRACE("vm_get_sim_card_status"); (void)card_id; return 0; }		/* VM_SIM_STATE_VACANT */
/* SDK : vm_get_imei() RENVOIE un pointeur sur une chaîne (comme MREmu) ; l'ancienne version écrivait dans r0 (= n'importe quoi) */
static char *vm_get_imei(void) { MRE_TRACE("vm_get_imei"); static char imei[] = "000000000000000"; return imei; }
static int g_volume = 5;
static int vm_get_volume(void) { MRE_TRACE("vm_get_volume"); return g_volume; }
static void vm_set_volume(int v) { MRE_TRACE("vm_set_volume"); g_volume = v < 0 ? 0 : v > 6 ? 6 : v; mre_audio_set_volume(g_volume * 100 / 6); }
static int vm_is_support_wifi(void) { MRE_TRACE("vm_is_support_wifi"); return 0; }
static int vm_wifi_is_connected(void) { MRE_TRACE("vm_wifi_is_connected"); return 0; }
static int vm_get_battery_level(void) { MRE_TRACE("vm_get_battery_level"); return 80; }
/* SDK : sans argument (l'ancienne version prenait une durée) */
static void vm_vibrator_on(void) { MRE_TRACE("vm_vibrator_on"); }
static void vm_vibrator_off(void) { MRE_TRACE("vm_vibrator_off"); }
/* petites fonctions système (valeurs de MREmu : anglais, une SIM, pas d'appli installée, opérateur « 00000 ») */
static int vm_get_sys_scene(void) { MRE_TRACE("vm_get_sys_scene"); return 0; }
static int vm_get_language(void) { MRE_TRACE("vm_get_language"); return 2; }			/* ENGLISH */
static int vm_sim_get_active_sim_card(void) { MRE_TRACE("vm_sim_get_active_sim_card"); return 1; }
static char *vm_get_imsi(void) { MRE_TRACE("vm_get_imsi"); static char imsi[] = "000000000000000"; return imsi; }
static int vm_query_operator_code(char *buffer, unsigned size) { MRE_TRACE("vm_query_operator_code"); if (!buffer || size <= 3) return -1; strcpy(buffer, "00000"); return 0; }
static int vm_appmgr_get_installed_list(int flag, void *list, unsigned *num) { MRE_TRACE("vm_appmgr_get_installed_list"); (void)flag; (void)list; if (num) *num = 0; return 0; }
static int vm_appmgr_get_install_info(unsigned id, void *info) { MRE_TRACE("vm_appmgr_get_install_info"); (void)id; (void)info; return -1; }
static int vm_appmgr_is_support_launcher(void) { MRE_TRACE("vm_appmgr_is_support_launcher"); return 0; }
static int vm_font_set_font_size(int size) { MRE_TRACE("vm_font_set_font_size"); (void)size; return 0; }	/* VM_GDI_SUCCEED : une seule police */
static int vm_kbd_set_mode(unsigned char mode) { MRE_TRACE("vm_kbd_set_mode"); (void)mode; return 0; }
static int vm_res_init(void) { MRE_TRACE("vm_res_init"); return 0; }
static int vm_res_deinit(void) { MRE_TRACE("vm_res_deinit"); return 0; }
/* vm_vsprintf(buf, fmt, va_list) : la liste d'arguments vient de l'appli (même ABI) */
static int vm_vsprintf(char *buf, const char *fmt, va_list args) { MRE_TRACE("vm_vsprintf"); return buf && fmt ? vsnprintf(buf, 2048, fmt, args) : -1; }

static int vm_get_mre_version(void) { MRE_TRACE("vm_get_mre_version"); return 0x010000; }

/* ressources : SDK = vm_load_resource(nom, &taille) renvoie un tampon alloué par vm_malloc (l'appli le libère avec vm_free),
 * NULL si la ressource n'existe pas. Noms comparés sans tenir compte de la casse, comme MREmu. */
extern void *mre_app_malloc(int size);

static void *vm_load_resource(const char *res_name, int *res_size) { MRE_TRACE("vm_load_resource");
	vxp_t *v = mre_get_current_vxp();
	uint32_t i;
	if (!v || !v->res_index || !res_name) return NULL;
	for (i = 0; i < v->res_count; i++) {
		if (!strcasecmp(v->res_index[i].name, res_name)) {
			void *p = mre_app_malloc((int)v->res_index[i].size);
			if (!p) return NULL;
			memcpy(p, v->res_index[i].data, v->res_index[i].size);
			if (res_size) *res_size = (int)v->res_index[i].size;
			return p;
		}
	}
	return NULL;
}
/* MREmu : renvoie simplement 0 (pas d'en-tête de ressources à fournir) */
static int vm_get_res_header(void) { MRE_TRACE("vm_get_res_header"); return 0; }
/* SDK : vm_get_language_ssc(char *ssc) écrit le code de langue (MREmu : « *#0044# ») ; l'ancienne version écrivait via r1 */
static int vm_get_language_ssc(char *ssc) { MRE_TRACE("vm_get_language_ssc");
	if (!ssc) return -1;
	strcpy(ssc, "*#0044#");
	return 0;
}

/* ---------- son : WAV PCM et MIDI (synthé simple), voir mreaudio.c ; MP3/AMR/AAC : pas de décodeur -> échec franc ---------- */
#define AUDIO_MAX_FILE (2 * 1024 * 1024)
static int audio_from_file(const uint16_t *filename, int repeat, void *cb) {
	char path[MAXPATH];
	FILE *f;
	long size;
	uint8_t *buf;
	int r;
	if (!filename || map_path(filename, path, sizeof(path)) < -1) return -1;
	mrp_fallback(path, sizeof(path));
	f = FS_FOPEN(path, "rb");
	if (!f) return -1;
	fseek(f, 0, SEEK_END); size = ftell(f); fseek(f, 0, SEEK_SET);
	if (size < 12 || size > AUDIO_MAX_FILE || !(buf = (uint8_t *)malloc((size_t)size))) { fclose(f); return -1; }
	if (fread(buf, 1, (size_t)size, f) != (size_t)size) { fclose(f); free(buf); return -1; }
	fclose(f);
	r = mre_audio_play(buf, (int)size, repeat, cb, buf);
	if (r < 0) free(buf);
	return r;
}
/* SDK : VM_AUDIO_SUCCEED = 0, VM_AUDIO_FAILED = -1 */
static int vm_audio_play_file(const uint16_t *filename, void *cb) { MRE_TRACE("vm_audio_play_file"); return audio_from_file(filename, 1, cb) < 0 ? -1 : 0; }
static int vm_audio_play_file_ex(const uint16_t *filename, unsigned start, unsigned path, void *cb) { MRE_TRACE("vm_audio_play_file_ex"); (void)start; (void)path; return audio_from_file(filename, 1, cb) < 0 ? -1 : 0; }
static int vm_audio_play_bytes(void *data, unsigned len, uint8_t format, unsigned start, unsigned path, void *cb) { MRE_TRACE("vm_audio_play_bytes");
	(void)format; (void)start; (void)path;
	return mre_audio_play((const uint8_t *)data, (int)len, 1, cb, NULL) < 0 ? -1 : 0;
}
static int vm_audio_play_bytes_no_block(void *data, unsigned len, uint8_t format, unsigned path, void *cb) { MRE_TRACE("vm_audio_play_bytes_no_block");
	(void)format; (void)path;
	return mre_audio_play((const uint8_t *)data, (int)len, 1, cb, NULL) < 0 ? -1 : 0;
}
static int vm_audio_stop(void *cb) { MRE_TRACE("vm_audio_stop"); (void)cb; mre_audio_stop_wav(); return 0; }
static int vm_audio_stop_all(void) { MRE_TRACE("vm_audio_stop_all"); mre_audio_stop_all(); return 0; }
static int vm_audio_pause(void *cb) { MRE_TRACE("vm_audio_pause"); (void)cb; mre_audio_pause(0, 1); return 0; }
static int vm_audio_resume(void *cb) { MRE_TRACE("vm_audio_resume"); (void)cb; mre_audio_pause(0, 0); return 0; }
static int vm_audio_get_time(void) { MRE_TRACE("vm_audio_get_time"); return mre_audio_time_ms(0); }
static int vm_audio_is_app_playing(void) { MRE_TRACE("vm_audio_is_app_playing"); return mre_audio_playing(); }
/* Le SDK permet à l'appli de fournir ses ressources MIDI par ID. MREmu appelle
 * ce fournisseur dans le contexte de l'appli ; on fait de même, synchroniquement,
 * et le tampon reste propriété de l'appli pendant la lecture. */
static void vm_reg_res_provider(uint8_t *(*fp)(int resid, int *len)) {
	MRE_TRACE("vm_reg_res_provider");
	app_res_provider = fp;
}
static const uint8_t *midi_resource(int resid, int *len) {
	if (!app_res_provider || !len) return NULL;
	*len = 0;
#ifdef MRE_HOST_TEST
	return app_res_provider(resid, len);
#else
	{
		uint32_t ptr = mre_guest_call((void *)app_res_provider, (uint32_t)resid,
		                              (uint32_t)(uintptr_t)len, 0);
		return (const uint8_t *)(uintptr_t)ptr;
	}
#endif
}
/* Format inconnu (AMR, MP3, formats Gameloft...) : on ne le joue pas, mais on renvoie « succès » : les jeux testent le retour et plantent (NULL) s'il est négatif. */
static int midi_bytes_result(const uint8_t *buf, int len, int repeat, void *cb) {
	static char once;
	if (mre_audio_play(buf, len, repeat, cb, NULL) >= 0) return 1;
	if (!once && buf && len >= 4) {
		char b[40];
		once = 1;
		snprintf(b, sizeof(b), "audio fmt? %02X%02X%02X%02X len=%d", buf[0], buf[1], buf[2], buf[3], len);
		mre_log(b);
	}
	return 1;
}
static int vm_midi_play_by_bytes(void *buf, int len, int repeat, void *cb) { MRE_TRACE("vm_midi_play_by_bytes"); return midi_bytes_result((const uint8_t *)buf, len, repeat, cb); }
static int vm_midi_play_by_bytes_ex(void *buf, int len, unsigned start, int repeat, unsigned path, void *cb) { MRE_TRACE("vm_midi_play_by_bytes_ex");
	(void)start; (void)path;
	(void)mre_audio_play((const uint8_t *)buf, len, repeat, cb, NULL);
	return 1;
}
static int vm_midi_play(int resid, int repeat, void *cb) {
	int len = 0;
	const uint8_t *data;
	MRE_TRACE("vm_midi_play");
	data = midi_resource(resid, &len);
	if (!data || len <= 0) return -1;
	return mre_audio_play(data, len, repeat, cb, NULL) < 0 ? -1 : 1;
}
static int vm_midi_play_ex(int resid, unsigned start, int repeat, unsigned path, void *cb) {
	(void)start; (void)path;
	MRE_TRACE("vm_midi_play_ex");
	return vm_midi_play(resid, repeat, cb);
}
static void vm_midi_stop(int handle) { MRE_TRACE("vm_midi_stop"); (void)handle; mre_audio_stop_midi(); }
static void vm_midi_stop_all(void) { MRE_TRACE("vm_midi_stop_all"); mre_audio_stop_midi(); }
static int vm_midi_pause(int handle) { MRE_TRACE("vm_midi_pause"); (void)handle; mre_audio_pause(1, 1); return 0; }
static int vm_midi_resume(int handle) { MRE_TRACE("vm_midi_resume"); (void)handle; mre_audio_pause(1, 0); return 0; }
static int vm_midi_get_time(int handle, unsigned *t) { MRE_TRACE("vm_midi_get_time"); (void)handle; if (t) *t = (unsigned)mre_audio_time_ms(1); return 0; }
static int audio_ok(void) { return 0; }

/* vm_get_vm_tag(nom_fichier, n° de tag, tampon, &taille) : lit un tag de la fin d'un .vxp (comme MREmu Tags.cpp).
 * Retours du SDK : 1 = trouvé, -1 tampon trop petit, -3 absent, -4 fichier illisible, 0 erreur. Tampon NULL : renvoie 1 et la taille du tag dans *buf_size. « @adresse » (ROM) non géré. */
static int vm_get_vm_tag_impl(const uint16_t *filename, int tag_num, void *buf, int *buf_size) {
	char path[MAXPATH];
	FILE *f;
	uint8_t w[8];
	long fsize, pos;
	uint32_t id, sz, toff;
	if (!filename || !buf_size) return 0;
	if (filename[0] == '@') return 0;
	if (map_path(filename, path, sizeof(path)) < -1) return -4;
	f = FS_FOPEN(path, "rb");
	if (!f && app_path[0]) {		/* même nom de fichier que l'appli lancée mais chemin illisible : on lit l'appli elle-même */
		char d1[MAXPATH], n1[MAXPATH], d2[MAXPATH], n2[MAXPATH];
		split_path(path, d1, sizeof(d1), n1, sizeof(n1)); split_path(app_path, d2, sizeof(d2), n2, sizeof(n2));
		if (!strcasecmp(n1, n2)) f = FS_FOPEN(app_path, "rb");
	}
	if (!f) return -4;
	fseek(f, 0, SEEK_END); fsize = ftell(f);
	if (fsize < 12) { fclose(f); return -4; }
	fseek(f, fsize - 12, SEEK_SET);
	if (fread(w, 1, 4, f) != 4) { fclose(f); return -4; }
	toff = (uint32_t)w[0] | ((uint32_t)w[1] << 8) | ((uint32_t)w[2] << 16) | ((uint32_t)w[3] << 24);
	if ((long)toff >= fsize - 12) { fclose(f); return -4; }
	pos = (long)toff;
	for (;;) {
		if (pos + 8 >= fsize) { fclose(f); return 0; }
		fseek(f, pos, SEEK_SET);
		if (fread(w, 1, 8, f) != 8) { fclose(f); return 0; }
		id = (uint32_t)w[0] | ((uint32_t)w[1] << 8) | ((uint32_t)w[2] << 16) | ((uint32_t)w[3] << 24);
		sz = (uint32_t)w[4] | ((uint32_t)w[5] << 8) | ((uint32_t)w[6] << 16) | ((uint32_t)w[7] << 24);
		pos += 8;
		if (pos + (long)sz >= fsize) { fclose(f); return 0; }
		if ((int)id == tag_num) break;
		if (!id) { fclose(f); return -3; }
		pos += (long)sz;
	}
	if (!buf) { fclose(f); *buf_size = (int)sz; return 1; }		/* tampon NULL = « donne-moi seulement la taille » (les jeux Gameloft lisent ainsi le tag 5, la version du SDK) */
	if (*buf_size < (int)sz) { fclose(f); return -1; }
	if (sz && fread(buf, 1, sz, f) != sz) { fclose(f); return -4; }
	fclose(f);
	*buf_size = (int)sz;
	return 1;
}

static int vm_get_vm_tag(const uint16_t *filename, int tag_num, void *buf, int *buf_size) { MRE_TRACE("vm_get_vm_tag");
	static int nlog;
	int in = buf_size ? *buf_size : -99, r = vm_get_vm_tag_impl(filename, tag_num, buf, buf_size);
	if (nlog < 6) {		/* diagnostic : quel tag les jeux Gameloft demandent-ils avant de planter sur strlen(NULL) ? */
		char b[44];
		nlog++;
		snprintf(b, sizeof(b), "tag %d buf=%d -> %d sz=%d", tag_num, in, r, buf_size ? *buf_size : -99);
		mre_log(b);
	}
	return r;
}

/* ---------- accès pour les autres modules (sélecteurs, images depuis un fichier) ---------- */
int mrefs_map(const uint16_t *w, char *out, int size) { return map_path(w, out, size); }
void mrefs_unmap(const char *p, uint16_t *w, int max) { unmap_path(p, w, max); }
int mrefs_exists(const uint16_t *w, char *out, int size) {
	if (!w || map_path(w, out, size) < -1) return 0;
	return exists(out);
}
uint8_t *mrefs_read_file(const uint16_t *w, int *len) {
	char p[MAXPATH];
	FILE *f;
	long n;
	uint8_t *b;
	if (!w || !len) return NULL;
	map_path(w, p, sizeof(p));
	f = FS_FOPEN(p, "rb");
	if (!f) return NULL;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (n <= 0 || n > 8 * 1024 * 1024) { fclose(f); return NULL; }
	b = (uint8_t *)malloc((size_t)n);
	if (!b || (long)fread(b, 1, (size_t)n, f) != n) { free(b); fclose(f); return NULL; }
	fclose(f);
	*len = (int)n;
	return b;
}

#define A(n) { #n, (void *)n }
const mre_api_t mrefs_table[] = {
	A(vm_reg_res_provider), A(vm_midi_play_by_bytes), A(vm_midi_play_by_bytes_ex), A(vm_midi_play), A(vm_midi_play_ex),
	A(vm_midi_pause), A(vm_midi_resume), A(vm_midi_stop), A(vm_midi_stop_all), A(vm_midi_get_time),
	A(vm_audio_play_file), A(vm_audio_play_file_ex), A(vm_audio_play_bytes), A(vm_audio_play_bytes_no_block),
	A(vm_audio_stop), A(vm_audio_stop_all), A(vm_audio_pause), A(vm_audio_resume), A(vm_audio_get_time), A(vm_audio_is_app_playing),
	{ "vm_audio_suspend_bg_play", (void *)audio_ok }, { "vm_audio_resume_bg_play", (void *)audio_ok },
	{ "vm_switch_power_saving_mode", (void *)audio_ok },
	A(vm_file_open), A(vm_file_close), A(vm_file_read), A(vm_file_write), A(vm_file_commit), A(vm_file_seek), A(vm_file_tell),
	A(vm_file_is_eof), A(vm_file_getfilesize), A(vm_file_delete), A(vm_file_rmdir), A(vm_file_mkdir), A(vm_file_copy),
	A(vm_file_rename), A(vm_file_get_attributes), A(vm_file_set_attributes),
	A(vm_find_first_ext), A(vm_find_next_ext), A(vm_find_close_ext), A(vm_find_first), A(vm_find_next), A(vm_find_close),
	A(vm_get_removable_driver), { "vm_get_removeable_driver", (void *)vm_get_removable_driver }, A(vm_get_system_driver),
	A(vm_get_disk_free_space), A(vm_get_exec_filename),
	A(vm_ascii_to_ucs2), A(vm_ucs2_to_ascii), A(vm_gb2312_to_ucs2), A(vm_ucs2_to_gb2312), A(vm_chset_convert),
	A(vm_tcp_connect), A(vm_tcp_close), A(vm_tcp_read), A(vm_tcp_write),
	A(vm_udp_create), A(vm_udp_close), A(vm_udp_sendto), A(vm_udp_recvfrom),
	A(vm_has_sim_card), A(vm_sim_max_card_count), A(vm_get_sim_card_status), A(vm_get_imei), A(vm_get_volume), A(vm_set_volume),
	A(vm_is_support_wifi), A(vm_wifi_is_connected), A(vm_get_battery_level),
	A(vm_vibrator_on), A(vm_vibrator_off),
	A(vm_get_mre_version),
	A(vm_get_sys_scene), A(vm_get_language), A(vm_sim_get_active_sim_card), A(vm_get_imsi), A(vm_query_operator_code),
	A(vm_appmgr_get_installed_list), A(vm_appmgr_get_install_info), A(vm_appmgr_is_support_launcher),
	A(vm_font_set_font_size), A(vm_kbd_set_mode), A(vm_res_init), A(vm_res_deinit), A(vm_vsprintf),
	A(vm_get_vm_tag), A(vm_load_resource), A(vm_get_res_header), A(vm_get_language_ssc),
};
const int mrefs_table_n = (int)(sizeof(mrefs_table) / sizeof(mrefs_table[0]));

void mrefs_shutdown(void) {
	int i;
	for (i = 0; i < MAX_FILES; i++) if (files[i]) { fclose(files[i]); files[i] = NULL; }
	for (i = 0; i < MAX_FINDS; i++) if (finds[i]) vm_find_close_ext(i + 1);
	flush_fat();
}
