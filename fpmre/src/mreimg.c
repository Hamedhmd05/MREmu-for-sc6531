/* mreimg.c - voir mreimg.h */
#include <stdlib.h>
#include <string.h>
#include "mreimg.h"
#include "zinf.h"

#define MAXDIM 2048

static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static int le16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint16_t rgb565(int r, int g, int b) {
	uint16_t c = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | ((b & 0xFF) >> 3));
	return c == MRE_IMG_TRANS ? (uint16_t)(MRE_IMG_TRANS - 1) : c;	/* un pixel opaque ne doit pas valoir la couleur de transparence */
}

/* ---------------- PNG ---------------- */
static int is_png(const uint8_t *d, int len) { return len >= 33 && !memcmp(d, "\x89PNG\r\n\x1a\n", 8); }

static int paeth(int a, int b, int c) {
	int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
	return (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
}

static int png_decode(const uint8_t *d, int len, int *ow, int *oh, uint16_t **opx, int *has_trans) {
	int pos = 8, w = 0, h = 0, depth = 0, ctype = 0, inter = 0, ch, bpp_bits, rowb, bpp, y, x, k, ntrns = 0, have_key = 0;
	uint8_t pal[256][3], palpha[256];
	uint32_t key[3] = { 0, 0, 0 }, idat_len = 0, idat_cap = 0;
	uint8_t *idat = NULL, *raw = NULL;
	uint16_t *px = NULL;
	size_t rawlen = 0, outlen = 0;
	int trans_any = 0;
	memset(palpha, 255, sizeof(palpha));
	while (pos + 12 <= len) {
		uint32_t sz = be32(d + pos);
		const uint8_t *t = d + pos + 4, *body = d + pos + 8;
		if (sz > (uint32_t)(len - pos - 12)) break;
		if (!memcmp(t, "IHDR", 4) && sz >= 13) {
			w = (int)be32(body); h = (int)be32(body + 4); depth = body[8]; ctype = body[9]; inter = body[12];
		} else if (!memcmp(t, "PLTE", 4)) {
			uint32_t n = sz / 3 > 256 ? 256 : sz / 3, i;
			for (i = 0; i < n; i++) { pal[i][0] = body[3 * i]; pal[i][1] = body[3 * i + 1]; pal[i][2] = body[3 * i + 2]; }
		} else if (!memcmp(t, "tRNS", 4)) {
			if (ctype == 3) { uint32_t i; for (i = 0; i < sz && i < 256; i++) palpha[i] = body[i]; ntrns = (int)sz; }
			else if (ctype == 0 && sz >= 2) { key[0] = (uint32_t)((body[0] << 8) | body[1]); have_key = 1; }
			else if (ctype == 2 && sz >= 6) { key[0] = (uint32_t)((body[0] << 8) | body[1]); key[1] = (uint32_t)((body[2] << 8) | body[3]); key[2] = (uint32_t)((body[4] << 8) | body[5]); have_key = 1; }
		} else if (!memcmp(t, "IDAT", 4)) {
			if (idat_len + sz > idat_cap) {
				uint8_t *n;
				idat_cap = (idat_len + sz) * 2 + 1024;
				n = (uint8_t *)realloc(idat, idat_cap);
				if (!n) { free(idat); return -1; }
				idat = n;
			}
			memcpy(idat + idat_len, body, sz); idat_len += sz;
		} else if (!memcmp(t, "IEND", 4)) break;
		pos += 12 + (int)sz;
	}
	(void)ntrns;
	ch = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : ctype == 6 ? 4 : 0;
	if (!idat || !ch || w <= 0 || h <= 0 || w > MAXDIM || h > MAXDIM || inter || (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16)
	    || (ctype == 3 && depth > 8) || ((ctype == 2 || ctype == 4 || ctype == 6) && depth < 8)) { free(idat); return -1; }
	bpp_bits = ch * depth;
	rowb = (w * bpp_bits + 7) >> 3;
	bpp = (bpp_bits + 7) >> 3;
	rawlen = (size_t)h * (size_t)(rowb + 1);
	raw = (uint8_t *)malloc(rawlen);
	px = (uint16_t *)malloc((size_t)w * h * 2);
	if (!raw || !px) { free(idat); free(raw); free(px); return -1; }
	if (zinf(idat, idat_len, raw, rawlen, &outlen) < 0 || outlen < rawlen) { free(idat); free(raw); free(px); return -1; }
	free(idat);
	/* défiltrage sur place */
	for (y = 0; y < h; y++) {
		uint8_t *row = raw + (size_t)y * (rowb + 1), f = row[0], *cur = row + 1, *prev = y ? row - (rowb + 1) + 1 : NULL;
		for (x = 0; x < rowb; x++) {
			int a = x >= bpp ? cur[x - bpp] : 0, b = prev ? prev[x] : 0, c = (prev && x >= bpp) ? prev[x - bpp] : 0, v = cur[x];
			switch (f) {
			case 1: v += a; break;
			case 2: v += b; break;
			case 3: v += (a + b) >> 1; break;
			case 4: v += paeth(a, b, c); break;
			default: break;
			}
			cur[x] = (uint8_t)v;
		}
	}
	/* conversion */
	for (y = 0; y < h; y++) {
		const uint8_t *cur = raw + (size_t)y * (rowb + 1) + 1;
		for (x = 0; x < w; x++) {
			int r = 0, g = 0, b = 0, a = 255;
			uint32_t gv = 0;
			if (ctype == 3 || ctype == 0) {
				uint32_t v;
				if (depth == 8) v = cur[x];
				else if (depth == 16) v = (uint32_t)((cur[2 * x] << 8) | cur[2 * x + 1]);
				else { int bit = x * depth; v = (cur[bit >> 3] >> (8 - depth - (bit & 7))) & ((1u << depth) - 1u); }
				if (ctype == 3) { r = pal[v][0]; g = pal[v][1]; b = pal[v][2]; a = palpha[v]; }
				else {
					gv = v;
					if (depth == 16) r = (int)(v >> 8);
					else if (depth == 8) r = (int)v;
					else r = (int)(v * (depth == 1 ? 255u : depth == 2 ? 85u : 17u));	/* 1, 2 ou 4 bits -> 0..255 sans division */
					g = b = r;
					if (have_key && v == key[0]) a = 0;
				}
			} else if (ctype == 2) {
				if (depth == 8) { r = cur[3 * x]; g = cur[3 * x + 1]; b = cur[3 * x + 2]; if (have_key && (uint32_t)r == key[0] && (uint32_t)g == key[1] && (uint32_t)b == key[2]) a = 0; }
				else { r = cur[6 * x]; g = cur[6 * x + 2]; b = cur[6 * x + 4]; if (have_key && (uint32_t)((cur[6 * x] << 8) | cur[6 * x + 1]) == key[0] && (uint32_t)((cur[6 * x + 2] << 8) | cur[6 * x + 3]) == key[1] && (uint32_t)((cur[6 * x + 4] << 8) | cur[6 * x + 5]) == key[2]) a = 0; }
			} else if (ctype == 4) {
				k = depth == 8 ? 2 * x : 4 * x;
				r = g = b = cur[k]; a = depth == 8 ? cur[k + 1] : cur[k + 2];
			} else {
				k = depth == 8 ? 4 * x : 8 * x;
				r = cur[k]; g = cur[k + (depth == 8 ? 1 : 2)]; b = cur[k + (depth == 8 ? 2 : 4)]; a = cur[k + (depth == 8 ? 3 : 6)];
			}
			(void)gv;
			if (a < 128) { px[y * w + x] = (uint16_t)MRE_IMG_TRANS; trans_any = 1; }
			else px[y * w + x] = rgb565(r, g, b);
		}
	}
	free(raw);
	*ow = w; *oh = h; *opx = px; *has_trans = trans_any;
	return 0;
}

/* ---------------- GIF (première image) ---------------- */
typedef struct { uint16_t prefix[4096]; uint8_t suffix[4096], stack[4097]; } lzw_t;

static int gif_decode(const uint8_t *d, int len, int *ow, int *oh, uint16_t **opx, int *has_trans) {
	int w, h, pos = 13, gct = 0, gct_n = 0, trans = -1, x0, y0, iw, ih, flags, i, interlace, minc;
	const uint8_t *gtab = NULL, *ctab;
	uint16_t *px;
	uint8_t *idx;
	lzw_t *lz;
	int clear, endc, nextc, csize, prevc = -1, mask, bits = 0, nbits = 0, pix = 0, total, trans_any = 0, passn = 0, row = 0;
	int cn;
	if (len < 14 || (memcmp(d, "GIF87a", 6) && memcmp(d, "GIF89a", 6))) return -1;
	w = le16(d + 6); h = le16(d + 8); flags = d[10];
	if (w <= 0 || h <= 0 || w > MAXDIM || h > MAXDIM) return -1;
	if (flags & 0x80) { gct = 1; gct_n = 2 << (flags & 7); gtab = d + 13; pos = 13 + 3 * gct_n; }
	(void)gct;
	if (pos > len) return -1;
	for (;;) {
		if (pos >= len) return -1;
		if (d[pos] == 0x21) {					/* extension */
			int type = pos + 1 < len ? d[pos + 1] : 0;
			pos += 2;
			if (type == 0xF9 && pos + 5 < len && d[pos] >= 4 && (d[pos + 1] & 1)) trans = d[pos + 4];
			while (pos < len && d[pos]) pos += 1 + d[pos];
			pos++;
		} else if (d[pos] == 0x2C) break;
		else return -1;
	}
	if (pos + 10 > len) return -1;
	x0 = le16(d + pos + 1); y0 = le16(d + pos + 3); iw = le16(d + pos + 5); ih = le16(d + pos + 7); flags = d[pos + 9];
	pos += 10;
	interlace = flags & 0x40;
	ctab = gtab; cn = gct_n;
	if (flags & 0x80) { cn = 2 << (flags & 7); ctab = d + pos; pos += 3 * cn; }
	if (!ctab || pos >= len || iw <= 0 || ih <= 0) return -1;
	minc = d[pos++];
	if (minc < 2 || minc > 8) return -1;
	px = (uint16_t *)malloc((size_t)w * h * 2);
	idx = (uint8_t *)malloc((size_t)iw * ih);
	lz = (lzw_t *)malloc(sizeof(lzw_t));
	if (!px || !idx || !lz) { free(px); free(idx); free(lz); return -1; }
	for (i = 0; i < w * h; i++) px[i] = (uint16_t)MRE_IMG_TRANS;
	trans_any = 1;
	clear = 1 << minc; endc = clear + 1; nextc = endc + 1; csize = minc + 1; mask = (1 << csize) - 1;
	total = iw * ih;
	while (pos < len && pix < total) {
		int bl = d[pos++], e;
		if (!bl) break;
		for (e = 0; e < bl && pos < len && pix < total; e++) {
			bits |= d[pos++] << nbits; nbits += 8;
			while (nbits >= csize && pix < total) {
				int code = bits & mask, stp;
				bits >>= csize; nbits -= csize;
				if (code == clear) { nextc = endc + 1; csize = minc + 1; mask = (1 << csize) - 1; prevc = -1; continue; }
				if (code == endc) { pix = total; break; }
				if (prevc < 0) {
					if (code >= clear) { free(px); free(idx); free(lz); return -1; }
					idx[pix++] = (uint8_t)code; prevc = code; continue;
				}
				{
					int cur = code, sp = 0, first;
					if (code >= nextc) { if (code > nextc) { free(px); free(idx); free(lz); return -1; } lz->stack[sp++] = 0; cur = prevc; }
					while (cur >= clear && sp < 4096) { lz->stack[sp++] = lz->suffix[cur]; cur = lz->prefix[cur]; }
					lz->stack[sp++] = (uint8_t)cur;
					first = lz->stack[sp - 1];
					if (code >= nextc) lz->stack[0] = (uint8_t)first;
					for (stp = sp - 1; stp >= 0 && pix < total; stp--) idx[pix++] = lz->stack[stp];
					if (nextc < 4096) { lz->prefix[nextc] = (uint16_t)prevc; lz->suffix[nextc] = (uint8_t)first; nextc++; if (nextc > mask && csize < 12) { csize++; mask = (1 << csize) - 1; } }
					prevc = code;
				}
			}
		}
	}
	/* palette -> RGB565 sur le grand canevas (avec ordre des lignes si entrelacé) */
	{
		int y;
		for (y = 0; y < ih; y++) {
			int dy, x;
			if (!interlace) dy = y;
			else {
				static const uint8_t start[4] = { 0, 4, 2, 1 }, step[4] = { 8, 8, 4, 2 };
				dy = row;
				row += step[passn];
				if (row >= ih) { passn++; row = passn < 4 ? start[passn] : 0; }
			}
			for (x = 0; x < iw; x++) {
				int c = idx[y * iw + x], X = x0 + x, Y = y0 + dy;
				if (X >= w || Y >= h || X < 0 || Y < 0) continue;
				if (c == trans || c >= cn) continue;
				px[Y * w + X] = rgb565(ctab[3 * c], ctab[3 * c + 1], ctab[3 * c + 2]);
			}
		}
	}
	free(idx); free(lz);
	*ow = w; *oh = h; *opx = px; *has_trans = trans_any;
	return 0;
}

/* ---------------- BMP ---------------- */
static int bmp_decode(const uint8_t *d, int len, int *ow, int *oh, uint16_t **opx, int *has_trans) {
	int off, dib, w, h, bpp, comp, topdown = 0, ncol, y, x, stride;
	const uint8_t *pal;
	uint16_t *px;
	if (len < 54 || d[0] != 'B' || d[1] != 'M') return -1;
	off = (int)le32(d + 10); dib = (int)le32(d + 14);
	if (dib < 40) return -1;
	w = (int)le32(d + 18); h = (int)le32(d + 22); bpp = le16(d + 28); comp = (int)le32(d + 30); ncol = (int)le32(d + 46);
	if (h < 0) { h = -h; topdown = 1; }
	if (w <= 0 || h <= 0 || w > MAXDIM || h > MAXDIM || (comp != 0 && comp != 3) || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32)) return -1;
	if (!ncol && bpp <= 8) ncol = 1 << bpp;
	pal = d + 14 + dib;
	stride = ((w * bpp + 31) >> 5) << 2;
	if (off < 0 || (long)off + (long)stride * h > len) return -1;
	px = (uint16_t *)malloc((size_t)w * h * 2);
	if (!px) return -1;
	for (y = 0; y < h; y++) {
		const uint8_t *row = d + off + (size_t)(topdown ? y : h - 1 - y) * stride;
		for (x = 0; x < w; x++) {
			int r, g, b;
			if (bpp == 24) { b = row[3 * x]; g = row[3 * x + 1]; r = row[3 * x + 2]; }
			else if (bpp == 32) { b = row[4 * x]; g = row[4 * x + 1]; r = row[4 * x + 2]; }
			else {
				int bit = x * bpp, v = (row[bit >> 3] >> (8 - bpp - (bit & 7))) & ((1 << bpp) - 1);
				if (v >= ncol || 14 + dib + 4 * v + 3 > len) v = 0;
				b = pal[4 * v]; g = pal[4 * v + 1]; r = pal[4 * v + 2];
			}
			px[y * w + x] = rgb565(r, g, b);
		}
	}
	*ow = w; *oh = h; *opx = px; *has_trans = 0;
	return 0;
}

/* ---------------- API ---------------- */
int mre_img_info(const uint8_t *d, int len, int *w, int *h) {
	if (!d || len < 24) return -1;
	if (is_png(d, len)) { *w = (int)be32(d + 16); *h = (int)be32(d + 20); return 0; }
	if (!memcmp(d, "GIF8", 4)) { *w = le16(d + 6); *h = le16(d + 8); return 0; }
	if (d[0] == 'B' && d[1] == 'M' && len >= 26) { int hh = (int)le32(d + 22); *w = (int)le32(d + 18); *h = hh < 0 ? -hh : hh; return 0; }
	return -1;
}

int mre_img_decode(const uint8_t *d, int len, int *w, int *h, uint16_t **px, int *has_trans) {
	if (!d || len < 24) return -1;
	if (is_png(d, len)) return png_decode(d, len, w, h, px, has_trans);
	if (!memcmp(d, "GIF8", 4)) return gif_decode(d, len, w, h, px, has_trans);
	if (d[0] == 'B' && d[1] == 'M') return bmp_decode(d, len, w, h, px, has_trans);
	return -1;
}
