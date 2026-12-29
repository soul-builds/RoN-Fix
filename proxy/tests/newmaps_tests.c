/* Unit tests for newmaps.c (IRoN's own maps): the layouts (every map, size and number of players), the seed that names a
 * map, the game's map object given IRoN's layout and style file, the lobby's rows and seeds. Included by thunk_test.c after
 * presets_tests.c (reuses maplist_tests.c's fake setup window). What the lobby agrees on: gameswitch_tests.c. */

#define NM_T_SUM 0x7b3e1801u /* of the first fourteen layouts, the same in NM_VERSION 4 */
#define NM_T_SUMHIGH 0x6fd897e7u /* of the three with heights of their own, since 5 */
#define NM_T_SUM25 0xd569ef78u /* of 2.5's, which its recordings need for good */
#define NM_T_XML25 0xd04ccd3bu /* and of 2.5's style files */

/* the game's grid, settings and players, and the functions a layout calls */
static unsigned char nm_tworld[0x140], *nm_tworld_ptr, nm_ttiles[100 * 100 * 0x1c], nm_tset[0x900], *nm_tset_ptr, nm_tplayers[8 * 0x6eec];
static int nm_tresets, nm_tn, nm_tx[8], nm_ty[8], nm_tgen, nm_tid;
static WCHAR nm_tasked[2][MAX_PATH];
static void __cdecl nm_fake_reset(void)
{
	nm_tresets++;
	for (int i = 0; i < 100 * 100; i++)
		*(unsigned short *)(nm_ttiles + i * 0x1c + 2) = 7;
	nm_tn = 0;
}
static int __stdcall nm_fake_point(const int *x, const int *y)
{
	if (nm_tn < 8)
		nm_tx[nm_tn] = *x, nm_ty[nm_tn] = *y;
	return nm_tn++;
}
static unsigned char nm_tmap[0x2f0];
static void *nm_tvt[NM_VTABLE + 1];
static void THISCALL nm_fake_generate(void *map, int players, int seed, int progress)
{
	/* as the game: default.xml and the style file are opened, then the layout runs through the object's vtable */
	static const WCHAR *const ask[3] = {L"C:\\RoN\\mapstyles\\default.xml", L".\\mapstyles\\EASTWEST.xml", L"C:\\RoN\\Data\\rules.xml"};
	(void)seed, (void)progress;
	nm_tgen++;
	for (int i = 0; i < 3; i++) {
		DWORD sp[8] = {0, (DWORD)ask[i], GENERIC_READ, 0, 0, 0, 0, 0};
		int r = nm_cf_redirect(sp);
		if (i == 1)
			lstrcpynW(nm_tasked[0], (const WCHAR *)sp[1], MAX_PATH);
		else if (r)
			lstrcpynW(nm_tasked[1], (const WCHAR *)sp[1], MAX_PATH); /* must not happen */
	}
	typedef void(THISCALL * layout_fn)(void *, int);
	((layout_fn)(*(void ***)map)[0x40 / 4])(map, players);
}
static void *__attribute__((fastcall)) nm_fake_factory(int id)
{
	nm_tid = id;
	zero(nm_tmap, sizeof nm_tmap);
	*(void **)nm_tmap = nm_tvt + 1;
	*(int *)(nm_tmap + 0x10) = id, *(int *)(nm_tmap + 0x2ec) = 1;
	return nm_tmap;
}
/* what adds the mountains, woods and rocks: the ridges must be there first, the free ground reserved meanwhile */
static unsigned char nm_tbits[100 * 100 / 8];
static int nm_tadd, nm_treserved, nm_twalls, nm_tshuffles, nm_tblocks, nm_tup;
static unsigned char nm_tshut[100 * 100]; /* blocked squares of each tile */
static int THISCALL nm_fake_groups(void *groups, int progress, int one)
{
	nm_tadd += groups == (void *)0x4000 && progress == 5 && one == 1;
	for (int i = 0; i < nm_w * nm_h; i++) {
		nm_treserved += nm_tbits[i >> 3] >> (i & 7) & 1;
		nm_twalls += (*(unsigned short *)(nm_ttiles + i * 0x1c) & 0x30) != 0;
	}
	return 77;
}
static int __stdcall nm_fake_template(int size) { return size * 10; }
static void __cdecl nm_fake_shuffle(void) { nm_tshuffles++; }
static int nm_tmore, nm_trefused; /* mountains for the side with too few */
static int nm_fake_hill(int x, int y, int room) /* 3 x 3 tiles, off everything else and off reserved ground, as the game checks it */
{
	for (int b = -1 - room; b <= 1 + room; b++)
		for (int a = -1 - room; a <= 1 + room; a++) {
			int i = (y + b) * nm_w + x + a;
			if (x + a < 0 || y + b < 0 || x + a >= nm_w || y + b >= nm_h || (*(unsigned short *)(nm_ttiles + i * 0x1c) & 0x78) || (nm_tbits[i >> 3] >> (i & 7) & 1))
				return nm_trefused++, 1;
		}
	for (int b = -1; b <= 1; b++)
		for (int a = -1; a <= 1; a++)
			*(unsigned short *)(nm_ttiles + ((y + b) * nm_w + x + a) * 0x1c) |= 0x10;
	return nm_tmore++, 0;
}
static int __stdcall nm_fake_mountain(int tpl, int x, int y, int how, int mounts, int woods, int rocks, int coast, int starts)
{
	if (how == 2 && (mounts == 1 || mounts == 2) && woods == 1 && rocks == 1 && coast == mounts && !starts && (tpl == 20 || tpl == 10))
		return nm_fake_hill(x, y, mounts);
	if (how != 2 || mounts || woods || rocks || coast != 1 || starts || tpl == 30)
		return 1; /* no large one fits anywhere: the next smaller is taken */
	unsigned char *t = nm_ttiles + (y * nm_w + x) * 0x1c;
	if (*(unsigned short *)t & 0x30)
		return 1;
	*(unsigned short *)t |= 0x10, nm_tup++;
	return 0;
}
static void THISCALL nm_fake_block(void *grid, int *x, int *y, int on)
{
	if (grid == nm_tworld && *x >= 0 && *y >= 0 && *x < nm_w * 4 && *y < nm_h * 4 && on == 1)
		nm_tblocks++, nm_tshut[*y / 4 * nm_w + *x / 4]++;
}
static void nm_tsize(int size)
{
	*(int *)nm_tworld = *(int *)(nm_tworld + 4) = size, *(int *)(nm_tworld + 8) = size * size;
	*(unsigned char **)(nm_tworld + 0x134) = nm_ttiles;
}

/* walls of mountain with gaps at alternate ends, here and there a building or a few trees, and one wall closed by a building */
static unsigned short nm_tsq[160 * 160];
static int nm_way_hit(int x, int y) { return nm_tsq[y * 160 + x] >> 14 & 1; }
static void nm_way_tiles(int w, int gate)
{
	*(unsigned char **)(nm_tworld + 0x134) = nm_ttiles, *(unsigned short **)(nm_tworld + 0x138) = nm_tsq, *(int *)(nm_tworld + 0x18) = 4 * w;
	for (int y = 0; y < w; y++)
		for (int x = 0; x < w; x++) {
			unsigned char *t = nm_ttiles + (y * w + x) * 0x1c;
			int wall = y % 5 == 0 && y && (y / 5 & 1 ? x < w - 2 : x > 1), gap = y == 25 && !wall;
			t[0] = wall ? (unsigned char)(0x10 << x % 3) : 0x80, t[1] = 0;
			t[0x11] = (unsigned char)(wall ? 5 + x % 12 : gap ? gate : (x * 7 + y * 11) % 17 == 3 ? 16 : (x * 5 + y * 3) % 7 == 1 ? (x * 3 + y) % 13 : 0);
			for (int k = 0; k < 16; k++) /* from one side on, or strewn */
				nm_tsq[(y * 4 + (x & 1 ? k / 4 : k % 4)) * 4 * w + x * 4 + (x & 1 ? k % 4 : k / 4)] = (unsigned short)(((y & 1 ? k : k * 5 % 16) < t[0x11] ? 0x4000 : 0) | 0x8001);
		}
}
static int nm_way_differs(int gx, int gy) /* the plain way: over and over until nothing gets shorter */
{
	static int d[40 * 40];
	int w = 40, again = 1, bad = 0, goal = gy * w + gx;
	for (int i = 0; i < w * w; i++)
		((volatile int *)d)[i] = 0x7000000;
	d[goal] = 0;
	while (again) {
		again = 0;
		for (int i = 0; i < w * w; i++)
			for (int k = 0; k < 9; k++) {
				int ax = i % w, ay = i / w, x = ax + k % 3 - 1, y = ay + k / 3 - 1, n = y * w + x, c, full;
				if (k == 4 || x < 0 || y < 0 || x >= w || y >= w)
					continue;
				if (!(k & 1) && (nm_ttiles[(y * w + ax) * 0x1c] & 0x70) && (nm_ttiles[(ay * w + x) * 0x1c] & 0x70))
					continue;
				full = nm_ttiles[n * 0x1c + 0x11];
				int bar = 0, px = ax * 4 + 2, py = ay * 4 + 2; /* the unit goes from ax, ay to x, y: the squares the game looks at, from its place's middle */
				if (n != goal && full && full < 13)
					switch (k) {
					case 0: bar = nm_way_hit(px - 2, py - 2) || nm_way_hit(px - 3, py - 3); break;
					case 1: bar = nm_way_hit(px - 2, py - 3) && nm_way_hit(px - 1, py - 3) && nm_way_hit(px, py - 3) && nm_way_hit(px + 1, py - 3); break;
					case 2: bar = nm_way_hit(px + 1, py - 2) || nm_way_hit(px + 2, py - 3); break;
					case 3: bar = nm_way_hit(px - 3, py - 2) && nm_way_hit(px - 3, py - 1) && nm_way_hit(px - 3, py) && nm_way_hit(px - 3, py + 1); break;
					case 5: bar = nm_way_hit(px + 2, py - 2) && nm_way_hit(px + 2, py - 1) && nm_way_hit(px + 2, py) && nm_way_hit(px + 2, py + 1); break;
					case 6: bar = nm_way_hit(px - 2, py + 1) || nm_way_hit(px - 3, py + 2); break;
					case 7: bar = nm_way_hit(px - 2, py + 2) && nm_way_hit(px - 1, py + 2) && nm_way_hit(px, py + 2) && nm_way_hit(px + 1, py + 2); break;
					case 8: bar = nm_way_hit(px + 1, py + 1) || nm_way_hit(px + 2, py + 2); break;
					}
				c = d[n] + (n == goal ? 0 : 32 + full * 20 + (full > 12) * 100000) + bar * 100000 + (k & 1 ? 0 : 8) + (nm_ttiles[i * 0x1c] & 0x70 ? 400000 : 0);
				if (c < d[i])
					d[i] = c, again = 1;
			}
	}
	for (int i = 0; i < w * w; i++)
		bad += nm_way_from(i % w * 768 + 300, i / w * 768 + 767, gx * 768, gy * 768 + 5) != (i == goal ? 0 : nm_min(d[i], 2000000) * 16 + 150000 * 64 / 5);
	return bad + (d[0] == 0x7000000);
}
/* a stub entered like the game's CALL: ebp = the search's frame, the other registers as given; what comes back, and whether they were kept */
int nm_ts_in[7] __asm__("nm_ts_in"); /* eax, ecx, edx, ebx, esi, edi, ebp */
int nm_ts_out[7] __asm__("nm_ts_out"); /* eax, -, -, ebx, esi, edi, ebp */
int nm_ts_esp[2] __asm__("nm_ts_esp");
void *nm_ts_fn __asm__("nm_ts_fn");
__attribute__((naked)) static void nm_ts_go(void)
{
	__asm__ volatile("pushal\n\tmovl %esp, nm_ts_esp\n\tmovl nm_ts_in, %eax\n\tmovl nm_ts_in+4, %ecx\n\tmovl nm_ts_in+8, %edx\n\tmovl nm_ts_in+12, %ebx\n\tmovl nm_ts_in+16, %esi\n\t"
	                 "movl nm_ts_in+20, %edi\n\tmovl nm_ts_in+24, %ebp\n\tcall *nm_ts_fn\n\tmovl %esp, nm_ts_esp+4\n\tmovl %eax, nm_ts_out\n\tmovl %ebx, nm_ts_out+12\n\tmovl %esi, nm_ts_out+16\n\t"
	                 "movl %edi, nm_ts_out+20\n\tmovl %ebp, nm_ts_out+24\n\tmovl nm_ts_esp, %esp\n\tpopal\n\tret\n");
}
static int __attribute__((fastcall)) nm_ts_air(int dx, int dy) { return dx * 3 + dy * 7; }
static int nm_way_stubs_ok(void)
{
	int frame[40], *bp = frame + 30, node[2] = {30 * 768 + 100, 8 * 768 + 9}, at[2] = {3 * 768 + 1, 38 * 768}, gx = 20 * 768 + 5, gy = 3 * 768 + 700, ok = 1, w = nm_way_w;
	void (*const fn[3])(void) = {nm_way_first, nm_way_step, nm_way_near};
	void *s = nm_approx;
	nm_approx = (void *)nm_ts_air;
	for (int m = 0; m < 9; m++) {
		int k = m % 3, *p = k ? node : at, want;
		nm_way_w = m >= 6 ? 0 : w;
		for (int i = 0; i < 40; i++)
			((volatile int *)frame)[i] = 0x55550000 + i;
		bp[-0x44 / 4] = gx, bp[-0x38 / 4] = gy, bp[3] = m / 3 == 1 ? 0xC0 : 0x300;
		nm_ts_in[0] = k == 2 ? (int)node : 0x1111, nm_ts_in[1] = k == 2 ? p[0] - gx : (p[0] > gx ? p[0] - gx : gx - p[0]), nm_ts_in[2] = k == 2 ? p[1] - gy : (p[1] > gy ? p[1] - gy : gy - p[1]);
		nm_ts_in[3] = 0x3333, nm_ts_in[4] = k ? 0x4444 : at[0], nm_ts_in[5] = k == 1 ? (int)node : k ? 0x6666 : at[1], nm_ts_in[6] = (int)bp;
		want = m < 3 ? nm_way_from(p[0], p[1], gx, gy) : nm_ts_air(nm_ts_in[1], nm_ts_in[2]);
		nm_ts_fn = (void *)fn[k], nm_ts_go();
		ok = ok && nm_ts_out[0] == want && nm_ts_esp[0] == nm_ts_esp[1];
		for (int i = 3; i < 7; i++)
			ok = ok && nm_ts_out[i] == nm_ts_in[i];
		for (int i = 0; i < 40; i++)
			ok = ok && (frame[i] == 0x55550000 + i || frame + i == bp - 0x44 / 4 || frame + i == bp - 0x38 / 4 || frame + i == bp + 3);
	}
	nm_approx = s, nm_way_w = w;
	return ok;
}

static int nm_tkept(const struct nm_out *o, int w, int h, int n) /* a tile of a way through, or beside one (an opening is up to a tile wider) */
{
	for (int j = -1; j <= 1; j++)
		for (int i = -1; i <= 1; i++) {
			int x = n % w + i, y = n / w + j;
			if (x >= 0 && y >= 0 && x < w && y < h && (o->mark[y * w + x] & NM_KEEP))
				return 1;
		}
	return 0;
}
/* does a way on foot lead from (x, y) to (tx, ty)? closed: the ways through the ranges (NM_KEEP) shut; diagonal steps count */
static int nm_tway(const struct nm_out *o, int w, int h, int x, int y, int tx, int ty, int closed)
{
	static short q[100 * 100];
	static unsigned char seen[100 * 100];
	int head = 0, tail = 0;
	zero(seen, sizeof seen);
	seen[y * w + x] = 1, q[tail++] = (short)(y * w + x);
	while (head < tail) {
		int at = q[head++], ax = at % w, ay = at / w;
		if (ax == tx && ay == ty)
			return 1;
		for (int j = -1; j <= 1; j++)
			for (int i = -1; i <= 1; i++) {
				int nx = ax + i, ny = ay + j, n = ny * w + nx;
				if (nx < 0 || ny < 0 || nx >= w || ny >= h || seen[n] || !o->land[n] || (o->mark[n] & NM_WALL) || (closed && nm_tkept(o, w, h, n)))
					continue;
				seen[n] = 1, q[tail++] = (short)n;
			}
	}
	return 0;
}

/* a seed that names map k, offered or not, and rolls its stand-in */
static unsigned nm_tseed(int k)
{
	for (unsigned x = 0x9E3779B9u, i = 0; i < 60000000; i++) {
		x ^= x << 13, x ^= x >> 17, x ^= x << 5;
		if (nm_names(x, 0) == k && nm_fits(k, ml_roll(x, 0, 0)))
			return x;
	}
	return 0;
}
static int nm_tset_mountains;
static void THISCALL nm_fake_heights(void *terrain, int a) { nm_tset_mountains += terrain == (void *)0x5000 && a == 0; }

/* the game's resources: counts the tiles it could take, and blocks some squares of the first closed one */
static int nm_tfree, nm_tclosed;
static int THISCALL nm_fake_goods(void *map, int players)
{
	nm_tfree = nm_tclosed = 0;
	for (int i = 0; i < nm_w * nm_h; i++) {
		int shut = nm_ttiles[i * 0x1c + 0x11] != 0;
		if (shut && !nm_tclosed++)
			nm_ttiles[i * 0x1c + 0x11] += 3;
		nm_tfree += !shut && (nm_result.mark[i] & NM_FREE);
	}
	return map == (void *)0x6000 ? players : -1;
}

static void test_newmaps(void)
{
	/* 1. every layout, size and number of players: the promises nm_check makes, a second run gives the same map */
	static struct nm_in in;
	static struct nm_out a, b;
	static const unsigned char sizes[4] = {40, 60, 80, 100};
	int bad = 0, gave = 0, made = 0, apart = 0, differ = 0, waters = 0, peaks = 0;
	for (int m = 0; m < NM_COUNT; m++)
		for (int z = 0; z < 4; z++)
			for (int p = 1; p <= 8; p += z ? 1 : 3) {
				in.w = in.h = sizes[z], in.players = p, in.seed = 0x1234567u * (unsigned)(m + 1) + (unsigned)(z * 64 + p);
				for (int i = 0; i < 8; i++)
					in.team[i] = p == 4 || p == 6 ? i & 1 : -1 - i;
				nm_make(m, &in, &a);
				made++;
				gave += a.tries >= NM_TRIES;
				bad += a.n != p;
				for (int i = 0; i < a.n; i++)
					bad += a.x[i] < 4 || a.y[i] < 4 || a.x[i] > in.w - 5 || a.y[i] > in.h - 5 || !a.land[a.y[i] * in.w + a.x[i]];
				for (int i = 0; i < in.w * in.h; i++)
					bad += a.land[i] > 1, waters += !a.land[i];
				apart += !a.joined;
				peaks += a.peaks;
				for (int i = 0; i < a.peaks; i++) { /* on the map, on a ridge, never where a way through is kept */
					int t = a.py[i] * in.w + a.px[i], wall = a.mark[t];
					if (m >= NM_HIGH && a.px[i] && a.py[i]) /* a mountain's middle is a corner of four tiles */
						wall |= a.mark[t - 1] | a.mark[t - in.w] | a.mark[t - in.w - 1];
					bad += a.px[i] < 0 || a.py[i] < 0 || a.px[i] >= in.w || a.py[i] >= in.h || a.size[i] < 1 || a.size[i] > 3 ||
					       !(wall & NM_WALL) || (a.mark[t] & NM_KEEP);
				}
				if (z == 1) {
					nm_make(m, &in, &b);
					for (int i = 0; i < in.w * in.h; i++)
						differ += a.land[i] != b.land[i];
					differ += a.n != b.n || a.x[p - 1] != b.x[p - 1] || a.sea != b.sea;
				}
			}
	check(!bad && made == NM_COUNT * (3 + 3 * 8) && peaks > 500, "newmaps: every map, 40 to 100 tiles, 1 to 8 players: a start on land for each, away from the edge");
	check(gave <= 2 && !apart && waters > 100000, "newmaps: a fitting land found within the tries (7 players on 40 tiles aside), all starts on one land mass");
	check(!differ, "newmaps: the same seed gives the same land and starts");
	/* 1b. the whole map is the same whatever this PC made before: marks and mountains too (one map kept those of the
	 * map before until 2026-12-21: two PCs in one room would have made two maps). a: after nothing; b: over rubbish, after
	 * every other map */
	differ = 0;
	for (int m = 0; m < NM_COUNT; m++)
		for (int q = 0; q < NM_COUNT; q++) {
			in.w = in.h = q & 1 ? 90 : 60, in.players = 2 + q % 7, in.seed = 4242u + 977u * (unsigned)m;
			for (int i = 0; i < 8; i++)
				in.team[i] = q % 3 ? i % 2 : -1 - i;
			zero(&a, sizeof a);
			nm_make(m, &in, &a);
			for (unsigned i = 0; i < sizeof b; i++)
				((volatile unsigned char *)&b)[i] = 3;
			struct nm_in other = in;
			other.w = other.h = 100, other.seed ^= 0x5a5a5a5au;
			nm_make(q, &other, &b);
			nm_make(m, &in, &b);
			for (int i = 0; i < in.w * in.h; i++)
				differ += a.land[i] != b.land[i] || a.mark[i] != b.mark[i] || a.ground[i] != b.ground[i];
			differ += a.rise != b.rise || a.rise != (m >= NM_HIGH) || (a.rise && a.soft != b.soft);
			for (int i = 0; a.rise && i < 16 * in.w * in.h; i++)
				differ += a.up[i] != b.up[i] || a.shut[i] != b.shut[i];
			differ += a.peaks != b.peaks || a.n != b.n || a.sea != b.sea || a.by_player != b.by_player || a.joined != b.joined || a.tries != b.tries;
			for (int i = 0; i < a.peaks && i < b.peaks; i++)
				differ += a.px[i] != b.px[i] || a.py[i] != b.py[i] || a.size[i] != b.size[i];
			for (int i = 0; i < a.n && i < b.n; i++)
				differ += a.x[i] != b.x[i] || a.y[i] != b.y[i];
		}
	check(!differ, "newmaps: a map is the same whatever was made before it: land, marks, mountains, starts, ground (each map after every other)");
	/* two sides: the land each side walks to first is about the same for equal teams, and evenly shared by its players, on
	 * every map that has sides (a review of 2026-12-23 found 0.56 and 0.35 on Middle-earth) */
	int sides = 0, poor = 0, small = 0;
	for (int m = 0; m < NM_COUNT; m++)
		for (int s = 0; s < 24; s++) {
			int land[2] = {0, 0}, share[8], lo[2] = {1 << 30, 1 << 30}, hi[2] = {0, 0};
			in.w = in.h = 60 + 10 * (s % 5), in.players = 2 + 2 * (s % 4), in.seed = 31u + 7919u * (unsigned)(s * NM_COUNT + m);
			for (int i = 0; i < 8; i++)
				in.team[i] = i % 2;
			nm_make(m, &in, &a);
			if (!nm_two || a.tries >= NM_TRIES)
				continue;
			sides++;
			nm_reach();
			for (int d = 0; d < 2; d++) {
				for (int i = 0; i < in.w * in.h; i++)
					if (nm_own[i] == d + 1)
						nm_qx[land[d]] = (short)(i % in.w), nm_qy[land[d]++] = (short)(i / in.w);
				nm_shares(d, land[d], share);
				for (int i = 0; i < a.n; i++)
					if (nm_side_of[i] == d)
						lo[d] = nm_min(lo[d], share[i]), hi[d] = nm_maxi(hi[d], share[i]);
				small += lo[d] * 100 < hi[d] * 50;
			}
			poor += nm_min(land[0], land[1]) * 100 < nm_maxi(land[0], land[1]) * 75;
		}
	check(sides >= 24 * 6 && !poor && !small, "newmaps: equal teams get about the same land, and nobody in a team less than half of another's");
	/* one number over many maps: any change to a layout changes it (then NM_VERSION needs a new number once released) */
	unsigned h = 2166136261u, h25 = 0;
	for (int s = 0; s < 28; s++) /* the second half: as in 2.5, for its recordings */
		for (int m = 0; m <= NM_RING; m++) {
			if (s == 14 && !m)
				h25 = h, h = 2166136261u;
			static const unsigned char all[7] = {40, 50, 60, 70, 80, 90, 100};
			in.w = in.h = all[s % 7], in.players = 1 + (s % 14 * 5 + m) % 8, in.seed = 77u + 65537u * (unsigned)(s % 14);
			for (int i = 0; i < 8; i++)
				in.team[i] = s % 14 % 4 ? i % (s % 14 % 4) : -1 - i;
			nm_old = s >= 14;
			nm_make(m, &in, &a);
			nm_old = 0;
			for (int i = 0; i < in.w * in.h; i++)
				h = (h ^ (unsigned)(a.land[i] + a.mark[i] * 2)) * 16777619u;
			for (int i = 0; i < a.peaks; i++)
				h = (h ^ (unsigned)(a.px[i] * 512 + a.py[i] * 4 + a.size[i])) * 16777619u;
			for (int i = 0; i < a.n; i++)
				h = (h ^ (unsigned)(a.x[i] * 256 + a.y[i])) * 16777619u;
			h = (h ^ (unsigned)(a.sea * 4 + a.by_player)) * 16777619u;
		}
	static char what[240];
	unsigned x;
	x = h, h = h25, h25 = x;
	wsprintfA(what, "newmaps: the first fourteen layouts are the ones of NM_VERSION 4 and 5 (sum %08x)", h);
	check(h == NM_T_SUM, what);
	/* the three with heights of their own */
	unsigned hh = 2166136261u;
	int cut_off = 0, lone_hill = 0, skewed = 0, steep = 0, tops = 0, high_only = 0, tall = 0;
	for (int s = 0; s < 28; s++)
		for (int m = NM_HIGH; m <= NM_BLACKFOREST; m++) {
			static const unsigned char all[7] = {40, 50, 60, 70, 80, 90, 100};
			in.w = in.h = all[s % 7], in.players = s % 4 == 1 ? 2 + (s / 4 + m) % 4 * 2 : 1 + (s * 5 + m) % 8, in.seed = 99u + 65537u * (unsigned)s;
			for (int i = 0; i < 8; i++)
				in.team[i] = s % 4 ? i % (s % 4 == 1 ? 2 : s % 4) : -1 - i;
			nm_make(m, &in, &a);
			int w = in.w, W = 4 * w, top = 0;
			for (int i = 0; i < w * w; i++)
				hh = (hh ^ (unsigned)a.mark[i]) * 16777619u;
			for (int i = 0; i < (W + 1) * (W + 1); i++)
				hh = (hh ^ (unsigned)(unsigned short)a.up[i]) * 16777619u, top = nm_maxi(top, a.up[i]), steep += a.up[i] < 0 || a.up[i] > 900;
			for (int i = 0; i < W * W; i++)
				hh = (hh ^ a.shut[i]) * 16777619u;
			for (int i = 0; i < a.peaks; i++)
				hh = (hh ^ (unsigned)(a.px[i] * 512 + a.py[i] * 4 + a.size[i])) * 16777619u;
			for (int i = 0; i < a.n; i++)
				hh = (hh ^ (unsigned)(a.x[i] * 256 + a.y[i])) * 16777619u;
			tall += top > 250;
			high_only += !a.rise;
			/* what the game will call a cliff (89 between the corners of a square; its own hills add a little) is blocked, on a flagged tile */
			for (int y = 0; y < W; y++)
				for (int x = 0; x < W; x++) {
					const short *p = &a.up[y * (W + 1) + x];
					int lo = nm_min(nm_min(p[0], p[1]), nm_min(p[W + 1], p[W + 2])), hi = nm_maxi(nm_maxi(p[0], p[1]), nm_maxi(p[W + 1], p[W + 2]));
					if (hi - lo > NM_STEEP)
						steep += !a.shut[y * W + x] || !(a.mark[(y / 4) * w + x / 4] & NM_CLIFF), tops++;
				}
			/* on foot from square to square: every start from every other one, and nothing open that nobody gets to */
			static int q[400 * 400];
			static unsigned char seen[400 * 400];
			int head = 0, tail = 0;
			zero(seen, sizeof seen);
			q[tail++] = 4 * a.y[0] * W + 4 * a.x[0], seen[q[0]] = 1;
			while (head < tail) {
				int at = q[head++];
				for (int d = 0; d < 8; d += 2) {
					int x = at % W + nm_dx[d], y = at / W + nm_dy[d], i = y * W + x;
					if (x < 0 || y < 0 || x >= W || y >= W || seen[i] || a.shut[i] || (a.mark[(y / 4) * w + x / 4] & (NM_WALL | NM_CLIFF)) == NM_WALL)
						continue;
					seen[i] = 1, q[tail++] = i;
				}
			}
			for (int i = 0; i < a.n; i++)
				cut_off += !seen[4 * a.y[i] * W + 4 * a.x[i]];
			for (int i = 0; i < W * W; i++)
				lone_hill += !seen[i] && !a.shut[i] && (a.mark[(i / W / 4) * w + i % W / 4] & (NM_WALL | NM_CLIFF)) != NM_WALL;
			if (s % 4 == 1 && !(a.n & 1)) { /* teams of the same size: the same land for both */
				for (int i = 0; i < (W + 1) * (W + 1); i++)
					skewed += a.up[i] != a.up[(W + 1) * (W + 1) - 1 - i];
				for (int i = 0; i < W * W; i++)
					skewed += a.shut[i] != a.shut[W * W - 1 - i];
				for (int i = 0; i < w * w; i++)
					skewed += a.mark[i] != a.mark[w * w - 1 - i];
				for (int i = 0; i < a.n; i++) {
					int image = 0;
					for (int k = 0; k < a.n; k++)
						image |= a.x[i] + a.x[k] == w && a.y[i] + a.y[k] == w && in.team[i] != in.team[k];
					skewed += !image;
				}
			}
		}
	wsprintfA(what, "newmaps: High Ground, Mesa Labyrinth, Black Forest as in NM_VERSION %d (sum %08x)", NM_VERSION, hh);
	check(hh == NM_T_SUMHIGH, what);
	wsprintfA(what, "newmaps: their heights: cliffs blocked (%d of %d not), everybody gets to everybody (%d) and to all open ground (%d), both teams the same (%d)", steep, tops, cut_off, lone_hill, skewed);
	check(!steep && tops > 5000 && !cut_off && !lone_hill && !skewed && !high_only && tall > 80, what);
	wsprintfA(what, "newmaps: a recording made with 2.5 gets 2.5's layouts (sum %08x)", h25);
	check(h25 == NM_T_SUM25, what);
	/* crowded little maps, where a town of the labyrinth can lie in two cells that only touch at a corner: its long path never ended there
	 * (found 2026-12-24). And the labyrinth winds: much longer ways than straight across */
	int lost = 0, wind = 0, winds = 0, straight = 0;
	for (int s = 0; s < 36; s++) {
		in.w = in.h = s < 24 ? 40 : 90, in.players = s < 24 ? 5 + s % 4 : 8, in.seed = 1000003u * (unsigned)(s / 4) + 17u;
		for (int i = 0; i < 8; i++)
			in.team[i] = s & 1 ? i & 1 : -1 - i;
		nm_make(NM_LABYRINTH, &in, &a);
		lost += a.tries >= NM_TRIES;
		if (s >= 24) {
			int x = nm_winding(&in, NM_LANE);
			wind += x, winds++, straight += x < 120;
		}
	}
	wsprintfA(what, "newmaps: labyrinths on crowded little maps (%d given up), and with 8 players the ways are %d%% of the straight line", lost, wind / winds);
	check(!lost && wind / winds >= 145 && !straight, what);
	/* Great Divide (user, 2026-12-24): with sides of the same size each half is the other's mirror image, its mountains too */
	int skew = 0, lopsided = 0, twins = 0;
	for (int s = 0; s < 70; s++) {
		in.w = in.h = 40 + 10 * (s % 7), in.players = 2 + s / 7 % 4 * 2, in.seed = 4242u + 7919u * (unsigned)s;
		for (int i = 0; i < 8; i++)
			in.team[i] = i & 1;
		nm_make(NM_DIVIDE, &in, &a);
		for (int i = 0, n = in.w * in.h; i < n; i++)
			skew += a.mark[i] != a.mark[n - 1 - i];
		for (int i = 0; i + 1 < a.peaks; i += 2, twins++)
			lopsided += a.px[i] + a.px[i + 1] != in.w || a.py[i] + a.py[i + 1] != in.h || a.size[i] != a.size[i + 1];
		lopsided += a.peaks & 1;
	}
	wsprintfA(what, "newmaps: Great Divide is the same for both teams (%d tiles, %d of %d pairs of mountains differ)", skew, lopsided, twins);
	check(!skew && !lopsided && twins > 70, what);
	/* odd teams (user, 2026-12-23): everyone alone, three or more teams, teams with neutrals beside them, one against seven. On every map: nobody
	 * has an enemy much nearer than on a plain circle of starts, each map that has sides is round then, with team mates side by side */
	static const char *const setups[14] = {"...", "....", ".....", "......", ".......", "........", "aabbcc", "aabbccdd", "aaabbbcc", "aabb..", "aaabbb..", "aaaa....", "aab.", "abbbbbbb"};
	int close = 0, lone = 0, seats = 0, tested = 0;
	for (int m = 0; m < NM_COUNT; m++)
		for (int q = 0; q < 14 * 6; q++) {
			const char *t = setups[q % 14];
			int n = 0, parties;
			for (; t[n]; n++)
				in.team[n] = t[n] == '.' ? -1 - n : t[n] - 'a';
			in.w = in.h = n <= 3 ? 60 : n <= 4 ? 70 : n <= 6 ? 80 : 90, in.players = n, in.seed = 501u + 7907u * (unsigned)(q * NM_COUNT + m);
			nm_make(m, &in, &a);
			parties = nm_parties(&in), tested++;
			if (a.tries >= NM_TRIES || a.parties != parties)
				seats++;
			if (!a.by_player)
				continue; /* round for everybody: the game deals the points, team mates next to each other */
			int plain = in.w * 38 * 2 * nm_sin(512 / n) / 409600; /* two neighbours on a plain circle, in tiles */
			for (int i = 0; i < n; i++) {
				int foe = 1 << 20, mate = 1 << 20;
				for (int j = 0; j < n; j++)
					if (j != i && in.team[i] == in.team[j])
						mate = nm_min(mate, nm_dist((a.x[i] - a.x[j]) * 16, (a.y[i] - a.y[j]) * 16) / 16);
					else if (j != i)
						foe = nm_min(foe, nm_dist((a.x[i] - a.x[j]) * 16, (a.y[i] - a.y[j]) * 16) / 16);
				close += foe * 100 < plain * (m == NM_LONGLAND || m == NM_WESTSEA ? 50 : 60);
				if (m != NM_DUELS && m != NM_LONGLAND && m != NM_WESTSEA && mate < 1 << 20)
					lone += mate * 100 > foe * 135;
			}
		}
	wsprintfA(what, "newmaps: odd teams: nobody has an enemy at his door (%d of %d maps), no map gives up (%d), team mates side by side (%d)", close, tested, seats, lone);
	check(!close && !seats && !lone, what);
	/* Four Duels, three against three: three arenas in a row, one team at either end */
	int mixed = 0;
	for (int s = 0; s < 40; s++) {
		in.w = in.h = 80, in.players = 6, in.seed = 77000u + 13u * (unsigned)s;
		for (int i = 0; i < 8; i++)
			in.team[i] = (i * 5 + s) % 2;
		nm_make(NM_DUELS, &in, &a);
		for (int i = 0; i < 6; i++) {
			int foes = 0;
			for (int j = 0; j < 6; j++)
				foes += in.team[i] != in.team[j] && nm_dist((a.x[i] - a.x[j]) * 16, (a.y[i] - a.y[j]) * 16) / 16 < 40;
			mixed += foes > 0;
		}
	}
	check(!mixed, "newmaps: Four Duels, three against three: no enemy nearer than half the map, only the one at the far end of the arena");
	/* Isthmus keeps teams whole, each on its own continent */
	int split = 0;
	for (int s = 0; s < 40; s++) {
		in.w = in.h = 80, in.players = 6, in.seed = 9000u + (unsigned)s;
		for (int i = 0; i < 8; i++)
			in.team[i] = (i * 5 + s) % 2;
		nm_make(NM_ISTHMUS, &in, &a);
		for (int i = 0; i < 6; i++)
			for (int j = 0; j < i; j++) { /* team mates nearer to each other's side: the two teams' middles far apart */
				int tx[2] = {0, 0}, ty[2] = {0, 0}, c[2] = {0, 0};
				for (int k = 0; k < 6; k++)
					tx[in.team[k]] += a.x[k], ty[in.team[k]] += a.y[k], c[in.team[k]]++;
				if (i == 1 && !j)
					split += !a.by_player || nm_dist((tx[0] / c[0] - tx[1] / c[1]) * 16, (ty[0] / c[0] - ty[1] / c[1]) * 16) < 30 * 16;
			}
	}
	check(!split, "newmaps: Isthmus puts each team on its own continent, point k for player k");
	/* the four of 2026-12-22: what makes each of them what it is */
	int round = 0, shut = 0, wet = 0, inside = 0, same = 0;
	for (int s = 0; s < 42; s++) {
		in.w = in.h = 40 + 10 * (s % 7), in.players = 2 + s % 7, in.seed = 31u + 104729u * (unsigned)s;
		for (int i = 0; i < 8; i++)
			in.team[i] = (i + s) % 2;
		int n = in.players, w = in.w;
		nm_make(NM_ONEPASS, &in, &a); /* no way round the pass, and the teams on their own sides of it */
		for (int i = 1; i < n; i++) {
			shut += !nm_tway(&a, w, w, a.x[0], a.y[0], a.x[i], a.y[i], 0);
			round += nm_tway(&a, w, w, a.x[0], a.y[0], a.x[i], a.y[i], 1) != (in.team[i] == in.team[0]);
		}
		nm_make(NM_ROCKFJORDS, &in, &a);
		for (int i = 0; i < w * w; i++)
			wet += !a.land[i];
		wet += a.sea;
		nm_make(NM_LONGLAND, &in, &a); /* beyond the wall only through its gates; everybody else on one land */
		shut += !nm_tway(&a, w, w, a.x[0], a.y[0], 2, 2, 0);
		round += nm_tway(&a, w, w, a.x[0], a.y[0], 2, 2, 1);
		for (int i = 1; i < n; i++)
			shut += !nm_tway(&a, w, w, a.x[0], a.y[0], a.x[i], a.y[i], 0), same += (a.x[0] + a.y[0] < w) == (a.x[i] + a.y[i] < w) && in.team[i] != in.team[0] && n == 2;
		nm_make(NM_WESTSEA, &in, &a);
		for (int i = 1; i < n; i++)
			shut += !nm_tway(&a, w, w, a.x[0], a.y[0], a.x[i], a.y[i], 0);
		if (w >= 60) { /* into the ringed land only through its gate */
			int cx = w * (1448 + 1120) / 2896, cy = w / 2; /* p 560, q 560 */
			for (int j = -2; j <= 2; j++)
				for (int i = -2; i <= 2; i++) {
					int t = (cy + j) * w + cx + i;
					if ((a.mark[t] & (NM_WALL | NM_KEEP)) || !a.land[t])
						continue;
					inside++;
					shut += !nm_tway(&a, w, w, a.x[0], a.y[0], cx + i, cy + j, 0), round += nm_tway(&a, w, w, a.x[0], a.y[0], cx + i, cy + j, 1);
				}
		}
	}
	wsprintfA(what, "newmaps: one pass, a wall with gates, a ringed land with one: no way round (%d), none shut (%d), no sea in the stone fjords (%d), %d %d",
	          round, shut, wet, inside, same);
	check(!round && !shut && !wet && inside > 100 && !same, what);

	/* the five of 2026-12-23 and the new Great Divide */
	round = shut = 0;
	int lakes = 0, far_lake = 0, friends = 0, valleys = 0, bare = 0, holes = 0;
	for (int s = 0; s < 42; s++) {
		in.w = in.h = 40 + 10 * (s % 7), in.players = 2 + 2 * (s % 4), in.seed = 57u + 104729u * (unsigned)s;
		for (int i = 0; i < 8; i++)
			in.team[i] = (i + s) % 2;
		int n = in.players, w = in.w;
		nm_make(NM_DIVIDE, &in, &a); /* no way round the pass, the teams on their own sides */
		for (int i = 1; i < n; i++) {
			shut += !nm_tway(&a, w, w, a.x[0], a.y[0], a.x[i], a.y[i], 0);
			round += nm_tway(&a, w, w, a.x[0], a.y[0], a.x[i], a.y[i], 1) != (in.team[i] == in.team[0]);
		}
		nm_make(NM_TWINLAKES, &in, &a); /* two lakes that never meet, the nearer one is the same for a whole team and the other team's is the other */
		static unsigned char lake[100 * 100];
		int cnt = 0, team_lake[2] = {0, 0};
		zero(lake, sizeof lake);
		for (int i = 0; i < w * w; i++)
			if (!a.land[i] && !lake[i]) {
				cnt++;
				static short q[100 * 100];
				int head = 0, tail = 0;
				lake[i] = (unsigned char)cnt, q[tail++] = (short)i;
				while (head < tail) {
					int at = q[head++];
					for (int k = 0; k < 9; k++) {
						int nx = at % w + k % 3 - 1, ny = at / w + k / 3 - 1, t = ny * w + nx;
						if (nx >= 0 && ny >= 0 && nx < w && ny < w && !a.land[t] && !lake[t])
							lake[t] = (unsigned char)cnt, q[tail++] = (short)t;
					}
				}
			}
		lakes += cnt != 2;
		for (int i = 0; i < n; i++) {
			int best = 1 << 30, which = 0;
			for (int t = 0; t < w * w; t++)
				if (lake[t]) {
					int d = nm_dist((t % w - a.x[i]) * 16, (t / w - a.y[i]) * 16);
					if (d < best)
						best = d, which = lake[t];
				}
			far_lake += best > w * 16 / 5;
			if (!team_lake[in.team[i]])
				team_lake[in.team[i]] = which;
			lakes += which != team_lake[in.team[i]];
		}
		lakes += team_lake[0] == team_lake[1];
		nm_make(NM_DUELS, &in, &a); /* with the gates shut each player is alone with one enemy; no gate is shut */
		for (int i = 0; i < n; i++) {
			int with = 0;
			for (int j = 0; j < n; j++) {
				shut += !nm_tway(&a, w, w, a.x[i], a.y[i], a.x[j], a.y[j], 0);
				if (j != i && nm_tway(&a, w, w, a.x[i], a.y[i], a.x[j], a.y[j], 1))
					with++, friends += in.team[i] == in.team[j];
			}
			friends += with != 1;
		}
		nm_make(NM_LANES, &in, &a); /* all of one team at one end; the way is open even with the holes in the ridges shut */
		for (int i = 1; i < n; i++)
			shut += !nm_tway(&a, w, w, a.x[0], a.y[0], a.x[i], a.y[i], 1);
		for (int i = 0, k = 0; i < w * w; i++)
			if (a.mark[i] & NM_KEEP)
				holes += !k++;
		nm_make(NM_RUSH, &in, &a); /* every free tile outside the ring only through a gate */
		for (int i = 1; i < n; i++)
			shut += !nm_tway(&a, w, w, a.x[0], a.y[0], a.x[i], a.y[i], w >= 60); /* on small maps a start stands in a gate's opening */
		for (int c = 0; c < 4; c++) {
			int tx = c & 1 ? w - 3 : 2, ty = c & 2 ? w - 3 : 2;
			if (a.mark[ty * w + tx] & (NM_WALL | NM_KEEP))
				continue;
			valleys++;
			shut += !nm_tway(&a, w, w, a.x[0], a.y[0], tx, ty, 0), round += nm_tway(&a, w, w, a.x[0], a.y[0], tx, ty, 1);
		}
		nm_make(NM_SCARCITY, &in, &a); /* open land and nothing else */
		bare += a.peaks || a.sea;
		for (int i = 0; i < w * w; i++)
			bare += !a.land[i] || (a.mark[i] & NM_WALL);
	}
	wsprintfA(what, "newmaps: the maps of 2026-12-23: no way round (%d), none shut (%d), lakes apart (%d, %d), duels (%d), %d valleys, %d with holes, bare land (%d)",
	          round, shut, lakes, far_lake, friends, valleys, holes, bare);
	check(!round && !shut && !lakes && !far_lake && !friends && valleys > 60 && holes == 42 && !bare, what);

	/* 2. the seed: names its map, rolls the stand-in, tells a choice by name from the Map Pool */
	bad = 0;
	for (int k = 0; k < NM_COUNT; k++)
		for (int o = 0; o < 2 && nm_offered(k); o++) {
			int open = -1, team = k & 1 ? 2 : 0;
			unsigned s = nm_seed(k, o, team, o);
			bad += !s || nm_decode(s, &open) != k || open != o || !nm_fits(k, ml_roll(s, team, o));
			for (int i = 0; nm_base[k] && i < 1; i++)
				bad += ml_roll(s, team, o) != nm_base[k];
		}
	check(!bad, "newmaps: a seed for every map: it names the map and rolls its stand-in, the start age's draw and Assassin counted");
	int hits = 0;
	for (unsigned s = 1; s < 200000; s++)
		hits += nm_decode(s * 2654435761u, 0) >= 0;
	check(nm_offered(NM_SCARCITY) && !nm_offered(-1) && !nm_offered(NM_COUNT) && nm_offered(NM_RING) && nm_rec(NM_VERSION) && !nm_rec_old && nm_rec(3) && nm_rec_old && !nm_rec(2) &&
	          !nm_rec_old && !nm_rec(99) && !nm_rec(0) && !nm_rec_old,
	      "newmaps: Scarcity is offered; a recording of a match on 2.5's maps can be played back, an older one cannot");
	check(hits > 100 && hits < 260, "newmaps: hardly any other seed names a map (1 in 1,024 before the stand-in must fit)");

	/* two maps are no longer offered (the user, 2026-12-24), but matches on them were recorded, with 2.5 (3) and in tests of 2.6 (4) */
	int gone = 0, plays = 0;
	for (int k = NM_ONEPASS; k <= NM_ISTHMUS; k += NM_ISTHMUS - NM_ONEPASS) {
		unsigned s = nm_tseed(k);
		gone += nm_offered(k) || nm_seed(k, 0, 0, 0) || !s || nm_decode(s, 0) >= 0 || nm_names(s, 0) != k;
	}
	for (int ver = 0; ver < 5; ver++) { /* no playback, 3, 4, today's, without a note */
		static const int vers[5] = {0, 3, 4, NM_VERSION, 0};
		nm_rec_old = nm_rec_ver = 0;
		if (vers[ver])
			nm_rec(vers[ver]);
		else if (ver)
			nm_rec_ver = NM_NO_NOTE;
		for (int k = -1; k < NM_COUNT; k++) {
			int held = k == NM_ONEPASS || k == NM_ISTHMUS;
			plays += nm_plays(k) != (k < 0 ? 0 : ver == 4 ? 1 : ver == 1 ? k <= NM_RING && k != NM_SCARCITY : ver == 2 ? k <= NM_RING : !held);
		}
	}
	nm_rec_old = nm_rec_ver = 0;
	check(!gone && !plays && NM_OFFERED == 15, "newmaps: Hot Gates and Isthmus are not offered and no lobby's seed names them; recordings of matches on them still play");

	/* 3. the game's map object: IRoN's layout and style file, only for the right seed, style and match */
	int s_ready = nm_ready, s_may = nm_may, s_loaded = gs_loaded;
	int (*s_next)(DWORD *) = nm_cf_next;
	for (int i = 0; i <= NM_VTABLE; i++)
		((void *volatile *)nm_tvt)[i] = (void *)(DWORD_PTR)(0x1000 + i);
	nm_tvt[1 + 0x64 / 4] = (void *)nm_fake_generate;
	nm_factory_orig = nm_fake_factory, nm_generate_orig = nm_fake_generate, nm_point = nm_fake_point;
	nm_reset[0] = nm_reset[1] = nm_reset[2] = nm_fake_reset, nm_block = nm_fake_block;
	nm_players = nm_tplayers, nm_world_pp = &nm_tworld_ptr, nm_set_pp = &nm_tset_ptr, nm_tworld_ptr = nm_tworld, nm_tset_ptr = nm_tset;
	nm_cf_next = 0, nm_ready = nm_may = 1, gs_loaded = GS_M_RULES_T;
	char s_dir[MAX_PATH], tmp[MAX_PATH + 60];
	WCHAR s_file[MAX_PATH], want_file[MAX_PATH];
	lstrcpynA(s_dir, dir, MAX_PATH), lstrcpynW(s_file, nm_file[NM_LONGLAND], MAX_PATH);
	GetTempPathA(MAX_PATH - 40, dir);
	int files = nm_files();
	wsprintfA(tmp, "%sronfix\\maps\\LONGLAND.xml", dir);
	MultiByteToWideChar(CP_ACP, 0, tmp, -1, want_file, MAX_PATH);
	uis_write_file(tmp, "changed while the game runs", 27);
	HANDLE held = CreateFileA(tmp, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); /* and nobody else may write it now */
	int second = nm_file_ok(NM_LONGLAND), len = lstrlenW(nm_file[NM_LONGLAND]);
	CloseHandle(held);
	check(second && len > 6 && !lstrcmpiW(nm_file[NM_LONGLAND] + len - 6, L"-2.xml"), "newmaps: a changed style file that cannot be written: the right one under another name, never another map than the others have");
	nm_tsize(70);
	for (int i = 0; i < 8; i++)
		nm_tplayers[i * 0x6eec] = i == 1 || i == 2 || i == 5 || i == 7; /* 4 play, two teams; the lobby's slots in another order */
	for (int i = 0; i < 8; i++) {
		unsigned char *slot = nm_tset + 0x74 + (7 - i) * 0x8c;
		*(int *)(nm_tplayers + i * 0x6eec + 8) = i, slot[0] = nm_tplayers[i * 0x6eec], slot[3] = (unsigned char)i, slot[4] = i < 4 ? 0 : 3;
	}
	int t1 = nm_team(nm_tplayers + 2 * 0x6eec), t5 = nm_team(nm_tplayers + 5 * 0x6eec), t0 = nm_team(nm_tplayers);
	nm_tset[0x74 + 5 * 0x8c + 4] = 8; /* player 2: no team */
	int alone = nm_team(nm_tplayers + 2 * 0x6eec);
	nm_tset[0x74 + 5 * 0x8c + 4] = 0;
	check(t1 == 0 && t5 == 3 && t0 == -1 && alone == -1, "newmaps: the players' teams from the lobby's slots; one without a team is alone, not in the team of his number");
	unsigned seed = nm_seed(NM_LONGLAND, 1, 0, 0);
	*(unsigned *)(nm_tset + 0x10) = seed, nm_tset[0x25] = NM_STYLE;
	cap_clear();
	unsigned char *map = nm_factory(19);
	check(map == nm_tmap && nm_tid == 19 && *(void ***)map == nm_vt + 1 && nm_vt[1] == nm_tvt[1] && nm_vt[0] == nm_tvt[0] && nm_now == NM_LONGLAND &&
	          nm_vt[1 + 0x3c / 4] == nm_tvt[1 + 0x3c / 4] && nm_tvt[1 + 0x64 / 4] == (void *)nm_fake_generate,
	      "newmaps: the stand-in's object with a copy of its functions, the game's own table untouched");
	((nm_generate_fn)(*(void ***)map)[0x64 / 4])(map, 4, -1, 0);
	int land = 0, water = 0, odd = 0;
	for (int i = 0; i < 70 * 70; i++) {
		int v = nm_ttiles[i * 0x1c + 2]; /* the byte after it is the look of the ground */
		v == 0 ? land++ : v == 2 ? water++ : odd++;
		odd += (v == 0) != (nm_result.land[i] == 1);
	}
	wsprintfA(what, "newmaps: the layout fills the game's tiles, registers the points, says who gets which and how much sea there is (%d %d %d %d %d, %d %d)", nm_tgen, nm_tresets, odd, land, water, *(int *)(map + 0x2ec), *(int *)(map + 0x48));
	check(nm_tgen == 1 && nm_tresets == 3 && !odd && land > 2000 && water > 500 && nm_tn == 4 && nm_tx[3] == nm_result.x[3] &&
	          *(int *)(map + 0x2ec) == 0 && *(int *)(map + 0x48) == 1 && !nm_high_due,
	      what);
	DWORD now_n = 0;
	unsigned char *now_b = uis_read_file(tmp, &now_n);
	if (now_b)
		HeapFree(GetProcessHeap(), 0, now_b);
	check(files && now_n == (DWORD)lstrlenA(nm_style[NM_LONGLAND].xml), "newmaps: a style file changed while the game runs is put right before its map is made");
	lstrcpynA(dir, s_dir, MAX_PATH);
	check(!lstrcmpW(nm_tasked[0], want_file) && !nm_tasked[1][0] && !nm_redirect && nm_now < 0 && nm_made == NM_LONGLAND &&
	          count_of("MAPS IRoN's map Westeros made: 70 x 70, 4 starts (sides by team)") == 1 && count_of("WARNING") == 0,
	      "newmaps: IRoN's style file for the stand-in's, never for default.xml or another folder's files, and only while the map is made");
	/* ridges: mountains on their spots, woods between them, the passes reserved while the game adds its own */
	nm_groups_orig = nm_fake_groups, nm_mountain = nm_fake_mountain, nm_template = nm_fake_template, nm_shuffle = nm_fake_shuffle, nm_block = nm_fake_block;
	*(unsigned char **)(nm_tworld + 0xf8) = nm_tbits, *(int *)(nm_tworld + 0xf4) = 70 * 70 / 8 + 1;
	zero(nm_tbits, sizeof nm_tbits), zero(nm_ttiles, sizeof nm_ttiles);
	check(nm_groups((void *)0x4000, 5, 1) == 77 && nm_tadd == 1 && !nm_tshuffles && !nm_twalls && !nm_treserved,
	      "newmaps: with a map of the game's own, what it adds is left alone");
	nm_tadd = nm_treserved = 0;
	in.w = in.h = 70, in.players = 4, in.seed = 4711;
	for (int i = 0; i < 8; i++)
		in.team[i] = i & 1;
	nm_make(NM_DIVIDE, &in, &nm_result);
	nm_now = NM_DIVIDE, nm_input = in, nm_tmore = nm_tblocks = 0, zero(nm_tshut, sizeof nm_tshut);
	nm_tbits[0] = 1; /* a start point's bit of the game's: stays */
	int walls = 0, keep = 0, want = 0, wood = 0, openings = 0, more = 0;
	for (int i = 0; i < 70 * 70; i++) {
		walls += (nm_result.mark[i] & NM_WALL) != 0, keep += (nm_result.mark[i] & NM_KEEP) != 0;
	}
	int ret = nm_groups((void *)0x4000, 5, 1);
	for (int i = 0; i < 70 * 70; i++) {
		int f = *(unsigned short *)(nm_ttiles + i * 0x1c), x = i % 70, y = i / 70;
		want += (nm_result.mark[i] & NM_WALL) && !(f & 0x10) && x && y && x < 69 && y < 69; /* none on the map's edge */
		more += !(nm_result.mark[i] & NM_WALL) && (f & 0x10);
		wood += (f & 0x20) != 0;
		openings += (f & 0x30) && (nm_result.mark[i] & NM_KEEP);
	}
	check(ret == 77 && nm_tadd == 1 && nm_tshuffles == 1 && nm_result.peaks > 6 && nm_tup == nm_result.peaks && nm_twalls == wood + nm_tup &&
	          wood == want && nm_tblocks == (walls - nm_tup) * 16 && !openings && keep > 60 && nm_treserved == keep + 1 && nm_tbits[0] == 1,
	      "newmaps: a ridge is closed with mountains and woods before the game adds its own, the passes reserved for that time only");
	check(more == nm_tmore * 9 && nm_more == nm_tmore && nm_share1 >= nm_share0 && nm_share1 >= NM_EVEN_ENOUGH,
	      "newmaps: then the side with fewer mountains to mine gets more, in the open, off the passes");
	int rims = 0, inner = 0;
	for (int i = 0; i < 70 * 70; i++) {
		int beside = 0, rim = (nm_result.mark[i] & NM_KEEP) && nm_pass_rim(i % 70, i / 70);
		for (int d = 0; d < 8; d++) {
			int x = i % 70 + nm_dx[d], y = i / 70 + nm_dy[d];
			beside |= nm_in_map(x, y) && (nm_result.mark[y * 70 + x] & NM_WALL);
		}
		rims += rim, inner += rim && !beside;
	}
	check(rims > 20 && rims < keep && !inner, "newmaps: while the ridges go up, the tiles of a pass beside them are not reserved, the ones inside are");
	/* the game frees the woods' east and south rims at the end: beside the blocked edge they are shut again, elsewhere not */
	zero(nm_tshut, sizeof nm_tshut);
	nm_rims(nm_tworld);
	int slit = 0, touched = 0, ends = 0;
	for (int i = 0; i < 70 * 70; i++) {
		int x = i % 70, y = i / 70, rim = (nm_result.mark[i] & NM_WALL) && (x < 2 || y < 2 || x > 67 || y > 67);
		ends += rim && x && y && x < 69 && y < 69;
		if (rim && x != 1 && y != 1 && x != 68 && y != 68)
			slit += nm_tshut[i] != 16;
		else if (rim && (x == 1 || x == 68 ? (nm_result.mark[i + (x == 1 ? -1 : 1)] & NM_WALL) : (nm_result.mark[i + (y == 1 ? -70 : 70)] & NM_WALL)))
			slit += nm_tshut[i] != 16;
		touched += !rim && nm_tshut[i];
	}
	check(ends > 6 && !slit && !touched, "newmaps: no slit between a ridge's woods and the map's edge, the woods' other rims left as the game made them");
	int left = 0;
	for (int i = 1; i < (int)sizeof nm_tbits; i++)
		left += nm_tbits[i] != 0;
	check(!left, "newmaps: afterwards only the game's own bits are left");
	/* a wall that ends at the sea: the beach is shut too, without woods; the ground the layout asks for, on land only */
	nm_make(NM_LONGLAND, &in, &nm_result), nm_now = NM_LONGLAND;
	zero(nm_ttiles, sizeof nm_ttiles), zero(nm_tshut, sizeof nm_tshut);
	int beach = 0, open_beach = 0, wrong = 0, snow = 0, grass = 0;
	for (int i = 0; i < 70 * 70; i++) {
		int x = i % 70, y = i / 70;
		nm_ttiles[i * 0x1c + 2] = nm_result.land[i] ? 0 : 2, nm_ttiles[i * 0x1c + 3] = 9;
		for (int k = 0; k < 9 && nm_result.land[i]; k++) {
			int nx = x + k % 3 - 1, ny = y + k / 3 - 1;
			if (nx >= 0 && ny >= 0 && nx < 70 && ny < 70 && !nm_result.land[ny * 70 + nx])
				*(unsigned short *)(nm_ttiles + i * 0x1c) = 4;
		}
	}
	nm_groups((void *)0x4000, 5, 1);
	nm_ground(nm_tworld);
	for (int i = 0; i < 70 * 70; i++) {
		int f = *(unsigned short *)(nm_ttiles + i * 0x1c), look = nm_ttiles[i * 0x1c + 3];
		if (!(f & 0x10) && (f & 4) && (nm_result.mark[i] & NM_WALL))
			beach++, open_beach += nm_tshut[i] != 16 || (f & 0x20);
		wrong += nm_result.land[i] ? look != nm_result.ground[i] : look != 9;
		snow += look == 3 && i / 70 + i % 70 < 30, grass += look == 0 && i / 70 + i % 70 > 90;
	}
	check(beach > 4 && !open_beach && !wrong && snow > 100 && grass > 300, "newmaps: a wall's end at the sea is shut without woods; snow in the north, grass in the south, the water left alone");
	nm_make(NM_DIVIDE, &in, &nm_result), nm_now = NM_DIVIDE;
	for (int i = 0; i < 70 * 70; i++)
		nm_ttiles[i * 0x1c + 3] = 9, nm_ttiles[i * 0x1c + 2] = 0;
	nm_ground(nm_tworld);
	wrong = 0;
	for (int i = 0; i < 70 * 70; i++)
		wrong += nm_ttiles[i * 0x1c + 3] != 9;
	check(!wrong, "newmaps: a layout without a ground of its own leaves the game's");
	/* the same mountains for every side, on open ground: two sides of two; all of the mountains lie at one side's starts */
	static struct nm_out o2;
	static unsigned char first[70 * 70];
	int ok2 = 1, refuse = 0;
	for (int round = 0; round < 4; round++) { /* 0, 1: the same twice; 2: everybody alone; 3: one against three */
		nm_make(NM_DIVIDE, &in, &o2), o2.n = 4, o2.by_player = 1;
		o2.x[0] = 12, o2.y[0] = 12, o2.x[1] = 57, o2.y[1] = 12, o2.x[2] = 12, o2.y[2] = 57, o2.x[3] = 57, o2.y[3] = 57;
		zero(nm_ttiles, sizeof nm_ttiles), zero(nm_tbits, sizeof nm_tbits), nm_tmore = 0;
		for (int i = 0; i < 4; i++)
			in.team[i] = round < 2 ? i & 1 : round == 2 ? -1 - i : i > 0;
		for (int k = 0; k < 6; k++)
			ok2 &= !nm_fake_hill(4 + (k & 1) * 16, 6 + k * 11, 1); /* x 4 and 20: all with players 0 and 2 */
		nm_tmore = 0;
		int b = 0, a = 0, n = nm_level_hills(&in, &o2, nm_tiles_now, nm_put_hill, &b, &a), close = 0, mine = 0;
		for (int i = 0; i < 70 * 70; i++)
			for (int k = 0; k < 4 && (*(unsigned short *)(nm_ttiles + i * 0x1c) & 0x10); k++)
				mine |= 1 << (i % 70 > 34), close += nm_dist(i % 70 - o2.x[k], i / 70 - o2.y[k]) < NM_NEAR_HILL - 2 && i % 70 > 24;
		ok2 &= n == nm_tmore && b < (round == 3 ? 50 : 10) && n > 2 && a >= (round == 3 ? 0 : NM_EVEN_ENOUGH) && !close && mine == 3 && n <= (round == 3 ? 4 : 8);
		for (int i = 0; i < 70 * 70; i++) {
			unsigned char now = (unsigned char)*(unsigned short *)(nm_ttiles + i * 0x1c);
			if (round == 1)
				refuse += first[i] != now;
			first[i] = now;
		}
	}
	check(ok2 && !refuse, "newmaps: a side without mountains gets as many as the other, room around the starts kept; twice the same");
	zero(nm_ttiles, sizeof nm_ttiles), nm_tmore = 0;
	int b3 = 0, a3 = 0, n3 = nm_level_hills(&in, &o2, nm_tiles_now, nm_put_hill, &b3, &a3);
	for (int i = 0; i < 70 * 70; i++)
		*(unsigned short *)(nm_ttiles + i * 0x1c) = i % 70 > 24 ? 0x20 : 0; /* no room at all on one side */
	nm_fake_hill(6, 34, 0), nm_tmore = 0;
	int b4 = 0, a4 = 0, n4 = nm_level_hills(&in, &o2, nm_tiles_now, nm_put_hill, &b4, &a4);
	check(!n3 && a3 == 100 && a4 >= b4 && n4 <= 4 && n4 == nm_tmore, "newmaps: a map without mountains stays without; where none fits, it ends");
	zero(nm_ttiles, sizeof nm_ttiles);
	for (int i = 0; i < 8; i++)
		in.team[i] = i & 1;
	nm_tblocks = 0;
	nm_now = -1;
	DWORD sp[8] = {0, (DWORD)L".\\mapstyles\\EASTWEST.xml", GENERIC_READ, 0, 0, 0, 0, 0};
	check(!nm_cf_redirect(sp), "newmaps: afterwards the game's own style files again");
	/* heights of its own: cliffs and rocks before the game places anything, then the heights under the mountains, once */
	in.w = in.h = 70, in.players = 4, in.seed = 815;
	nm_make(NM_HIGH, &in, &nm_result), nm_now = NM_HIGH, nm_input = in;
	zero(nm_ttiles, sizeof nm_ttiles), zero(nm_tbits, sizeof nm_tbits), zero(nm_tshut, sizeof nm_tshut);
	int cliff = 0, rock = 0, wrong_flag = 0, open_square = 0;
	nm_cliffs(nm_tworld);
	for (int i = 0; i < 70 * 70; i++) {
		int f = *(unsigned short *)(nm_ttiles + i * 0x1c), m = nm_result.mark[i], shut = 0;
		for (int k = 0; k < 16; k++)
			shut += nm_result.shut[(i / 70 * 4 + (k >> 2)) * 280 + i % 70 * 4 + (k & 3)];
		cliff += (f & 0x40) != 0, rock += (f & 8) != 0;
		wrong_flag += ((f & 0x40) != 0) != ((m & NM_CLIFF) != 0) || ((f & 8) != 0) != ((m & (NM_ROCK | NM_CLIFF)) == NM_ROCK) || (f & 0x30);
		open_square += shut != nm_tshut[i];
	}
	check(nm_result.rise && cliff > 60 && rock > 4 && !wrong_flag && !open_square, "newmaps: a map with cliffs: their tiles get the game's flag, the squares on them are blocked, rocks where the layout has them");
	static float field[281 * 281];
	static unsigned char terrain[0x4b0], *terrain_ptr;
	*(float **)(terrain + 0x4a4) = field, terrain_ptr = terrain, nm_terrain_pp = &terrain_ptr, nm_heights_orig = nm_fake_heights;
	for (int i = 0; i < 281 * 281; i++)
		field[i] = 30.0f + (float)(i % 64) * 4.0f;
	nm_high_due = 1, nm_tset_mountains = 0;
	nm_heights((void *)0x5000, 0);
	int off = 0;
	for (int i = 0; i < 281 * 281; i++)
		off += field[i] != 30.0f + (float)(i % 64) * 4.0f * 0.375f + (float)nm_result.up[i];
	float once = field[140 * 281 + 140];
	nm_heights((void *)0x5000, 0); /* the next match: the game's own heights are left alone */
	check(!off && once > 330.0f && field[140 * 281 + 140] == once && nm_tset_mountains == 2 && !nm_high_due,
	      "newmaps: the hills go into the game's height field once, its own ones kept small; the mountains follow as ever");
	nm_now = -1, zero(nm_ttiles, sizeof nm_ttiles);
	nm_terrain_pp = 0;
	/* resources and ruins: not in the canyons and on the ramps, while the game places them */
	nm_goods_orig = nm_fake_goods;
	int goods_ok = 1;
	for (int m = NM_HIGH; m <= NM_LABYRINTH; m++) {
		int kept_free = 0, counts = 0, before = 0;
		nm_make(m, &in, &nm_result), nm_now = m;
		*(int *)nm_tworld = *(int *)(nm_tworld + 4) = 70, zero(nm_ttiles, sizeof nm_ttiles);
		for (int i = 0; i < 70 * 70; i++)
			kept_free += (nm_result.mark[i] & NM_FREE) != 0;
		goods_ok &= nm_goods((void *)0x6000, 4) == 4 && !nm_tfree && nm_tclosed == kept_free && kept_free > (m == NM_HIGH ? 20 : 400);
		for (int i = 0; i < 70 * 70; i++)
			counts += nm_ttiles[i * 0x1c + 0x11];
		before = counts == 3; /* what the game blocked in between is still there, the rest as it was */
		nm_now = -1, zero(nm_ttiles, sizeof nm_ttiles);
		goods_ok &= before && nm_goods((void *)0x6000, 4) == 4 && !nm_tclosed;
	}
	check(goods_ok, "newmaps: canyons and ramps are closed to resources and ruins while the game places them, and only on our maps");
	zero(nm_ttiles, sizeof nm_ttiles);
	int none = 0;
	none += *(void ***)nm_factory(14) != nm_tvt + 1; /* the seed does not roll this map */
	nm_tset[0x25] = 19;
	none += *(void ***)nm_factory(19) != nm_tvt + 1; /* the map chosen openly in the lobby */
	nm_tset[0x25] = NM_STYLE, nm_may = 0;
	none += *(void ***)nm_factory(19) != nm_tvt + 1; /* someone in the room has no IRoN maps */
	nm_may = 1, gs_loaded = 0;
	none += *(void ***)nm_factory(19) != nm_tvt + 1; /* the original game's rules */
	gs_loaded = GS_M_RULES_T, nm_ready = 0;
	none += *(void ***)nm_factory(19) != nm_tvt + 1; /* this PC cannot make them */
	nm_ready = 1, *(unsigned *)(nm_tset + 0x10) = 12345;
	none += *(void ***)nm_factory(19) != nm_tvt + 1; /* a seed like any other */
	check(!none && nm_now < 0, "newmaps: in every other case the game's map, as the game makes it");
	nm_rec(3); /* a playback of a 2.5 match: the thirteen maps as ever, Scarcity never */
	unsigned h25xml = 2166136261u;
	for (int k = 0; k <= NM_RING; k++)
		for (const char *c = k == NM_SCARCITY ? "" : nm_style[nm_xml(k)].xml; *c; c++)
			h25xml = (h25xml ^ (unsigned char)*c) * 16777619u;
	wsprintfA(what, "newmaps: a recording made with 2.5 gets 2.5's style files (sum %08x)", h25xml);
	check(nm_xml(NM_DIVIDE) == NM_COUNT && nm_xml(NM_RING) == NM_COUNT + NM_RING && !lstrcmpA(nm_style[NM_COUNT].file, "GREATDIVIDE25") &&
	          !lstrcmpA(nm_style[NM_COUNT + NM_RING].file, "RINGOFFIRE25") && !nm_style[2 * NM_COUNT - 1].file && !nm_style[NM_COUNT + NM_SCARCITY].file && h25xml == NM_T_XML25, what);
	*(unsigned *)(nm_tset + 0x10) = nm_seed(NM_SCARCITY, 0, 0, 0);
	int old25 = *(void ***)nm_factory(nm_base[NM_SCARCITY]) == nm_tvt + 1;
	*(unsigned *)(nm_tset + 0x10) = seed;
	old25 = old25 && *(void ***)nm_factory(19) != nm_tvt + 1 && nm_now == NM_LONGLAND;
	*(unsigned *)(nm_tset + 0x10) = nm_tseed(NM_ISTHMUS);
	old25 = old25 && *(void ***)nm_factory(19) != nm_tvt + 1 && nm_now == NM_ISTHMUS;
	nm_rec(NM_VERSION), nm_now = -1;
	old25 = old25 && *(void ***)nm_factory(19) == nm_tvt + 1 && nm_now < 0; /* no match of today is on it */
	*(unsigned *)(nm_tset + 0x10) = nm_seed(NM_SCARCITY, 0, 0, 0);
	check(old25 && *(void ***)nm_factory(nm_base[NM_SCARCITY]) != nm_tvt + 1 && nm_now == NM_SCARCITY, "newmaps: a recording of 2.5 plays on its map, and Scarcity is made again since");
	/* the game's search for a way: what the rest of the way costs for its estimate, in the labyrinth and the forest only; the game's own again for whatever comes next */
	int way_ok, s_gl = gs_loaded, s_gr = gs_ready, s_grr = gs_rules_ready, s_w = nm_w, s_h = nm_h;
	void *s_approx = nm_approx;
	int s_tw = *(int *)nm_tworld;
	nm_w = nm_h = 40, nm_tsize(40), nm_way_tiles(40, 0);
	nm_approx = 0, nm_way_on(NM_LABYRINTH, nm_tworld);
	int way_no = !nm_way_w; /* without the game's own length: not at all */
	nm_approx = (void *)nm_ts_air;
	*(unsigned *)(nm_tset + 0x10) = nm_seed(NM_LABYRINTH, 0, 0, 0);
	way_ok = way_no && *(void ***)nm_factory(nm_base[NM_LABYRINTH]) != nm_tvt + 1 && nm_now == NM_LABYRINTH && !nm_way_w;
	nm_way_on(nm_now, nm_tworld);
	way_ok = way_ok && nm_way_w == 40;
	nm_factory(nm_base[NM_LABYRINTH] + 1); /* the game's map instead */
	way_ok = way_ok && !nm_way_w;
	nm_way_on(NM_LABYRINTH, nm_tworld), nm_rec_ver = 4, nm_way_off(), nm_way_on(NM_LABYRINTH, nm_tworld), nm_rec_ver = 0; /* a match of 2.5 */
	way_ok = way_ok && !nm_way_w;
	for (int k = 0; k < NM_COUNT; k++) {
		nm_way_off(), nm_way_on(k, nm_tworld);
		way_ok = way_ok && nm_way_w == (k == NM_LABYRINTH || k == NM_BLACKFOREST ? 40 : 0);
	}
	nm_way_on(NM_LABYRINTH, nm_tworld);
	way_ok = way_ok && nm_way_w;
	gs_ready = gs_rules_ready = 0, gs_loaded = GS_M_ORIG, gs_at_setup(); /* a saved game, the recovery from out of sync, any match */
	gs_loaded = s_gl, gs_ready = s_gr, gs_rules_ready = s_grr, nm_may = 1;
	check(way_ok && !nm_way_w, "newmaps: the game's search for a way is helped in Mesa Labyrinth and Black Forest, and is the game's own in every other match");
	nm_way_on(NM_LABYRINTH, nm_tworld);
	int way_bad = 0, way_n = 0;
	static const int goals[7][2] = {{1, 1}, {38, 38}, {20, 3}, {12, 20} /* in a wall */, {0, 39}, {25, 27}, {3, 26} /* beside the building in the gap */};
	for (int r = 0; r < 4; r++) { /* the second time out of what is kept; then a building closes a gap, and is gone again */
		if (r > 1)
			nm_way_tiles(40, r == 2 ? 16 : 0);
		nm_way_begin(0, 0, 768, 768);
		for (int k = 0; k < 7; k++)
			way_bad += nm_way_differs(goals[k][0], goals[k][1]), way_n++;
	}
	int way_was = nm_way_from(768, 768, 38 * 768, 38 * 768), way_shut;
	nm_way_tiles(40, 16);
	way_ok = nm_way_from(768, 768, 38 * 768, 38 * 768) == way_was; /* while a search runs nothing changes */
	way_shut = nm_way_begin(768, 768, 38 * 768, 38 * 768);
	way_ok = way_ok && way_shut > way_was + 100000 * 16 && way_shut < way_was + 110000 * 16 && nm_way_begin(768, 768, 38 * 768, 38 * 768) == way_shut;
	nm_way_tiles(40, 0), nm_tsize(39); /* another map than the one that was made is not looked at */
	way_ok = way_ok && nm_way_begin(768, 768, 38 * 768, 38 * 768) == way_shut;
	nm_tsize(40);
	way_ok = way_ok && nm_way_begin(768, 768, 38 * 768, 38 * 768) == way_was;
	nm_way_tiles(40, 16), nm_way_begin(0, 0, 768, 768);
	for (int k = 0; k < 3 * NM_WAYS; k++) /* more goals than are kept: the old ones are worked out again, and come out the same */
		nm_way_from(0, 0, k % 40 * 768, k / 40 * 768);
	way_bad += nm_way_differs(38, 38) + (nm_way_from(-5000, 90 * 768, 38 * 768, 38 * 768) != nm_way_from(0, 39 * 768, 38 * 768, 38 * 768));
	for (int g = 0; g < 1600; g += 53) { /* the quick one is right wherever it has a number, and says so when it cannot do it */
		static int quick[1600], full[1600];
		int could = nm_way_flood(quick, g), seen = 0;
		nm_way_fill(full, g);
		for (int i = 0; i < 1600 && could; i++)
			way_bad += quick[i] != NM_WAY_NOT && quick[i] != full[i], seen += quick[i] != NM_WAY_NOT;
		way_n += could && seen > 500;
		for (int i = 0; i < 1600; i++)
			way_bad += full[i] == NM_WAY_NOT;
	}
	way_shut = nm_way_begin(39 * 768, 0, 12 * 768, 20 * 768); /* the largest number there is stays below what the game's 60 times it can hold */
	check(!way_bad && way_ok && way_n > 28 + 20 && way_shut > 0 && 20LL * 100000 * 16 * 60 + 150000 * 64 / 5 * 60 < 0x7fffffff,
	      "newmaps: what the way from every tile to the goal costs, against another way of working it out, as buildings come and go");
	check(nm_way_stubs_ok(), "newmaps: the four places in the game's search get it with the registers and the stack as they were, and the game's own length over finer squares and on other maps");
	nm_way_off(), nm_w = s_w, nm_h = s_h, nm_tsize(s_tw), nm_approx = s_approx;
	nm_now = -1;

	/* 4. the lobby: a row each, a pick by name, the seed, what not everyone having IRoN changes */
	char path[MAX_PATH], ini[MAX_PATH];
	DWORD pn = GetTempPathA(MAX_PATH - 40, path);
	(void)pn;
	wsprintfA(ini, "%sronfix-newmaps-%lu.ini", path, GetTickCount());
	DeleteFileA(ini);
	lf_add_fn save_add = lf_add;
	const DWORD *save_col = lf_colors;
	void **save_ns = lf_netsys_global;
	int save_every = nm_everyone, save_solo = gs_solo, save_rr = gs_rules_ready;
	lf_add = ml_fake_add, lf_colors = lf_fcol, ml_clear = ml_fake_clear, ml_find = ml_fake_find;
	zero(ml_fns, sizeof ml_fns), zero(ml_fconn, sizeof ml_fconn), zero(ml_fst, sizeof ml_fst);
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;
	ml_fns_ptr = ml_fns, lf_netsys_global = (void **)&ml_fns_ptr;
	ml_setup_pp = &ml_fsetup_ptr, ml_conn_pp = &ml_fconn_ptr, ml_settings_pp = &ml_fst_ptr;
	ml_fconn_ptr = ml_fconn, ml_fst_ptr = ml_fst;
	lstrcpynA(ml_ini, ini, MAX_PATH);
	ml_ok = 1, ml_pool_on = 0, ml_one = 0, ml_last_seed = 0, ml_list = ML_BIT(6) | ML_BIT(ML_NEW + NM_TWINLAKES) | ML_BIT(ML_NEW + NM_ELDORADO);
	nm_everyone = 1;
	ml_texts();
	ml_tsetup(0, 0, 0, 7);
	ml_tick(ml_fns);
	check(*(int *)(ml_tstyle.c + 0x274) == 23 + 1 + NM_OFFERED && lf_entry(ml_tstyle.c, ML_ONE + NM_SCARCITY) && ml_wstarts(ml_ttext(&ml_tstyle, ML_ONE), "#ICON103Great Divide (IRoN)") &&
	          ml_wstarts(ml_ttext(&ml_tstyle, ML_ONE + NM_ELDORADO), "#ICON95El Dorado (IRoN)") && ml_tindex(&ml_tstyle, lf_entry(ml_tstyle.c, ML_ROW)) == 6 &&
	          ml_tindex(&ml_tstyle, lf_entry(ml_tstyle.c, ML_ONE)) == 24,
	      "newmaps: a row for each map at the end of the Map Style list");
	unsigned char *row = lf_entry(ml_tstyle.c, ML_ONE + NM_FJORDS);
	int val = ML_ONE + NM_FJORDS, open = 0;
	cap_clear();
	int r = ml_cmd(ML_STYLE_CONTROL, &val);
	check(r == 0 && val == ML_SECRET && ml_one == 1 + NM_FJORDS && !ml_pool_on && lf_entry(ml_tstyle.c, ML_SECRET) == row && lf_entry(ml_tstyle.c, ML_AWAY) &&
	          GetPrivateProfileIntA("maps", "One", 0, ini) == ML_NEW + NM_FJORDS && count_of("MAPS IRoN's map Fjords chosen") == 1,
	      "newmaps: a map picked by name: the game gets Secret Random, the row stands for it, the choice saved");
	ml_tick(ml_fns);
	seed = ml_conn_seed();
	check(nm_decode(seed, &open) == NM_FJORDS && open == 1 && ml_roll(seed, 0, 0) == nm_base[NM_FJORDS] && count_of("MAPS the room's seed set for Fjords") == 1,
	      "newmaps: the room's seed names the map");
	ml_tick(ml_fns);
	check(ml_conn_seed() == seed, "newmaps: and stays");
	nm_everyone = 0;
	ml_tick(ml_fns);
	check(ml_conn_seed() != seed && nm_decode(ml_conn_seed(), 0) < 0 && ml_roll(ml_conn_seed(), 0, 0) == nm_base[NM_FJORDS] &&
	          count_of("its stand-in: not every player has IRoN's maps") == 1,
	      "newmaps: a player without IRoN's maps joins: a plain seed that rolls the stand-in");
	nm_everyone = 1;
	ml_tick(ml_fns);
	check(nm_decode(ml_conn_seed(), &open) == NM_FJORDS && open == 1, "newmaps: he leaves: the map again");
	val = ML_ONE + NM_RING;
	ml_cmd(ML_STYLE_CONTROL, &val);
	ml_tick(ml_fns);
	check(lf_entry(ml_tstyle.c, ML_ONE + NM_FJORDS) == row && nm_decode(ml_conn_seed(), &open) == NM_RING && open == 1, "newmaps: another one picked: the rows and the seed follow");
	val = ML_AWAY; /* the game's own Secret Random again */
	ml_cmd(ML_STYLE_CONTROL, &val);
	ml_tick(ml_fns);
	unsigned plain = ml_conn_seed();
	ml_tick(ml_fns);
	check(!ml_one && val == ML_SECRET && plain && nm_decode(plain, 0) < 0 && ml_conn_seed() == plain,
	      "newmaps: plain Secret Random after one of IRoN's maps: a seed that names none, kept");
	/* the list on another style while an earlier room's choice is still noted: the game's own Secret Random stays that */
	ml_one = 1 + NM_RING, *(int *)(ml_tstyle.c + 0x568) = 6;
	ml_tick(ml_fns);
	val = ML_SECRET;
	r = ml_cmd(ML_STYLE_CONTROL, &val);
	*(int *)(ml_tstyle.c + 0x568) = ML_SECRET;
	ml_tick(ml_fns);
	check(!r && val == ML_SECRET && !ml_one && nm_decode(ml_conn_seed(), 0) < 0, "newmaps: Secret Random picked with an old choice still noted: that choice is dropped");
	val = ML_ONE + NM_RING;
	ml_cmd(ML_STYLE_CONTROL, &val);
	ml_tick(ml_fns);
	val = ML_SECRET; /* its own row picked once more */
	ml_cmd(ML_STYLE_CONTROL, &val);
	check(ml_one == 1 + NM_RING && nm_decode(ml_conn_seed(), 0) == NM_RING, "newmaps: the row of the map picked again keeps it");
	ml_set full = ml_list;
	val = ML_ROW, ml_list = 0; /* the Map Pool with nothing ticked */
	ml_cmd(ML_STYLE_CONTROL, &val);
	ml_tick(ml_fns);
	check(ml_pool_on && nm_decode(ml_conn_seed(), 0) < 0, "newmaps: Map Pool without a map ticked: the seed of the map before is replaced");
	ml_list = full;
	val = ML_ROW;
	ml_cmd(ML_STYLE_CONTROL, &val);
	ml_tick(ml_fns);
	int c6 = 0, cl = 0, cu = 0, co = 0;
	for (int i = 0; i < 90; i++) {
		unsigned s = ml_choose(0, 0, 1);
		int k = nm_decode(s, &open);
		if (k >= 0 && open)
			co++;
		k == NM_TWINLAKES ? cl++ : k == NM_ELDORADO ? cu++ : ml_roll(s, 0, 0) == 6 ? c6++ : co++;
	}
	check(ml_pool_on && !ml_one && c6 > 12 && cl > 12 && cu > 12 && !co, "newmaps: in the Map Pool each ticked map is as likely, and the seed does not tell the lobby");
	bad = 0;
	for (int i = 0; i < 60; i++) {
		unsigned s = ml_choose(0, 0, 0);
		int m = ml_roll(s, 0, 0);
		bad += nm_decode(s, 0) >= 0 || (m != 6 && m != nm_base[NM_TWINLAKES] && m != nm_base[NM_ELDORADO]);
	}
	check(!bad, "newmaps: not everyone has them: the ticked maps of the game and the stand-ins");
	check(ml_wstarts(ml_sum_text, "Old World, Twin Lakes, El Dorado") && ml_wstarts(ml_ttext(&ml_tpool, ML_MAP + ML_NEW + NM_TWINLAKES), "[x] Twin Lakes"),
	      "newmaps: the Pool lists them");
	/* a game alone: when IRoN's rules are used alone */
	ml_tsetup(2, 0, 0, 7);
	ml_pool_on = 0, ml_one = 1 + NM_DUELS, gs_solo = 1, gs_rules_ready = 1, nm_everyone = 0;
	ml_tick(ml_fns);
	check(nm_decode(*(unsigned *)(ml_fst + 0x10), &open) == NM_DUELS, "newmaps: a game alone: the game's seed names the map");
	gs_solo = 0;
	ml_tick(ml_fns);
	check(nm_decode(*(unsigned *)(ml_fst + 0x10), &open) < 0 && ml_roll(*(unsigned *)(ml_fst + 0x10), 0, 0) == nm_base[NM_DUELS], "newmaps: alone with the original rules: the stand-in");
	/* another player's room: his choice by name shown, out of his pool never */
	ml_tsetup(0, 0, 0, 7);
	ml_one = 0, nm_everyone = 1;
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x6;
	*(unsigned *)(ml_fconn + ML_CONN_SEED) = nm_seed(NM_LANES, 1, 0, 0);
	ml_tick(ml_fns);
	check(ml_wstarts(ml_ttext(&ml_tstyle, ML_SECRET), "#ICON101Three Lanes (IRoN)"), "newmaps: in another player's room the map he chose by name is shown");
	*(unsigned *)(ml_fconn + ML_CONN_SEED) = nm_seed(NM_LANES, 0, 0, 0);
	ml_tick(ml_fns);
	check(!ml_wstarts(ml_ttext(&ml_tstyle, ML_SECRET), "#ICON101Three Lanes") && ml_wstarts(ml_ttext(&ml_tstyle, ML_ONE + NM_LANES), "#ICON101Three Lanes"), "newmaps: one out of his Map Pool is not");
	val = ML_ONE + 2;
	check(ml_cmd(ML_STYLE_CONTROL, &val) == 1, "newmaps: a pick of ours in another player's room never reaches the game");
	/* a preset holds a map chosen by name */
	static struct pr_preset pre;
	zero(&pre, sizeof pre);
	pre.pool = 2, pre.maps = ML_BIT(ML_NEW + NM_RING);
	int one = pr_one(&pre);
	pre.maps |= 1u << 6;
	check(one == 1 + NM_RING && !pr_one(&pre), "newmaps: a preset with a map of IRoN's chosen by name");
	/* the ini */
	char inibuf[60];
	WritePrivateProfileStringA("maps", "One", "31", ini);
	WritePrivateProfileStringA("maps", "Pool", "0", ini);
	WritePrivateProfileStringA("maps", "List", "6,25,34,36,37,99", ini);
	WritePrivateProfileStringA("maps", "Set", 0, ini); /* a file of the 2.4 test versions, where the numbers meant other maps */
	ml_load(ini);
	int old1 = !ml_one && ml_list == ML_BIT(6) && GetPrivateProfileIntA("maps", "One", 7, ini) == 0 && GetPrivateProfileIntA("maps", "Set", 0, ini) == ML_SET;
	GetPrivateProfileStringA("maps", "List", "", inibuf, sizeof inibuf, ini);
	check(old1 && !lstrcmpA(inibuf, "6"), "newmaps: a map chosen in a test version of 2.4 is forgotten, the game's own stay ticked");
	WritePrivateProfileStringA("maps", "One", "31", ini);
	WritePrivateProfileStringA("maps", "List", "6,25,34,36,37,99", ini);
	ml_load(ini);
	int ok = ml_one == 1 + 31 - ML_NEW && ml_list == (ML_BIT(6) | ML_BIT(25) | ML_BIT(36) | ML_BIT(37)); /* 34, Isthmus, is no longer offered */
	WritePrivateProfileStringA("maps", "One", "31", ini);
	nm_ready = 0;
	ml_load(ini);
	check(ok && !ml_one && ml_list == 1u << 6, "newmaps: the choice read back; none of them when this PC cannot make them");

	lf_add = save_add, lf_colors = save_col, lf_netsys_global = save_ns;
	ml_ok = 0, ml_list = 0, ml_pool_on = ml_one = 0, ml_ini[0] = 0, ml_clear = 0, ml_find = 0;
	ml_setup_pp = ml_conn_pp = ml_settings_pp = 0, ml_last_setup = ml_pool = 0, ml_row_combo = 0;
	nm_everyone = save_every, gs_solo = save_solo, gs_rules_ready = save_rr;
	lstrcpynW(nm_file[NM_LONGLAND], s_file, MAX_PATH);
	nm_ready = s_ready, nm_may = s_may, gs_loaded = s_loaded, nm_cf_next = s_next, nm_made = -1;
	/* a version without the maps: off whatever ronfix.ini says (the 2.4-test wrote New=1 into some), and nothing said to the others */
	if (!NM_SHIPPED) {
		char ini[MAX_PATH];
		int was = nm_ready, rules = gs_rules_ready;
		GetTempPathA(MAX_PATH - 20, ini), lstrcatA(ini, "ronfix-nmoff.ini");
		WritePrivateProfileStringA("maps", "New", "1", ini);
		nm_ready = 0, nm_install(ini, 1);
		gs_rules_ready = 1, gs_tag();
		int said = 0;
		for (const char *c = lt_val; *c; c++)
			said += c[0] == ':' && c[1] == 'm';
		check(!nm_ready && !said && !(ml_listable() & ~ML_ROLLABLE), "newmaps: not in this version: off even with New=1, no m in what the others are told, none in the Map Pool");
		DeleteFileA(ini);
		nm_ready = was, gs_rules_ready = rules;
	}
	DeleteFileA(ini);
}
