/* Unit tests for maplist.c (the host's Map Pool): the roll, the list in ronfix.ini, the seed choice, "Map Pool" in the
 * Map Style combo (the value swap), the Pool dropdown, the clicks, the seed as host and in a game alone, the setupwin
 * copy. Included by thunk_test.c after lobbyfix_tests.c (reuses lf_fcol, the log capture, zero). */

#define ML_T_ROWS 48
struct ml_tcombo {
	unsigned char c[0x600], ent[ML_T_ROWS][0x40], *arr[ML_T_ROWS];
	WCHAR text[ML_T_ROWS][120];
};
static struct ml_tcombo ml_tstyle, ml_tpool, ml_tteam, ml_tage, ml_tend;
static unsigned char ml_fsetup[0x3400], *ml_fsetup_ptr, ml_fconn[0xd00], *ml_fconn_ptr, ml_fst[0x80], *ml_fst_ptr, ml_fns[0x80],
	*ml_fns_ptr;
static struct ml_tcombo *ml_tof(void *combo)
{
	struct ml_tcombo *all[5] = {&ml_tstyle, &ml_tpool, &ml_tteam, &ml_tage, &ml_tend};
	for (int k = 0; k < 5; k++)
		if ((unsigned char *)combo == all[k]->c)
			return all[k];
	return 0;
}
static int THISCALL ml_fake_add(void *combo, void *gs, int value, DWORD a, DWORD b, DWORD c, DWORD d, DWORD e, DWORD f, DWORD g, DWORD h)
{
	(void)a, (void)b, (void)c, (void)d, (void)e, (void)f, (void)g, (void)h;
	struct ml_tcombo *t = ml_tof(combo);
	int n = t ? *(int *)(t->c + 0x274) : ML_T_ROWS;
	if (!t || n >= ML_T_ROWS)
		return 0;
	zero(t->ent[n], 0x40);
	*(int *)(t->ent[n] + 0x18) = value;
	const WCHAR *s = *(const WCHAR *const *)gs;
	int k = 0;
	for (; s[k] && k < 119; k++)
		t->text[n][k] = s[k]; /* the game's copy of the text */
	t->text[n][k] = 0;
	*(WCHAR **)(t->ent[n] + 0x24) = t->text[n];
	t->arr[n] = t->ent[n];
	*(int *)(t->c + 0x274) = n + 1;
	return 1;
}
static void __attribute__((fastcall)) ml_fake_clear(void *combo)
{
	struct ml_tcombo *t = ml_tof(combo);
	if (t)
		*(int *)(t->c + 0x274) = 0;
}
static void ml_tcombo_init(struct ml_tcombo *t, int rows, int value)
{
	zero(t->c, sizeof t->c);
	for (int r = 0; r < rows; r++) {
		zero(t->ent[r], 0x40);
		*(int *)(t->ent[r] + 0x18) = r;
		t->arr[r] = t->ent[r];
	}
	*(int *)(t->c + 0x274) = rows;
	*(unsigned char ***)(t->c + 0x280) = t->arr;
	*(int *)(t->c + 0x568) = value;
}
static unsigned char *ml_fake_find(unsigned char *win, const WCHAR *name)
{
	return win == ml_fsetup && !lstrcmpW(name, L"ronfix_pool") ? ml_tpool.c : 0;
}
static void ml_tsetup(int mode, int team, int age, int endage)
{
	zero(ml_fsetup, sizeof ml_fsetup);
	ml_fsetup[0x1f24] = (unsigned char)mode;
	ml_tcombo_init(&ml_tstyle, 23, ML_SECRET);
	ml_tcombo_init(&ml_tpool, 0, 0);
	ml_tcombo_init(&ml_tteam, 0, team);
	ml_tcombo_init(&ml_tage, 0, age);
	ml_tcombo_init(&ml_tend, 0, endage);
	*(unsigned char **)(ml_fsetup + ML_COMBO_AT(ML_STYLE_CONTROL)) = ml_tstyle.c;
	*(unsigned char **)(ml_fsetup + ML_COMBO_AT(ML_TEAM_CONTROL)) = ml_tteam.c;
	*(unsigned char **)(ml_fsetup + ML_COMBO_AT(ML_AGE_CONTROL)) = ml_tage.c;
	*(unsigned char **)(ml_fsetup + ML_COMBO_AT(ML_ENDAGE_CONTROL)) = ml_tend.c;
	ml_fsetup_ptr = ml_fsetup;
	ml_last_setup = 0;
}
static int ml_tindex(struct ml_tcombo *t, unsigned char *e)
{
	for (int r = 0; r < *(int *)(t->c + 0x274); r++)
		if (t->arr[r] == e)
			return r;
	return -1;
}
static const WCHAR *ml_ttext(struct ml_tcombo *t, int value)
{
	unsigned char *e = lf_entry(t->c, value);
	return e ? *(const WCHAR **)(e + 0x24) : 0;
}
static int ml_wstarts(const WCHAR *s, const char *p)
{
	if (!s)
		return 0;
	while (*p)
		if (*s++ != (WCHAR)(unsigned char)*p++)
			return 0;
	return 1;
}
static int ml_greyed(struct ml_tcombo *t, int value)
{
	unsigned char *e = lf_entry(t->c, value);
	return e && (*(DWORD *)(e + 0x38) & 4);
}
/* the game's "send what changed": the copy of what was sent becomes the settings */
static int ml_tsends, ml_tsend_dead;
static void __cdecl ml_fake_send(void)
{
	ml_tsends++;
	if (!ml_tsend_dead)
		*(unsigned *)(ml_fconn + ML_CONN_SENT) = *(unsigned *)(ml_fconn + ML_CONN_SEED);
}
static unsigned ml_conn_seed(void) { return *(unsigned *)(ml_fconn + ML_CONN_SEED); }
static void ml_tsetup_mode(int mode) { ml_fsetup[0x1f24] = (unsigned char)mode; }

/* the Pool's show, hide and size (its vtable), the game's place and layout */
static void *ml_tvt[16];
static int ml_tsize_w, ml_tsize_h, ml_tplace_l, ml_tplace_t, ml_trelayouts, ml_tlast_bottom;
static int THISCALL ml_fake_show(void *c, int flags)
{
	(void)flags;
	*(DWORD *)((unsigned char *)c + 8) |= 1;
	return 0;
}
static void THISCALL ml_fake_hide(void *c) { *(DWORD *)((unsigned char *)c + 8) &= ~1u; }
static int THISCALL ml_fake_size(void *c, int w, int h, int a, int b)
{
	(void)c, (void)a, (void)b;
	ml_tsize_w = w, ml_tsize_h = h;
	return 0;
}
static int THISCALL ml_fake_place(void *c, int l, int t)
{
	(void)c;
	ml_tplace_l = l, ml_tplace_t = t;
	return 0;
}
static int ml_topens, ml_tbutton;
static int ml_fake_button(void) { return ml_tbutton; }
static int THISCALL ml_fake_open(void *c, int x, int y)
{
	(void)x, (void)y;
	*(DWORD *)((unsigned char *)c + 0x28c + 8) |= 1;
	ml_topens++;
	return 0;
}
static void THISCALL ml_fake_relayout(void *s, unsigned a, int b)
{
	(void)s, (void)a, (void)b;
	ml_trelayouts++;
}
/* the game's layout loop (0x005B6990-0x005B6AA7) over the fake setup window, with the step at 0x005B6A49 ours:
 * the panel's first rect (12, 572, 47, 68), the step 26; tops[id] = where the row went */
static void ml_tlayout(short *tops)
{
	unsigned char fr[0x100], *f = fr + 0x80, *panel = ml_fsetup + ML_PANEL;
	zero(fr, sizeof fr);
	*(short *)(f + 8) = 12, *(short *)(f - 0x50) = 12, *(short *)(f - 0x4e) = 572;
	*(short *)(f - 0x4c) = 47, *(short *)(f - 0x4a) = 68, *(int *)(f - 0x30) = 26;
	for (int k = 0; k < ML_CONTROLS; k++) {
		int id = k == 0x36 ? 0x3f : k == 0x3f ? 0x36 : k;
		unsigned char *c = ml_combo(ml_fsetup, id);
		tops[id] = -1;
		if (!c || *(unsigned char **)(c + 0x74) != panel || !ml_shown(c))
			continue;
		tops[id] = *(short *)(f - 0x4c);
		ml_tlast_bottom = *(short *)(f - 0x4a);
		ml_row_step(f, ml_fsetup, ml_fsetup + 4 * id);
	}
}

static void test_maplist(void)
{
	char ini[MAX_PATH], v[80];
	DWORD n = GetTempPathA(MAX_PATH - 40, ini);
	wsprintfA(ini + n, "ronfix-maplist-%lu.ini", GetTickCount());

	/* 1. the roll, as the game's (seeds checked against diagnostics/map-features/maproll.py; 7 of 7 live) */
	check(ml_roll(193855141, 0, 0) == 10 && ml_roll(193855141, 2, 1) == 10 && ml_roll(181800103, 0, 0) == 18 &&
	          ml_roll(181800103, 0, 1) == 15 && ml_roll(181800103, 2, 1) == 13 && ml_roll(795483, 0, 1) == 7 &&
	          ml_roll(334555393, 0, 0) == 6 && ml_roll(1, 0, 0) == 15 && ml_roll(1, 2, 0) == 13 && ml_roll(0xDEADBEEFu, 0, 1) == 6,
	      "maplist: the Secret Random roll gives the game's maps, with the start-age draw and Assassin's rule");
	int never = 1;
	for (unsigned s = 1; s < 3000; s++) {
		int a = ml_roll(s * 2654435761u, 0, s & 1), b = ml_roll(s * 2654435761u, 2, s & 1);
		if (a < 6 || a > 22 || a == 16 || a == 17 || b == 15 || b == 16 || b == 17)
			never = 0;
	}
	check(never, "maplist: never New World or Colonial Powers, and never Warring States with Assassin");

	/* 2. the list and the choice in ronfix.ini */
	WritePrivateProfileStringA("maps", "List", "6, 9,16,22,x,99,17", ini);
	WritePrivateProfileStringA("maps", "Pool", "1", ini);
	ml_load(ini);
	check(ml_list == ((1u << 6) | (1u << 9) | (1u << 22)) && ml_enabled == 1 && ml_pool_on,
	      "maplist: [maps] List read (no New World, no Colonial Powers, no other numbers), Pool read, Rows on by default");
	ml_list |= 1u << 12;
	ml_pool_on = 0;
	ml_save();
	GetPrivateProfileStringA("maps", "List", "", v, sizeof v, ini);
	check(!lstrcmpA(v, "6,9,12,22") && GetPrivateProfileIntA("maps", "Pool", 7, ini) == 0, "maplist: the list and the choice written back");
	ml_texts();
	check(ml_wstarts(ml_text[12], "[x] Mediterranean") && ml_wstarts(ml_text[7], "[ ] Great Sahara") &&
	          ml_wstarts(ml_sum_text, "Old World, Himalayas, Mediterranean, British Isles"),
	      "maplist: the rows show the ticks, the summary names the ticked maps");
	ml_list = 0x7CFFC0u;
	ml_texts();
	check(ml_wstarts(ml_sum_text, "Old World, Great Sahara, Amazon Rainforest, Himalayas and 11 more"), "maplist: a long pool is cut short in the summary");
	ml_list = 0;
	ml_texts();
	check(ml_wstarts(ml_sum_text, "No map ticked"), "maplist: an empty pool says so");

	/* 3. the seed: a ticked map uniformly, every seed rolls it; none when no ticked map is possible */
	ml_list = (1u << 6) | (1u << 9) | (1u << 22);
	int c6 = 0, c9 = 0, c22 = 0, bad = 0;
	for (int k = 0; k < 900; k++) {
		unsigned s = ml_choose(0, k & 1, 0);
		int m = s ? ml_roll(s, 0, k & 1) : -1;
		m == 6 ? c6++ : m == 9 ? c9++ : m == 22 ? c22++ : bad++;
	}
	check(!bad && c6 > 230 && c9 > 230 && c22 > 230, "maplist: each ticked map about a third of the time, every seed rolls one of them");
	ml_list = 1u << 15;
	check(ml_choose(2, 0, 0) == 0 && ml_choose(0, 0, 0) != 0, "maplist: Warring States alone: nothing with Assassin, a seed without");

	/* 4. "Map Pool" in the Map Style combo: added after the six random styles, host or a game alone */
	lf_add_fn save_add = lf_add;
	const DWORD *save_col = lf_colors;
	void **save_ns = lf_netsys_global;
	lf_add = ml_fake_add, lf_colors = lf_fcol, ml_clear = ml_fake_clear, ml_find = ml_fake_find;
	zero(ml_fns, sizeof ml_fns);
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17; /* host */
	ml_fns_ptr = ml_fns;
	lf_netsys_global = (void **)&ml_fns_ptr;
	ml_setup_pp = &ml_fsetup_ptr, ml_conn_pp = &ml_fconn_ptr, ml_settings_pp = &ml_fst_ptr;
	ml_fconn_ptr = ml_fconn, ml_fst_ptr = ml_fst;
	ml_send = ml_fake_send, ml_tsend_dead = 0;
	lstrcpynA(ml_ini, ini, MAX_PATH);
	ml_ok = 1, ml_pool_on = 0, ml_list = (1u << 6) | (1u << 21);
	ml_texts();
	ml_tsetup(0, 0, 0, 7);
	*(int *)(ml_tstyle.c + 0x568) = 2; /* Random Sea */
	ml_tick(ml_fns);
	unsigned char *row = lf_entry(ml_tstyle.c, ML_ROW);
	check(row && ml_tindex(&ml_tstyle, row) == 6 && *(int *)(ml_tstyle.c + 0x274) == 24 && ml_wstarts(ml_ttext(&ml_tstyle, ML_ROW), "#ICON87Random from Set") &&
	          lf_entry(ml_tstyle.c, 5) && ml_tindex(&ml_tstyle, lf_entry(ml_tstyle.c, 5)) == 5 && ml_tindex(&ml_tstyle, lf_entry(ml_tstyle.c, 6)) == 7,
	      "maplist: \"Random from Set\" (the Map Pool) in the Map Style list right after Secret Random Sea, the rest moved one down");
	ml_tick(ml_fns);
	check(*(int *)(ml_tstyle.c + 0x274) == 24, "maplist: one Map Pool row, not one per tick");

	/* 5. picking it: the game gets Secret Random, the rows swap values so the combo shows Map Pool */
	cap_clear();
	int val = ML_ROW;
	int r = ml_cmd(ML_STYLE_CONTROL, &val);
	check(r == 0 && val == ML_SECRET && ml_pool_on && lf_entry(ml_tstyle.c, ML_SECRET) == row && lf_entry(ml_tstyle.c, ML_AWAY) &&
	          !lf_entry(ml_tstyle.c, ML_ROW) && count_of("MAPS Map Pool chosen (2 maps ticked)") == 1,
	      "maplist: Map Pool picked: the game gets 3, Map Pool's row holds 3, Secret Random's an IRoN value");
	check(GetPrivateProfileIntA("maps", "Pool", 0, ini) == 1, "maplist: the choice saved");
	*(int *)(ml_tstyle.c + 0x568) = ML_SECRET; /* the game took the 3 */
	ml_tick(ml_fns);
	check(lf_entry(ml_tstyle.c, ML_SECRET) == row && *(int *)(ml_tstyle.c + 0x274) == 24, "maplist: the swap holds over the ticks");
	val = ML_AWAY;
	r = ml_cmd(ML_STYLE_CONTROL, &val);
	check(r == 0 && val == ML_SECRET && !ml_pool_on && lf_entry(ml_tstyle.c, ML_ROW) == row && lf_entry(ml_tstyle.c, ML_SECRET) != row &&
	          count_of("MAPS Map Pool off") == 1,
	      "maplist: Secret Random picked while the Map Pool is on: the game gets 3, the rows swap back");
	val = ML_ROW;
	ml_cmd(ML_STYLE_CONTROL, &val);
	val = 12;
	r = ml_cmd(ML_STYLE_CONTROL, &val);
	check(r == 0 && val == 12 && !ml_pool_on && lf_entry(ml_tstyle.c, ML_ROW) == row, "maplist: another style picked: the Map Pool goes off, the style passes");
	val = 9;
	r = ml_cmd(ML_STYLE_CONTROL, &val);
	int other = 5, r2 = ml_cmd(1, &other);
	check(r == 0 && val == 9 && r2 == 0 && other == 5, "maplist: the game's own rows and other controls pass unchanged");
	val = 0x7402;
	check(ml_cmd(0x7402, &val) == 1 && ml_cmd(0x7403, &val) == 1 && ml_cmd(0x74ff, &val) == 1,
	      "maplist: IRoN's other controls (the presets') never reach the game");

	/* 6. the Pool dropdown: the summary and one row per possible map; greyed until the Map Pool is chosen */
	*(int *)(ml_tstyle.c + 0x568) = 12;
	ml_tick(ml_fns);
	check(*(int *)(ml_tpool.c + 0x274) == 17 && *(int *)(ml_tpool.c + 0x568) == ML_SUM && ml_greyed(&ml_tpool, ML_SUM) &&
	          lf_entry(ml_tpool.c, ML_DONE) && !ml_greyed(&ml_tpool, ML_DONE) &&
	          ml_greyed(&ml_tpool, ML_MAP + 6) && !lf_entry(ml_tpool.c, ML_MAP + 16) && ml_wstarts(ml_ttext(&ml_tpool, ML_SUM), "Old World, Nile Delta") &&
	          ml_wstarts(ml_ttext(&ml_tpool, ML_MAP + 6), "[x] Old World") && ml_wstarts(ml_ttext(&ml_tpool, ML_MAP + 7), "[ ] Great Sahara"),
	      "maplist: the Pool dropdown: the summary as its value, 15 map rows (no New World), greyed while Map Pool is off, Done");
	val = ML_MAP + 9;
	r = ml_cmd(ML_POOL_ID, &val);
	check(r == 1 && !(ml_list >> 9 & 1), "maplist: a map row does nothing while the Map Pool is off");
	val = ML_ROW;
	ml_cmd(ML_STYLE_CONTROL, &val);
	*(int *)(ml_tstyle.c + 0x568) = ML_SECRET;
	ml_tick(ml_fns);
	check(!ml_greyed(&ml_tpool, ML_MAP + 9) && ml_greyed(&ml_tpool, ML_SUM), "maplist: with the Map Pool on, the map rows can be picked");
	cap_clear();
	val = ML_MAP + 9;
	r = ml_cmd(ML_POOL_ID, &val);
	check(r == 1 && (ml_list >> 9 & 1) && count_of("MAPS Himalayas added to the Map Pool (3 maps)") == 1, "maplist: a map row ticks the map (never for the game)");
	*(int *)(ml_tpool.c + 0x568) = ML_MAP + 9; /* the dropdown took the picked row */
	ml_topens = 0;
	ml_open_list = ml_fake_open;
	*(DWORD *)(ml_tpool.c + 8) = 5; /* shown */
	*(DWORD *)(ml_tpool.c + 0x28c + 8) = 1; /* the game has not closed the list yet: nothing done */
	ml_tick(ml_fns);
	int early = ml_topens;
	*(DWORD *)(ml_tpool.c + 0x28c + 8) = 0;
	ml_tbutton = 1; /* the click's button still down */
	ml_button = ml_fake_button;
	ml_tick(ml_fns);
	ml_tick(ml_fns);
	int held = ml_topens;
	ml_tbutton = 0;
	ml_tick(ml_fns);
	int one = ml_topens;
	ml_tick(ml_fns);
	check(*(int *)(ml_tpool.c + 0x568) == ML_SUM && ml_wstarts(ml_ttext(&ml_tpool, ML_SUM), "Old World, Himalayas, Nile Delta") &&
	          ml_wstarts(ml_ttext(&ml_tpool, ML_MAP + 9), "[x] Himalayas"),
	      "maplist: at the next tick the dropdown is filled anew: the tick and the summary show, the summary is its value again");
	check(!early && !held && !one && ml_topens == 1,
	      "maplist: after a ticked map its list is opened again, once it has closed and the mouse button has been up two ticks");
	ml_tick(ml_fns);
	val = ML_DONE;
	check(ml_cmd(ML_POOL_ID, &val) == 1, "maplist: Done never reaches the game");
	ml_tick(ml_fns);
	ml_tick(ml_fns);
	check(ml_topens == 1, "maplist: Done (or a click elsewhere) leaves the list closed");
	ml_open_list = 0, ml_button = ml_button_real;
	GetPrivateProfileStringA("maps", "List", "", v, sizeof v, ini);
	check(!lstrcmpA(v, "6,9,21"), "maplist: the pool saved at once");
	val = ML_MAP + 9;
	ml_cmd(ML_POOL_ID, &val);
	check(!(ml_list >> 9 & 1), "maplist: picked again, the map is unticked");
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x16; /* not host */
	val = ML_MAP + 7;
	ml_cmd(ML_POOL_ID, &val);
	val = ML_AWAY;
	int r3 = ml_cmd(ML_STYLE_CONTROL, &val);
	check(!(ml_list >> 7 & 1) && ml_pool_on && r3 == 1, "maplist: as a player who is not the host nothing changes, and no IRoN value reaches the game");
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;

	/* 7. the room's seed, as host: replaced when it would roll an unticked map, kept when it rolls a ticked one */
	ml_list = (1u << 6) | (1u << 21);
	*(unsigned *)(ml_fconn + ML_CONN_SEED) = *(unsigned *)(ml_fconn + ML_CONN_SENT) = 181800103; /* rolls 18: not ticked */
	cap_clear();
	ml_tsends = 0;
	ml_tick(ml_fns);
	unsigned s1 = ml_conn_seed();
	int sent1 = ml_tsends == 1 && *(unsigned *)(ml_fconn + ML_CONN_SENT) == s1 && count_of("MAPS the room's seed sent to the other players") == 1;
	int m1 = ml_roll(s1, 0, 0);
	check(s1 != 181800103 && (m1 == 6 || m1 == 21) && count_of("MAPS the room's seed set for the Map Pool (2 maps possible); the map stays secret") == 1,
	      "maplist: as host, the room's seed is set to one that rolls a ticked map; the map is not logged");
	ml_tick(ml_fns);
	check(ml_conn_seed() == s1, "maplist: a seed that rolls a ticked map stays");
	check(sent1 && ml_tsends == 1, "maplist: the room's new seed is sent to the other players at the very tick it is written, once");
	/* the host has a slot changed and not applied yet: the new seed waits, then goes out by itself */
	ml_fsetup[ML_PENDING_AT + 2] = 1, ml_tsends = 0;
	*(unsigned *)(ml_fconn + ML_CONN_SEED) = 181800103;
	ml_tick(ml_fns);
	unsigned sw = ml_conn_seed();
	int w0 = ml_tsends;
	ml_fsetup[ML_PENDING_AT + 2] = 0;
	ml_tick(ml_fns);
	int w1 = ml_tsends;
	ml_pending_at -= ML_QUIET_MS;
	ml_tick(ml_fns);
	check(sw != 181800103 && !w0 && !w1 && ml_tsends == 1 && *(unsigned *)(ml_fconn + ML_CONN_SENT) == sw && ml_conn_seed() == sw,
	      "maplist: nothing sent while the host has a change not applied, nor in the moment after Apply; then once");
	ml_fsetup[ML_PENDING_AT + 8] = 1; /* the settings; he applies and starts at once */
	*(unsigned *)(ml_fconn + ML_CONN_SEED) = 181800103;
	ml_tick(ml_fns);
	sw = ml_conn_seed(), w0 = ml_tsends;
	ml_fsetup[ML_PENDING_AT + 8] = 0;
	int frozen = td_frozen;
	td_frozen = 1;
	ml_tick(ml_fns);
	w1 = ml_tsends;
	*(unsigned *)(ml_fconn + ML_CONN_SEED) = s1; /* a late reply */
	ml_tick(ml_fns), ml_tick(ml_fns);
	check(w0 == 1 && w1 == 2 && ml_tsends == 2 && *(unsigned *)(ml_fconn + ML_CONN_SENT) == sw, "maplist: at the countdown the seed that waited is sent at once, and only once");
	td_frozen = frozen;
	*(unsigned *)(ml_fconn + ML_CONN_SENT) = ml_conn_seed(), ml_last_seed = s1;
	ml_list |= 1u << 9;
	ml_tick(ml_fns);
	unsigned s2 = ml_conn_seed();
	int m2 = ml_roll(s2, 0, 0);
	ml_list &= ~(1u << 9);
	ml_tick(ml_fns);
	check(s2 != s1 && (m2 == 6 || m2 == 9 || m2 == 21) && ml_conn_seed() != s2 && ml_roll(ml_conn_seed(), 0, 0) != 9,
	      "maplist: IRoN's seed chosen again when the ticked maps change (a map just ticked can come up too)");
	*(unsigned *)(ml_fconn + ML_CONN_SEED) = 334555393; /* rolls 6, ticked */
	ml_tick(ml_fns);
	check(ml_conn_seed() == 334555393, "maplist: the game's own seed is kept when it rolls a ticked map");
	*(int *)(ml_tage.c + 0x568) = 9; /* Random Age: one draw before the roll, now 21 */
	ml_tick(ml_fns);
	check(ml_conn_seed() == 334555393, "maplist: with Random Age (read from its dropdown) the roll after the start-age draw counts");
	ml_list = 1u << 6;
	ml_tick(ml_fns);
	check(ml_conn_seed() != 334555393 && ml_roll(ml_conn_seed(), 0, 1) == 6, "maplist: with Random Age a seed is chosen for the roll after that draw");
	*(int *)(ml_tage.c + 0x568) = 0;
	*(int *)(ml_tteam.c + 0x568) = 2, ml_list = 1u << 15; /* Assassin, Warring States only: impossible */
	*(unsigned *)(ml_fconn + ML_CONN_SEED) = 181800103;
	ml_tick(ml_fns);
	*(int *)(ml_tteam.c + 0x568) = 0, ml_list = 1u << 6;
	td_frozen = 1;
	ml_tick(ml_fns);
	td_frozen = 0;
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x16;
	ml_tick(ml_fns);
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;
	*(int *)(ml_tstyle.c + 0x568) = 2; /* the host chose another style: not active */
	ml_tick(ml_fns);
	check(ml_conn_seed() == 181800103, "maplist: the seed untouched when no ticked map is possible, in the countdown, as non-host, or off");
	check(!lf_entry(ml_tstyle.c, ML_AWAY), "maplist: with another style chosen the rows are back as the game's");

	/* 7b. sent again when it did not go out, five times at most; never in the countdown, by a guest or when it is out */
	ml_tsetup(0, 0, 0, 7);
	ml_pool_on = 1, ml_list = 1u << 6, ml_tsends = 0, ml_tsend_dead = 1;
	*(unsigned *)(ml_fconn + ML_CONN_SEED) = *(unsigned *)(ml_fconn + ML_CONN_SENT) = 181800103;
	for (int i = 0; i < 9; i++)
		ml_tick(ml_fns);
	int five = ml_tsends == 5 && ml_conn_seed() != 181800103;
	ml_tsend_dead = 0, ml_tsends = 0;
	*(unsigned *)(ml_fconn + ML_CONN_SEED) = 334555393; /* another one (rolls 6): written by the game, not sent */
	td_frozen = 1;
	ml_tick(ml_fns);
	td_frozen = 0;
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x16;
	ml_tick(ml_fns);
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;
	int none = ml_tsends == 0;
	ml_tick(ml_fns);
	ml_tick(ml_fns);
	check(five && none && ml_tsends == 1 && ml_conn_seed() == 334555393 && *(unsigned *)(ml_fconn + ML_CONN_SENT) == 334555393,
	      "maplist: a seed not out yet is sent again (five tries), also one that stays; not in the countdown and not by a guest");
	ml_send = 0;
	*(unsigned *)(ml_fconn + ML_CONN_SEED) = 181800103;
	ml_tick(ml_fns);
	check(ml_conn_seed() == 181800103, "maplist: a room's seed that could not be sent is never changed (it would be another map on this PC)");
	ml_send = ml_fake_send;

	/* 8. a game alone: the seed in the game settings, from the dropdowns */
	ml_tsetup(2, 0, 0, 7);
	ml_pool_on = 1, ml_list = (1u << 9) | (1u << 13);
	zero(ml_fst, sizeof ml_fst);
	*(unsigned *)(ml_fst + 0x10) = 181800103;
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x16; /* a game alone: no host flag */
	ml_tick(ml_fns);
	unsigned g = *(unsigned *)(ml_fst + 0x10);
	int mg = ml_roll(g, 0, 0);
	check(ml_tsends == 1, "maplist: a game alone sends nothing");
	check(g != 181800103 && (mg == 9 || mg == 13) && ml_conn_seed() == 181800103, "maplist: a game alone gets a seed that rolls a ticked map (in its settings, not the room's)");
	*(int *)(ml_tteam.c + 0x568) = 2, *(int *)(ml_tage.c + 0x568) = 9;
	*(unsigned *)(ml_fst + 0x10) = 181800103; /* Assassin, Random Age: 13, ticked */
	ml_tick(ml_fns);
	check(*(unsigned *)(ml_fst + 0x10) == 181800103, "maplist: a game alone keeps a seed that already rolls a ticked map");
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;

	/* 9. the setupwin copy: the first group of the options panel with the Pool after Map Style, the Presets at its end */
	static const char xml[] =
		"<ROOT>\r\n  <SETUPWIN name=\"setupwin\">\r\n    <RULESWIN name=\"ruleswin\" height=\"725\">\r\n"
		"      <POSITIONING x=\"192\" y=\"55\">\r\n        <POSITIONING inc_y=\"24\">\r\n"
		"          <COMBOBOX name=\"rules0\" width=\"230\" height=\"21\"/>\r\n          <COMBOBOX name=\"rules1\" width=\"198\" height=\"21\"/>\r\n"
		"          <COMBOBOX name=\"rules2\" width=\"198\" height=\"21\"/>\r\n          <COMBOBOX name=\"rules5\" width=\"198\" height=\"21\"/>\r\n"
		"          <COMBOBOX name=\"rules15\" width=\"198\" height=\"21\"/>\r\n          <COMBOBOX name=\"rules29\" width=\"198\" height=\"21\"/>\r\n"
		"          <COMBOBOX name=\"rules6\" width=\"198\" height=\"21\"/>\r\n        </POSITIONING>\r\n"
		"        <POSITIONING x=\"0\" y=\"136\">\r\n          <COMBOBOX name=\"rules4\" visible=\"0\" height=\"21\"/>\r\n        </POSITIONING>\r\n"
		"      </POSITIONING>\r\n    </RULESWIN>\r\n  </SETUPWIN>\r\n</ROOT>\r\n";
	DWORD on = 0;
	char *o = ml_xml_make(xml, sizeof xml - 1, &on);
	int p_r6 = o ? uis_find(o, on, "name=\"rules6\"") : -1, p_r4 = o ? uis_find(o, on, "name=\"rules4\"") : -1,
	    p_pool = o ? uis_find(o, on, "ronfix_pool") : -1, p_name = o ? uis_find(o, on, "ronfix_preset_name") : -1,
	    p_pre = o ? uis_find(o, on, "ronfix_presets") : -1, p_end = o ? uis_find(o, on, "</RULESWIN>") : -1;
	check(o && uis_find(o, on, "<POSITIONING x=\"192\" y=\"55\">") >= 0 && uis_find(o, on, "<POSITIONING inc_y=\"24\">") >= 0 &&
	          uis_find(o, on, "<COMBOBOX name=\"rules6\" width=\"198\" height=\"21\"/>") >= 0,
	      "maplist: the game's rows are left exactly as they are");
	check(p_r6 < p_r4 && p_r4 < p_pool && p_pool < p_end && p_name < 0 && p_pre < 0 &&
	          uis_find(o, on, "<COMBOBOX name=\"ronfix_pool\" id=\"29697\" title=\"Maps:\" show=\"0\" visible=\"0\"") >= 0,
	      "maplist: the Pool after the group, labelled \"Maps:\"; the presets' controls not yet");
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	char *o2 = ml_xml_make("<ROOT><RULESWIN><POSITIONING x=\"10\" y=\"55\"></POSITIONING></RULESWIN></ROOT>", 75, &on);
	check(!o2, "maplist: another layout: nothing handed over");

	/* 10. the Pool's row right below Map Style: shown only while chosen, placed by the layout's step */
	ml_tsetup(2, 0, 0, 7);
	ml_pool_on = 1, ml_list = (1u << 9) | (1u << 13);
	unsigned char *panel = ml_fsetup + ML_PANEL, *lower = ml_fsetup + 0x2f04;
	*(DWORD *)(panel + 8) = 5, *(DWORD *)(lower + 8) = 5;
	static unsigned char rows[6][0x80];
	static const int row_ids[6] = {0x32, 0x35, 0x36, 0x3f, 0x4d, 0x34}; /* the last one hidden, as rules4 */
	for (int k = 0; k < 6; k++) {
		zero(rows[k], sizeof rows[k]);
		*(DWORD *)(rows[k] + 8) = k == 5 ? 4 : 5;
		*(unsigned char **)(rows[k] + 0x74) = panel;
		*(unsigned char **)(ml_fsetup + ML_COMBO_AT(row_ids[k])) = rows[k];
	}
	struct ml_tcombo *in_panel[3] = {&ml_tstyle, &ml_tteam, &ml_tpool}, *in_lower[2] = {&ml_tage, &ml_tend};
	for (int k = 0; k < 3; k++)
		*(DWORD *)(in_panel[k]->c + 8) = 5, *(unsigned char **)(in_panel[k]->c + 0x74) = panel;
	for (int k = 0; k < 2; k++)
		*(DWORD *)(in_lower[k]->c + 8) = 5, *(unsigned char **)(in_lower[k]->c + 0x74) = lower;
	*(DWORD *)(ml_tpool.c + 8) = 4; /* hidden, as the copy makes it */
	*(void ***)ml_tpool.c = ml_tvt;
	ml_tvt[0x18 / 4] = (void *)ml_fake_show, ml_tvt[0x1c / 4] = (void *)ml_fake_hide, ml_tvt[0x20 / 4] = (void *)ml_fake_size;
	ml_place = ml_fake_place, ml_relayout = ml_fake_relayout, ml_rowpatch = 1, ml_help_safe = 1;
	ml_trelayouts = 0, ml_tplace_t = -1;
	*(int *)(ml_tstyle.c + 0x568) = 12; /* another style: the Pool stays hidden */
	ml_tick(ml_fns);
	short tops[ML_CONTROLS];
	ml_tlayout(tops);
	check(!(*(DWORD *)(ml_tpool.c + 8) & 1) && ml_trelayouts == 1 && ml_tplace_t == -1 && ml_rows(ml_fsetup) == 7 && tops[0x30] == 47 &&
	          tops[0x31] == 73 && tops[0x32] == 99 && tops[0x35] == 125 && tops[0x3f] == 151 && tops[0x36] == 177 && tops[0x4d] == 203,
	      "maplist: the Map Pool not chosen: the Pool hidden, the window laid out once, the game's rows where the game puts them (47 + 26 n)");
	*(int *)(ml_tstyle.c + 0x568) = ML_SECRET;
	cap_clear();
	ml_tick(ml_fns);
	check((*(DWORD *)(ml_tpool.c + 8) & 1) && ml_trelayouts == 2 && count_of("MAPS the Pool dropdown shown right below Map Style") == 1,
	      "maplist: the Map Pool chosen: the Pool shown and the panel laid out again");
	ml_tick(ml_fns);
	check(ml_trelayouts == 2, "maplist: laid out once, not at every tick");
	ml_tlayout(tops);
	check(ml_tplace_t == 93 && ml_tplace_l == 12 && ml_tsize_w == 560 && ml_tsize_h == 21 && tops[0x30] == 47 && tops[0x31] == 70 &&
	          tops[0x32] == 116 && tops[0x35] == 139 && tops[0x3f] == 162 && tops[0x36] == 185 && tops[0x4d] == 208 && ml_tlast_bottom == 229,
	      "maplist: the Pool's row right below Map Style, as wide and high as the others; 8 rows 23 apart in the height of 7");
	*(int *)(ml_tstyle.c + 0x568) = 12;
	ml_tick(ml_fns);
	check(!(*(DWORD *)(ml_tpool.c + 8) & 1) && ml_trelayouts == 3, "maplist: another style: the Pool hidden again, laid out again");
	*(int *)(ml_tstyle.c + 0x568) = ML_SECRET;
	ml_tick(ml_fns);
	ml_tsetup_mode(0);
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x16; /* in a room, not the host */
	ml_tick(ml_fns);
	check(!(*(DWORD *)(ml_tpool.c + 8) & 1) && ml_trelayouts == 5, "maplist: not the host: the Pool hidden");
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;
	ml_tsetup_mode(2);
	ml_help_safe = 0;
	*(DWORD *)(ml_tpool.c + 8) = 5;
	ml_tick(ml_fns);
	check(!(*(DWORD *)(ml_tpool.c + 8) & 1), "maplist: without the help box guard (lobbyrow.c) the Pool is never shown");
	ml_help_safe = 1, ml_rowpatch = 0;
	*(DWORD *)(ml_tpool.c + 8) = 5; /* shown, as the layout file leaves it */
	ml_tick(ml_fns);
	check(!(*(DWORD *)(ml_tpool.c + 8) & 1) && ml_trelayouts == 6, "maplist: without the layout's step the Pool is hidden, never shown");
	ml_place = 0, ml_relayout = 0;

	lf_add = save_add, lf_colors = save_col, lf_netsys_global = save_ns;
	ml_ok = 0, ml_list = 0, ml_pool_on = 0, ml_ini[0] = 0, ml_clear = 0, ml_find = 0;
	ml_setup_pp = ml_conn_pp = ml_settings_pp = 0, ml_last_setup = ml_pool = 0, ml_row_combo = 0, ml_rowpatch = 0, ml_help_safe = 0;
	DeleteFileA(ini);
}
