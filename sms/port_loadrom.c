/* ROM loading for FPDoom, replaces loadrom.c/fileio.c of SMS Plus.
 * Same game list and header handling, but without zip/zlib support. */
#include "shared.h"

char game_name[PATH_MAX];

typedef struct {
	uint32 crc;
	int mapper;
	int display;
	int territory;
	const char *name;
} rominfo_t;

static const rominfo_t game_list[] = {
	{ 0x29822980, MAPPER_CODIES, DISPLAY_PAL, TERRITORY_EXPORT, "Cosmic Spacehead" },
	{ 0xB9664AE1, MAPPER_CODIES, DISPLAY_PAL, TERRITORY_EXPORT, "Fantastic Dizzy" },
	{ 0xA577CE46, MAPPER_CODIES, DISPLAY_PAL, TERRITORY_EXPORT, "Micro Machines" },
	{ 0x8813514B, MAPPER_CODIES, DISPLAY_PAL, TERRITORY_EXPORT, "Excellent Dizzy (Proto)" },
	{ 0xAA140C9C, MAPPER_CODIES, DISPLAY_PAL, TERRITORY_EXPORT, "Excellent Dizzy (Proto - GG)" },
	{ 0, 0, 0, 0, NULL },
};

static uint32 crc32_calc(const uint8 *p, unsigned size) {
	static uint32 tab[256];
	uint32 crc = 0xffffffff;
	unsigned i, j;
	if (!tab[1]) {
		for (i = 0; i < 256; i++) {
			uint32 c = i;
			for (j = 0; j < 8; j++) c = c & 1 ? 0xedb88320 ^ (c >> 1) : c >> 1;
			tab[i] = c;
		}
	}
	while (size--) crc = tab[(crc ^ *p++) & 0xff] ^ (crc >> 8);
	return ~crc;
}

int rom_ext_is(const char *name, const char *ext) {
	const char *p = strrchr(name, '.');
	if (!p) return 0;
	for (p++; *p && *ext; p++, ext++) {
		int a = *p, b = *ext;
		if (a >= 'A' && a <= 'Z') a += 32;
		if (a != b) return 0;
	}
	return !*p && !*ext;
}

int load_rom(char *filename) {
	int i;
	long size;
	size_t alloc;
	FILE *fd;

	if (cart.rom) { free(cart.rom); cart.rom = NULL; }
	if (strlen(filename) >= sizeof(game_name)) return 0;

	fd = fopen(filename, "rb");
	if (!fd) return 0;
	fseek(fd, 0, SEEK_END);
	size = ftell(fd);
	fseek(fd, 0, SEEK_SET);

	/* Don't load games smaller than 16K, or ones over 2M (cart.pages is 8-bit) */
	if (size < 0x4000 || size > (2 << 20)) { fclose(fd); return 0; }

	/* round up to 16K pages, at least 32K (the mapper reads 32K at reset) */
	alloc = ((size_t)size + 0x3fff) & ~(size_t)0x3fff;
	if (alloc < 0x8000) alloc = 0x8000;
	cart.rom = malloc(alloc);
	if (!cart.rom) { fclose(fd); return 0; }
	memset(cart.rom, 0, alloc);
	if (fread(cart.rom, 1, size, fd) != (size_t)size) {
		fclose(fd); free(cart.rom); cart.rom = NULL; return 0;
	}
	fclose(fd);
	strcpy(game_name, filename);

	/* Take care of image header, if present */
	if ((size / 512) & 1) {
		size -= 512;
		memmove(cart.rom, cart.rom + 512, size);
		memset(cart.rom + size, 0, alloc - size);
	}

	cart.pages = (size + 0x3fff) / 0x4000;
	cart.crc = crc32_calc(cart.rom, size);

	/* Assign default settings (US NTSC machine) */
	cart.mapper     = MAPPER_SEGA;
	sms.display     = DISPLAY_NTSC;
	sms.territory   = TERRITORY_EXPORT;

	/* Look up mapper in game list */
	for (i = 0; game_list[i].name != NULL; i++) {
		if (cart.crc == game_list[i].crc) {
			cart.mapper     = game_list[i].mapper;
			sms.display     = game_list[i].display;
			sms.territory   = game_list[i].territory;
		}
	}

	/* Figure out game image type: extension first, then ROM header */
	if (rom_ext_is(game_name, "gg"))
		sms.console = CONSOLE_GG;
	else if (rom_ext_is(game_name, "sms"))
		sms.console = CONSOLE_SMS;
	else if (size >= 0x8000 && !memcmp(cart.rom + 0x7ff0, "TMR SEGA", 8) &&
			(cart.rom[0x7fff] >> 4) >= 7 && (cart.rom[0x7fff] >> 4) <= 9)
		sms.console = CONSOLE_GG;
	else
		sms.console = CONSOLE_SMS;

	system_assign_device(PORT_A, DEVICE_PAD2B);
	system_assign_device(PORT_B, DEVICE_PAD2B);

	return 1;
}
