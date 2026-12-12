/* mre.h - runtime MRE natif : interface pour main.c et les tests. */
#ifndef MRE_H
#define MRE_H
#include <stdint.h>
#include <stddef.h>
#include "vxp.h"

#define MRE_LOG_LINES 12

/* fonctions fournies par main.c */
typedef struct {
	void (*present)(const uint16_t *screen, int w, int h);	/* image complète de l'écran, prête à afficher */
	void (*log_changed)(void);				/* une ligne vient d'être ajoutée au journal */
	uint32_t (*ticks)(void);				/* millisecondes */
	int (*pick)(int mode, const char *start, int type, char *out, int outsize);	/* interface de sélection fichier/dossier */
	int (*attn)(void);					/* appelé toutes les 1024 appels d'API ; renvoie 1 pour arrêter l'appli (sortie d'urgence) */
} mre_hooks_t;

/* messages système (VM_MSG_*), événements et touches (VM_KEY_*) */
#define MRE_MSG_PAINT 1
#define MRE_MSG_ACTIVE 2
#define MRE_MSG_INACTIVE 3
#define MRE_MSG_CREATE 4
#define MRE_MSG_QUIT 5
#define MRE_KEY_EVENT_UP 1
#define MRE_KEY_EVENT_DOWN 2
#define MRE_KEY_EVENT_LONG_PRESS 3
#define MRE_KEY_EVENT_REPEAT 4
#define MRE_KEY_UP (-1)
#define MRE_KEY_DOWN (-2)
#define MRE_KEY_LEFT (-3)
#define MRE_KEY_RIGHT (-4)
#define MRE_KEY_OK (-5)
#define MRE_KEY_LEFT_SOFTKEY (-6)
#define MRE_KEY_RIGHT_SOFTKEY (-7)
#define MRE_KEY_STAR 42
#define MRE_KEY_POUND 35

void mre_init(int screen_w, int screen_h, const mre_hooks_t *hooks);
void mre_shutdown(void);
/* lance l'appli chargée (vxp_load déjà fait) : 0 = ok */
int mre_start_vxp(vxp_t *v);
/* (tests) lance une fonction native comme point d'entrée de type GCC : entry(vm_get_sym_entry) */
int mre_start_entry(void *entry, size_t region_size);
void mre_poll(void);
void mre_repaint(void);			/* recompose et réaffiche les couches (après un menu) */				/* timers + dessin différé */
void mre_key(int event, int vmkey);
int mre_running(void);
void mre_request_exit(void);			/* arrête l'appli (retour au sélecteur) */
void mre_set_cache_sync(int on);
int mre_cache_sync(void);
void mre_set_prop_sdk(int on);		/* disposition des propriétés d'image : 1 = SDK (défaut), 0 = MREmu */
int mre_prop_sdk(void);
void mre_set_magenta(int on);		/* 0xF81F toujours transparent dans les sources de blt (défaut : oui) */
int mre_magenta(void);

void mre_log(const char *s);

/* Trace : la PREMIÈRE fois qu'une appli appelle une fonction vm_*, une ligne « > nom » s'ajoute au journal affiché à l'écran.
 * Si une appli fige, la dernière ligne « > » de la photo est la dernière nouvelle fonction appelée avant le blocage.
 * Désactiver avec -DMRE_TRACE_CALLS=0 (une fois le diagnostic fait). */
#ifndef MRE_TRACE_CALLS
#define MRE_TRACE_CALLS 1
#endif
#if MRE_TRACE_CALLS
extern const char *mre_last_fn;		/* dernier appel d'API (nom statique) */
extern const char *mre_prev_fn[2];	/* les deux appels différents précédents */
extern unsigned mre_ncalls;			/* appels d'API depuis le dernier retour à la boucle d'événements / image affichée */
void mre_attn(void);				/* appelé par MRE_TRACE tous les 1024 appels */
void mre_abort(void);
void mre_except_tramp(void);			/* points d'entrée des vecteurs d'exception (mrecall.c) */
void mre_undef_tramp(void);				/* revient du mre_call le plus externe (voir mrecall.c) */
int mre_in_app(void);
int mre_crashed(void);
uint32_t mre_ticks(void);
				/* 1 si la dernière appli s'est arrêtée sur un plantage */
uint32_t mre_ticks(void);				/* millisecondes */
uint32_t mre_guest_call(void *fn, uint32_t a0, uint32_t a1, uint32_t a2);	/* appelle une fonction de l'appli (callback) */
int mre_pick(int mode, const char *start, int type, char *out, int outsize);	/* sélecteur modal : 1 fichier, 2 dossier, 3 parcours ; 1 si choisi */
void mre_present_now(void);			/* réaffiche l'écran de l'appli (après une interface hôte) */
void mre_set_frame_cap(int ms);			/* écart minimal entre deux affichages (0 = aucun) */
int mre_frame_cap(void);
void mreext_poll(void);				/* livre les résultats asynchrones (sélecteurs) */
int mrefs_map(const uint16_t *w, char *out, int size);	/* chemin UCS-2 MRE -> chemin FAT */
void mrefs_unmap(const char *p, uint16_t *w, int max);
int mrefs_exists(const uint16_t *w, char *out, int size);
uint8_t *mrefs_read_file(const uint16_t *w, int *len);	/* contenu entier d'un fichier (malloc), NULL si absent ; à libérer avec free */				/* 1 si du code de l'appli est en cours d'exécution */
void mre_crash(uint32_t fsr, uint32_t far, uint32_t pc, const uint32_t *regs);	/* plantage de l'appli : journal + arrêt, ne revient pas (sur le téléphone) */
#define MRE_TRACE(n) do { static unsigned char once_; if (mre_last_fn != n) { mre_prev_fn[1] = mre_prev_fn[0]; mre_prev_fn[0] = mre_last_fn; mre_last_fn = n; } if (!once_) { once_ = 1; mre_log("> " n); } if ((++mre_ncalls & 1023u) == 0) mre_attn(); } while (0)
#else
#define MRE_TRACE(n) do { } while (0)
#endif
/* Runtime entry points used by the host UI and API modules even when call
 * tracing is disabled. Keep these declarations unconditional. */
void mre_abort(void);
int mre_crashed(void);
uint32_t mre_ticks(void);
uint32_t mre_guest_call(void *fn, uint32_t a0, uint32_t a1, uint32_t a2);
int mre_pick(int mode, const char *start, int type, char *out, int outsize);
void mre_present_now(void);
void mre_set_frame_cap(int ms);
int mre_frame_cap(void);
void mreext_poll(void);
uint8_t *mrefs_read_file(const uint16_t *w, int *len);
void mre_log_str(const char *s, const char *arg);
void mre_log_hex(const char *s, uint32_t v);
int mre_log_count(void);
const char *mre_log_line(int i);			/* 0 = la plus ancienne */

/* table d'API : nom -> fonction (mrert.c, mrefs.c) */
typedef struct { const char *name; void *fn; } mre_api_t;
extern const mre_api_t mreext_table[];
extern const int mreext_table_n;
extern const mre_api_t mrefs_table[];
extern const int mrefs_table_n;
void mre_set_app_path(const char *fat_path);	/* chemin FAT du .vxp, pour vm_get_exec_filename */
void mrefs_shutdown(void);			/* ferme les fichiers et recherches ouverts */
vxp_t *mre_get_current_vxp(void);		/* VXP de l'appli en cours, pour ressources */

/* appel d'une fonction de l'appli : voir mrecall.c */
uint32_t mre_call(void *fn, uint32_t sb, uint32_t sp, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3);
void mre_sync_caches(void);
int mre_ram_writethrough(int on);	/* 1 = RAM en écriture immédiate (ARM926 seulement) ; renvoie 0 si non pris en charge */
void *mre_idle_addr(void);
extern uint32_t mre_prof[4];		/* ms cumulées : 0 = blt, 1 = composition des couches, 2 = fichiers, 3 = décodage d'images */
int mre_try_fixup(uint32_t fsr, uint32_t far, uint32_t pc, uint32_t *regs);	/* faute due à un pointeur d'extension .mrp non relocalisé : corrige, 1 = reprendre */
const uint8_t *mre_crash_dump(unsigned *n);	/* vidage binaire du dernier plantage (NULL si aucun) */
#endif
