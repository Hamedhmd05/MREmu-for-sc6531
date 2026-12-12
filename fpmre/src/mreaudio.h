/* mreaudio.h - son pour fpmre : lecture WAV (PCM 8/16 bits) + petit synthétiseur MIDI (ondes carrées), envoyés au pilote audio SC6531DA. */
#ifndef MREAUDIO_H
#define MREAUDIO_H
#include <stdint.h>

/* démarre un son d'après son contenu (« RIFF »... = WAV, « MThd » = MIDI). repeat : nombre de lectures (0 = sans fin).
 * own : tampon malloc à libérer en fin de lecture (ou NULL si les données appartiennent à l'appli).
 * Renvoie 1 si lancé (la poignée MIDI est 1), -1 si le format n'est pas pris en charge. */
int mre_audio_play(const uint8_t *data, int len, int repeat, void *cb, uint8_t *own);
void mre_audio_stop_wav(void);
void mre_audio_stop_midi(void);
void mre_audio_stop_all(void);
void mre_audio_pause(int midi, int on);
int mre_audio_playing(void);
int mre_audio_time_ms(int midi);
void mre_audio_set_volume(int percent);		/* 0-100 */
void mre_audio_pump(void);				/* à appeler souvent : renvoie un bloc au DMA quand il est libre */
void mre_audio_shutdown(void);			/* coupe le codec */
/* événements de fin de lecture à renvoyer à l'appli : 1 si un événement est sorti (cb à appeler avec a0, a1) */
int mre_audio_next_event(void **cb, int *a0, int *a1);
/* divisions entières sans libgcc (l'édition de liens de la puce n'a pas __aeabi_uidiv) : décalage-soustraction, 0 si diviseur nul */
uint32_t mre_udiv(uint32_t n, uint32_t d);
int mre_sdiv(int a, int b);
#endif
