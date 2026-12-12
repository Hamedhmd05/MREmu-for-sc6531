/* Banc d'essai PC pour microfat.c (la vraie bibliothèque de fpdoom, version patchée) sur une image disque :
 *   fat_host IMAGE put NOM TAILLE | get NOM | ls DOSSIER | mkdir NOM | rm NOM
 * Le nom est un chemin « /dossier/nom ». Voir tools/test_fat.py. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static FILE *img;
static uint8_t fatbuf[1024];
#define FAT_READ_SYS \
	if (fseek(img, (long)sector * 512, SEEK_SET) || fread(buf, 1, 512, img) != 512) break;
#define FAT_WRITE_SYS \
	if (fseek(img, (long)sector * 512, SEEK_SET) || fwrite(buf, 1, 512, img) != 512) break;
#include "microfat.h"
#include "fatfile.c"

static int ls_cb(void *d, fat_entry_t *p, const char *name) {
	(void)d;
	printf("%s\t%s\t%u\n", name, (p->entry.attr & FAT_ATTR_DIR) ? "D" : "F", (unsigned)p->entry.size);
	return 0;
}

int main(int argc, char **argv) {
	fatdata_t *fd = &fatdata_glob;
	if (argc < 3) return 2;
	img = fopen(argv[1], "r+b");
	if (!img) { perror("image"); return 2; }
	fd->buf = fatbuf;
	if (fat_init(fd, 0)) { fprintf(stderr, "fat_init failed\n"); return 3; }
	if (!strcmp(argv[2], "put") && argc >= 5) {
		unsigned n = (unsigned)atoi(argv[4]), i;
		fatfile_t *f = fat_fopen(argv[3], "wb");
		if (!f) { puts("ERR open"); return 1; }
		for (i = 0; i < n; i++) { uint8_t c = (uint8_t)(i * 7 + i / 251); if (fat_fwrite(&c, 1, 1, f) != 1) { puts("ERR write"); return 1; } }
		fat_fclose(f); fat_fflush(NULL);
		puts("OK");
	} else if (!strcmp(argv[2], "get") && argc >= 4) {
		fatfile_t *f = fat_fopen(argv[3], "rb");
		unsigned n = 0, sum = 0; int c;
		if (!f) { puts("ERR open"); return 1; }
		while ((c = fat_fgetc(f)) != EOF) { sum = sum * 31 + (unsigned)c; n++; }
		fat_fclose(f);
		printf("%u %u\n", n, sum);
	} else if (!strcmp(argv[2], "ls") && argc >= 4) {
		unsigned c = fat_dir_clust(fd, argv[3]);
		if (!c) { puts("ERR dir"); return 1; }
		fat_enum_name(fd, c, ls_cb, NULL);
	} else if (!strcmp(argv[2], "mkdir") && argc >= 4) {
		fat_entry_t *p = fat_find_path(fd, argv[3]);
		unsigned r;
		if (p) { puts("EXISTS"); return 1; }
		if (!fd->lastname) { puts("ERR path"); return 1; }
		r = fat_make_dir(fd, fd->lastdir, fd->lastname);
		puts(r ? "OK" : "ERR mkdir");
	} else if (!strcmp(argv[2], "rm") && argc >= 4) {
		fat_entry_t *p = fat_find_path(fd, argv[3]);
		if (!p) { puts("ERR none"); return 1; }
		fat_delete_entry(fd, p); fat_flush_buf1(fd); fat_flush_buf2(fd);
		puts("OK");
	} else return 2;
	fat_flush_buf1(fd); fat_flush_buf2(fd);
	fclose(img);
	return 0;
}
