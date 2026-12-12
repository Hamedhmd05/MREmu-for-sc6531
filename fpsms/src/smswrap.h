/* Interface simple de l'émulateur Master System / Game Gear / SG-1000 (cœur SMS Plus). */
#ifndef SMSWRAP_H
#define SMSWRAP_H
#include <stdint.h>
#define SM_UP 0x01
#define SM_DOWN 0x02
#define SM_LEFT 0x04
#define SM_RIGHT 0x08
#define SM_B1 0x10		/* bouton 1 */
#define SM_B2 0x20		/* bouton 2 */
#define SM_START 0x40		/* Start (Game Gear) / Pause (Master System) */
#define SM_SELECT 0x80		/* Pause (Game Gear) / Start (Master System) */

/* Ouvre une ROM (.sms, .gg, .sg). 0 = ok, sinon voir sm_error(). */
int sm_open(const char *path);
void sm_close(void);
const char *sm_error(void);
void sm_buttons(unsigned mask);
/* Une image. skip = 1 : ne pas dessiner. */
void sm_run_frame(int skip);
/* Image : pixels indexés (pitch 256), zone visible x/w/h dans la table ; palette RGB565 de 256 entrées. */
const uint8_t *sm_pixels(int *x, int *w, int *h);
const uint16_t *sm_palette(void);
int sm_fps(void);		/* 60 (NTSC) ou 50 (PAL) */
int sm_is_gg(void);
void sm_reset(void);
int sm_save_state(const char *path);
int sm_load_state(const char *path);
void sm_sibling(const char *rom, const char *ext, char *out, int size);
#define SM_PITCH 256
#endif
