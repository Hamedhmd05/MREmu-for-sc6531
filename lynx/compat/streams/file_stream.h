/* Remplace libretro-common/streams/file_stream.h au-dessus de stdio (fopen/fread... de la libc de fpdoom). */
#ifndef COMPAT_FILE_STREAM_H
#define COMPAT_FILE_STREAM_H
#include <stdio.h>
#include "../libretro.h"
typedef FILE RFILE;
#ifdef LX_HOST_TEST
extern "C" FILE *lx_host_fopen(const char *path, const char *mode);	/* définie par le banc de test */
#define LX_FOPEN lx_host_fopen
#else
#define LX_FOPEN fopen
#endif
static inline RFILE *filestream_open(const char *path, unsigned mode, unsigned hints) {
	(void)hints;
	return LX_FOPEN(path, mode == RETRO_VFS_FILE_ACCESS_WRITE ? "wb" : "rb");
}
static inline int filestream_seek(RFILE *f, long off, int whence) {
	return fseek(f, off, whence == RETRO_VFS_SEEK_POSITION_END ? SEEK_END : whence == RETRO_VFS_SEEK_POSITION_CURRENT ? SEEK_CUR : SEEK_SET);
}
static inline long filestream_tell(RFILE *f) { return ftell(f); }
static inline long filestream_read(RFILE *f, void *p, long n) { return (long)fread(p, 1, (size_t)n, f); }
static inline long filestream_write(RFILE *f, const void *p, long n) { return (long)fwrite(p, 1, (size_t)n, f); }
static inline int filestream_close(RFILE *f) { return fclose(f); }
#endif
