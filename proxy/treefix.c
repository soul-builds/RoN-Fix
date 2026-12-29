/* ------------------------------------------------------------------ large woods, seen from far away
 * Included by netproxy.c after loginfix.c. How it was found and measured: reverse/new-maps.md, section 12d (2026-12-26).
 *
 * The game draws all trees of a view at once, and all their shadows at once. Two things in that are too small when a wood
 * fills a large screen at the farthest zoom (Black Forest at 2560 x 1440: 4,450 trees):
 *   - The shadows are flat squares on the ground (DecalFlushMethod::execute, 0x923FD0), four corner points each, and go through
 *     a buffer d3dgl.dll keeps for everything small: 16,383 points. From the 4,096th shadow on the game stops with its own
 *     error box and ends. Seen with the public IRoN 2.5.3 on Great Divide at 3200 x 2000 (4,405 trees).
 *   - The trees (TreeFlushMethod::execute, 0x922350) are seven lists of corner points, one a texture, up to 26 points a tree.
 *     The triangles name their points in 16 bits. Behind the 65,536th point (2,520 trees) the numbers begin again at 0, and the
 *     triangles join the corners of the wrong trees: rows of dark triangles between the woods.
 *
 * What IRoN does: when a view has more than that, the game's own function is called several times, each time with a piece it
 * can draw, in the same order. A view with less goes the game's own way, untouched.
 *   - Shadows: the lists are shown to the game piece by piece. Every square has the same six numbers, so the first piece's
 *     numbers are right for all of them. The game's buffer of numbers may not be changed while it is chosen: it is let go first.
 *   - Trees: a copy of the tree data's head per piece (RTreeData, 0x848 bytes), which keeps its own buffers from picture to
 *     picture, as the game's does: they are filled only when the view has changed. A piece is a run of triangles whose points
 *     lie within 65,536 of each other.
 *
 * Drawing on this PC only: nothing of the match is read or changed. Applied at start-up only if every piece of code is as
 * expected. [display] TreeFix=1 (0 = off). */

#include <limits.h>

enum { TR_PARTS = 7, TR_PIECES = 16, TR_SIZE = 0x848, TR_REACH = 65536, TR_BUFFER = 0x3FFF, TR_SQUARES = 4095 };
#define TR_TREES 0x922350u
#define TR_TREES_SLOT 0xB55378u
#define TR_DECALS 0x923FD0u
#define TR_DECALS_SLOT 0xB552C8u
#define TR_CARD 0xC0AEACu /* the graphics card object of d3dgl.dll */

static int tr_enabled = 1;
static unsigned char *tr_at(unsigned va) { return exe_base + (va - 0x400000u); }
typedef int(THISCALL *tr_fn)(void *method, unsigned char *data);
static tr_fn tr_trees_orig, tr_decals_orig;

static int *tr_int(unsigned char *p, int at) { return (int *)(p + at); }
/* the seven lists in the tree data */
static int *tr_verts(unsigned char *d, int part) { return tr_int(d, 0x3B4 + 0x20 * part); }  /* [0] the points, [1] how many, [5] dwords a point */
static int *tr_faces(unsigned char *d, int part) { return tr_int(d, 0x504 + 0x1C * part); }  /* [1] how many numbers, [4] the numbers, 16 bits */
enum { TR_TICK = 0x104, TR_KEPT = 0x10C, TR_NOW = 0x124, TR_NEW_VERTS = 0x128, TR_NEW_FACES = 0x12C, TR_BUFFERS = 0x494, TR_BUFFERS_END = 0x504 };

static struct tr_part { int verts, faces, pieces; struct tr_piece { int first, verts, from, faces; } p[TR_PIECES]; } tr_part[TR_PARTS];
static __attribute__((aligned(16))) unsigned char tr_data[TR_PIECES][TR_SIZE]; /* what the game sees; their buffers stay */
static unsigned short *tr_numbers;
static unsigned char *tr_of; /* whose trees the pieces' buffers hold: the game has two of these, one for each tree detail in Options */
static int tr_room;

/* no buffer of numbers chosen (set_index_buffer(0)): what waits is drawn first */
static void tr_let_go(void)
{
	void *card = *(void **)tr_at(TR_CARD);
	if (card)
		((int(THISCALL *)(void *, void *))(*(void ***)card)[0x60 / 4])(card, 0);
}

/* The pieces of one list. The numbers lost their upper half; the points of a tree lie side by side and the trees follow each
 * other, so from one number to the next it is never as far as 32,768: that gives the upper half back. 0 = cannot be */
static int tr_cut(struct tr_part *t, const unsigned short *w, int faces, int verts)
{
	int at = 0, lo = 0, hi = 0, from = 0, n = 0;
	t->verts = -1, t->pieces = 0;
	if (faces % 3 || faces < 3)
		return 0;
	for (int i = 0; i < faces; i += 3) {
		int a = INT_MAX, b = -1;
		for (int j = 0; j < 3; j++) {
			at += (short)(unsigned short)(w[i + j] - (unsigned short)at);
			if (at < 0 || at >= verts)
				return 0;
			a = at < a ? at : a, b = at > b ? at : b;
		}
		if (i == from) {
			lo = a, hi = b;
			continue;
		}
		int l = a < lo ? a : lo, h = b > hi ? b : hi;
		if (h - l < TR_REACH) {
			lo = l, hi = h;
			continue;
		}
		if (n == TR_PIECES - 1)
			return 0;
		t->p[n++] = (struct tr_piece){lo, hi - lo + 1, from, i - from};
		from = i, lo = a, hi = b;
	}
	t->p[n++] = (struct tr_piece){lo, hi - lo + 1, from, faces - from};
	t->verts = verts, t->faces = faces, t->pieces = n;
	return 1;
}
/* the pieces of all seven, cut again only when the numbers are new; 0 = the game's own way */
static int tr_prepare(unsigned char *d)
{
	int most = 0, fresh;
	if (*tr_int(d, TR_NOW) < *tr_int(d, TR_KEPT)) /* fewer map cells than before: as the game does itself before it draws */
		*tr_int(d, TR_NEW_VERTS) = *tr_int(d, TR_NEW_FACES) = 1, *tr_int(d, TR_KEPT) = *tr_int(d, TR_NOW);
	fresh = *tr_int(d, TR_NEW_FACES) | (tr_of != d);
	tr_of = d;
	for (int i = 0; i < TR_PARTS; i++) {
		int v = tr_verts(d, i)[1], f = tr_faces(d, i)[1];
		fresh |= tr_part[i].faces != f || (f && tr_part[i].verts != v);
		most = f > most ? f : most;
	}
	if (!fresh)
		return 1;
	*tr_int(d, TR_NEW_VERTS) = *tr_int(d, TR_NEW_FACES) = 1;
	for (int i = 0; i < TR_PARTS; i++) {
		int *v = tr_verts(d, i), *f = tr_faces(d, i);
		tr_part[i].verts = -1, tr_part[i].faces = tr_part[i].pieces = 0;
		if (f[1] && !tr_cut(&tr_part[i], (const unsigned short *)f[4], f[1], v[1])) {
			tr_part[i].faces = -1; /* asked again next time */
			return 0;
		}
	}
	if (most > tr_room) {
		if (tr_numbers)
			HeapFree(GetProcessHeap(), 0, tr_numbers);
		tr_room = most + most / 4;
		if (!(tr_numbers = HeapAlloc(GetProcessHeap(), 0, tr_room * sizeof *tr_numbers))) {
			tr_room = 0, tr_part[0].faces = -1;
			return 0;
		}
	}
	return 1;
}
static void tr_take(unsigned char *k, unsigned char *d) /* the head as it is now, with the piece's own buffers */
{
	int first = !*tr_int(k, TR_BUFFERS); /* the class of the first buffer: 0 = never used */
	for (int i = 0; i < TR_SIZE; i += 4)
		if (first || i < TR_BUFFERS || i >= TR_BUFFERS_END)
			*(volatile int *)(k + i) = *tr_int(d, i);
	for (int i = TR_BUFFERS; first && i < TR_BUFFERS_END; i += 8)
		*tr_int(k, i + 4) = 0; /* the game makes one when it needs it */
}
static int THISCALL tr_trees(void *method, unsigned char *d)
{
	static int said;
	int many = 0, r = 0, last = 0;
	for (int i = 0; i < TR_PARTS; i++)
		if (tr_faces(d, i)[1] && tr_verts(d, i)[1] > TR_REACH && tr_verts(d, i)[1] > many)
			many = tr_verts(d, i)[1];
	if (!many || !tr_prepare(d)) {
		if (tr_of == d)
			tr_of = 0; /* the game's own buffers have the news now, not the pieces' */
		return tr_trees_orig(method, d);
	}
	int fresh = *tr_int(d, TR_NEW_FACES);
	if (fresh || *tr_int(d, TR_NEW_VERTS))
		tr_let_go();
	for (int i = 0; i < TR_PARTS; i++)
		for (int n = 0; n < tr_part[i].pieces; n++) {
			const struct tr_piece *p = &tr_part[i].p[n];
			unsigned char *k = tr_data[n];
			const unsigned short *w = (const unsigned short *)tr_faces(d, i)[4] + p->from;
			tr_take(k, d);
			for (int j = 0; j < TR_PARTS; j++)
				if (j != i)
					tr_faces(k, j)[1] = 0; /* one list at a time, in the game's order */
			tr_verts(k, i)[0] += p->first * tr_verts(d, i)[5] * 4, tr_verts(k, i)[1] = p->verts;
			tr_faces(k, i)[1] = p->faces;
			if (fresh) {
				for (int j = 0; j < p->faces; j++)
					tr_numbers[j] = (unsigned short)(w[j] - (unsigned short)p->first);
				tr_faces(k, i)[4] = (int)tr_numbers;
			}
			r = tr_trees_orig(method, k);
			last = n > last ? n : last;
			*tr_int(d, TR_TICK) = *tr_int(k, TR_TICK);
		}
	*tr_int(d, TR_NEW_VERTS) = *tr_int(d, TR_NEW_FACES) = 0;
	if (!said)
		said = 1, logline("TREES %d corner points of trees in one view, the game's triangles reach %d: drawn in %d pieces ([display] TreeFix=1)", many,
		                  TR_REACH, last + 1);
	return r;
}

static int THISCALL tr_decals(void *method, unsigned char *d)
{
	static const struct { int packet, size; } l[3] = {{0x0C, 12}, {0x20, 8}, {0x28, 4}}; /* where a point lies, in the picture, its colour */
	static int said;
	unsigned char *k[3], *f = *(unsigned char **)(d + 0x30);
	int was[3], n = 0, r = 0;
	for (int i = 0; i < 3; i++) {
		if (!(k[i] = *(unsigned char **)(d + l[i].packet)))
			return tr_decals_orig(method, d);
		if (!i)
			n = *tr_int(k[i], 0x0C);
		if (n <= TR_BUFFER || *tr_int(k[i], 0x0C) != n)
			return tr_decals_orig(method, d);
		was[i] = *tr_int(k[i], 0x18);
	}
	if (n % 4 || !f || *tr_int(f, 0x0C) != n / 4 * 6)
		return tr_decals_orig(method, d);
	for (int at = 0; at < n && !r; at += TR_SQUARES * 4) {
		int m = n - at < TR_SQUARES * 4 ? n - at : TR_SQUARES * 4;
		for (int i = 0; i < 3; i++)
			*tr_int(k[i], 0x18) = was[i] + at * l[i].size, *tr_int(k[i], 0x0C) = m;
		*tr_int(f, 0x0C) = m / 4 * 6;
		if (at)
			tr_let_go();
		r = tr_decals_orig(method, d);
	}
	int left = !r && d[0x92] & 4 ? 0 : n; /* the game empties the lists after drawing where it is told to */
	for (int i = 0; i < 3; i++)
		*tr_int(k[i], 0x18) = was[i], *tr_int(k[i], 0x0C) = left;
	*tr_int(f, 0x0C) = left / 4 * 6;
	if (!said)
		said = 1, logline("TREES %d shadows on the ground in one view, the game stops at more than %d: drawn in %d pieces ([display] TreeFix=1)", n / 4,
		                  TR_SQUARES, (n + TR_SQUARES * 4 - 1) / (TR_SQUARES * 4));
	return r;
}

static int tr_code(void)
{
	static const struct { unsigned va; const char *hex; } b[] = {
		{ TR_TREES, "558bec64a1000000006aff68" }, /* the trees: the lists, the flags, the buffers */
		{ 0x9223BF, "8d8b5c010000" }, { 0x9223C9, "8db308050000" }, { 0x9223DA, "8dbbd0040000" },
		{ 0x92243E, "8b83240100003b830c0100007d1ac7832801000001000000c7832c0100000100000089830c01000083bb2801000000" },
		{ 0x922544, "506a008b11ff5218" }, { 0x92257C, "ff90800000008b45f08b4dec83c02083c15c83c61c" }, { 0x9225AE, "c7832801000000000000c7832c01000000000000" },
		{ TR_DECALS, "558bec6aff68" }, /* the squares on the ground: the four lists, drawing, emptying */
		{ 0x923FFD, "8b560c" }, { 0x924040, "8b4620" }, { 0x924080, "8b4628" }, { 0x9240C0, "8b4630" }, { 0x9241B8, "ff9080000000" },
		{ 0x9241C7, "f6869200000004741cc7400400000000c7410400000000c7420400000000c7430400000000" },
		{ 0x923E88, "8d7b02578d73015653" }, { 0x923E99, "8d4303505657" }, /* a square's six numbers: 0 1 2, 2 1 3 */
		{ 0x91628A, "ff77048b01ff5060" }, /* set_index_buffer is the card's slot +0x60 */
	};
	for (unsigned i = 0; i < sizeof b / sizeof *b; i++)
		if (!readable(tr_at(b[i].va), 48) || !bytes_are(tr_at(b[i].va), b[i].hex))
			return 0;
	return *(void **)tr_at(TR_TREES_SLOT) == (void *)tr_at(TR_TREES) && *(void **)tr_at(TR_DECALS_SLOT) == (void *)tr_at(TR_DECALS);
}
/* 1 = done, 0 = other code (nothing changed), -1 = could not write */
static int tr_install_at(void)
{
	void *trees = (void *)tr_trees, *decals = (void *)tr_decals;
	if (!tr_code())
		return 0;
	tr_trees_orig = (tr_fn)(void *)tr_at(TR_TREES), tr_decals_orig = (tr_fn)(void *)tr_at(TR_DECALS);
	return write_code(tr_at(TR_DECALS_SLOT), (const unsigned char *)&decals, 4) && write_code(tr_at(TR_TREES_SLOT), (const unsigned char *)&trees, 4) ? 1 : -1;
}
static void tr_install(void)
{
	if (!tr_enabled) {
		logline("large-woods fix off ([display] TreeFix=0)");
		return;
	}
	int r = tr_install_at();
	if (r == 1)
		logline("large-woods fix on: a view with more than %d trees is drawn in pieces instead of stopping the game ([display] TreeFix=1)", TR_SQUARES);
	else
		logline("large-woods fix NOT possible: %s", r ? "the code could not be written" : "unexpected code in the game");
}
