/* The land and water of IRoN's own maps (newmaps.c), as pure integer code: no game calls, no floats, no CRT, so the
 * same inputs give the same map on every PC, and tools/maps/maplab.c can make and check thousands of them offline.
 * A layout gives, per tile, land (1) or water (0), and one start point per player; some also ridges (mountains on given
 * spots, the gaps between them closed with woods) and ground to keep free (passes, causeways, fords). Everything after
 * that (coast, other mountains, forests, resources, fish) is the game's own shared code, driven by the map's style file
 * (reverse/map-features.md section 3 and reverse/new-maps.md).
 *
 * Units: a tile is 16 units; angles go 0..1023 around the circle. Every layout is tried with a new sub-seed until it
 * passes nm_check (starts on enough land, far enough apart, fair shares, land connected where the map promises it);
 * after NM_TRIES the plain land map is used, so a load can never hang. */
#ifndef NEWMAP_LAYOUT_H
#define NEWMAP_LAYOUT_H

/* land maps first (the user, 2026-12-21: "land maps are more in fashion than water maps"). The set of 2026-12-23: seven of the
 * first sixteen, which looked like others, are out, five new ones in (the user's choice; none of them was in a release).
 * From the first release on: new ones at the end, never in between (seeds, presets, the ini) */
enum { NM_DIVIDE, NM_ONEPASS, NM_TWINLAKES, NM_LANES, NM_DUELS, NM_RUSH, NM_SCARCITY, NM_ELDORADO, NM_ROCKFJORDS, NM_LONGLAND, NM_WESTSEA, NM_ISTHMUS,
	NM_FJORDS, NM_RING, NM_COUNT };
#define NM_MAX 128  /* the game's largest map is 100 x 100 tiles */
#define NM_TRIES 60
#define NM_STRICT 40 /* from this one on without comparing the shares of land */
#define NM_CROWD 50  /* and from this one on the starts may be closer still: seven against one in a corner */
#define NM_U 16
#define NM_PEAKS 640
#define NM_WALL 1 /* marks: a ridge, nobody walks there */
#define NM_KEEP 2 /* no mountain, wood or rock may block this */
#define NM_ASIS 4 /* ground */
#define NM_FIX(e) ((e) >> 12) /* a product with nm_sin / nm_cos back to units */

struct nm_in {
	int w, h, players;  /* tiles; 1..8 start points */
	int team[8];        /* per start point asked for (in the game's player order): its team, or -1 - k when alone */
	unsigned seed;
};
struct nm_out {
	unsigned char land[NM_MAX * NM_MAX]; /* y * w + x: 1 land, 0 water */
	unsigned char mark[NM_MAX * NM_MAX]; /* NM_WALL, NM_KEEP */
	int peaks, px[NM_PEAKS], py[NM_PEAKS], size[NM_PEAKS]; /* the ridges' mountains: tile, 1 small .. 3 large */
	unsigned char ground[NM_MAX * NM_MAX]; /* the look of the land: 0..3 = the climate's four grounds (green to bare; on the snowy one grass to snow), NM_ASIS = the game's choice */
	int n, x[8], y[8];
	int by_player;  /* 1: start point k belongs to player k of nm_in; 0: dealt around the circle by the game */
	int sea;        /* the AI's sea value (the style file's SEA_MAP): 0 land .. 3 islands */
	int tries;      /* attempts used; NM_TRIES = gave up, a plain land map */
	int joined;     /* all starts on one land mass */
	int parties;    /* teams and players without one */
};

/* ---- numbers */
static unsigned nm_s; /* the layout's own generator (splitmix32): the game's is not touched */
static unsigned nm_u32(void)
{
	unsigned z = (nm_s += 0x9E3779B9u);
	z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
	z = (z ^ (z >> 13)) * 0xC2B2AE35u;
	return z ^ (z >> 16);
}
static int nm_rnd(int lo, int hi) { return hi <= lo ? lo : lo + (int)((nm_u32() >> 8) % (unsigned)(hi - lo + 1)); }

/* sin of 0..1023, times 4096: a quarter wave of 65 values, interpolated */
static const short nm_quarter[65] = {
	0, 101, 201, 301, 401, 501, 601, 700, 799, 897, 995, 1092, 1189, 1285, 1380, 1474, 1567, 1660, 1751, 1842, 1931, 2019,
	2106, 2191, 2276, 2359, 2440, 2520, 2598, 2675, 2751, 2824, 2896, 2967, 3035, 3102, 3166, 3229, 3290, 3349, 3406, 3461,
	3513, 3564, 3612, 3659, 3703, 3745, 3784, 3822, 3857, 3889, 3920, 3948, 3973, 3996, 4017, 4036, 4052, 4065, 4076, 4085,
	4091, 4095, 4096};
static int nm_sin(int a)
{
	a &= 1023;
	int neg = a >= 512, b = a & 511, k, f, v;
	if (b > 256)
		b = 512 - b;
	k = b >> 2, f = b & 3;
	v = k >= 64 ? 4096 : nm_quarter[k] + (nm_quarter[k + 1] - nm_quarter[k]) * f / 4;
	return neg ? -v : v;
}
static int nm_cos(int a) { return nm_sin(a + 256); }
static int nm_isqrt(int v)
{
	int r = 0, b = 1 << 30;
	if (v <= 0)
		return 0;
	while (b > v)
		b >>= 2;
	for (; b; b >>= 2) {
		if (v >= r + b)
			v -= r + b, r = (r >> 1) + b;
		else
			r >>= 1;
	}
	return r;
}
static int nm_dist(int dx, int dy) { return nm_isqrt(dx * dx + dy * dy); }
static int nm_min(int a, int b) { return a < b ? a : b; }
static int nm_maxi(int a, int b) { return a > b ? a : b; }
static int nm_abs(int a) { return a < 0 ? -a : a; }
static int nm_clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* value noise, -1024..1024, smooth, one lattice cell = `cell` tiles; x and y in units */
static int nm_lat(unsigned salt, int x, int y)
{
	unsigned h = salt ^ (unsigned)x * 0x27D4EB2Du ^ (unsigned)y * 0x165667B1u;
	h = (h ^ (h >> 15)) * 0x85EBCA6Bu;
	h = (h ^ (h >> 13)) * 0xC2B2AE35u;
	return (int)((h ^ (h >> 16)) & 2047) - 1024;
}
static int nm_noise1(unsigned salt, int x, int y, int cell)
{
	int c = cell * NM_U, ix, iy, fx, fy, a, b;
	x += 1 << 14, y += 1 << 14; /* never negative */
	ix = x / c, iy = y / c;
	fx = (x - ix * c) * 1024 / c, fy = (y - iy * c) * 1024 / c;
	fx = (fx * fx >> 10) * (3072 - 2 * fx) >> 10;
	fy = (fy * fy >> 10) * (3072 - 2 * fy) >> 10;
	a = nm_lat(salt, ix, iy), b = nm_lat(salt, ix + 1, iy);
	a += (b - a) * fx >> 10;
	b = nm_lat(salt, ix, iy + 1);
	b += (nm_lat(salt, ix + 1, iy + 1) - b) * fx >> 10;
	return a + ((b - a) * fy >> 10);
}
static int nm_noise(unsigned salt, int x, int y, int cell) /* three octaves, about -1024..1024 */
{
	return (nm_noise1(salt, x, y, cell) * 4 + nm_noise1(salt + 101, x, y, nm_maxi(cell / 2, 2)) * 2 +
	        nm_noise1(salt + 202, x, y, nm_maxi(cell / 4, 1))) / 7;
}

/* ---- the canvas */
static struct nm_out *nm_o;
static int nm_w, nm_h, nm_half, nm_cx, nm_cy; /* tiles; half the smaller side and the centre in units */
static unsigned nm_salt;
static int nm_in_map(int x, int y) { return x >= 0 && y >= 0 && x < nm_w && y < nm_h; }
static int nm_at(int x, int y) { return nm_in_map(x, y) ? nm_o->land[y * nm_w + x] : 0; }
static void nm_fill(int v)
{
	volatile unsigned char *p = nm_o->land; /* volatile: no memset (no CRT) */
	for (int i = 0; i < nm_w * nm_h; i++)
		p[i] = (unsigned char)v;
	p = nm_o->mark;
	for (int i = 0; i < nm_w * nm_h; i++)
		p[i] = 0;
	p = nm_o->ground;
	for (int i = 0; i < nm_w * nm_h; i++)
		p[i] = NM_ASIS;
	nm_o->peaks = 0;
}
/* a blot of land or water: round, its edge moved in and out by up to `rough` units */
static void nm_disc(int ux, int uy, int r, int v, int rough)
{
	int x0 = (ux - r - rough) / NM_U - 1, x1 = (ux + r + rough) / NM_U + 1;
	int y0 = (uy - r - rough) / NM_U - 1, y1 = (uy + r + rough) / NM_U + 1;
	for (int y = nm_maxi(y0, 0); y <= y1 && y < nm_h; y++)
		for (int x = nm_maxi(x0, 0); x <= x1 && x < nm_w; x++) {
			int px = x * NM_U + 8, py = y * NM_U + 8, lim = r;
			if (rough)
				lim += nm_noise(nm_salt + 7, px, py, 5) * rough / 700;
			if (lim > 0 && nm_dist(px - ux, py - uy) <= lim)
				nm_o->land[y * nm_w + x] = (unsigned char)v;
		}
}
/* marks in a round spot: set `on`, clear `off` */
static void nm_mark(int ux, int uy, int r, int on, int off)
{
	for (int y = nm_maxi((uy - r) / NM_U - 1, 0); y <= (uy + r) / NM_U + 1 && y < nm_h; y++)
		for (int x = nm_maxi((ux - r) / NM_U - 1, 0); x <= (ux + r) / NM_U + 1 && x < nm_w; x++)
			if (nm_dist(x * NM_U + 8 - ux, y * NM_U + 8 - uy) <= r)
				nm_o->mark[y * nm_w + x] = (unsigned char)((nm_o->mark[y * nm_w + x] & ~off) | on);
}
static void nm_peak(int ux, int uy, int size)
{
	int k = nm_o->peaks;
	if (k >= NM_PEAKS || ux < 0 || uy < 0 || ux >= nm_w * NM_U || uy >= nm_h * NM_U)
		return;
	nm_o->px[k] = ux / NM_U, nm_o->py[k] = uy / NM_U, nm_o->size[k] = size;
	nm_o->peaks = k + 1;
}
#define NM_PASS 46 /* half the width of a pass: about 6 tiles to walk through */
static void nm_polar(int a, int r, int *ux, int *uy)
{
	*ux = nm_cx + (nm_cos(a) * r >> 12);
	*uy = nm_cy - (nm_sin(a) * r >> 12);
}
static void nm_start(int ux, int uy)
{
	int m = 4, k = nm_o->n;
	if (k >= 8)
		return;
	nm_o->x[k] = nm_clamp(ux / NM_U, m, nm_w - 1 - m);
	nm_o->y[k] = nm_clamp(uy / NM_U, m, nm_h - 1 - m);
	nm_o->n = k + 1;
}

/* ---- what the game does to the coast right after a layout (0x0069C250, 0x0069C470, 0x006947A0), so the checks see
 * the land the players will get: land tiles that only touch at a corner become water, water with 6 or more land
 * neighbours becomes land, and land with nothing but coast and water around it becomes water */
static const signed char nm_dx[8] = {0, 1, 1, 1, 0, -1, -1, -1}, nm_dy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
static unsigned char nm_c[NM_MAX * NM_MAX];
static int nm_coast(int x, int y) /* land beside water */
{
	if (!nm_at(x, y))
		return 0;
	for (int d = 0; d < 8; d++)
		if (nm_in_map(x + nm_dx[d], y + nm_dy[d]) && !nm_at(x + nm_dx[d], y + nm_dy[d]))
			return 1;
	return 0;
}
static void nm_game_coast(void)
{
	int again = 1;
	for (int x = 0; x < nm_w; x++)
		for (int y = 0; y < nm_h; y++) {
			if (!nm_at(x, y))
				continue;
			for (int d = 1; d < 8; d += 2) /* the diagonals */
				if (nm_at(x + nm_dx[d], y + nm_dy[d]) && nm_in_map(x + nm_dx[d], y) && nm_in_map(x, y + nm_dy[d]) &&
				    !nm_at(x + nm_dx[d], y) && !nm_at(x, y + nm_dy[d])) {
					nm_o->land[y * nm_w + x] = 0;
					break;
				}
		}
	for (int guard = 0; again && guard < 64; guard++) {
		again = 0;
		for (int y = 1; y < nm_h - 1; y++)
			for (int x = 1; x < nm_w - 1; x++) {
				int n = 0;
				if (nm_at(x, y))
					continue;
				for (int d = 0; d < 8; d++)
					n += nm_at(x + nm_dx[d], y + nm_dy[d]);
				if (n > 5)
					nm_o->land[y * nm_w + x] = 1, again = 1;
			}
	}
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++)
			nm_c[y * nm_w + x] = (unsigned char)(nm_at(x, y) ? nm_coast(x, y) ? 2 : 1 : 0);
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int inner = 0;
			if (nm_c[y * nm_w + x] != 2)
				continue;
			for (int d = 0; d < 8 && !inner; d++)
				inner = nm_in_map(x + nm_dx[d], y + nm_dy[d]) && nm_c[(y + nm_dy[d]) * nm_w + x + nm_dx[d]] == 1;
			if (!inner)
				nm_o->land[y * nm_w + x] = 0;
		}
}

/* ---- land masses and waters: nm_lab = the number of each tile's area (0 = none), by land or water, sides only for
 * land (how armies walk), corners too for water */
static unsigned short nm_lab[NM_MAX * NM_MAX];
static short nm_qx[NM_MAX * NM_MAX], nm_qy[NM_MAX * NM_MAX];
#define NM_AREAS 512
static int nm_size[NM_AREAS], nm_kind[NM_AREAS];
static int nm_walls; /* the areas as armies see them: a ridge is no land */
static int nm_free(int x, int y) { return nm_at(x, y) && !(nm_walls && (nm_o->mark[y * nm_w + x] & NM_WALL)); }
static int nm_areas(void)
{
	int k = 0;
	for (int i = 0; i < nm_w * nm_h; i++)
		((volatile unsigned short *)nm_lab)[i] = 0;
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int v = nm_free(x, y), qh = 0, qt = 0;
			if (nm_lab[y * nm_w + x] || k >= NM_AREAS - 1)
				continue;
			k++;
			nm_kind[k] = v, nm_size[k] = 0;
			nm_lab[y * nm_w + x] = (unsigned short)k;
			nm_qx[qt] = (short)x, nm_qy[qt++] = (short)y;
			while (qh < qt) {
				int cx = nm_qx[qh], cy = nm_qy[qh++];
				nm_size[k]++;
				for (int d = 0; d < 8; d += v ? 2 : 1) {
					int nx = cx + nm_dx[d], ny = cy + nm_dy[d];
					if (nm_in_map(nx, ny) && nm_free(nx, ny) == v && !nm_lab[ny * nm_w + nx]) {
						nm_lab[ny * nm_w + nx] = (unsigned short)k;
						nm_qx[qt] = (short)nx, nm_qy[qt++] = (short)ny;
					}
				}
			}
		}
	return k;
}
/* specks go: land masses under `land` tiles (never one with a start), waters under `water` tiles */
static void nm_despeck(int land, int water)
{
	int k = nm_areas();
	unsigned char keep[NM_AREAS];
	for (int i = 0; i <= k; i++)
		((volatile unsigned char *)keep)[i] = 0;
	for (int s = 0; s < nm_o->n; s++)
		keep[nm_lab[nm_o->y[s] * nm_w + nm_o->x[s]]] = 1;
	for (int i = 0; i < nm_w * nm_h; i++) {
		int a = nm_lab[i];
		if (!keep[a] && nm_size[a] < (nm_kind[a] ? land : water))
			nm_o->land[i] ^= 1;
	}
}

/* how far every tile of `in` is from the next one that is not in it */
static unsigned char nm_deep[NM_MAX * NM_MAX];
static int nm_deep_at(int x, int y) { return nm_in_map(x, y) ? nm_deep[y * nm_w + x] : 0; }
static void nm_depth(const unsigned char *in)
{
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int d = nm_min(nm_min(nm_deep_at(x - 1, y), nm_deep_at(x - 1, y - 1)), nm_min(nm_deep_at(x, y - 1), nm_deep_at(x + 1, y - 1)));
			nm_deep[y * nm_w + x] = (unsigned char)(in[y * nm_w + x] ? nm_min(d + 1, 200) : 0);
		}
	for (int y = nm_h - 1; y >= 0; y--)
		for (int x = nm_w - 1; x >= 0; x--) {
			int d = nm_min(nm_min(nm_deep_at(x + 1, y), nm_deep_at(x + 1, y + 1)), nm_min(nm_deep_at(x, y + 1), nm_deep_at(x - 1, y + 1)));
			if (d + 1 < nm_deep[y * nm_w + x])
				nm_deep[y * nm_w + x] = (unsigned char)(d + 1);
		}
}

/* ---- fair and playable? */
static int nm_radius(void) /* the land a start needs around it, in units: the first city, its farms and woods */
{
	return nm_clamp(nm_half / 5, 5 * NM_U, 9 * NM_U);
}
static int nm_level; /* the starts of a map without two sides are moved until they share the land evenly, too (nm_even) */
static int nm_side_of[8], nm_two; /* nm_two: the map has two sides; the share of land is compared within each, and between them */
static int nm_lean; /* how far the border between the sides moves towards side 1 in the next attempt, in units: what the last one showed */
static unsigned char nm_zone[NM_MAX * NM_MAX]; /* where nm_spread puts starts: 1 / 2 = the home land of a side, 0 = nobody's */
static int nm_mates; /* only team mates (or one side's players) are near each other: they may be a little closer (nm_spread) */
static int nm_gap(int n, int loose) /* the least distance between two starts, in tiles */
{
	int gap = nm_half * 2 / NM_U, first = 0; /* tiles across */
	if (nm_two && n) { /* a side has its own part of the map: as many starts as if both sides had as many as the larger one */
		for (int s = 0; s < n; s++)
			first += !nm_side_of[s];
		n = 2 * nm_maxi(first, n - first);
	}
	gap = n <= 1 ? 0 : n <= 2 ? gap * 45 / 100 : n <= 4 ? gap * 32 / 100 : n <= 6 ? gap * 24 / 100 : gap * 18 / 100;
	if (nm_mates)
		gap = gap * 85 / 100;
	return loose ? gap * (loose > 1 ? 52 : 70) / 100 : gap;
}
/* two sides: the land each side walks to first (ridges and water in its way). nm_own: 1 / 2, 0 = both at the same time, or nobody */
static unsigned char nm_own[NM_MAX * NM_MAX], nm_on[NM_MAX * NM_MAX];
static int nm_far[2][NM_MAX * NM_MAX], nm_todo[NM_MAX * NM_MAX + 1];
static int nm_open(int x, int y) { return nm_at(x, y) && !(nm_o->mark[y * nm_w + x] & NM_WALL); }
static void nm_reach(void)
{
	int all = nm_w * nm_h;
	for (int d = 0; d < 2; d++) {
		int *step = nm_far[d], h = 0, t = 0;
		for (int i = 0; i < all; i++)
			step[i] = 1 << 28, ((volatile unsigned char *)nm_on)[i] = 0;
		for (int s = 0; s < nm_o->n; s++)
			if (nm_side_of[s] == d) {
				int i = nm_o->y[s] * nm_w + nm_o->x[s];
				if (step[i])
					step[i] = 0, nm_on[i] = 1, nm_todo[t++] = i;
			}
		while (h != t) { /* a ring: no tile is in it twice */
			int i = nm_todo[h], x = i % nm_w, y = i / nm_w;
			h = h == all ? 0 : h + 1;
			nm_on[i] = 0;
			for (int k = 0; k < 8; k++) {
				int X = x + nm_dx[k], Y = y + nm_dy[k], j = Y * nm_w + X, c = step[i] + (k & 1 ? 7 : 5);
				if (!nm_open(X, Y) || c >= step[j] || ((k & 1) && (!nm_open(X, y) || !nm_open(x, Y))))
					continue;
				step[j] = c;
				if (!nm_on[j])
					nm_on[j] = 1, nm_todo[t] = j, t = t == all ? 0 : t + 1;
			}
		}
	}
	for (int i = 0; i < all; i++)
		nm_own[i] = (unsigned char)(nm_far[0][i] < nm_far[1][i] ? 1 : nm_far[1][i] < nm_far[0][i] ? 2 : 0);
}
/* the shares of side d's players in cnt tiles (nm_qx, nm_qy): the land nearest to each. -> how uneven (the sum of the squares) */
static int nm_shares(int d, int cnt, int *share)
{
	int who[8], m = 0, sum = 0;
	for (int s = 0; s < nm_o->n; s++)
		if (nm_side_of[s] == d)
			who[m++] = s, ((volatile int *)share)[s] = 0;
	for (int i = 0; i < cnt; i++) {
		int best = 1 << 30, b = 0;
		for (int k = 0; k < m; k++) {
			int X = nm_qx[i] - nm_o->x[who[k]], Y = nm_qy[i] - nm_o->y[who[k]], a = X * X + Y * Y;
			if (a < best)
				best = a, b = who[k];
		}
		share[b]++;
	}
	for (int k = 0; k < m; k++)
		sum += share[who[k]] * share[who[k]];
	return sum;
}
/* two sides: where the land of a side is shared unevenly among its players, their starts move a little until it is not */
static void nm_even(void)
{
	static unsigned char open[NM_MAX * NM_MAX];
	int gap = nm_gap(nm_o->n, 0) * (!nm_level ? 100 : nm_o->n == 5 || nm_o->n == 6 ? 112 : 130) / 100, ox[8], oy[8], foe[8]; /* without sides the next one may be an enemy */
	for (int s = 0; s < nm_o->n; s++) {
		((volatile int *)ox)[s] = nm_o->x[s], ((volatile int *)oy)[s] = nm_o->y[s], foe[s] = 1 << 28;
		for (int t = 0; t < nm_o->n; t++)
			if (nm_side_of[t] != nm_side_of[s])
				foe[s] = nm_min(foe[s], nm_dist(nm_o->x[s] - nm_o->x[t], nm_o->y[s] - nm_o->y[t]));
	}
	for (int i = 0; i < nm_w * nm_h; i++)
		((volatile unsigned char *)open)[i] = nm_o->land[i] && !(nm_o->mark[i] & NM_WALL);
	nm_depth(open);
	for (int round = 0; round < 2; round++) {
		int moved = 0;
		nm_reach();
		for (int d = 0; d < 2; d++) {
			int who[8], share[8], now[8], m = 0, cnt = 0, lo = 1 << 30, hi = 0, best;
			for (int s = 0; s < nm_o->n; s++)
				if (nm_side_of[s] == d)
					who[m++] = s;
			if (m < 2)
				continue;
			for (int i = 0; i < nm_w * nm_h; i++)
				if (nm_own[i] == d + 1)
					nm_qx[cnt] = (short)(i % nm_w), nm_qy[cnt++] = (short)(i / nm_w);
			best = nm_shares(d, cnt, share);
			for (int t = 0, tries = 90 + 25 * m; t < tries; t++) {
				lo = 1 << 30, hi = 0;
				for (int k = 0; k < m; k++)
					lo = nm_min(lo, share[who[k]]), hi = nm_maxi(hi, share[who[k]]);
				if (lo * 100 >= hi * (t ? 88 : 76)) /* good as it is; once at it, a little better than that */
					break;
				int s = who[nm_rnd(0, m - 1)], x = nm_o->x[s], y = nm_o->y[s], r = nm_maxi(nm_half * 22 / 100 / NM_U * (tries - t) / tries, 2), lim = nm_half * (m > 4 ? 45 : 34) / 100 / NM_U;
				int X = x + nm_rnd(-r, r), Y = y + nm_rnd(-r, r), deep = nm_min(nm_deep[y * nm_w + x], nm_clamp(nm_half * 2 / NM_U / 12, 4, 7)), ok;
				if (X < 4 || Y < 4 || X > nm_w - 5 || Y > nm_h - 5 || nm_own[Y * nm_w + X] != d + 1 || nm_deep[Y * nm_w + X] < deep)
					continue;
				ok = nm_dist(X - ox[s], Y - oy[s]) <= lim;
				for (int k = 0; k < nm_o->n && ok; k++) {
					int dist = nm_dist((X - nm_o->x[k]) * 16, (Y - nm_o->y[k]) * 16), was = nm_dist((x - nm_o->x[k]) * 16, (y - nm_o->y[k]) * 16);
					if (k != s)
						ok = dist >= nm_min(gap * 16, was) && (nm_side_of[k] == d || dist >= foe[s] * 14); /* friends as far as asked; enemies not much nearer than before */
				}
				if (!ok)
					continue;
				nm_o->x[s] = X, nm_o->y[s] = Y;
				int v = nm_shares(d, cnt, now);
				if (v >= best) {
					nm_o->x[s] = x, nm_o->y[s] = y;
					continue;
				}
				best = v, moved = 1;
				for (int k = 0; k < m; k++)
					share[who[k]] = now[who[k]];
			}
		}
		if (!moved)
			return;
	}
}

/* loose: the last resort. Shares are not compared, the starts may be a little closer together (2: closer still) */
static int nm_check(const struct nm_in *in, int joined, int fair, int loose)
{
	int k = nm_areas(), n = nm_o->n, r = nm_radius() / NM_U, share[8], first = 0, lo, hi, gap = nm_gap(n, loose);
	if (n != in->players || k >= NM_AREAS - 1)
		return 0;
	int lands = 0, waters = 0;
	for (int i = 1; i <= k; i++)
		nm_kind[i] ? lands++ : waters++;
	if (lands > 45 || waters > 45) /* the game numbers 62 of each */
		return 0;
	nm_walls = 1;
	k = nm_areas(); /* from here on as armies walk */
	nm_walls = 0;
	if (k >= NM_AREAS - 1)
		return 0;
	nm_o->joined = 1;
	for (int s = 0; s < n; s++) {
		int x = nm_o->x[s], y = nm_o->y[s], all = 0, ok = 0, a = nm_lab[y * nm_w + x];
		share[s] = 0;
		if (!nm_at(x, y) || !nm_at(x - 1, y) || !nm_at(x, y - 1) || !nm_at(x - 1, y - 1) || (nm_o->mark[y * nm_w + x] & NM_WALL))
			return 0;
		for (int j = -r; j <= r; j++)
			for (int i = -r; i <= r; i++)
				if (i * i + j * j <= r * r && nm_in_map(x + i, y + j)) {
					all++;
					ok += nm_lab[(y + j) * nm_w + x + i] == a;
				}
		if (ok * 100 < all * 84)
			return 0;
		if (!s)
			first = a;
		else if (a != first)
			nm_o->joined = 0;
		for (int t = 0; t < s; t++)
			if (nm_dist((x - nm_o->x[t]) * 16, (y - nm_o->y[t]) * 16) < gap * 16)
				return 0;
	}
	if (joined && !nm_o->joined)
		return 0;
	for (int i = 1; i <= k && !nm_o->sea && !loose; i++) /* a land map: no valley that nobody can walk into (no ships there either) */
		if (nm_kind[i] && i != first && nm_size[i] * 100 > nm_w * nm_h)
			return 0;
	if (nm_two) { /* the land a side walks to first: shared evenly by its players, and equal teams get about the same */
		int land[2] = {0, 0}, num[2] = {0, 0};
		nm_reach();
		for (int d = 0; d < 2; d++) {
			int cnt = 0;
			for (int i = 0; i < nm_w * nm_h; i++)
				if (nm_own[i] == d + 1)
					nm_qx[cnt] = (short)(i % nm_w), nm_qy[cnt++] = (short)(i / nm_w);
			land[d] = cnt;
			nm_shares(d, cnt, share);
			lo = 1 << 30, hi = 0;
			for (int s = 0; s < n; s++)
				if (nm_side_of[s] == d)
					lo = nm_min(lo, share[s]), hi = nm_maxi(hi, share[s]), num[d]++;
			if (hi && lo * 100 < hi * fair && !loose)
				return 0;
		}
		if (num[0] == num[1]) {
			int d = (land[1] - land[0]) * NM_U * 3 / (8 * nm_w);
			nm_lean = nm_clamp(nm_lean + d, -nm_half / 4, nm_half / 4);
			if (!loose && nm_min(land[0], land[1]) * 100 < nm_maxi(land[0], land[1]) * (fair + 20))
				return 0;
		}
		return 1;
	}
	/* each start's share: the land nearer to it than to any other start, on its own land mass */
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int best = 1 << 30, who = 0;
			if (!nm_at(x, y) || (nm_o->mark[y * nm_w + x] & NM_WALL))
				continue;
			for (int s = 0; s < n; s++) {
				int d = (x - nm_o->x[s]) * (x - nm_o->x[s]) + (y - nm_o->y[s]) * (y - nm_o->y[s]);
				if (d < best)
					best = d, who = s;
			}
			if (nm_lab[y * nm_w + x] == nm_lab[nm_o->y[who] * nm_w + nm_o->x[who]])
				share[who]++;
		}
	lo = 1 << 30, hi = 0;
	for (int s = 0; s < n; s++)
		lo = nm_min(lo, share[s]), hi = nm_maxi(hi, share[s]);
	return loose || !hi || lo * 100 >= hi * fair;
}

/* ---- the maps. a0: a random turn of the whole map. */
static int nm_circle(const struct nm_in *in, int a0, int r)
{
	for (int i = 0; i < in->players; i++) {
		int x, y;
		nm_polar(a0 + i * 1024 / in->players, r, &x, &y);
		nm_start(x, y);
	}
	return a0;
}

/* two sides for the players: teams stay whole. side[k] = 0 or 1, returns the players on side 0 */
static int nm_sides(const struct nm_in *in, int *side)
{
	int n = in->players, cnt = 0, left = n, want = n / 2, first = nm_rnd(0, 1), n0 = 0;
	int id[8], size[8], pick[8];
	for (int i = 0; i < n; i++) {
		int k = 0;
		while (k < cnt && id[k] != in->team[i])
			k++;
		if (k == cnt)
			id[cnt] = in->team[i], size[cnt] = 0, pick[cnt++] = 0;
		size[k]++;
	}
	/* the largest teams first; a few random swaps first so equal teams and lone players change sides between matches */
	for (int s = 0; s < 8; s++) {
		int a = nm_rnd(0, cnt - 1), b = nm_rnd(0, cnt - 1), t = id[a];
		id[a] = id[b], id[b] = t, t = size[a], size[a] = size[b], size[b] = t;
	}
	left = want;
	for (int round = 8; round > 0; round--)
		for (int k = 0; k < cnt; k++)
			if (!pick[k] && size[k] == round && size[k] <= left)
				pick[k] = 1, left -= size[k];
	if (cnt > 1 && left == want) /* every team is larger than half: the smallest one alone */
		for (int k = 0, m = 0; k < cnt; k++) {
			for (m = 0; m < cnt && size[k] <= size[m]; m++)
				;
			if (m == cnt) {
				pick[k] = 1;
				break;
			}
		}
	if (cnt == 1) /* everybody in one team: split evenly */
		for (int i = 0; i < n; i++)
			side[i] = (i * 2 < n) ^ first;
	else
		for (int i = 0; i < n; i++)
			for (int k = 0; k < cnt; k++)
				if (id[k] == in->team[i])
					side[i] = pick[k] ^ first;
	for (int i = 0; i < n; i++)
		n0 += !side[i];
	return n0;
}

/* each side's players on an arc around its middle, in a random order; nobody nearer to the middle line than `clear` per cent of
 * half the map */
static void nm_side_starts(const struct nm_in *in, int a0, const int *side, int n0, int shift, int clear)
{
	int seen[2] = {0, 0}, order[8], wide[2];
	/* how far an arc may reach round: its ends stay off the middle line, which lies `shift` towards the smaller side */
	for (int d = 0; d < 2; d++) {
		int off = nm_half * clear / 100 + (d ? -shift : shift), a = 0;
		while (a < 256 && NM_FIX(nm_cos(a + 4) * (nm_half * 79 / 100)) >= off)
			a += 4;
		wide[d] = nm_maxi(2 * a, 150);
	}
	for (int i = 0; i < in->players; i++)
		order[i] = nm_rnd(0, 7);
	for (int i = 0; i < in->players; i++) {
		int d = side[i], m = d ? in->players - n0 : n0, k = seen[d]++, span = m == 2 ? 176 : nm_min((m - 1) * 140, wide[d]), x, y;
		k = (k + order[d]) % m; /* turned, so a team's first player is not always at the same end */
		int a = m > 1 ? k * span / (m - 1) - span / 2 : 0;
		nm_polar(a0 + (d ? 512 : 0) + a, nm_half * (m > 1 ? 79 : 70) / 100, &x, &y);
		nm_start(x, y);
		nm_side_of[i] = d;
	}
	nm_two = 1;
	nm_o->by_player = 1;
}

struct nm_cut { /* a point in units: of a line, of a pass */
	int x, y;
};

/* ---- more than two parties: everyone for himself, diplomacy, assassin, three or four teams, teams with neutrals beside them. A map with two
 * sides would put enemies next to each other on one of them (14 tiles apart, with the next one 50 away). So those maps have a second
 * shape: everyone around the middle, as on the game's own round maps, team mates next to each other, the parties and the players of a
 * party in any order. A player without a team is a party of his own. */
static int nm_seat[8];           /* each player's place on the circle, 0 .. players - 1 */
static int nm_edges, nm_edge[8]; /* the places after which another party begins, rising */
static int nm_slice;             /* how many places the smallest party has */
static int nm_party(const struct nm_in *in, int i) /* the first player of the same party */
{
	int k = 0;
	while (in->team[k] != in->team[i])
		k++;
	return k;
}
static int nm_parties(const struct nm_in *in)
{
	int c = 0;
	for (int i = 0; i < in->players; i++)
		c += nm_party(in, i) == i;
	return c;
}
static void nm_seats(const struct nm_in *in)
{
	int n = in->players, roll[8], key[8], who[8];
	for (int i = 0; i < n; i++)
		roll[i] = nm_rnd(0, 4095);
	for (int i = 0; i < n; i++) { /* sorted: party by party */
		int f = nm_party(in, i), v = (roll[f] * 8 + f) * 256 + nm_rnd(0, 255), j = i;
		for (; j > 0 && key[j - 1] > v; j--)
			key[j] = key[j - 1], who[j] = who[j - 1];
		key[j] = v, who[j] = i;
	}
	nm_edges = 0, nm_slice = n;
	for (int k = 0; k < n; k++) {
		nm_seat[who[k]] = k;
		if (nm_party(in, who[k]) != nm_party(in, who[(k + 1) % n]))
			nm_edge[nm_edges++] = k;
	}
	for (int e = 0; e < nm_edges; e++) {
		int size = e ? nm_edge[e] - nm_edge[e - 1] : nm_edge[0] - nm_edge[nm_edges - 1] + n;
		nm_slice = nm_min(nm_slice, size);
	}
}
/* the border after a place, as an angle; the starts on their circle */
static int nm_border(const struct nm_in *in, int a0, int place) { return a0 + (2 * place + 1) * 512 / in->players; }
static void nm_around(const struct nm_in *in, int a0, int r)
{
	for (int i = 0; i < in->players; i++) {
		int x, y;
		nm_polar(a0 + nm_seat[i] * 1024 / in->players, r, &x, &y);
		nm_start(x, y);
		((volatile int *)nm_side_of)[i] = 0;
	}
	nm_o->by_player = 1;
}
/* how far from the middle a border has to end so that the way past it is still `half` on either side for the smallest party */
static int nm_mouth(const struct nm_in *in, int half) { return half * 4096 / nm_sin(nm_min(nm_slice * 512 / in->players, 256)); }

/* how many ways (causeways, gates) lead to a middle for n players, at least `room` units apart on a circle of radius r */
static int nm_ways(int n, int r, int room)
{
	int c = n <= 2 ? 2 : n <= 5 ? n : n == 6 ? 3 : n == 7 ? 7 : 4;
	while (c > 2 && 6434 * r / 1024 / c < room)
		c = c % 2 ? c - 1 : c / 2;
	return c;
}

/* Isthmus with more than two parties: a piece of land for each, a sea between every two neighbours, all meeting at the land in the middle */
static int nm_isthmus_round(const struct nm_in *in)
{
	int n = in->players, a0 = nm_rnd(0, 1023), r = nm_half * 76 / 100, rough = nm_clamp(nm_half / 9, 26, 80);
	nm_seats(in);
	int tip = nm_mouth(in, nm_maxi(nm_half * 11 / 100, 4 * NM_U + 8)), wide = nm_min(6434 * nm_half / 1024 / n * 19 / 100, (nm_half - tip) * 45 / 100);
	nm_fill(1);
	for (int e = 0; e < nm_edges; e += 6434 * r / 1024 / n < 15 * NM_U ? 2 : 1) { /* a crowded small map: two parties to a piece of land */
		int a = nm_border(in, a0, nm_edge[e]), c = nm_cos(a), s = nm_sin(a);
		for (int y = 0; y < nm_h; y++)
			for (int x = 0; x < nm_w; x++) {
				int px = x * NM_U + 8, py = y * NM_U + 8, dx = px - nm_cx, dy = nm_cy - py, u = NM_FIX(dx * c + dy * s) - tip, v = nm_abs(NM_FIX(-dx * s + dy * c));
				if (u > 0 && v < 20 + u * wide / nm_maxi(nm_half - tip, 1) + nm_noise(nm_salt, px, py, 12) * nm_min(rough, u / 4) / 1024)
					nm_o->land[y * nm_w + x] = 0;
			}
	}
	nm_mark(nm_cx, nm_cy, tip + 24, NM_KEEP, 0);
	nm_mark(nm_cx, nm_cy, nm_maxi(tip - 5 * NM_U, 0), 0, NM_KEEP);
	nm_around(in, a0, r);
	nm_o->sea = 2;
	nm_despeck(18, 30);
	return 1;
}

/* Isthmus: two continents, one land bridge, a sea on either side of it */
static int nm_isthmus(const struct nm_in *in)
{
	if (nm_parties(in) > 2)
		return nm_isthmus_round(in);
	int a0 = nm_rnd(0, 1023), side[8], n0 = nm_sides(in, side), n1 = in->players - n0;
	int bridge = nm_maxi(nm_half * 11 / 100, 4 * NM_U + 8), c = nm_cos(a0), s = nm_sin(a0), rough = nm_clamp(nm_half / 9, 26, 80);
	/* uneven sides: the bridge moves so each side's land goes with its players */
	int shift = in->players > 1 ? nm_half * (n1 - n0) * 45 / (100 * in->players) : 0;
	nm_fill(1);
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int px = x * NM_U + 8, py = y * NM_U + 8, dx = px - nm_cx, dy = nm_cy - py;
			int u = NM_FIX(dx * c + dy * s) - shift, v = nm_abs(NM_FIX(-dx * s + dy * c));
			int gap = (v - bridge) * 45 / 100 + nm_noise(nm_salt, px, py, 12) * rough / 1024;
			if (v > bridge * 85 / 100 && nm_abs(u) < gap)
				nm_o->land[y * nm_w + x] = 0;
		}
	if (nm_half >= 30 * NM_U) /* an island or two in each sea */
		for (int k = 0; k < 2; k++) {
			int v = (nm_half * nm_rnd(70, 84) / 100) * (k ? 1 : -1), r = nm_rnd(40, 56);
			nm_disc(nm_cx + NM_FIX(shift * c - v * s), nm_cy - NM_FIX(shift * s + v * c), r, 1, 14);
		}
	nm_side_starts(in, a0, side, n0, shift, 42);
	nm_mark(nm_cx + NM_FIX(shift * c), nm_cy - NM_FIX(shift * s), nm_maxi(bridge * 60 / 100, 40), NM_KEEP, 0); /* the bridge */
	nm_o->sea = 2;
	nm_despeck(18, 30);
	return 1;
}

/* Fjords: inlets of a sea around the map, reaching in between neighbours; a plateau in the middle */
static int nm_fjords(const struct nm_in *in)
{
	int n = in->players, a0 = nm_rnd(0, 1023), k = n <= 3 ? 2 * n : n, rs = nm_half * 64 / 100;
	while (k > 3 && 6434 * rs / 1024 / k < 13 * NM_U) /* fingers at least 13 tiles wide where the cities are */
		k = k == 7 ? 4 : k % 2 ? k - 1 : k / 2;
	if (n == 1)
		k = 4;
	int finger = 6434 * rs / 1024 / k, margin = nm_clamp(nm_half / 11, 48, 76); /* the corners cut round */
	nm_fill(1);
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int px = x * NM_U + 8, py = y * NM_U + 8;
			int e = nm_min(nm_min(px, nm_w * NM_U - px), nm_min(py, nm_h * NM_U - py));
			if (e < margin + nm_noise(nm_salt, px, py, 10) * 60 / 1024 + nm_maxi(nm_dist(px - nm_cx, py - nm_cy) - nm_half * 112 / 100, 0) / 2)
				nm_o->land[y * nm_w + x] = 0;
		}
	int deep = nm_half * 27 / 100, wide = nm_clamp(finger * 15 / 100, 26, 56);
	for (int i = 0; i < k; i++) {
		int a = a0 + (2 * i + 1) * 512 / k, ph = nm_rnd(0, 1023), bend = nm_rnd(60, 100), end = deep + nm_rnd(0, nm_half / 12);
		for (int r = nm_half * 3 / 2; r > end; r -= 10) {
			int w = 22 + (wide - 22) * (nm_min(r, nm_half) - end) / nm_maxi(nm_half - end, 1), x, y;
			/* the bend, in units along the circle, fades near the head of the fjord */
			int off = nm_sin(ph + r * 1024 / (22 * NM_U)) * finger / 8 / 4096 * bend / 100;
			nm_polar(a + off * 163 / nm_maxi(r, 32), r, &x, &y);
			nm_disc(x, y, w, 0, 8);
		}
	}
	int per = (n + k - 1) / k;
	if (k >= n)
		nm_circle(in, a0, rs);
	else
		for (int i = 0; i < n; i++) { /* two or more to a finger: side by side, or one behind the other */
			int f = i * k / n, at = i - (f * n + k - 1) / k, x, y;
			nm_polar(a0 + f * 1024 / k + (2 * at - per + 1) * 256 / k / per, nm_half * 66 / 100, &x, &y);
			nm_start(x, y);
		}
	nm_o->sea = 1;
	nm_despeck(25, 25);
	return 1;
}

/* Ring of Fire: an ocean, a ring of land, a sea inside it with a volcano */
static int nm_ring(const struct nm_in *in)
{
	int r2 = nm_half * 90 / 100, r1 = nm_half * 36 / 100, r0 = nm_maxi(nm_half * 15 / 100, 60), rough = nm_clamp(nm_half / 10, 20, 64);
	if (r2 > nm_half - 44)
		r2 = nm_half - 44;
	if (r1 - r0 < 5 * NM_U)
		r0 = 0; /* a small map: no room for the volcano */
	nm_fill(0);
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int px = x * NM_U + 8, py = y * NM_U + 8, d = nm_dist(px - nm_cx, py - nm_cy), nz = nm_noise(nm_salt, px, py, 9) * rough / 1024;
			if ((d > r1 + nz && d < r2 + nz) || (r0 && d < r0 + nz / 3))
				nm_o->land[y * nm_w + x] = 1;
		}
	nm_circle(in, nm_rnd(0, 1023), (r1 + r2) / 2);
	nm_o->sea = 2;
	nm_despeck(25, 30);
	return 1;
}

/* El Dorado: a lake in the middle, a rich island in it, causeways to it */
static int nm_eldorado(const struct nm_in *in)
{
	int n = in->players, isl = nm_maxi(nm_half * 23 / 100, 5 * NM_U), lake = nm_maxi(nm_half * 45 / 100, isl + 4 * NM_U + 8);
	int a0 = nm_rnd(0, 1023), c = nm_ways(n, (isl + lake) / 2, 11 * NM_U);
	int turn = c < n ? 1024 / n / 2 : 0, rough = nm_clamp(nm_half / 20, 12, 30);
	nm_fill(1);
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int px = x * NM_U + 8, py = y * NM_U + 8, d = nm_dist(px - nm_cx, py - nm_cy), nz = nm_noise(nm_salt, px, py, 6) * rough / 1024;
			if (d > isl + nz / 2 && d < lake + nz)
				nm_o->land[y * nm_w + x] = 0;
		}
	for (int i = 0; i < c; i++)
		for (int r = isl - 20; r < lake + 40; r += 8) {
			int x, y;
			nm_polar(a0 + turn + i * 1024 / c, r, &x, &y);
			nm_disc(x, y, 44, 1, 0);
			nm_mark(x, y, 30, NM_KEEP, 0);
		}
	nm_circle(in, a0, nm_min(nm_half * 80 / 100, nm_half - 4 * NM_U));
	nm_o->sea = 0;
	nm_despeck(10, 8);
	return 1;
}

/* ---- 2026-12-22, four more. Two of them have a shape of their own that lies the same way every time, north at the top of
 * the player's screen. The screen shows the map turned by an eighth: tile 0, 0 is its top corner. So their shapes are
 * drawn in p (north to south) and q (west to east), 1024 = half the map's side; the corners are at 1448. */
#define NM_CORNER 1448
static void nm_pq(int ux, int uy, int *p, int *q)
{
	int dx = ux - nm_cx, dy = uy - nm_cy;
	*p = (dx + dy) * 724 / nm_half, *q = (dx - dy) * 724 / nm_half;
}
static struct nm_cut nm_from_pq(int p, int q)
{
	struct nm_cut c;
	c.x = nm_cx + (p + q) * nm_half / NM_CORNER, c.y = nm_cy + (p - q) * nm_half / NM_CORNER;
	return c;
}
static int nm_scale(int units) { return units * 1024 / nm_half; } /* a length in units as one in p, q */

/* how far each tile is from the nearest one that is not `in` (or from outside the map), in tiles, corners counting as 1 */
/* a point `u` from the middle in direction a0, `v` to its left, in units */
static struct nm_cut nm_uv(int a0, int u, int v)
{
	int c = nm_cos(a0), s = nm_sin(a0);
	struct nm_cut p;
	p.x = nm_cx + NM_FIX(u * c - v * s), p.y = nm_cy - NM_FIX(u * s + v * c);
	return p;
}
/* the points of a line from one place to another (p, q), swinging to either side by up to `wave`; -> how many there are */
static struct nm_cut nm_line[900];
static int nm_draw(int k, int p0, int q0, int p1, int q1, int wave)
{
	int len = nm_maxi(nm_dist(p1 - p0, q1 - q0), 1), step = nm_maxi(nm_scale(10), 8), ph = nm_rnd(0, 1023), first = k > 0;
	for (int t = first ? step : 0; t <= len && k < 900; t += step) {
		int calm = nm_min(nm_min(t, len - t), 160); /* the ends stay where they are asked for */
		int off = (nm_sin(ph + t * 1024 / 620) * wave / 4096 + nm_noise1(nm_salt + 53, t * 4 + ph * 16, 0, 40) * wave / 2048) * calm / 160;
		nm_line[k++] = nm_from_pq(p0 + ((p1 - p0) * t - (q1 - q0) * off) / len, q0 + ((q1 - q0) * t + (p1 - p0) * off) / len);
	}
	return k;
}
/* a mountain range along nm_line: `thick` = half its width, a pass at each cut (`half` its width), `big` per cent large ones */
static void nm_range(int points, const struct nm_cut *cut, int cuts, int half, int thick, int big)
{
	int since = 1000;
	for (int i = 0; i < points; i++) {
		int to_cut = 1 << 28;
		for (int c = 0; c < cuts; c++)
			to_cut = nm_min(to_cut, nm_dist(nm_line[i].x - cut[c].x, nm_line[i].y - cut[c].y));
		if (to_cut < half + thick) {
			since = 1000;
			continue;
		}
		nm_mark(nm_line[i].x, nm_line[i].y, thick, NM_WALL, 0);
		since += i ? nm_dist(nm_line[i].x - nm_line[i - 1].x, nm_line[i].y - nm_line[i - 1].y) : 0;
		if (since >= 15 && nm_at(nm_line[i].x / NM_U, nm_line[i].y / NM_U))
			nm_peak(nm_line[i].x, nm_line[i].y, nm_rnd(0, 99) < big ? 3 : 2), since = 0;
	}
	for (int c = 0; c < cuts; c++)
		nm_mark(cut[c].x, cut[c].y, half + 6, NM_KEEP, NM_WALL);
	/* then beside the line, for what the game refused on it: where nothing fits, woods stay */
	for (int i = 2; i + 2 < points; i++) {
		int dx = nm_line[i + 2].x - nm_line[i - 2].x, dy = nm_line[i + 2].y - nm_line[i - 2].y, d = nm_maxi(nm_dist(dx, dy), 1), s = i & 2 ? 15 : -15;
		int x = nm_line[i].x - dy * s / d, y = nm_line[i].y + dx * s / d;
		if ((i & 1) || !nm_at(x / NM_U, y / NM_U) || (nm_o->mark[(y / NM_U) * nm_w + x / NM_U] & (NM_WALL | NM_KEEP)) != NM_WALL)
			continue;
		nm_peak(x, y, 2);
	}
}
/* spots that lie in a way through made later (a pass, a ford) or off a ridge: out */
static void nm_spots(void)
{
	int n = 0;
	for (int k = 0; k < nm_o->peaks; k++) {
		int x = nm_o->px[k], y = nm_o->py[k], size = nm_o->size[k], i = y * nm_w + x;
		if ((nm_o->mark[i] & (NM_WALL | NM_KEEP)) == NM_WALL && nm_o->land[i])
			nm_o->px[n] = x, nm_o->py[n] = y, nm_o->size[n++] = size;
	}
	nm_o->peaks = n;
}
/* mountains all over the ridges (NM_WALL), the large ones where a ridge is wide; what does not fit is left out later */
static void nm_massif(int three)
{
	static unsigned char wall[NM_MAX * NM_MAX];
	static const unsigned char want[3] = {4, 3, 2}, apart[3] = {96, 60, 38};
	for (int i = 0; i < nm_w * nm_h; i++)
		((volatile unsigned char *)wall)[i] = nm_o->land[i] && (nm_o->mark[i] & NM_WALL);
	nm_depth(wall);
	for (int s = 0; s < 3; s++) {
		int n = nm_w * nm_h, at = nm_rnd(0, n - 1), step = 7919; /* every tile once, in a mixed order (7919 is prime) */
		for (int i = 0; i < n && nm_o->peaks < NM_PEAKS; i++, at = (at + step) % n) {
			int x = at % nm_w, y = at / nm_w, ok = 1, big = !s && nm_rnd(0, 99) < three ? 3 : s < 2 ? 2 : 1;
			if (nm_deep[at] < want[s] || x < 2 || y < 2 || x > nm_w - 3 || y > nm_h - 3)
				continue;
			for (int k = 0; k < nm_o->peaks && ok; k++)
				ok = nm_dist((x - nm_o->px[k]) * NM_U, (y - nm_o->py[k]) * NM_U) >= nm_maxi(apart[s], nm_o->size[k] == 3 ? 84 : 0);
			if (ok)
				nm_peak(x * NM_U + 8, y * NM_U + 8, big);
		}
	}
}

/* the starts on land of any shape: nm_zone says where the players of side 0 (1) and of side 1 (2) may be. On each side as
 * many points as it has players, moved to the middle of the land nearest to them until they share it evenly; then given
 * out along the side (by q, or by p), team mates next to each other. 0 = no room */
static unsigned char nm_home[NM_MAX * NM_MAX]; /* the two home lands as drawn, when every party may live on both */
static int nm_apart(const struct nm_in *in, const int *who, const int *px, const int *py) /* how far team mates are from each other, the other home land further */
{
	int c = 0;
	for (int i = 0; i < in->players; i++)
		for (int j = 0; j < i; j++) {
			int a = who[i], b = who[j];
			if (in->team[i] == in->team[j])
				c += nm_dist((px[a] - px[b]) * NM_U, (py[a] - py[b]) * NM_U) + (nm_home[py[a] * nm_w + px[a]] != nm_home[py[b] * nm_w + px[b]] ? nm_half : 0);
		}
	return c;
}
static int nm_spread(const struct nm_in *in, const int *sides, int along_p)
{
	int px[8], py[8], own[8], key[8], side[8], others = 0, many = nm_parties(in) > 2;
	volatile int ox[8], oy[8]; /* o: the first side's points, for the second to keep away from */
	for (int i = 0; i < in->players; i++)
		((volatile int *)side)[i] = many ? 0 : sides[i];
	for (int i = 0; i < nm_w * nm_h && many; i++) /* more than two parties: both home lands are everybody's */
		((volatile unsigned char *)nm_home)[i] = nm_zone[i], ((volatile unsigned char *)nm_zone)[i] = nm_zone[i] != 0;
	nm_depth(nm_zone);
	for (int d = 0; d < 2; d++) {
		int m = 0, cnt = 0, cx[8], cy[8];
		for (int i = 0; i < in->players; i++)
			m += side[i] == d;
		if (!m)
			continue;
		for (int y = 0; y < nm_h; y++)
			for (int x = 0; x < nm_w; x++)
				if (nm_zone[y * nm_w + x] == d + 1)
					nm_qx[cnt] = (short)x, nm_qy[cnt++] = (short)y;
		if (cnt < 24 * m)
			return 0;
		for (int k = 0; k < m; k++) { /* to begin with: far from each other */
			int best = -1;
			for (int t = 0; t < 12; t++) {
				int i = nm_rnd(0, cnt - 1), away = 1 << 28;
				for (int j = 0; j < k; j++)
					away = nm_min(away, (nm_qx[i] - cx[j]) * (nm_qx[i] - cx[j]) + (nm_qy[i] - cy[j]) * (nm_qy[i] - cy[j]));
				if (away > best)
					best = away, cx[k] = nm_qx[i], cy[k] = nm_qy[i];
			}
		}
		for (int round = 0; round < 14; round++) {
			volatile int sx[8], sy[8], c[8]; /* no memset (no CRT) */
			for (int k = 0; k < m; k++)
				sx[k] = sy[k] = c[k] = 0;
			for (int i = 0; i < cnt; i++) {
				int best = 1 << 28, who = 0;
				for (int k = 0; k < m; k++) {
					int a = (nm_qx[i] - cx[k]) * (nm_qx[i] - cx[k]) + (nm_qy[i] - cy[k]) * (nm_qy[i] - cy[k]);
					if (a < best)
						best = a, who = k;
				}
				sx[who] += nm_qx[i], sy[who] += nm_qy[i], c[who]++;
			}
			for (int k = 0; k < m; k++)
				if (c[k])
					cx[k] = (sx[k] + c[k] / 2) / c[k], cy[k] = (sy[k] + c[k] / 2) / c[k];
		}
		/* then as far from each other, and from what is not theirs, as they can get; only on ground with room for a city */
		int need = nm_clamp(nm_half * 2 / NM_U / 13, 3, 6), some = 0;
		for (; need >= 2 && !some; need -= !some)
			for (int i = 0; i < cnt; i++)
				some += nm_deep[nm_qy[i] * nm_w + nm_qx[i]] > need;
		if (some < m)
			return 0;
		for (int round = 0; round < 6; round++)
			for (int k = 0; k < m; k++) {
				int best = -1, bx = cx[k], by = cy[k];
				for (int i = 0; i < cnt; i++) {
					int x = nm_qx[i], y = nm_qy[i], deep = nm_deep[y * nm_w + x], room = deep * deep * 9;
					if (deep <= need)
						continue;
					for (int j = 0; j < m && room > best; j++)
						if (j != k)
							room = nm_min(room, (x - cx[j]) * (x - cx[j]) + (y - cy[j]) * (y - cy[j]));
					for (int j = 0; j < others && room > best; j++)
						room = nm_min(room, (x - ox[j]) * (x - ox[j]) + (y - oy[j]) * (y - oy[j]));
					if (room > best)
						best = room, bx = x, by = y;
				}
				cx[k] = bx, cy[k] = by;
			}
		if (!d)
			for (; others < m; others++)
				ox[others] = cx[others], oy[others] = cy[others];
		for (int k = 1; k < m; k++) /* in their order along the side */
			for (int j = k; j > 0; j--) {
				int a = along_p ? cx[j] + cy[j] : cx[j] - cy[j], b = along_p ? cx[j - 1] + cy[j - 1] : cx[j - 1] - cy[j - 1], t;
				if (a >= b)
					break;
				t = cx[j], cx[j] = cx[j - 1], cx[j - 1] = t, t = cy[j], cy[j] = cy[j - 1], cy[j - 1] = t;
			}
		int turn[9], n = 0, flip = nm_rnd(0, 1);
		for (int t = 0; t < 9; t++)
			turn[t] = nm_rnd(0, 4095);
		for (int i = 0; i < in->players; i++) /* team mates together, the teams and the players of a team in any order */
			if (side[i] == d) {
				int team = in->team[i] >= 0 ? turn[in->team[i] & 7] : nm_rnd(0, 4095), j = n++;
				int v = team * 4096 + (in->team[i] >= 0 ? (in->team[i] & 7) * 256 : 0) + nm_rnd(0, 255);
				for (; j > 0 && key[j - 1] > v; j--)
					key[j] = key[j - 1], own[j] = own[j - 1];
				key[j] = v, own[j] = i;
			}
		for (int k = 0; k < m; k++)
			px[own[k]] = cx[flip ? m - 1 - k : k], py[own[k]] = cy[flip ? m - 1 - k : k];
	}
	if (many) { /* any order, then two players change places as long as that brings team mates closer together; the best of some */
		int who[8], best[8], x[8], y[8], cost = 1 << 30;
		for (int t = 0; t < 6; t++) {
			for (int i = 0; i < in->players; i++)
				((volatile int *)who)[i] = i;
			for (int i = in->players - 1; i > 0; i--) {
				int j = nm_rnd(0, i), k = who[i];
				who[i] = who[j], who[j] = k;
			}
			int now = nm_apart(in, who, px, py);
			for (int again = 1; again;) {
				again = 0;
				for (int i = 0; i < in->players; i++)
					for (int j = 0; j < i; j++) {
						int k = who[i], c;
						who[i] = who[j], who[j] = k;
						c = nm_apart(in, who, px, py);
						if (c < now)
							now = c, again = 1;
						else
							k = who[i], who[i] = who[j], who[j] = k;
					}
			}
			if (now < cost) {
				cost = now;
				for (int i = 0; i < in->players; i++)
					((volatile int *)best)[i] = who[i];
			}
		}
		for (int i = 0; i < in->players; i++)
			((volatile int *)x)[i] = px[best[i]], ((volatile int *)y)[i] = py[best[i]];
		for (int i = 0; i < in->players; i++)
			((volatile int *)px)[i] = x[i], ((volatile int *)py)[i] = y[i];
	}
	for (int i = 0; i < in->players; i++) {
		nm_start(px[i] * NM_U + 8, py[i] * NM_U + 8);
		nm_side_of[i] = side[i];
	}
	nm_two = nm_mates = !many, nm_level = many;
	nm_o->by_player = 1;
	return 1;
}
/* the zone's rest: only open land counts */
static void nm_zone_land(void)
{
	for (int i = 0; i < nm_w * nm_h; i++)
		if (!nm_o->land[i] || (nm_o->mark[i] & NM_WALL))
			((volatile unsigned char *)nm_zone)[i] = 0;
}
/* the ground of a tile: `t` from bare 0 to 3072, its borders ragged */
static void nm_look(int x, int y, int t)
{
	t += nm_noise(nm_salt + 77, x * NM_U + 8, y * NM_U + 8, 7) * 7 / 10;
	nm_o->ground[y * nm_w + x] = (unsigned char)nm_clamp((t + 512) / 1024, 0, 3);
}

/* Fjords turned to stone: the same inlets and the same belt around the map, but mountains where Fjords has the sea */
static int nm_rockfjords(const struct nm_in *in)
{
	nm_fjords(in);
	nm_game_coast(); /* the outline as Fjords would have it in the end */
	for (int i = 0; i < nm_w * nm_h; i++)
		if (!nm_o->land[i])
			nm_o->land[i] = 1, nm_o->mark[i] = NM_WALL;
	nm_massif(45);
	nm_o->sea = 0;
	return 1;
}

/* Great Divide (broad) and Hot Gates with more than two parties: a range between every two neighbours, from the map's edge towards the middle,
 * where they leave everyone one pass. The middle is open, so whoever wants to get to somebody goes through no third one's land */
static int nm_spokes(const struct nm_in *in, int broad)
{
	int n = in->players, a0 = nm_rnd(0, 1023), r = nm_half * 76 / 100, room = 6434 * r / 1024 / n, tip = 22, narrow = 52;
	int thick = broad ? nm_clamp(room * 17 / 100, 44, nm_half * 23 / 100) : nm_clamp(nm_min(nm_half / 16, room * 12 / 100), 26, 46), amp = nm_half * nm_rnd(2, 4) / 100;
	nm_fill(1);
	nm_seats(in);
	int mouth = nm_mouth(in, narrow + (broad ? tip : thick) + 8);
	for (int e = 0; e < nm_edges; e++) {
		int a = nm_border(in, a0, nm_edge[e]), c = nm_cos(a), s = nm_sin(a), ph = nm_rnd(0, 1) * 512, k = 0;
		if (!broad) {
			for (int u = mouth + thick; u <= nm_half * 3 / 2 && k < 900; u += 8)
				nm_line[k++] = nm_uv(a, u, nm_sin(ph + (u - mouth) * 1024 / nm_half) * amp / 4096 * nm_min(u - mouth, 128) / 128);
			nm_range(k, nm_line, 0, 0, thick, 50);
			continue;
		}
		for (int y = 0; y < nm_h; y++)
			for (int x = 0; x < nm_w; x++) {
				int ux = x * NM_U + 8, uy = y * NM_U + 8, dx = ux - nm_cx, dy = nm_cy - uy, u = NM_FIX(dx * c + dy * s) - mouth, v = NM_FIX(-dx * s + dy * c), w;
				if (u < 0)
					continue;
				w = tip + (thick - tip) * nm_min(u, nm_half / 3) / (nm_half / 3);
				v = nm_abs(v - nm_sin(ph + u * 1024 / nm_half) * amp / 4096 * nm_min(u, 128) / 128);
				if (v < w + nm_noise(nm_salt, ux, uy, 6) * w / 4 / 1024)
					nm_o->mark[y * nm_w + x] = NM_WALL;
			}
	}
	for (int y = 0; y < nm_h; y++) /* the passes stay free */
		for (int x = 0; x < nm_w; x++) {
			int d = nm_dist(x * NM_U + 8 - nm_cx, y * NM_U + 8 - nm_cy) - mouth;
			if (d > -5 * NM_U && d < 4 * NM_U && !(nm_o->mark[y * nm_w + x] & NM_WALL))
				nm_o->mark[y * nm_w + x] |= NM_KEEP;
		}
	if (broad)
		nm_massif(45);
	nm_spots();
	nm_around(in, a0, r);
	nm_o->sea = 0;
	return 1;
}

/* One mountain range across the whole map, one pass through it, in the middle; the teams on either side */
static int nm_onepass(const struct nm_in *in)
{
	if (nm_parties(in) > 2)
		return nm_spokes(in, 0);
	int a0 = nm_rnd(0, 1023), side[8], n0 = nm_sides(in, side), n1 = in->players - n0, c = nm_cos(a0), s = nm_sin(a0), k = 0;
	int amp = nm_half * nm_rnd(5, 9) / 100, half = 52, thick = nm_clamp(nm_half / 16, 28, 46), ph = nm_rnd(0, 1) * 512, mid;
	int shift = in->players > 1 ? nm_half * (n1 - n0) * 45 / (100 * in->players) : 0;
	nm_fill(1);
	for (int v = -nm_half * 3 / 2; v <= nm_half * 3 / 2 && k < 900; v += 8) { /* u: across the range, v: along it; straight at the pass */
		int calm = nm_min(nm_abs(v), nm_half / 3) * 3;
		int u = shift + (nm_sin(ph + v * 1024 / (nm_half * 2)) * amp / 4096 + nm_noise(nm_salt, v + 4000, 0, 8) * 24 / 1024) * calm / nm_half;
		nm_line[k].x = nm_cx + NM_FIX(u * c - v * s), nm_line[k].y = nm_cy - NM_FIX(u * s + v * c), k++;
	}
	mid = (nm_half * 3 / 2) / 8;
	nm_range(k, &nm_line[mid], 1, half, thick, 50);
	for (int i = 0; i < k; i++) { /* thicker towards the pass: a gorge, not a gate in a hedge */
		int d = nm_abs(i - mid) * 8;
		if (d > half + thick + 14 && d < half + thick + 90)
			nm_mark(nm_line[i].x, nm_line[i].y, thick + 12, NM_WALL, 0);
	}
	for (int u = -(thick + 40); u <= thick + 40; u += 8) /* the way through, as long as the range is wide */
		nm_mark(nm_line[mid].x + NM_FIX(u * c), nm_line[mid].y - NM_FIX(u * s), half + 6, NM_KEEP, NM_WALL);
	nm_spots();
	nm_side_starts(in, a0, side, n0, shift, 42);
	nm_o->sea = 0;
	return 1;
}

/* a coast: rows of p, the west coast's q, the east coast's q */
struct nm_row {
	short p, w, e;
};
static int nm_coast_at(const struct nm_row *t, int rows, int p, int east)
{
	int i = 1;
	while (i < rows - 1 && p > t[i].p)
		i++;
	int a = east ? t[i - 1].e : t[i - 1].w, b = east ? t[i].e : t[i].w;
	return a + (b - a) * (nm_clamp(p, t[i - 1].p, t[i].p) - t[i - 1].p) / nm_maxi(t[i].p - t[i - 1].p, 1);
}
/* single mountains strewn over a part of the land (p, q and its half axes), ways between them */
static void nm_hills(int p0, int q0, int rp, int rq, int want, int big)
{
	for (int t = 0, tries = 40 + want * 12; t < tries && want > 0; t++) {
		int p = nm_rnd(-1000, 1000), q = nm_rnd(-1000, 1000), ok = p * p + q * q < 1000000;
		struct nm_cut c = nm_from_pq(p0 + p * rp / 1000, q0 + q * rq / 1000);
		ok = ok && nm_at(c.x / NM_U, c.y / NM_U) && c.x > 3 * NM_U && c.y > 3 * NM_U && c.x < (nm_w - 3) * NM_U && c.y < (nm_h - 3) * NM_U;
		for (int k = 0; k < nm_o->peaks && ok; k++)
			ok = nm_dist(c.x - nm_o->px[k] * NM_U, c.y - nm_o->py[k] * NM_U) > 62;
		if (!ok)
			continue;
		nm_mark(c.x, c.y, 26, NM_WALL, 0);
		nm_peak(c.x, c.y, nm_rnd(0, 99) < big ? 3 : 2);
		want--;
	}
}

/* One long continent from north to south with a sea on either side: a wall across the far north and wild land behind it, a
 * narrow neck in the middle, mountains in the east, a dry south behind a ridge. Two teams: one north, one south of the neck */
static int nm_longland(const struct nm_in *in)
{
	static const struct nm_row shape[] = {{-1448, -90, 90}, {-1000, -500, 500}, {-880, -580, 560}, {-700, -650, 590}, {-520, -800, 800}, {-360, -930, 860},
		{-220, -760, 640}, {-90, -330, 330}, {0, -190, 200}, {60, -270, 400}, {135, -480, 960}, {290, -700, 1140}, {430, -960, 1080}, {505, -940, 600},
		{585, -820, 520}, {660, -760, 740}, {760, -640, 640}, {860, -540, 500}, {960, -430, 430}, {1100, -270, 330}, {1300, -80, 130}, {1448, 0, 10}};
	enum { ROWS = sizeof shape / sizeof shape[0] };
	static struct nm_row t[ROWS];
	static unsigned char dry[NM_MAX * NM_MAX];
	int side[8], n0 = nm_sides(in, side), n1 = in->players - n0, big = nm_half >= 34 * NM_U;
	int pn = nm_rnd(-40, 40) + nm_scale(nm_lean) + (in->players > 1 && nm_parties(in) < 3 ? 420 * (n0 - n1) / in->players : 0), margin = nm_maxi(nm_scale(3 * NM_U), 60);
	struct nm_cut cut[3];
#define NM_NORTH(v) (-NM_CORNER + ((v) + NM_CORNER) * (pn + NM_CORNER) / NM_CORNER) /* a row of the table on this map */
#define NM_SOUTH(v) (pn + (v) * (NM_CORNER - pn) / NM_CORNER)
	for (int i = 0; i < ROWS; i++) {
		int j = shape[i].p == 0 ? 14 : 44;
		t[i].p = shape[i].p, t[i].w = (short)(shape[i].w + nm_rnd(-j, j)), t[i].e = (short)(shape[i].e + nm_rnd(-j, j));
	}
	nm_fill(0);
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int ux = x * NM_U + 8, uy = y * NM_U + 8, p, q, v, room;
			nm_pq(ux, uy, &p, &q);
			room = NM_CORNER - nm_abs(p) - margin;
			p += nm_noise(nm_salt + 11, ux, uy, 13) * 46 / 1024, q += nm_noise(nm_salt, ux, uy, 9) * 80 / 1024;
			v = p <= pn ? (p + NM_CORNER) * NM_CORNER / (pn + NM_CORNER) - NM_CORNER : (p - pn) * NM_CORNER / (NM_CORNER - pn);
			if (v < -1020 || (q > nm_maxi(nm_coast_at(t, ROWS, v, 0), -room) && q < nm_min(nm_coast_at(t, ROWS, v, 1), room)))
				nm_o->land[y * nm_w + x] = 1;
			nm_zone[y * nm_w + x] = (unsigned char)(v > -900 && v < -110 ? 1 : v > 110 && v < 840 ? 2 : 0);
			nm_look(x, y, v < -900 ? 3400 : v < 0 ? -v * 2600 / 900 + 500 : 500 - v * 2);
			dry[y * nm_w + x] = v > 880 && nm_noise1(nm_salt + 5, ux, uy, 3) > -380;
		}
	if (big) { /* islands off the west coast and before the bay in the east; a lake inland */
		struct nm_cut a = nm_from_pq(NM_SOUTH(120), -760 + nm_rnd(-40, 40)), b = nm_from_pq(NM_SOUTH(500), 800 + nm_rnd(-30, 30));
		nm_disc(a.x, a.y, nm_rnd(38, 52), 1, 14), nm_disc(b.x, b.y, nm_rnd(34, 46), 1, 12);
		a = nm_from_pq(NM_SOUTH(480), nm_rnd(0, 120));
		if (nm_half >= 42 * NM_U)
			nm_disc(a.x, a.y, nm_rnd(34, 44), 0, 8);
	}
	/* the wall: from sea to sea, one gate or two */
	int pw = NM_NORTH(-945), kw = nm_draw(0, pw, -(NM_CORNER + pw), pw, NM_CORNER + pw, 26), gates = big ? 2 : 1;
	for (int i = 0; i < gates; i++)
		cut[i] = nm_line[nm_clamp(kw * (gates == 1 ? 50 : i ? 69 : 31) / 100 + nm_rnd(-kw / 25, kw / 25), 0, kw - 1)];
	nm_range(kw, cut, gates, 38, 28, 20);
	/* the ridge before the dry south: two passes */
	int ps = NM_SOUTH(885), ks = nm_draw(0, ps + 30, -(NM_CORNER - ps), ps - 20, NM_CORNER - ps, 40);
	cut[0] = nm_line[nm_clamp(ks * nm_rnd(31, 37) / 100, 0, ks - 1)], cut[1] = nm_line[nm_clamp(ks * nm_rnd(63, 69) / 100, 0, ks - 1)];
	nm_range(ks, cut, 2, 40, 26, 30);
	for (int y = 0; y < nm_h; y++) /* the dry south: few woods, but room for the ridge's mountains */
		for (int x = 0; x < nm_w; x++) {
			int ok = dry[y * nm_w + x];
			for (int j = -4; j <= 4 && ok; j++)
				for (int i = -4; i <= 4 && ok; i++)
					ok = !nm_in_map(x + i, y + j) || !(nm_o->mark[(y + j) * nm_w + x + i] & NM_WALL);
			if (ok)
				nm_o->mark[y * nm_w + x] |= NM_KEEP;
		}
	nm_hills(NM_SOUTH(285), 850, 140, 230, nm_clamp(nm_half * 2 / NM_U / 2, 16, 45), 40);
	for (int y = 0; y < nm_h; y++) /* the mountains in the east: no starts among them */
		for (int x = 0; x < nm_w; x++) {
			int p, q;
			nm_pq(x * NM_U + 8, y * NM_U + 8, &p, &q);
			if (q > 620 && p > NM_SOUTH(110) && p < NM_SOUTH(420))
				nm_zone[y * nm_w + x] = 0;
		}
	nm_despeck(16, 14);
	nm_spots();
	nm_zone_land();
	nm_o->sea = 1;
	return nm_spread(in, side, 0);
#undef NM_NORTH
#undef NM_SOUTH
}

/* Mostly land with a sea in the west: a long mountain chain from north to south with a few passes, east of it a great river
 * with fords and beyond it a great forest, in the south-east a barren land ringed by mountains with a gate. Two teams: one
 * west, one east of the chain */
static int nm_westsea(const struct nm_in *in)
{
	static const struct nm_row shape[] = {{-1448, -100, 0}, {-1150, -190, 0}, {-960, -400, 0}, {-760, -680, 0}, {-600, -860, 0}, {-430, -900, 0}, {-330, -680, 0},
		{-260, -650, 0}, {-160, -860, 0}, {20, -1010, 0}, {180, -880, 0}, {330, -800, 0}, {450, -790, 0}, {560, -640, 0}, {640, -420, 0}, {700, -160, 0}, {760, 20, 0},
		{880, 110, 0}, {1100, 150, 0}, {1448, 60, 0}};
	enum { ROWS = sizeof shape / sizeof shape[0] };
	static struct nm_row t[ROWS];
	int side[8], n0 = nm_sides(in, side), n1 = in->players - n0, big = nm_half >= 34 * NM_U, little = nm_half < 28 * NM_U;
	int qc = -80 + nm_rnd(-30, 30) + nm_scale(nm_lean) + (in->players > 1 && nm_parties(in) < 3 ? 380 * (n0 - n1) / in->players : 0); /* the chain: west of it lies the first side */
	int qr = qc + nm_maxi(190, nm_scale(8 * NM_U)), wide = nm_clamp(nm_half / 22, 26, 36), qf = qr + 220;
	struct nm_cut cut[4];
	for (int i = 0; i < ROWS; i++)
		t[i].p = shape[i].p, t[i].w = (short)(shape[i].w - 70 + nm_rnd(-40, 40)), t[i].e = 0;
	nm_fill(1);
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int ux = x * NM_U + 8, uy = y * NM_U + 8, p, q, wp, wq, line, look;
			nm_pq(ux, uy, &p, &q);
			wp = p + nm_noise(nm_salt + 11, ux, uy, 12) * 50 / 1024, wq = q + nm_noise(nm_salt, ux, uy, 8) * 90 / 1024;
			if (wq < nm_coast_at(t, ROWS, wp, 0))
				nm_o->land[y * nm_w + x] = 0;
			line = p < 250 ? qc : p < 470 ? qc + (qr + 40 - qc) * (p - 250) / 220 : p < 720 ? qr + 40 + (60 - qr - 40) * (p - 470) / 250 : -2000;
			nm_zone[y * nm_w + x] = (unsigned char)(p > 780 ? 0 : q < line ? 1 : 2);
			look = q < qc ? 200 - p / 4 : 900 - p / 6; /* green in the west, rougher in the east, bare in the south-east */
			if (p > 390 && q > 420 && !little)
				look = 3500;
			else if (p > 700)
				look = 2300;
			nm_look(x, y, look);
			/* the great forest: thick woods with ways between them */
			int fp = (p + 330) * 1000 / 320, fq = (q - qf) * 1000 / 145, in_it = fp * fp / 1000 + fq * fq / 1000 < 1000 + nm_noise1(nm_salt + 19, ux, uy, 6) / 4;
			if (in_it) {
				nm_zone[y * nm_w + x] = 0;
				if (nm_noise1(nm_salt + 23, ux, uy, 3) > -330)
					nm_o->mark[y * nm_w + x] = NM_WALL;
			}
		}
	if (!little) { /* the ringed land: from the map's edge round to the map's edge, a gate at its north-west corner */
		int pa = 420, pb = 830, qa = 460, k = nm_draw(0, pa, NM_CORNER - pa, pa, qa + 70, 30), corner;
		k = nm_draw(k, pa, qa + 70, pa + 80, qa, 0), corner = k - 1;
		k = nm_draw(k, pa + 80, qa, pb, qa, 24);
		k = nm_draw(k, pb, qa, pb, NM_CORNER - pb, 20);
		cut[0] = nm_line[corner - 3];
		for (int y = 0; y < nm_h; y++) /* nobody starts inside, or south of it */
			for (int x = 0; x < nm_w; x++) {
				int p, q;
				nm_pq(x * NM_U + 8, y * NM_U + 8, &p, &q);
				if (p > pa - 60 && q > qa - 60)
					nm_zone[y * nm_w + x] = 0;
			}
		nm_range(k, cut, 1, 42, 27, 45);
		struct nm_cut v = nm_from_pq(610, 640); /* the volcano */
		nm_mark(v.x, v.y, 34, NM_WALL, 0), nm_peak(v.x, v.y, 3);
	}
	if (!little) { /* the river, from the north down to the sea in the south-west; fords */
		int k = nm_draw(0, -800, qr + 30, 240, qr, 34);
		k = nm_draw(k, 240, qr, 470, qr + 40, 10), k = nm_draw(k, 470, qr + 40, 800, 40, 20);
		int fords = 3;
		for (int i = 0; i < k; i++) {
			int ford = 0;
			for (int f = 0; f < fords; f++) {
				int d = nm_abs(i - k * (2 * f + 1) / (2 * fords)) * 10;
				ford |= d < 36 + wide;
			}
			if (ford)
				nm_mark(nm_line[i].x, nm_line[i].y, 34, NM_KEEP, 0);
			else
				nm_disc(nm_line[i].x, nm_line[i].y, wide, 0, 6);
		}
		struct nm_cut l = nm_from_pq(-60, 1230); /* an inland sea in the east */
		nm_disc(l.x, l.y, nm_maxi(nm_half * 8 / 100, 40), 0, 14);
	}
	/* the chain, its north end at the map's edge, its south end open: two or three passes */
	int k = nm_draw(0, -(NM_CORNER - nm_abs(qc)), qc, 250, qc, 34), passes = big ? 3 : 2;
	for (int i = 0; i < passes; i++)
		cut[i] = nm_line[nm_clamp(k * (passes == 3 ? 30 + 26 * i : 40 + 32 * i) / 100 + nm_rnd(-k / 30, k / 30), 0, k - 1)];
	nm_range(k, cut, passes, 42, 26, 40);
	if (big) { /* a second range in the south, west of the river; hills on the west coast; a lone mountain in the north-east */
		k = nm_draw(0, 455, -600, 480, nm_min(qr - 130, 120), 30);
		cut[0] = nm_line[k / 2];
		nm_range(k, cut, 1, 42, 25, 35);
		nm_hills(-480, -760, 130, 70, 3, 10);
		nm_hills(-610, qf + 200, 30, 30, 1, 100);
	}
	nm_despeck(16, 14);
	nm_spots();
	nm_zone_land();
	nm_o->sea = 1;
	return nm_spread(in, side, 1);
}

/* ---- 2026-12-23, five new ones and Great Divide made anew. u: from one side to the other, v: across it (nm_uv, units) */
static void nm_to_uv(int a0, int x, int y, int *u, int *v) /* of a tile's middle */
{
	int c = nm_cos(a0), s = nm_sin(a0), dx = x * NM_U + 8 - nm_cx, dy = nm_cy - y * NM_U - 8;
	*u = NM_FIX(dx * c + dy * s), *v = NM_FIX(-dx * s + dy * c);
}
/* place k of a side's players in a random order: turned, so a team's first player is not always at the same end */
static void nm_order(const struct nm_in *in, const int *side, int *place, int *count)
{
	int turn[2] = {nm_rnd(0, 7), nm_rnd(0, 7)};
	count[0] = count[1] = 0;
	for (int i = 0; i < in->players; i++)
		place[i] = count[side[i]]++;
	for (int i = 0; i < in->players; i++)
		place[i] = (place[i] + turn[side[i]]) % count[side[i]];
}

/* Great Divide: one broad mountain range across the map; the only way through is a pass in the middle, a funnel from
 * either side: wide where one comes in, about six tiles where it is narrowest. Teams on either side */
static int nm_divide(const struct nm_in *in)
{
	if (nm_parties(in) > 2)
		return nm_spokes(in, 1);
	int a0 = nm_rnd(0, 1023), side[8], n0 = nm_sides(in, side), n1 = in->players - n0, ph = nm_rnd(0, 1) * 512;
	int amp = nm_half * nm_rnd(4, 8) / 100, thick = nm_maxi(nm_half * 23 / 100, 4 * NM_U + 8), narrow = 50, mouth = nm_maxi(nm_half * 29 / 100, 2 * narrow);
	int shift = in->players > 1 ? nm_half * (n1 - n0) * 45 / (100 * in->players) : 0;
	nm_fill(1);
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int u, v, ux = x * NM_U + 8, uy = y * NM_U + 8;
			nm_to_uv(a0, x, y, &u, &v);
			int calm = nm_min(nm_abs(v), nm_half / 2) * 2; /* the range swings, but lies straight at the pass */
			u = nm_abs(u - shift - nm_sin(ph + v * 1024 / (nm_half * 2)) * amp / 4096 * calm / nm_half);
			if (u >= thick + nm_noise(nm_salt, ux, uy, 7) * thick / 4 / 1024)
				continue;
			int open = narrow + (mouth - narrow) * nm_min(u * 256 / thick, 256) / 256 * nm_min(u * 256 / thick, 256) / 256;
			open += nm_noise(nm_salt + 3, ux, uy, 5) * nm_min(u, thick) / thick * 26 / 1024; /* ragged, but never at the narrowest place */
			nm_o->mark[y * nm_w + x] = nm_abs(v) < open ? NM_KEEP : NM_WALL;
		}
	nm_massif(45);
	nm_side_starts(in, a0, side, n0, shift, 54);
	nm_o->sea = 0;
	return 1;
}

/* Twin Lakes: a long lake behind either side, at the map's edge, full of fish. They are not connected, and nobody can walk
 * round behind one: a side's boats are safe until its land falls. All of a side live along its shore */
static int nm_shore(int v, int reach, int deep) /* how far from the middle the water begins: the shore bends to the map's edge at both ends */
{
	int e = nm_min(nm_abs(v) * 256 / reach, 400);
	e = e * e / 256, e = (e * e / 256 + e) / 2;
	return nm_half - deep + deep * e / 256;
}
/* more than two parties: a lake of its own behind each, so nobody shares his water with an enemy */
static int nm_lakes(const struct nm_in *in)
{
	int n = in->players, a0 = nm_rnd(0, 1023), deep = nm_half * (n <= 6 ? 26 : 22) / 100, back = nm_maxi(nm_half * (n <= 6 ? 19 : 16) / 100, 5 * NM_U), rough = nm_clamp(nm_half / 14, 16, 48);
	nm_fill(1);
	nm_seats(in);
	for (int e = 0; e < nm_edges; e++) {
		int from = (e ? nm_edge[e - 1] : nm_edge[nm_edges - 1] - n) + 1, to = nm_edge[e], mid = a0 + (from + to) * 512 / n;
		int half = (to - from + 1) * 512 / n - 58 * 163 / (nm_half * 9 / 10); /* land between two lakes: seven tiles at the map's edge */
		for (int a = -half; a <= half; a += 2) {
			int c = nm_abs(nm_cos(mid + a)), s = nm_abs(nm_sin(mid + a)), end = nm_half * 4096 / nm_maxi(c, s) + NM_U, b = nm_abs(a) * 256 / nm_maxi(half, 1);
			b = b * b / 256, b = (b * b / 256 + b) / 2;
			for (int r = nm_half - deep + deep * b / 256 + nm_noise1(nm_salt, (a + 512) * nm_half / 163, e * 512, 7) * rough / 1024; r < end; r += 10) {
				int x, y;
				nm_polar(mid + a, r, &x, &y);
				nm_disc(x, y, 12, 0, 0);
			}
		}
	}
	nm_around(in, a0, nm_half - deep - back);
	nm_o->sea = 1;
	nm_despeck(16, 20);
	return 1;
}
static int nm_twinlakes(const struct nm_in *in)
{
	if (nm_parties(in) > 2)
		return nm_lakes(in);
	int a0 = nm_rnd(0, 3) * 256, side[8], place[8], count[2], n0 = nm_sides(in, side), m = nm_maxi(n0, in->players - n0);
	int reach = nm_half * (m <= 1 ? 62 : m == 2 ? 76 : m == 3 ? 92 : 102) / 100, deep = nm_maxi(nm_half * 33 / 100, 7 * NM_U), rough = nm_clamp(nm_half / 14, 16, 48);
	nm_fill(1);
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int u, v, ux = x * NM_U + 8, uy = y * NM_U + 8;
			nm_to_uv(a0, x, y, &u, &v);
			if (nm_abs(u) > nm_shore(v, reach, deep) + nm_noise(nm_salt, ux, uy, 8) * rough / 1024)
				nm_o->land[y * nm_w + x] = 0;
		}
	nm_order(in, side, place, count);
	for (int i = 0; i < in->players; i++) { /* all equally far from the water */
		int d = side[i], c = count[d], k = place[i], wide = nm_half * (c <= 2 ? 42 : c == 3 ? 66 : 74) / 100;
		int v = c > 1 ? (2 * k - c + 1) * wide / (c - 1) : 0;
		int u = nm_shore(v, reach, deep) - nm_maxi(nm_half * 21 / 100, 5 * NM_U) - (c > 4 && (k & 1) ? nm_half * 28 / 100 : 0);
		struct nm_cut p = nm_uv(a0, d ? -u : u, v);
		nm_start(p.x, p.y);
		nm_side_of[i] = d;
	}
	nm_two = 1;
	nm_o->by_player = 1;
	nm_o->sea = 1;
	nm_despeck(16, 20);
	return 1;
}

/* Three Lanes: the two sides in opposite corners, two ridges between them make three long ways; a hole in the middle of
 * each ridge (two on the largest maps).
 * The other two corners are mountains, so the outer ways are lanes too */
/* more than two parties: a ridge before the border of every two neighbours, so everyone still has three ways out: along the map's edge to either
 * neighbour, and through the middle */
static int nm_lanes_round(const struct nm_in *in)
{
	int n = in->players, a0 = nm_rnd(0, 1023), thick = nm_clamp(nm_half * 5 / 100, 26, 38), at = nm_half * 47 / 100;
	nm_fill(1);
	nm_seats(in);
	int wide = nm_min(nm_slice * 512 / n * 54 / 100, 110);
	for (int e = 0; e < nm_edges; e++) {
		int a = nm_border(in, a0, nm_edge[e]), ph = nm_rnd(0, 1023), k = 0, holes = 6434 * at / 1024 * 2 * wide / 1024 > 19 * NM_U;
		struct nm_cut cut;
		for (int b = -wide; b <= wide && k < 900; b += 2) /* bowed: its ends lie a little nearer to the players */
			nm_polar(a + b, at + nm_half * 6 / 100 * nm_abs(b) / wide + nm_sin(ph + b * 6) * nm_half / 60 / 4096, &nm_line[k].x, &nm_line[k].y), k++;
		cut = nm_line[k / 2];
		nm_range(k, &cut, holes, 40, thick, 45);
	}
	for (int y = 0; y < nm_h; y++) /* mountains at the map's edge between two neighbours, where there is a corner */
		for (int x = 0; x < nm_w; x++) {
			int dx = x * NM_U + 8 - nm_cx, dy = nm_cy - y * NM_U - 8, d = nm_dist(dx, dy);
			if (d < nm_half * 104 / 100 + nm_noise(nm_salt, x * NM_U + 8, y * NM_U + 8, 6) * nm_half / 14 / 1024)
				continue;
			for (int e = 0; e < nm_edges; e++) {
				int a = nm_border(in, a0, nm_edge[e]), c = nm_cos(a), s = nm_sin(a);
				if (NM_FIX(dx * c + dy * s) > 0 && nm_abs(NM_FIX(-dx * s + dy * c)) < 6434 * d / 1024 / n / 4 - (nm_half * 160 / 100 - d) / 2 + nm_noise(nm_salt + 9, x * NM_U + 8, y * NM_U + 8, 5) * 40 / 1024)
					nm_o->mark[y * nm_w + x] = NM_WALL;
			}
		}
	nm_massif(45);
	nm_spots();
	nm_around(in, a0, nm_half * 79 / 100);
	nm_o->sea = 0;
	return 1;
}
static int nm_lanes(const struct nm_in *in)
{
	if (nm_parties(in) > 2)
		return nm_lanes_round(in);
	int a0 = nm_rnd(0, 3) * 256 + 128, side[8], place[8], count[2], big = nm_half >= 48 * NM_U;
	int n0 = nm_sides(in, side), crowd = nm_maxi(n0, in->players - n0), more = 2 * n0 - in->players, to = nm_half * (nm_abs(more) > 1 || (crowd > 2 && nm_half < 24 * NM_U) ? 42 : 54) / 100;
	/* uneven sides: the ridges stand nearer to the smaller one, and the larger one comes out of its corner after them */
	int off = nm_abs(more) > 1 ? nm_half * more * 36 / (100 * in->players) : 0;
	struct nm_cut cut[2];
	nm_fill(1);
	for (int d = -1; d <= 1; d += 2) {
		int k = 0, ph = nm_rnd(0, 1023);
		for (int u = -to; u <= to && k < 900; u += 8) { /* bowed outwards; alike for both sides (u and -u) */
			int v = nm_half * 30 / 100 + nm_half * 17 / 100 * (to / 4 * (to / 4) - u / 4 * (u / 4)) / (to / 4 * (to / 4));
			v += nm_sin(ph + nm_abs(u) * 1024 / (nm_half * 2 / 3)) * nm_half / 50 / 4096;
			nm_line[k++] = nm_uv(a0, u - off, d * v);
		}
		if (big)
			cut[0] = nm_line[k * 29 / 100], cut[1] = nm_line[k - 1 - k * 29 / 100];
		else
			cut[0] = nm_line[k / 2];
		nm_range(k, cut, big ? 2 : 1, 40, nm_clamp(nm_half * 5 / 100, 26, 38), 45);
	}
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int u, v;
			nm_to_uv(a0, x, y, &u, &v);
			if (nm_abs(v) > nm_half * 98 / 100 + nm_noise(nm_salt, x * NM_U + 8, y * NM_U + 8, 6) * nm_half / 14 / 1024)
				nm_o->mark[y * nm_w + x] = NM_WALL;
		}
	nm_massif(45);
	nm_spots();
	nm_order(in, side, place, count);
	for (int i = 0; i < in->players; i++) { /* in a row before the corner; the outer ones have the land of the side lanes, the inner ones more of the corner */
		int d = side[i], c = count[d], k = place[i], wide = nm_half * (c == 2 ? 35 : c == 3 ? 52 : c == 4 ? 59 : 66) / 100;
		int v = c > 1 ? (2 * k - c + 1) * wide / (c - 1) : 0, u = nm_half * 86 / 100 - nm_abs(v) * 28 / 100;
		if (c > 4) { /* a crowded corner: two rows */
			u = nm_half * 74 / 100 - nm_abs(v) * 15 / 100;
			if (k & 1)
				u = nm_min(u + nm_half * 24 / 100, nm_half * (NM_CORNER * 100 / 1024 - 13) / 100 - nm_abs(v));
		}
		if (d ? off < 0 : off > 0)
			u -= nm_abs(off) * (c > 4 && (k & 1) ? 1 : 2) / 2;
		struct nm_cut p = nm_uv(a0, d ? -u : u, v);
		nm_start(p.x, p.y);
		nm_side_of[i] = d;
	}
	nm_two = 1;
	nm_o->by_player = 1;
	nm_o->sea = 0;
	return 1;
}

/* Four Duels: a walled arena for every two enemies; a gate in every wall, and behind it a friend's arena where the teams allow it.
 * One or two players: one long arena, wild land on either side of it. Three against three: three arenas in a row, a team at each end (three
 * in a ring cannot have friends behind every wall). An odd number without two teams, or three players: a place of his own for everyone */
static int nm_duel_cost(const struct nm_in *in, const int *slot, int k) /* friends in one arena: bad; enemies on both sides of a wall: not so good */
{
	int c = 0;
	for (int i = 0; i < k; i++) {
		int a = slot[2 * i], b = slot[2 * i + 1], next = slot[(2 * i + 2) % (2 * k)];
		if (a >= 0 && b >= 0 && in->team[a] == in->team[b])
			c += 4;
		if (b >= 0 && next >= 0 && in->team[b] != in->team[next])
			c++;
	}
	return c;
}
static void nm_duel_wall(int a, int thick) /* from the middle outwards, one gate */
{
	int m = 0, ph = nm_rnd(0, 1023);
	for (int r = 0; r < nm_half * 3 / 2 && m < 900; r += 8) {
		int off = nm_sin(ph + r * 1024 / (nm_half * 3 / 4)) * nm_half / 45 / 4096 * nm_min(r, nm_half / 4) / nm_maxi(nm_half / 4, 1);
		nm_line[m++] = nm_uv(a, r, off);
	}
	struct nm_cut cut = nm_line[nm_half * 50 / 100 / 8];
	nm_range(m, &cut, 1, 40, thick, 45);
}
static int nm_duels(const struct nm_in *in)
{
	int n = in->players, side[8], place[8], count[2], n0 = nm_sides(in, side), parties = nm_parties(in), a0, thick = 27, rows = n < 3 ? 1 : n == 6 && parties == 2 && n0 == 3 ? 3 : 0;
	struct nm_cut cut[2];
	nm_order(in, side, place, count);
	nm_fill(1);
	if (rows) { /* arenas side by side, from one end of the map to the other */
		int wall = nm_half * (rows == 1 ? 40 : 34) / 100, at = nm_half * (rows == 1 ? 48 : 40) / 100;
		a0 = rows == 1 ? nm_rnd(0, 7) * 128 : nm_rnd(0, 3) * 256;
		for (int d = -1; d <= 1; d += 2) {
			int m = 0, ph = nm_rnd(0, 1023);
			for (int u = -nm_half * 3 / 2; u <= nm_half * 3 / 2 && m < 900; u += 8)
				nm_line[m++] = nm_uv(a0, u, d * (wall + nm_sin(ph + nm_abs(u) * 1024 / nm_half) * nm_half / 40 / 4096));
			cut[0] = nm_line[(nm_half * 3 / 2 - at) / 8], cut[1] = nm_line[(nm_half * 3 / 2 + at) / 8];
			nm_range(m, cut, 2, 40, thick, 45);
		}
		for (int i = 0; i < n; i++) {
			int u = nm_half * (rows == 1 ? 72 : 62) / 100, v = rows == 1 ? 0 : (place[i] - 1) * nm_half * 67 / 100;
			struct nm_cut p = nm_uv(a0, side[i] ? -u : u, v);
			nm_start(p.x, p.y);
		}
	} else if (n == 3 || (n % 2 && parties > 2)) {
		a0 = nm_rnd(0, 1023);
		nm_seats(in);
		for (int k = 0; k < n; k++)
			nm_duel_wall(nm_border(in, a0, k), thick);
		nm_around(in, a0, nm_half * 75 / 100);
	} else {
		int k = (n + 1) / 2, slot[8], best[8], cost = 1 << 20, at = 0, full = n * 100 + (n % 2 ? 35 : 0); /* one alone in his arena: it is smaller */
		for (int t = 0; t < 12 && cost; t++) { /* who stands where: any order, then two change places while that is better */
			for (int i = 0; i < 2 * k; i++)
				((volatile int *)slot)[i] = i < n ? i : -1;
			for (int i = 2 * k - 1; i > 0; i--) {
				int j = nm_rnd(0, i), x = slot[i];
				slot[i] = slot[j], slot[j] = x;
			}
			int now = nm_duel_cost(in, slot, k);
			for (int again = 1; again;) {
				again = 0;
				for (int i = 0; i < 2 * k; i++)
					for (int j = 0; j < i; j++) {
						int x = slot[i], c;
						slot[i] = slot[j], slot[j] = x;
						c = nm_duel_cost(in, slot, k);
						if (c < now)
							now = c, again = 1;
						else
							x = slot[i], slot[i] = slot[j], slot[j] = x;
					}
			}
			if (now < cost) {
				cost = now;
				for (int i = 0; i < 2 * k; i++)
					((volatile int *)best)[i] = slot[i];
			}
		}
		int px[8], py[8];
		a0 = n % 2 || k == 3 ? nm_rnd(0, 1023) : k == 2 ? nm_rnd(0, 7) * 128 : nm_rnd(0, 3) * 256;
		for (int i = 0; i < k; i++) {
			int a = best[2 * i], b = best[2 * i + 1], wide = (a >= 0 && b >= 0 ? 200 : 135) * 1024 / full, from = a0 + at * 1024 / full, lean = nm_half >= 28 * NM_U ? wide / 14 : 0;
			nm_duel_wall(from, thick);
			if (a >= 0)
				nm_polar(from + (b >= 0 ? wide / 4 - lean : wide / 2), nm_half * 75 / 100, &px[a], &py[a]);
			if (b >= 0)
				nm_polar(from + (a >= 0 ? wide * 3 / 4 + lean : wide / 2), nm_half * 75 / 100, &px[b], &py[b]);
			at += a >= 0 && b >= 0 ? 200 : 135;
		}
		for (int i = 0; i < n; i++)
			nm_start(px[i], py[i]);
	}
	for (int i = 0; i < n; i++)
		((volatile int *)nm_side_of)[i] = side[i];
	nm_spots();
	nm_o->by_player = 1;
	nm_o->sea = 0;
	return 1;
}

/* Land Rush: all start together on poor ground in the middle; around it lie walled valleys with one gate each, and
 * everything worth having is in them. As many valleys between two neighbours as in front of one, or only between them */
static int nm_rush(const struct nm_in *in)
{
	int n = in->players, k = n <= 3 ? 6 : n <= 5 ? 2 * n : n, a0 = nm_rnd(0, 1023), ring = nm_half * (nm_half < 28 * NM_U ? 74 : 68) / 100, m = 0, ph = nm_rnd(0, 1023), thick = 26;
	int first = k == n ? 512 / k : 0, half = nm_clamp(6434 * ring / 1024 / k * 27 / 100, 40, 84);
	static struct nm_cut cut[12];
	nm_fill(1);
	for (int a = 0; a < 1024; a += 4)
		nm_polar(a0 + a, ring + nm_sin(ph + a * k) * nm_half / 60 / 4096, &nm_line[m].x, &nm_line[m].y), m++;
	for (int i = 0; i < k; i++)
		cut[i] = nm_line[((first + i * 1024 / k) & 1023) / 4];
	nm_range(m, cut, k, half, thick, 30);
	for (int i = 0; i < k; i++) {
		int a = a0 + first + (2 * i + 1) * 512 / k, w = nm_rnd(0, 1023);
		m = 0;
		for (int r = ring; r < nm_half * 3 / 2 && m < 900; r += 8)
			nm_line[m++] = nm_uv(a, r, nm_sin(w + r * 1024 / nm_half) * nm_half / 50 / 4096 * nm_min(r - ring, 64) / 64);
		nm_range(m, cut, 0, 0, thick, 45);
	}
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int d = nm_dist(x * NM_U + 8 - nm_cx, y * NM_U + 8 - nm_cy);
			nm_look(x, y, d < ring ? 3300 : 300);
		}
	nm_spots();
	nm_circle(in, a0, nm_half * (n > 5 ? 49 : 46) / 100);
	nm_o->sea = 0;
	return 1;
}

/* Scarcity: open ground without a mountain or a forest; what there is of wood and metal comes from the rare resources, which
 * the style file deals out alike to every player */
static int nm_scarcity(const struct nm_in *in)
{
	nm_fill(1);
	nm_circle(in, nm_rnd(0, 1023), nm_min(nm_half * 74 / 100, nm_half - 4 * NM_U));
	nm_o->sea = 0;
	return 1;
}

static const char *const nm_name[NM_COUNT] = {"Great Divide", "Hot Gates", "Twin Lakes", "Three Lanes", "Four Duels", "Land Rush", "Scarcity", "El Dorado",
	"Mountain Fjords", "Westeros", "Middle-earth", "Isthmus", "Fjords", "Ring of Fire"}; /* the only place with these names */

/* one map: the layout, the game's own coast pass on it, the checks; again until it passes */
static void nm_make(int map, const struct nm_in *in, struct nm_out *o)
{
	static int (*const fn[NM_COUNT])(const struct nm_in *) = {nm_divide, nm_onepass, nm_twinlakes, nm_lanes, nm_duels, nm_rush, nm_scarcity, nm_eldorado,
		nm_rockfjords, nm_longland, nm_westsea, nm_isthmus, nm_fjords, nm_ring};
	/* must every start be on one land mass; the smallest share of land, in per cent of the largest */
	static const unsigned char joined[NM_COUNT] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1},
	                           fair[NM_COUNT] = {60, 60, 66, 62, 62, 70, 74, 70, 62, 72, 64, 54, 62, 70};
	nm_o = o;
	nm_w = in->w, nm_h = in->h;
	nm_cx = nm_w * NM_U / 2, nm_cy = nm_h * NM_U / 2, nm_half = nm_min(nm_cx, nm_cy);
	nm_lean = 0;
	o->parties = nm_parties(in);
	for (int t = 0; t <= NM_TRIES; t++) { /* the last ones: a crowded map gets one that is less even, rather than none */
		nm_s = in->seed ^ (unsigned)(map + 1) * 0x51ED270Bu ^ (unsigned)t * 0xA24BAED5u;
		nm_two = nm_mates = nm_level = 0;
		nm_salt = nm_u32();
		o->n = 0, o->by_player = 0, o->sea = 0, o->tries = t, o->joined = 0;
		if (t == NM_TRIES)
			break;
		nm_fill(0); /* nothing of the map made before: its marks and mountains would differ from PC to PC (found 2026-12-21) */
		if (!fn[map](in))
			continue; /* no room for the starts */
		nm_game_coast();
		if (nm_two || nm_level)
			nm_even();
		/* the asked fairness eases slowly: a crowded small map still gets the best it can have */
		if (nm_check(in, joined[map], fair[map] - t / 2, (t >= NM_STRICT) + (t >= NM_CROWD))) {
			if (!o->joined && o->sea < 3)
				o->sea = 3;
			return;
		}
	}
	nm_fill(1);
	nm_circle(in, nm_rnd(0, 1023), nm_min(nm_half * 80 / 100, nm_half - 4 * NM_U));
	o->joined = 1;
}

#endif
