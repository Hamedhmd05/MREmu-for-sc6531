/* Interface C de l'émulateur Lynx (cœur Handy en C++, voir lxwrap.cpp). */
#ifndef LXWRAP_H
#define LXWRAP_H
#ifdef __cplusplus
extern "C" {
#endif

#define LX_A 0x0001
#define LX_B 0x0002
#define LX_OPT2 0x0004
#define LX_OPT1 0x0008
#define LX_LEFT 0x0010
#define LX_RIGHT 0x0020
#define LX_UP 0x0040
#define LX_DOWN 0x0080
#define LX_PAUSE 0x0100

#define LX_CYCLES_PER_MS 16000u		/* le Lynx tourne à 16 MHz */

/* Ouvre une ROM (.lnx, .lyx, .o). 0 = ok ; <0 = erreur, voir lx_error(). */
int lx_open(const char *path);
void lx_close(void);
const char *lx_error(void);
/* Rotation : 0 = automatique (selon la ROM), 1 = aucune, 2 = 90 droite, 3 = 180, 4 = 90 gauche. */
void lx_set_rotation(int mode);
int lx_rotation(void);
void lx_buttons(unsigned mask);
/* Avance jusqu'à la fin d'une image (max ~1/30 s émulée). skip = 1 : ne pas dessiner. 1 si image complète. */
int lx_run_frame(int skip);
/* Dernière image : RGB565, pitch = 160 pixels, taille w x h (102x160 si l'écran est tourné). */
const unsigned short *lx_frame(int *w, int *h);
unsigned long lx_cycles(void);
void lx_reset(void);
int lx_save_state(const char *path);
int lx_load_state(const char *path);
/* chemin voisin de la ROM avec une autre extension (nom 8.3) : "/lynx/Long Game.lnx" -> "/lynx/LONGG7F.eep" */
void lx_sibling(const char *rom, const char *ext, char *out, int size);
#ifdef __cplusplus
}
#endif
#endif
