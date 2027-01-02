/* ------------------------------------------------------------------ gameplay switch (core v19): the gameplay pack PER MATCH
 * Included at the end of netproxy.c, after lobbytag.c (it uses turndelay's PlayFab readers, lobbytag's member key and
 * the gameplay thunks of netproxy.c). Specification and the live runs it rests on: reverse/gameplay-switch.md.
 * NOTHING in this file has run inside the game yet (2026-11-28): it was written from a Frida prototype that did the
 * same steps in four single-player matches, and is covered by unit tests only.
 *
 * The classic gameplay pack ([gamefix] Version=1) replaces the game's data files and patches the code at start, and
 * its version guard keeps its players apart from everybody else. This is the other way: the game starts as the
 * original, the pack's 13 data files sit side by side in <game>\ronfix\gameplay1\Data, and the pack is loaded into
 * memory only for a match in which EVERY player has it. Nobody is kept out; a lobby with one player without it
 * simply plays the original game. The classic pack, when installed, wins: this file then does nothing.
 *   1. [gamefix] Switch=1, the classic pack not installed, the game's own 13 data files and the staged 13 both
 *      with the expected fingerprint (FNV-1a 32 as [gamefix] DataHash, here over all 13 files), all 8 code-fix
 *      sites original and the hook sites as expected: only then does this PC take part. It says so with a third
 *      part in the member key lobbytag.c posts: ronfix_ver = "<release>:<name>:g1" (g + pack number).
 *   2. Every client decides on its own, from data all of them see, as turndelay.c does: the pack is used when every
 *      lobby member and every human in the game's slot table says the same g<N>. Re-taken every 250 ms while the
 *      lobby window is open, frozen while the host's start countdown runs. No host switch, no version guard.
 *   3. The switch itself happens where the game loads a scenario mod's rules itself: at session set-up
 *      (C_loading_window_setup 0x584590), on the game's main thread, before the map exists. Two call sites there
 *      are redirected through a stub: the new-game path (call 0xA23C10 at 0x584641, the site the prototype used;
 *      a recording takes it too) and the path taken when a saved game is loaded (call 0x7C1C10 at 0x5846B7), which
 *      skips the first. The stub compares "rules loaded" with "rules this session needs" and, when they differ:
 *        - the four game-settings bytes [[0xC061E8] + 0x2A, 0x34, 0x35, 0x36] become 0, 0, 0, 7 as at the game's
 *          first load (the loaders read them; without this a reload never equals a fresh start),
 *        - fix F and the seven code fixes are written (pack) or the original bytes restored,
 *        - the game's own rules reload runs: 0x5AA170 then 0x5AA3E0, both fastcall with flag 0,
 *        - the four bytes are put back, and the damage grid (0xC12BF4, 486,098 bytes) must have the fingerprint
 *          known for that mode, with all 13 files read from the pack (or none). If not: back to the original,
 *          this PC stops announcing the pack for the rest of the game start, and the log says so.
 *      Nothing happens when a match ends or a countdown is cancelled: the next set-up loads what it needs.
 *   4. While the pack is being loaded and for as long as it stays loaded, the game's XML loader
 *      (C_xml_document_load_com 0xA279E0, thiscall: result, file name, a third string) gets another file name for
 *      the 13 staged files: "ronfix\gameplay1\Data\<name>" in place of the bare "<name>" it would look up in
 *      Data\. A name with a folder part is used as given, relative to the game folder. The originals are never
 *      touched, so "back" is a reload without the redirect.
 *   5. Which rules a session needs: a multiplayer start (countdown seen in this lobby window) = the frozen lobby
 *      decision; anything else with other players connected = the original; a recording = the rules of its match
 *      (see "recordings play back with their own rules"); alone (single-player, also a saved game) = the fixes when
 *      [gamefix] Solo=1, else the original.
 * Not covered, see the write-up: saved games do not remember their mode; a scenario mod reloading
 * the rules while the pack is loaded; the pack's two animation edits (anim_graphics.xml is never read again).
 *
 * IRoN's gameplay fixes without the pack ("rules", core v24, [gamefix] Rules=1 by default): the same machinery for
 * the code fixes alone, with the game's own data files. Nothing to install: every IRoN player whose game has the
 * original data and code takes part and says so with a fourth part in ronfix_ver ("<release>:<name>:<g1 or
 * empty>:r1"). A match uses the rules when every player says r1 and not all of them have the pack ready; the
 * session set-up then writes the code fixes (fix F among them) and runs the same rules reload without the file
 * redirect, so the damage grid is rebuilt from the original balance.xml with the object masks working. Modes:
 * 0 = the original game, 1 = the pack, 2 = the rules (the pack's numbers are kept as they were). */

#include "inflate.h" /* a recorded game is a gzip file */

#define GS_PACK 1                 /* the pack this core carries the code fixes for */
#define GS_DIR "ronfix\\gameplay1\\Data\\"
#define GS_NFILES 13
#define GS_PACK_HASH2 0xe5b67340u /* pack 1: after balance.xml + unitrules.xml (the classic pack's DataHash) */
#define GS_PACK_HASH 0xbd25664au  /* pack 1: all 13 files */
#define GS_ORIG_HASH 0xc2aa5921u  /* the game's own 13 files (Steam build of 2024-06-20) */
#define GS_GRID_ORIG 0x1e664726u  /* damage grid, FNV-1a 32: a fresh original start (sha256 501b47ed...) */
#define GS_GRID_PACK 0x42d62a29u  /* ... a start with pack 1 and fix F (sha256 bc3a34a4...) */
#define GS_RULES 5                /* the rules (code fixes with the game's own data) this core carries. 5 = IRoN 2.5.5: also
                                   * O1-O3, no group's way starts off the map (offmap.c). 4 = core v35: the
                                   * same fixes as 3, now loaded for every match (gs_at_setup): up to IRoN 2.3 a PC that
                                   * had played before in the same run had the game's own damage numbers again, and went
                                   * out of sync at frame 3 with one that had not (found 2026-12-23). A new number, so
                                   * that nobody plays them with a 2.0-2.3 player. 3 = core v26: the
                                   * same fixes as 2, and the lobby's decision also holds for a load longer than 30 s
                                   * (GS_PENDING_MS); a new number because a 1.3 (r2) PC would load the original game
                                   * after such a load while this one loads the fixes. 1 = core v24 (IRoN 1.2),
                                   * 2 = core v25 (1.3: also R1-R4, random nations and spawn order). Compared exactly, so a
                                   * 1.2 player and a 1.3 player never play a match with different rules. */
#define GS_GRID_RULES 0x7b911a0au /* ... the game's own data and fix F: measured live 2026-11-29 (tools/frida/gameplay_switch.py
                                   * rulesgrid on the Steam install: fresh 1e664726, own files + F 7b911a0a, back 1e664726) */
#define GS_NRFILES 6
#define GS_RULES_DATA 0xb05193f9u /* the six files the simulation is built from, Steam build of 2024-06-20: each one checked
                                   * against Steam's own checksum (gameplay pack files.tsv) on 2026-11-29. Not the other
                                   * seven of the 13: tooltips, interface, sound and graphics differ by language and by
                                   * harmless edits (help.xml did on the user's PC) and change nothing in a match. */
enum { GS_M_ORIG = 0, GS_M_PACK = 1, GS_M_RULES = 2 };
#define GS_VA_GRID 0xC12BF4u
#define GS_GRID_BYTES 486098
#define GS_VA_SETTINGS 0xC061E8u  /* -> the game-settings record */
#define GS_VA_RECORD 0xC061ECu    /* -> the game record */
#define GS_VA_STRTAG 0xCC2311u    /* the byte every game string carries at +11 */
#define GS_VA_UNLOAD 0x5AA170u    /* C_shutdown_global_state, fastcall (flag) */
#define GS_VA_LOAD 0x5AA3E0u      /* C_loading_screen_init_systems, fastcall (flag) */
#define GS_VA_XML 0xA279E0u       /* C_xml_document_load_com */
#define GS_VA_RESTORE 0x5890B0u   /* reads the rules' numbers as they were when the game started back from
                                   * StateBackup\state.dat (written at start-up by 0x589210): the type objects, the nations and
                                   * the damage grid. The game does it while +0x9E8 of the game record is set, and every
                                   * match's end sets it (0x594AA0): when the next set-up window opens (0x5C68B4, 0x799A1C),
                                   * else in the next session's set-up, AFTER gs_at_setup (0x58C643) */
#define GS_STALE 0x9E8u           /* that flag, in the game record */
#define GS_VA_SETUP_A 0x584641u   /* e8 ca f5 49 00   call 0xA23C10 (new game / recording) */
#define GS_VA_SETUP_B 0x5846B7u   /* e8 54 d5 23 00   call 0x7C1C10 (saved game) */
#define GS_PENDING_MS 600000      /* a session set-up this long after the last countdown tick is not that match. Was 30 s
                                   * until core v25 (IRoN 1.3): on 2026-12-01 an 8-player load reached the set-up 39 s after the
                                   * countdown (one player 38 s behind at the first sync point), so an agreed match would
                                   * have loaded the original game, and two PCs near the limit could even have split. The
                                   * set-up comes on every PC at the same point of the load; with other players required
                                   * (gs_needed) a later solo start never takes the decision, and a new lobby window clears it. */

/* the number this PC's rules have: with [match] DropTurn=1 also "a dropped player leaves at the same turn on every PC" (dropturn.c) */
static int gs_number(void) { return dt_ready ? GS_RULES_DROP : GS_RULES; }

static int gs_switch, gs_solo;        /* [gamefix] Switch / Solo */
static int gs_rules_on, gs_rules_ready; /* [gamefix] Rules; this PC can play the rules (code, hooks and data as they must be) */
static int gs_ready;                  /* this PC takes part: files, code and hooks are as they must be */
static char gs_not[160];              /* why not */
static char gs_rnot[160];             /* why this PC cannot play the rules */
static volatile int gs_loaded;        /* the rules in memory: GS_M_ORIG, GS_M_PACK or GS_M_RULES */
static volatile int gs_redirect;      /* the XML loader gets the pack's file names */
static int gs_decided = -1;           /* decision in this lobby window: a GS_M_* mode, -1 not taken yet */
static int gs_frozen;                 /* start countdown running: the decision no longer changes */
static char gs_why[128];              /* why the current decision is the original game */
static DWORD gs_last_read;
static volatile int gs_pending;       /* a countdown is running in this lobby window: a match may be starting */
static volatile DWORD gs_pending_at;
static int gs_gen, gs_used_gen = -1;  /* lobby windows counted; the one whose decision a set-up already used */
static int gs_await;                  /* the lobby closed during a countdown and no set-up has followed yet */
static DWORD gs_await_at;
static int gs_setups, gs_reloads;     /* set-ups seen, rule reloads done (for the log and the tests) */
static int gs_put_backs;
static unsigned gs_swapped;           /* bit i: file i was read from the pack during the last reload */
static unsigned gs_grid_seen;         /* the damage grid's fingerprint after the last reload */
static unsigned gs_want_pack = GS_PACK_HASH, gs_want_orig = GS_ORIG_HASH; /* tests use their own files */
static unsigned gs_want_rdata = GS_RULES_DATA;
static unsigned gs_grid_want[3] = { GS_GRID_ORIG, GS_GRID_PACK, GS_GRID_RULES };
static unsigned char *gs_exe;         /* exe base (tests point it at a buffer laid out like the exe) */

typedef void(__fastcall *gs_reload_fn)(int flag);
static gs_reload_fn gs_fn_unload, gs_fn_load;
static int (*gs_fn_restore)(void);

/* the stubs' exits and the two functions they call, by name for the assembler */
void *gs_setup_a_orig __asm__("gs_setup_a_orig");
void *gs_setup_b_orig __asm__("gs_setup_b_orig");
void *gs_xml_back __asm__("gs_xml_back");
void gs_at_setup(void) __asm__("gs_at_setup");
void gs_xml_name(void **slot) __asm__("gs_xml_name");

static void td_playback(int playing, int is_short); /* turndelay.c */
static unsigned char *gs_at(unsigned va) { return gs_exe + (va - 0x400000u); }

/* ---------------------------------------------------------------- the 13 files */
static const char *const gs_files[GS_NFILES] = { /* the first two in the order of [gamefix] DataHash */
	"balance.xml", "unitrules.xml", "building_graphics.xml", "buildingrules.xml", "craftrules.xml", "help.xml", "icon_texs.xml",
	"interface.xml", "resourcerules.xml", "rules.xml", "soundtypes.xml", "typenames.xml", "unit_graphics.xml"
};
/* A game string as the game builds its own constants (reverse/gameplay-switch.md section 10): 0x14 bytes. */
struct gs_str {
	const unsigned short *p;        /* +0  the text (flag bit 0) or a pointer to it */
	unsigned short cap, start, len; /* +4 characters, +6 first character, +8 characters in use */
	unsigned char flags, tag;       /* +10 bit 0: p is the text itself; +11 copy of the byte at 0xCC2311 */
	unsigned z0, z1;                /* +12, +16 */
};
static unsigned short gs_wpath[GS_NFILES][48]; /* "ronfix\gameplay1\Data\<name>", zero-terminated */
static struct gs_str gs_names[GS_NFILES];

static void gs_build_names(void)
{
	for (int i = 0; i < GS_NFILES; i++) {
		int n = 0;
		for (const char *s = GS_DIR; *s; s++)
			gs_wpath[i][n++] = (unsigned char)*s;
		for (const char *s = gs_files[i]; *s; s++)
			gs_wpath[i][n++] = (unsigned char)*s;
		gs_wpath[i][n] = 0;
		gs_names[i].p = gs_wpath[i];
		gs_names[i].cap = gs_names[i].len = (unsigned short)n;
		gs_names[i].start = 0, gs_names[i].flags = 1, gs_names[i].z0 = gs_names[i].z1 = 0;
		gs_names[i].tag = 0;
		safe_read(gs_at(GS_VA_STRTAG), &gs_names[i].tag, 1);
	}
}

/* The XML loader's file name argument (slot = where that argument sits on the stack). While the pack's rules
 * are wanted, the bare name of one of the 13 files is replaced by the string naming the pack's copy. */
void gs_xml_name(void **slot)
{
	struct gs_str s;
	const unsigned short *t = 0;
	unsigned short w[24];
	if (!gs_redirect || !safe_read(*slot, &s, sizeof s) || !s.p || s.len < 5 || s.len > 23)
		return;
	t = s.p;
	if (!(s.flags & 1) && (!safe_read(s.p, &t, 4) || !t))
		return;
	if (!safe_read(t + s.start, w, s.len * 2))
		return;
	for (int i = 0; i < GS_NFILES; i++) {
		const char *f = gs_files[i];
		int k = 0;
		for (; k < s.len && f[k] && (w[k] | (w[k] >= 'A' && w[k] <= 'Z' ? 32 : 0)) == (unsigned char)f[k]; k++)
			;
		if (k == s.len && !f[k]) {
			*slot = &gs_names[i];
			gs_swapped |= 1u << i;
			return;
		}
	}
}

/* FNV-1a 32 over the rules' six simulation files in folder (with trailing backslash) */
static const char *const gs_rfiles[GS_NRFILES] = { "balance.xml", "unitrules.xml", "buildingrules.xml", "craftrules.xml", "resourcerules.xml", "rules.xml" };
static int gs_rfingerprint(const char *folder, unsigned *all)
{
	char path[MAX_PATH];
	unsigned h = 2166136261u;
	int ok = 1;
	if (lstrlenA(folder) + 24 >= MAX_PATH)
		return 0;
	for (int i = 0; i < GS_NRFILES && ok; i++) {
		lstrcpyA(path, folder);
		lstrcatA(path, gs_rfiles[i]);
		h = fnv1a_file(path, h, &ok);
	}
	*all = h;
	return ok;
}

/* FNV-1a 32 over the 13 files in folder (with trailing backslash); *two = the value after the first two */
static int gs_fingerprint(const char *folder, unsigned *all, unsigned *two)
{
	char path[MAX_PATH];
	unsigned h = 2166136261u;
	int ok = 1;
	*two = 0;
	if (lstrlenA(folder) + 24 >= MAX_PATH)
		return 0;
	for (int i = 0; i < GS_NFILES && ok; i++) {
		lstrcpyA(path, folder);
		lstrcatA(path, gs_files[i]);
		h = fnv1a_file(path, h, &ok);
		if (i == 1)
			*two = h;
	}
	*all = h;
	return ok;
}

/* ---------------------------------------------------------------- M: one collector per resource (user bugs #3 and #4)
 * A rare resource (Merchants) or a fishing spot (Fishing Boats) may be worked by one collector of a nation. The game
 * checks it in C_find_valid_location_tile 0x609180 (placement at a click, the start and the end of setting up, the
 * AI's own set-up, and the income of every deployed collector) by counting the nation's other deployed collectors
 * of the same kind whose DISTANCE is under the sum of both reaches: (4 + 4) tiles for two Merchants. The search ring
 * that finds the resource is round, so two Merchants on opposite sides of one resource can stand 8 tiles apart (seen
 * live 2026-11-29: (194,117) and (194,125), "dist 1536, thr 1536, counted 0") or up to about 9 on a diagonal, and
 * then neither counts the other: both deploy and both earn the full income. The fix counts a collector also when it
 * works the SAME resource object as the one being checked, whatever the distance:
 *   M1, M2: the two calls of C_find_tile_chain_player 0x65BEC0 (stdcall: tile x, tile y, owner, 0, 0 -> the kind) in
 *           0x609180 go through sm_lookup, which also asks the same function for the resource's index (4th argument
 *           1) and keeps it for the count below;
 *   M3:     at 0x609822 (cmp esi, eax / jge / inc edx: esi = distance, eax = threshold, edx = count, [ebp-0x20] = the
 *           other collector, [ebp-0xC] = the ring index of the map cell being walked) a collector beyond the threshold
 *           is counted when its own resource (its ring index +0x94 from its position) is that same index;
 *   M4:     the walk itself only covers the map cells (4 x 4 tiles) within radius 2 of the checked collector's cell
 *           (`cmp eax, [0xCBE338]` at 0x60984C: the game's count of ring offsets within radius 2, 21), so two
 *           collectors of one resource whose cells are 3 apart never see each other at all (seen live 2026-11-29:
 *           Merchants at tiles (32,47) and (26,52) on one Obsidian, cells (8,11) and (6,13), both at full income;
 *           brought up together, both had set up). M4 points the operand at the radius-4 count (0xCBE340, 69 cells,
 *           16 tiles: more than two reaches of 4 tiles plus the resource), and in the cells beyond the game's own 21
 *           only the same resource counts, so the distance rule still sees exactly the cells it saw.
 * The game's own consequences follow: a second Merchant is refused where it would set up ("You already have a ..."),
 * and two already standing share the income as the game shares it between neighbours. */
static volatile int sm_good = -1;   /* the resource index of the last lookup in 0x609180: what the checked collector works */
int sm_hit __asm__("sm_hit");
typedef int(__stdcall *sm_lookup_fn)(int, int, int, int, int);
static sm_lookup_fn rf_sm_lookup;   /* 0x65BEC0 */
static const int *rf_sm_cells_ptr;  /* 0xCAE5FC: -> world coordinate / 64 -> map cell */
static const signed char *rf_sm_dx, *rf_sm_dy; /* 0xCB7E90 / 0xCBB0E0: the ring offsets */
static const int *rf_sm_rings;      /* 0xCBE330: ring offsets within radius r, r = 0..64 */
static unsigned char *const *rf_sm_map; /* 0xC061D0: -> the map (+0x18 / +0x1C: width / height in cells) */
void *rf_sm_count __asm__("rf_sm_count"); /* 0x609827: mov [ebp+0x10], edx (the counted path) */
void *rf_sm_skip __asm__("rf_sm_skip");   /* 0x60982F: the next collector on the tile */

int __stdcall sm_lookup(int x, int y, int owner, int want_index, int any)
{
	int r = rf_sm_lookup(x, y, owner, want_index, any);
	if (!want_index && !any)
		sm_good = r >= 0 ? rf_sm_lookup(x, y, owner, 1, 0) : -1;
	return r;
}

/* does the collector n work the resource sm_good? (its ring index, from its own position, names its resource cell) */
int sm_same_good(const unsigned char *n) __asm__("sm_same_good");
int sm_same_good(const unsigned char *n)
{
	if (sm_good < 0 || !n)
		return 0;
	int ring = *(const short *)(n + 0x94), max = rf_sm_rings[64];
	const int *cells = *(const int *const *)rf_sm_cells_ptr;
	const unsigned char *map = *rf_sm_map;
	if (ring < 0 || ring >= max || !cells || !map)
		return 0;
	int x = (int)(*(const unsigned *)(n + 0x10) ^ 0x63637u), y = (int)(*(const unsigned *)(n + 0x14) ^ 0x63637u);
	if (x < 0 || y < 0)
		return 0;
	int cx = cells[x >> 6] + rf_sm_dx[ring], cy = cells[y >> 6] + rf_sm_dy[ring];
	if (cx < 0 || cy < 0 || cx >= *(const int *)(map + 0x18) || cy >= *(const int *)(map + 0x1c))
		return 0;
	return rf_sm_lookup(cx >> 2, cy >> 2, n[9], 1, 0) == sm_good;
}

/* is the other collector n counted? ring = the ring index of its map cell, dist / thr = the game's distance and
 * threshold. In the game's own cells (radius 2) as the game counts it or for the same resource; in the cells M4 adds,
 * only for the same resource. */
int sm_count(int ring, int dist, int thr, const unsigned char *n) __asm__("sm_count");
int sm_count(int ring, int dist, int thr, const unsigned char *n)
{
	if (ring < rf_sm_rings[2] && dist < thr)
		return 1;
	return sm_same_good(n);
}

/* M3: entered by a jump in place of `cmp esi, eax / jge +9 / inc edx` */
__attribute__((naked)) static void sm_count_thunk(void)
{
	__asm__ volatile(
		"pushal\n\t"
		"pushfl\n\t"
		"cld\n\t"
		"pushl -0x20(%ebp)\n\t" /* the other collector */
		"pushl %eax\n\t"        /* the threshold */
		"pushl %esi\n\t"        /* the distance */
		"pushl -0xc(%ebp)\n\t"  /* the ring index of the cell being walked */
		"call sm_count\n\t"
		"addl $16, %esp\n\t"
		"movl %eax, sm_hit\n\t"
		"popfl\n\t"
		"popal\n\t"
		"cmpl $0, sm_hit\n\t"
		"jne 1f\n\t"
		"jmp *rf_sm_skip\n"
		"1:\n\t"
		"incl %edx\n\t"
		"jmp *rf_sm_count\n");
}

/* ---------------------------------------------------------------- R: random nations and spawn order (rules 2, core v25)
 * The game's shared generator (object at [0x00C06184], state at +0) is a 32-bit LCG, state = state * 0x19660D +
 * 0x3C6EF35F, and C_random_int_in_range (0x00A39D70, thiscall lo, hi, ret 8) builds its answer from the LOW 16 bits of
 * the new state (MOVZX EAX, CX): lo + ((state & 0xFFFF) * (hi - lo)) >> 16. In such a generator bit k repeats every
 * 2^(k+1) draws (bit 0 alternates). Measured by replaying the game's own code (reverse/reports/Random nations and
 * spawn order (2026-11-30).md):
 *   R1: the random-nation roll (C_randomize_player_slot_values 0x0058A600, nine calls, each (0, 0xFFFF) % 24 or % the
 *       size of a nation group) - in a random-vs-random 1v1 only 74 of the 552 nation pairings ever occur, each nation
 *       meets 3-4 opponents, the most common pairing 8x its share;
 *   R2: the group order of East Meets West and Warring States, the only two callers of N_build_player_assignments
 *       (0x0068A960: equal groups, in an FFA every player, are swapped on value & 0x80000001, i.e. bit 0) - an 8-player
 *       FFA there gets 30 of the 40,320 orders, one of them in half the games;
 *   R3: the lobby slot shuffle (N_shuffle_player_slots 0x0058C1A0) seeds its Mersenne Twister with the constant 0x1571
 *       (5489, the library's default) in every game;
 *   R4 (found in the live test of 2026-11-30: "same color order of spawn every game"): who starts next to whom on
 *       every map. C_game_setup_init (0x005AC190) builds the player order list (game settings +0x65C, 8 player
 *       numbers) by drawing C_random_int_in_range(0, 0xFFFF) & 7 (call at 0x005ACDC2) until all 8 are taken, and
 *       gives each player in that order the next point of the map's circle (teammates pulled in after). The low 3 bits
 *       of this generator run one fixed cycle of all 8 (s -> 5s + 7 mod 8), so the list is always the same cycle,
 *       7 6 1 0 3 2 5 4, from another start: the same neighbours in 99.99% of games (replayed).
 * R1, R2 and R4 call c_rand_hi instead: the same generator step, the HIGH 16 bits of the new state (well mixed in this
 * generator; R4 then meets all 5,040 circular orders of 8 players, none above 0.04%). R3 seeds the Twister with the
 * shared generator's current state, read without advancing it. Each PC computes the same, so a match stays in sync -
 * but only among PCs that all do it: rules 2, all or nobody. */
typedef unsigned rng_state;
static int THISCALL c_rand_hi(rng_state *rng, int lo, int hi)
{
	if (lo == hi)
		return lo;
	if (lo > hi) {
		int t = lo;
		lo = hi, hi = t;
	}
	unsigned s = *rng * 0x19660Du + 0x3C6EF35Fu;
	*rng = s;
	return lo + (int)(((s >> 16) * (unsigned)(hi - lo)) >> 16);
}
void *rf_rng_global __asm__("rf_rng_global"); /* VA 0x00C06184: -> the shared generator */
void *rf_r3_back __asm__("rf_r3_back");       /* 0x0058C2B0: the Twister's seeding loop */
/* R3: entered by a jump in place of `mov esi, 0x1571 / mov dword [ebp-0x13E4], 0x1571` (the seed and mt[0]) */
__attribute__((naked)) static void r3_seed_thunk(void)
{
	__asm__ volatile(
		"movl rf_rng_global, %esi\n\t"
		"movl (%esi), %esi\n\t"     /* the generator object */
		"testl %esi, %esi\n\t"
		"jz 1f\n\t"
		"movl (%esi), %esi\n\t"     /* its state, not advanced */
		"jmp 2f\n"
		"1:\n\t"
		"movl $0x1571, %esi\n"      /* no generator: the game's own seed */
		"2:\n\t"
		"movl %esi, -0x13e4(%ebp)\n\t"
		"jmp *rf_r3_back\n");
}

/* ---------------------------------------------------------------- the code fixes: written for the pack, restored after */
enum { GS_F, GS_G1, GS_G2, GS_G3, GS_G4, GS_G5, GS_G7, GS_H1, GS_M1, GS_M2, GS_M3, GS_M4,
	   GS_R1A, GS_R1B, GS_R1C, GS_R1D, GS_R1E, GS_R1F, GS_R1G, GS_R1H, GS_R1I, GS_R2, GS_R4, GS_R3, GS_O1, GS_O2, GS_O3, GS_NSITES };
#define GS_IS_CALL(i) ((i) == GS_M1 || (i) == GS_M2 || ((i) >= GS_R1A && (i) <= GS_R4) || (i) >= GS_O1) /* stay calls: return like the game's */
struct gs_site {
	unsigned va;
	int n;
	const char *off;      /* the game's own bytes */
	unsigned ctx_va;
	const char *ctx;      /* the instructions around them, as apply_cbp_exe_fixes() checks them (0 = none) */
	const char *name;
};
static const struct gs_site gs_sites[GS_NSITES] = {
	{ 0x582B6B, 4, "54010000", 0x582B67, "8b4010055401000050e8", "F object masks in the damage table" },
	{ 0x609ABC, 1, "74", 0x609AB1, "8b81b802000083e04085c07419", "G1 supply-wagon craft" },
	{ 0x738F52, 7, "6a00689f010000", 0, 0, "G2 Chinese assimilation" },
	{ 0x6DC743, 9, "e8c8f4000085c0754b", 0x6DC73C, "68130200008bcee8c8f4000085c0754b", "G3 Persian capitals" },
	{ 0x737398, 5, "e8f350faff", 0, 0, "G4 nomad attrition" },
	{ 0x624A9E, 1, "d0", 0x624A9D, "05d0160000", "G5 capital notice" },
	{ 0x5AD603, 5, "e8f8801000", 0, 0, "G7 start borders" },
	{ 0x627DBF, 10, "57ff75ac53e8b7b51000", 0, 0, "H1 ally returns a moved capital" },
	{ 0x6093B3, 5, "e8082b0500", 0x6093A6, "6a006a0052c1fe0256c1ff0257e8082b05008945e8", "M1 one collector per resource (lookup at the saved spot)" },
	{ 0x6094CC, 5, "e8ef290500", 0x6094BB, "6a006a008bc68bcf52c1f802c1f9025051e8ef2905008945e8", "M2 one collector per resource (lookup in the search)" },
	{ 0x609822, 5, "3bf07d0942", 0x609816, "0345ec8b55108d0440c1e0063bf07d0942895510eb03", "M3 one collector per resource (count)" },
	/* the operand of `cmp eax, [0xCBE338]`: relocated with the exe, so gs_site_bytes() puts the real addresses in */
	{ 0x60984E, 4, "38e3cb00", 0x609845, "8b45f4408945f43b05", "M4 one collector per resource (cells walked)" },
	/* R1: the nine calls of C_random_int_in_range(0, 0xFFFF) in the random-nation roll (each a CALL to exactly 0x00A39D70) */
	{ 0x58A6BB, 5, "e8b0f64a00", 0, 0, "R1 random nations (roll 1)" },
	{ 0x58A6E7, 5, "e884f64a00", 0, 0, "R1 random nations (roll 2)" },
	{ 0x58A79C, 5, "e8cff54a00", 0, 0, "R1 random nations (roll 3)" },
	{ 0x58A7C8, 5, "e8a3f54a00", 0, 0, "R1 random nations (roll 4)" },
	{ 0x58A845, 5, "e826f54a00", 0, 0, "R1 random nations (roll 5)" },
	{ 0x58A871, 5, "e8faf44a00", 0, 0, "R1 random nations (roll 6)" },
	{ 0x58A91B, 5, "e850f44a00", 0, 0, "R1 random nations (roll 7)" },
	{ 0x58A944, 5, "e827f44a00", 0, 0, "R1 random nations (roll 8)" },
	{ 0x58A982, 5, "e8e9f34a00", 0, 0, "R1 random nations (roll 9)" },
	{ 0x68AB5F, 5, "e80cf23a00", 0, 0, "R2 spawn order (tie-break)" },
	/* R4: `push 0xffff / push 0 / call 0xA39D70 / mov ecx, eax / and ecx, 0x80000007` in C_game_setup_init */
	{ 0x5ACDC2, 5, "e8a9cf4800", 0x5ACDBB, "68ffff00006a00e8a9cf48008bc881e107000080", "R4 start order around the map" },
	{ 0x58C2A1, 15, "be71150000c7851cecffff71150000", 0x58C29A, "c7459cffffffff", "R3 lobby slot shuffle seed" },
	/* O: the three calls of GroupData::get_loc 0x70E030 that decide something in a match (the others only move this PC's view) */
	{ 0x705133, 5, "e8f88e0000", 0x70512A, "6a00508d45d08bce50e8f88e00000fb64e4a", "O1 a group's way starts on the map (move)" },
	{ 0x7032B4, 5, "e877ad0000", 0x7032AB, "6a00508d45108bcb50e877ad000085c0", "O2 a group's way starts on the map (patrol)" },
	{ 0x6FD3B0, 5, "e87b0c0100", 0x6FD3A5, "508d45ecc1ee025083e601e87b0c0100", "O3 a group's way starts on the map (guard)" },
};
static unsigned char gs_offb[GS_NSITES][16], gs_onb[GS_NSITES][16];

static void gs_site_bytes(void)
{
	void *thunk[GS_NSITES] = { 0, 0, (void *)g2_thunk, (void *)g3_thunk, (void *)g4_thunk, 0, (void *)g7_thunk, (void *)h1_thunk,
		                       (void *)sm_lookup, (void *)sm_lookup, (void *)sm_count_thunk, 0 };
	for (int i = GS_R1A; i <= GS_R4; i++)
		thunk[i] = (void *)c_rand_hi;
	thunk[GS_R3] = (void *)r3_seed_thunk;
	thunk[GS_O1] = thunk[GS_O2] = thunk[GS_O3] = (void *)om_group_place;
	for (int i = 0; i < GS_NSITES; i++) {
		const char *h = gs_sites[i].off;
		for (int k = 0; k < gs_sites[i].n; k++, h += 2) {
			int hi = h[0] <= '9' ? h[0] - '0' : h[0] - 'a' + 10, lo = h[1] <= '9' ? h[1] - '0' : h[1] - 'a' + 10;
			gs_offb[i][k] = (unsigned char)(hi << 4 | lo);
			gs_onb[i][k] = 0x90; /* a jump to the thunk, the rest of the replaced instructions as NOPs */
		}
		if (thunk[i]) {
			gs_onb[i][0] = GS_IS_CALL(i) ? 0xE8 : 0xE9; /* M1/M2 and R1/R2 stay calls: they return like the game's functions */
			*(int *)(gs_onb[i] + 1) = (int)((unsigned char *)thunk[i] - (gs_at(gs_sites[i].va) + 5));
		}
	}
	rf_sm_lookup = (sm_lookup_fn)(void *)gs_at(0x65BEC0);
	rf_sm_cells_ptr = (const int *)(void *)gs_at(0xCAE5FC);
	rf_sm_dx = (const signed char *)gs_at(0xCB7E90), rf_sm_dy = (const signed char *)gs_at(0xCBB0E0);
	rf_sm_rings = (const int *)(void *)gs_at(0xCBE330);
	rf_sm_map = (unsigned char *const *)(void *)gs_at(0xC061D0);
	rf_sm_count = gs_at(0x609827), rf_sm_skip = gs_at(0x60982F);
	rf_rng_global = gs_at(0xC06184), rf_r3_back = gs_at(0x58C2B0);
	rf_om_place = (om_place_fn)(void *)gs_at(0x70E030), rf_om_map = (const int *const *)(void *)gs_at(0xC061D0);
	*(unsigned *)gs_offb[GS_M4] = (unsigned)(UINT_PTR)gs_at(0xCBE338); /* ring offsets within radius 2 (the game's) */
	*(unsigned *)gs_onb[GS_M4] = (unsigned)(UINT_PTR)gs_at(0xCBE340);  /* within radius 4 */
	gs_onb[GS_F][0] = 0x94, gs_onb[GS_F][1] = 0x48, gs_onb[GS_F][2] = 0, gs_onb[GS_F][3] = 0; /* add eax, 0x4894 */
	gs_onb[GS_G1][0] = 0xEB;                                                                  /* je -> jmp */
	gs_onb[GS_G5][0] = 0xBC;                                                                  /* notice 0x16BC */
	/* what the thunks jump back to and call: the same addresses apply_cbp_exe_fixes() uses */
	rf_g2_back = gs_at(0x738F59), rf_g2_skip = gs_at(0x738F65);
	rf_g3_owns = gs_at(0x6EBC10), rf_g3_power = gs_at(0x6E1370), rf_g3_find = gs_at(0x6EB930);
	rf_g3_keep = gs_at(0x6DC797), rf_g3_wgloop = gs_at(0x6DC74C);
	rf_g4_orig = gs_at(0x6DC490), rf_g4_back = gs_at(0x73739D), rf_g4_flags = gs_at(0xE3A390);
	rf_g7_orig = gs_at(0x6B5700), rf_g7_back = gs_at(0x5AD608), rf_g7_ptr = (unsigned char **)gs_at(0xC0620C);
	rf_h1_players = gs_at(0xE3A390), rf_h1_team = gs_at(0x6EDB50), rf_h1_xfer = gs_at(0x733380), rf_h1_back = gs_at(0x627DC9);
}

/* 0 = all 8 sites hold the game's own code, 1 = all hold the pack's, -1 = anything else (*bad: the first odd site) */
static int gs_sites_state(int *bad)
{
	int on = 0, off = 0;
	*bad = -1;
	for (int i = 0; i < GS_NSITES; i++) {
		const struct gs_site *s = &gs_sites[i];
		unsigned char *p = gs_at(s->va);
		if (!readable(s->ctx ? gs_at(s->ctx_va) : p, 16)) {
			*bad = i;
			return -1;
		}
		if (bytes_eq(p, gs_offb[i], s->n) && (!s->ctx || bytes_are(gs_at(s->ctx_va), s->ctx)))
			off++;
		else if (bytes_eq(p, gs_onb[i], s->n))
			on++;
		else {
			*bad = i;
			return -1;
		}
	}
	return off == GS_NSITES ? 0 : on == GS_NSITES ? 1 : -1;
}

static int gs_write_sites(int pack)
{
	int ok = 1;
	for (int i = 0; i < GS_NSITES; i++)
		ok &= write_code(gs_at(gs_sites[i].va), pack ? gs_onb[i] : gs_offb[i], gs_sites[i].n);
	return ok;
}

/* ---------------------------------------------------------------- the hooks */
/* a 32-bit address inside an instruction: the exe is relocated, so it is the real base plus the offset */
static int gs_abs(unsigned va, unsigned target)
{
	unsigned v = 0;
	return safe_read(gs_at(va), &v, 4) && v == (unsigned)(UINT_PTR)gs_at(target);
}

/* the code this file calls or redirects is the code it was written against; "" = yes, else what is not */
static const char *gs_code_odd(void)
{
	if (!readable(gs_at(0x584637), 0x90) || !bytes_are(gs_at(0x584637), "6683b84405000000756ce8caf549008bf085f6"))
		return "session set-up (new game)";
	if (!bytes_are(gs_at(0x5846AD), "6800000105b9") || !gs_abs(0x5846B3, 0xEB4FD0) || !bytes_are(gs_at(GS_VA_SETUP_B), "e854d52300"))
		return "session set-up (saved game)";
	if (!readable(gs_at(GS_VA_XML), 17) || !bytes_are(gs_at(GS_VA_XML), "558bec6aff68") || !gs_abs(GS_VA_XML + 6, 0xAB0243) ||
	    !bytes_are(gs_at(GS_VA_XML + 10), "64a10000000050"))
		return "the XML loader";
	if (!readable(gs_at(GS_VA_UNLOAD), 17) || !bytes_are(gs_at(GS_VA_UNLOAD), "a1") || !gs_abs(GS_VA_UNLOAD + 1, 0xC061EC) ||
	    !bytes_are(gs_at(GS_VA_UNLOAD + 5), "8b15") || !gs_abs(GS_VA_UNLOAD + 7, 0xCAB394) || !bytes_are(gs_at(GS_VA_UNLOAD + 11), "56be01000000"))
		return "the rules unload";
	if (!readable(gs_at(GS_VA_RESTORE), 10) || !bytes_are(gs_at(GS_VA_RESTORE), "558bec6aff68") || !gs_abs(GS_VA_RESTORE + 6, 0xA83530))
		return "the code that puts the rules' numbers back";
	if (!readable(gs_at(GS_VA_LOAD), 12) || !bytes_are(gs_at(GS_VA_LOAD), "558bec64a1000000006aff68"))
		return "the rules load";
	return "";
}

/* Session set-up, both paths: entered by the game's own call, with the game's registers and stack. Everything
 * is kept, the mode is looked at (and switched), then the call goes on to where the game sent it. */
__attribute__((naked)) static void gs_setup_a(void)
{
	__asm__ volatile(
		"pushal\n\t"
		"pushfl\n\t"
		"cld\n\t"
		"call gs_at_setup\n\t"
		"popfl\n\t"
		"popal\n\t"
		"jmp *gs_setup_a_orig\n");
}
__attribute__((naked)) static void gs_setup_b(void)
{
	__asm__ volatile(
		"pushal\n\t"
		"pushfl\n\t"
		"cld\n\t"
		"call gs_at_setup\n\t"
		"popfl\n\t"
		"popal\n\t"
		"jmp *gs_setup_b_orig\n");
}
/* The XML loader's entry. The file name argument is the second of three on the stack ([esp+8] at entry, 0x24
 * bytes further once everything is saved). Then the five bytes the jump replaced (push ebp / mov ebp, esp /
 * push -1) and on into the loader. */
__attribute__((naked)) static void gs_xml_stub(void)
{
	__asm__ volatile(
		"pushal\n\t"
		"pushfl\n\t"
		"cld\n\t"
		"leal 0x2C(%esp), %eax\n\t"
		"pushl %eax\n\t"
		"call gs_xml_name\n\t"
		"addl $4, %esp\n\t"
		"popfl\n\t"
		"popal\n\t"
		"pushl %ebp\n\t"
		"movl %esp, %ebp\n\t"
		"pushl $-1\n\t"
		"jmp *gs_xml_back\n");
}

static int gs_hook_call(unsigned va, void *stub, void **orig)
{
	unsigned char *p = gs_at(va);
	int rel = (int)((unsigned char *)stub - (p + 5));
	*orig = p + 5 + *(int *)(p + 1);
	return write_code(p + 1, (const unsigned char *)&rel, 4);
}

static int gs_hooks_install(void)
{
	unsigned char j[5] = { 0xE9, 0, 0, 0, 0 };
	gs_fn_unload = (gs_reload_fn)(void *)gs_at(GS_VA_UNLOAD);
	gs_fn_load = (gs_reload_fn)(void *)gs_at(GS_VA_LOAD);
	gs_fn_restore = (int (*)(void))(void *)gs_at(GS_VA_RESTORE);
	gs_xml_back = gs_at(GS_VA_XML + 5);
	*(int *)(j + 1) = (int)((unsigned char *)(void *)gs_xml_stub - (gs_at(GS_VA_XML) + 5));
	/* the loader first: from the moment a set-up can switch, the redirect must be there */
	return write_code(gs_at(GS_VA_XML), j, 5) && gs_hook_call(GS_VA_SETUP_A, (void *)gs_setup_a, &gs_setup_a_orig) &&
	       gs_hook_call(GS_VA_SETUP_B, (void *)gs_setup_b, &gs_setup_b_orig);
}

static int gs_in_rules(void) { return gs_loaded == GS_M_RULES; } /* dropturn.c */

/* ---------------------------------------------------------------- what this PC says, and what the others say */
/* our ronfix_ver value: "<release>:<name>", then ":g<pack>" while this PC can load the pack and ":r<rules>" while it
 * can play the rules (an empty third part when only the rules: "24:1.2::r1") */
static void gs_tag(void)
{
	int i = 0, colons = 0;
	if (!lt_val[0])
		return;
	for (; lt_val[i]; i++)
		if (lt_val[i] == ':' && ++colons == 2)
			break;
	lt_val[i] = 0;
	if (!gs_ready && !gs_rules_ready)
		return;
	if (!colons)
		lt_val[i++] = ':'; /* no release name: an empty second part keeps the third in its place */
	i += gs_ready ? wsprintfA(lt_val + i, ":g%d", GS_PACK) : wsprintfA(lt_val + i, ":");
	if (gs_rules_ready)
		i += wsprintfA(lt_val + i, ":r%d", gs_number());
	if (gs_rules_ready && nm_ready)
		i += wsprintfA(lt_val + i, ":m%d", NM_VERSION); /* IRoN's own maps (newmaps.c), a fifth part */
	if (gs_rules_ready && nk_ready)
		wsprintfA(lt_val + i, ":o%d", NK_VERSION); /* the host's switches (nukes.c), after them */
}

/* a member's ronfix_ver -> the pack it has ready (1..99), 0 = none */
static int gs_parse(const char *v)
{
	char name[16];
	int i = 0, colons = 0, n = 0, d = 0;
	if (lt_parse(v, name, sizeof name) < 1)
		return 0;
	for (; v[i] && colons < 2; i++)
		colons += v[i] == ':';
	if (colons < 2 || v[i] != 'g')
		return 0;
	for (i++; v[i] >= '0' && v[i] <= '9' && d < 2; i++, d++)
		n = n * 10 + (v[i] - '0');
	return d && n >= 1 && (!v[i] || v[i] == ':') ? n : 0; /* a later release may add a fourth part */
}

/* a member's ronfix_ver -> the rules it can play (1..99, the fourth part "r<N>"), 0 = none */
static int gs_rparse(const char *v)
{
	char name[16];
	int i = 0, colons = 0, n = 0, d = 0;
	if (lt_parse(v, name, sizeof name) < 1)
		return 0;
	for (; v[i] && colons < 3; i++)
		colons += v[i] == ':';
	if (colons < 3 || v[i] != 'r')
		return 0;
	for (i++; v[i] >= '0' && v[i] <= '9' && d < 2; i++, d++)
		n = n * 10 + (v[i] - '0');
	return d && n >= 1 && (!v[i] || v[i] == ':') ? n : 0; /* a later release may add a fifth part */
}

/* a member's ronfix_ver -> the IRoN maps it can make (1..99, the fifth part "m<N>"), 0 = none */
static int gs_mparse(const char *v)
{
	int i = 0, colons = 0, n = 0, d = 0;
	if (!gs_rparse(v))
		return 0;
	for (; v[i] && colons < 4; i++)
		colons += v[i] == ':';
	if (colons < 4 || v[i] != 'm')
		return 0;
	for (i++; v[i] >= '0' && v[i] <= '9' && d < 2; i++, d++)
		n = n * 10 + (v[i] - '0');
	return d && n >= 1 && (!v[i] || v[i] == ':') ? n : 0; /* a later release may add a sixth part */
}

/* a member's ronfix_ver -> the host's switches it knows (1..99, a part "o<N>" anywhere after the rules), 0 = none */
static int gs_oparse(const char *v)
{
	if (!gs_rparse(v))
		return 0;
	for (int i = 0, colons = 0; v[i]; i++) {
		colons += v[i] == ':';
		if (v[i] != ':' || colons < 4 || v[i + 1] != 'o')
			continue;
		int n = 0, d = 0, j = i + 2;
		for (; v[j] >= '0' && v[j] <= '9' && d < 2; j++, d++)
			n = n * 10 + (v[j] - '0');
		return d && n >= 1 && (!v[j] || v[j] == ':') ? n : 0;
	}
	return 0;
}

/* a member's pack (return value), rules (*rules) and, in gs_member_maps, IRoN's maps, in gs_member_sw the host's
 * switches; 0 = none */
static int gs_member_maps, gs_member_sw;
static int gs_member(void *lobby, const void *key, int *rules)
{
	const char *v = 0;
	char b[40];
	*rules = 0, gs_member_maps = gs_member_sw = 0;
	if (td_get_member_prop(lobby, key, LT_KEY, &v) < 0 || !v)
		return 0;
	read_cstr(v, b, sizeof b);
	*rules = gs_rparse(b);
	gs_member_maps = gs_mparse(b);
	gs_member_sw = gs_oparse(b);
	return gs_parse(b);
}

static void gs_fail(const char *why)
{
	gs_ready = gs_rules_ready = 0;
	lf_strcpy(gs_not, why, sizeof gs_not);
	lf_strcpy(gs_rnot, why, sizeof gs_rnot);
	gs_tag(); /* the lobby no longer hears "g1" or "r1" from this PC */
}

/* the decision every client takes on its own, from data all of them see: GS_M_PACK when every player has the pack
 * ready, else GS_M_RULES when every player can play the rules, else GS_M_ORIG. why (at least 128 bytes): why not
 * the pack (GS_M_RULES) or why neither (GS_M_ORIG). */
static int gs_decide(void *lobby, char *why, int cap)
{
	unsigned n = 0;
	const unsigned char *members = 0; /* PFEntityKey { const char *id, *type } */
	const char *p = 0;
	char id[40], rwhy[128];
	int pack = gs_ready, rules = gs_rules_ready, r = 0, maps = nm_ready, sw = nk_ready;
	why[0] = rwhy[0] = 0;
	nm_everyone = nk_everyone = 0; /* with the rules only: said at the end, from the same data */
	if (!pack && !rules) {
		lf_strcpy(why, gs_switch ? gs_not : gs_rnot, cap);
		return GS_M_ORIG;
	}
	if (!pack)
		lf_strcpy(why, gs_switch ? gs_not : "", cap);
	if (!rules)
		lf_strcpy(rwhy, gs_rnot, sizeof rwhy);
	int rules_asked = rules;
	if (!lobby || !td_api()) {
		lf_strcpy(why, "game lobby not known yet", cap);
		return GS_M_ORIG;
	}
	if (!slots_valid) {
		lf_strcpy(why, "slot table not read yet", cap);
		return GS_M_ORIG;
	}
	if (td_get_members(lobby, &n, (const void **)&members) < 0 || !members || n == 0 || n > 16) {
		lf_strcpy(why, "member list not readable", cap);
		return GS_M_ORIG;
	}
	for (unsigned i = 0; i < n && (pack || rules); i++) {
		const unsigned char *key = members + 8 * i;
		p = 0;
		safe_read(key, &p, 4);
		read_cstr(p, id, sizeof id);
		int g = gs_member(lobby, key, &r);
		if (pack && g != GS_PACK) {
			pack = 0;
			wsprintfA(why, "%s has no gameplay pack %d ready (or has not said so yet)", id, GS_PACK);
		}
		if (rules && r != gs_number()) {
			rules = 0;
			wsprintfA(rwhy, "%s has no IRoN gameplay fixes %d (or has not said so yet)", id, gs_number());
		}
		maps = maps && gs_member_maps == NM_VERSION; sw = sw && gs_member_sw == NK_VERSION;
	}
	/* every human in the game's own slot table must be one of those members (AI and open slots are empty) */
	for (int s = 0; s < 8 && (pack || rules); s++) {
		if (!slots[s].a[0] && (!slots[s].b[0] || slots[s].v[4]))
			continue; /* nobody there; b can still hold the platform id of who sat there in the room before (v[4]: 0 = a person) */
		struct {
			const char *id, *type;
		} k = { slots[s].a, "title_player_account" };
		int g = slots[s].a[0] ? gs_member(lobby, &k, &r) : (r = gs_member_maps = gs_member_sw = 0);
		if (pack && g != GS_PACK) {
			pack = 0;
			wsprintfA(why, "slot %d (%s) is not a lobby member with gameplay pack %d", s, slots[s].a[0] ? slots[s].a : slots[s].b, GS_PACK);
		}
		if (rules && r != gs_number()) {
			rules = 0;
			wsprintfA(rwhy, "slot %d (%s) is not a lobby member with IRoN gameplay fixes %d", s, slots[s].a[0] ? slots[s].a : slots[s].b, gs_number());
		}
		maps = maps && gs_member_maps == NM_VERSION; sw = sw && gs_member_sw == NK_VERSION;
	}
	if (pack)
		return GS_M_PACK;
	if (rules) {
		nm_everyone = maps, nk_everyone = sw;
		return GS_M_RULES;
	}
	if (rules_asked)
		lf_strcpy(why, rwhy, cap); /* the wider of the two: why not even the rules */
	return GS_M_ORIG;
}

/* ---------------------------------------------------------------- the switch */
static unsigned gs_grid_hash(void)
{
	const unsigned char *g = gs_at(GS_VA_GRID);
	unsigned h = 2166136261u;
	if (!readable(g, GS_GRID_BYTES))
		return 0;
	for (int i = 0; i < GS_GRID_BYTES; i++)
		h = (h ^ g[i]) * 16777619u;
	return h;
}

/* the game's own rules reload for a mode: the pack's files (GS_M_PACK) or the game's. 1 = the rules in memory are
 * that mode's (damage grid and files read as they must be). */
/* The game still means to put its own numbers back in this very set-up, after us: have it done now, before the load, the
 * way it is done when a set-up window opened in between. Then every match starts from the same numbers, whatever this PC
 * played before. */
static void gs_put_back(void)
{
	unsigned char *rec = 0;
	if (!gs_fn_restore || !safe_read(gs_at(GS_VA_RECORD), &rec, 4) || !rec || !readable(rec + GS_STALE, 4) || !*(volatile int *)(rec + GS_STALE))
		return;
	gs_fn_restore();
	*(volatile int *)(rec + GS_STALE) = 0;
	gs_put_backs++;
}

static int gs_load(int mode)
{
	static const int off[4] = { 0x2A, 0x34, 0x35, 0x36 };
	static const unsigned char first[4] = { 0, 0, 0, 7 }; /* the record as it is at the game's first load */
	volatile unsigned char *rec = 0;
	unsigned char saved[4];
	int pack = mode == GS_M_PACK;
	if (!safe_read(gs_at(GS_VA_SETTINGS), &rec, 4) || !rec || !readable((const void *)rec, 0x38))
		return 0;
	if (mode != GS_M_ORIG) /* the original game: the game's own way, whenever it does it */
		gs_put_back();
	for (int k = 0; k < 4; k++)
		saved[k] = rec[off[k]], rec[off[k]] = first[k];
	gs_swapped = 0;
	gs_redirect = pack;
	gs_fn_unload(0);
	gs_fn_load(0);
	gs_reloads++;
	/* back into the record the game has now (the pointer is read again, as the prototype did) */
	if (safe_read(gs_at(GS_VA_SETTINGS), &rec, 4) && rec && readable((const void *)rec, 0x38))
		for (int k = 0; k < 4; k++)
			rec[off[k]] = saved[k];
	gs_grid_seen = gs_grid_hash();
	return gs_grid_want[mode] && gs_grid_seen == gs_grid_want[mode] && gs_swapped == (pack ? (1u << GS_NFILES) - 1 : 0);
}

static int gs_bits(unsigned m)
{
	int n = 0;
	for (; m; m &= m - 1)
		n++;
	return n;
}

static void gs_do_switch(int want)
{
	int bad = -1, st = gs_sites_state(&bad);
	DWORD t0 = GetTickCount();
	const char *what = want == GS_M_PACK ? "the pack" : "the rules";
	if (want && st != 0 && st != 1) { /* never write the fixes' code over something unknown */
		gs_fail("the game's code at the fix sites was no longer the original");
		logline("GAMEPLAY switch REFUSED: unexpected code at a fix site (%s). Nothing was changed: this session runs the ORIGINAL rules on this PC. "
		        "If the lobby agreed on %s, expect out of sync.", bad >= 0 ? gs_sites[bad].name : "some hold the fixes' code, some the game's", what);
		return;
	}
	if (!gs_write_sites(want != GS_M_ORIG) && want) {
		gs_write_sites(0);
		gs_fail("the code fixes could not be written");
		logline("GAMEPLAY switch FAILED: the code fixes could not be written. This session runs the ORIGINAL rules on this PC.");
		return;
	}
	if (gs_load(want)) {
		gs_loaded = want;
		if (want == GS_M_PACK)
			logline("GAMEPLAY pack %d loaded for this session in %lu ms: %d data files from ronfix\\gameplay%d, %d code fixes, damage grid %08x",
			        GS_PACK, (unsigned long)(GetTickCount() - t0), gs_bits(gs_swapped), GS_PACK, GS_NSITES, gs_grid_seen);
		else if (want == GS_M_RULES)
			logline("GAMEPLAY IRoN gameplay fixes %d loaded for this session in %lu ms: the game's own data files, %d code fixes, damage grid %08x",
			        gs_number(), (unsigned long)(GetTickCount() - t0), GS_NSITES, gs_grid_seen);
		else
			logline("GAMEPLAY original rules loaded again in %lu ms: code fixes taken out, damage grid %08x", (unsigned long)(GetTickCount() - t0), gs_grid_seen);
		return;
	}
	/* not what that mode must give: never play on in a half-switched state */
	unsigned got = gs_grid_seen, files = gs_swapped;
	gs_fail("a switch went wrong earlier in this game start");
	if (want) {
		gs_write_sites(0);
		int back = gs_load(GS_M_ORIG);
		gs_loaded = GS_M_ORIG;
		if (want == GS_M_PACK)
			logline("GAMEPLAY switch FAILED: pack %d did not load as expected (%d of %d data files read from the pack, mask %04x; damage grid %08x, expected %08x). %s",
			        GS_PACK, gs_bits(files), GS_NFILES, files, got, gs_grid_want[GS_M_PACK],
			        back ? "The original rules are loaded again and this session uses them. If the lobby agreed on the pack, expect out of sync."
			             : "The original rules could NOT be verified either: restart the game before playing with others.");
		else
			logline("GAMEPLAY switch FAILED: IRoN gameplay fixes %d did not load as expected (damage grid %08x, expected %08x; %d files read from the pack). %s",
			        gs_number(), got, gs_grid_want[GS_M_RULES], gs_bits(files),
			        back ? "The original rules are loaded again and this session uses them. If the lobby agreed on the fixes, expect out of sync."
			             : "The original rules could NOT be verified either: restart the game before playing with others.");
	} else {
		gs_loaded = 0;
		logline("GAMEPLAY switch FAILED: the original rules did not load as expected (damage grid %08x, expected %08x; %d files still read from the pack). "
		        "Restart the game before playing with others.", got, gs_grid_want[0], gs_bits(files));
	}
}

/* someone else is in the network player list: not a single-player session */
static int gs_others(void)
{
	for (int k = 0; k < 8; k++) {
		unsigned f = 0;
		if (seen[k].ptr && (!safe_read(seen[k].ptr + PEER_FLAGS, &f, 4) || !(f & 4)))
			return 1;
	}
	return 0;
}

/* ---------------------------------------------------------------- recordings play back with their own rules
 * (2026-12-14, user: a player said IRoN "messed up the replays"; core v32). A recording (.rcx) re-runs the match's
 * commands through the simulation, so it plays back right only under the rules the match ran with. Before, a recording
 * opened from the menu took the rule for a game alone ([gamefix] Solo=1: the fixes), so every recording of a match
 * with players without IRoN played back wrong. Now: when the game writes a .rcx (at the match's start and end, fix D's
 * c_finish_recording), the rules then loaded are noted in ronfix\recordings.txt ("<mode><TAB><file name>"; mode =
 * "original", "rules <N>" or "pack <N>"); when one is played back its note decides, and a recording IRoN has no note
 * of (from another PC, older than this, renamed) plays as the original game, as most matches are played, unless its
 * own turns show that everybody had IRoN (gs_rec_short below). A note for other fixes than this core's (another IRoN
 * version) cannot be played right: the original game, and the log says so.
 * A match on one of IRoN's own maps (newmaps.c) gets a second note, "<mode> m<N>", when its map is made (the recording is
 * opened just before): only then may its playback make such a map, and only this core's version of them is the same one.
 * Core v33 (2026-12-21; a player: every replay still wrong in 2.2, other nations than in the match): v32 looked for the
 * recording's name in the game record's string +0x53C. That one names a SAVED GAME; it is empty in every playback, so no
 * recording was ever recognised and all of them kept the rule for a game alone. The recording being played is named by
 * the file manager 0xE8F7A8 +0x2C (N_load_game_state_file 0x953710 puts it there), and C_load_recorded_game_session
 * 0x586EA0 sets bit 0x10 of the game record's +0x820 before the session set-up. Both are looked at. */
#define GS_VA_FILEMGR 0xE8F7A8u /* the recordings' file manager; +0x2C the recording being played (a game string) */
#define GS_VA_FRAME_MS 0xAFC4A4u /* milliseconds per frame, by game speed (the game record's byte +0x29) */
static int lr_read(const void *ref, WCHAR *out, int cap); /* lobbyrow.c */
static char gs_rec_index[MAX_PATH + 32];
static int (*gs_rec_next)(DWORD *sp);
static int gs_rec_on;    /* what the game writes is noted */
static int gs_rec_known; /* the game's code that loads a recording is as expected: a playback is recognised */
static WCHAR gs_rec_last[MAX_PATH];
static int gs_rec_new;   /* gs_rec_last is the session's now being set up */
static int gs_rec_maps;  /* gs_rec_mode: the note's version of IRoN's maps, 0 = the match was not on one */

/* the file name of a path to a recording (*.rcx), lower case; 0 = not a recording */
static int gs_rec_base(const WCHAR *p, WCHAR *out, int cap)
{
	int n = 0, b = 0;
	const volatile WCHAR *q = p; /* a plain loop becomes a call to wcslen, which the core does not have */
	while (q[n])
		n++;
	for (int i = 0; i < n; i++)
		if (p[i] == L'\\' || p[i] == L'/')
			b = i + 1;
	if (n - b < 5 || n - b >= cap || p[n - 4] != L'.' || (p[n - 3] | 32) != L'r' || (p[n - 2] | 32) != L'c' || (p[n - 1] | 32) != L'x')
		return 0;
	for (int i = b; i <= n; i++)
		out[i - b] = p[i] >= L'A' && p[i] <= L'Z' ? (WCHAR)(p[i] + 32) : p[i];
	return 1;
}
static const char *gs_rec_word(int mode)
{
	static char w[24];
	if (mode == GS_M_RULES)
		wsprintfA(w, "rules %d", gs_number());
	else if (mode == GS_M_PACK)
		wsprintfA(w, "pack %d", GS_PACK);
	else
		lf_strcpy(w, "original", sizeof w);
	return w;
}
static void gs_rec_note(const char *word)
{
	char line[MAX_PATH * 3 + 40], name[MAX_PATH * 3];
	WideCharToMultiByte(CP_UTF8, 0, gs_rec_last, -1, name, sizeof name, NULL, NULL);
	int n = wsprintfA(line, "%s\t%s\r\n", word, name);
	HANDLE f = CreateFileA(gs_rec_index, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD w;
	if (f != INVALID_HANDLE_VALUE)
		WriteFile(f, line, (DWORD)n, &w, NULL), CloseHandle(f);
	logline("GAMEPLAY recording: %s, noted as played with %s", name, word);
}
/* newmaps.c, as the match's map is about to be made by IRoN; in a playback nothing was noted, and nothing is */
static void gs_rec_map(void)
{
	char w[40];
	if (!gs_rec_on || !gs_rec_new || !gs_rec_last[0])
		return;
	wsprintfA(w, "%s m%d", gs_rec_word(gs_loaded), NM_VERSION);
	gs_rec_note(w);
	gs_rec_new = 0;
}
/* the CreateFileW hook's part: the game writes a recording -> its rules are noted */
static int gs_rec_cf(DWORD *sp)
{
	WCHAR base[MAX_PATH];
	if ((sp[2] & (GENERIC_WRITE | GENERIC_ALL)) && gs_rec_base((const WCHAR *)sp[1], base, MAX_PATH)) {
		int same = 1;
		for (int i = 0; same && (base[i] || gs_rec_last[i]); i++)
			same = base[i] == gs_rec_last[i];
		if (!same) {
			for (int i = 0; i < MAX_PATH; i++)
				if (!(gs_rec_last[i] = base[i]))
					break;
			gs_rec_note(gs_rec_word(gs_loaded));
			gs_rec_new = 1;
		} else if (gs_loaded != GS_M_ORIG && gs_grid_want[gs_loaded]) { /* the match is over: did it have the right numbers? */
			unsigned g = gs_grid_hash();
			if (g != gs_grid_want[gs_loaded])
				logline("GAMEPLAY WARNING: the damage grid at the match's end is %08x, not %08x: this PC did not play by the rules it said", g, gs_grid_want[gs_loaded]);
		}
	}
	return gs_rec_next ? gs_rec_next(sp) : 0;
}
/* the word in a note (n characters at s) is the one for that mode */
static int gs_rec_fixes; /* the rules number of the note last found to be GS_M_RULES */
static int gs_rec_is(const char *s, DWORD n, int mode)
{
	const char *w = gs_rec_word(mode);
	DWORD k = 0;
	while (k < n && w[k] && s[k] == w[k])
		k++;
	if (k == n && !w[k]) {
		if (mode == GS_M_RULES)
			gs_rec_fixes = GS_RULES;
		return 1;
	}
	/* other numbers with the same fixes: 3 = noted by IRoN 2.2 or 2.3 (it plays back right when it was the first match of its game run) and 4 = by 2.4
	 * to 2.5.4, both without O1-O3, which stay out of the playback (om_old_rules); GS_RULES and GS_RULES_DROP: whichever this PC plays with now, a
	 * recording of the other plays back right, the drop is in it, at the turn it had; 6 = the drop turn without O1-O3, from test versions */
	if (mode == GS_M_RULES && n == 7 && s[0] == 'r' && s[1] == 'u' && s[2] == 'l' && s[3] == 'e' && s[4] == 's' && s[5] == ' ' &&
	    s[6] >= '3' && s[6] <= '0' + GS_RULES_DROP) {
		gs_rec_fixes = s[6] - '0';
		return 1;
	}
	return 0;
}
/* the rules a recording was noted with: GS_M_*, -1 = no note, -2 = other fixes than this core's */
static int gs_rec_mode(const WCHAR *base)
{
	char name[MAX_PATH * 3];
	DWORD n = 0;
	int found = -1;
	gs_rec_maps = 0;
	WideCharToMultiByte(CP_UTF8, 0, base, -1, name, sizeof name, NULL, NULL);
	char *t = (char *)uis_read_file(gs_rec_index, &n);
	for (DWORD i = 0; t && i < n;) {
		DWORD e = i, tab;
		while (e < n && t[e] != '\n')
			e++;
		DWORD end = e > i && t[e - 1] == '\r' ? e - 1 : e;
		for (tab = i; tab < end && t[tab] != '\t'; tab++)
			;
		int k = 0;
		while (tab + 1 + k < end && name[k] && t[tab + 1 + k] == name[k])
			k++;
		if (tab < end && !name[k] && tab + 1 + k == end) { /* the last note of that name counts */
			DWORD wl = tab - i, d = tab; /* "<mode>" or "<mode> m<N>" */
			while (d > i && t[d - 1] >= '0' && t[d - 1] <= '9')
				d--;
			gs_rec_maps = 0;
			if (d < tab && tab - d < 3 && d > i + 2 && t[d - 1] == 'm' && t[d - 2] == ' ') {
				for (DWORD c = d; c < tab; c++)
					gs_rec_maps = gs_rec_maps * 10 + (t[c] - '0');
				wl = d - 2 - i;
			}
			found = gs_rec_is(t + i, wl, GS_M_ORIG) ? GS_M_ORIG : gs_rec_is(t + i, wl, GS_M_RULES) ? GS_M_RULES
			      : gs_rec_is(t + i, wl, GS_M_PACK) ? GS_M_PACK : -2;
		}
		i = e + 1;
	}
	if (t)
		HeapFree(GetProcessHeap(), 0, t);
	return found;
}
/* a recording is being played: its path ("" = not readable); 0 = a new game or a saved one */
static int gs_rec_loading(WCHAR *path)
{
	unsigned char *rec = 0, playing = 0;
	WCHAR base[MAX_PATH];
	path[0] = 0;
	if (!gs_rec_known)
		return 0;
	if (lr_read(gs_at(GS_VA_FILEMGR + 0x2C), path, MAX_PATH) && gs_rec_base(path, base, MAX_PATH))
		return 1;
	path[0] = 0;
	return safe_read(gs_at(GS_VA_RECORD), &rec, 4) && rec && safe_read(rec + 0x820, &playing, 1) && (playing & 0x10);
}

/* The turns a recorded multiplayer match was played with, read from the file. Its end is a chain of command packages,
 * one per player and turn: u32 frame, u32 player, u32 1 (0 from a player who has left), u32 turn, u16 size, the commands
 * (reverse/replay-format.md). Returns the usual distance between two turns in frames and the number of players in *who;
 * 0 = no such chain (a single-player recording, or damaged). It starts before frame `first`. The usual one, not the smallest: one original match of
 * 2026-09-10 has 16 turns of 2 frames among 9,108 of 6. */
static int gs_rec_turn(const unsigned char *d, DWORD n, unsigned first, int *who)
{
	volatile int gaps[640]; /* 200 and 400 frames at the fastest speed, 1 ms a frame. volatile: a plain loop becomes a call to memset, which the core does not have */
	for (DWORD s = 0x300; s + 18 <= n; s++) {
		if (d[s + 8] != 1 || d[s + 9] || d[s + 10] || d[s + 11] || *(const unsigned *)(d + s) >= first || *(const unsigned *)(d + s + 4) > 7 ||
		    *(const unsigned short *)(d + s + 16) >= 500)
			continue;
		unsigned last = *(const unsigned *)(d + s), mask = 0;
		int count = 0, best = 0;
		DWORD r = s;
		for (int g = 0; g < 640; g++)
			gaps[g] = 0;
		while (r + 18 <= n) {
			unsigned at = *(const unsigned *)(d + r), from = *(const unsigned *)(d + r + 4), size = *(const unsigned short *)(d + r + 16);
			if (from > 7 || size > 8000 || *(const unsigned *)(d + r + 8) > 1 || at < last || at - last > 2000)
				break;
			if (at - last < 640)
				gaps[at - last]++;
			last = at, mask |= 1u << from, count++;
			r += 18 + size;
		}
		if (count < 64 && (r != n || count < 3))
			continue; /* bytes that only looked like a package */
		for (int g = 1; g < 640; g++)
			if (gaps[g] > (best ? gaps[best] : 0))
				best = g;
		*who = 0;
		for (int i = 0; i < 8; i++)
			*who += mask >> i & 1;
		return best;
	}
	return 0;
}
/* the recording's bytes, unpacked (a gzip file; one the game never finished is not packed); 0 = not readable */
static unsigned char *gs_rec_read(const WCHAR *path, DWORD *size)
{
	HANDLE heap = GetProcessHeap(), f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	DWORD n = GetFileSize(f, NULL), got = 0;
	unsigned char *b = n != INVALID_FILE_SIZE && n > 0x300 && n < 0x8000000 ? HeapAlloc(heap, 0, n) : 0, *o = 0;
	if (b && (!ReadFile(f, b, n, &got, NULL) || got != n))
		HeapFree(heap, 0, b), b = 0;
	CloseHandle(f);
	if (!b || b[0] != 0x1F || b[1] != 0x8B) {
		*size = n;
		return b;
	}
	DWORD m = *(const DWORD *)(b + n - 4); /* the packed size at the end of the file, checked by inflate_all */
	if (b[2] == 8 && !b[3] && m > 0x300 && m < 0x10000000 && (o = HeapAlloc(heap, 0, m)) && !inflate_all(b + 10, n - 18, o, m))
		HeapFree(heap, 0, o), o = 0;
	HeapFree(heap, 0, b);
	*size = m;
	return o;
}
/* The recording is of a match with IRoN's short command delay (turndelay.c), which starts only when every player has
 * IRoN: 1 when its turns are shorter than the original game ever makes them with that many players, 80 ms per player and
 * at least 400, at most 600 (checked on 2,073 recordings of this PC: true for the IRoN ones only). A match with the
 * short delay whose turns never were shorter (slow connections) has the original game's turns: nothing to change. */
static int gs_rec_short(const WCHAR *path)
{
	unsigned char *rec = 0, flags = 0, speed = 0;
	unsigned ms = 0;
	DWORD n = 0;
	int who = 0;
	if (!path[0] || !safe_read(gs_at(GS_VA_RECORD), &rec, 4) || !rec || !safe_read(rec + 0x820, &flags, 1) || !(flags & 4) /* not multiplayer */ ||
	    !safe_read(rec + 0x29, &speed, 1) || speed > 4 || !safe_read(gs_at(GS_VA_FRAME_MS + 4u * speed), &ms, 4) || !ms || ms > 1000)
		return 0;
	unsigned char *d = gs_rec_read(path, &n);
	if (!d) {
		logline("GAMEPLAY recording: the file could not be read, its turns are not known");
		return 0;
	}
	int turn = gs_rec_turn(d, n, ms < 10 ? 700 : 20, &who); /* the first turn ends at frame 1 to 9, at the fastest speed (1 ms a frame) at 199 */
	HeapFree(GetProcessHeap(), 0, d);
	unsigned floor_ms = who * 80 < 400 ? 400 : who * 80 > 600 ? 600 : (unsigned)who * 80;
	int is_short = turn && turn < (int)((floor_ms + ms - 1) / ms);
	logline("GAMEPLAY recording: %d players, turns of %d frames of %u ms: %s", who, turn, ms,
	        !turn ? "not readable" : is_short ? "IRoN's short command delay, every player had IRoN" : "the game's own");
	return is_short;
}
/* the code that opens a recording is the code this was read from */
static int gs_rec_code(void)
{
	return readable(gs_at(0x586ECC), 0xB0) && bytes_are(gs_at(0x586ECC), "b9") && gs_abs(0x586ECD, GS_VA_FILEMGR) &&
	       bytes_are(gs_at(0x586EDB), "e830c83c0085c0") && bytes_are(gs_at(0x586F70), "808e2008000010") &&
	       readable(gs_at(0x953717), 0x30) && bytes_are(gs_at(0x953717), "8d7718") && bytes_are(gs_at(0x95373B), "568d4f2ce8");
}
/* at start-up: the notes' file, and the hook's part (the CreateFileW hook of uiscale.c) */
static void gs_rec_init(void)
{
	wsprintfA(gs_rec_index, "%sronfix\\recordings.txt", dir);
	gs_rec_known = gs_rec_code();
	if (!gs_rec_known)
		logline("GAMEPLAY recordings: not recognised (unexpected code where the game loads one): a recording plays back as a game alone");
	if (!uis_cf_attach()) {
		logline("GAMEPLAY recordings: their rules are not noted (Windows' CreateFileW is not as expected)");
		return;
	}
	gs_rec_next = uis_cf_more;
	uis_cf_more = gs_rec_cf;
	gs_rec_on = 1;
}

/* which rules the session being set up needs, and why (static text) */
static int gs_needed(const char **why)
{
	static char buf[160];
	int pending = gs_pending && gs_used_gen != gs_gen && gs_others() && GetTickCount() - gs_pending_at < GS_PENDING_MS;
	gs_pending = gs_rec_new = 0;
	gs_await = 0; /* a set-up did follow, also in a room without anybody else (pending is 0 there): no note ten minutes into the match */
	nm_rec_old = nm_rec_ver = 0;
	om_old_rules = 0;
	nm_may = pending ? nm_everyone : 1; /* IRoN's own maps: everyone has them; alone, the seed says; a recording's note, below */
	WCHAR path[MAX_PATH], rec[MAX_PATH];
	int others = gs_others(), playing = !pending && !others && gs_rec_loading(path);
	nk_at_setup(pending ? nk_everyone : others ? 0 : playing ? -2 : -1); /* the host's switches (nukes.c) */
	dt_session(pending && gs_decided == GS_M_RULES && gs_rules_ready);    /* a dropped player leaves at the same turn everywhere (dropturn.c) */
	if (pending) {
		gs_used_gen = gs_gen; /* one lobby window starts one match */
		if (gs_decided == GS_M_PACK) {
			*why = "multiplayer: every player in the lobby has the pack ready";
			return gs_ready ? GS_M_PACK : GS_M_ORIG;
		}
		if (gs_decided == GS_M_RULES) {
			*why = "multiplayer: every player in the lobby has the IRoN gameplay fixes";
			return gs_rules_ready ? GS_M_RULES : GS_M_ORIG;
		}
		wsprintfA(buf, "multiplayer: %s", gs_decided < 0 ? "no decision was taken in the lobby" : gs_why);
		*why = buf;
		return GS_M_ORIG;
	}
	/* a playback needs the turns of its match too (turndelay.c): also after a match that left the short ones in place */
	int is_short = playing && gs_rec_short(path);
	td_playback(playing, is_short);
	if (!gs_ready && !gs_rules_ready) {
		*why = gs_switch ? gs_not : gs_rnot;
		return GS_M_ORIG;
	}
	if (others) {
		*why = "other players are connected, but no start countdown was seen in a lobby";
		return GS_M_ORIG;
	}
	if (playing) {
		gs_rec_maps = 0;
		int m = gs_rec_base(path, rec, MAX_PATH) ? gs_rec_mode(rec) : -1, noted = m != -1;
		if (noted) /* without a note (another PC's) the seed says */
			nm_may = nm_rec(gs_rec_maps);
		else
			nm_rec_ver = NM_NO_NOTE;
		if (gs_rec_maps && (!nm_may || !nm_ready))
			logline("MAPS the recording is of a match on one of IRoN's maps %d, and this PC %s: it cannot play back right", gs_rec_maps,
			        nm_ready ? "makes other ones" : "has them off");
		if (!noted && is_short)
			m = GS_M_RULES; /* everybody had IRoN; the short delay is on by default since 2.0, as the fixes are */
		if (m == GS_M_RULES && gs_rules_ready)
			om_old_rules = noted && (gs_rec_fixes < 5 || gs_rec_fixes == 6), /* without a note nothing tells the version: as this IRoN plays */
			*why = !noted       ? "a recording IRoN has no note of, but every player had IRoN: played with the gameplay fixes"
			       : om_old_rules ? "a recording, noted as played with the IRoN gameplay fixes of an older version"
			                      : "a recording, noted as played with the IRoN gameplay fixes";
		else if (m == GS_M_PACK && gs_ready)
			*why = "a recording, noted as played with the gameplay pack";
		else {
			*why = m == GS_M_ORIG ? "a recording, noted as played with the original game"
			     : m == -1      ? "a recording IRoN has no note of (another PC's, or older than 2.2): played as the original game"
			     : m == -2      ? "a recording noted with other gameplay fixes than this IRoN's: it cannot play back right; the original game"
			                    : "a recording of fixes this PC cannot load now: the original game";
			m = GS_M_ORIG;
		}
		return m;
	}
	*why = gs_solo ? "no other player: [gamefix] Solo=1" : "no other player: [gamefix] Solo=0";
	return !gs_solo ? GS_M_ORIG : gs_ready ? GS_M_PACK : GS_M_RULES;
}

/* called by both set-up stubs, on the game's main thread, before the session's map exists */
void gs_at_setup(void)
{
	static const char *const names[3] = { "the original game", "the gameplay pack", "the IRoN gameplay fixes" };
	const char *why = "";
	nm_way_off(); /* what the last match's map had is over */
	int want = gs_needed(&why);
	gs_setups++;
	/* The fixes are loaded for every match, not only the first: since the last load the game has put its own damage numbers
	 * back, or will after this (GS_VA_RESTORE). Up to 2.3 "already loaded" was believed here. */
	if (want == gs_loaded && want == GS_M_ORIG) {
		logline("GAMEPLAY session set-up: %s, already loaded (%s)", names[want], why);
		return;
	}
	logline("GAMEPLAY session set-up: loading %s (%s)", names[want], why);
	gs_do_switch(want);
}

/* ---------------------------------------------------------------- start-up and the lobby */
/* at start-up, on the game's main thread: may this PC take part? Only then is anything in the game changed. */
static void gs_init(unsigned char *exe, const char *gamedir)
{
	char path[MAX_PATH];
	unsigned h = 0, two = 0;
	int bad = -1;
	const char *odd;
	int pack_ok = 0;
	gs_exe = exe, gs_ready = gs_rules_ready = 0, gs_loaded = GS_M_ORIG, gs_redirect = 0, gs_not[0] = gs_rnot[0] = 0;
	if (!gs_switch)
		lf_strcpy(gs_not, "switched off ([gamefix] Switch=0)", sizeof gs_not);
	if (!gs_rules_on)
		lf_strcpy(gs_rnot, "switched off ([gamefix] Rules=0)", sizeof gs_rnot);
	if (!gs_switch && !gs_rules_on)
		return;
	/* what both need; a reason found here holds for both (gs_both) */
#define gs_both(...) (wsprintfA(gs_not, __VA_ARGS__), lf_strcpy(gs_rnot, gs_not, sizeof gs_rnot))
	if (gamefix_version != 0) { /* the classic pack: its files are in Data, its code is patched in, its guard is up */
		gs_both("the classic gameplay pack is installed ([gamefix] Version=%d) and stays in charge", gamefix_version < 0 ? -gamefix_version : gamefix_version);
		return;
	}
	gs_site_bytes();
	if (gs_sites_state(&bad) != 0) {
		gs_both("unexpected code at a fix site (%s)", bad >= 0 ? gs_sites[bad].name : "mixed");
		return;
	}
	if ((odd = gs_code_odd())[0]) {
		gs_both("unexpected code in %s", odd);
		return;
	}
	if (lstrlenA(gamedir) + 64 >= MAX_PATH) {
		gs_both("the game folder's path is too long");
		return;
	}
#undef gs_both
	int rules_ok = 0;
	lstrcpyA(path, gamedir);
	lstrcatA(path, "Data\\");
	if (gs_rules_on) { /* the rules: the six files the simulation is built from must be the game's own */
		if (!gs_rfingerprint(path, &h) || h != gs_want_rdata)
			wsprintfA(gs_rnot, "the game's own rules files are not the original ones (fingerprint %08x, expected %08x): another mod changed them", h, gs_want_rdata);
		else
			rules_ok = 1;
	}
	if (gs_switch) { /* the pack: all 13 of the game's own files original, and the pack's 13 staged */
		if (!gs_fingerprint(path, &h, &two) || h != gs_want_orig)
			wsprintfA(gs_not, "the game's own data files are not the original ones (fingerprint %08x, expected %08x): another mod, or the classic pack's files", h, gs_want_orig);
		else {
			lstrcpyA(path, gamedir);
			lstrcatA(path, GS_DIR);
			if (!gs_fingerprint(path, &h, &two))
				wsprintfA(gs_not, "the pack's files are not (all) in ronfix\\gameplay%d\\Data: run the gameplay pack's INSTALL-SWITCH.bat", GS_PACK);
			else if (h != gs_want_pack)
				wsprintfA(gs_not, "the files in ronfix\\gameplay%d\\Data are not pack %d (fingerprint %08x, expected %08x): run INSTALL-SWITCH.bat again", GS_PACK, GS_PACK, h, gs_want_pack);
			else
				pack_ok = 1;
		}
	}
	if (!pack_ok && !rules_ok)
		return;
	gs_build_names();
	if (!gs_hooks_install()) {
		lf_strcpy(gs_not, "the hooks could not be written", sizeof gs_not);
		lf_strcpy(gs_rnot, gs_not, sizeof gs_rnot);
		return;
	}
	gs_ready = pack_ok;
	gs_rules_ready = rules_ok;
	gs_tag();
}

static void gs_log_start(void)
{
	if (gs_rules_ready)
		logline("GAMEPLAY IRoN gameplay fixes %d: ready. This PC tells every lobby it has them (r%d); a match uses them when every player says the same "
		        "(and not every player has the gameplay pack), otherwise the original game. Alone: %s.%s", gs_number(), gs_number(),
		        gs_solo ? "the fixes ([gamefix] Solo=1)" : "the original game ([gamefix] Solo=0)",
		        lt_enabled && lt_val[0] ? "" : " BUT nothing is posted to lobbies ([lobby] Tags=0, or no release number): multiplayer stays original.");
	else if (gs_rules_on)
		logline("GAMEPLAY IRoN gameplay fixes: NOT possible on this PC: %s. Every match is the original game.", gs_rnot);
	else
		logline("GAMEPLAY IRoN gameplay fixes: off ([gamefix] Rules=0)");
	if (gs_ready)
		logline("GAMEPLAY switch: ready. This PC tells every lobby it has gameplay pack %d (g%d); a match uses the pack when every player says the same, "
		        "otherwise the original game. Alone: %s.%s", GS_PACK, GS_PACK, gs_solo ? "the pack ([gamefix] Solo=1)" : "the original game ([gamefix] Solo=0)",
		        lt_enabled && lt_val[0] ? "" : " BUT nothing is posted to lobbies ([lobby] Tags=0, or no release number): multiplayer stays original.");
	else if (gs_switch)
		logline("GAMEPLAY switch: NOT possible on this PC: %s. Nothing in the game was changed; every match is the original game.", gs_not);
	else
		logline("GAMEPLAY switch: off ([gamefix] Switch=0)");
}

/* the countdown froze the decision: the log (the lobby shows it in the help box of this PC's row, lobbyrow.c) */
static void gs_final(const char *what)
{
	logline("GAMEPLAY start countdown: %s for this match (final)", what);
}

/* the decision from what PlayFab says now; logged when it changes */
static void gs_retake(DWORD now)
{
	char why[128];
	gs_last_read = now;
	int want = gs_decide(td_lobby ? td_lobby : lf_game_lobby, why, sizeof why);
	if (want != gs_decided || (want != GS_M_PACK && lstrcmpA(why, gs_why))) {
		if (want == GS_M_PACK)
			logline("GAMEPLAY pack %d ON for this lobby: every player has it ready (loaded when the match starts)", GS_PACK);
		else if (want == GS_M_RULES && want != gs_decided)
			logline("GAMEPLAY IRoN gameplay fixes %d ON for this lobby: every player has them (loaded when the match starts)", gs_number());
		else if (want == GS_M_ORIG)
			logline(gs_rules_ready ? "GAMEPLAY gameplay fixes off for this lobby: %s" : "GAMEPLAY pack off for this lobby: %s", why);
		gs_decided = want;
		lf_strcpy(gs_why, why, sizeof gs_why);
	}
}

/* every lobby tick (lobby_tick, after lt_tick) */
static void gs_tick(int setup_open, int setup_closed_now, int setup_opened_now, DWORD now)
{
	static const char *const final[3] = { "the original game", "the gameplay pack", "the IRoN gameplay fixes" };
	if (!gs_switch && !gs_rules_on)
		return;
	if (gs_await && now - gs_await_at >= GS_PENDING_MS) { /* 20 s until core v26: shorter than a slow load */
		gs_await = 0;
		logline("GAMEPLAY note: a lobby closed during its start countdown and no session set-up followed. If a match did start, this PC is playing "
		        "the rules that were loaded before (%s): please report this.", final[gs_loaded]);
	}
	if (setup_opened_now) {
		int bad = -1;
		gs_gen++, nm_everyone = nk_everyone = 0, gs_decided = -1, gs_frozen = 0, gs_pending = 0, gs_await = 0, gs_why[0] = 0;
		gs_last_read = now - 1000;
		if ((gs_ready || gs_rules_ready) && gs_sites_state(&bad) != (gs_loaded != GS_M_ORIG)) {
			gs_fail("the game's code at the fix sites changed");
			logline("GAMEPLAY switch: off from now on: unexpected code at a fix site (%s)", bad >= 0 ? gs_sites[bad].name : "mixed");
		}
	}
	if (setup_closed_now) {
		gs_frozen = 0;
		if (gs_pending && gs_used_gen != gs_gen) {
			gs_await = 1, gs_await_at = now;
			if (gs_decided == GS_M_PACK)
				logline("GAMEPLAY for this match: gameplay pack %d (every player has it ready)", GS_PACK);
			else if (gs_decided == GS_M_RULES)
				logline("GAMEPLAY for this match: IRoN gameplay fixes %d (every player has them)", gs_number());
			else
				logline("GAMEPLAY for this match: the original game: %s", gs_decided < 0 ? "no decision was taken" : gs_why);
		}
	}
	if (!setup_open)
		return;
	/* the host's start countdown runs the ready byte 2..12: membership is locked, the decision stays */
	int countdown = cd_running();
	if (countdown)
		gs_pending_at = now, gs_pending = 1;
	else
		gs_pending = 0; /* cancelled: nothing was switched, nothing to undo */
	if (countdown != gs_frozen) {
		gs_frozen = countdown;
		/* core v25: decided again at the very tick the countdown shows, from what PlayFab says then, not up to 250 ms
		 * earlier. Every PC has applied the members' posts the host saw before starting it (PlayFab delivers a
		 * lobby's updates in order), so a key that arrived just before the countdown counts on every PC alike. */
		if (countdown)
			gs_retake(now);
		if (countdown && gs_decided >= 0)
			gs_final(final[gs_decided]);
	}
	if (gs_frozen && gs_decided >= 0)
		return;
	if (now - gs_last_read < 250)
		return;
	gs_retake(now);
	if (gs_frozen && gs_decided >= 0)
		gs_final(final[gs_decided]);
}
