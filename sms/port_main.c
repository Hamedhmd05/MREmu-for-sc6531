/* SMS Plus (Sega Master System / Game Gear emulator by Charles MacDonald,
 * GPL) for FPDoom. Based on the SMS Plus / EZX sources.
 *
 * Started without arguments it shows a list of the games found in the
 * folders games/sms and games/gamegear (SD card mode). With a ROM file name
 * as the argument, it starts that game directly (USB mode).
 *
 * The emulator renders into a 256x240 8-bit bitmap. For each presented frame
 * the visible part is converted to a 160x144 8-bit image (Game Gear: a crop,
 * Master System: 256x192 scaled down), which is then scaled to the LCD by
 * the same scalers as the gnuboy port (scr_update.c). The game list is drawn
 * into the same 160x144 image. No sound. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "syscode.h"
#include "shared.h"
#include "smsplus_keys.h"
#include "sn76489.h"

#define OUT_W 160
#define OUT_H 144
#define BMP_W 256
#define BMP_H 240

/* Palette color indices (used by menu_draw, menu_palette, etc.) */
enum { C_BG, C_FG, C_SEL_BG, C_SEL_FG, C_TITLE_BG, C_TITLE_FG, C_DIM };

/* from scr_update.c */
void* framebuffer_init(unsigned size1);
extern void (*app_pal_update)(int i, int r, int g, int b);
extern void (*app_scr_update)(uint8_t *src, void *dest);
extern uint16_t *framebuf;

/* from port_dir.c */
int port_list_dir(const char *path,
		int (*cb)(void *data, const char *name, int is_dir), void *data);

/* Forward declarations for menu system */
static void menu_draw(void);
static void menu_handle(int key);
static void draw_centered(int row, const char *s, int fg, int bg);
static void menu_palette(void);
static void present_fb(void);
static void show_message(const char *l1, const char *l2, const char *l3);
int port_audio_get_volume(void);
void port_audio_set_volume(int volume);

static uint8_t *fb;		/* OUT_W x OUT_H, goes to scr_update */
static int8_t key_cnt[SK_COUNT];
static uint8_t key_edge[SK_COUNT];	/* pressed since last cleared */
static uint32_t key_time[SK_COUNT];
static uint8_t key_fired[SK_COUNT];
static int exit_req;		/* leave the current game */
static int quit_app;		/* leave the program */
static int in_game;
static uint32_t period;
static int frameskip_max = 3;	/* max frames to skip (menu setting) */

/*--------------------------------------------------------------------------*/
/* SRAM                                                                     */
/*--------------------------------------------------------------------------*/

static void sram_name(char *name) {
	char *p;
	strcpy(name, game_name);
	p = strrchr(name, '.');
	/* keep it a 8.3 name for the FAT driver if there's no extension */
	if (!p || strchr(p, '/')) p = name + strlen(name);
	strcpy(p, ".srm");
}

/* Autosave: when running from the SD card there is no clean way to quit (the
 * phone is usually just powered off), so the cartridge SRAM is saved by
 * itself after it has been changed. */
#define SRAM_QUIET_MS 3000	/* save when unchanged for this long... */
#define SRAM_MAX_MS 30000	/* ...or when it's been changing for this long */
static uint32_t sram_sum;
static uint32_t sram_dirty_start, sram_dirty_last;
static int sram_dirty;

static uint32_t sram_checksum(const uint8 *p) {
	uint32_t h = 2166136261u;
	unsigned i;
	for (i = 0; i < 0x8000; i += 4) {
		h ^= p[i] | p[i + 1] << 8 | p[i + 2] << 16 | (uint32_t)p[i + 3] << 24;
		h *= 16777619u;
		h ^= h >> 15;
	}
	return h;
}

/* Save or load SRAM (called from system.c) */
void system_manage_sram(uint8 *sram, int slot, int mode) {
	char name[PATH_MAX + 8];
	FILE *fd;

	sram_name(name);
	switch (mode) {
	case SRAM_SAVE:
		if (sms.save) {
			fd = fopen(name, "wb");
			if (fd) {
				fwrite(sram, 1, 0x8000, fd);
				fclose(fd);
			}
			sram_sum = sram_checksum(sram);
			sram_dirty = 0;
		}
		break;
	case SRAM_LOAD:
		fd = fopen(name, "rb");
		if (fd) {
			sms.save = 1;
			if (fread(sram, 1, 0x8000, fd) != 0x8000)
				memset(sram, 0, 0x8000);
			fclose(fd);
		} else {
			/* No SRAM file, so initialize memory */
			memset(sram, 0x00, 0x8000);
		}
		sram_sum = sram_checksum(sram);
		sram_dirty = 0;
		break;
	}
}

/* called about once per second */
static void sram_autosave(void) {
	uint32_t now = sys_timer_ms(), sum;
	if (!sms.save) return;
	sum = sram_checksum(cart.sram);
	if (sum != sram_sum) {
		sram_sum = sum;
		if (!sram_dirty) sram_dirty_start = now;
		sram_dirty = 1;
		sram_dirty_last = now;
	}
	if (sram_dirty && (now - sram_dirty_last >= SRAM_QUIET_MS ||
			now - sram_dirty_start >= SRAM_MAX_MS))
		system_manage_sram(cart.sram, SLOT_CART, SRAM_SAVE);
}

/*======================================================================*/
/* Save States                                                          */
/*======================================================================*/

#define SAVESTATE_VERSION  1
#define SAVESTATE_SLOTS    10
#define PSG_CTX_MAX_SIZE   512  /* SN76489 context max size */

typedef struct {
	uint32_t magic;		/* 'SVST' */
	uint32_t version;
	uint32_t crc32;
	/* Emulator state */
	uint32_t frame_count;
	sms_t sms;
	vdp_t vdp;
	cart_t cart;
	Z80_Regs z80;
	snd_t snd;
	/* SN76489 PSG state */
	uint8_t psg_ctx_size;
	uint8_t psg_ctx[PSG_CTX_MAX_SIZE];
} savestate_t;

static char savestate_name[PATH_MAX];
static int savestate_slot = 0;
static int show_menu = 0;

static void savestate_path(char *path, int slot) {
	char *p = strrchr(game_name, '/');
	if (!p) p = game_name;
	else p++;
	snprintf(path, PATH_MAX, "saves/%.8s_%d.svs", p, slot);
}

/* Ensure saves directory exists */
static void savestate_ensure_dir(void) {
	FILE *f = fopen("saves/.keep", "wb");
	if (f) fclose(f);
}

static uint32_t crc32_update(uint32_t crc, const void *data, size_t len) {
	static const uint32_t table[256] = {
		0x00000000,0x77073096,0xEE0E612C,0x990951BA,0x076DC419,0x706AF48F,0xE963A535,0x9E6495A3,
		0x0EDB8832,0x79DCB8A4,0xE0D5E91E,0x97D2D988,0x09B64C2B,0x7EB17CBD,0xE7B82D07,0x90BF1D91,
		0x1DB71064,0x6AB020F2,0xF3B97148,0x84BE41DE,0x1ADAD47D,0x6DDDE4EB,0xF4D4B551,0x83D385C7,
		0x136C9856,0x646BA8C0,0xFD62F97A,0x8A65C9EC,0x14015C4F,0x63066CD9,0xFA0F3D63,0x8D080DF5,
		0x3B6E20C8,0x4C69105E,0xD56041E4,0xA2677172,0x3C03E4D1,0x4B04D447,0xD20D85FD,0xA50AB56B,
		0x35B5A8FA,0x42B2986C,0xDBBBC9D6,0xACBCF940,0x32D86CE3,0x45DF5C75,0xDCD60DCF,0xABD13D59,
		0x26D930AC,0x51DE003A,0xC8D75180,0xBFD06116,0x21B4F4B5,0x56B3C423,0xCFBA9599,0xB8BDA50F,
		0x2802B89E,0x5F058808,0xC60CD9B2,0xB10BE924,0x2F6F7C87,0x58684C11,0xC1611DAB,0xB6662D3D,
		0x76DC4190,0x01DB7106,0x98D220BC,0xEFD5102A,0x71B18589,0x06B6B51F,0x9FBFE4A5,0xE8B8D433,
		0x7807C9A2,0x0F00F934,0x9609A88E,0xE10E9818,0x7F6A0DBB,0x086D3D2D,0x91646C97,0xE6635C0F,
		0x6B6B51F4,0x1C6C6162,0x856530D8,0xF262004E,0x6C0695ED,0x1B01A57B,0x8208F4C1,0xF50FC457,
		0x65B0D9C6,0x12B7E950,0x8BBEB8EA,0xFCB9887C,0x62DD1DDF,0x15DA2D49,0x8CD37CF3,0xFBD44C65,
		0x4DB26158,0x3AB551CE,0xA3BC0074,0xD4BB30E2,0x4ADFA541,0x3DD895D7,0xA4D1C46D,0xD7D6F4FB,
		0x4369E96A,0x346ED9FC,0xAD678846,0xDA60B8D0,0x44042D73,0x33031DE5,0xAA0A4C5F,0xDD0D7CC9,
		0x5005713C,0x270241AA,0xBE0B1010,0xC90C2086,0x5768B525,0x206F85B3,0xB966D409,0xCE61E49F,
		0x5EDEF90E,0x29D9C998,0xB0D09822,0xC7D7A8B4,0x59B33D17,0x2EB40D81,0xB7BD5C3B,0xC0BA6CAD,
		0xEDB88320,0x9ABFB3B6,0x03B6E20C,0x74B1D29A,0xEAD54739,0x9DD277AF,0x04DB2615,0x73DC1683,
		0xE3630B12,0x94643B84,0x0D6D6A3E,0x7A6A5AA8,0xE40ECF0B,0x9309FF9D,0x0A00AE27,0x7D079EB1,
		0xF00F9344,0x8708A3D2,0x1E01F268,0x6906C2FE,0xF762575D,0x806567CB,0x196C3671,0x6E6B06E7,
		0xFED41B76,0x89D32BE0,0x10DA7A5A,0x67DD4ACC,0xF9B9DF6F,0x8EBEEFF9,0x17B7BE43,0x60B08ED5,
		0xD6D6A3E8,0xA1D1937E,0x38D8E2C4,0x4FDFF252,0xD1BB67F1,0xA6BC5767,0x3FB506DD,0x48B2364B,
		0xD80D2BDA,0xAF0A1B4C,0x36034AF6,0x41047A60,0xDF60EFC3,0xA86DDFB5,0x316E8EEF,0x4669BE79,
		0xCB61B38C,0xBC66831A,0x256FD2A0,0x5268E236,0xCC0C7795,0xBF0F470D,0xCBBBC9D6,0xACB8F92E,
		0xCB61B38C,0xBC66831A,0x256FD2A0,0x5268E236,0xCC0C7795,0xBF0F470D,0xCBBBC9D6,0xACB8F92E
	};
	const uint8_t *p = data;
	crc = ~crc;
	while (len--) crc = (crc >> 8) ^ table[(crc ^ *p++) & 0xFF];
	return ~crc;
}

static uint32_t savestate_crc(savestate_t *st) {
	uint32_t crc = 0xFFFFFFFF;
	crc = crc32_update(crc, &st->version, sizeof(st->version));
	crc = crc32_update(crc, &st->frame_count, sizeof(st->frame_count));
	crc = crc32_update(crc, &st->sms, sizeof(st->sms));
	crc = crc32_update(crc, &st->vdp, sizeof(st->vdp));
	crc = crc32_update(crc, &st->cart, sizeof(st->cart));
	crc = crc32_update(crc, &st->z80, sizeof(st->z80));
	crc = crc32_update(crc, &st->snd, sizeof(st->snd));
	crc = crc32_update(crc, st->psg_ctx, st->psg_ctx_size);
	return crc;
}

static int savestate_save(int slot) {
	savestate_t st;
	FILE *f;
	int psg_size = SN76489_GetContextSize();
	if (psg_size > PSG_CTX_MAX_SIZE) psg_size = PSG_CTX_MAX_SIZE;

	st.magic = 0x54535653; /* 'SVST' */
	st.version = SAVESTATE_VERSION;
	st.frame_count = 0; /* would need global frame counter */

	/* Copy all state */
	memcpy(&st.sms, &sms, sizeof(sms));
	memcpy(&st.vdp, &vdp, sizeof(vdp));
	memcpy(&st.cart, &cart, sizeof(cart));
	/* Don't save cart.rom pointer - it's the same ROM */
	st.cart.rom = NULL;
	z80_get_context(&st.z80);
	memcpy(&st.snd, &snd, sizeof(snd));
	SN76489_GetContext(0, st.psg_ctx);
	st.psg_ctx_size = (uint8_t)psg_size;

	st.crc32 = savestate_crc(&st);

	savestate_ensure_dir();
	savestate_path(savestate_name, slot);
	f = fopen(savestate_name, "wb");
	if (!f) return -1;
	fwrite(&st, 1, sizeof(st), f);
	fclose(f);
	return 0;
}

static int savestate_load(int slot) {
	savestate_t st;
	FILE *f;
	uint8_t *saved_rom = cart.rom;

	savestate_path(savestate_name, slot);
	f = fopen(savestate_name, "rb");
	if (!f) return -1;
	size_t rd = fread(&st, 1, sizeof(st), f);
	fclose(f);
	if (rd != sizeof(st)) return -1;

	if (st.magic != 0x54535653 || st.version != SAVESTATE_VERSION) return -1;
	if (st.crc32 != savestate_crc(&st)) return -1;

	/* Restore all state */
	memcpy(&sms, &st.sms, sizeof(sms));
	memcpy(&vdp, &st.vdp, sizeof(vdp));
	memcpy(&cart, &st.cart, sizeof(cart));
	/* Restore cart.rom pointer */
	cart.rom = saved_rom;
	z80_set_context(&st.z80);
	memcpy(&snd, &st.snd, sizeof(snd));
	if (st.psg_ctx_size > 0 && st.psg_ctx_size <= PSG_CTX_MAX_SIZE)
		SN76489_SetContext(0, st.psg_ctx);

	return 0;
}

/*======================================================================*/
/* Emulator Menu (Power+0)                                              */
/*======================================================================*/

enum {
	MENU_RESUME,
	MENU_SAVE_STATE,
	MENU_LOAD_STATE,
	MENU_SLOT_UP,
	MENU_SLOT_DOWN,
	MENU_SAVE_SRAM,
	MENU_RESET,
	MENU_SETTINGS,
	MENU_QUIT,
	MENU_COUNT
};

static const char *menu_items[MENU_COUNT] = {
	"Resume",
	"Save State",
	"Load State",
	"Slot: ",
	"Slot: ",
	"Save SRAM",
	"Reset Game",
	"Settings",
	"Quit Game"
};

static int menu_sel = 0;
static int in_settings = 0;
static int settings_sel = 0;

enum {
	SET_VOLUME,
	SET_SCALE_MODE,
	SET_FRAMESKIP,
	SET_COUNT
};

static const char *settings_items[SET_COUNT] = {
	"Volume: ",
	"Scaling: ",
	"Frameskip: "
};

static int scale_mode = 0; /* 0=4:3, 1=stretch, 2=integer */

static void menu_draw(void) {
	memset(fb, 0, OUT_W * OUT_H);
	draw_centered(0, "=== EMULATOR MENU ===", C_TITLE_FG, C_TITLE_BG);

	if (in_settings) {
		for (int i = 0; i < SET_COUNT; i++) {
			int fg = (i == settings_sel) ? C_SEL_FG : C_FG;
			int bg = (i == settings_sel) ? C_SEL_BG : C_BG;
			char buf[32];
			if (i == SET_VOLUME)
				snprintf(buf, sizeof(buf), "%s%d%%", settings_items[i], port_audio_get_volume());
			else if (i == SET_SCALE_MODE)
				snprintf(buf, sizeof(buf), "%s%s", settings_items[i],
					scale_mode == 0 ? "4:3" : (scale_mode == 1 ? "Stretch" : "Integer"));
			else
				snprintf(buf, sizeof(buf), "%s%d", settings_items[i], frameskip_max);
			draw_centered(i + 2, buf, fg, bg);
		}
		draw_centered(SET_COUNT + 3, "B1:Change B2:Back", C_DIM, C_BG);
	} else {
		for (int i = 0; i < MENU_COUNT; i++) {
			int fg = (i == menu_sel) ? C_SEL_FG : C_FG;
			int bg = (i == menu_sel) ? C_SEL_BG : C_BG;
			char buf[32];
			if (i == MENU_SAVE_STATE || i == MENU_LOAD_STATE)
				snprintf(buf, sizeof(buf), "%s %d", menu_items[i], savestate_slot);
			else
				snprintf(buf, sizeof(buf), "%s", menu_items[i]);
			draw_centered(i + 2, buf, fg, bg);
		}
		draw_centered(MENU_COUNT + 2, "Up/Down:Nav B1:Select B2:Back", C_DIM, C_BG);
	}
	menu_palette();
	present_fb();
}

static void menu_handle(int key) {
	if (in_settings) {
		switch (key) {
		case SK_UP:
			settings_sel = (settings_sel - 1 + SET_COUNT) % SET_COUNT;
			break;
		case SK_DOWN:
			settings_sel = (settings_sel + 1) % SET_COUNT;
			break;
		case SK_B1:
			if (settings_sel == SET_VOLUME) {
				int vol = port_audio_get_volume() + 10;
				if (vol > 100) vol = 0;
				port_audio_set_volume(vol);
			} else if (settings_sel == SET_SCALE_MODE) {
				scale_mode = (scale_mode + 1) % 3;
			} else if (settings_sel == SET_FRAMESKIP) {
				frameskip_max = (frameskip_max + 1) % 4;
			}
			break;
		case SK_B2:
		case SK_START:
			in_settings = 0;
			break;
		}
	} else {
		switch (key) {
		case SK_UP:
			menu_sel = (menu_sel - 1 + MENU_COUNT) % MENU_COUNT;
			break;
		case SK_DOWN:
			menu_sel = (menu_sel + 1) % MENU_COUNT;
			break;
		case SK_B1:
			switch (menu_sel) {
			case MENU_RESUME:
				show_menu = 0;
				break;
			case MENU_SAVE_STATE:
				if (savestate_save(savestate_slot) == 0) {
					show_message("State saved", "Slot", "");
				} else {
					show_message("Save failed", "", "");
				}
				break;
			case MENU_LOAD_STATE:
				if (savestate_load(savestate_slot) == 0) {
					show_message("State loaded", "Slot", "");
					show_menu = 0;
				} else {
					show_message("Load failed", "", "");
				}
				break;
			case MENU_SLOT_UP:
				savestate_slot = (savestate_slot + 1) % SAVESTATE_SLOTS;
				break;
			case MENU_SLOT_DOWN:
				savestate_slot = (savestate_slot - 1 + SAVESTATE_SLOTS) % SAVESTATE_SLOTS;
				break;
			case MENU_SAVE_SRAM:
				if (in_game)
					system_manage_sram(cart.sram, SLOT_CART, SRAM_SAVE);
				show_message("SRAM saved", "", "");
				break;
			case MENU_RESET:
				system_reset();
				show_menu = 0;
				break;
			case MENU_SETTINGS:
				in_settings = 1;
				settings_sel = 0;
				break;
			case MENU_QUIT:
				exit_req = 1;
				break;
			}
			break;
		case SK_B2:
		case SK_START:
			show_menu = 0;
			break;
		}
	}
}

/*--------------------------------------------------------------------------*/
/* Input                                                                    */
/*--------------------------------------------------------------------------*/

static void poll_events(void) {
	int key;
	for (;;) {
		switch (sys_event(&key)) {
		case EVENT_KEYDOWN:
			if ((unsigned)key >= SK_COUNT) break;
			key_edge[key] = 1;
			if (key == SK_SAVE) {
				if (in_game)
					system_manage_sram(cart.sram, SLOT_CART, SRAM_SAVE);
				break;
			}
			if (key_cnt[key] < 8 && key_cnt[key]++ == 0) {
				key_time[key] = sys_timer_ms();
				key_fired[key] = 0;
			}
			break;
		case EVENT_KEYUP:
			if ((unsigned)key >= SK_COUNT) break;
			if (key_cnt[key] > 0) key_cnt[key]--;
			break;
#if EMBEDDED == 1
		case EVENT_QUIT: exit_req = quit_app = 1; break;
#endif
		case EVENT_END: return;
		}
	}
}

/* in a game: reset/exit must be held for 1 second, to prevent accidents */
static void check_holds(void) {
	unsigned i;
	for (i = SK_RESET; i <= SK_EXIT; i++) {
		if (key_cnt[i] > 0 && !key_fired[i] &&
				sys_timer_ms() - key_time[i] > 1000) {
			key_fired[i] = 1;
			if (i == SK_RESET) system_reset();
			else exit_req = 1;
		}
	}
}

static void clear_keys(void) {
	memset(key_cnt, 0, sizeof(key_cnt));
	memset(key_edge, 0, sizeof(key_edge));
}

static void update_input(void) {
	uint32 p = 0;
	memset(&input, 0, sizeof(input));

	if (key_cnt[SK_UP] > 0) p |= INPUT_UP;
	else if (key_cnt[SK_DOWN] > 0) p |= INPUT_DOWN;
	if (key_cnt[SK_LEFT] > 0) p |= INPUT_LEFT;
	else if (key_cnt[SK_RIGHT] > 0) p |= INPUT_RIGHT;
	/* SMS Plus names are the other way round: INPUT_BUTTON2 is the TL pin,
	 * which is button 1 on the console pad (see pio.c) */
	if (key_cnt[SK_B1] > 0) p |= INPUT_BUTTON2;
	if (key_cnt[SK_B2] > 0) p |= INPUT_BUTTON1;
	input.pad[0] = p;

	if (key_cnt[SK_START] > 0)
		input.system |= IS_GG ? INPUT_START : INPUT_PAUSE;
}

/*--------------------------------------------------------------------------*/
/* Video                                                                    */
/*--------------------------------------------------------------------------*/

/* The palette has 32 entries (pixels carry extra flag bits above that, so
 * all 256 indices are filled instead of masking every pixel). */
static void update_palette(void) {
	int i;
	if (!bitmap.pal.update) return;
	for (i = 0; i < 256; i++) {
		const uint8 *c = bitmap.pal.color[i & PIXEL_MASK];
		app_pal_update(i, c[0], c[1], c[2]);
	}
	memset(bitmap.pal.dirty, 0, sizeof(bitmap.pal.dirty));
	bitmap.pal.update = 0;
}

/* Visible area of the bitmap -> OUT_W x OUT_H with 4:3 aspect preservation */
static void extract_frame(void) {
	static uint16_t xmap[OUT_W], ymap[OUT_H];
	static int cached_vw, cached_vh;
	static int dst_x, dst_y, dst_w, dst_h;
	int x, y, vx = bitmap.viewport.x, vy = bitmap.viewport.y;
	int vw = bitmap.viewport.w, vh = bitmap.viewport.h;

	if (vw == OUT_W && vh == OUT_H) {
		/* Game Gear - already matches output */
		const uint8_t *s = bitmap.data + vy * bitmap.pitch + vx;
		uint8_t *d = fb;
		for (y = 0; y < OUT_H; y++, s += bitmap.pitch, d += OUT_W)
			memcpy(d, s, OUT_W);
		return;
	}

	if (vw > BMP_W) vw = BMP_W;
	if (vh > BMP_H) vh = BMP_H;

	/* Master System: always scale with uniform factor to preserve 4:3 */
	/* Scale factor = OUT_W / vw = 160/256 = 5/8 */
	/* Scaled height = vh * 5/8 */
	if (cached_vw != vw || cached_vh != vh) {
		cached_vw = vw; cached_vh = vh;

		/* Uniform scale: width 256 -> 160 (factor 5/8) */
		dst_w = OUT_W;  /* 160 */
		dst_h = (vh * 5) / 8;  /* vh * 5/8 */

		/* If scaled height exceeds screen, scale down uniformly to fit */
		if (dst_h > OUT_H) {
			/* Recalculate with height-limited factor */
			dst_h = OUT_H;
			dst_w = (vw * OUT_H) / vh;
		}

		/* Center in 160x144 */
		dst_x = (OUT_W - dst_w) / 2;
		dst_y = (OUT_H - dst_h) / 2;

		/* Build mapping: dest pixel -> source pixel (nearest neighbor) */
		/* Pre-calculate fixed-point scale for speed */
		const int scale_x_num = vw;
		const int scale_x_den = dst_w;
		const int scale_y_num = vh;
		const int scale_y_den = dst_h;

		for (x = 0; x < OUT_W; x++) {
			if (x < dst_x || x >= dst_x + dst_w) {
				/* Pillarbox: use first column of viewport */
				xmap[x] = vx;
			} else {
				int sx = x - dst_x;
				/* Round to nearest for better centering */
				xmap[x] = vx + (sx * scale_x_num + scale_x_den / 2) / scale_x_den;
			}
		}

		for (y = 0; y < OUT_H; y++) {
			if (y < dst_y || y >= dst_y + dst_h) {
				/* Letterbox: use first row of viewport */
				ymap[y] = vy;
			} else {
				int sy = y - dst_y;
				ymap[y] = vy + (sy * scale_y_num + scale_y_den / 2) / scale_y_den;
			}
		}
	}

	/* Render */
	{
		uint8_t *d = fb;
		for (y = 0; y < OUT_H; y++, d += OUT_W) {
			const uint8_t *s = bitmap.data + ymap[y] * bitmap.pitch;
			for (x = 0; x < OUT_W; x++)
				d[x] = s[xmap[x]];
		}
	}
}

static void present_fb(void) {
	sys_wait_refresh();
	app_scr_update(fb, framebuf);
	sys_start_refresh();
}

static void present(void) {
	extract_frame();
	update_palette();
	present_fb();
}

/*--------------------------------------------------------------------------*/

/*--------------------------------------------------------------------------*/
/* Game list                                                                */
/*--------------------------------------------------------------------------*/

#define FONT_W 8
#define FONT_H 16
static const uint8_t font_data[] = {
#include "font8x16.h"
};

#define COLS (OUT_W / FONT_W)	/* 20 */
#define ROWS (OUT_H / FONT_H)	/* 9: title + 8 games */
#define LIST_ROWS (ROWS - 1)
#define NAME_COLS (COLS - 1)	/* the last column shows the scroll arrows */

static void menu_palette(void) {
	static const uint8_t pal[][3] = {
		{ 0x10, 0x10, 0x30 }, { 0xe0, 0xe0, 0xe0 },
		{ 0xc0, 0x30, 0x30 }, { 0xff, 0xff, 0xff },
		{ 0x30, 0x30, 0xa0 }, { 0xff, 0xff, 0x60 },
		{ 0x90, 0x90, 0xb0 },
	};
	unsigned i;
	for (i = 0; i < sizeof(pal) / sizeof(*pal); i++)
		app_pal_update(i, pal[i][0], pal[i][1], pal[i][2]);
}

/* draw n character cells of text (padded with spaces) */
static void draw_text(int row, int col, const char *s, int n, int fg, int bg) {
	int i, y;
	int len = s ? (int)strlen(s) : 0;
	for (i = 0; i < n; i++) {
		int ch = i < len ? (uint8_t)s[i] : ' ';
		const uint8_t *g;
		uint8_t *d = fb + row * FONT_H * OUT_W + (col + i) * FONT_W;
		if (ch < 0x20 || ch > 0x7f) ch = '?';
		g = font_data + (ch - 0x20) * FONT_H;
		for (y = 0; y < FONT_H; y++, d += OUT_W) {
			unsigned bits = g[y], x;
			for (x = 0; x < FONT_W; x++)
				d[x] = bits & (0x80 >> x) ? fg : bg;
		}
	}
}

static void draw_centered(int row, const char *s, int fg, int bg) {
	int len = (int)strlen(s);
	if (len > COLS) len = COLS;
	draw_text(row, 0, "", (COLS - len) / 2, fg, bg);
	draw_text(row, (COLS - len) / 2, s, len, fg, bg);
	draw_text(row, (COLS - len) / 2 + len, "", COLS - len - (COLS - len) / 2, fg, bg);
}

#define MAX_ENTRIES 1024
#define MAX_NAME 100

struct tab {
	const char *title, *dir;
	char **names;
	int n, sel, top;
};

static struct tab tabs[] = {
	{ "Master System", "games/sms", NULL, 0, 0, 0 },
	{ "Game Gear", "games/gamegear", NULL, 0, 0, 0 },
};
#define NTABS ((int)(sizeof(tabs) / sizeof(*tabs)))

static int ci_cmp(const char *a, const char *b) {
	for (;; a++, b++) {
		int x = (uint8_t)*a, y = (uint8_t)*b;
		if (x >= 'A' && x <= 'Z') x += 32;
		if (y >= 'A' && y <= 'Z') y += 32;
		if (x != y) return x - y;
		if (!x) return 0;
	}
}

static int collect_cb(void *data, const char *name, int is_dir) {
	struct tab *t = data;
	size_t len = strlen(name);
	char *p;
	if (is_dir || name[0] == '.' || len > MAX_NAME || t->n >= MAX_ENTRIES)
		return 0;
	if (!rom_ext_is(name, "sms") && !rom_ext_is(name, "gg")) return 0;
	p = malloc(len + 1);
	if (!p) return 1;
	memcpy(p, name, len + 1);
	t->names[t->n++] = p;
	return 0;
}

static void scan_tab(struct tab *t) {
	int gap, i, j;
	t->n = t->sel = t->top = 0;
	t->names = malloc(MAX_ENTRIES * sizeof(*t->names));
	if (!t->names) return;
	if (port_list_dir(t->dir, collect_cb, t) != 0) t->n = 0;
	/* shell sort */
	for (gap = t->n / 2; gap > 0; gap /= 2)
		for (i = gap; i < t->n; i++) {
			char *tmp = t->names[i];
			for (j = i; j >= gap && ci_cmp(t->names[j - gap], tmp) > 0; j -= gap)
				t->names[j] = t->names[j - gap];
			t->names[j] = tmp;
		}
}

/* length of the name without the extension */
static int disp_len(const char *name) {
	const char *p = strrchr(name, '.');
	return p ? (int)(p - name) : (int)strlen(name);
}

static void draw_list(struct tab *t, int cur_tab, uint32_t sel_time) {
	char title[COLS + 1];
	int i, len;

	/* title: "< Master System >" */
	{
		int n = 0;
		const char *s = t->title;
		if (NTABS > 1) { title[n++] = '<'; title[n++] = ' '; }
		while (*s && n < COLS - 2) title[n++] = *s++;
		if (NTABS > 1) { title[n++] = ' '; title[n++] = '>'; }
		title[n] = 0;
	}
	draw_centered(0, title, C_TITLE_FG, C_TITLE_BG);

	if (!t->n) {
		for (i = 1; i < ROWS; i++) draw_text(i, 0, "", COLS, C_DIM, C_BG);
		draw_centered(2, "No games in", C_DIM, C_BG);
		draw_centered(3, t->dir, C_FG, C_BG);
		draw_centered(5, "Put .sms or .gg", C_DIM, C_BG);
		draw_centered(6, "files there", C_DIM, C_BG);
		return;
	}

	for (i = 0; i < LIST_ROWS; i++) {
		int idx = t->top + i, row = i + 1;
		int selected = idx == t->sel;
		int fg = selected ? C_SEL_FG : C_FG, bg = selected ? C_SEL_BG : C_BG;
		const char *arrow = "";
		if (idx >= t->n) {
			draw_text(row, 0, "", COLS, fg, C_BG);
			continue;
		}
		len = disp_len(t->names[idx]);
		if (selected && len > NAME_COLS) {
			/* scroll long names */
			int maxoff = len - NAME_COLS;
			unsigned ms = sys_timer_ms() - sel_time;
			unsigned step = ms / 200, phase = step % (maxoff + 10);
			int off = phase < 5 ? 0 : (int)phase - 5;
			char buf[MAX_NAME + 1];
			if (off > maxoff) off = maxoff;
			memcpy(buf, t->names[idx] + off, NAME_COLS);
			buf[NAME_COLS] = 0;
			draw_text(row, 0, buf, NAME_COLS, fg, bg);
		} else {
			char buf[MAX_NAME + 1];
			int n = len > NAME_COLS ? NAME_COLS : len;
			memcpy(buf, t->names[idx], n);
			buf[n] = 0;
			draw_text(row, 0, buf, NAME_COLS, fg, bg);
		}
		if (i == 0 && t->top > 0) arrow = "^";
		if (i == LIST_ROWS - 1 && t->top + LIST_ROWS < t->n) arrow = "v";
		draw_text(row, COLS - 1, arrow, 1, selected ? C_SEL_FG : C_DIM, bg);
	}
}

/* current marquee offset of the selected name, to know when to redraw */
static unsigned marquee_step(struct tab *t, uint32_t sel_time) {
	int len;
	if (!t->n) return 0;
	len = disp_len(t->names[t->sel]);
	if (len <= NAME_COLS) return 0;
	return (sys_timer_ms() - sel_time) / 200;
}

static void menu_move(struct tab *t, int d, int wrap) {
	int sel = t->sel + d;
	if (sel < 0) sel = wrap && d == -1 ? t->n - 1 : 0;
	else if (sel >= t->n) sel = wrap && d == 1 ? 0 : t->n - 1;
	t->sel = sel;
	if (t->sel < t->top) t->top = t->sel;
	if (t->sel >= t->top + LIST_ROWS) t->top = t->sel - LIST_ROWS + 1;
	if (t->top < 0) t->top = 0;
}

/* a short message, until a key is pressed (or 4 seconds) */
static void show_message(const char *l1, const char *l2, const char *l3) {
	uint32_t t0 = sys_timer_ms();
	memset(fb, C_BG, OUT_W * OUT_H);
	draw_centered(0, "SMS Plus", C_TITLE_FG, C_TITLE_BG);
	draw_centered(3, l1, C_FG, C_BG);
	draw_centered(4, l2, C_FG, C_BG);
	draw_centered(6, l3, C_DIM, C_BG);
	menu_palette();
	present_fb();
	clear_keys();
	while (sys_timer_ms() - t0 < 4000) {
		unsigned i, any = 0;
		sys_wait_ms(20);
		poll_events();
		for (i = 1; i < SK_COUNT; i++) any |= key_edge[i];
		if (any) break;
	}
	clear_keys();
}

/* Returns the path of the chosen game in path, or 0 to quit */
static int browse(char *path, size_t path_size) {
	static int cur = -1;
	uint32_t sel_time, rep_time = 0;
	unsigned last_step = 0;
	int redraw = 1, i;
	static const uint8_t rep_keys[] = { SK_UP, SK_DOWN, SK_PGUP, SK_PGDN };

	if (cur < 0) {
		for (i = 0; i < NTABS; i++) scan_tab(&tabs[i]);
		cur = 0;
		for (i = 0; i < NTABS; i++)
			if (tabs[i].n) { cur = i; break; }
	}
	menu_palette();
	clear_keys();
	sel_time = sys_timer_ms();

	while (!quit_app) {
		struct tab *t = &tabs[cur];
		uint32_t now;
		unsigned k;

		sys_wait_ms(10);
		poll_events();
		now = sys_timer_ms();

		if (key_edge[SK_B2] || key_edge[SK_EXIT]) return 0;
		if (key_edge[SK_LEFT] || key_edge[SK_RIGHT]) {
			cur = (cur + (key_edge[SK_RIGHT] ? 1 : NTABS - 1)) % NTABS;
			t = &tabs[cur];
			sel_time = now; redraw = 1;
		}
		if (t->n && (key_edge[SK_B1] || key_edge[SK_START])) {
			const char *name = t->names[t->sel];
			if (strlen(t->dir) + 1 + strlen(name) + 1 > path_size) {
				show_message("Name too long", name, "");
				redraw = 1;
			} else {
				strcpy(path, t->dir);
				strcat(path, "/");
				strcat(path, name);
				clear_keys();
				return 1;
			}
		}
		if (t->n) {
			if (key_edge[SK_UP]) menu_move(t, -1, 1), sel_time = now, redraw = 1;
			if (key_edge[SK_DOWN]) menu_move(t, 1, 1), sel_time = now, redraw = 1;
			if (key_edge[SK_PGUP]) menu_move(t, -LIST_ROWS, 0), sel_time = now, redraw = 1;
			if (key_edge[SK_PGDN]) menu_move(t, LIST_ROWS, 0), sel_time = now, redraw = 1;
			/* auto repeat */
			for (k = 0; k < sizeof(rep_keys); k++) {
				int key = rep_keys[k];
				if (key_cnt[key] > 0 && now - key_time[key] > 400 &&
						now - rep_time >= 80) {
					rep_time = now;
					menu_move(t, key == SK_UP ? -1 : key == SK_DOWN ? 1 :
							key == SK_PGUP ? -LIST_ROWS : LIST_ROWS, 0);
					sel_time = now; redraw = 1;
				}
			}
		}
		memset(key_edge, 0, sizeof(key_edge));

		if (marquee_step(t, sel_time) != last_step) {
			last_step = marquee_step(t, sel_time);
			redraw = 1;
		}
		if (redraw) {
			redraw = 0;
			draw_list(t, cur, sel_time);
			present_fb();
		}
	}
	return 0;
}

/*--------------------------------------------------------------------------*/
/* Emulation                                                                */
/*--------------------------------------------------------------------------*/

static uint32_t now_us(void) { return sys_timer_ms() * 1000; }

static int start_game(const char *path) {
	if (!load_rom((char*)path)) return 0;

	snd.sample_rate = 44100;	/* 44100 Hz: standard I2S rate, better for SC6531DA clock dividers */
	snd.fps = sms.display == DISPLAY_NTSC ? FPS_NTSC : FPS_PAL;
	system_init();
	sms.use_fm = 0;
	system_poweron();
	period = sms.display == DISPLAY_NTSC ? 1000000 / FPS_NTSC : 1000000 / FPS_PAL;
	return 1;
}

static void end_game(void) {
	system_poweroff();	/* saves SRAM */
	system_shutdown();
	free(cart.rom);
	cart.rom = NULL;
}

static void run_game(void) {
	uint32_t next;
	int skipped = 0, frames = 0;

	exit_req = 0;
	in_game = 1;
	clear_keys();
	present();
	next = now_us();

	while (!exit_req) {
		int32_t lag;
		int skip = 0;

		poll_events();
		check_holds();
		update_input();

		/* Menu key (Power+0 = SK_MENU) */
		if (key_edge[SK_MENU]) {
			key_edge[SK_MENU] = 0;
			if (show_menu) {
				show_menu = 0;
			} else {
				show_menu = 1;
				menu_sel = 0;
				in_settings = 0;
			}
		}

		if (show_menu) {
			/* Handle menu input */
			for (int i = 1; i < SK_COUNT; i++) {
				if (key_edge[i]) {
					menu_handle(i);
					key_edge[i] = 0;
				}
			}
			menu_draw();
			sys_wait_ms(16); /* ~60fps menu */
			continue;
		}

		/* behind schedule: skip drawing (at most 3 frames in a row) */
		lag = (int32_t)(now_us() - next);
		if (lag > (int32_t)period && skipped < frameskip_max) skip = 1;

		system_frame(skip);
		if (skip) skipped++;
		else { skipped = 0; present(); }
		if (++frames >= 60) { frames = 0; sram_autosave(); }

		next += period;
		lag = (int32_t)(now_us() - next);
		if (lag > (int32_t)period * 8) next = now_us();	/* too late, resync */
		else if (lag < 0) {
			/* ahead of schedule: wait */
			while (lag < 0) {
				sys_wait_us(-lag > 2000 ? 2000 : -lag);
				lag = (int32_t)(now_us() - next);
			}
		}
	}
	in_game = 0;
	end_game();
	exit_req = 0;
	clear_keys();
}

int main(int argc, char **argv) {
	/* emulator bitmap: 8-bit, one palette index per pixel */
	memset(&bitmap, 0, sizeof(bitmap));
	bitmap.data = malloc(BMP_W * BMP_H);
	if (!bitmap.data) {
		fprintf(stderr, "!!! out of memory\n");
		return 1;
	}
	bitmap.width = BMP_W;
	bitmap.height = BMP_H;
	bitmap.pitch = BMP_W;
	bitmap.depth = 8;

	fb = (uint8_t*)framebuffer_init(OUT_W * OUT_H);
	memset(fb, 0, OUT_W * OUT_H);
	sys_start();

	if (argc >= 2) {
		/* ROM given on the command line */
		if (!start_game(argv[1])) {
			fprintf(stderr, "!!! can't load '%s'\n", argv[1]);
			show_message("Can't load", "the ROM file", "");
			return 1;
		}
		run_game();
		return 0;
	}

	while (!quit_app) {
		char path[PATH_MAX];
		if (!browse(path, sizeof(path))) break;
		if (!start_game(path)) {
			fprintf(stderr, "!!! can't load '%s'\n", path);
			show_message("Can't load", strrchr(path, '/') + 1, "bad ROM file?");
			continue;
		}
		run_game();
	}
	return 0;
}
