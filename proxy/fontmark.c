/* [lobby] NameMark: IRoN's mark next to the names of IRoN players (2026-12-14, user: "the IRoN logo shows up next to
 * every player's name in the lobby" ... "just IRON with bolts"). The game draws its text with FreeType (inside d3dgl.dll)
 * from the TrueType files Data\Fonts\*.ttf, which the Extended Edition gave a platform symbol at U+E000; the lobby rows
 * already put that character in front of a name (reverse/lobby-indicator.md 4.1). IRoN adds its own one the same way:
 * at start-up each of the game's eight fonts is copied to ronfix\fonts\ with one more glyph, the word IRON
 * (fontmark_glyph.h, from tools/make-logo.py), at FM_CHAR; reads of the game's own file are given the copy through the
 * CreateFileW hook (uiscale.c), where FreeType opens it with fopen (d3dgl 0x10063330). The game's files are not changed,
 * and no font file is shipped: the copies are made on each PC from its own fonts. Drawn in the text's own colour, like
 * the game's symbol. A copy is made again only when its font changed (the 'IRoN' table records the source).
 * The added glyph: glyf and loca get one entry more, hmtx one metric (hhea and maxp follow), cmap's Unicode tables are
 * written anew with FM_CHAR in them (Mac table kept), post becomes version 3 (no glyph names: it lists one per glyph).
 * Tables that list every glyph and are not rebuilt (hdmx, LTSH, VDMX) and the signature (DSIG) are left out.
 * Included by netproxy.c after taunts.c. */
#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)
#include "fontmark_glyph.h"

#define FM_CHAR 0xE001  /* the mark; FM_CHAR + 1..3 = the ping bars, 1 to 3 of 3 */
#define FM_VERSION 4     /* 2: the ping bars; 3: a small bolt head, behind the names, in place of the word IRON in front of them; 4: a helmet (the new logo) */
#define FM_FONTS 8
static const char *const fm_name[FM_FONTS] = {"arial", "arialbd", "arialbi", "ariali", "georgia", "georgiab", "georgiai", "georgiaz"};
static WCHAR fm_copy[FM_FONTS][MAX_PATH + 32];
static int fm_ready;               /* fonts the game is given with the mark */
static int (*fm_next)(DWORD *sp);  /* the hook's user before us */
static volatile LONG fm_said;

static unsigned fm_u16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }
static unsigned fm_u32(const unsigned char *p) { return fm_u16(p) << 16 | fm_u16(p + 2); }
static void fm_w16(unsigned char *p, unsigned v) { p[0] = (unsigned char)(v >> 8), p[1] = (unsigned char)v; }
static void fm_w32(unsigned char *p, unsigned v) { fm_w16(p, v >> 16), fm_w16(p + 2, v & 0xFFFF); }
static void fm_cpy(unsigned char *d, const unsigned char *s, DWORD n)
{
	volatile unsigned char *o = d;
	while (n--)
		*o++ = *s++;
}
#define FM_TAG(a, b, c, d) ((unsigned)(a) << 24 | (unsigned)(b) << 16 | (unsigned)(c) << 8 | (unsigned)(d))

struct fm_table {
	unsigned tag;
	const unsigned char *data; /* in the source or in a buffer of ours */
	DWORD len;
};
struct fm_font {
	const unsigned char *d;
	DWORD n;
	struct fm_table t[48];
	int nt;
};
static const struct fm_table *fm_find(const struct fm_font *f, unsigned tag)
{
	for (int i = 0; i < f->nt; i++)
		if (f->t[i].tag == tag)
			return &f->t[i];
	return 0;
}
/* the table directory; 0 = not a TrueType font as expected */
static int fm_parse(struct fm_font *f, const unsigned char *d, DWORD n)
{
	f->d = d, f->n = n, f->nt = 0;
	if (n < 12 || fm_u32(d) != 0x00010000)
		return 0;
	unsigned nt = fm_u16(d + 4);
	if (nt > 48 || 12 + 16 * nt > n)
		return 0;
	for (unsigned i = 0; i < nt; i++) {
		const unsigned char *r = d + 12 + 16 * i;
		unsigned off = fm_u32(r + 8), len = fm_u32(r + 12);
		if (off > n || len > n - off)
			return 0;
		f->t[f->nt].tag = fm_u32(r), f->t[f->nt].data = d + off, f->t[f->nt].len = len;
		f->nt++;
	}
	return 1;
}

/* a cmap subtable of format 4 or 12 into map (65536 glyph ids, BMP only); 0 = damaged */
static int fm_cmap_read(const unsigned char *s, DWORD avail, unsigned short *map)
{
	if (avail < 4)
		return 0;
	unsigned fmt = fm_u16(s);
	if (fmt == 4) {
		unsigned len = fm_u16(s + 2), segs = fm_u16(s + 6) / 2;
		if (len > avail || len < 16 + 8 * segs)
			return 0;
		const unsigned char *end = s + 14, *start = end + 2 * segs + 2, *delta = start + 2 * segs, *range = delta + 2 * segs;
		for (unsigned i = 0; i < segs; i++) {
			unsigned a = fm_u16(start + 2 * i), z = fm_u16(end + 2 * i), dl = fm_u16(delta + 2 * i), ro = fm_u16(range + 2 * i);
			for (unsigned c = a; c <= z && c < 0xFFFF; c++) {
				unsigned g;
				if (!ro)
					g = (c + dl) & 0xFFFF;
				else {
					DWORD at = (DWORD)(range + 2 * i - s) + ro + 2 * (c - a);
					if (at + 2 > len)
						return 0;
					g = fm_u16(s + at);
					if (g)
						g = (g + dl) & 0xFFFF;
				}
				if (g)
					map[c] = (unsigned short)g;
			}
		}
		return 1;
	}
	if (fmt == 12) {
		if (avail < 16)
			return 0;
		DWORD len = fm_u32(s + 4), groups = fm_u32(s + 12);
		if (len > avail || groups > (len - 16) / 12)
			return 0;
		for (DWORD i = 0; i < groups; i++) {
			const unsigned char *g = s + 16 + 12 * i;
			DWORD a = fm_u32(g), z = fm_u32(g + 4), gid = fm_u32(g + 8);
			for (DWORD c = a; c <= z && c < 0xFFFF; c++)
				map[c] = (unsigned short)(gid + (c - a));
		}
		return 1;
	}
	return 0;
}
/* map as a format 4 subtable into out (at most cap bytes); its length, 0 = too big */
static DWORD fm_cmap4(const unsigned short *map, unsigned char *out, DWORD cap)
{
	unsigned segs = 0;
	/* the segments: runs of codes whose glyph ids go up one by one, then the closing one at 0xFFFF */
	for (int pass = 0; pass < 2; pass++) {
		unsigned k = 0;
		DWORD need = 16 + 8 * (segs ? segs : 1);
		if (pass && need > cap)
			return 0;
		for (unsigned c = 0; c < 0xFFFF;) {
			if (!map[c]) {
				c++;
				continue;
			}
			unsigned a = c, dl = (map[c] - c) & 0xFFFF;
			while (c + 1 < 0xFFFF && map[c + 1] && ((map[c + 1] - (c + 1)) & 0xFFFF) == dl)
				c++;
			if (pass) {
				fm_w16(out + 14 + 2 * k, c);                /* end */
				fm_w16(out + 16 + 2 * segs + 2 * k, a);     /* start */
				fm_w16(out + 16 + 4 * segs + 2 * k, dl);    /* delta */
				fm_w16(out + 16 + 6 * segs + 2 * k, 0);     /* range offset */
			}
			k++;
			c++;
		}
		if (pass) {
			fm_w16(out + 14 + 2 * k, 0xFFFF), fm_w16(out + 16 + 2 * segs + 2 * k, 0xFFFF);
			fm_w16(out + 16 + 4 * segs + 2 * k, 1), fm_w16(out + 16 + 6 * segs + 2 * k, 0);
			fm_w16(out + 14 + 2 * segs, 0); /* reserved pad between end and start */
		}
		segs = k + 1;
		if (16 + 8 * segs > 0xFFFF)
			return 0;
	}
	unsigned sr = 2, es = 0;
	while (sr * 2 <= 2 * segs)
		sr *= 2, es++;
	DWORD len = 16 + 8 * segs;
	fm_w16(out, 4), fm_w16(out + 2, len), fm_w16(out + 4, 0), fm_w16(out + 6, 2 * segs);
	fm_w16(out + 8, sr), fm_w16(out + 10, es), fm_w16(out + 12, 2 * segs - sr);
	return len;
}
static DWORD fm_checksum(const unsigned char *d, DWORD n)
{
	DWORD s = 0;
	for (DWORD i = 0; i < n; i += 4) {
		unsigned char b[4] = {0, 0, 0, 0};
		for (int k = 0; k < 4 && i + k < n; k++)
			b[k] = d[i + k];
		s += fm_u32(b);
	}
	return s;
}

/* the source font with the mark added; HeapAlloc'd, 0 = not as expected (the game keeps its own) */
static unsigned char *fm_patch(const unsigned char *src, DWORD n, DWORD *outn)
{
	struct fm_font f;
	if (!fm_parse(&f, src, n))
		return 0;
	const struct fm_table *head = fm_find(&f, FM_TAG('h', 'e', 'a', 'd')), *maxp = fm_find(&f, FM_TAG('m', 'a', 'x', 'p')),
	                      *hhea = fm_find(&f, FM_TAG('h', 'h', 'e', 'a')), *hmtx = fm_find(&f, FM_TAG('h', 'm', 't', 'x')),
	                      *loca = fm_find(&f, FM_TAG('l', 'o', 'c', 'a')), *glyf = fm_find(&f, FM_TAG('g', 'l', 'y', 'f')),
	                      *cmap = fm_find(&f, FM_TAG('c', 'm', 'a', 'p')), *post = fm_find(&f, FM_TAG('p', 'o', 's', 't')),
	                      *os2 = fm_find(&f, FM_TAG('O', 'S', '/', '2'));
	if (!head || !maxp || !hhea || !hmtx || !loca || !glyf || !cmap || head->len < 54 || maxp->len < 32 || hhea->len < 36)
		return 0;
	unsigned ng = fm_u16(maxp->data + 4), nhm = fm_u16(hhea->data + 34), upem = fm_u16(head->data + 18);
	if (fm_u16(head->data + 50) != 1 || nhm != ng || ng >= 0xFFFF - FM_NGLYPH || hmtx->len < 4 * ng || loca->len < 4 * (ng + 1) || !upem)
		return 0; /* the game's fonts: long loca, a metric for every glyph */
	unsigned cap = os2 && os2->len >= 90 && fm_u16(os2->data) >= 2 ? fm_u16(os2->data + 88) : upem * 7 / 10;
	if (!cap || cap > upem)
		cap = upem * 7 / 10;

	/* the new glyphs, scaled to the font's capital height, a side bearing of 6 % of the em each side */
	unsigned lsb = upem * 6 / 100, adv[FM_NGLYPH], maxpts = 0, maxcont = 0;
	int xmin_k[FM_NGLYPH];
	DWORD goff[FM_NGLYPH + 1], gl = 0;
	unsigned char *g = (unsigned char *)HeapAlloc(GetProcessHeap(), 0, FM_NGLYPH * 16 + 2 * sizeof fm_g_ends + 5 * (sizeof fm_g_xy / 4) + 64);
	if (!g)
		return 0;
	for (int k = 0; k < FM_NGLYPH; k++) {
		static short xs[512], ys[512]; /* one thread at a time patches */
		int np = fm_g_np[k], nc = fm_g_nc[k], xmin = 32767, ymin = 32767, xmax = -32768, ymax = -32768;
		if (np > 512) {
			HeapFree(GetProcessHeap(), 0, g);
			return 0;
		}
		for (int i = 0; i < np; i++) {
			xs[i] = (short)(lsb + (long)fm_g_xy[2 * (fm_g_p0[k] + i)] * cap / 1000);
			ys[i] = (short)((long)fm_g_xy[2 * (fm_g_p0[k] + i) + 1] * cap / 1000);
			if (xs[i] < xmin) xmin = xs[i];
			if (xs[i] > xmax) xmax = xs[i];
			if (ys[i] < ymin) ymin = ys[i];
			if (ys[i] > ymax) ymax = ys[i];
		}
		adv[k] = (unsigned)((long)fm_g_w[k] * cap / 1000) + 2 * lsb, xmin_k[k] = xmin;
		if ((unsigned)np > maxpts) maxpts = (unsigned)np;
		if ((unsigned)nc > maxcont) maxcont = (unsigned)nc;
		goff[k] = gl;
		unsigned char *q = g + gl;
		DWORD l = 0;
		fm_w16(q, (unsigned)nc), fm_w16(q + 2, (unsigned)xmin & 0xFFFF), fm_w16(q + 4, (unsigned)ymin & 0xFFFF);
		fm_w16(q + 6, (unsigned)xmax & 0xFFFF), fm_w16(q + 8, (unsigned)ymax & 0xFFFF);
		l = 10;
		for (int i = 0; i < nc; i++)
			fm_w16(q + l, fm_g_ends[fm_g_c0[k] + i]), l += 2;
		fm_w16(q + l, 0), l += 2; /* no instructions */
		for (int i = 0; i < np; i++)
			q[l++] = 1; /* on the curve, both deltas as 16 bits */
		for (int i = 0; i < np; i++)
			fm_w16(q + l, (unsigned)(xs[i] - (i ? xs[i - 1] : 0)) & 0xFFFF), l += 2;
		for (int i = 0; i < np; i++)
			fm_w16(q + l, (unsigned)(ys[i] - (i ? ys[i - 1] : 0)) & 0xFFFF), l += 2;
		while (l & 3)
			q[l++] = 0;
		gl += l;
	}
	goff[FM_NGLYPH] = gl;

	/* the tables that change, in one buffer */
	DWORD glyf_old = (glyf->len + 3) & ~3u, cmap_cap = 0x10000 + 64;
	DWORD size = glyf_old + gl + 4 * (ng + 1 + FM_NGLYPH) + 4 * (ng + FM_NGLYPH) + hhea->len + maxp->len + 32 + cmap_cap + 64;
	unsigned char *buf = (unsigned char *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size);
	unsigned short *map = (unsigned short *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 0x10000 * sizeof(unsigned short));
	if (!buf || !map) {
		HeapFree(GetProcessHeap(), 0, g);
		if (buf)
			HeapFree(GetProcessHeap(), 0, buf);
		if (map)
			HeapFree(GetProcessHeap(), 0, map);
		return 0;
	}
	unsigned char *nglyf = buf, *nloca = nglyf + glyf_old + gl, *nhmtx = nloca + 4 * (ng + 1 + FM_NGLYPH), *nhhea = nhmtx + 4 * (ng + FM_NGLYPH),
	              *nmaxp = nhhea + hhea->len, *npost = nmaxp + maxp->len, *ncmap = npost + 32, *ronf = ncmap + cmap_cap;
	fm_cpy(nglyf, glyf->data, glyf->len);
	fm_cpy(nglyf + glyf_old, g, gl);
	fm_cpy(nloca, loca->data, 4 * (ng + 1));
	for (int k = 0; k <= FM_NGLYPH; k++)
		fm_w32(nloca + 4 * (ng + k), glyf_old + goff[k]);
	fm_cpy(nhmtx, hmtx->data, 4 * ng);
	fm_cpy(nhhea, hhea->data, hhea->len);
	fm_w16(nhhea + 34, nhm + FM_NGLYPH);
	for (int k = 0; k < FM_NGLYPH; k++) {
		fm_w16(nhmtx + 4 * (ng + k), adv[k]), fm_w16(nhmtx + 4 * (ng + k) + 2, (unsigned)xmin_k[k] & 0xFFFF);
		if (fm_u16(nhhea + 10) < adv[k])
			fm_w16(nhhea + 10, adv[k]);
	}
	fm_cpy(nmaxp, maxp->data, maxp->len);
	fm_w16(nmaxp + 4, ng + FM_NGLYPH);
	if (fm_u32(maxp->data) >= 0x00010000) {
		if (fm_u16(nmaxp + 6) < maxpts)
			fm_w16(nmaxp + 6, maxpts);
		if (fm_u16(nmaxp + 8) < maxcont)
			fm_w16(nmaxp + 8, maxcont);
	}
	DWORD post_len = 0;
	if (post && post->len >= 32) {
		fm_cpy(npost, post->data, 32);
		fm_w32(npost, 0x00030000);
		post_len = 32;
	}
	/* cmap: every Unicode table read into one map, FM_CHAR added; (0,3) and (3,1) as one new format 4; the Mac table kept */
	const unsigned char *c = cmap->data, *mac = 0;
	DWORD mac_len = 0;
	int unicode = 0;
	unsigned ncm = cmap->len >= 4 ? fm_u16(c + 2) : 0;
	for (unsigned i = 0; i < ncm && 4 + 8 * i + 8 <= cmap->len; i++) {
		unsigned pid = fm_u16(c + 4 + 8 * i), eid = fm_u16(c + 6 + 8 * i);
		DWORD so = fm_u32(c + 8 + 8 * i);
		if (so + 4 > cmap->len)
			continue;
		if (pid == 0 || (pid == 3 && (eid == 1 || eid == 10)))
			unicode += fm_cmap_read(c + so, cmap->len - so, map);
		else if (pid == 1 && eid == 0 && !mac) {
			unsigned fmt = fm_u16(c + so);
			mac_len = fmt == 0 || fmt == 6 ? fm_u16(c + so + 2) : 0;
			if (mac_len && so + mac_len <= cmap->len)
				mac = c + so;
			else
				mac_len = 0;
		}
	}
	DWORD t4 = 0, cm_len = 0;
	int free_chars = 1;
	for (int k = 0; k < FM_NGLYPH; k++)
		free_chars &= !map[fm_g_char[k]];
	if (unicode && free_chars) {
		for (int k = 0; k < FM_NGLYPH; k++)
			map[fm_g_char[k]] = (unsigned short)(ng + k);
		unsigned nsub = mac ? 3 : 2;
		DWORD at = 4 + 8 * nsub;
		t4 = fm_cmap4(map, ncmap + at, cmap_cap - at - (mac ? mac_len : 0) - 4);
		if (t4) {
			fm_w16(ncmap, 0), fm_w16(ncmap + 2, nsub);
			unsigned char *r = ncmap + 4;
			fm_w16(r, 0), fm_w16(r + 2, 3), fm_w32(r + 4, at), r += 8;
			if (mac) {
				fm_w16(r, 1), fm_w16(r + 2, 0), fm_w32(r + 4, at + ((t4 + 3) & ~3u)), r += 8;
				fm_cpy(ncmap + at + ((t4 + 3) & ~3u), mac, mac_len);
			}
			fm_w16(r, 3), fm_w16(r + 2, 1), fm_w32(r + 4, at);
			cm_len = at + ((t4 + 3) & ~3u) + (mac ? mac_len : 0);
		}
	}
	HeapFree(GetProcessHeap(), 0, map);
	HeapFree(GetProcessHeap(), 0, g);
	if (!cm_len) {
		HeapFree(GetProcessHeap(), 0, buf);
		return 0;
	}
	/* 'IRoN': what this copy was made from (its mark's version, the source's size and checksum adjustment) */
	fm_w32(ronf, FM_VERSION), fm_w32(ronf + 4, n), fm_w32(ronf + 8, fm_u32(head->data + 8));

	/* the new file: the tables in tag order, each on four bytes */
	struct fm_table nt[48];
	int k = 0;
	for (int i = 0; i < f.nt; i++) {
		unsigned tag = f.t[i].tag;
		if (tag == FM_TAG('h', 'd', 'm', 'x') || tag == FM_TAG('L', 'T', 'S', 'H') || tag == FM_TAG('V', 'D', 'M', 'X') ||
		    tag == FM_TAG('D', 'S', 'I', 'G') || tag == FM_TAG('I', 'R', 'o', 'N'))
			continue;
		nt[k] = f.t[i];
		if (tag == FM_TAG('g', 'l', 'y', 'f'))
			nt[k].data = nglyf, nt[k].len = glyf_old + gl;
		else if (tag == FM_TAG('l', 'o', 'c', 'a'))
			nt[k].data = nloca, nt[k].len = 4 * (ng + 1 + FM_NGLYPH);
		else if (tag == FM_TAG('h', 'm', 't', 'x'))
			nt[k].data = nhmtx, nt[k].len = 4 * (ng + FM_NGLYPH);
		else if (tag == FM_TAG('h', 'h', 'e', 'a'))
			nt[k].data = nhhea;
		else if (tag == FM_TAG('m', 'a', 'x', 'p'))
			nt[k].data = nmaxp;
		else if (tag == FM_TAG('p', 'o', 's', 't') && post_len)
			nt[k].data = npost, nt[k].len = post_len;
		else if (tag == FM_TAG('c', 'm', 'a', 'p'))
			nt[k].data = ncmap, nt[k].len = cm_len;
		k++;
	}
	nt[k].tag = FM_TAG('I', 'R', 'o', 'N'), nt[k].data = ronf, nt[k].len = 12, k++;
	for (int i = 1; i < k; i++) /* insertion sort by tag */
		for (int j = i; j > 0 && nt[j - 1].tag > nt[j].tag; j--) {
			struct fm_table x = nt[j];
			nt[j] = nt[j - 1], nt[j - 1] = x;
		}
	DWORD total = 12 + 16 * (DWORD)k;
	for (int i = 0; i < k; i++)
		total += (nt[i].len + 3) & ~3u;
	unsigned char *o = (unsigned char *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, total);
	if (!o) {
		HeapFree(GetProcessHeap(), 0, buf);
		return 0;
	}
	unsigned sr = 1, es = 0;
	while (sr * 2 <= (unsigned)k)
		sr *= 2, es++;
	fm_w32(o, 0x00010000), fm_w16(o + 4, (unsigned)k), fm_w16(o + 6, sr * 16), fm_w16(o + 8, es), fm_w16(o + 10, (unsigned)k * 16 - sr * 16);
	DWORD at = 12 + 16 * (DWORD)k, head_at = 0;
	for (int i = 0; i < k; i++) {
		unsigned char *r = o + 12 + 16 * i;
		fm_cpy(o + at, nt[i].data, nt[i].len);
		if (nt[i].tag == FM_TAG('h', 'e', 'a', 'd')) {
			head_at = at;
			fm_w32(o + at + 8, 0); /* checkSumAdjustment: 0 while summing */
		}
		fm_w32(r, nt[i].tag), fm_w32(r + 4, fm_checksum(o + at, nt[i].len)), fm_w32(r + 8, at), fm_w32(r + 12, nt[i].len);
		at += (nt[i].len + 3) & ~3u;
	}
	if (head_at)
		fm_w32(o + head_at + 8, 0xB1B0AFBAu - fm_checksum(o, total));
	HeapFree(GetProcessHeap(), 0, buf);
	*outn = total;
	return o;
}
/* the copy there was made by this mark's version from this very source */
static int fm_copy_current(const unsigned char *src, DWORD n, const char *copy)
{
	DWORD cn = 0;
	unsigned char *c = uis_read_file(copy, &cn);
	struct fm_font cf, sf;
	int ok = 0;
	if (c && fm_parse(&cf, c, cn) && fm_parse(&sf, src, n)) {
		const struct fm_table *r = fm_find(&cf, FM_TAG('I', 'R', 'o', 'N')), *h = fm_find(&sf, FM_TAG('h', 'e', 'a', 'd'));
		ok = r && r->len >= 12 && h && h->len >= 12 && fm_u32(r->data) == FM_VERSION && fm_u32(r->data + 4) == n &&
		     fm_u32(r->data + 8) == fm_u32(h->data + 8);
	}
	if (c)
		HeapFree(GetProcessHeap(), 0, c);
	return ok;
}

/* which of the game's fonts a path names (relative to the game folder, or in it); -1 = none */
static int fm_which(const WCHAR *p)
{
	const WCHAR *q = p;
	int i = 0;
	while (q[0] == L'.' && (q[1] == L'\\' || q[1] == L'/'))
		q += 2;
	if (q[0] && q[1] == L':') {
		for (; i < tnt_game_len; i++)
			if (spk_low(q[i]) != tnt_game[i])
				return -1;
		q += i;
	}
	static const WCHAR pre[] = L"data\\fonts\\";
	for (i = 0; pre[i]; i++)
		if (spk_low(q[i]) != pre[i])
			return -1;
	q += i;
	for (int k = 0; k < FM_FONTS; k++) {
		const char *n = fm_name[k];
		int j = 0;
		while (n[j] && spk_low(q[j]) == (WCHAR)n[j])
			j++;
		if (!n[j] && spk_low(q[j]) == L'.' && spk_low(q[j + 1]) == L't' && spk_low(q[j + 2]) == L't' && spk_low(q[j + 3]) == L'f' && !q[j + 4])
			return fm_copy[k][0] ? k : -1;
	}
	return -1;
}
static int fm_redirect(DWORD *sp)
{
	int k = (sp[2] & (GENERIC_WRITE | GENERIC_ALL)) ? -1 : fm_which((const WCHAR *)sp[1]);
	if (k >= 0) {
		sp[1] = (DWORD)fm_copy[k];
		if (!InterlockedExchange(&fm_said, 1))
			logline("LOBBY mark: the game reads its fonts with IRoN's mark in them (first: %s.ttf)", fm_name[k]);
		return 1;
	}
	return fm_next ? fm_next(sp) : 0;
}

/* ------------------------------------------------------------------ in a match (user: "the same logo appears when IRoN
 * players play the game"). The game builds a player's drawn name in 0x006EE1D0 (thiscall: ECX = the player's record in
 * the table [0x00C061E8] + 0x44 + slot * 0x8C, one argument = the output string; the platform symbol and the name at
 * record + 0x40), most calls coming through 0x006DAA70 (ECX = the player object). Of its 68 callers 61 only draw the
 * result (message area, chat history, tooltips, diplomacy, scores, loading and drop windows); the others send it with a
 * chat line (0x006D3013, 0x006D30A8), write it to a file (0x007B85FD, 0x009A7937), put it back as the player's name or
 * into the scenario script (0x0099F1E9, 0x009E589E: that one could split a match) or are a wrapper with callers not all
 * checked (0x006EBEF4), and get nothing. Who has IRoN: the PlayFab ids IRoN knew at the host's start countdown (the lobby
 * is gone during the match), against the network player of the record (record + 0x7C: [0x00C061E8] and [0x00C061EC]
 * point at the same table, checked each time). Drawing only: nothing in the game's state changes. */
#define FM_IDS 8
static char fm_ids[FM_IDS][40];
static int fm_nids, fm_match_on;
static const DWORD fm_via[] = { /* calls of 0x006DAA70 whose result is only drawn */
	0x0064ABCD, 0x0064AD82, 0x0064AEFD, 0x0064B0DC, 0x0064B24F, 0x0064B6B3, 0x0064B86E, 0x0064B924, 0x006DE17A, 0x006DE4C0,
	0x006DE74D, 0x006ECF66, 0x006D1469, 0x006B93D6, 0x00956674, 0x0093D35D, 0x00672F9C, 0x006732F7, 0x006739A3, 0x00672316,
	0x006725BB, 0x007BAAE0, 0x007D1435, 0x007D270A, 0x007ECF90, 0x007ED972, 0x007EDDD0, 0x007F49C8, 0x007FFECC, 0x00802988,
	0x0080B972, 0x0080BB0F, 0x0080C204, 0x0081C3CF, 0x008348E2, 0x00834E09, 0x00835AA3, 0x00984B92, 0x00984C77, 0x00988D7F,
	0x007835A4, 0x007839BC, 0x00727372, 0x00727493, 0x00728B1A, 0x00728D19};
static const DWORD fm_direct[] = { /* calls of 0x006EE1D0 whose result is only drawn */
	0x006D3393, 0x006ECD15, 0x0093F6E4, 0x00957CE1, 0x009595DA, 0x006EDEE6, 0x006EDD2B, 0x0093D236, 0x007F3888, 0x007F5AE9,
	0x007F6029, 0x007F9A6A, 0x0095A383, 0x0095A3F5};
#define FM_VA(va) (exe_base + ((va) - 0x00400000))
#define FM_VIA_RET 0x006DAAE1 /* where 0x006DAA70 calls 0x006EE1D0 from */

static int fm_in(const DWORD *list, int n, DWORD call_va)
{
	for (int i = 0; i < n; i++)
		if (list[i] == call_va)
			return 1;
	return 0;
}
/* at the host's start countdown: who has IRoN (from the lobby's member data), this PC included */
static void fm_countdown(void)
{
	fm_nids = 0;
	if (lt_val[0] && lt_self[0])
		lf_strcpy(fm_ids[fm_nids++], lt_self, 40);
	for (int i = 0; i < LT_MEMBERS && fm_nids < FM_IDS; i++)
		if (ltm[i].id[0] && ltm[i].here && ltm[i].state > LT_OLD && lstrcmpA(ltm[i].id, lt_self))
			lf_strcpy(fm_ids[fm_nids++], ltm[i].id, 40);
}
/* the call's site (the CALL instruction's address); 0 = not one that only draws */
static DWORD fm_site(DWORD ret, DWORD ebp)
{
	if (ret == (DWORD)FM_VA(FM_VIA_RET)) {
		DWORD outer = 0;
		if (!ebp || !safe_read((const void *)(ebp + 4), &outer, 4))
			return 0;
		DWORD va = outer - 5 - (DWORD)exe_base + 0x00400000;
		return fm_in(fm_via, sizeof fm_via / sizeof fm_via[0], va) ? va : 0;
	}
	DWORD va = ret - 5 - (DWORD)exe_base + 0x00400000;
	return fm_in(fm_direct, sizeof fm_direct / sizeof fm_direct[0], va) ? va : 0;
}
/* does the player of this record have IRoN (as known at the countdown) */
static int fm_record_iron(const unsigned char *rec)
{
	unsigned char *t1 = 0, *t2 = 0, *peer = 0;
	char id[40];
	if (!fm_nids || !safe_read(FM_VA(0x00C061E8), &t1, 4) || !safe_read(FM_VA(0x00C061EC), &t2, 4) || !t1 || t1 != t2)
		return 0;
	DWORD off = (DWORD)(rec - (t1 + 0x44));
	if (rec < t1 + 0x44 || off % 0x8C || off / 0x8C >= 8 || !safe_read(rec + 0x7C, &peer, 4) || !peer)
		return 0;
	read_wstring(peer + PEER_ID, id, sizeof id);
	for (int i = 0; id[0] && i < fm_nids; i++)
		if (!lstrcmpA(id, fm_ids[i]))
			return 1;
	return 0;
}
static DWORD fm_name_enter(struct uis_regs *r, DWORD *sp)
{
	if (!fm_match_on || !fm_nids || !ls_thread || GetCurrentThreadId() != ls_thread || !lr_assign_orig || !fm_site(sp[0], r->ebp))
		return 0;
	return fm_record_iron((const unsigned char *)r->ecx) ? sp[1] : 0;
}
static void fm_name_leave(struct uis_regs *r, DWORD out)
{
	static WCHAR now[LR_TEXT], want[LR_TEXT]; /* main thread only */
	(void)r;
	if (!out || !lr_read((const void *)out, now, LR_TEXT - 2))
		return;
	int n = lr_wlen(now);
	if (!n || now[n - 1] == FM_CHAR)
		return;
	lr_wcpy(want, now, LR_TEXT);
	want[n] = L' ', want[n + 1] = FM_CHAR, want[n + 2] = 0;
	lr_put((void *)out, want);
}
static struct uis_hook fm_h_name = {"NAME mark", 0, fm_name_enter, fm_name_leave, 0};
/* every listed call goes where it should, then the hook; 1 = names in a match get the mark */
static int fm_calls(DWORD site_va, DWORD target_va)
{
	unsigned char c[5];
	return safe_read(FM_VA(site_va), c, 5) && c[0] == 0xE8 && FM_VA(site_va) + 5 + *(int *)(c + 1) == FM_VA(target_va);
}
static int fm_match_install(void)
{
	if (!exe_ok || !exe_base)
		return 0;
	for (unsigned i = 0; i < sizeof fm_via / sizeof fm_via[0]; i++)
		if (!fm_calls(fm_via[i], 0x006DAA70))
			return 0;
	for (unsigned i = 0; i < sizeof fm_direct / sizeof fm_direct[0]; i++)
		if (!fm_calls(fm_direct[i], 0x006EE1D0))
			return 0;
	if (!fm_calls(FM_VIA_RET - 5, 0x006EE1D0))
		return 0;
	return uis_attach(&fm_h_name, FM_VA(0x006EE1D0), "558bec6aff", 5, -1);
}

/* at the core's start-up, before the game loads its fonts; 1 = the lobby can use the mark */
static int fm_init(const char *ini)
{
	char sp[MAX_PATH + 64], cp[MAX_PATH + 64];
	int made = 0, kept = 0;
	if (!GetPrivateProfileIntA("lobby", "NameMark", 1, ini) || !lr_names)
		return 0;
	WCHAR gw[MAX_PATH];
	MultiByteToWideChar(CP_ACP, 0, dir, -1, gw, MAX_PATH);
	for (tnt_game_len = 0; gw[tnt_game_len] && tnt_game_len < MAX_PATH - 1; tnt_game_len++)
		tnt_game[tnt_game_len] = spk_low(gw[tnt_game_len]);
	tnt_game[tnt_game_len] = 0;
	wsprintfA(cp, "%sronfix", dir);
	CreateDirectoryA(cp, NULL);
	wsprintfA(cp, "%sronfix\\fonts", dir);
	CreateDirectoryA(cp, NULL);
	for (int k = 0; k < FM_FONTS; k++) {
		DWORD n = 0, on = 0;
		fm_copy[k][0] = 0;
		wsprintfA(sp, "%sData\\Fonts\\%s.ttf", dir, fm_name[k]);
		wsprintfA(cp, "%sronfix\\fonts\\%s.ttf", dir, fm_name[k]);
		unsigned char *src = uis_read_file(sp, &n), *o = 0;
		if (!src)
			continue;
		if (fm_copy_current(src, n, cp))
			kept++;
		else if ((o = fm_patch(src, n, &on)) != 0 && uis_write_file(cp, (const char *)o, on))
			made++;
		else
			cp[0] = 0;
		if (o)
			HeapFree(GetProcessHeap(), 0, o);
		HeapFree(GetProcessHeap(), 0, src);
		if (cp[0])
			MultiByteToWideChar(CP_ACP, 0, cp, -1, fm_copy[k], MAX_PATH + 32);
	}
	fm_ready = made + kept;
	if (fm_ready != FM_FONTS) { /* a font the rows use could lack the mark: a box next to the name; the text instead */
		for (int k = 0; k < FM_FONTS; k++)
			fm_copy[k][0] = 0;
		logline("LOBBY mark: not used (%d of %d of the game's fonts could be given the mark): [IRoN <version>] behind the names instead",
		        fm_ready, FM_FONTS);
		fm_ready = 0;
		return 0;
	}
	if (!uis_cf_attach()) {
		for (int k = 0; k < FM_FONTS; k++)
			fm_copy[k][0] = 0;
		fm_ready = 0;
		logline("LOBBY mark: OFF (Windows' CreateFileW is not as expected): the text behind the names instead");
		return 0;
	}
	fm_next = uis_cf_more;
	uis_cf_more = fm_redirect;
	lr_mark = 1;
	logline("LOBBY mark: a small helmet behind the names of IRoN players, drawn with the game's fonts (%d copies made, %d kept; "
	        "ronfix\\fonts; [lobby] NameMark=1)", made, kept);
	fm_match_on = GetPrivateProfileIntA("match", "NameMark", 1, ini) && fm_match_install();
	logline(fm_match_on ? "MATCH mark: also behind IRoN players' names in a match, where the game only draws them ([match] NameMark=1)"
	                    : "MATCH mark: off in a match ([match] NameMark=0, or the game's code is not what was expected)");
	return 1;
}

#pragma clang attribute pop
