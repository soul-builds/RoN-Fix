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
 *     member data and at the same moment as the gameplay fixes, gameswitch.c: ":m3" after ":r3" in ronfix_ver).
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
 *   - Recordings: the seed and the rules note are all a playback needs (gameswitch.c), so it builds the same map.
 * [maps] New=1 (0 = none of this: not offered, not announced; the room then plays the stand-ins). */
#include "newmap_layout.h"
#include "newmap_styles.h"

#define NM_VERSION 3   /* the maps this core makes: any change to a layout or a style that changes a map needs a new number.
                        * 1 = the first twelve, only in test versions of 2.4; 2 = sixteen, never handed out; 3 = the
                        * fourteen of 2026-12-23 */
#define NM_STYLE 3     /* the lobby's map style that can carry one: Secret Random */
#define NM_VA_CALL 0x005AC62Eu      /* C_game_setup_init: CALL C_create_map_by_id, the only call that makes a match's map */
#define NM_VA_FACTORY 0x006A0950u
#define NM_VA_SEQUENCE 0x0068BC90u  /* C_map_generate_sequence, vtable +0x64: thiscall(players, seed, progress), ret 12 */
#define NM_VA_TEAM 0x006EC040u      /* fastcall(player object) -> team 0-7, 8 = none */
#define NM_VA_PLAYERS 0x00E3A390u   /* 8 player objects, 0x6EEC apart; byte 0 bit 0: plays */
#define NM_VTABLE 27
#define NM_VA_GROUPS_CALL 0x0068C010u /* in the generator: CALL C_terrain_groups_generate, thiscall(progress, 1), ret 8 */
#define NM_VA_GROUPS 0x006A70D0u
#define NM_VA_MOUNTAIN 0x0089C2E0u /* stdcall(template, x, y, how, spaces to mountains, woods, rocks, coast, starts): 0 = put up */
#define NM_VA_TEMPLATE 0x0089CB50u /* stdcall(size 1-3) -> the next mountain template of that size, round and round */
#define NM_VA_SHUFFLE 0x0089CA70u  /* the three lists of templates turned to a random place (the match's generator) */
#define NM_VA_BLOCK 0x006B4900u    /* thiscall(grid, int *x, int *y, on), ret 12: one of a tile's 4 x 4 squares blocked */

/* the stand-in: the game's map that is played when not everyone has IRoN's, one Secret Random can give */
static const unsigned char nm_base[NM_COUNT] = {6, 6, 14, 6, 10, 10, 7, 11, 9, 19, 21, 19, 14, 18};
/* the small picture before the name in the Map Style list, the game's own ("#ICON90Old World": 84 + a map style's id) */
static const unsigned char nm_icon[NM_COUNT] = {94, 99, 98, 92, 93, 90, 91, 95, 97, 106, 100, 103, 96, 102};

/* 2.4 shipped without the maps (0: whatever ronfix.ini says, no rows, no style files, nothing said to other players, no hook);
 * 2.5 has them. */
#define NM_SHIPPED 1
/* Scarcity is not in 2.5 (the user, 2026-12-23: no metal at all on it, metal rares are to lie all over): not offered, no seed names it, its number stays
 * its own. When it comes back it is another map: NM_VERSION 4. */
#define NM_OFFERED (NM_COUNT - 1)
static int nm_offered(int k) { return k >= 0 && k < NM_COUNT && k != NM_SCARCITY; }
static int nm_enabled = 1;   /* [maps] New */
static int nm_ready;         /* this PC can make the maps: code, files and hook are as they must be */
static int nm_everyone;      /* every player in the lobby has them (gs_decide, with the gameplay fixes) */
static int nm_may;           /* the session being set up may use one (gs_needed: everyone, alone, or a playback) */
static int nm_now = -1, nm_made = -1; /* the map being made; the last one made, for the line in the match */
static int nm_redirect, nm_redirected;
static DWORD nm_say_at;
static WCHAR nm_file[NM_COUNT][MAX_PATH];
static int (*nm_cf_next)(DWORD *sp);
static struct nm_out nm_result;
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
static nm_mountain_fn nm_mountain;
static nm_template_fn nm_template;
static nm_void_fn nm_shuffle;
static nm_block_fn nm_block;
static int nm_ups, nm_trees; /* the ridges of the map being made: mountains put up, tiles closed with woods */
static unsigned char *nm_players;                                     /* the player objects (tests: their own) */
static unsigned char **nm_world_pp, **nm_set_pp;                      /* the map's grid 0xC06188, the game settings 0xC061EC */
static void ms_show(const char *line); /* lobbyline.c */
static unsigned ms_shown;

/* ---- the seed names the map */
static unsigned nm_mix(unsigned s)
{
	s = (s ^ (s >> 16)) * 0x7FEB352Du;
	s = (s ^ (s >> 15)) * 0x846CA68Bu;
	return s ^ (s >> 16);
}
/* which of IRoN's maps a seed names, -1 = none; *open: chosen by name in the lobby (not out of the Map Pool) */
static int nm_decode(unsigned seed, int *open)
{
	unsigned h = nm_mix(seed);
	int k = (int)(h >> 18 & 31);
	if (h >> 23 != 0x16D || !nm_offered(k))
		return -1;
	if (open)
		*open = (int)(h >> 17 & 1);
	return k;
}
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
	static struct nm_in in;
	int active = 0, k = nm_now;
	in.w = nm_i32(w), in.h = nm_i32(w + 4), in.players = nm_clamp(players, 1, 8), in.seed = *(unsigned *)(*nm_set_pp + 0x10);
	for (int i = 0; i < 8; i++)
		in.team[i] = -1 - i;
	for (int i = 0; i < 8; i++) {
		unsigned char *p = nm_players + i * 0x6eec;
		if (!(*p & 1) || active >= 8)
			continue;
		int t = nm_team(p);
		in.team[active] = t >= 0 ? t : -1 - active;
		active++;
	}
	for (int i = 0; i < 8; i++) /* for the log: a letter per player, x = without a team */
		nm_teams[i] = i >= active ? 0 : in.team[i] < 0 ? 'x' : (char)('a' + in.team[i]);
	nm_make(k, &in, &nm_result);
	if (nm_result.by_player && active != in.players)
		nm_result.by_player = 0; /* not one point per active player: dealt around the circle, as the game's own land maps */
	for (int i = 0; i < 3; i++) /* as the game's own layouts begin: every tile land (0), no regions, no points */
		nm_reset[i]();
	for (int i = 0; i < in.w * in.h; i++)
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
/* the CALL that adds mountains, woods and rocks: the ridges first; the ground to keep free is reserved meanwhile, in the
 * bit map in which the game marks the start points (world +0xF8, one bit a tile) */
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
	for (int i = 0; i < n && bits && i >> 3 < bytes; i++)
		if ((nm_result.mark[i] & NM_KEEP) && !(bits[i >> 3] >> (i & 7) & 1))
			bits[i >> 3] |= (unsigned char)(1 << (i & 7)), kept[i >> 3] |= (unsigned char)(1 << (i & 7));
	nm_ups = nm_trees = 0;
	if (nm_result.peaks)
		nm_ridges(w);
	int r = nm_groups_orig(groups, progress, one);
	for (int i = 0; i < n && bits && i >> 3 < bytes; i++)
		if (kept[i >> 3] >> (i & 7) & 1)
			bits[i >> 3] &= (unsigned char)~(1 << (i & 7));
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
			if (!(nm_result.mark[y * nm_w + x] & NM_WALL) || tiles[(y * nm_w + x) * 0x1c + 2])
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
	if (!nm_redirected)
		logline("MAPS WARNING: the game did not ask for the map's style file: it was made with the stand-in's");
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
	nm_now = -1, nm_made = -1;
	if (!map || !nm_ready || !nm_may || !gs_loaded || !safe_read(nm_set_pp, &set, 4) || !set || !safe_read(set + 0x25, &style, 1) ||
	    style != NM_STYLE || !safe_read(set + 0x10, &seed, 4))
		return map;
	k = nm_decode(seed, 0);
	if (k < 0 || !nm_fits(k, id) || !safe_read(map, &vt, 4) || !readable(vt - 1, sizeof nm_vt) || vt[0x64 / 4] != (void *)nm_generate_orig)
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
	if (!nm_file_ok(k)) /* changed since the start-up, and it cannot be put right: this PC's map would differ */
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
				sp[1] = (DWORD)nm_file[nm_now];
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
	for (int k = 0; k < NM_COUNT; k++)
		if (nm_offered(k) && !nm_file_ok(k))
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
	         !bytes_are(LF_EX(NM_VA_GROUPS_CALL), "e8bbb00100") || !bytes_are(LF_EX(NM_VA_GROUPS), "558bec6aff68") || !bytes_are(LF_EX(0x006A937D), "c20800") ||
	         !bytes_are(LF_EX(NM_VA_MOUNTAIN), "558bec64a1000000006aff68") || !bytes_are(LF_EX(0x0089CA52), "c22400") ||
	         !bytes_are(LF_EX(NM_VA_TEMPLATE), "558bec64a1000000006aff68") || !bytes_are(LF_EX(0x0089CD28), "c20400") ||
	         !bytes_are(LF_EX(NM_VA_SHUFFLE), "8b0d") || !bytes_are(LF_EX(NM_VA_BLOCK), "558bec83ec108b45") || !bytes_are(LF_EX(0x006B4BA0), "c20c00") ||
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
		nm_groups_orig = (nm_groups_fn)LF_EX(NM_VA_GROUPS), nm_mountain = (nm_mountain_fn)LF_EX(NM_VA_MOUNTAIN);
		nm_template = (nm_template_fn)LF_EX(NM_VA_TEMPLATE), nm_shuffle = (nm_void_fn)LF_EX(NM_VA_SHUFFLE), nm_block = (nm_block_fn)LF_EX(NM_VA_BLOCK);
		nm_players = LF_EX(NM_VA_PLAYERS);
		nm_set_pp = (unsigned char **)LF_EX(0x00C061EC), nm_world_pp = (unsigned char **)LF_EX(0x00C06188);
		nm_cf_next = uis_cf_more;
		uis_cf_more = nm_cf_redirect;
		unsigned char *gr = LF_EX(NM_VA_GROUPS_CALL);
		int rel = (int)((unsigned char *)(void *)nm_factory - (at + 5)), rel2 = (int)((unsigned char *)(void *)nm_groups - (gr + 5));
		if (!write_code(gr + 1, (const unsigned char *)&rel2, 4) || !write_code(at + 1, (const unsigned char *)&rel, 4))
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
