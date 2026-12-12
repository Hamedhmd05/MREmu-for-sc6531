/*
 * smswrap.c - enveloppe du cœur SMS Plus (Master System, Game Gear, SG-1000), depuis retro-go (GPL-2.0).
 * Image : pixels 8 bits indexés + palette RGB565 (la conversion se fait à l'affichage, pendant la mise à l'échelle).
 * Audio : sortie 16-bit mono via port_audio_hw.c (SC6531DA VBC/DMA).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "shared.h"
#include "smswrap.h"
#include "port_audio.h"

#ifdef SM_HOST_TEST
extern FILE *sm_host_fopen(const char *path, const char *mode);	/* banc de test : chemins FAT -> dossier */
#define SM_FOPEN sm_host_fopen
#else
#define SM_FOPEN fopen
#endif

static const char *last_err = "";
static uint8_t *pixels;			/* 256 x 288 : assez pour toutes les hauteurs */
static uint16_t palette[256];		/* RGB565 natif */
static uint16_t pal_be[256];		/* palette du cœur : octets inversés */
static int opened;
static char sram_path[256];

/* Audio state */
static int audio_initialized = 0;
static int16_t *mono_mix_buffer = NULL;
static int mono_mix_buffer_size = 0;

/* Custom mixer callback: converts stereo output to mono and writes to audio backend */
static void smswrap_mixer_callback(int16 **stream, int16 **output, int length)
{
    /* First, call the default stereo mixer to fill output buffers */
    sound_mixer_callback(stream, output, length);

    /* Ensure mono mix buffer is large enough */
    if (mono_mix_buffer_size < length) {
        if (mono_mix_buffer) free(mono_mix_buffer);
        mono_mix_buffer = (int16_t *)malloc(length * sizeof(int16_t));
        mono_mix_buffer_size = length;
        if (!mono_mix_buffer) return;
    }

    /* Mix stereo to mono: (L + R) / 2 */
    for (int i = 0; i < length; i++) {
        int32_t mixed = (int32_t)output[0][i] + (int32_t)output[1][i];
        mono_mix_buffer[i] = (int16_t)(mixed >> 1);
    }

    /* Write to audio backend */
    port_audio_write(mono_mix_buffer, length);
}

const char *sm_error(void) { return last_err; }

/* CRC32 zlib (table de 16 entrées : petite et assez rapide pour une ROM) */
uint32_t fp_crc32(uint32_t crc, const void *buf, size_t len) {
	static const uint32_t t[16] = {
		0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
		0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c, 0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c };
	const uint8_t *p = (const uint8_t *)buf;
	crc = ~crc;
	while (len--) {
		crc ^= *p++;
		crc = (crc >> 4) ^ t[crc & 15];
		crc = (crc >> 4) ^ t[crc & 15];
	}
	return ~crc;
}

/* "/sms/Long Game.sms" + "STA" -> "/sms/LONGG7F.STA" (nom 8.3 : l'écriture FAT ne gère pas les noms longs) */
void sm_sibling(const char *rom, const char *ext, char *out, int size) {
	const char *base = strrchr(rom, '/');
	const char *dot;
	char name[16];
	int n = 0, i, len, dirlen;
	unsigned h = 5381;
	base = base ? base + 1 : rom;
	dot = strrchr(base, '.');
	len = dot ? (int)(dot - base) : (int)strlen(base);
	for (i = 0; i < len; i++) h = h * 33 + (unsigned char)base[i];
	for (i = 0; i < len && n < 8; i++) {
		unsigned c = (unsigned char)base[i];
		if (c >= 'a' && c <= 'z') c -= 32;
		if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_') name[n++] = (char)c;
	}
	if (len > n || n == 0) {
		static const char hex[] = "0123456789ABCDEF";
		if (n > 5) n = 5;
		name[n++] = hex[(h >> 8) & 15];
		name[n++] = hex[(h >> 4) & 15];
		name[n++] = hex[h & 15];
	}
	name[n] = 0;
	dirlen = (int)(base - rom);
	if (dirlen + n + 1 + (int)strlen(ext) + 1 > size) { out[0] = 0; return; }
	memcpy(out, rom, (size_t)dirlen);
	memcpy(out + dirlen, name, (size_t)n);
	out[dirlen + n] = '.';
	strcpy(out + dirlen + n + 1, ext);
}

static void save_sram(void) {
	FILE *f;
	if (!opened || !cart.sram || !sms.save || !sram_path[0]) return;
	f = SM_FOPEN(sram_path, "wb");
	if (!f) return;
	fwrite(cart.sram, 1, 0x8000, f);
	fclose(f);
}

static void sync_palette(void) {
	if (render_copy_palette(pal_be)) {
		int i;
		for (i = 0; i < 256; i++) palette[i] = (uint16_t)((pal_be[i] << 8) | (pal_be[i] >> 8));
	}
}

int sm_open(const char *path) {
	const char *e = strrchr(path, '.');
	FILE *f;
	long size;
	uint8_t *buf;
	uint32_t crc;
	sm_close();
	last_err = "";
	if (!pixels) {
		pixels = (uint8_t *)malloc((size_t)SM_PITCH * 288);
		if (!pixels) { last_err = "Out of memory"; return -3; }
	}
	memset(pixels, 0, (size_t)SM_PITCH * 288);
	f = SM_FOPEN(path, "rb");
	if (!f) { last_err = "Cannot open file"; return -1; }
	fseek(f, 0, SEEK_END);
	size = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (size < 1024 || size > 4 * 1024 * 1024) { fclose(f); last_err = "Not a valid ROM size"; return -2; }
	if (size > 0x4000 && ((size / 512) & 1)) { fseek(f, 512, SEEK_SET); size -= 512; }	/* en-tête de copieur */
	{
		long bufsize = size < 0x4000 ? 0x4000 : size;
		buf = (uint8_t *)malloc((size_t)bufsize);
		if (!buf) { fclose(f); last_err = "Out of memory"; return -3; }
		memset(buf, 0, (size_t)bufsize);
		if (fread(buf, 1, (size_t)size, f) != (size_t)size) { free(buf); fclose(f); last_err = "Read error"; return -1; }
		fclose(f);
		system_reset_config();
		option.sndrate = 22050;		/* 22050 Hz : taux natif SMS Plus, supporté par SC6531DA */
		option.overscan = 0;
		option.extra_gg = 0;
		option.tms_pal = 0;
		option.console = 0;
		if (e && !strcasecmp(e, ".sg")) option.console = 5;
		else if (e && !strcasecmp(e, ".gg")) option.console = 3;		/* Game Gear, même sans en-tête */
		crc = fp_crc32(0, buf, (size_t)size);
		(void)crc;
		if (!load_rom(buf, (int)bufsize, (int)size)) { free(buf); last_err = "ROM rejected"; return -2; }
	}
	bitmap.width = SMS_WIDTH;
	bitmap.height = 288;
	bitmap.pitch = SM_PITCH;
	bitmap.data = pixels;
	system_poweron();

	/* Initialize audio backend */
	if (port_audio_open(option.sndrate) == 0) {
		/* Install custom mixer callback: stereo -> mono -> audio backend */
		snd.mixer_callback = smswrap_mixer_callback;
		audio_initialized = 1;
	}

	sync_palette();
	opened = 1;
	sm_sibling(path, "SAV", sram_path, sizeof(sram_path));
	if (sram_path[0] && cart.sram) {		/* sauvegarde de la cartouche, si elle existe */
		FILE *s = SM_FOPEN(sram_path, "rb");
		if (s) {
			size_t r = fread(cart.sram, 1, 0x8000, s);
			(void)r;
			fclose(s);
			sms.save = 1;
		}
	}
	return 0;
}

void sm_close(void) {
	if (!opened) return;

	/* Shutdown audio backend */
	if (audio_initialized) {
		port_audio_close();
		audio_initialized = 0;
		if (mono_mix_buffer) {
			free(mono_mix_buffer);
			mono_mix_buffer = NULL;
			mono_mix_buffer_size = 0;
		}
	}

	save_sram();
	system_shutdown();
	free(cart.rom);
	free(cart.sram);
	cart.rom = NULL;
	cart.sram = NULL;
	opened = 0;
}

void sm_buttons(unsigned m) {
	uint8 pad = 0, sys = 0;
	if (m & SM_UP) pad |= INPUT_UP;
	if (m & SM_DOWN) pad |= INPUT_DOWN;
	if (m & SM_LEFT) pad |= INPUT_LEFT;
	if (m & SM_RIGHT) pad |= INPUT_RIGHT;
	if (m & SM_B1) pad |= INPUT_BUTTON1;
	if (m & SM_B2) pad |= INPUT_BUTTON2;
	input.pad[0] = pad;
	input.pad[1] = 0;
	if (IS_GG) {
		if (m & SM_START) sys |= INPUT_START;
		if (m & SM_SELECT) sys |= INPUT_PAUSE;
	} else {
		if (m & SM_START) sys |= INPUT_PAUSE;
		if (m & SM_SELECT) sys |= INPUT_START;
	}
	input.system = sys;
}

void sm_run_frame(int skip) {
	if (!opened) return;
	system_frame(skip);
	if (!skip) sync_palette();
}

const uint8_t *sm_pixels(int *x, int *w, int *h) {
	*x = bitmap.viewport.x;
	*w = bitmap.viewport.w;
	*h = bitmap.viewport.h;
	return pixels;
}

const uint16_t *sm_palette(void) { return palette; }
int sm_fps(void) { return sms.display == DISPLAY_NTSC ? FPS_NTSC : FPS_PAL; }
int sm_is_gg(void) { return opened && IS_GG; }
void sm_reset(void) { if (opened) system_reset(); }

int sm_save_state(const char *path) {
	FILE *f;
	if (!opened) return -1;
	f = SM_FOPEN(path, "wb");
	if (!f) { last_err = "Cannot write state file"; return -1; }
	system_save_state(f);
	fclose(f);
	return 0;
}

int sm_load_state(const char *path) {
	FILE *f;
	if (!opened) return -1;
	f = SM_FOPEN(path, "rb");
	if (!f) { last_err = "No saved state"; return -1; }
	system_load_state(f);
	fclose(f);
	sync_palette();
	return 0;
}
