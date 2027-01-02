/* ------------------------------------------------------------------ the host's Map Pool (core v33)
 * Included by netproxy.c after uiscale.c (its file helpers and CreateFileW hook) and lobbyfix.c (the lobby's click
 * hook). The user (2026-12-19/20): the host picks several maps and the match starts on one of them at random, with
 * only the host on IRoN; the design (2026-12-20 evening): an option "Map Pool" in the Map Style list, and while it is
 * chosen a second dropdown right below Map Style where the maps are ticked. reverse/map-features.md, sections 2, 5.
 *
 * How (nothing in the simulation changes, so players without IRoN play along): every PC rolls a Random / Secret
 * Random map itself from the match seed (N_pick_random_valid_slot 0x006A1340); the host's IRoN only chooses the seed.
 * With the Map Pool on, the game's map style is Secret Random (3) and, whenever the seed would roll a map that is not
 * ticked, IRoN puts in a seed that does: first a ticked map uniformly at random, then random seeds until the game's
 * roll gives it (about 15 tries; a seed that already rolls a ticked map is kept, so every ticked map is equally
 * likely). Multiplayer, as host: the seed goes into the host's connection data (+0x2BA); the game sends it to every
 * PC by itself (C_send_connection_state_deltas) and every PC copies it into its game settings at the start
 * (0x005B3CA9). A game alone: into game settings +0x10 (set when the setup window opened; the start keeps a non-zero
 * seed, C_update_setup_window_slots). Never during the host's start countdown. The chosen map is never shown or logged.
 * The roll, checked live 7 of 7 (2026-12-20): s = s * 0x19660D + 0x3C6EF35F, m = ((s & 0xFFFF) * 0xFFFF >> 16) % 17 + 6
 * until m is allowed: every map but New World (16) and Colonial Powers (17), with Assassin (team style 2) also not
 * Warring States (15); one draw before it when the start age is Random (9) and the end age not the first (0).
 *
 * The controls:
 *   - "Map Pool" in the Map Style combo (SetupWin +0x20BC + 4 * control 0x31), after Secret Random Sea. The start
 *     copies every options combo's value into the game settings (C_update_setup_window_slots: settings +0x24 + k =
 *     combo(0x30 + k) +0x568), so the combo's value must always be a game value: Map Pool's row and Secret Random's
 *     swap values. Off: Secret Random = 3, Map Pool = ML_ROW (0x3F). Picked: Map Pool = 3, Secret Random = ML_AWAY
 *     (0x3E), the pick reaches the game as 3 and the closed combo shows "Map Pool" (rows are looked up by value).
 *     Picking Secret Random (ML_AWAY) or any other style swaps back.
 *   - The Pool dropdown "ronfix_pool" (labelled "Maps:"; presets.c's controls are in the same copy): added to a copy of
 *     Data\setupwin.xml (ronfix\setupwin-ronfix.xml, handed to the game through the CreateFileW hook) in the
 *     options panel. Each IRoN control has an id of its own: a pick goes N_commit_selection ->
 *     SetupWin vtable +0x398 (lobbyfix.c's lf_cmd_hook) with that id as the control, and never reaches the game (whose
 *     handler would write conn +0x268 + id). The Pool is shown only while the Map Pool is chosen (and only to the host
 *     or in a game alone), in a row of its own right below Map Style (the row step, below).
 *     The Pool's rows: a summary row (its value kept current: "Old World, Himalayas, Nile Delta") and one row per
 *     possible map, "[x] name" / "[ ] name".
 * IRoN's own maps (newmaps.c, 2026-12-21) use the same two places: a row each at the end of the Map Style list ("Isthmus
 * (IRoN)", values ML_ONE + k, swapped with Secret Random's exactly as Map Pool's row when picked), and a tick each in the
 * Pool (map numbers 23 + k in ml_list and in the ini). The seed then names the map (nm_seed) while every player has these
 * maps, and otherwise rolls the map of the game that stands in for it. Another player with IRoN sees the map chosen by
 * name in his own Map Style box (never one out of the Map Pool).
 * Host's PC (or a game alone) only. [maps] Rows=1 (0 = none of this), List = the ticked maps, Pool = Map Pool chosen,
 * One = the IRoN map chosen by name (its number, 0 = none). */

#define ML_STYLE_CONTROL 0x31                 /* Map Style */
#define ML_TEAM_CONTROL 0x30
#define ML_AGE_CONTROL 0x40                   /* Start Age: settings +0x34 */
#define ML_ENDAGE_CONTROL 0x42                /* End Age: settings +0x36 */
#define ML_COMBO_AT(c) (0x20bc + 4 * (c))
#define ML_SECRET 3                           /* the game's Secret Random */
#define ML_ROW 0x3F                           /* Map Pool's row while off */
#define ML_AWAY 0x3E                          /* Secret Random's row while the Map Pool is on */
#define ML_POOL_ID 0x7401                     /* the Pool dropdown's id (setupwin copy) */
#define ML_SUM 0x100                          /* its summary row */
#define ML_MAP 0x140                          /* its map rows: ML_MAP + map id */
#define ML_DONE 0x101                         /* its last row: Done (the list closes) */
#define ML_FIRST 6
#define ML_LAST 22
#define ML_ROLLABLE 0x7CFFC0u                 /* map ids 6-22 without 16 and 17 */
#define ML_NEW 23                             /* IRoN's own maps: 23 + k (only in ml_list and the ini) */
#define ML_NEWLAST (ML_NEW + NM_COUNT - 1)
typedef unsigned long long ml_set;            /* maps: bit m = map m */
#define ML_BIT(m) ((ml_set)1 << (m))
#define ML_ONE 0x60                           /* their rows in the Map Style list while not chosen: ML_ONE + k */
#define ML_CONN_SEED 0x2ba
#define ML_CONN_SENT 0xc81 /* the same setting in the copy of what the room was sent last */

static int ml_enabled = 1;    /* [maps] Rows */
static int ml_ok;             /* the click hook is there: the controls are offered */
static int ml_pool_on;        /* [maps] Pool: Map Pool chosen (kept across rooms) */
static ml_set ml_list;        /* bit m: map id m is ticked */
#define ML_SET 3              /* [maps] Set: the list of IRoN's maps the saved numbers belong to; 3 = 2.5's (more at the end: the same) */
static int ml_one;            /* [maps] One: 1 + k = IRoN's map k chosen by name (the Map Pool is then off), 0 = none */
static char ml_ini[MAX_PATH];
static unsigned char **ml_setup_pp, **ml_conn_pp, **ml_settings_pp; /* the exe's globals (tests point them elsewhere) */
static unsigned char *ml_last_setup, *ml_pool;                       /* the setup window seen, its Pool dropdown */
static unsigned ml_last_seed;
static WCHAR ml_setup_xml[MAX_PATH];  /* the setupwin copy the game is handed */
static int (*ml_cf_next)(DWORD *sp);
static const char *const ml_names[ML_LAST + 1] = {
	0, 0, 0, 0, 0, 0, "Old World", "Great Sahara", "Amazon Rainforest", "Himalayas", "Southwest Mesa",
	"African Watering Hole", "Mediterranean", "Australian Outback", "Great Lakes", "Warring States", "New World",
	"Colonial Powers", "East Indies", "East Meets West", "Atlantic Sea Power", "Nile Delta", "British Isles"};
static WCHAR ml_text[ML_NEWLAST + 1][40], ml_one_text[NM_COUNT][90];
static WCHAR ml_sum_text[120];
/* what players read since 2.5.5 (user, 2026-12-26); up to 2.5.4 it was "Map Pool", the name the code and the log lines keep */
static const WCHAR ml_row_text[] = L"#ICON87Random from Set", ml_done_text[] = L"Done";
static unsigned char ml_gs[0x14];
typedef unsigned char *(THISCALL *ml_find_vfn)(void *, void *, int, int);
static unsigned char *(*ml_find)(unsigned char *win, const WCHAR *name); /* a child control by name (tests: a fake) */
static unsigned char *ml_child(unsigned char *sibling, int id); /* an IRoN control by id (below) */
/* presets.c (included after this file) shares the click routing, the help box and the setupwin copy */
static int pr_enabled = 1; /* [lobby] Presets */
static int pr_on;          /* presets offered: the click hook is there */
static int pr_xml_ok;      /* the presets' controls are in the setupwin copy */
static int ml_xml_pool;    /* the Pool is in it */
static int nk_ready;       /* the host's switches can be used here (nukes.c, nk_prepare, before ml_install) */
static int nk_xml_ok;      /* the switches' check boxes (nukes.c) are in it */
static int nk_help(int control, char (*lines)[120], int max);
static int (*pr_cmd)(int control, int value, int host);        /* presets.c's handler for its controls; 0 = none */
static int (*pr_help_fn)(int control, char (*lines)[120], int max); /* presets.c's help box text */

static const char *ml_name(int m) { return m >= ML_NEW ? m <= ML_NEWLAST ? nm_name[m - ML_NEW] : 0 : m >= 0 ? ml_names[m] : 0; }
/* the maps the Pool can hold: those Secret Random can roll, and IRoN's own while this PC can make them */
static ml_set ml_listable(void) { return ML_ROLLABLE | (nm_ready ? ((ML_BIT(NM_COUNT) - 1) & ~(ml_set)NM_HELD) << ML_NEW : 0); }
static int ml_count(ml_set set)
{
	int n = 0;
	for (; set; set &= set - 1)
		n++;
	return n;
}

/* the maps a (Secret) Random roll can give with this team style */
static unsigned ml_possible(int team) { return ML_ROLLABLE & ~(team == 2 ? 1u << 15 : 0u); }

/* N_pick_random_valid_slot for (Secret) Random, from the seed: the map id */
static int ml_roll(unsigned seed, int team, int predraw)
{
	unsigned s = seed, ok = ml_possible(team);
	if (predraw)
		s = s * 0x19660Du + 0x3C6EF35Fu;
	for (int k = 0; k < 100000; k++) {
		s = s * 0x19660Du + 0x3C6EF35Fu;
		int m = (int)((((s & 0xFFFFu) * 0xFFFFu) >> 16) % 17u) + 6;
		if (ok >> m & 1)
			return m;
	}
	return -1;
}

static unsigned ml_rand32(void)
{
	unsigned r = 0;
#ifndef RONFIX_TEST
	if (BCryptGenRandom(NULL, (unsigned char *)&r, sizeof r, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0)
		return r;
#endif
	static unsigned x = 0x9E3779B9u; /* without the system's generator (and in the tests): xorshift */
	x ^= GetTickCount() + (unsigned)(UINT_PTR)&r;
	x ^= x << 13, x ^= x >> 17, x ^= x << 5;
	return x;
}

/* what the match may be played on: the chosen map or the ticked ones; without IRoN's maps for everyone, their stand-ins */
static ml_set ml_wanted(int team, int new_ok)
{
	ml_set set = ml_one ? ML_BIT(ML_NEW + ml_one - 1) : ml_list, out = set & ml_possible(team);
	for (int k = 0; k < NM_COUNT; k++)
		if (set >> (ML_NEW + k) & 1)
			out |= new_ok ? ML_BIT(ML_NEW + k) : (1u << nm_base[k]) & ml_possible(team);
	return out;
}
/* the map a seed gives: 23 + k for one of IRoN's, else the game's roll; -1 = a seed that must not stay (it names an IRoN
 * map while not everyone has them, or one chosen the other way) */
static int ml_result(unsigned seed, int team, int predraw, int new_ok)
{
	int open = 0, r = ml_roll(seed, team, predraw), k = nm_decode(seed, &open);
	if (k < 0 || !nm_fits(k, r))
		return r;
	return new_ok && open == !!ml_one ? ML_NEW + k : -1;
}
/* a seed that gives one of the wanted maps, the map chosen uniformly; 0 = none possible */
static unsigned ml_choose(int team, int predraw, int new_ok)
{
	ml_set set = ml_wanted(team, new_ok);
	int n = ml_count(set);
	if (!n)
		return 0;
	int pick = (int)(ml_rand32() % (unsigned)n), m = ML_FIRST;
	for (;; m++)
		if ((set >> m & 1) && pick-- == 0)
			break;
	if (m >= ML_NEW)
		return nm_seed(m - ML_NEW, ml_one != 0, team, predraw);
	for (int k = 0; k < 20000; k++) {
		unsigned seed = ml_rand32();
		if (seed && ml_roll(seed, team, predraw) == m && nm_decode(seed, 0) < 0)
			return seed;
	}
	return 0;
}

/* the texts: "[x] Old World" per map, and the summary "Old World, Himalayas, Nile Delta" */
static void ml_texts(void)
{
	int sn = 0, shown = 0, more = 0;
	for (int m = ML_FIRST; m <= ML_NEWLAST; m++) {
		const char *name = ml_name(m);
		if (!name)
			continue;
		WCHAR *t = ml_text[m];
		int n = 0;
		t[n++] = L'[', t[n++] = (ml_list >> m & 1) ? L'x' : L' ', t[n++] = L']', t[n++] = L' ';
		for (const char *c = name; *c && n < 39; c++)
			t[n++] = (WCHAR)(unsigned char)*c;
		t[n] = 0;
		if (!(ml_list >> m & 1) || !(ml_listable() >> m & 1))
			continue;
		if (sn + lstrlenA(name) + 12 >= (int)(sizeof ml_sum_text / sizeof ml_sum_text[0]) || shown == 4) {
			more++;
			continue;
		}
		if (shown++)
			ml_sum_text[sn++] = L',', ml_sum_text[sn++] = L' ';
		for (const char *c = name; *c; c++)
			ml_sum_text[sn++] = (WCHAR)(unsigned char)*c;
	}
	if (more)
		sn += wsprintfW(ml_sum_text + sn, L" and %d more", more);
	if (!shown)
		sn = wsprintfW(ml_sum_text, L"No map ticked: pick the maps here");
	ml_sum_text[sn] = 0;
}

static void ml_save(void)
{
	char v[120];
	int n = 0;
	v[0] = 0;
	for (int m = ML_FIRST; m <= ML_NEWLAST; m++)
		if (ml_list >> m & 1)
			n += wsprintfA(v + n, n ? ",%d" : "%d", m);
	if (ml_ini[0]) {
		WritePrivateProfileStringA("maps", "List", v, ml_ini);
		WritePrivateProfileStringA("maps", "Pool", ml_pool_on ? "1" : "0", ml_ini);
		wsprintfA(v, "%d", ml_one ? ML_NEW + ml_one - 1 : 0);
		WritePrivateProfileStringA("maps", "One", v, ml_ini);
	}
}

static void ml_load(const char *ini)
{
	char v[120];
	lstrcpynA(ml_ini, ini, MAX_PATH);
	ml_enabled = (int)GetPrivateProfileIntA("maps", "Rows", 1, ini);
	ml_pool_on = (int)GetPrivateProfileIntA("maps", "Pool", 0, ini) == 1;
	int one = (int)GetPrivateProfileIntA("maps", "One", 0, ini);
	/* the test versions of 2.4 gave the numbers of IRoN's own maps to others: what was chosen there is forgotten, once. The key Set is
	 * written here only and must not be in the shipped file: the setup adds new keys to old files */
	int old = nm_ready && (int)GetPrivateProfileIntA("maps", "Set", 0, ini) < ML_SET;
	if (old)
		one = 0;
	ml_one = !ml_pool_on && nm_ready && nm_offered(one - ML_NEW) ? one - ML_NEW + 1 : 0;
	GetPrivateProfileStringA("maps", "List", "", v, sizeof v, ini);
	ml_list = 0;
	for (const char *p = v; *p;) {
		int m = 0, digits = 0;
		while (*p >= '0' && *p <= '9' && digits < 3)
			m = m * 10 + (*p++ - '0'), digits++;
		if (digits && m >= ML_FIRST && m <= (old ? ML_NEW - 1 : ML_NEWLAST) && (ml_listable() >> m & 1))
			ml_list |= ML_BIT(m);
		while (*p && (*p < '0' || *p > '9'))
			p++;
	}
	if (old && GetFileAttributesA(ini) != INVALID_FILE_ATTRIBUTES) {
		ml_save();
		wsprintfA(v, "%d", ML_SET);
		WritePrivateProfileStringA("maps", "Set", v, ini);
	}
	ml_texts();
}


static void ml_gstr(const WCHAR *text)
{
	unsigned short n = (unsigned short)lstrlenW(text);
	unsigned char sflag = 0;
	safe_read(LF_EX(0x00cc2311), &sflag, 1);
	*(const WCHAR **)ml_gs = text;
	*(unsigned short *)(ml_gs + 4) = n, *(unsigned short *)(ml_gs + 6) = 0, *(unsigned short *)(ml_gs + 8) = n;
	ml_gs[10] = 1, ml_gs[11] = sflag;
	*(DWORD *)(ml_gs + 12) = 0, *(DWORD *)(ml_gs + 16) = 0;
}
static void ml_add_row(unsigned char *combo, const WCHAR *text, int value)
{
	ml_gstr(text);
	RQ_GAME(lf_add(combo, ml_gs, value, lf_colors[0], lf_colors[1], lf_colors[2], lf_colors[0], lf_colors[1], lf_colors[2], 0, 0));
}
static void ml_grey(unsigned char *e, int grey)
{
	DWORD f = *(DWORD *)(e + 0x38), want = grey ? (f | 4) : (f & ~4u);
	if (want != f)
		*(DWORD *)(e + 0x38) = want;
}

static unsigned char *ml_combo(unsigned char *setup, int control)
{
	unsigned char *combo = 0;
	if (!setup || !safe_read(setup + ML_COMBO_AT(control), &combo, 4))
		return 0;
	return combo;
}
/* the Map Style combo: the game's Secret Random and British Isles rows, nothing past the 23 map styles but ours */
static unsigned char *ml_style_combo(unsigned char *setup)
{
	unsigned char *c = ml_combo(setup, ML_STYLE_CONTROL);
	return c && (lf_entry(c, ML_SECRET) || lf_entry(c, ML_AWAY)) && lf_entry(c, ML_LAST) && !lf_entry(c, 23) ? c : 0;
}
static int ml_value(unsigned char *combo)
{
	int v = -1;
	return combo && safe_read(combo + 0x568, &v, 4) ? v : -1;
}

/* IRoN's rows in the Map Style list: [0] "Map Pool", right after Secret Random Sea (5); [1 + k] IRoN's own maps, at the
 * end. Appended by the game's call and remembered per combo (a chosen row holds the value 3, so only the pointer tells it
 * from Secret Random). */
static unsigned char *ml_rowp[1 + NM_COUNT], *ml_row_combo;
static int ml_off_value(int i) { return i ? ML_ONE + i - 1 : ML_ROW; }
static int ml_has_row(unsigned char *combo, const unsigned char *e)
{
	int n = 0;
	unsigned char **arr = 0;
	if (!e || !safe_read(combo + 0x274, &n, 4) || !safe_read(combo + 0x280, &arr, 4) || !arr || n < 8 || n > 64)
		return 0;
	for (int k = 0; k < n; k++)
		if (arr[k] == e)
			return 1;
	return 0;
}
static void ml_one_texts(int new_ok)
{
	for (int k = 0; k < NM_COUNT; k++)
		if (new_ok || ml_one != 1 + k)
			wsprintfW(ml_one_text[k], L"#ICON%d%hs (IRoN)", nm_icon[k], nm_name[k]);
		else /* chosen, but someone in the room would not have it */
			wsprintfW(ml_one_text[k], L"#ICON%d%hs - not everyone has IRoN: %hs", nm_icon[k], nm_name[k], nm_base[k] ? ml_names[nm_base[k]] : "a random map");
}
static unsigned char *ml_style_row(unsigned char *combo)
{
	int n = 0;
	unsigned char **arr = 0;
	if (!safe_read(combo + 0x274, &n, 4) || n < 8 || n > 64)
		return 0;
	if (combo != ml_row_combo) {
		for (int i = 0; i <= NM_COUNT; i++)
			((unsigned char *volatile *)ml_rowp)[i] = 0;
		ml_row_combo = combo;
	}
	for (int i = 0; i <= (nm_ready ? NM_COUNT : 0); i++) {
		if ((i && !nm_offered(i - 1)) || ml_has_row(combo, ml_rowp[i]))
			continue;
		unsigned char *e = lf_entry(combo, ml_off_value(i));
		if (!e && !i && lf_entry(combo, ML_AWAY) && !ml_one)
			e = lf_entry(combo, ML_SECRET); /* swapped, and this combo's row not remembered (should not happen) */
		if (!e) {
			ml_add_row(combo, i ? ml_one_text[i - 1] : ml_row_text, ml_off_value(i));
			e = lf_entry(combo, ml_off_value(i));
			if (e && !i && safe_read(combo + 0x274, &n, 4) && safe_read(combo + 0x280, &arr, 4) && arr && n >= 8 && arr[n - 1] == e) {
				unsigned char *volatile *va = arr; /* volatile: no memmove (no CRT) */
				for (int k = n - 1; k > 6; k--) /* to index 6, after the six random styles */
					va[k] = va[k - 1];
				va[6] = e;
			}
		}
		ml_rowp[i] = e;
	}
	return ml_rowp[0];
}
/* the row that stands for the game's Secret Random (value 3) now: i = Map Pool (0) or an IRoN map (1 + k), its own value
 * then ML_AWAY; -1 = none, every row its own value */
static void ml_swap(unsigned char *combo, int want)
{
	unsigned char *sr = 0;
	if (!ml_style_row(combo))
		return;
	for (int i = 0; i <= NM_COUNT; i++)
		if (ml_rowp[i] && i != want && *(int *)(ml_rowp[i] + 0x18) == ML_SECRET) {
			*(int *)(ml_rowp[i] + 0x18) = ml_off_value(i);
			if ((sr = lf_entry(combo, ML_AWAY)) != 0)
				*(int *)(sr + 0x18) = ML_SECRET;
		}
	if (want >= 0 && ml_rowp[want] && *(int *)(ml_rowp[want] + 0x18) != ML_SECRET && (sr = lf_entry(combo, ML_SECRET)) != 0) {
		*(int *)(sr + 0x18) = ML_AWAY;
		*(int *)(ml_rowp[want] + 0x18) = ML_SECRET;
	}
}
static int ml_chosen(void) { return ml_pool_on ? 0 : ml_one ? ml_one : -1; } /* the row for ml_swap */
/* a row's text changed in ml_one_texts: the game's row keeps our buffer (its string: +0x24 pointer, +0x28 / +0x2C length) */
static void ml_row_retext(int i)
{
	unsigned char *e = ml_rowp[i];
	const WCHAR *t = 0;
	if (!e || !safe_read(e + 0x24, &t, 4) || t != ml_one_text[i - 1])
		return;
	unsigned short n = (unsigned short)lstrlenW(t);
	if (*(unsigned short *)(e + 0x28) != n)
		*(unsigned short *)(e + 0x28) = n, *(unsigned short *)(e + 0x2c) = n;
}
static int ml_active(unsigned char *setup) /* the Map Pool chosen */
{
	unsigned char *c = ml_style_combo(setup);
	return ml_pool_on && c && ml_value(c) == ML_SECRET;
}
static int ml_one_active(unsigned char *setup) /* an IRoN map chosen by name */
{
	unsigned char *c = ml_style_combo(setup);
	return ml_one && c && ml_value(c) == ML_SECRET;
}

/* the Pool dropdown, filled anew (the game's clear 0x526CD0, then its add-entry call): the summary row (greyed, the
 * dropdown's value), one row per possible map, greyed while the Map Pool is off, and Done. Done by the lobby tick,
 * never inside a pick (the dropdown's list still holds its rows then). The game closes a list after each pick; the user
 * (2026-12-20) wants it open while he ticks maps: after a map row the tick opens it again (the combo's own click
 * handler, vtable +0xDC = 0x00527C10, as a click on it would), until Done or a click elsewhere. Only once the mouse
 * button has been up for two ticks (100-200 ms): opened while a real click's button was still down, the release closed
 * it again (live 2026-12-20, the user: "a tendency to still close"; instant test clicks never did). */
typedef void(__attribute__((fastcall)) * ml_clear_fn)(void *);
static ml_clear_fn ml_clear;
static int ml_pool_dirty = 1, ml_pool_was_active = -1;
static int ml_pool_reopen, ml_pool_up; /* a map was ticked (ticks since, 0 = none): the list opens again once closed and
                                       * the mouse button up for 2 ticks; given up after 12 */
static int ml_button_real(void) /* the primary mouse button held down */
{
	return (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0;
}
static int (*ml_button)(void) = ml_button_real; /* (tests: a fake) */
typedef int(THISCALL *ml_open_fn)(void *combo, int x, int y);
static ml_open_fn ml_open_list;                              /* 0x00527C10, the combo's click handler (tests: a fake) */
static int ml_open(unsigned char *combo)                     /* its list is open (the pulldown embedded at +0x28C shown) */
{
	DWORD f = 0;
	return combo && safe_read(combo + 0x28c + 8, &f, 4) && (f & 1);
}
static void ml_pool_fill(unsigned char *pool, int active)
{
	if (!ml_clear)
		return;
	RQ_GAME(ml_clear(pool));
	ml_add_row(pool, ml_sum_text, ML_SUM);
	for (int m = ML_FIRST; m <= ML_NEWLAST; m++)
		if (ml_listable() >> m & 1)
			ml_add_row(pool, ml_text[m], ML_MAP + m);
	ml_add_row(pool, ml_done_text, ML_DONE);
	unsigned char *e = lf_entry(pool, ML_SUM);
	if (e)
		ml_grey(e, 1);
	for (int m = ML_FIRST; m <= ML_NEWLAST; m++)
		if ((ml_listable() >> m & 1) && (e = lf_entry(pool, ML_MAP + m)) != 0)
			ml_grey(e, !active);
	*(int *)(pool + 0x568) = ML_SUM;
}

/* ---- the Pool's row right below Map Style (live 2026-12-20, a write watch on the Map Size combo's place). The game lays
 * out the options panel in C_sync_lobby_settings_to_players (0x005B44B0, called after every pick and when the window
 * opens): for each control 0..0x4D (Cannon Time's place swapped with Game Mods'), a shown one whose parent is the panel
 * (setup +0x2A6C) is moved to (left, top) by 0x00A54080 and sized by its vtable +0x20; then top and bottom go down by
 * the step, second_major_rule's top - first_major_rule's (26), at 0x005B6A49 (MOV EAX,[EBP-0x30]; ADD [EBP-0x4C],AX;
 * ADD [EBP-0x4A],AX). A hidden control takes no row. Those 11 bytes become a call to ml_row_thunk: while the Pool is
 * shown, the row after Map Style is the Pool's (placed and sized as the game's rows), and every step is shorter so the
 * rows fill the height they had (8 rows 23 apart where 7 stood 26 apart, all above the panel's divider at 229). The
 * Pool hidden: the game's own step, nothing else. */
typedef int(THISCALL *ml_place_fn)(void *ctl, int left, int top);
typedef int(THISCALL *ml_size_vfn)(void *ctl, int w, int h, int a, int b);
typedef int(THISCALL *ml_show_vfn)(void *ctl, int flags);
typedef void(THISCALL *ml_hide_vfn)(void *ctl);
typedef void(THISCALL *ml_relayout_fn)(void *setup, unsigned a, int b);
static ml_place_fn ml_place;       /* 0x00A54080 (tests: a fake) */
static ml_relayout_fn ml_relayout; /* C_sync_lobby_settings_to_players 0x005B44B0 */
static int ml_rowpatch;            /* the step at 0x005B6A49 is ours */
static int ml_need_layout;         /* a setup window just seen: lay it out once the Pool is shown or hidden */
static int ml_help_safe;           /* lobbyrow.c keeps IRoN's ids away from the game's help box code (0x005C3640) */
static int ml_boxhelp_safe;        /* the same for the check boxes' (0x005C3BF0) */
#define ML_PANEL 0x2a6c            /* the options panel, embedded in the setup window */
#define ML_CONTROLS 0x4e

/* shown, with every window it is in (the game's 0x00A54740) */
static int ml_shown(unsigned char *w)
{
	for (int k = 0; w && k < 32; k++) {
		DWORD f = 0;
		if (!safe_read(w + 8, &f, 4) || !(f & 1) || !safe_read(w + 0x74, &w, 4))
			return 0;
	}
	return !w;
}
/* the options panel's rows the game lays out now */
static int ml_rows(unsigned char *setup)
{
	int n = 0;
	for (int id = 0; id < ML_CONTROLS; id++) {
		unsigned char *c = ml_combo(setup, id), *parent = 0;
		if (c && safe_read(c + 0x74, &parent, 4) && parent == setup + ML_PANEL && ml_shown(c))
			n++;
	}
	return n;
}
/* the Pool of this setup window, in the panel and shown */
static int ml_pool_here(unsigned char *setup)
{
	unsigned char *parent = 0;
	return ml_pool && setup && setup == ml_last_setup && safe_read(ml_pool + 0x74, &parent, 4) && parent == setup + ML_PANEL &&
	       ml_shown(ml_pool);
}
/* the step after a row of the panel: f = the layout's frame (EBP), slot = setup + 4 * the row's control */
static void ml_row_step(unsigned char *f, unsigned char *setup, unsigned char *slot) __asm__("ml_row_step") __attribute__((used));
static void ml_row_step(unsigned char *f, unsigned char *setup, unsigned char *slot)
{
	short *top = (short *)(f - 0x4c), *bottom = (short *)(f - 0x4a);
	int step = *(short *)(f - 0x30), pool = ml_place && ml_pool_here(setup);
	if (pool) {
		int n = ml_rows(setup), h = *bottom - *top;
		if (n > 0) {
			int s = (step * n + n / 2) / (n + 1); /* n + 1 rows in the height of n */
			if (s <= h)
				s = h + 1 < step ? h + 1 : step;
			step = s;
		}
	}
	*top = (short)(*top + step), *bottom = (short)(*bottom + step);
	if (pool && slot == setup + 4 * ML_STYLE_CONTROL) {
		void **vt = 0;
		ml_place(ml_pool, *(short *)(f - 0x50), *top);
		if (safe_read(ml_pool, &vt, 4) && vt)
			((ml_size_vfn)vt[0x20 / 4])(ml_pool, (short)(*(short *)(f - 0x4e) - *(short *)(f + 8)), (short)(*bottom - *top), 0, 0);
		*top = (short)(*top + step), *bottom = (short)(*bottom + step);
	}
}
__attribute__((naked)) static void ml_row_thunk(void)
{
	__asm__ volatile("pushal\n\t"
	                 "pushl %edi\n\t" /* setup + 4 * control */
	                 "pushl %esi\n\t" /* the setup window */
	                 "pushl %ebp\n\t" /* the layout's frame */
	                 "call ml_row_step\n\t"
	                 "addl $12, %esp\n\t"
	                 "popal\n\t"
	                 "ret\n");
}
/* the Pool shown or hidden (its vtable +0x18 / +0x1C, as the game's own controls); 1 = changed */
static int ml_show(unsigned char *pool, int want)
{
	void **vt = 0;
	DWORD f = 0;
	if (!pool || !safe_read(pool, &vt, 4) || !vt || !safe_read(pool + 8, &f, 4) || (int)(f & 1) == !!want)
		return 0;
	if (want)
		RQ_GAME(((ml_show_vfn)vt[0x18 / 4])(pool, 0));
	else
		RQ_GAME(((ml_hide_vfn)vt[0x1c / 4])(pool));
	return 1;
}

/* the help box's text with the mouse on an IRoN control (lobbyrow.c): lines, 0 = none */
static int ml_help(int control, char (*lines)[120], int max)
{
	if (control != ML_POOL_ID) {
		int n = nk_help(control, lines, max);
		if (!n)
			n = ir_help(control, lines, max);
		return n ? n : pr_help_fn ? pr_help_fn(control, lines, max) : 0;
	}
	if (max < 2)
		return 0;
	lstrcpynA(lines[0], "Random from Set: tick the maps this match may be played on.", 120);
	lstrcpynA(lines[1], "One of them is picked at random when the match starts; the others see Secret Random.", 120);
	return 2;
}

/* SetupWin vtable +0x398 (lf_cmd_hook): 1 = handled here (never for the game); 0 = go on with *value */
static int ml_cmd(int control, int *value)
{
	int iron = control >= 0x7400 && control <= 0x74ff; /* IRoN's own controls: never for the game */
	if (!ml_ok && !(iron && pr_on))
		return iron;
	unsigned char *setup = 0, mode = 0;
	if (ml_setup_pp)
		safe_read(ml_setup_pp, &setup, 4);
	int single = setup && safe_read(setup + 0x1f24, &mode, 1) && (mode & 2), host = single || lf_is_host();
	if (iron && control != ML_POOL_ID)
		return pr_cmd ? pr_cmd(control, *value, host) : 1; /* the presets' controls (presets.c) */
	if (!ml_ok)
		return iron;
	if (control == ML_POOL_ID) {
		int m = *value - ML_MAP;
		if (host && m >= ML_FIRST && m <= ML_NEWLAST && (ml_listable() >> m & 1) && ml_active(setup)) {
			ml_list ^= ML_BIT(m);
			ml_texts();
			ml_save();
			logline("MAPS %s %s the Map Pool (%d map%s)", ml_name(m), (ml_list >> m & 1) ? "added to" : "taken out of",
			        ml_count(ml_list), ml_count(ml_list) == 1 ? "" : "s");
			ml_pool_reopen = 1, ml_pool_up = 0; /* the list stays open for the next map */
		} else if (*value == ML_DONE)
			ml_pool_reopen = 0;
		ml_pool_dirty = 1; /* refilled at the next tick */
		return 1;
	}
	if (control != ML_STYLE_CONTROL)
		return 0;
	int k = *value - ML_ONE, own = *value == ML_ROW || *value == ML_AWAY || (k >= 0 && k < NM_COUNT);
	unsigned char *combo = ml_style_combo(setup);
	if (!combo || !host)
		return own; /* never an IRoN value to the game */
	if (k >= 0 && k < NM_COUNT) { /* one of IRoN's maps picked */
		ml_pool_on = 0, ml_one = 1 + k;
		ml_swap(combo, ml_chosen());
		ml_save();
		logline("MAPS IRoN's map %s chosen: played when every player has it, otherwise %s", nm_name[k],
		        nm_base[k] ? ml_names[nm_base[k]] : "a random map");
		*value = ML_SECRET;
	} else if (*value == ML_ROW) { /* Map Pool picked */
		ml_pool_on = 1, ml_one = 0;
		ml_swap(combo, 0);
		ml_save();
		logline("MAPS Map Pool chosen (%d map%s ticked): the match starts on one of them; the others see Secret Random",
		        ml_count(ml_list), ml_count(ml_list) == 1 ? "" : "s");
		*value = ML_SECRET;
	} else if (*value == ML_AWAY || (*value != ML_SECRET && ml_chosen() >= 0) || /* Secret Random or another style */
	           (ml_chosen() >= 0 && combo == ml_row_combo && ml_style_row(combo) && ml_rowp[ml_chosen()] &&
	            *(int *)(ml_rowp[ml_chosen()] + 0x18) != ML_SECRET)) { /* 3 from the game's own row: the list was on another style,
	                                                                    * and a choice of ours from an earlier room still noted */
		if (ml_chosen() >= 0)
			logline(ml_pool_on ? "MAPS Map Pool off" : "MAPS IRoN's map off");
		ml_pool_on = ml_one = 0;
		ml_swap(combo, -1);
		ml_save();
		if (*value == ML_AWAY)
			*value = ML_SECRET;
	}
	return 0;
}

/* the inputs of the roll, from the host's own dropdowns (the values the start copies into the settings) */
static int ml_inputs(unsigned char *setup, int *team, int *pre)
{
	int t = ml_value(ml_combo(setup, ML_TEAM_CONTROL)), a = ml_value(ml_combo(setup, ML_AGE_CONTROL)),
	    e = ml_value(ml_combo(setup, ML_ENDAGE_CONTROL));
	if (t < 0 || a < 0 || e < 0)
		return 0;
	*team = t, *pre = a == 9 && e != 0;
	return 1;
}

/* another player's room: a map of IRoN's the host chose by name is shown by name in this PC's Map Style box too (when it
 * will be played: everyone has it). One out of the host's Map Pool stays secret. */
static void ml_guest(unsigned char *setup, unsigned char *style)
{
	unsigned char *conn = 0;
	unsigned seed = 0;
	int team = 0, pre = 0, open = 0, k = -1;
	if (nm_ready && nm_everyone && ml_value(style) == ML_SECRET && ml_conn_pp && safe_read(ml_conn_pp, &conn, 4) && conn &&
	    safe_read(conn + ML_CONN_SEED, &seed, 4) && ml_inputs(setup, &team, &pre)) {
		k = nm_decode(seed, &open);
		if (!open || (k >= 0 && !nm_fits(k, ml_roll(seed, team, pre))))
			k = -1;
	}
	if (k < 0 && style != ml_row_combo)
		return; /* nothing of ours in this list */
	for (int i = 0; i < NM_COUNT; i++)
		wsprintfW(ml_one_text[i], L"#ICON%d%hs (IRoN)", nm_icon[i], nm_name[i]);
	ml_swap(style, k < 0 ? -1 : 1 + k);
}

/* The room's seed, sent to the other players. The game's own "send what changed" (0x0094E200, host only, no arguments)
 * compares the settings with its copy of what was sent last; the game calls it after a click in the setup window and
 * never by itself, not at the start either. IRoN writes the seed at a tick, after the click: until core v35 it stayed on
 * this PC unless the host clicked something else afterwards, and the match began on two different maps (live 2026-12-22:
 * out of sync at frame 3; the Map Pool of 2.3 the same). So IRoN calls it as soon as the seed differs from the copy. */
typedef void(__cdecl *ml_send_fn)(void);
static ml_send_fn ml_send; /* (tests: a fake) */
/* IRoN's own update must not meet a change of the host's (found 2026-12-23, four copies in one room). The service's reply to
 * an update writes that update's values over this PC's, so a slot the host opened and applied while an update of IRoN's
 * was under way went back to closed for everybody else: his window said "open", the online list "no free place", and it
 * stayed so. The game marks what the host has changed and not applied yet: eight bytes for the slots (Apply: 0x005AE660) and
 * one for the settings (0x005AE630). While one is set, and for a moment after Apply, IRoN sends nothing. The match cannot
 * start meanwhile (the game greys the host's button), and at the countdown nothing waits. */
#define ML_PENDING_AT 0x33ac /* in the setup window */
#define ML_QUIET_MS 700      /* the service's reply takes 0.3 s (the median of 293 in a real log) */
static DWORD ml_pending_at;
static int ml_pending;
static int ml_hold(void)
{
	unsigned char *setup = 0, mode = 0, p[9];
	int any = 0;
	if (!ml_setup_pp || !safe_read(ml_setup_pp, &setup, 4) || !setup || !safe_read(setup + 0x1f24, &mode, 1) || (mode & 2) ||
	    !safe_read(setup + ML_PENDING_AT, p, sizeof p))
		return ml_pending = 0;
	for (int i = 0; i < 9; i++)
		any |= p[i];
	DWORD now = GetTickCount();
	if (any)
		ml_pending = 1, ml_pending_at = now;
	else if (ml_pending && now - ml_pending_at >= ML_QUIET_MS)
		ml_pending = 0;
	return ml_pending && !td_countdown();
}
/* PlayFab refused one of our posts (netproxy.c, case 8): the game copied what it posted as "sent" when it posted it, so
 * neither it nor IRoN would send that again. The copies of the two numbers IRoN depends on (the seed, the check boxes)
 * are made to differ: both go out again at the next tick, a few times at most. */
static LONG ml_refused;
static int ml_again;
static DWORD ml_again_at;
static void ml_post_refused(void) { InterlockedExchange(&ml_refused, 1); }
static void ml_resend(unsigned char *conn)
{
	if (ml_hold() || !InterlockedExchange(&ml_refused, 0))
		return;
	DWORD now = GetTickCount();
	if (now - ml_again_at > 60000)
		ml_again = 0;
	ml_again_at = now;
	unsigned v[2] = {0, 0};
	if (!conn || ml_again >= 5 || !readable(conn + ML_CONN_SENT, 8) || !safe_read(conn + ML_CONN_SEED, v, 8))
		return;
	ml_again++;
	*(unsigned *)(conn + ML_CONN_SENT) = ~v[0]; /* +0xC81 and +0x2BA: the seed; +0xC85 and +0x2BE: the check boxes */
	*(unsigned *)(conn + ML_CONN_SENT + 4) = ~v[1];
	if (ml_send)
		RQ_GAME(ml_send());
	logline("MAPS the lobby service refused an update: the room's seed and check boxes sent again (%d)", ml_again);
}
static void ml_send_seed(unsigned char *conn)
{
	static unsigned tried;
	static int tries, logged;
	unsigned seed = 0, sent = 0;
	if (ml_hold() || !ml_send || !safe_read(conn + ML_CONN_SEED, &seed, 4) || !safe_read(conn + ML_CONN_SENT, &sent, 4) || seed == sent)
		return;
	if (seed != tried)
		tried = seed, tries = 0;
	if (tries >= 5)
		return;
	tries++;
	RQ_GAME(ml_send());
	safe_read(conn + ML_CONN_SENT, &sent, 4);
	if (logged < 30 || sent != seed)
		logged++, logline(sent == seed ? "MAPS the room's seed sent to the other players" : "MAPS the room's seed could NOT be sent (try %d)", tries);
}

/* every lobby tick (main thread): the controls; as host (or a game alone), the seed */
static void ml_tick(void *self)
{
	unsigned char *setup = 0, mode = 0;
	unsigned flags = 0;
	if (!ml_ok || !ml_setup_pp || !safe_read(ml_setup_pp, &setup, 4) || !setup || !safe_read(setup + 0x1f24, &mode, 1)) {
		ml_last_setup = ml_pool = 0;
		return;
	}
	int single = mode & 2;
	int host = single || (safe_read((char *)self + NETSYS_FLAGS, &flags, 4) && (flags & 1) && !(flags & 0x40));
	if (setup != ml_last_setup) {
		ml_last_setup = setup;
		ml_pool = ml_find ? ml_find(setup, L"ronfix_pool") : 0;
		if (!ml_pool) /* not found by name (2026-12-20, live): by id among the options panel's children */
			ml_pool = ml_child(ml_style_combo(setup), ML_POOL_ID);
		static int logged;
		if (logged++ < 3)
			logline("MAPS the setup window %p: the Pool dropdown %s", setup, ml_pool ? "found" : "NOT found");
		ml_pool_dirty = 1, ml_need_layout = 1, ml_row_combo = 0;
	}
	if (host && !single && ml_conn_pp) {
		unsigned char *conn = 0;
		safe_read(ml_conn_pp, &conn, 4);
		int held = ml_pending;
		ml_resend(conn);
		if (held && td_countdown() && conn) /* started within a moment of Apply: the seed that waited goes out now, once */
			ml_pending = 0, ml_send_seed(conn);
	}
	unsigned char *style = ml_style_combo(setup);
	if (!host && style)
		ml_guest(setup, style);
	if (!host || !style) {
		if (ml_pool && ml_show(ml_pool, 0) && ml_rowpatch && ml_relayout) /* not the host (any more) */
			RQ_GAME(ml_relayout(setup, 0, 0));
		return;
	}
	int new_ok = nm_ready && (single ? gs_solo && gs_rules_ready : nm_everyone);
	ml_one_texts(new_ok);
	ml_style_row(style);
	ml_swap(style, ml_value(style) == ML_SECRET ? ml_chosen() : -1);
	for (int i = 0; i < NM_COUNT; i++)
		ml_row_retext(1 + i);
	int active = ml_active(setup), one = ml_one_active(setup);
	if (ml_pool) {
		if (!ml_open(ml_pool)) { /* its list open: left as it is */
			if (ml_pool_dirty || active != ml_pool_was_active || !lf_entry(ml_pool, ML_SUM))
				ml_pool_fill(ml_pool, active), ml_pool_dirty = 0;
			else if (ml_value(ml_pool) != ML_SUM)
				*(int *)(ml_pool + 0x568) = ML_SUM; /* after a pick the dropdown shows the summary again */
		}
		ml_pool_was_active = active;
		if (ml_pool_reopen && ++ml_pool_reopen > 12)
			ml_pool_reopen = 0; /* too late: left as it is */
		else if (ml_pool_reopen && (ml_open(ml_pool) || (ml_button && ml_button())))
			ml_pool_up = 0; /* not closed yet, or the click not over yet */
		else if (ml_pool_reopen && ++ml_pool_up >= 2) {
			ml_pool_reopen = 0;
			if (active && ml_open_list && ml_shown(ml_pool) && !td_countdown())
				RQ_GAME(ml_open_list(ml_pool, 0, 0));
		}
		/* shown only while the Map Pool is chosen (the layout file's visible="0" does not hide it: live 2026-12-20); a
		 * change, or a window just opened (laid out before the Pool was found), is laid out at once: the game's layout
		 * with our step */
		int want = active && ml_rowpatch && ml_relayout && ml_help_safe; /* the mouse on it must never reach the game's help code */
		if (!td_countdown()) {
			int changed = ml_show(ml_pool, want);
			if ((changed || ml_need_layout) && ml_rowpatch && ml_relayout) {
				ml_need_layout = 0;
				RQ_GAME(ml_relayout(setup, 0, 0));
				static int shown_logged;
				if (changed && shown_logged++ < 6)
					logline("MAPS the Pool dropdown %s", want ? "shown right below Map Style" : "hidden");
			}
		}
	}
	int team = 0, pre = 0;
	if (!(active || one || ml_value(style) == ML_SECRET) || td_countdown() || !ml_inputs(setup, &team, &pre))
		return;
	/* the game's own Secret Random, also a Map Pool with nothing (possible) ticked: only no map of IRoN's by accident */
	int plain = !(active || one) || !ml_wanted(team, new_ok);
	unsigned char *where = 0;
	unsigned seed = 0;
	if (single) {
		if (!ml_settings_pp || !safe_read(ml_settings_pp, &where, 4) || !where)
			return;
		where += 0x10;
	} else {
		if (!ml_send || !ml_conn_pp || !safe_read(ml_conn_pp, &where, 4) || !where)
			return; /* a seed that cannot be sent is never changed */
		ml_send_seed(where);
		where += ML_CONN_SEED;
	}
	if (!safe_read(where, &seed, 4))
		return;
	if (plain) { /* a seed left by a map of IRoN's chosen before would still name it */
		if (nm_decode(seed, 0) >= 0) {
			do
				seed = ml_rand32();
			while (!seed || nm_decode(seed, 0) >= 0);
			*(unsigned *)where = seed;
			if (!single)
				ml_send_seed(where - ML_CONN_SEED);
		}
		return;
	}
	ml_set want = ml_wanted(team, new_ok);
	int m = ml_result(seed, team, pre, new_ok);
	static ml_set key_list;
	static int key_team, key_pre;
	int ours = ml_last_seed && seed == ml_last_seed, same = key_list == want && key_team == team && key_pre == pre;
	if (seed && m > 0 && (want >> m & 1) && (!ours || same))
		return; /* the seed already gives a wanted map (one of ours: chosen for these maps and inputs) */
	unsigned s = ml_choose(team, pre, new_ok);
	if (!s)
		return;
	key_list = want, key_team = team, key_pre = pre;
	*(unsigned *)where = s;
	if (!single)
		ml_send_seed(where - ML_CONN_SEED);
	if (s != ml_last_seed) {
		const char *whose = single ? "the game's" : "the room's";
		if (one)
			logline("MAPS %s seed set for %s", whose, new_ok ? nm_name[ml_one - 1] : "its stand-in: not every player has IRoN's maps");
		else
			logline("MAPS %s seed set for the Map Pool (%d map%s possible%s); the map stays secret", whose, ml_count(want), ml_count(want) == 1 ? "" : "s",
			        new_ok || !(ml_list >> ML_NEW) ? "" : ", stand-ins for IRoN's: not every player has them");
	}
	ml_last_seed = s;
}

/* ---- the setupwin copy: IRoN's controls in the options panel, all hidden at first. The game places its own option
 * rows in code (47 + 26 n, whatever the layout's POSITIONING says; ml_row_step), so the copy leaves them as they are.
 * The Pool is placed by ml_row_step while it is shown (its POSITIONING only counts before that) and hidden by ml_tick
 * otherwise; the title is its label. The presets' controls come with presets.c. */
static const char ml_xml_ins[] = "\r\n      <POSITIONING x=\"192\" y=\"73\">"
                                 "\r\n        <COMBOBOX name=\"ronfix_pool\" id=\"29697\" title=\"Maps:\" show=\"0\" visible=\"0\" width=\"198\" height=\"21\"/>"
                                 "\r\n      </POSITIONING>";

/* the presets' controls (presets.c): after the lower options panel's rows (CUSTOMWIN, its POSITIONING at x 170, y 48
 * with rules8 to rules28); hidden at first, placed by that panel's layout step while shown. The name box is the game's
 * EDITBOX (the chat box's kind), which draws no title here (live 2026-12-20): its label is the title of a combo with no
 * row (it draws its title, no arrow, and a click on it opens nothing) under the box, as large as the box, so the box,
 * made after it and so in front, covers its frame (2 pixels wide, the frame's corners stood out left of the box). The
 * titles end in spaces, as the game's own titled boxes do: in the lower panel "Preset:" lost its colon and "Save as:"
 * showed as "Save" (the title seems laid out narrower than it is drawn). The ban list (ronfix_bans, without a title as
 * the game's player slots) shares the name box's row in an online room. */
static const char pr_xml_ins[] = "\r\n      <POSITIONING x=\"170\" y=\"48\">"
                                 "\r\n        <COMBOBOX name=\"ronfix_preset\" id=\"29698\" title=\"Preset:   \" show=\"0\" visible=\"0\" width=\"155\" height=\"21\"/>"
                                 "\r\n        <COMBOBOX name=\"ronfix_bans\" id=\"29701\" show=\"0\" visible=\"0\" width=\"155\" height=\"21\"/>"
                                 "\r\n        <COMBOBOX name=\"ronfix_preset_label\" id=\"29700\" title=\"Name:   \" show=\"0\" visible=\"0\" width=\"155\" "
                                 "height=\"21\"/>"
                                 "\r\n        <EDITBOX name=\"ronfix_preset_name\" id=\"29699\" show=\"0\" visible=\"0\" width=\"155\" "
                                 "height=\"21\" text_limit=\"24\"/>"
                                 "\r\n      </POSITIONING>";

/* the switches No Armageddon and No Nukes (nukes.c): a sixth row of check boxes in the RULESWIN, one under each of the
 * game's two columns. In an online room each column has five (check0-4 right, check5-9 left: check10 is never asked for),
 * from y 584 on, 26 apart; for a sixth in the same place they go 22 apart, from 582 on (ml_xml_rows). */
static const char nk_xml_fmt[] = "\r\n      <POSITIONING y=\"%d\">"
                                 "\r\n        <CHECK name=\"ronfix_noarmageddon\" id=\"29702\" title=\"No Armageddon\" show=\"0\" right_inverse=\"14\" "
                                 "percent_width=\"-400\" height=\"21\"/>"
                                 "\r\n      </POSITIONING>"
                                 "\r\n      <POSITIONING x=\"20\" y=\"%d\">"
                                 "\r\n        <CHECK name=\"ronfix_nonukes\" id=\"29703\" title=\"No Nukes\" show=\"0\" percent_width=\"400\" height=\"21\"/>"
                                 "\r\n      </POSITIONING>";
/* IRoN Players Only (ironroom.c), a seventh row in the left column: then all go 21 apart, their own height, and the window
 * gets 15 pixels more (its lower edge at 760 of the 768 the smallest screen has) */
static const char ir_xml_ins[] = "\r\n      <POSITIONING x=\"20\" y=\"708\">"
                                 "\r\n        <CHECK name=\"ronfix_irononly\" id=\"29704\" title=\"IRoN Players Only\" show=\"0\" percent_width=\"400\" height=\"21\"/>"
                                 "\r\n      </POSITIONING>";
static char nk_xml_ins[sizeof nk_xml_fmt + 8]; /* with the sixth row's place: 692, or 687 when a seventh follows */
static const char ir_xml_high[] = " height=\"725\"", ir_xml_higher[] = " height=\"740\"";
static const char nk_xml_right[] = "<POSITIONING y=\"584\" inc_y=\"26\">", nk_xml_left[] = "<POSITIONING x=\"20\" y=\"584\" inc_y=\"26\">";

/* the end of the group whose POSITIONING starts at a (past its </POSITIONING>), if it holds both controls; -1 = not */
static int ml_group_end(const char *src, DWORD n, int a, const char *has1, const char *has2)
{
	int depth = 0;
	for (int i = a; i + 14 <= (int)n; i++) {
		if (!uis_find(src + i, 12, "<POSITIONING"))
			depth++;
		else if (!uis_find(src + i, 14, "</POSITIONING>") && --depth == 0) {
			int e = i + 14;
			return uis_find(src + a, (DWORD)(e - a), has1) >= 0 && uis_find(src + a, (DWORD)(e - a), has2) >= 0 ? e : -1;
		}
	}
	return -1;
}
/* where a window's group goes in: right after the group at `group` inside the first `win` element; -1 = not there */
static int ml_xml_at(const char *src, DWORD n, const char *win, const char *group, const char *has1, const char *has2)
{
	int w = uis_find(src, n, win);
	if (w < 0)
		return -1;
	int a = w + uis_find(src + w, n - (DWORD)w, group);
	return a < w ? -1 : ml_group_end(src, n, a, has1, has2);
}
/* the copy: the Pool right after the first group of the RULESWIN (its POSITIONING at x 192, y 55, which holds rules1 =
 * Map Style and rules6), the presets' controls after the CUSTOMWIN's rows, each only while offered and where the layout
 * is as expected; 0 = neither: nothing handed over */
static char *ml_xml_make(const char *src, DWORD n, DWORD *out_n)
{
	pr_xml_ok = ml_xml_pool = nk_xml_ok = ir_xml_ok = 0;
	if (uis_find(src, n, "ronfix_pool") >= 0 || uis_find(src, n, "ronfix_preset") >= 0)
		return 0;
	int at[3] = {-1, -1, -1}, rows[2] = {-1, -1}, high = -1; /* high: the RULESWIN's height, when a seventh row comes in */
	const char *ins[3] = {ml_xml_ins, pr_xml_ins, nk_xml_ins};
	if (ml_ok)
		at[0] = ml_xml_at(src, n, "<RULESWIN ", "<POSITIONING x=\"192\" y=\"55\">", "<COMBOBOX name=\"rules1\" ", "<COMBOBOX name=\"rules6\" ");
	if (pr_on)
		at[1] = ml_xml_at(src, n, "<CUSTOMWIN ", "<POSITIONING x=\"170\" y=\"48\" inc_y=\"24\">", "<COMBOBOX name=\"rules8\" ",
		                  "<COMBOBOX name=\"rules28\" ");
	if (nk_ready) { /* both columns as expected, the left one (which comes second) holds check5 to check10 */
		int win = uis_find(src, n, "<RULESWIN ");
		if (win >= 0)
			for (int i = 0; i < 2; i++) {
				int k = uis_find(src + win, n - (DWORD)win, i ? nk_xml_left : nk_xml_right);
				rows[i] = k < 0 ? -1 : win + k;
			}
		if (rows[0] >= 0 && rows[1] > rows[0] && ml_xml_at(src, n, "<RULESWIN ", nk_xml_right, "<CHECK name=\"check0\" ", "<CHECK name=\"check4\" ") >= 0)
			at[2] = ml_xml_at(src, n, "<RULESWIN ", nk_xml_left, "<CHECK name=\"check5\" ", "<CHECK name=\"check9\" ");
		if (at[2] >= 0 && ir_ready) {
			int end = win + uis_find(src + win, n - (DWORD)win, ">"), k = uis_find(src + win, n - (DWORD)win, ir_xml_high);
			if (k >= 0 && end > win && win + k < end)
				high = win + k;
		}
	}
	if (at[0] < 0 && at[1] < 0 && at[2] < 0)
		return 0;
	wsprintfA(nk_xml_ins, nk_xml_fmt, high >= 0 ? 687 : 692, high >= 0 ? 687 : 692);
	DWORD extra = high >= 0 ? (DWORD)lstrlenA(ir_xml_ins) : 0;
	for (int j = 0; j < 3; j++)
		extra += at[j] >= 0 ? (DWORD)lstrlenA(ins[j]) : 0;
	char *o = HeapAlloc(GetProcessHeap(), 0, n + extra + 1);
	if (!o)
		return 0;
	volatile char *w = o;
	DWORD k = 0;
	for (int i = 0; i <= (int)n; i++) {
		for (int j = 0; j < 3; j++)
			if (at[j] == i)
				for (const char *c = ins[j]; *c; c++)
					w[k++] = *c;
		if (high >= 0 && at[2] == i)
			for (const char *c = ir_xml_ins; *c; c++)
				w[k++] = *c;
		if (i == high)
			for (const char *c = ir_xml_higher; *c; c++)
				w[k++] = *c, i++;
		if (at[2] >= 0 && (i == rows[0] || i == rows[1])) { /* the game's two columns: from 582 on, 22 or 21 apart */
			char closer[48];
			wsprintfA(closer, i == rows[0] ? "<POSITIONING y=\"582\" inc_y=\"%d\">" : "<POSITIONING x=\"20\" y=\"582\" inc_y=\"%d\">", high >= 0 ? 21 : 22);
			for (const char *c = closer; *c; c++)
				w[k++] = *c, i++;
		}
		if (i < (int)n)
			w[k++] = src[i];
	}
	w[k] = 0;
	*out_n = k;
	pr_xml_ok = at[1] >= 0, ml_xml_pool = at[0] >= 0, nk_xml_ok = at[2] >= 0, ir_xml_ok = high >= 0;
	return o;
}
static int ml_cf_redirect(DWORD *sp)
{
	const WCHAR *p = (const WCHAR *)sp[1];
	if (ml_setup_xml[0] && !(sp[2] & GENERIC_WRITE) && uis_is_data_file(p, L"setupwin.xml")) {
		sp[1] = (DWORD)ml_setup_xml;
		return 1;
	}
	return ml_cf_next ? ml_cf_next(sp) : 0;
}
static int ml_files(void)
{
	char p[MAX_PATH + 64], q[MAX_PATH + 64];
	DWORD n = 0, on = 0;
	wsprintfA(p, "%sData\\setupwin.xml", dir);
	char *src = (char *)uis_read_file(p, &n), *o = src ? ml_xml_make(src, n, &on) : 0;
	wsprintfA(q, "%sronfix", dir);
	CreateDirectoryA(q, NULL);
	wsprintfA(q, "%sronfix\\setupwin-ronfix.xml", dir);
	int ok = o && uis_write_file(q, o, on);
	if (ok)
		MultiByteToWideChar(CP_ACP, 0, q, -1, ml_setup_xml, MAX_PATH);
	if (src)
		HeapFree(GetProcessHeap(), 0, src);
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	return ok;
}

/* An IRoN control by its id: a sibling of the Map Style combo, in its parent's child lists (found live 2026-12-20:
 * the options panel, setup window +0x2A6C, holds its children at +0x284 with the count at +0x288; the other lists
 * that hold them are tried after). A control is a window of the combo's class (its vtable) with the id at +0x0C. */
static unsigned char *ml_child(unsigned char *sibling, int id)
{
	static const int lists[4] = {0x284, 0x090, 0x0ac, 0x528};
	unsigned char *parent = 0, **arr = 0, *e = 0;
	void *vt = 0, *evt = 0;
	int n = 0, eid = 0;
	if (!sibling || !safe_read(sibling, &vt, 4) || !safe_read(sibling + 0x74, &parent, 4) || !parent)
		return 0;
	for (int k = 0; k < 4; k++) {
		if (!safe_read(parent + lists[k], &arr, 4) || !arr)
			continue;
		if (!safe_read(parent + lists[k] + 4, &n, 4) || n <= 0 || n > 1024)
			n = 256;
		for (int i = 0; i < n; i++)
			if (safe_read(arr + i, &e, 4) && e && safe_read(e, &evt, 4) && evt == vt && safe_read(e + 0x0c, &eid, 4) && eid == id)
				return e;
	}
	return 0;
}
/* the game's find-a-child-by-name (window vtable +0x68), with the name as a game string */
static unsigned char *ml_find_real(unsigned char *win, const WCHAR *name)
{
	void **vt = 0;
	if (!win || !safe_read(win, &vt, 4) || !vt)
		return 0;
	ml_gstr(name);
	return ((ml_find_vfn)vt[0x68 / 4])(win, ml_gs, -1, 0);
}

/* at start-up, after lf_menu_install (the click hook); also the presets' share (presets.c's pr_install follows) */
static void ml_install(const char *ini, int menu_hooked)
{
	ml_load(ini);
	pr_enabled = (int)GetPrivateProfileIntA("lobby", "Presets", 1, ini) == 1;
	ml_setup_pp = (unsigned char **)(exe_base + RVA_SETUPWIN_PTR);
	ml_conn_pp = (unsigned char **)(exe_base + RVA_SLOT_TABLE_PTR);
	ml_settings_pp = (unsigned char **)(exe_base + RVA_PLAYERS_PTR);
	ml_find = ml_find_real;
	if (exe_ok && lf_seh2_at(0x0094e200, 0x00aa5e70) && bytes_are(LF_EX(0x0094e200) + 24, "83ec60"))
		ml_send = (ml_send_fn)LF_EX(0x0094e200);
	ml_ok = exe_ok && ml_enabled && menu_hooked;
	pr_on = exe_ok && pr_enabled && menu_hooked;
	if ((ml_ok || pr_on) && lf_seh_at(0x00526cd0, 0x00a7d900))
		ml_clear = (ml_clear_fn)LF_EX(0x00526cd0);
	int layout = 0;
	if ((ml_ok || pr_on) && uis_cf_attach() && ml_files()) {
		ml_cf_next = uis_cf_more;
		uis_cf_more = ml_cf_redirect;
		layout = 1;
	}
	/* the game's place call and its layout (shared with the presets), then the Pool's row: the layout's step
	 * (0x005B6A49, then its copy of the top at 0x005B6A54), each as in this build; else the Pool is never shown */
	unsigned char *at = LF_EX(0x005b6a49);
	if (layout && bytes_are(LF_EX(0x005b6a0c), "8d966c2a0000") && bytes_are(LF_EX(0x00a54080), "558bec51894dfc8b4dfce8") &&
	    lf_seh_at(0x005b44b0, 0x00a86324)) {
		ml_place = (ml_place_fn)LF_EX(0x00a54080);
		ml_relayout = (ml_relayout_fn)LF_EX(0x005b44b0);
		void **cvt = (void **)LF_EX(0x00b52ac4); /* the combo class's click handler, to open the Pool's list again */
		if (cvt[0xdc / 4] == LF_EX(0x00527c10) && bytes_are(LF_EX(0x00527c10), "558bec83e4f883ec0c53568bf1") && bytes_are(LF_EX(0x00527c82), "c20800"))
			ml_open_list = (ml_open_fn)LF_EX(0x00527c10);
		unsigned char code[11] = {0xE8, 0, 0, 0, 0, 0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00}; /* call ml_row_thunk; a 6-byte nop */
		*(int *)(code + 1) = (int)((unsigned char *)ml_row_thunk - (at + 5));
		if (ml_ok && bytes_are(at, "8b45d0660145b4660145b68b45b48945d4") && bytes_are(LF_EX(0x005b6a46), "ff5220") && write_code(at, code, 11))
			ml_rowpatch = 1;
	}
	if (!ml_enabled)
		logline("MAPS Map Pool off ([maps] Rows=0)");
	else if (!ml_ok)
		logline("MAPS Map Pool NOT possible: the lobby's click is not watched (unexpected code)");
	else
		logline("MAPS Map Pool on ([maps] Rows=1): \"Map Pool\" in the Map Style list%s; %d map%s ticked%s",
		        layout && ml_xml_pool && ml_rowpatch && ml_help_safe ? ", the Pool dropdown right below it while chosen"
		        : layout && ml_xml_pool && ml_rowpatch               ? " (the Pool dropdown NOT shown: the game's help box code not as expected)"
		        : layout && ml_xml_pool              ? " (the Pool dropdown NOT shown: the layout's code not as expected)"
		                              : " (the Pool dropdown NOT added: setupwin.xml not as expected)",
		        ml_count(ml_list), ml_count(ml_list) == 1 ? "" : "s", ml_pool_on ? ", Map Pool chosen" : "");
	if (ml_ok && !ml_send)
		logline("MAPS online rooms keep the game's own maps: the function that sends a room's settings is not as expected");
}
