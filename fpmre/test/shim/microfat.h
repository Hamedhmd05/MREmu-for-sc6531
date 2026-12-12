/* Maquette de la bibliothèque FAT de fpdoom au-dessus d'un dossier du PC.
 * Elle reprend UNIQUEMENT les appels utilisés par fman.c. Ce n'est pas microfat.c :
 * elle sert à tester la logique de fman (navigation, recherche, signets, images). */
#ifndef SHIM_MICROFAT_H
#define SHIM_MICROFAT_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <strings.h>
#include <time.h>

#define FAT_WRITE 1
#define FAT_ATTR_RO 0x01
#define FAT_ATTR_HID 0x02
#define FAT_ATTR_SYS 0x04
#define FAT_ATTR_DIR 0x10
#define FAT_ATTR_ARC 0x20

typedef struct {
	struct { uint8_t attr; uint32_t size; uint16_t mdate, mtime; } entry;
	char hpath[1024];
} fat_entry_t;
typedef struct { uint8_t *buf; unsigned cnum, csize; int root; } fatdata_t;
typedef FILE fatfile_t;

static fatdata_t fatdata_glob;
static char shim_root[512];
static char shim_dirs[256][1024];
static unsigned shim_ndirs = 1;

/* résout un chemin FAT ("/a/B/c") en chemin hôte, sans tenir compte de la casse */
static int shim_resolve(const char *path, char *out) {
	char cur[1024];
	const char *p = path;
	snprintf(cur, sizeof(cur), "%s", shim_root);
	while (*p) {
		char comp[256]; size_t n = 0; DIR *d; struct dirent *e; int found = 0;
		while (*p == '/') p++;
		if (!*p) break;
		while (*p && *p != '/' && n < sizeof(comp) - 1) comp[n++] = *p++;
		comp[n] = 0;
		d = opendir(cur);
		if (d) {
			while ((e = readdir(d))) if (!strcasecmp(e->d_name, comp)) {
				size_t l = strlen(cur);
				snprintf(cur + l, sizeof(cur) - l, "/%s", e->d_name); found = 1; break;
			}
			closedir(d);
		}
		if (!found) {
			size_t l = strlen(cur);
			snprintf(cur + l, sizeof(cur) - l, "/%s", comp);
			if (*p) { strcpy(out, cur); return -1; }
			strcpy(out, cur); return -1;
		}
	}
	strcpy(out, cur);
	return 0;
}

static int fat_init(fatdata_t *fd, int x) {
	(void)x;
	fd->cnum = 1000000; fd->csize = 8; fd->root = 1;
	strcpy(shim_dirs[0], shim_root);
	return 0;
}
static void fat_flush_buf1(fatdata_t *fd) { (void)fd; }
static void fat_flush_buf2(fatdata_t *fd) { (void)fd; }
static unsigned fat_next_clust(fatdata_t *fd, unsigned c) { (void)fd; (void)c; return 1; }

static void shim_fill(fat_entry_t *p, const char *hp, const struct stat *st) {
	struct tm *tm = localtime(&st->st_mtime);
	memset(p, 0, sizeof(*p));
	snprintf(p->hpath, sizeof(p->hpath), "%s", hp);
	p->entry.attr = S_ISDIR(st->st_mode) ? FAT_ATTR_DIR : FAT_ATTR_ARC;
	p->entry.size = S_ISDIR(st->st_mode) ? 0 : (uint32_t)st->st_size;
	if (tm) {
		p->entry.mdate = (uint16_t)(((tm->tm_year - 80) << 9) | ((tm->tm_mon + 1) << 5) | tm->tm_mday);
		p->entry.mtime = (uint16_t)((tm->tm_hour << 11) | (tm->tm_min << 5) | (tm->tm_sec / 2));
	}
}

static fat_entry_t *fat_find_path(fatdata_t *fd, const char *path) {
	static fat_entry_t ent;
	char hp[1024]; struct stat st;
	(void)fd;
	if (shim_resolve(path, hp) || stat(hp, &st)) return NULL;
	shim_fill(&ent, hp, &st);
	return &ent;
}
static unsigned fat_dir_clust(fatdata_t *fd, const char *path) {
	char hp[1024]; struct stat st; unsigned i;
	(void)fd;
	if (shim_resolve(path, hp) || stat(hp, &st) || !S_ISDIR(st.st_mode)) return 0;
	for (i = 0; i < shim_ndirs; i++) if (!strcmp(shim_dirs[i], hp)) return i + 2;
	if (shim_ndirs >= 256) shim_ndirs = 1;
	snprintf(shim_dirs[shim_ndirs], 1024, "%s", hp);
	return shim_ndirs++ + 2;
}
static unsigned fat_entry_clust(fat_entry_t *p) {
	unsigned i;
	for (i = 0; i < shim_ndirs; i++) if (!strcmp(shim_dirs[i], p->hpath)) return i + 2;
	if (shim_ndirs >= 256) shim_ndirs = 1;
	snprintf(shim_dirs[shim_ndirs], 1024, "%s", p->hpath);
	return shim_ndirs++ + 2;
}
static int fat_enum_name(fatdata_t *fd, unsigned clust, int (*cb)(void *, fat_entry_t *, const char *), void *data) {
	DIR *d; struct dirent *e; char dir[1024];
	(void)fd;
	if (clust < 2 || clust - 2 >= shim_ndirs) return -1;
	snprintf(dir, sizeof(dir), "%s", shim_dirs[clust - 2]);
	d = opendir(dir);
	if (!d) return -1;
	while ((e = readdir(d))) {
		fat_entry_t ent; struct stat st; char hp[1100];
		snprintf(hp, sizeof(hp), "%s/%s", dir, e->d_name);
		if (stat(hp, &st)) continue;
		shim_fill(&ent, hp, &st);
		if (e->d_name[0] == '.' && strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) ent.entry.attr |= FAT_ATTR_HID;
		if (cb(data, &ent, e->d_name)) break;
	}
	closedir(d);
	return 0;
}
static int fat_delete_entry(fatdata_t *fd, fat_entry_t *p) {
	(void)fd;
	return (p->entry.attr & FAT_ATTR_DIR) ? rmdir(p->hpath) : unlink(p->hpath);
}
static int fat_rmdir_check(fatdata_t *fd, unsigned clust) {
	DIR *d; struct dirent *e; int n = 0;
	(void)fd;
	if (clust < 2 || clust - 2 >= shim_ndirs) return 0;
	d = opendir(shim_dirs[clust - 2]);
	if (!d) return 0;
	while ((e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) n++;
	closedir(d);
	return n;
}
static unsigned fat_make_dir(fatdata_t *fd, unsigned parent, const char *name) {
	char hp[1100];
	(void)fd;
	if (parent < 2 || parent - 2 >= shim_ndirs) return 0;
	snprintf(hp, sizeof(hp), "%s/%s", shim_dirs[parent - 2], name);
	if (mkdir(hp, 0777)) return 0;
	return 1;
}
static FILE *fat_fopen(const char *path, const char *mode) {
	char hp[1024];
	int exists = shim_resolve(path, hp) == 0;
	if (!exists && mode[0] == 'r') return NULL;
	return fopen(hp, mode);
}
#define fat_fclose fclose
#define fat_fread fread
#define fat_fwrite fwrite
#define fat_fseek fseek
#endif
