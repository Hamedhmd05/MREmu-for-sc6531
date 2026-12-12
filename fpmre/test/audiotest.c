/* audiotest.c - teste le module son sur PC : WAV, MIDI, formats refusés, fin de lecture, pause. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "mreaudio.h"

void mre_log(const char *s) { (void)s; }
extern long mre_audio_test_samples;
extern int mre_audio_test_peak;
static int fails;
#define CHECK(c, msg) do { if (!(c)) { printf("ECHEC : %s\n", msg); fails++; } else printf("  ok : %s\n", msg); } while (0)

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

int main(void) {
	static uint8_t wav[44 + 8000];
	static const uint8_t mid[] = {
		'M','T','h','d', 0,0,0,6, 0,0, 0,1, 0,96,
		'M','T','r','k', 0,0,0,23,
		0x00, 0xFF, 0x51, 3, 0x07, 0xA1, 0x20,		/* tempo 500000 */
		0x00, 0x90, 60, 100,					/* do4 */
		0x00, 0x90, 64, 100,					/* mi4 */
		0x60, 0x80, 60, 0,					/* fin après 96 ticks = 0,5 s */
		0x00, 0x80, 64, 0,
		0x00, 0xFF, 0x2F, 0
	};
	void *cb; int a0, a1, i, n;
	short *pcm = (short *)(wav + 44);
	uint8_t mid2[sizeof(mid)];

	memcpy(wav, "RIFF", 4); put32(wav + 4, 36 + 16000); memcpy(wav + 8, "WAVEfmt ", 8);
	put32(wav + 16, 16); wav[20] = 1; wav[22] = 1; put32(wav + 24, 8000); put32(wav + 28, 16000); wav[32] = 2; wav[34] = 16;
	memcpy(wav + 36, "data", 4); put32(wav + 40, 8000);
	for (i = 0; i < 4000; i++) pcm[i] = (short)(8000 * sin(i * 0.3));		/* 0,5 s à 8 kHz */

	CHECK(mre_audio_play((const uint8_t *)"ID3\x03\0\0\0\0\0\0\0\0\0\0", 14, 1, 0, 0) == -1, "MP3 refusé (pas de décodeur)");
	CHECK(mre_audio_play(wav, 20, 1, 0, 0) == -1, "WAV tronqué refusé");

	CHECK(mre_audio_play(wav, sizeof(wav), 1, (void *)0x1234, 0) == 1, "WAV accepté");
	CHECK(mre_audio_playing(), "lecture en cours");
	n = 0;
	while (mre_audio_playing() && n++ < 100) mre_audio_pump();
	CHECK(!mre_audio_playing() && n < 100, "le WAV se termine tout seul");
	CHECK(mre_audio_test_samples >= 8000 - 512 && mre_audio_test_samples <= 8000 + 1024, "durée : 0,5 s à 16 kHz = ~8000 échantillons");
	CHECK(mre_audio_test_peak > 3000, "le son n'est pas muet");
	CHECK(mre_audio_next_event(&cb, &a0, &a1) && cb == (void *)0x1234 && a0 == 5, "événement de fin de WAV (END_OF_FILE = 5)");

	mre_audio_test_samples = 0; mre_audio_test_peak = 0;
	memcpy(mid2, mid, sizeof(mid));
	CHECK(mre_audio_play(mid2, sizeof(mid2), 1, (void *)0x5678, 0) == 1, "MIDI accepté");
	n = 0;
	while (mre_audio_playing() && n++ < 200) mre_audio_pump();
	CHECK(!mre_audio_playing() && n < 200, "le MIDI se termine tout seul");
	CHECK(mre_audio_test_samples >= 8000 && mre_audio_test_samples < 16000, "durée MIDI ~0,5 s + relâchement");
	CHECK(mre_audio_test_peak > 1500, "le MIDI joue des notes");
	CHECK(mre_audio_next_event(&cb, &a0, &a1) && cb == (void *)0x5678 && a0 == 1 && a1 == 2, "événement de fin MIDI (handle 1, STOP = 2)");

	/* répétition sans fin + pause + arrêt */
	CHECK(mre_audio_play(mid2, sizeof(mid2), 0, 0, 0) == 1, "MIDI en boucle");
	for (i = 0; i < 60; i++) mre_audio_pump();
	CHECK(mre_audio_playing(), "la boucle continue après 2 s");
	mre_audio_pause(1, 1);
	CHECK(!mre_audio_playing(), "pause");
	mre_audio_pause(1, 0);
	mre_audio_stop_all();
	CHECK(!mre_audio_playing(), "arrêt");
	mre_audio_shutdown();
	printf(fails ? "AUDIO : %d ECHEC(S)\n" : "AUDIO TOUT OK\n", fails);
	return fails != 0;
}
