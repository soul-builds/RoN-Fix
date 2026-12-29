/* Unit tests for treefix.c (large woods seen from far away). Included by thunk_test.c after loginfix_tests.c (jf_put). The two
 * functions of the game are stand-ins that do what the game's do, with the limits of d3dgl.dll: the buffers of points and of
 * numbers are filled only when the lists are new, the numbers have 16 bits, the shared buffer holds 16,383 points, and a buffer
 * of numbers may not be changed while it is chosen. What is drawn is compared, triangle by triangle, with what should be. */

enum { TRT_POINT = 8, TRT_TREE = 26, TRT_MOST = 11000 }; /* dwords a point, points a tree, trees */
static unsigned char *trt_exe;
static unsigned char trt_d[TR_SIZE]; /* the tree data's head */
static int *trt_points[TR_PARTS];
static unsigned short *trt_nums[TR_PARTS];
static struct trt_vb { int n, *p; } trt_vb[64];
static struct trt_ib { int n, room; unsigned short *p; } trt_ib[64];
static int trt_vbs, trt_ibs, trt_calls, trt_bad, trt_fills;
static unsigned *trt_drawn; static int trt_ndrawn; /* the ids of the points, three a triangle, in the order of drawing */
static void *trt_chosen;
static int THISCALL trt_choose(void *card, void *ib) { (void)card, trt_chosen = ib; return 0; }
static void *trt_card_vt[0x64 / 4], *trt_card[1] = {trt_card_vt};
static void *trt_new(int bytes) { return VirtualAlloc(NULL, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); }

static int THISCALL trt_trees(void *method, unsigned char *d) /* 0x922350 */
{
	(void)method, trt_calls++;
	for (int i = 0; i < TR_PARTS; i++) {
		int *v = tr_verts(d, i), *f = tr_faces(d, i), *vslot = tr_int(d, TR_BUFFERS + 8 * i + 4), *islot = tr_int(d, 0x4CC + 8 * i + 4);
		if (!f[1])
			continue;
		if (*tr_int(d, TR_NOW) < *tr_int(d, TR_KEPT))
			*tr_int(d, TR_NEW_VERTS) = *tr_int(d, TR_NEW_FACES) = 1, *tr_int(d, TR_KEPT) = *tr_int(d, TR_NOW);
		*tr_int(d, TR_TICK) = 777;
		if (*tr_int(d, TR_NEW_VERTS)) {
			if (!*vslot) {
				trt_vb[trt_vbs].p = trt_new(TRT_MOST * TRT_TREE * 4);
				*vslot = (int)&trt_vb[trt_vbs++];
			}
			struct trt_vb *b = (struct trt_vb *)*vslot;
			b->n = v[1], trt_fills++;
			for (int k = 0; k < v[1]; k++)
				((volatile int *)b->p)[k] = ((int *)v[0])[k * v[5]];
		}
		if (*tr_int(d, TR_NEW_FACES)) {
			if (!*islot) {
				trt_ib[trt_ibs].p = trt_new(TRT_MOST * 60 * 2);
				*islot = (int)&trt_ib[trt_ibs++];
			}
			struct trt_ib *b = (struct trt_ib *)*islot;
			trt_bad += trt_chosen == b; /* the game's error box */
			b->n = f[1];
			for (int k = 0; k < f[1]; k++)
				((volatile unsigned short *)b->p)[k] = ((unsigned short *)f[4])[k]; /* no memcpy */
		}
		struct trt_vb *b = (struct trt_vb *)*vslot;
		struct trt_ib *x = (struct trt_ib *)*islot;
		trt_chosen = x;
		for (int k = 0; k < x->n; k++)
			trt_drawn[trt_ndrawn++] = x->p[k] < b->n ? (unsigned)b->p[x->p[k]] : ~0u;
	}
	*tr_int(d, TR_NEW_VERTS) = *tr_int(d, TR_NEW_FACES) = 0;
	return 0;
}
/* the lists as the game builds them: tree after tree, each with its points and the numbers of its triangles, cut to 16 bits */
static const unsigned char trt_shape[] = {0, 1, 2, 2, 1, 3, 25, 24, 7, 4, 9, 25, 10, 11, 12, 12, 11, 13, 20, 5, 21, 22, 23, 6}; /* not in order inside a tree */
static void trt_build(const int trees[TR_PARTS], int salt)
{
	for (int i = 0; i < TR_PARTS; i++) {
		int n = trees[i], *v = tr_verts(trt_d, i), *f = tr_faces(trt_d, i), m = 0;
		for (int k = 0; k < n * TRT_TREE; k++)
			trt_points[i][k * TRT_POINT] = (i << 24) + k + salt;
		for (int t = 0; t < n; t++)
			for (unsigned j = 0; j < sizeof trt_shape; j++)
				trt_nums[i][m++] = (unsigned short)(t * TRT_TREE + trt_shape[j]);
		v[0] = (int)trt_points[i], v[1] = n * TRT_TREE, v[5] = TRT_POINT;
		f[1] = m, f[4] = (int)trt_nums[i];
	}
	*tr_int(trt_d, TR_NEW_VERTS) = *tr_int(trt_d, TR_NEW_FACES) = 1;
}
/* draws, and compares with the lists before the numbers were cut */
static int trt_right(const int trees[TR_PARTS], int salt)
{
	int at = 0, method = 0;
	trt_calls = trt_ndrawn = trt_bad = trt_fills = 0;
	int r = tr_trees(&method, trt_d);
	for (int i = 0; i < TR_PARTS; i++)
		for (int t = 0; t < trees[i]; t++)
			for (unsigned j = 0; j < sizeof trt_shape; j++, at++)
				if (at >= trt_ndrawn || trt_drawn[at] != (unsigned)((i << 24) + t * TRT_TREE + trt_shape[j] + salt))
					return 0;
	return at == trt_ndrawn && !r && !trt_bad && !*tr_int(trt_d, TR_NEW_VERTS) && !*tr_int(trt_d, TR_NEW_FACES) && *tr_int(trt_d, TR_TICK) == 777;
}

/* the squares on the ground */
static unsigned char trt_r[0xA4], trt_pk[4][0x24];
static int trt_steps, trt_biggest, trt_seen, trt_wrong, trt_ibn;
static int THISCALL trt_decals(void *method, unsigned char *d) /* 0x923FD0 */
{
	(void)method, trt_steps++;
	int *v = *(int **)(d + 0x0C), *t = *(int **)(d + 0x20), *c = *(int **)(d + 0x28), *f = *(int **)(d + 0x30), n = v[3];
	if (f[3]) {
		trt_wrong += trt_chosen == (void *)trt_ib; /* its buffer of numbers is changed: not while it is chosen */
		trt_ibn = f[3], trt_chosen = trt_ib;
		trt_biggest = n > trt_biggest ? n : trt_biggest;
		trt_wrong += n > 0x3FFF || t[3] != n || c[3] != n || f[3] != n / 4 * 6;
		for (int i = 0; i < n; i++, trt_seen++)
			trt_wrong += ((int *)v[6])[i * 3] != trt_seen || ((int *)t[6])[i * 2] != trt_seen + 1 || ((int *)c[6])[i] != trt_seen + 2;
		for (int i = 0; i < f[3]; i++)
			trt_wrong += ((unsigned short *)f[6])[i] != i / 6 * 4 + "\0\1\2\2\1\3"[i % 6];
	}
	if (d[0x92] & 4)
		v[3] = t[3] = c[3] = f[3] = 0;
	return 0;
}
static int trt_squares(int n, int keep) /* the number of steps when all is right, else -1 */
{
	int method = 0, *p[4];
	static const int at[4] = {0x0C, 0x20, 0x28, 0x30};
	int data[4] = {(int)trt_points[0], (int)trt_points[1], (int)trt_points[2], (int)trt_nums[0]};
	for (int i = 0; i < 4; i++)
		p[i] = (int *)trt_pk[i], *(int **)(trt_r + at[i]) = p[i], p[i][3] = i < 3 ? n * 4 : n * 6, p[i][6] = data[i];
	for (int i = 0; i < n * 4; i++)
		trt_points[0][i * 3] = i, trt_points[1][i * 2] = i + 1, trt_points[2][i] = i + 2;
	for (int i = 0; i < n * 6; i++)
		trt_nums[0][i] = (unsigned short)(i / 6 * 4 + "\0\1\2\2\1\3"[i % 6]);
	trt_r[0x92] = keep ? 0 : 4, trt_chosen = 0, trt_steps = trt_biggest = trt_seen = trt_wrong = 0;
	int r = tr_decals(&method, trt_r), left = keep ? n : 0;
	for (int i = 0; i < 4; i++)
		trt_wrong += p[i][6] != data[i] || p[i][3] != (i < 3 ? left * 4 : left * 6);
	return r || trt_wrong || trt_seen != n * 4 ? -1 : trt_steps;
}

static void trt_image(void)
{
	static const struct { unsigned va; const char *hex; } b[] = {
		{ 0x922350, "558bec64a1000000006aff68e441aa00506489250000000083ec4053" }, { 0x9223BF, "8d8b5c010000" }, { 0x9223C9, "8db308050000" }, { 0x9223DA, "8dbbd0040000" },
		{ 0x92243E, "8b83240100003b830c0100007d1ac7832801000001000000c7832c0100000100000089830c01000083bb2801000000" }, { 0x922544, "506a008b11ff52188b0dacaec000" },
		{ 0x92257C, "ff90800000008b45f08b4dec83c02083c15c83c61c894dec83c7088945f0" }, { 0x9225AE, "c7832801000000000000c7832c01000000000000" },
		{ 0x923FD0, "558bec6aff68d244aa0064a1" }, { 0x923FFD, "8b560c" }, { 0x924040, "8b4620" }, { 0x924080, "8b4628" }, { 0x9240C0, "8b4630" }, { 0x9241B8, "ff9080000000" },
		{ 0x9241C7, "f6869200000004741cc7400400000000c7410400000000c7420400000000c7430400000000" }, { 0x923E88, "8d7b02578d73015653" }, { 0x923E99, "8d4303505657" },
		{ 0x91628A, "ff77048b01ff5060" },
	};
	for (unsigned i = 0; i < sizeof b / sizeof *b; i++)
		jf_put(tr_at(b[i].va), b[i].hex);
	*(void **)tr_at(0xB55378) = tr_at(0x922350), *(void **)tr_at(0xB552C8) = tr_at(0x923FD0), *(void **)tr_at(0xC0AEAC) = trt_card;
}

static void test_treefix(void)
{
	unsigned char *save = exe_base;
	trt_exe = trt_new(0x810000);
	trt_drawn = trt_new(TRT_MOST * 3 * sizeof trt_shape * 4);
	for (int i = 0; i < TR_PARTS; i++)
		trt_points[i] = trt_new(TRT_MOST * TRT_TREE * TRT_POINT * 4), trt_nums[i] = trt_new(TRT_MOST * 60 * 2);
	check(trt_exe && trt_drawn && trt_points[6] && trt_nums[6], "large woods: test memory");
	if (!trt_exe || !trt_drawn || !trt_points[6] || !trt_nums[6])
		return;
	exe_base = trt_exe, trt_card_vt[0x60 / 4] = (void *)trt_choose;

	/* 1. other code: nothing written */
	static const unsigned flip[] = {0x922350, 0x92235A, 0x9223C1, 0x9223CC, 0x9223DC, 0x922442, 0x92246C, 0x922549, 0x92257E, 0x922587, 0x9225B0, 0x923FD4, 0x923FFF, 0x924042,
	                                0x924082, 0x9240C2, 0x9241BA, 0x9241C9, 0x9241EB, 0x923E8A, 0x923E9B, 0x916291, 0xB55378, 0xB552C8};
	int refused = 1;
	for (unsigned i = 0; i < sizeof flip / sizeof *flip; i++) {
		trt_image();
		tr_at(flip[i])[0] ^= 0x41;
		refused &= tr_install_at() == 0 && *(void **)tr_at(TR_TREES_SLOT) != (void *)tr_trees && *(void **)tr_at(TR_DECALS_SLOT) != (void *)tr_decals;
	}
	check(refused, "large woods: one changed byte in any checked place and nothing is written");
	trt_image();
	check(tr_install_at() == 1 && *(void **)tr_at(TR_TREES_SLOT) == (void *)tr_trees && *(void **)tr_at(TR_DECALS_SLOT) == (void *)tr_decals &&
	          (void *)tr_trees_orig == tr_at(0x922350) && (void *)tr_decals_orig == tr_at(0x923FD0),
	      "large woods: the known code: both drawing functions go through IRoN, the game's own kept");
	tr_trees_orig = trt_trees, tr_decals_orig = trt_decals;
	for (int i = 0; i < 14; i++)
		*tr_int(trt_d, TR_BUFFERS + 8 * i) = 0x1234; /* the buffers' classes, as the game makes them */

	/* 2. trees: a usual view goes the game's own way; the largest it can draw too */
	int few[7] = {300, 0, 2520, 40, 0, 0, 7}, many[7] = {300, 0, 4195, 40, 0, 2521, 7}, wide[7] = {10500, 0, 0, 0, 5041, 0, 9000}, none[7] = {0};
	trt_build(few, 0);
	check(trt_right(few, 0) && trt_calls == 1, "large woods: 2,520 trees (65,520 points) in one list: the game's own call, once");
	trt_build(none, 0);
	*tr_int(trt_d, TR_TICK) = 777;
	int method = 0;
	trt_calls = trt_ndrawn = 0, tr_trees(&method, trt_d);
	check(trt_calls == 1 && !trt_ndrawn, "large woods: no trees in view: the game's own call, nothing drawn");
	/* the game alone gets it wrong: the test knows the fault */
	trt_build(many, 0);
	trt_ndrawn = 0, trt_trees(&method, trt_d);
	int at = (300 + 2521) * (int)sizeof trt_shape, wrong = trt_drawn[at] != (2u << 24) + 2521 * TRT_TREE;
	check(wrong, "large woods: the game alone joins the wrong points behind the 65,536th");
	trt_build(many, 0);
	cap_clear();
	check(trt_right(many, 0) && trt_calls == 7 && trt_fills == 7 && count_of("TREES 109070 corner points") == 1,
	      "large woods: 4,195 trees as in Black Forest: every triangle right, in the game's order, seven pieces, one line in the log");
	check(trt_right(many, 0) && trt_calls == 7 && !trt_fills, "large woods: the same view again (the second pass, the next picture): right, no buffer filled again");
	/* only colours new (fog of war, a woodcutter's camp being placed) */
	for (int i = 0; i < TR_PARTS; i++)
		for (int k = 0; k < many[i] * TRT_TREE; k++)
			trt_points[i][k * TRT_POINT] += 5;
	*tr_int(trt_d, TR_NEW_VERTS) = 1;
	check(trt_right(many, 5) && trt_fills == 7, "large woods: new colours only: the points are filled again, the numbers kept");
	trt_build(wide, 9);
	check(trt_right(wide, 9) && trt_calls == 5 + 3 + 4, "large woods: 10,500 trees in one list and more in two others (a 4K screen): right");
	trt_build(few, 1);
	check(trt_right(few, 1) && trt_calls == 1, "large woods: back to a small view: the game's own call with the new lists");
	trt_build(many, 2);
	check(trt_right(many, 2), "large woods: and large again: right");
	/* fewer map cells than before: the game marks the lists as new itself */
	trt_build(many, 3);
	*tr_int(trt_d, TR_NEW_VERTS) = *tr_int(trt_d, TR_NEW_FACES) = 0, *tr_int(trt_d, TR_NOW) = 800, *tr_int(trt_d, TR_KEPT) = 839;
	check(trt_right(many, 3) && trt_fills == 7 && *tr_int(trt_d, TR_KEPT) == 800, "large woods: fewer map cells than before: filled again, as the game does");
	/* the other tree detail in between (the game's second object), and back: the first one's lists have not changed since it was drawn */
	trt_build(many, 6);
	trt_right(many, 6);
	static unsigned char other[TR_SIZE];
	for (int i = 0; i < TR_SIZE; i++)
		((volatile unsigned char *)other)[i] = i >= TR_BUFFERS && i < TR_BUFFERS_END && i % 8 >= 4 ? 0 : trt_d[i];
	for (int i = 0; i < TR_PARTS; i++)
		for (int k = 0; k < many[i] * TRT_TREE; k++)
			trt_points[i][k * TRT_POINT] += 100;
	*tr_int(other, TR_NEW_VERTS) = *tr_int(other, TR_NEW_FACES) = 1;
	tr_trees(&method, other);
	for (int i = 0; i < TR_PARTS; i++)
		for (int k = 0; k < many[i] * TRT_TREE; k++)
			trt_points[i][k * TRT_POINT] -= 100;
	check(trt_right(many, 6) && trt_fills == 7 && trt_right(many, 6) && !trt_fills, "large woods: the other tree detail drawn in between: filled again once, right");
	/* an empty object drawn beside the large one must not cost a filling every picture */
	for (int i = 0; i < TR_PARTS; i++)
		tr_faces(other, i)[1] = tr_verts(other, i)[1] = 0;
	tr_trees(&method, other);
	check(trt_right(many, 6) && !trt_fills, "large woods: an empty second object in between: nothing filled again");
	/* the edge: a point 65,535 further is still in the piece, 65,536 is not */
	static const unsigned short edge[] = {0, 30000, 60000, 65535, 60000, 65535, 0 /* 65,536 */, 65535, 0};
	struct tr_part t;
	int one = tr_cut(&t, edge, 6, 65536) && t.pieces == 1 && t.p[0].verts == 65536;
	check(one && tr_cut(&t, edge, 9, 65537) && t.pieces == 2 && t.p[0].faces == 6 && t.p[1].first == 65535 && t.p[1].verts == 2 && t.p[1].from == 6,
	      "large woods: a piece reaches 65,536 points and not one more");
	check(!tr_cut(&t, edge, 9, 65536) && !tr_cut(&t, edge, 7, 65537), "large woods: a number behind the last point, or half a triangle: no pieces");
	/* a number that cannot be: the game's own way, not a crash */
	trt_build(many, 0);
	trt_nums[2][90000] = (unsigned short)(trt_nums[2][90000] + 32000), trt_nums[2][90001] = (unsigned short)(trt_nums[2][90000] + 32000);
	trt_calls = trt_ndrawn = 0, tr_faces(trt_d, 2)[1] -= 1;
	tr_trees(&method, trt_d);
	check(trt_calls == 1, "large woods: lists that do not fit together: left to the game");

	/* 3. the shadows */
	check(trt_squares(0, 0) == 1 && trt_squares(1, 0) == 1 && trt_squares(4095, 0) == 1 && trt_squares(4095, 1) == 1, "large woods: up to 4,095 shadows: the game's own call, once");
	cap_clear();
	check(trt_squares(4096, 0) == 2 && trt_squares(4195, 0) == 2 && trt_squares(8190, 0) == 2 && trt_squares(8191, 0) == 3 && trt_squares(10500, 0) == 3,
	      "large woods: 4,096 to 10,500 shadows: in pieces the game's buffer holds, each shadow once, the lists emptied after");
	check(count_of("TREES 4096 shadows") == 1 && count_of("shadows") == 1, "large woods: one line in the log for the shadows");
	check(trt_squares(4195, 1) == 2, "large woods: where the game keeps the lists, they are as before");
	trt_squares(4195, 1);
	*(int *)(trt_pk[1] + 0x0C) -= 4, trt_steps = 0;
	tr_decals(&method, trt_r);
	check(trt_steps == 1 && *(int *)(trt_pk[0] + 0x0C) == 4195 * 4, "large woods: lists of unequal length: left to the game");

	exe_base = save;
	for (int i = 0; i < TR_PARTS; i++)
		VirtualFree(trt_points[i], 0, MEM_RELEASE), VirtualFree(trt_nums[i], 0, MEM_RELEASE);
	for (int i = 0; i < trt_vbs; i++)
		VirtualFree(trt_vb[i].p, 0, MEM_RELEASE);
	for (int i = 0; i < trt_ibs; i++)
		VirtualFree(trt_ib[i].p, 0, MEM_RELEASE);
	VirtualFree(trt_drawn, 0, MEM_RELEASE), VirtualFree(trt_exe, 0, MEM_RELEASE);
}
