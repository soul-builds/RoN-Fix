/* ------------------------------------------------------------------ IRoN's own maps (core v34)
 * Included by netproxy.c after uiscale.c (its file helpers and CreateFileW hook) and before maplist.c (whose Map Style
 * rows and Map Pool offer these maps). The user (2026-12-21): "find some interesting map ideas and add them to the game".
 * Research and the game's own map code: reverse/map-features.md sections 2 and 3; this feature: reverse/new-maps.md.
 *
 * What makes a map in the game: every PC builds it itself at the start of a match, from the map id, the size, the match
 * seed and the map's style file. All map types share their code but for one function, the layout (vtable +0x40), which
 * marks land and water and registers the start points; coast, mountains, woods, resources and fish follow in shared code
 * driven by the style file. An id the exe does not know ends in an error and a NULL map, so no new id is ever sent.
 *
 * How IRoN's maps work instead:
 *   - The lobby stays on the game's own Secret Random (map style 3), as with the Map Pool. The host's IRoN picks a seed
 *     that says which map is meant (nm_decode: a hash of the seed; 1 seed in about 490,000 names a given map and also rolls
 *     that map's stand-in), and only while every player in the room has these maps (nm_everyone, from the same PlayFab
 *     member data and at the same moment as the gameplay fixes, gameswitch.c: ":m5" after ":r5" in ronfix_ver).
 *   - At the load, every PC with IRoN reads the map from the seed it plays with anyway, when the match uses the gameplay
 *     fixes and every player has the maps: a decision all of them take alike, from the seed and the lobby's data.
 *   - Otherwise (a player without these maps), the host's seed is a plain one that rolls the stand-in, a map of the game
 *     that comes close: everybody plays that, with or without IRoN.
 *   - The map object is the stand-in's own, made by the game's factory; only its vtable pointer is changed to a copy of
 *     that vtable with IRoN's layout at +0x40 and a wrapper at +0x64 (the generator) that hands the game IRoN's style file
 *     (ronfix\maps\<NAME>.xml, written at every start) in place of the stand-in's while the map is made.
 *   - Ridges and free ground (nm_groups, at the call that adds mountains, woods and rocks): a layout's peaks are put up with
 *     the game's own mountain function, the rest of a ridge is closed with woods; passes, causeways and fords are marked
 *     in the game's map of reserved tiles meanwhile, so nothing it adds by chance can block them.
 *   - The look of the land (nm_ground): two of the maps lay the climate's four grounds themselves (snow in the north), once
 *     the game's generator is done; only the drawing reads it.
 *   - Heights (nm_groups, nm_heights): three maps have hills, cliffs and slopes of their own. Cliff tiles get the game's flag for
 *     them and the squares nobody walks on are blocked before anything is placed; the heights themselves go into the game's
 *     height field just before it sets the mountains on it and turns every steep square of such a tile into a cliff.
 *   - Recordings: the seed and the rules note are all a playback needs (gameswitch.c), so it builds the same map. Maps that are
 *     no longer offered are still made for the recordings of matches on them (nm_plays).
 * [maps] New=1 (0 = none of this: not offered, not announced; the room then plays the stand-ins). */
#include "newmap_layout.h"
#include "newmap_styles.h"

#define NM_VERSION 5   /* the maps this core makes: any change to a layout or a style that changes a map needs a new number.
                        * 1 = the first twelve, only in test versions of 2.4; 2 = sixteen, never handed out; 3 = the
                        * fourteen of 2026-12-23 (2.5: without Scarcity); 4 = Scarcity again, with metal rares all
                        * over the land; the same mountains for every player on all maps, Great Divide smaller for 2v2 (test versions of 2.6);
                        * 5 = High Ground, Mesa Labyrinth, Black Forest; Hot Gates and Isthmus no longer offered. The others as in 4 */
#define NM_STYLE 3     /* the lobby's map style that can carry one: Secret Random */
#define NM_VA_CALL 0x005AC62Eu      /* C_game_setup_init: CALL C_create_map_by_id, the only call that makes a match's map */
#define NM_VA_FACTORY 0x006A0950u
#define NM_VA_SEQUENCE 0x0068BC90u  /* C_map_generate_sequence, vtable +0x64: thiscall(players, seed, progress), ret 12 */
#define NM_VA_TEAM 0x006EC040u      /* fastcall(player object) -> team 0-7, 8 = none */
#define NM_VA_PLAYERS 0x00E3A390u   /* 8 player objects, 0x6EEC apart; byte 0 bit 0: plays */
#define NM_VTABLE 27
#define NM_VA_GROUPS_CALL 0x0068C010u /* in the generator: CALL C_terrain_groups_generate, thiscall(progress, 1), ret 8 */
#define NM_VA_GROUPS 0x006A70D0u
#define NM_VA_GOODS_CALL 0x0068C707u /* the same: CALL Map::place_resources, thiscall(players), ret 4: rare resources, fish, ruins */
#define NM_VA_GOODS 0x0068F4F0u
#define NM_VA_MOUNTAIN 0x0089C2E0u /* stdcall(template, x, y, how, spaces to mountains, woods, rocks, coast, starts): 0 = put up */
#define NM_VA_TEMPLATE 0x0089CB50u /* stdcall(size 1-3) -> the next mountain template of that size, round and round */
#define NM_VA_SHUFFLE 0x0089CA70u  /* the three lists of templates turned to a random place (the match's generator) */
#define NM_VA_HEIGHTS_CALL 0x00852700u /* Terrain::init: CALL TerrainOut::adjust_for_mountains, thiscall(0), ret 4: the height field is done but for the
                                        * mountains; after it Cliffs::init (0x00852841) makes cliffs of the steep squares */
#define NM_VA_HEIGHTS 0x008703C0u
#define NM_VA_TERRAIN 0x00C06218u  /* -> the terrain; +0x4A4 its height field: floats, one per corner of the squares, 4 * w + 1 a row */
#define NM_VA_BLOCK 0x006B4900u    /* thiscall(grid, int *x, int *y, on), ret 12: one of a tile's 4 x 4 squares blocked */

/* The game's search for a way takes the straight line to the goal for its estimate, and gives up after 50 * 64 steps, some 400 tiles: it sends the units to the
 * place nearest to the goal, by the straight line, that it has seen. In a labyrinth that is a dead end behind the wall, and the search from there sends them back: they
 * walk to and fro between the two for good (found 2026-12-24: one walk in ten from town to town; in Black Forest on some maps too). So on the maps named here the estimate
 * is what the rest of the way really costs, on the map as it is at that moment, buildings and all (nm_way_from): the search goes straight along the way, and where it
 * gives up it is on the right side of the wall. This belongs to the match and not to what this PC played before: off at every set-up (gs_at_setup: a new match, a recording, a
 * saved game, the recovery from out of sync, on every PC alike), on when the map is made. The numbers depend on nothing but the map at that moment and the goal */
#define NM_FAR (1u << NM_LABYRINTH | 1u << NM_BLACKFOREST)
#define NM_VA_APPROX 0x0046CFF0u   /* fastcall(dx, dy) -> the length of a straight way, about; the search asks for it at the four CALLs below */
static const struct { unsigned va; const char *is; } nm_way_calls[4] = {{0x00683D27u, "e8c492deff"}, {0x006844D3u, "e8188bdeff"}, {0x00684826u, "e8c587deff"}, {0x00684839u, "e8b287deff"}};
/* the stand-in: the game's map that is played when not everyone has IRoN's, one Secret Random can give */
static const unsigned char nm_base[NM_COUNT] = {6, 6, 14, 6, 10, 10, 7, 11, 9, 19, 21, 19, 14, 18, 9, 10, 8};
/* the small picture before the name in the Map Style list, the game's own ("#ICON90Old World": 84 + a map style's id) */
static const unsigned char nm_icon[NM_COUNT] = {103, 99, 98, 101, 100, 90, 91, 95, 97, 106, 104, 103, 96, 102, 93, 94, 92};

/* 2.4 shipped without the maps (0: whatever ronfix.ini says, no rows, no style files, nothing said to other players, no hook);
 * 2.5 has them. */
#define NM_SHIPPED 1
/* a map can be held back: not offered, no seed names it, its number stays its own. The user, 2026-12-24: Hot Gates was Great Divide over
 * again, Isthmus too much like Westeros. Recordings of matches on them still play */
#define NM_HELD (1u << NM_ONEPASS | 1u << NM_ISTHMUS)
#define NM_OFFERED (NM_COUNT - __builtin_popcount(NM_HELD))
static int nm_offered(int k) { return k >= 0 && k < NM_COUNT && !(NM_HELD >> k & 1); }
static int nm_enabled = 1;   /* [maps] New */
static int nm_ready;         /* this PC can make the maps: code, files and hook are as they must be */
static int nm_everyone;      /* every player in the lobby has them (gs_decide, with the gameplay fixes) */
static int nm_may;           /* the session being set up may use one (gs_needed: everyone, alone, or a playback) */
static int nm_rec_old;       /* that playback is of a match on 2.5's maps (3): the same ones as they were then, without Scarcity */
static int nm_rec_ver;       /* 0 = no playback, or one of a match on today's maps; else the maps it was played on; NM_NO_NOTE = nobody knows */
#define NM_NO_NOTE 99
static int nm_high_due;      /* the map just made has heights of its own, and they are not in the game's height field yet */
static int nm_now = -1, nm_made = -1; /* the map being made; the last one made, for the line in the match */
static int nm_redirect, nm_redirected;
static DWORD nm_say_at;
static WCHAR nm_file[2 * NM_COUNT][MAX_PATH]; /* the second half: as in 2.5 */
static int (*nm_cf_next)(DWORD *sp);
static struct nm_out nm_result;
static struct nm_in nm_input;
static void *nm_vt[NM_VTABLE + 1]; /* [0]: the word before a vtable (type information), then the 27 functions */
typedef void *(__attribute__((fastcall)) * nm_factory_fn)(int id);
typedef void(THISCALL *nm_generate_fn)(void *map, int players, int seed, int progress);
typedef void(__cdecl *nm_void_fn)(void);
typedef int(__stdcall *nm_point_fn)(const int *x, const int *y);
static nm_factory_fn nm_factory_orig;
static nm_generate_fn nm_generate_orig;
static void gs_rec_map(void); /* gameswitch.c: the match being recorded is on one of these maps */
static nm_void_fn nm_reset[3]; /* tiles, regions, tile regions */
static nm_point_fn nm_point;
typedef int(THISCALL *nm_groups_fn)(void *groups, int progress, int one);
typedef int(__stdcall *nm_mountain_fn)(int tpl, int x, int y, int how, int mounts, int woods, int rocks, int coast, int starts);
typedef int(__stdcall *nm_template_fn)(int size);
typedef void(THISCALL *nm_block_fn)(void *grid, int *x, int *y, int on);
static nm_groups_fn nm_groups_orig;
typedef int(THISCALL *nm_goods_fn)(void *map, int players);
static nm_goods_fn nm_goods_orig;
static nm_mountain_fn nm_mountain;
static nm_template_fn nm_template;
static nm_void_fn nm_shuffle;
static nm_block_fn nm_block;
typedef void(THISCALL *nm_heights_fn)(void *terrain, int a);
static nm_heights_fn nm_heights_orig;
static unsigned char **nm_terrain_pp;
static int nm_ups, nm_trees; /* the ridges of the map being made: mountains put up, tiles closed with woods */
static int nm_more, nm_share0, nm_share1; /* mountains added for the side with too few; its share before and after */
static unsigned char *nm_players;                                     /* the player objects (tests: their own) */
static unsigned char **nm_world_pp, **nm_set_pp;                      /* the map's grid 0xC06188, the game settings 0xC061EC */
static void ms_show(const char *line); /* lobbyline.c */
static unsigned ms_shown;

/* ---- what the rest of the way costs, for the game's search over tiles */
#define NM_WAYS 64
#define NM_WAY_MAX (100 * 100)  /* tiles of the game's largest map */
#define NM_WAY_FULL 100000      /* the game's extra for a tile with 13 of its 16 squares or more blocked (0x00684E50): in practice a building or a rock */
#define NM_WAY_SHUT 400000      /* a tile nobody walks on: mountain, wood, cliff */
#define NM_WAY_LAST 150000      /* on every tile but the goal: more than the last step costs. The goal is often a building, and the game looks everywhere else before it takes that step */
#define NM_WAY_NOT 0x7fffffff   /* not measured */
int nm_way_w __asm__("nm_way_w"); /* the map's width while the match is on one of the maps of NM_FAR, else 0 */
void *nm_approx __asm__("nm_approx");
static unsigned char nm_way_tile[NM_WAY_MAX]; /* the map the numbers are for: blocked squares, 0x80 = nobody walks there */
static unsigned char nm_way_side[NM_WAY_MAX]; /* of a tile with blocked squares, a bit per direction: that whole side is blocked, or (slanting) that corner */
static int nm_way_len[NM_WAYS][NM_WAY_MAX], nm_way_goal[NM_WAYS], nm_way_next;
static const signed char nm_way_dx[8] = {0, 1, 1, 1, 0, -1, -1, -1}, nm_way_dy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};

static int nm_way_cost(int tile) /* a step onto it: 32 and 20 a blocked square (8 more for a slanting one) */
{
	int full = tile & 0x7f;
	return 32 + 20 * full + (full >= 13 ? NM_WAY_FULL : 0) + (tile & 0x80 ? NM_WAY_SHUT : 0);
}
/* The step from the tile `to` onto the tile i, d = the direction from i to it, is one the units cannot make: the side they come to is blocked all along, or one of the two corners
 * they pass. The search itself knows it for its first nine steps only (0x00684E50): it leads a unit up to such a side, and only the next search leads it round */
static int nm_way_bar(int i, int to, int d)
{
	int full = nm_way_tile[i] & 0x7f;
	return full && full < 13 && ((nm_way_side[i] >> d | (d & 1 ? nm_way_side[to] >> (d ^ 4) : 0)) & 1);
}
/* From every tile to the goal. Over ground that is neither shut nor full, some 0.3 ms; the shut and full tiles beside it get their numbers too. What lies behind them is not
 * measured (NM_WAY_NOT): nm_way_fill then, which comes to the same numbers for all the others. 0 = that is not certain */
static int nm_way_flood(int *len, int goal)
{
	static int first[512], after[NM_WAY_MAX * 8]; /* 512 lists, by the length's last nine bits: no step is longer */
	static unsigned short at[NM_WAY_MAX * 8];
	const unsigned char *t = nm_way_tile;
	int w = nm_way_w, n = 1, waiting = 1;
	for (int i = 0; i < 512; i++)
		((volatile int *)first)[i] = -1;
	for (int i = 0; i < w * w; i++)
		((volatile int *)len)[i] = NM_WAY_NOT;
	len[goal] = 0, at[0] = (unsigned short)goal, after[0] = -1, first[0] = 0;
	for (int a = 0; waiting; a++)
		for (int e; (e = first[a & 511]) >= 0;) {
			int i = at[e], x = i % w, y = i / w, step;
			first[a & 511] = after[e], waiting--;
			if (len[i] != a)
				continue;
			step = a + (i == goal ? 0 : nm_way_cost(t[i]));
			for (int d = 0; d < 8; d++) {
				int nx = x + nm_way_dx[d], ny = y + nm_way_dy[d], to = ny * w + nx, b = step + (d & 1) * 8;
				if (nx < 0 || ny < 0 || nx >= w || ny >= w || ((d & 1) && (t[y * w + nx] & t[ny * w + x] & 0x80))) /* not between two shut ones */
					continue;
				if (i != goal && nm_way_bar(i, to, d))
					continue;
				if (t[to] & 0x80)
					b += NM_WAY_SHUT;
				if (b >= len[to])
					continue;
				len[to] = b;
				if (t[to] >= 13)
					continue;
				if (n >= NM_WAY_MAX * 8 || b >= NM_WAY_FULL - 1000)
					return 0;
				at[n] = (unsigned short)to, after[n] = first[b & 511], first[b & 511] = n++, waiting++;
			}
		}
	return 1;
}
static void nm_way_fill(int *len, int goal) /* all of it, 2 ms */
{
	static unsigned long long h[NM_WAY_MAX * 8 + 1];
	const unsigned char *t = nm_way_tile;
	int w = nm_way_w, n = 1;
	for (int i = 0; i < w * w; i++)
		((volatile int *)len)[i] = NM_WAY_NOT;
	len[goal] = 0, h[0] = (unsigned)goal;
	while (n) {
		unsigned long long top = h[0], k = h[--n];
		int c = 0, i = (int)(top & 0xffff), a = (int)(top >> 16), x = i % w, y = i / w, step;
		for (int d; (d = 2 * c + 1) < n; h[c] = h[d], c = d) {
			d += d + 1 < n && h[d + 1] < h[d];
			if (h[d] >= k)
				break;
		}
		h[c] = k;
		if (a != len[i])
			continue;
		step = a + (i == goal ? 0 : nm_way_cost(t[i] & 0x7f)); /* a shut one has its extra already */
		for (int d = 0; d < 8; d++) {
			int nx = x + nm_way_dx[d], ny = y + nm_way_dy[d], to = ny * w + nx, b = step + (d & 1) * 8;
			if (nx < 0 || ny < 0 || nx >= w || ny >= w || ((d & 1) && (t[y * w + nx] & t[ny * w + x] & 0x80)))
				continue;
			if (t[to] & 0x80)
				b += NM_WAY_SHUT;
			if (i != goal && nm_way_bar(i, to, d))
				b += NM_WAY_FULL;
			if (b >= len[to] || n >= NM_WAY_MAX * 8)
				continue;
			len[to] = b, k = (unsigned long long)b << 16 | (unsigned)to;
			for (c = n++; c && h[(c - 1) / 2] > k; c = (c - 1) / 2)
				h[c] = h[(c - 1) / 2];
			h[c] = k;
		}
	}
}
/* A search begins: has anything been built, or gone, since the last one? Then the numbers kept are for another map */
static void nm_way_look(const unsigned char *tiles, const unsigned short *squares, int row)
{
	int new = 0, w = nm_way_w;
	for (int i = 0; i < w * w; i++, tiles += 0x1c) {
		int full = tiles[0x11] > 0x7f ? 0x7f : tiles[0x11];
		unsigned char t = (unsigned char)(full | (tiles[0] & 0x70 ? 0x80 : 0)), side = full > 15 ? 0xff : 0;
		if (full && full < 16) {
			const unsigned short *q = squares + i / w * 4 * row + i % w * 4, *u = q + row, *v = u + row, *z = v + row;
			side = (unsigned char)(((q[0] & q[1] & q[2] & q[3]) >> 14 & 1) | (q[3] >> 14 & 1) << 1 | ((q[3] & u[3] & v[3] & z[3]) >> 14 & 1) << 2 | (z[3] >> 14 & 1) << 3 |
			                       ((z[0] & z[1] & z[2] & z[3]) >> 14 & 1) << 4 | (z[0] >> 14 & 1) << 5 | ((q[0] & u[0] & v[0] & z[0]) >> 14 & 1) << 6 | (q[0] >> 14 & 1) << 7);
		}
		if (t != nm_way_tile[i] || side != nm_way_side[i])
			nm_way_tile[i] = t, nm_way_side[i] = side, new = 1;
	}
	for (int i = 0; new && i < NM_WAYS; i++)
		((volatile int *)nm_way_goal)[i] = -1;
}
/* The search's estimate from x, y to the goal, in the game's units (768 a tile). The search takes 60 / 768 of it: a quarter more than the way costs, so that it
 * does not look at every other way that costs the same */
int nm_way_from(int x, int y, int gx, int gy) __asm__("nm_way_from");
int nm_way_from(int x, int y, int gx, int gy)
{
	int w = nm_way_w, goal, k, from;
	x /= 768, y /= 768, gx /= 768, gy /= 768;
	x = x < 0 ? 0 : x >= w ? w - 1 : x, y = y < 0 ? 0 : y >= w ? w - 1 : y;
	gx = gx < 0 ? 0 : gx >= w ? w - 1 : gx, gy = gy < 0 ? 0 : gy >= w ? w - 1 : gy;
	goal = gy * w + gx, from = y * w + x;
	if (from == goal)
		return 0;
	for (k = 0; k < NM_WAYS && nm_way_goal[k] != goal; k++)
		;
	if (k == NM_WAYS) {
		k = nm_way_next, nm_way_next = (k + 1) % NM_WAYS;
		nm_way_goal[k] = goal;
		if (!nm_way_flood(nm_way_len[k], goal))
			nm_way_fill(nm_way_len[k], goal);
	}
	if (nm_way_len[k][from] == NM_WAY_NOT)
		nm_way_fill(nm_way_len[k], goal);
	return nm_min(nm_way_len[k][from], 20 * NM_WAY_FULL) * 16 + NM_WAY_LAST * 64 / 5;
}
int nm_way_begin(int x, int y, int gx, int gy) __asm__("nm_way_begin");
int nm_way_begin(int x, int y, int gx, int gy)
{
	const unsigned char *w = *nm_world_pp;
	if (*(const int *)w == nm_way_w && *(const int *)(w + 4) == nm_way_w) /* else it is not the map that was made: never past its end */
		nm_way_look(*(unsigned char *const *)(w + 0x134), *(unsigned short *const *)(w + 0x138), *(const int *)(w + 0x18));
	return nm_way_from(x, y, gx, gy);
}
/* in place of the four CALLs: ecx, edx = the distance both ways, the frame is the search's: +0xC the step (0x300 = over tiles), -0x44 and -0x38 the goal */
#define NM_WAY_ASK "cmpl $0, nm_way_w\n\tje 1f\n\tcmpl $0x300, 0xC(%ebp)\n\tjne 1f\n\t"
#define NM_WAY_GO(fn) "cld\n\tcall " fn "\n\taddl $16, %esp\n\tret\n1:\n\tjmp *nm_approx\n"
__attribute__((naked)) static void nm_way_first(void) /* the start: esi, edi */
{
	__asm__ volatile(NM_WAY_ASK "pushl -0x38(%ebp)\n\tpushl -0x44(%ebp)\n\tpushl %edi\n\tpushl %esi\n\t" NM_WAY_GO("nm_way_begin"));
}
__attribute__((naked)) static void nm_way_step(void) /* a tile beside one looked at: edi -> its x, y */
{
	__asm__ volatile(NM_WAY_ASK "pushl -0x38(%ebp)\n\tpushl -0x44(%ebp)\n\tpushl 4(%edi)\n\tpushl (%edi)\n\t" NM_WAY_GO("nm_way_from"));
}
__attribute__((naked)) static void nm_way_near(void) /* given up, which place is nearest: eax -> x, y; ecx, edx = from the goal to it */
{
	__asm__ volatile(NM_WAY_ASK "pushl 4(%eax)\n\tsubl %edx, (%esp)\n\tpushl (%eax)\n\tsubl %ecx, (%esp)\n\tpushl 4(%eax)\n\tpushl (%eax)\n\t" NM_WAY_GO("nm_way_from"));
}
static void nm_way_off(void)
{
	if (nm_way_w)
		logline("MAPS the game's search for a way is the game's own again");
	nm_way_w = 0;
}
static void nm_way_on(int k, const unsigned char *w) /* the map k is finished */
{
	int size = *(const int *)w;
	if (!(NM_FAR >> k & 1) || nm_rec_ver == 3 || nm_rec_ver == 4) /* not in the matches of 2.5 */
		return;
	if (!nm_approx || size != *(const int *)(w + 4) || size * size > NM_WAY_MAX) {
		logline("MAPS WARNING: the game's search for a way could not be helped on this map: other PCs may go out of sync with this one");
		return;
	}
	for (int i = 0; i < NM_WAYS; i++)
		((volatile int *)nm_way_goal)[i] = -1;
	nm_way_next = 0, nm_way_w = size;
	logline("MAPS the game's search for a way knows this map's ways");
}

/* ---- the seed names the map */
static unsigned nm_mix(unsigned s)
{
	s = (s ^ (s >> 16)) * 0x7FEB352Du;
	s = (s ^ (s >> 15)) * 0x846CA68Bu;
	return s ^ (s >> 16);
}
/* which of IRoN's maps a seed names, -1 = none; *open: chosen by name in the lobby (not out of the Map Pool) */
static int nm_names(unsigned seed, int *open)
{
	unsigned h = nm_mix(seed);
	int k = (int)(h >> 18 & 31);
	if (h >> 23 != 0x16D || k >= NM_COUNT)
		return -1;
	if (open)
		*open = (int)(h >> 17 & 1);
	return k;
}
static int nm_decode(unsigned seed, int *open) /* one that is offered */
{
	int k = nm_names(seed, open);
	return nm_offered(k) ? k : -1;
}
/* a recording's note says which maps it was played on: can this PC make them? */
static int nm_rec(int maps)
{
	nm_rec_old = maps == 3, nm_rec_ver = maps == 3 || maps == 4 ? maps : 0;
	return maps == NM_VERSION || nm_rec_ver;
}
/* is map k one for the match being set up? In 3 and 4 there were fourteen, Hot Gates and Isthmus among them, in 3 without Scarcity */
static int nm_plays(int k)
{
	if (nm_rec_ver == NM_NO_NOTE)
		return k >= 0;
	return nm_rec_ver ? k >= 0 && k <= NM_RING && !(nm_rec_ver == 3 && k == NM_SCARCITY) : nm_offered(k);
}
/* the style file of a map */
static int nm_xml(int k) { return nm_rec_old ? NM_COUNT + k : k; }
/* the stand-in rolled from the same seed is the right one (id: the game's roll) */
static int nm_fits(int k, int id) { return id == nm_base[k]; }

static int ml_roll(unsigned seed, int team, int predraw); /* maplist.c: the game's roll */
static unsigned ml_rand32(void);
/* a seed for map k; 0 = none found (does not happen) */
static unsigned nm_seed(int k, int open, int team, int predraw)
{
	unsigned x = ml_rand32() | 1;
	for (int i = 0; nm_offered(k) && i < 60000000; i++) {
		int o = 0;
		x ^= x << 13, x ^= x >> 17, x ^= x << 5;
		if (nm_decode(x, &o) == k && o == !!open && nm_fits(k, ml_roll(x, team, predraw)))
			return x;
	}
	return 0;
}

/* ---- making the map */
static int nm_i32(const unsigned char *p) { return *(const int *)p; }
static int nm_file_ok(int k); /* the style file is there and right, or written now */
/* the lobby team of an active player, -1 = none. The game's own function (0x006EC040) gives a player without a team his own
 * number, which is also a real team's: so the slot table itself, searched as that function does (slot: +0x74 flags, bit 0
 * in use; +0x77 the player's number; +0x78 his team, 8 = none). */
static int nm_team(const unsigned char *player)
{
	const unsigned char *slot = *nm_set_pp + 0x74, *hit = 0;
	for (int i = 0; i < 8; i++, slot += 0x8c)
		if ((*slot & 1) && slot[3] == *(const unsigned *)(player + 8)) {
			hit = slot;
			if (!(*(const unsigned short *)slot & 0x50))
				break;
		}
	return hit && hit[4] < 8 ? hit[4] : -1;
}
static char nm_teams[9]; /* the last map's teams, for the log */
/* +0x40, thiscall(players): land, water, start points */
static void THISCALL nm_layout(unsigned char *map, int players)
{
	unsigned char *w = *nm_world_pp, *tiles = *(unsigned char **)(w + 0x134);
	int active = 0, k = nm_now;
	nm_input.w = nm_i32(w), nm_input.h = nm_i32(w + 4), nm_input.players = nm_clamp(players, 1, 8), nm_input.seed = *(unsigned *)(*nm_set_pp + 0x10);
	for (int i = 0; i < 8; i++)
		nm_input.team[i] = -1 - i;
	for (int i = 0; i < 8; i++) {
		unsigned char *p = nm_players + i * 0x6eec;
		if (!(*p & 1) || active >= 8)
			continue;
		int t = nm_team(p);
		nm_input.team[active] = t >= 0 ? t : -1 - active;
		active++;
	}
	for (int i = 0; i < 8; i++) /* for the log: a letter per player, x = without a team */
		nm_teams[i] = i >= active ? 0 : nm_input.team[i] < 0 ? 'x' : (char)('a' + nm_input.team[i]);
	nm_old = nm_rec_old;
	nm_make(k, &nm_input, &nm_result);
	nm_old = 0;
	if (nm_result.by_player && active != nm_input.players)
		nm_result.by_player = 0; /* not one point per active player: dealt around the circle, as the game's own land maps */
	for (int i = 0; i < 3; i++) /* as the game's own layouts begin: every tile land (0), no regions, no points */
		nm_reset[i]();
	for (int i = 0; i < nm_input.w * nm_input.h; i++)
		*(unsigned short *)(tiles + i * 0x1c + 2) = nm_result.land[i] ? 0 : 2;
	*(int *)(map + 0x2ec) = !nm_result.by_player; /* 1: the points are dealt in the game's order; 0: point k to the k-th player */
	*(int *)(map + 0x48) = nm_result.sea;         /* the style file's SEA_MAP, here from the map as it came out */
	for (int i = 0; i < nm_result.n; i++)
		nm_point(&nm_result.x[i], &nm_result.y[i]);
}

/* the ridges: a mountain on every spot of the layout that takes one (the asked size, else smaller), then woods on what is
 * left of the ridge, as the game marks a forest tile (C_place_terrain_feature_by_mode 0x006A2AB0, case 4) */
static void nm_ridges(unsigned char *w)
{
	unsigned char *tiles = *(unsigned char **)(w + 0x134);
	nm_shuffle();
	for (int i = 0; i < nm_result.peaks; i++) {
		int up = 0;
		for (int size = nm_result.size[i]; size >= 1 && !up; size--) {
			int first = nm_template(size), t = first;
			for (int k = 0; k < 6 && !up; k++) {
				up = !nm_mountain(t, nm_result.px[i], nm_result.py[i], 2, 0, 0, 0, 1, 0);
				if (!up && (t = nm_template(size)) == first)
					break;
			}
		}
		nm_ups += up;
	}
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			unsigned char *t = tiles + (y * nm_w + x) * 0x1c;
			int edge = !x || !y || x == nm_w - 1 || y == nm_h - 1;
			int beach = (*(unsigned short *)t & 0x17c) == 4;
			if (!(nm_result.mark[y * nm_w + x] & NM_WALL) || ((*(unsigned short *)t & 0x17c) && !beach) || t[2])
				continue;
			if (!edge && !beach) /* the game never puts woods on the map's edge or a beach: there the way is only blocked */
				*(unsigned short *)t = (unsigned short)((*(unsigned short *)t & 0xffc3) | 0x20), nm_trees++;
			for (int k = 0; k < 16; k++) {
				int sx = x * 4 + (k & 3), sy = y * 4 + (k >> 2);
				nm_block(w, &sx, &sy, 1);
			}
		}
}
/* the tiles as they are now, for nm_level_hills */
static const unsigned char *nm_tiles_now(void)
{
	static unsigned char now[NM_MAX * NM_MAX];
	const unsigned char *t = *(unsigned char **)(*nm_world_pp + 0x134);
	for (int i = 0; i < nm_w * nm_h; i++, t += 0x1c) {
		int f = *(const unsigned short *)t;
		now[i] = f & 0x10 ? NM_HILL : (f & 0x68) || ((t[2] == 1 || t[2] == 2) && !(f & 0x100)) ? NM_SHUT : 0;
	}
	return now;
}
/* one more mountain, two tiles off the others and the beach (tight: one), one off woods and rocks: people get around it */
static int nm_put_hill(int x, int y, int size, int tight)
{
	int first = nm_template(size), t = first;
	for (int k = 0; k < 12; k++) {
		if (!nm_mountain(t, x, y, 2, 2 - tight, 1, 1, 2 - tight, 0))
			return 1;
		if ((t = nm_template(size)) == first)
			break;
	}
	return 0;
}
/* Is this tile of a pass the outermost one, beside the ridge, with ground to keep free behind it? The game keeps a mountain a whole tile away
 * from reserved ground, so with these reserved no mountain ever came up beside a pass, only woods (found 2026-12-24). While the ridges are
 * put up they are not; the ones behind them still keep every mountain out of the pass. */
static int nm_pass_rim(int x, int y)
{
	int wall = 0, behind = 0;
	for (int d = 0; d < 8; d++) {
		int nx = x + nm_dx[d], ny = y + nm_dy[d], beside = 0;
		if (!nm_in_map(nx, ny))
			continue;
		wall |= nm_result.mark[ny * nm_w + nx] & NM_WALL;
		if (!(nm_result.mark[ny * nm_w + nx] & NM_KEEP))
			continue;
		for (int e = 0; e < 8; e++)
			if (nm_in_map(nx + nm_dx[e], ny + nm_dy[e]))
				beside |= nm_result.mark[(ny + nm_dy[e]) * nm_w + nx + nm_dx[e]] & NM_WALL;
		behind |= !beside;
	}
	return wall && behind;
}
/* the layout's cliffs and rocks, before the game places anything: a cliff tile gets the flag by which Cliffs::init finds it later, the
 * squares on it and beside it (and the tops nobody gets to) are blocked now. Rocks as in C_place_terrain_feature_by_mode, case 6: a flag */
static void nm_cliffs(unsigned char *w)
{
	unsigned char *tiles = *(unsigned char **)(w + 0x134);
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int i = y * nm_w + x, m = nm_result.mark[i];
			unsigned short *f = (unsigned short *)(tiles + i * 0x1c);
			if (m & NM_CLIFF)
				*f |= 0x40;
			else if ((m & NM_ROCK) && !(*f & 0x17c))
				*f = (unsigned short)((*f & 0xffc3) | 8);
			for (int k = 0; k < 16; k++) {
				int sx = x * 4 + (k & 3), sy = y * 4 + (k >> 2);
				if (nm_result.shut[sy * 4 * nm_w + sx])
					nm_block(w, &sx, &sy, 1);
			}
		}
}
/* the CALL that adds mountains, woods and rocks: the ridges first; the ground to keep free is reserved meanwhile, in the
 * bit map in which the game marks the start points (world +0xF8, one bit a tile). Then the same mountains for every side */
static int THISCALL nm_groups(void *groups, int progress, int one)
{
	static unsigned char kept[NM_MAX * NM_MAX / 8];
	unsigned char *w = nm_world_pp ? *nm_world_pp : 0;
	if (nm_now < 0 || !w)
		return nm_groups_orig(groups, progress, one);
	volatile unsigned char *bits = *(unsigned char **)(w + 0xf8);
	int bytes = nm_i32(w + 0xf4), n = nm_w * nm_h;
	for (int i = 0; i < n / 8 + 1 && i < (int)sizeof kept; i++)
		((volatile unsigned char *)kept)[i] = 0;
	nm_ups = nm_trees = nm_more = 0, nm_share0 = nm_share1 = 100;
	if (nm_result.rise)
		nm_cliffs(w);
	for (int rims = nm_rec_old; rims < 2; rims++) { /* on 2.5's maps all of it at once, as it was */
		for (int i = 0; i < n && bits && i >> 3 < bytes; i++)
			if ((nm_result.mark[i] & (NM_KEEP | NM_CLIFF)) && !(bits[i >> 3] >> (i & 7) & 1) && (rims || !nm_pass_rim(i % nm_w, i / nm_w)))
				bits[i >> 3] |= (unsigned char)(1 << (i & 7)), kept[i >> 3] |= (unsigned char)(1 << (i & 7));
		if (nm_result.peaks && rims == nm_rec_old)
			nm_ridges(w);
	}
	int r = nm_groups_orig(groups, progress, one);
	if (!nm_rec_old && nm_result.tries < NM_TRIES)
		nm_more = nm_level_hills(&nm_input, &nm_result, nm_tiles_now, nm_put_hill, &nm_share0, &nm_share1);
	for (int i = 0; i < n && bits && i >> 3 < bytes; i++)
		if (kept[i >> 3] >> (i & 7) & 1)
			bits[i >> 3] &= (unsigned char)~(1 << (i & 7));
	return r;
}

/* the CALL that places rare resources, fish and ruins. Each blocks its tile, and one in the middle of a canyon left two thin lanes where that was
 * the only way (found 2026-12-24). They only go on tiles whose count of blocked squares (WData::blocked, +0x11) is 0: ground that has to
 * stay free gets a count meanwhile; whatever the game adds to it in between stays */
#define NM_TAKEN 0x80
static int THISCALL nm_goods(void *map, int players)
{
	unsigned char *w = nm_world_pp ? *nm_world_pp : 0, *t = w ? *(unsigned char **)(w + 0x134) : 0;
	int ours = nm_now >= 0 && t && nm_result.rise && nm_i32(w) == nm_w && nm_i32(w + 4) == nm_h, r;
	for (int i = 0; ours && i < nm_w * nm_h; i++)
		if ((nm_result.mark[i] & NM_FREE) && t[i * 0x1c + 0x11] < NM_TAKEN)
			t[i * 0x1c + 0x11] += NM_TAKEN;
	r = nm_goods_orig(map, players);
	for (int i = 0; ours && i < nm_w * nm_h; i++)
		if ((nm_result.mark[i] & NM_FREE) && t[i * 0x1c + 0x11] >= NM_TAKEN)
			t[i * 0x1c + 0x11] -= NM_TAKEN;
	return r;
}

/* The game's last step (0x006B3230) frees the east and south rim of every wood that no wood or mountain follows, a quarter of a
 * tile. Where a ridge goes over into tiles that are only blocked (the map's edge, a beach) that left a slit to walk through,
 * round the end of the ridge: the tiles beside those are shut again. */
static void nm_rims(unsigned char *w)
{
	unsigned char *tiles = *(unsigned char **)(w + 0x134);
	for (int y = 0; y < nm_h; y++)
		for (int x = 0; x < nm_w; x++) {
			int shut = 0;
			if ((nm_result.mark[y * nm_w + x] & (NM_WALL | NM_CLIFF)) != NM_WALL || tiles[(y * nm_w + x) * 0x1c + 2]) /* cliffs know their squares */
				continue;
			for (int k = 0; k < 9 && !shut; k++) {
				int nx = x + k % 3 - 1, ny = y + k / 3 - 1, i = ny * nm_w + nx;
				shut = nx >= 0 && ny >= 0 && nx < nm_w && ny < nm_h && (nm_result.mark[i] & NM_WALL) && !(tiles[i * 0x1c] & 0x30) && !tiles[i * 0x1c + 2];
			}
			for (int k = 0; k < 16 && shut; k++) {
				int sx = x * 4 + (k & 3), sy = y * 4 + (k >> 2);
				nm_block(w, &sx, &sy, 1);
			}
		}
}
/* the ground the layout asks for: tile +3, 0..3, which only the drawing reads (the game sets it from noise, 0x006A6F90) */
static void nm_ground(unsigned char *w)
{
	unsigned char *tiles = *(unsigned char **)(w + 0x134);
	for (int i = 0; i < nm_w * nm_h; i++)
		if (nm_result.ground[i] < NM_ASIS && !tiles[i * 0x1c + 2])
			tiles[i * 0x1c + 3] = nm_result.ground[i];
}

/* the CALL that sets the mountains on the land, in every match: IRoN's heights first, when they are due. The game's own hills are kept
 * small on these maps: 30 is its flat land. Only sums and products of small numbers: the same on every PC */
static void THISCALL nm_heights(void *terrain, int a)
{
	unsigned char *t = nm_high_due && nm_terrain_pp ? *nm_terrain_pp : 0;
	float *z = t ? *(float **)(t + 0x4a4) : 0;
	int n = (4 * nm_w + 1) * (4 * nm_h + 1);
	if (z && nm_result.rise && nm_world_pp && nm_i32(*nm_world_pp) == nm_w && nm_i32(*nm_world_pp + 4) == nm_h && readable(z, (size_t)n * 4)) {
		float soft = (float)nm_result.soft / 256.0f;
		int top = 0;
		for (int i = 0; i < n; i++)
			z[i] = 30.0f + (z[i] - 30.0f) * soft + (float)nm_result.up[i], top = nm_maxi(top, nm_result.up[i]);
		logline("MAPS its heights: up to %d above the plain", top);
	} else if (nm_high_due)
		logline("MAPS WARNING: the map's heights could not be set: its hills are flat here");
	nm_high_due = 0;
	nm_heights_orig(terrain, a);
}

/* +0x64: the game's generator, with IRoN's style file in place of the stand-in's */
static void THISCALL nm_generate(void *map, int players, int seed, int progress)
{
	unsigned h = 2166136261u;
	int land = 0;
	nm_redirected = 0, nm_redirect = 1;
	nm_generate_orig(map, players, seed, progress);
	nm_redirect = 0;
	nm_ground(*nm_world_pp);
	if (nm_result.peaks)
		nm_rims(*nm_world_pp);
	for (int i = 0; i < nm_w * nm_h; i++)
		h = (h ^ (unsigned)(nm_result.land[i] + nm_result.mark[i] * 2)) * 16777619u, land += nm_result.land[i];
	for (int i = 0; i < nm_result.peaks; i++)
		h = (h ^ (unsigned)(nm_result.px[i] * 512 + nm_result.py[i] * 4 + nm_result.size[i])) * 16777619u;
	logline("MAPS IRoN's map %s made: %d x %d, %d starts%s (teams %s), %d%% land, %s, attempt %d, layout %08x%s", nm_name[nm_now], nm_w, nm_h, nm_result.n,
	        nm_result.by_player ? nm_result.parties > 2 ? " (around the middle)" : " (sides by team)" : "", nm_teams, land * 100 / nm_maxi(nm_w * nm_h, 1), nm_result.joined ? "one land mass" : "starts apart",
	        nm_result.tries + 1, h, nm_result.tries >= NM_TRIES ? " (nothing fitted: plain land)" : "");
	if (nm_result.peaks)
		logline("MAPS its ridges: %d of %d mountains put up, %d tiles of woods between them", nm_ups, nm_result.peaks, nm_trees);
	logline("MAPS its mountains: the side with the fewest had %d%% of the others', %d more for it: %d%%", nm_share0, nm_more, nm_share1);
	if (!nm_redirected)
		logline("MAPS WARNING: the game did not ask for the map's style file: it was made with the stand-in's");
	nm_way_on(nm_now, *nm_world_pp);
	nm_high_due = nm_result.rise;
	nm_made = nm_result.tries >= NM_TRIES ? -1 : nm_now, nm_say_at = GetTickCount(); /* plain land is not that map */
	nm_now = -1;
}

/* the CALL to the factory in the match's set-up: the game's map object, given IRoN's layout when the seed says so */
static void *__attribute__((fastcall)) nm_factory(int id)
{
	unsigned char *map = nm_factory_orig(id), *set = 0, style = 0;
	unsigned seed = 0;
	void **vt = 0;
	int k;
	nm_now = -1, nm_made = -1, nm_high_due = 0;
	nm_way_off();
	if (!map || !nm_ready || !nm_may || !gs_loaded || !safe_read(nm_set_pp, &set, 4) || !set || !safe_read(set + 0x25, &style, 1) ||
	    style != NM_STYLE || !safe_read(set + 0x10, &seed, 4))
		return map;
	k = nm_names(seed, 0);
	if (!nm_plays(k) || !nm_fits(k, id) || !safe_read(map, &vt, 4) || !readable(vt - 1, sizeof nm_vt) || vt[0x64 / 4] != (void *)nm_generate_orig)
		return map;
	int w = nm_i32(*nm_world_pp), h = nm_i32(*nm_world_pp + 4);
	if (w < 30 || h < 30 || w > NM_MAX || h > NM_MAX || w != h) {
		logline("MAPS IRoN's map %s not made: a grid of %d x %d", nm_name[k], w, h);
		return map;
	}
	for (int i = 0; i <= NM_VTABLE; i++)
		((void *volatile *)nm_vt)[i] = vt[i - 1];
	nm_vt[1 + 0x40 / 4] = (void *)nm_layout;
	nm_vt[1 + 0x64 / 4] = (void *)nm_generate;
	if (!nm_file_ok(nm_xml(k))) /* changed since the start-up, and it cannot be put right: this PC's map would differ */
		logline("MAPS WARNING: the style file of %s is not IRoN's and could not be written", nm_name[k]);
	*(void **)map = nm_vt + 1;
	nm_now = k;
	gs_rec_map();
	return map;
}

/* a line in the match, once its message area is up: Secret Random hides the name, and the game would show the stand-in's */
static void nm_tick(DWORD now)
{
	char line[120];
	if (nm_made < 0 || now - nm_say_at < 3000)
		return;
	unsigned before = ms_shown;
	wsprintfA(line, "IRoN: this map is %s", nm_name[nm_made]);
	ms_show(line);
	if (ms_shown != before || now - nm_say_at > 180000)
		nm_made = -1;
}

/* ---- the style files */
static int nm_cf_redirect(DWORD *sp)
{
	if (nm_redirect && nm_now >= 0) {
		static const WCHAR in_dir[] = L"mapstyles", def[] = L"default.xml";
		const WCHAR *p = (const WCHAR *)sp[1];
		int n = lstrlenW(p), at = n;
		while (at > 0 && p[at - 1] != L'\\' && p[at - 1] != L'/')
			at--;
		if (!(sp[2] & GENERIC_WRITE) && at > 10 && n - at > 4 && !lstrcmpiW(p + n - 4, L".xml") && lstrcmpiW(p + at, def)) {
			int same = 1;
			for (int i = 0; i < 9 && same; i++)
				same = (p[at - 10 + i] | 32) == in_dir[i];
			if (same && (at == 10 || p[at - 11] == L'\\' || p[at - 11] == L'/')) {
				sp[1] = (DWORD)nm_file[nm_xml(nm_now)];
				nm_redirected++;
				return 1;
			}
		}
	}
	return nm_cf_next ? nm_cf_next(sp) : 0;
}
static int nm_file_ok(int k)
{
	char p[MAX_PATH + 40];
	DWORD n = (DWORD)lstrlenA(nm_style[k].xml), have = 0;
	if (lstrlenA(dir) > MAX_PATH - 50)
		return 0;
	for (int pass = 0;; pass++) { /* as it is; written anew; the same with another name: somebody holds the first one */
		wsprintfA(p, pass < 2 ? "%sronfix\\maps\\%s.xml" : "%sronfix\\maps\\%s-2.xml", dir, nm_style[k].file);
		unsigned char *b = uis_read_file(p, &have);
		int ok = b && have == n;
		for (DWORD i = 0; ok && i < n; i++)
			ok = b[i] == (unsigned char)nm_style[k].xml[i];
		if (b)
			HeapFree(GetProcessHeap(), 0, b);
		if (ok)
			break;
		if (pass == 3)
			return 0;
		if (pass != 1)
			uis_write_file(p, nm_style[k].xml, n); /* and read again */
	}
	MultiByteToWideChar(CP_ACP, 0, p, -1, nm_file[k], MAX_PATH);
	return 1;
}
static int nm_files(void)
{
	char p[MAX_PATH + 40];
	if (lstrlenA(dir) > MAX_PATH - 50)
		return 0;
	wsprintfA(p, "%sronfix", dir);
	CreateDirectoryA(p, NULL);
	wsprintfA(p, "%sronfix\\maps", dir);
	CreateDirectoryA(p, NULL);
	for (int k = 0; k < 2 * NM_COUNT; k++) /* also of those that only recordings need */
		if (nm_style[k].file && !nm_file_ok(k))
			return 0;
	return 1;
}

/* at start-up, after gs_init (the maps need the gameplay fixes' agreement), before the lobby's controls are made */
static void nm_install(const char *ini, int rules_ready)
{
	const char *why = 0;
	unsigned char *at = LF_EX(NM_VA_CALL);
	nm_enabled = (int)GetPrivateProfileIntA("maps", "New", 1, ini) == 1;
	nm_ready = 0;
	if (!NM_SHIPPED) {
		logline("MAPS IRoN's own maps: not in this version");
		return;
	}
	if (!nm_enabled) {
		logline("MAPS IRoN's own maps: off ([maps] New=0)");
		return;
	}
	if (!exe_ok)
		why = "another build of the game";
	else if (!rules_ready)
		why = "they need the IRoN gameplay fixes, which this PC cannot use";
	else if (!bytes_are(at, "e81d430f00") || !bytes_are(LF_EX(NM_VA_FACTORY), "558bec64a1000000006aff68") ||
	         !bytes_are(LF_EX(NM_VA_SEQUENCE), "558bec6aff68") || !bytes_are(LF_EX(0x0068C85A), "c20c00") ||
	         !bytes_are(LF_EX(0x006B2C00), "558bec5153568b35") || !bytes_are(LF_EX(0x00680060), "558bec5156578b3d") ||
	         !bytes_are(LF_EX(0x0069D880), "578b3d") || !bytes_are(LF_EX(0x006B2DE0), "558bec51a1") || !bytes_are(LF_EX(0x006B3017), "c20800") ||
	         !bytes_are(LF_EX(NM_VA_HEIGHTS_CALL - 3), "8bcb56e8bbdc0100") || !bytes_are(LF_EX(NM_VA_HEIGHTS), "558bec6aff68") ||
	         !bytes_are(LF_EX(NM_VA_GROUPS_CALL), "e8bbb00100") || !bytes_are(LF_EX(NM_VA_GROUPS), "558bec6aff68") || !bytes_are(LF_EX(0x006A937D), "c20800") ||
	         !bytes_are(LF_EX(NM_VA_GOODS_CALL - 3), "578bcbe8e42d0000") || !bytes_are(LF_EX(NM_VA_GOODS), "558bec6aff68") || !bytes_are(LF_EX(0x00690476), "c20400") ||
	         !bytes_are(LF_EX(NM_VA_MOUNTAIN), "558bec64a1000000006aff68") || !bytes_are(LF_EX(0x0089CA52), "c22400") ||
	         !bytes_are(LF_EX(NM_VA_TEMPLATE), "558bec64a1000000006aff68") || !bytes_are(LF_EX(0x0089CD28), "c20400") ||
	         !bytes_are(LF_EX(NM_VA_SHUFFLE), "8b0d") || !bytes_are(LF_EX(NM_VA_APPROX), "568bf28bc199578bf8") || !bytes_are(LF_EX(nm_way_calls[0].va), nm_way_calls[0].is) ||
	         !bytes_are(LF_EX(nm_way_calls[1].va), nm_way_calls[1].is) || !bytes_are(LF_EX(nm_way_calls[2].va), nm_way_calls[2].is) || !bytes_are(LF_EX(nm_way_calls[3].va), nm_way_calls[3].is) || !bytes_are(LF_EX(NM_VA_BLOCK), "558bec83ec108b45") || !bytes_are(LF_EX(0x006B4BA0), "c20c00") ||
	         !bytes_are(LF_EX(NM_VA_TEAM), "558bec5153568b35") /* the slots as read in nm_team */ || !bytes_are(LF_EX(0x0069C0E0 + 0x160), "c20400"))
		why = "the game's map code is not as expected";
	else if (!nm_files())
		why = "their style files could not be written";
	else if (!uis_cf_attach())
		why = "the game's file reads are not watched";
	if (!why) {
		nm_factory_orig = (nm_factory_fn)LF_EX(NM_VA_FACTORY);
		nm_generate_orig = (nm_generate_fn)LF_EX(NM_VA_SEQUENCE);
		nm_reset[0] = (nm_void_fn)LF_EX(0x006B2C00), nm_reset[1] = (nm_void_fn)LF_EX(0x00680060), nm_reset[2] = (nm_void_fn)LF_EX(0x0069D880);
		nm_point = (nm_point_fn)LF_EX(0x006B2DE0);
		nm_groups_orig = (nm_groups_fn)LF_EX(NM_VA_GROUPS), nm_mountain = (nm_mountain_fn)LF_EX(NM_VA_MOUNTAIN), nm_goods_orig = (nm_goods_fn)LF_EX(NM_VA_GOODS);
		nm_template = (nm_template_fn)LF_EX(NM_VA_TEMPLATE), nm_shuffle = (nm_void_fn)LF_EX(NM_VA_SHUFFLE), nm_block = (nm_block_fn)LF_EX(NM_VA_BLOCK);
		nm_players = LF_EX(NM_VA_PLAYERS);
		nm_set_pp = (unsigned char **)LF_EX(0x00C061EC), nm_world_pp = (unsigned char **)LF_EX(0x00C06188);
		nm_heights_orig = (nm_heights_fn)LF_EX(NM_VA_HEIGHTS), nm_terrain_pp = (unsigned char **)LF_EX(NM_VA_TERRAIN);
		nm_cf_next = uis_cf_more;
		uis_cf_more = nm_cf_redirect;
		unsigned char *gr = LF_EX(NM_VA_GROUPS_CALL), *hi = LF_EX(NM_VA_HEIGHTS_CALL), *go = LF_EX(NM_VA_GOODS_CALL);
		int rel = (int)((unsigned char *)(void *)nm_factory - (at + 5)), rel2 = (int)((unsigned char *)(void *)nm_groups - (gr + 5)), rel3 = (int)((unsigned char *)(void *)nm_heights - (hi + 5)),
		    rel4 = (int)((unsigned char *)(void *)nm_goods - (go + 5));
		void (*const ways[4])(void) = {nm_way_first, nm_way_step, nm_way_near, nm_way_near};
		nm_approx = LF_EX(NM_VA_APPROX);
		for (int i = 0; i < 4 && !why; i++) {
			unsigned char *c = LF_EX(nm_way_calls[i].va);
			int r = (int)((unsigned char *)(void *)ways[i] - (c + 5));
			if (!write_code(c + 1, (const unsigned char *)&r, 4))
				why = "the game's search for a way could not be changed";
		}
		if (why)
			;
		else if (!write_code(gr + 1, (const unsigned char *)&rel2, 4) || !write_code(hi + 1, (const unsigned char *)&rel3, 4) || !write_code(go + 1, (const unsigned char *)&rel4, 4) || !write_code(at + 1, (const unsigned char *)&rel, 4))
			why = "the game's code could not be changed";
	}
	if (why) {
		logline("MAPS IRoN's own maps: NOT possible: %s", why);
		return;
	}
	nm_ready = 1;
	logline("MAPS IRoN's own maps %d ready ([maps] New=1): %d maps in the Map Style list and the Map Pool; played when every player has them, "
	        "otherwise a map of the game's", NM_VERSION, NM_OFFERED);
}
