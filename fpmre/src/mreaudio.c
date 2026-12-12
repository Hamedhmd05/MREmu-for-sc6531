/* mreaudio.c - sortie mono 16 bits à 16 kHz ; le backend B310E découpe chaque bloc de 512 en banques DMA de 160 trames. */
#include <stdlib.h>
#include <string.h>
#include "mreaudio.h"

extern void mre_log(const char *s);			/* journal affiché à l'écran (mrert.c) */

#define RATE 16000
#define CHUNK 512
#define NVOICE 8
#define NEV 8

static int hw_ready, volume_pc = 60;

uint32_t mre_udiv(uint32_t n, uint32_t d) {
	uint32_t q = 0, r = 0;
	int i;
	if (!d) return 0;
	for (i = 31; i >= 0; i--) {
		r = (r << 1) | ((n >> i) & 1u);
		if (r >= d) { r -= d; q |= 1u << i; }
	}
	return q;
}
int mre_sdiv(int a, int b) {
	uint32_t q = mre_udiv(a < 0 ? 0u - (uint32_t)a : (uint32_t)a, b < 0 ? 0u - (uint32_t)b : (uint32_t)b);
	return (a < 0) != (b < 0) ? -(int)q : (int)q;
}

/* ---------- sortie matérielle ---------- */
#ifdef MRE_HOST_TEST
long mre_audio_test_samples; int mre_audio_test_peak;
static int hw_open(int rate) { (void)rate; return 0; }
static int hw_busy(void) { return 0; }
static void hw_write(const int16_t *b, int n) {
	int i;
	for (i = 0; i < n; i++) { int v = b[i] < 0 ? -b[i] : b[i]; if (v > mre_audio_test_peak) mre_audio_test_peak = v; }
	mre_audio_test_samples += n;
}
static void hw_finish(void) { }
static void hw_close(void) { }
static void hw_volume(int pc) { (void)pc; }
#else
#include "audio_driver.h"
static int hw_open(int rate) {
#ifdef MRE_NO_AUDIO						/* -DMRE_NO_AUDIO : coupe le son (pour savoir si le pilote est en cause) */
	(void)rate;
	return -1;
#else
	mre_log("snd: codec init...");			/* si le téléphone fige juste après : audio_codec_init bloque */
	if (audio_codec_init(rate) != 0) { mre_log("snd: codec init FAIL"); return -1; }
	mre_log("snd: codec ok");
	audio_codec_set_path(AUDIO_PATH_SPEAKER);
	return 0;
#endif
}
static int hw_busy(void) { return audio_codec_busy(); }
static void hw_write(const int16_t *b, int n) {
	if (audio_codec_start_playback(b, n) != 0) {
		mre_log("snd: DMA start FAIL");
		audio_codec_power_down();
		hw_ready = 0;
		mre_audio_stop_all();
	}
}
static void hw_finish(void) { audio_codec_finish(); }
static void hw_close(void) { audio_codec_power_down(); }
static void hw_volume(int pc) { audio_codec_set_volume(pc); }
#endif

/* ---------- événements ---------- */
static struct { void *cb; int a0, a1; } evq[NEV];
static int ev_n;
static void push_event(void *cb, int a0, int a1) {
	if (!cb || ev_n >= NEV) return;
	evq[ev_n].cb = cb; evq[ev_n].a0 = a0; evq[ev_n].a1 = a1; ev_n++;
}
int mre_audio_next_event(void **cb, int *a0, int *a1) {
	int i;
	if (!ev_n) return 0;
	*cb = evq[0].cb; *a0 = evq[0].a0; *a1 = evq[0].a1;
	for (i = 1; i < ev_n; i++) evq[i - 1] = evq[i];
	ev_n--;
	return 1;
}

/* ---------- WAV ---------- */
typedef struct {
	const uint8_t *d; uint8_t *own;
	uint32_t data_off, frames, pos;		/* pos : position en 16.16 */
	uint32_t step; int ch, bits, rate, active, paused, left; void *cb;
} wav_t;
static wav_t wav;

static uint32_t rd32le(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static int rd16le(const uint8_t *p) { return p[0] | (p[1] << 8); }

void mre_audio_stop_wav(void) {
	if (wav.own) free(wav.own);
	memset(&wav, 0, sizeof(wav));
}

static int wav_start(const uint8_t *d, int len, int repeat, void *cb, uint8_t *own) {
	int pos = 12, fmt_ok = 0, ch = 0, bits = 0;
	uint32_t rate = 0, doff = 0, dlen = 0;
	while (pos + 8 <= len) {
		uint32_t sz = rd32le(d + pos + 4);
		if (!memcmp(d + pos, "fmt ", 4) && sz >= 16 && pos + 8 + 16 <= len) {
			fmt_ok = rd16le(d + pos + 8) == 1;		/* PCM seulement */
			ch = rd16le(d + pos + 10); rate = rd32le(d + pos + 12); bits = rd16le(d + pos + 22);
		} else if (!memcmp(d + pos, "data", 4)) {
			doff = (uint32_t)pos + 8; dlen = sz;
			if (doff > (uint32_t)len) dlen = 0; else if (dlen > (uint32_t)len - doff) dlen = (uint32_t)len - doff;
			break;
		}
		pos += 8 + (int)((sz + 1) & ~1u);
	}
	if (!fmt_ok || (ch != 1 && ch != 2) || (bits != 8 && bits != 16) || rate < 2000 || rate > 48000 || !dlen) return -1;
	mre_audio_stop_wav();
	wav.d = d; wav.own = own; wav.data_off = doff; wav.ch = ch; wav.bits = bits;
	wav.frames = dlen >> (ch * bits == 32 ? 2 : ch * bits == 16 ? 1 : 0);	/* octets par trame : 1, 2 ou 4 */
		
	wav.step = (rate << 16) / RATE;					/* rate <= 48000 : tient dans 32 bits */
	wav.rate = (int)rate;
	wav.left = repeat > 0 && repeat < 9 ? repeat : 0;		/* 0 = sans fin */
	wav.cb = cb; wav.active = 1;
	return 1;
}

static int wav_sample(void) {
	uint32_t f = wav.pos >> 16;
	const uint8_t *p;
	int v;
	if (f >= wav.frames) {
		if (wav.left == 1 || (wav.left > 1 && --wav.left == 0)) {
			void *cb = wav.cb;
			mre_audio_stop_wav();
			push_event(cb, 5, 0);			/* VM_AUDIO_RESULT_END_OF_FILE */
			return 0;
		}
		wav.pos = 0; f = 0;
	}
	p = wav.d + wav.data_off + f * (uint32_t)(wav.ch * wav.bits / 8);
	if (wav.bits == 16) { v = (int16_t)rd16le(p); if (wav.ch == 2) v = (v + (int16_t)rd16le(p + 2)) / 2; }
	else { v = (p[0] - 128) << 8; if (wav.ch == 2) v = (v + ((p[1] - 128) << 8)) / 2; }
	wav.pos += wav.step;
	return v;
}

/* ---------- MIDI ---------- */
typedef struct { const uint8_t *p, *end; uint32_t next; uint8_t run; int done; } trk_t;
typedef struct { int ch, note, amp, rel, on; uint32_t phase, inc, lfsr; } voice_t;
typedef struct {
	const uint8_t *d; uint8_t *own;
	int ntrk, div, active, paused, left;
	void *cb; trk_t trk[16]; const uint8_t *tstart[16];
	uint32_t tempo, ms; uint64_t tick_x64k;
	uint8_t vol[16], expr[16];
	voice_t v[NVOICE];
} mid_t;
static mid_t mid;
static uint32_t note_inc[128];

/* incrément de phase (2^32 = un cycle) des notes 0 à 11 pour RATE = 16000 ; chaque octave double la valeur. Entiers purs : la puce n'a ni FPU
 * ni libgcc dans l'édition de liens (les double faisaient échouer le lien : __aeabi_dmul...). */
static const uint32_t base_inc[12] = { 2194674, 2325176, 2463438, 2609922, 2765116, 2929538, 3103738, 3288296, 3483828, 3690987, 3910465, 4142993 };
static void init_notes(void) {
	int n;
	if (note_inc[1]) return;
	for (n = 0; n < 128; n++) { int k = n, oct = 0; while (k >= 12) { k -= 12; oct++; } note_inc[n] = base_inc[k] << oct; }
}

void mre_audio_stop_midi(void) {
	if (mid.own) free(mid.own);
	memset(&mid, 0, sizeof(mid));
}

static uint32_t varlen(trk_t *t) {
	uint32_t v = 0;
	int i;
	for (i = 0; i < 4 && t->p < t->end; i++) { uint8_t b = *t->p++; v = (v << 7) | (b & 0x7F); if (!(b & 0x80)) break; }
	return v;
}

/* remet toutes les pistes au début (pour la répétition) */
static void midi_rewind(void) {
	int i;
	for (i = 0; i < mid.ntrk; i++) {
		trk_t *t = &mid.trk[i];
		t->p = mid.tstart[i]; t->done = 0; t->run = 0;
		t->next = varlen(t);
	}
	mid.tempo = 500000; mid.tick_x64k = 0;
	memset(mid.v, 0, sizeof(mid.v));
}

static int midi_start(const uint8_t *d, int len, int repeat, void *cb, uint8_t *own) {
	int pos, ntrk, k = 0, i;
	if (len < 14 || memcmp(d, "MThd", 4)) return -1;
	ntrk = (d[10] << 8) | d[11];
	if ((d[12] & 0x80) || !((d[12] << 8) | d[13])) return -1;	/* division SMPTE : non gérée */
	init_notes();
	mre_audio_stop_midi();
	mid.d = d; mid.own = own; mid.div = (d[12] << 8) | d[13];
	pos = 8 + (int)((d[4] << 24) | (d[5] << 16) | (d[6] << 8) | d[7]);
	for (i = 0; i < ntrk && k < 16 && pos + 8 <= len; i++) {
		uint32_t sz = ((uint32_t)d[pos + 4] << 24) | ((uint32_t)d[pos + 5] << 16) | ((uint32_t)d[pos + 6] << 8) | d[pos + 7];
		if (!memcmp(d + pos, "MTrk", 4)) {
			trk_t *t = &mid.trk[k];
			if (sz > (uint32_t)(len - pos - 8)) sz = (uint32_t)(len - pos - 8);
			t->p = d + pos + 8; t->end = t->p + sz; t->done = 0; t->run = 0;
			mid.tstart[k] = t->p;
			t->next = varlen(t);
			k++;
		}
		pos += 8 + (int)sz;
	}
	if (!k) { mid.d = NULL; mid.own = NULL; return -1; }
	mid.ntrk = k; mid.tempo = 500000; mid.tick_x64k = 0; mid.ms = 0;
	for (i = 0; i < 16; i++) { mid.vol[i] = 100; mid.expr[i] = 127; }
	mid.left = repeat > 0 && repeat < 9 ? repeat : 0;
	mid.cb = cb; mid.active = 1;
	return 1;
}

static void note_off(int ch, int note) {
	int i;
	for (i = 0; i < NVOICE; i++) if (mid.v[i].on && !mid.v[i].rel && mid.v[i].ch == ch && mid.v[i].note == note) mid.v[i].rel = 1;
}
static void note_on(int ch, int note, int vel) {
	int i, pick = 0, best = -1;
	voice_t *v;
	if (!vel) { note_off(ch, note); return; }
	for (i = 0; i < NVOICE; i++) {
		int score = !mid.v[i].on ? 1000 : mid.v[i].rel ? 500 : 0;
		if (score > best) { best = score; pick = i; }
	}
	v = &mid.v[pick];
	v->on = 1; v->rel = 0; v->ch = ch; v->note = note; v->phase = 0; v->lfsr = 0xACE1u + (uint32_t)note;
	v->inc = note_inc[note & 127];
	v->amp = (((vel * 3000) >> 7) * mid.vol[ch] >> 7) * mid.expr[ch] >> 7;
}

static void midi_event(trk_t *t) {
	uint8_t st = *t->p;
	if (st < 0x80) st = t->run; else t->p++;
	if (st == 0xFF) {
		uint8_t type = t->p < t->end ? *t->p++ : 0;
		uint32_t l = varlen(t);
		if (type == 0x51 && l >= 3 && t->p + 3 <= t->end) mid.tempo = ((uint32_t)t->p[0] << 16) | ((uint32_t)t->p[1] << 8) | t->p[2];
		if (type == 0x2F) t->done = 1;
		t->p += l;
	} else if (st == 0xF0 || st == 0xF7) {
		t->p += varlen(t);
	} else if (st >= 0x80) {
		int ch = st & 15, a, b = 0;
		t->run = st;
		a = t->p < t->end ? *t->p++ : 0;
		if ((st & 0xF0) != 0xC0 && (st & 0xF0) != 0xD0) b = t->p < t->end ? *t->p++ : 0;
		switch (st & 0xF0) {
		case 0x80: note_off(ch, a); break;
		case 0x90: note_on(ch, a, b); break;
		case 0xB0:
			if (a == 7) mid.vol[ch] = (uint8_t)b;
			else if (a == 11) mid.expr[ch] = (uint8_t)b;
			else if (a == 120 || a == 123) { int i; for (i = 0; i < NVOICE; i++) if (mid.v[i].ch == ch && mid.v[i].on) mid.v[i].rel = 1; }
			break;
		}
	} else t->p = t->end;
	if (t->p >= t->end) t->done = 1;
}

/* avance la partition d'un bloc de 16 échantillons (1 ms) ; renvoie 0 quand tout est fini */
static int midi_advance(void) {
	int i, alive = 0;
	/* un bloc = 1 ms. Durée d'un tick en µs (division 32 bits), puis nombre de ticks (x65536) par ms : 65536000 / µs_par_tick */
	uint32_t upt = mre_udiv(mid.tempo + (uint32_t)mid.div / 2, (uint32_t)mid.div);
	if (!upt) upt = 1;
	mid.tick_x64k += mre_udiv(65536000u, upt);
	mid.ms++;
	for (i = 0; i < mid.ntrk; i++) {
		trk_t *t = &mid.trk[i];
		int guard = 0;
		while (!t->done && ((uint64_t)t->next << 16) <= mid.tick_x64k && guard++ < 64) {
			midi_event(t);
			if (!t->done) t->next += varlen(t);
		}
		if (!t->done) alive = 1;
	}
	return alive;
}

static int midi_mix16(int16_t *out) {			/* ajoute 16 échantillons du MIDI à out */
	int i, s;
	for (i = 0; i < NVOICE; i++) {
		voice_t *v = &mid.v[i];
		if (!v->on) continue;
		for (s = 0; s < 16; s++) {
			int x;
			if (v->ch == 9) { v->lfsr = (v->lfsr >> 1) ^ (-(v->lfsr & 1u) & 0xB400u); x = (v->lfsr & 1) ? v->amp : -v->amp; }
			else { x = (v->phase & 0x80000000u) ? v->amp : -v->amp; v->phase += v->inc; }
			{ int m = out[s] + x; out[s] = (int16_t)(m > 32767 ? 32767 : m < -32768 ? -32768 : m); }
		}
		if (v->ch == 9 || v->rel) { v->amp = (v->amp * (v->ch == 9 ? 14 : 12)) >> 4; if (v->amp < 20) v->on = 0; }
	}
	return 0;
}

/* ---------- API ---------- */
int mre_audio_play(const uint8_t *d, int len, int repeat, void *cb, uint8_t *own) {
	if (!d || len < 12) return -1;
	if (!memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WAVE", 4)) return wav_start(d, len, repeat, cb, own);
	if (!memcmp(d, "MThd", 4)) return midi_start(d, len, repeat, cb, own);
	return -1;
}
void mre_audio_stop_all(void) {
	mre_audio_stop_wav();
	mre_audio_stop_midi();
#ifndef MRE_HOST_TEST
	if (hw_ready) audio_codec_stop_playback();
#endif
}
void mre_audio_pause(int midi, int on) { if (midi) mid.paused = on; else wav.paused = on; }
int mre_audio_playing(void) { return (wav.active && !wav.paused) || (mid.active && !mid.paused); }
int mre_audio_time_ms(int midi) {
	if (midi) return (int)mid.ms;
	if (wav.active && wav.rate > 0) { uint32_t fr = wav.pos >> 16, rt = (uint32_t)wav.rate, q = mre_udiv(fr, rt); return (int)(q * 1000 + mre_udiv((fr - q * rt) * 1000, rt)); }
	return 0;
}
void mre_audio_set_volume(int pc) {
	volume_pc = pc < 0 ? 0 : pc > 100 ? 100 : pc;
	if (hw_ready) hw_volume(volume_pc);
}

void mre_audio_pump(void) {
	static int16_t buf[CHUNK];
	int i, j;
	/* Keep polling the last DMA bank even after the WAV/MIDI parser reaches
	 * EOF. The B310E VBC needs one extra silent bank to drain cleanly. */
	if (hw_ready && hw_busy()) return;
	if (!mre_audio_playing()) {
		if (hw_ready) hw_finish();
		return;
	}
	if (!hw_ready) {
		if (hw_open(RATE) != 0) { mre_audio_stop_all(); return; }
		hw_ready = 1;
		hw_volume(volume_pc);
	}
	if (hw_busy()) return;
	memset(buf, 0, sizeof(buf));
	if (wav.active && !wav.paused) for (i = 0; i < CHUNK && wav.active; i++) buf[i] = (int16_t)wav_sample();
	if (mid.active && !mid.paused) {
		for (j = 0; j < CHUNK; j += 16) {
			if (!midi_advance()) {
				int busy = 0;
				for (i = 0; i < NVOICE; i++) busy |= mid.v[i].on;
				if (!busy) {
					void *cb = mid.cb;
					if (mid.left == 1 || (mid.left > 1 && --mid.left == 0)) { mre_audio_stop_midi(); push_event(cb, 1, 2); break; }	/* VM_STATE_MIDI_STOP */
					midi_rewind();					/* répétition (ou sans fin) */
					break;
				}
			}
			midi_mix16(buf + j);
		}
	}
	hw_write(buf, CHUNK);
}

void mre_audio_shutdown(void) {
	mre_audio_stop_all();
	if (hw_ready) { hw_close(); hw_ready = 0; }
}
