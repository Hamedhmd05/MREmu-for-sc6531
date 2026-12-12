#include "zinf.h"

typedef struct { uint16_t count[16]; uint16_t symbol[288]; } huff_t;
typedef struct {
	const uint8_t *in; size_t inlen, inpos;
	uint8_t *out; size_t outlen, outpos;
	uint32_t bb; int bc; int err;
} zs_t;

static int bits(zs_t *s, int need) {
	uint32_t v = s->bb;
	while (s->bc < need) {
		if (s->inpos >= s->inlen) { s->err = -2; return 0; }
		v |= (uint32_t)s->in[s->inpos++] << s->bc;
		s->bc += 8;
	}
	s->bb = v >> need;
	s->bc -= need;
	return (int)(v & ((1u << need) - 1));
}

static int decode(zs_t *s, const huff_t *h) {
	int len, code = 0, first = 0, index = 0;
	for (len = 1; len <= 15; len++) {
		int count;
		code |= bits(s, 1);
		if (s->err) return -1;
		count = h->count[len];
		if (code - count < first) return h->symbol[index + (code - first)];
		index += count; first += count; first <<= 1; code <<= 1;
	}
	return -1;
}

static int build(huff_t *h, const uint16_t *length, int n) {
	int sym, len, left;
	uint16_t offs[16];
	for (len = 0; len <= 15; len++) h->count[len] = 0;
	for (sym = 0; sym < n; sym++) h->count[length[sym]]++;
	if (h->count[0] == n) return 0;
	left = 1;
	for (len = 1; len <= 15; len++) { left <<= 1; left -= h->count[len]; if (left < 0) return left; }
	offs[1] = 0;
	for (len = 1; len < 15; len++) offs[len + 1] = (uint16_t)(offs[len] + h->count[len]);
	for (sym = 0; sym < n; sym++) if (length[sym]) h->symbol[offs[length[sym]]++] = (uint16_t)sym;
	return left;
}

static const uint16_t lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const uint16_t lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const uint16_t dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const uint16_t dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static int codes(zs_t *s, const huff_t *lc, const huff_t *dc) {
	for (;;) {
		int sym = decode(s, lc);
		if (s->err) return s->err;
		if (sym < 0) return -3;
		if (sym < 256) {
			if (s->outpos >= s->outlen) return -4;
			s->out[s->outpos++] = (uint8_t)sym;
		} else if (sym == 256) {
			return 0;
		} else {
			int len, dist;
			sym -= 257;
			if (sym >= 29) return -3;
			len = lbase[sym] + bits(s, lext[sym]);
			sym = decode(s, dc);
			if (s->err) return s->err;
			if (sym < 0 || sym >= 30) return -3;
			dist = dbase[sym] + bits(s, dext[sym]);
			if (s->err) return s->err;
			if ((size_t)dist > s->outpos) return -3;
			if (s->outpos + (size_t)len > s->outlen) return -4;
			while (len--) { s->out[s->outpos] = s->out[s->outpos - (size_t)dist]; s->outpos++; }
		}
	}
}

int zinf(const uint8_t *src, size_t srclen, uint8_t *dst, size_t dstlen, size_t *outlen) {
	zs_t s;
	static huff_t lc, dc, cc;
	static uint16_t lengths[320];
	int last, rc = 0;
	s.in = src; s.inlen = srclen; s.inpos = 0; s.out = dst; s.outlen = dstlen; s.outpos = 0; s.bb = 0; s.bc = 0; s.err = 0;
	if (srclen < 2 || (src[0] & 15) != 8 || ((src[0] << 8) | src[1]) % 31 || (src[1] & 32)) return -1;
	s.inpos = 2;
	do {
		int type = 0;
		last = bits(&s, 1);
		type = bits(&s, 2);
		if (s.err) return s.err;
		if (type == 0) {
			size_t len, nlen;
			s.bb = 0; s.bc = 0;
			if (s.inpos + 4 > s.inlen) return -2;
			len = s.in[s.inpos] | (s.in[s.inpos + 1] << 8);
			nlen = s.in[s.inpos + 2] | (s.in[s.inpos + 3] << 8);
			s.inpos += 4;
			if (len != (~nlen & 0xffff)) return -3;
			if (s.inpos + len > s.inlen) return -2;
			if (s.outpos + len > s.outlen) return -4;
			while (len--) s.out[s.outpos++] = s.in[s.inpos++];
		} else if (type == 1) {
			int i;
			for (i = 0; i < 144; i++) lengths[i] = 8;
			for (; i < 256; i++) lengths[i] = 9;
			for (; i < 280; i++) lengths[i] = 7;
			for (; i < 288; i++) lengths[i] = 8;
			build(&lc, lengths, 288);
			for (i = 0; i < 30; i++) lengths[i] = 5;
			build(&dc, lengths, 30);
			rc = codes(&s, &lc, &dc);
		} else if (type == 2) {
			static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
			int nlen = bits(&s, 5) + 257, ndist = bits(&s, 5) + 1, ncode = bits(&s, 4) + 4, index, err;
			if (s.err) return s.err;
			if (nlen > 286 || ndist > 30) return -3;
			for (index = 0; index < ncode; index++) lengths[order[index]] = (uint16_t)bits(&s, 3);
			for (; index < 19; index++) lengths[order[index]] = 0;
			if (s.err || build(&cc, lengths, 19)) return s.err ? s.err : -3;
			index = 0;
			while (index < nlen + ndist) {
				int sym = decode(&s, &cc);
				if (s.err) return s.err;
				if (sym < 0) return -3;
				if (sym < 16) {
					lengths[index++] = (uint16_t)sym;
				} else {
					int len = 0;
					if (sym == 16) { if (!index) return -3; len = lengths[index - 1]; sym = 3 + bits(&s, 2); }
					else if (sym == 17) sym = 3 + bits(&s, 3);
					else sym = 11 + bits(&s, 7);
					if (s.err) return s.err;
					if (index + sym > nlen + ndist) return -3;
					while (sym--) lengths[index++] = (uint16_t)len;
				}
			}
			if (lengths[256] == 0) return -3;
			err = build(&lc, lengths, nlen);
			if (err && (err < 0 || nlen != lc.count[0] + lc.count[1])) return -3;
			err = build(&dc, lengths + nlen, ndist);
			if (err && (err < 0 || ndist != dc.count[0] + dc.count[1])) return -3;
			rc = codes(&s, &lc, &dc);
		} else {
			return -3;
		}
		if (rc) return rc;
	} while (!last);
	if (outlen) *outlen = s.outpos;
	return 0;
}
