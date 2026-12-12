#ifndef _LOADROM_H_
#define _LOADROM_H_

/* Function prototypes */
int load_rom(char *filename);
extern char game_name[PATH_MAX];
/* case insensitive check of the file name extension ("gg", without dot) */
int rom_ext_is(const char *name, const char *ext);

#endif /* _LOADROM_H_ */
