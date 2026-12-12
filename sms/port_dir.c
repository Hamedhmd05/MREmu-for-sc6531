/* Directory listing, for the game list.
 *   - SD card mode (LIBC_SDIO): uses the FAT driver of the FPDoom libc
 *   - HOSTTEST: POSIX (for testing on a PC)
 *   - USB mode: not available (there are no directories, the ROM has to be
 *     given on the command line) */
#include <stdio.h>
#include <string.h>

/* Calls cb(data, name, is_dir) for each entry of the directory (relative to
 * the current directory). A non-zero return from cb stops the listing.
 * Returns 0 on success, -1 if the directory can't be read, -2 if directory
 * listing isn't supported in this build. */
int port_list_dir(const char *path,
		int (*cb)(void *data, const char *name, int is_dir), void *data);

#if defined(LIBC_SDIO) && LIBC_SDIO
#include "microfat.h"

extern fatdata_t fatdata_glob;

struct enum_ctx {
	int (*cb)(void*, const char*, int);
	void *data;
};

static int enum_cb(void *d, fat_entry_t *p, const char *name) {
	struct enum_ctx *x = d;
	unsigned attr = p->entry.attr;
	/* the entry is only valid during the callback, and no other FAT
	 * operation is allowed here */
	if (attr & (FAT_ATTR_HID | FAT_ATTR_SYS)) return 0;
	return x->cb(x->data, name, (attr & FAT_ATTR_DIR) != 0);
}

int port_list_dir(const char *path,
		int (*cb)(void *data, const char *name, int is_dir), void *data) {
	struct enum_ctx x;
	unsigned clust = fat_dir_clust(&fatdata_glob, path);
	if (!clust) return -1;
	x.cb = cb; x.data = data;
	return fat_enum_name(&fatdata_glob, clust, enum_cb, &x) < 0 ? -1 : 0;
}

#elif defined(HOSTTEST)
#include <dirent.h>
#include <sys/stat.h>

int port_list_dir(const char *path,
		int (*cb)(void *data, const char *name, int is_dir), void *data) {
	DIR *d = opendir(path);
	struct dirent *e;
	if (!d) return -1;
	while ((e = readdir(d))) {
		char full[512];
		struct stat st;
		int is_dir = 0;
		snprintf(full, sizeof(full), "%s/%s", path, e->d_name);
		if (!stat(full, &st)) is_dir = S_ISDIR(st.st_mode);
		if (cb(data, e->d_name, is_dir)) break;
	}
	closedir(d);
	return 0;
}

#else

int port_list_dir(const char *path,
		int (*cb)(void *data, const char *name, int is_dir), void *data) {
	(void)path; (void)cb; (void)data;
	return -2;
}
#endif
