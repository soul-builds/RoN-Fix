/* Unit tests for presets.c (the lobby's presets): names, the file, the dropdown's rows, saving, telling the preset the
 * settings are, applying (order, passes, what is skipped, the Map Pool, the check boxes), deleting, replacing, the
 * limit, host only, the countdown, the lower panel's two rows, the setupwin copy, the help box, the name box's text.
 * Included by thunk_test.c after maplist_tests.c (reuses its fake setup window, ml_fns, the add-entry and show/hide
 * fakes, lf_fcol, zero, the log capture). */

#define PR_T_ROWS 48
struct pr_tcombo {
	unsigned char c[0x600], ent[PR_T_ROWS][0x40], *arr[PR_T_ROWS];
	WCHAR text[PR_T_ROWS][90];
};
static struct pr_tcombo pr_tc[PR_N], pr_tpre, pr_tlab, pr_tban;
static int pr_tban_on; /* the copy holds the ban list */
static unsigned char pr_tchk[PR_NCHECK][0x300], pr_tedit[0x300];
static WCHAR pr_tedit_buf[64];
static void *pr_tevt[16];
static int pr_tpicks, pr_tpick_id[96], pr_tpick_val[96], pr_ttoggles;

static int pr_tgone; /* rows given a text that is on the stack */
static struct pr_tcombo *pr_ttof(void *combo)
{
	if ((unsigned char *)combo == pr_tpre.c)
		return &pr_tpre;
	if ((unsigned char *)combo == pr_tlab.c)
		return &pr_tlab;
	if ((unsigned char *)combo == pr_tban.c)
		return &pr_tban;
	for (int k = 0; k < PR_N; k++)
		if ((unsigned char *)combo == pr_tc[k].c)
			return &pr_tc[k];
	return 0;
}
static int THISCALL pr_fake_add(void *combo, void *gs, int value, DWORD a, DWORD b, DWORD c, DWORD d, DWORD e, DWORD f, DWORD g, DWORD h)
{
	struct pr_tcombo *t = pr_ttof(combo);
	if (!t)
		return ml_fake_add(combo, gs, value, a, b, c, d, e, f, g, h);
	int n = *(int *)(t->c + 0x274);
	if (n >= PR_T_ROWS)
		return 0;
	zero(t->ent[n], 0x40);
	*(int *)(t->ent[n] + 0x18) = value;
	const WCHAR *s = *(const WCHAR *const *)gs;
	/* the game keeps the address, not a copy (2.4-test's ban list showed squares: its texts were gone by then) */
	pr_tgone += (const unsigned char *)s > (const unsigned char *)&n && (const unsigned char *)s < (const unsigned char *)&n + 0x10000;
	*(const WCHAR **)(t->ent[n] + 0x24) = s;
	t->arr[n] = t->ent[n];
	*(int *)(t->c + 0x274) = n + 1;
	return 1;
}
static void __attribute__((fastcall)) pr_fake_clear(void *combo)
{
	struct pr_tcombo *t = pr_ttof(combo);
	if (t)
		*(int *)(t->c + 0x274) = 0;
	else
		ml_fake_clear(combo);
}
static void pr_tcombo_init(struct pr_tcombo *t, int rows, int value, unsigned char *parent, DWORD flags)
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
	*(DWORD *)(t->c + 8) = flags;
	*(unsigned char **)(t->c + 0x74) = parent;
}
static unsigned char *pr_tcombo_of(int id) { return id == ML_STYLE_CONTROL ? ml_tstyle.c : pr_tc[id - PR_FIRST].c; }
static int pr_tval(int id) { return *(int *)(pr_tcombo_of(id) + 0x568); }
static void pr_tset(int id, int v) { *(int *)(pr_tcombo_of(id) + 0x568) = v; }
static void pr_tflags(int id, DWORD f) { *(DWORD *)(pr_tcombo_of(id) + 8) = f; }
static int pr_tchecked(int k) { return pr_tchk[k][0x284] & 1; }
/* the game's handler for a click: the value taken; Game Rules resets Start With (0x38); Start Age 5 sets 0x3E to 2 */
static int THISCALL pr_fake_cmd(void *self, int control, int value)
{
	(void)self;
	if (pr_tpicks < 96)
		pr_tpick_id[pr_tpicks] = control, pr_tpick_val[pr_tpicks] = value;
	pr_tpicks++;
	if (control >= PR_FIRST && control < PR_FIRST + PR_N)
		pr_tset(control, value);
	if (control == 0x36)
		pr_tset(0x38, 0);
	if (control == 0x40 && value == 5)
		pr_tset(0x3e, 2);
	return 0;
}
static int THISCALL pr_fake_toggle(void *setup, int k)
{
	(void)setup;
	pr_tchk[k][0x284] ^= 1;
	pr_ttoggles++;
	return 0;
}
static unsigned char *pr_fake_find(unsigned char *setup, int id)
{
	return setup != ml_fsetup ? 0 : id == PR_COMBO_ID ? pr_tpre.c : id == PR_NAME_ID ? pr_tedit : id == PR_LABEL_ID ? pr_tlab.c :
	       id == PR_BANS_ID && pr_tban_on ? pr_tban.c : 0;
}
/* the name box's text (inline game string: pointer, offset 0, length) */
static void pr_ttype(const WCHAR *s)
{
	int n = 0;
	for (; s[n] && n < 63; n++)
		pr_tedit_buf[n] = s[n];
	pr_tedit_buf[n] = 0;
	*(WCHAR **)(pr_tedit + 0x284) = pr_tedit_buf;
	*(unsigned short *)(pr_tedit + 0x288) = 64, *(unsigned short *)(pr_tedit + 0x28a) = 0, *(unsigned short *)(pr_tedit + 0x28c) = (unsigned short)n;
	pr_tedit[0x28e] = 1;
}
static void pr_tsetup(int mode)
{
	zero(ml_fsetup, sizeof ml_fsetup);
	ml_fsetup[0x1f24] = (unsigned char)mode;
	unsigned char *panel = ml_fsetup + ML_PANEL, *lower = ml_fsetup + PR_CUSTOM;
	*(DWORD *)(panel + 8) = 5, *(DWORD *)(lower + 8) = 5;
	for (int i = 0; i < PR_N; i++) {
		int id = PR_FIRST + i, up = id <= 0x37 || id == 0x3f || id == 0x4d;
		DWORD f = (id == 0x33 || id == 0x34 || id == 0x37 || id == 0x4b || id == 0x4c || (id >= 0x44 && id != 0x4d)) ? 4 : 5;
		if (id == ML_STYLE_CONTROL) {
			ml_tcombo_init(&ml_tstyle, 23, 12);
			*(DWORD *)(ml_tstyle.c + 8) = 5, *(unsigned char **)(ml_tstyle.c + 0x74) = panel;
		} else
			pr_tcombo_init(&pr_tc[i], 14, 1, up ? panel : lower, f);
		*(unsigned char **)(ml_fsetup + ML_COMBO_AT(id)) = pr_tcombo_of(id);
	}
	for (int k = 0; k < PR_NCHECK; k++) {
		zero(pr_tchk[k], sizeof pr_tchk[k]);
		*(DWORD *)(pr_tchk[k] + 8) = 5;
		*(unsigned char **)(ml_fsetup + PR_CHECK_AT(k)) = pr_tchk[k];
	}
	ml_tcombo_init(&ml_tpool, 0, 0);
	*(DWORD *)(ml_tpool.c + 8) = 4, *(unsigned char **)(ml_tpool.c + 0x74) = panel, *(void ***)ml_tpool.c = ml_tvt;
	pr_tcombo_init(&pr_tpre, 0, 0, lower, 4);
	*(void ***)pr_tpre.c = ml_tvt;
	pr_tcombo_init(&pr_tlab, 3, 7, lower, 4);
	*(void ***)pr_tlab.c = ml_tvt;
	pr_tcombo_init(&pr_tban, 0, 0, lower, 4);
	*(void ***)pr_tban.c = ml_tvt;
	zero(pr_tedit, sizeof pr_tedit);
	*(void ***)pr_tedit = pr_tevt;
	*(int *)(pr_tedit + 0x0c) = PR_NAME_ID, *(DWORD *)(pr_tedit + 8) = 4, *(unsigned char **)(pr_tedit + 0x74) = lower;
	pr_ttype(L"");
	ml_fsetup_ptr = ml_fsetup;
	ml_last_setup = 0, pr_setup_seen = 0;
}
static void pr_ttick(void)
{
	ml_tick(ml_fns);
	pr_tick(ml_fns);
}
static const WCHAR *pr_trow(int value) /* a row's text in the Preset dropdown */
{
	unsigned char *e = lf_entry(pr_tpre.c, value);
	return e ? *(const WCHAR **)(e + 0x24) : 0;
}
static const WCHAR *pr_tbrow(int value) /* a row's text in the ban list */
{
	unsigned char *e = lf_entry(pr_tban.c, value);
	return e ? *(const WCHAR **)(e + 0x24) : 0;
}
static int pr_tbgreyed(void)
{
	unsigned char *e = lf_entry(pr_tban.c, PB_SUM);
	return e && (*(DWORD *)(e + 0x38) & 4);
}
static int pr_tgreyed(int value)
{
	unsigned char *e = lf_entry(pr_tpre.c, value);
	return e && (*(DWORD *)(e + 0x38) & 4);
}
static int pr_tweq(const WCHAR *a, const WCHAR *b) { return a && b && !lstrcmpW(a, b); }
static int pr_tpicked(int id) /* the place of the first click on id, -1 = none */
{
	for (int k = 0; k < pr_tpicks && k < 96; k++)
		if (pr_tpick_id[k] == id)
			return k;
	return -1;
}
/* the game's layout loop over the lower panel (0x005B6A5C-0x005B6AA7) with the step at 0x005B6A96 ours: the first
 * rect (13, 573, 40, 61), the step 25; tops[id] = where the row went */
static int pr_tplaced, pr_tplace_l[8], pr_tplace_t[8], pr_tsize_w[8], pr_tsize_h[8];
static unsigned char *pr_tplace_c[8];
static int THISCALL pr_fake_place(void *c, int l, int t)
{
	if (pr_tplaced < 8)
		pr_tplace_c[pr_tplaced] = c, pr_tplace_l[pr_tplaced] = l, pr_tplace_t[pr_tplaced] = t;
	pr_tplaced++;
	return 0;
}
static int THISCALL pr_fake_size(void *c, int w, int h, int a, int b)
{
	(void)c, (void)a, (void)b;
	if (pr_tplaced >= 1 && pr_tplaced <= 8)
		pr_tsize_w[pr_tplaced - 1] = w, pr_tsize_h[pr_tplaced - 1] = h;
	return 0;
}
/* the lower panel's list from the front to the back (+0x90), and the game's show: a control shown goes to its start */
static unsigned char *volatile pr_tz[8]; /* volatile: no memmove (no CRT) */
static int pr_tzstuck; /* a show that does not bring the control to the front */
static void pr_tzorder(unsigned char *a, unsigned char *b, unsigned char *c)
{
	zero((void *)pr_tz, sizeof pr_tz);
	pr_tz[0] = a, pr_tz[1] = b, pr_tz[2] = c;
	*(void **)(ml_fsetup + PR_CUSTOM + 0x90) = (void *)pr_tz;
}
static int THISCALL pr_fake_show_front(void *c, int flags)
{
	int was = *(DWORD *)((unsigned char *)c + 8) & 1, at = -1;
	ml_fake_show(c, flags);
	for (int i = 0; i < 8; i++)
		if (pr_tz[i] == c)
			at = i;
	if (was || at < 0 || pr_tzstuck)
		return 0;
	for (; at > 0; at--)
		pr_tz[at] = pr_tz[at - 1];
	pr_tz[0] = c;
	return 0;
}
static void pr_tlayout(short *tops, int *last_bottom)
{
	unsigned char fr[0x100], *f = fr + 0x80, *lower = ml_fsetup + PR_CUSTOM;
	zero(fr, sizeof fr);
	*(short *)(f - 0x18) = 13, *(short *)(f - 0x3c) = 13, *(short *)(f - 0x3a) = 573;
	*(short *)(f - 0x38) = 40, *(short *)(f - 0x36) = 61, *(int *)(f - 0x5c) = 25;
	*(short *)(f + 0xc) = 40;
	for (int k = 0; k < ML_CONTROLS; k++) {
		int id = pr_order_id(k);
		unsigned char *c = ml_combo(ml_fsetup, id);
		tops[id] = -1;
		if (!c || *(unsigned char **)(c + 0x74) != lower || !ml_shown(c))
			continue;
		tops[id] = *(short *)(f - 0x38);
		pr_row_step(f, ml_fsetup, ml_fsetup + 4 * id);
		*last_bottom = *(short *)(f - 0x36) - *(int *)(f - 0x5c);
	}
}

static void test_presets(void)
{
	WCHAR w[64];
	char path[MAX_PATH];
	DWORD pn = GetTempPathA(MAX_PATH - 40, path);
	wsprintfA(path + pn, "ronfix-presets-%lu.ini", GetTickCount());
	MultiByteToWideChar(CP_ACP, 0, path, -1, pr_file, MAX_PATH);
	DeleteFileA(path);

	/* 1. names: trimmed, no brackets or control characters, 24 at most */
	pr_clean(L"  N[N]N\x01  ", 12, w);
	check(pr_tweq(w, L"N(N)N"), "presets: a name trimmed, brackets turned round, control characters dropped");
	pr_clean(L"abcdefghijklmnopqrstuvwxyz0123", 30, w);
	check(lstrlenW(w) == 24, "presets: a name 24 letters at most");
	int pa[8], pb[8];
	check(pr_pairs(L"48:1 49:7 x 50: 3 77:12345 51:2", pa, pb, 8) == 3 && pa[0] == 48 && pb[1] == 7 && pa[2] == 51 && pb[2] == 2,
	      "presets: the file's pairs read, anything odd skipped");

	/* 2. the fake setup window, host in a room */
	lf_add_fn save_add = lf_add;
	const DWORD *save_col = lf_colors;
	void **save_ns = lf_netsys_global;
	lf_cmd_fn save_cmd = lf_cmd_orig;
	lf_add = pr_fake_add, lf_colors = lf_fcol, ml_clear = pr_fake_clear, ml_find = ml_fake_find, lf_cmd_orig = pr_fake_cmd;
	zero(ml_fns, sizeof ml_fns);
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;
	ml_fns_ptr = ml_fns;
	lf_netsys_global = (void **)&ml_fns_ptr;
	ml_setup_pp = &ml_fsetup_ptr, ml_conn_pp = &ml_fconn_ptr, ml_settings_pp = &ml_fst_ptr;
	ml_fconn_ptr = ml_fconn, ml_fst_ptr = ml_fst;
	char mini[MAX_PATH];
	lstrcpynA(mini, path, MAX_PATH);
	lstrcpyA(mini + lstrlenA(mini) - 4, "-maps.ini");
	lstrcpynA(ml_ini, mini, MAX_PATH);
	ml_ok = 1, ml_pool_on = 0, ml_list = (1u << 6) | (1u << 21);
	ml_texts();
	ml_tvt[0x18 / 4] = (void *)ml_fake_show, ml_tvt[0x1c / 4] = (void *)ml_fake_hide, ml_tvt[0x20 / 4] = (void *)ml_fake_size;
	pr_tevt[0x18 / 4] = (void *)ml_fake_show, pr_tevt[0x1c / 4] = (void *)ml_fake_hide, pr_tevt[0x20 / 4] = (void *)ml_fake_size;
	ml_place = ml_fake_place, ml_relayout = ml_fake_relayout, ml_rowpatch = 1, ml_help_safe = 1;
	pr_on = 1, pr_rowpatch = 1, pr_cmd = pr_cmd_real, pr_help_fn = pr_help, pr_pick = (pr_pick_fn)lf_cmd_hook, pr_toggle = pr_fake_toggle,
	pr_find = pr_fake_find, pr_n = 0;
	pr_tsetup(0);
	cap_clear();
	pr_ttick();
	int v = 0;
	check((*(DWORD *)(pr_tlab.c + 8) & 1) && *(int *)(pr_tlab.c + 0x274) == 0, "presets: the name box's label shown, with no row (its title drawn, no arrow)");
	check((*(DWORD *)(pr_tpre.c + 8) & 1) && (*(DWORD *)(pr_tedit + 8) & 1) && pr_name_ok &&
	          count_of("PRESETS the Preset dropdown and the name box shown after the lower options") == 1,
	      "presets: as host, the Preset dropdown and the name box shown");
	check(*(int *)(pr_tpre.c + 0x274) == 2 && *(int *)(pr_tpre.c + 0x568) == PR_SUM && !pr_tgreyed(PR_SUM) &&
	          pr_tweq(pr_trow(PR_SUM), L"No preset yet: type a name below, then Save here") &&
	          pr_tweq(pr_trow(PR_SAVE), L"To save these settings, type a name in the box below") && !pr_tgreyed(PR_SAVE) && !lf_entry(pr_tpre.c, PR_DEL),
	      "presets: no preset yet: the summary says so and stays in the list (the game opens a list only with 2 rows), no Delete");
	v = PR_SAVE;
	ml_cmd(PR_COMBO_ID, &v);
	pr_ttick();
	check(pr_n == 0, "presets: Save without a name does nothing");

	/* 3. a name typed, Save picked: saved, and the dropdown now names the preset the settings are */
	pr_tset(0x30, 3), pr_tset(0x36, 4), pr_tset(0x38, 5), pr_tset(0x39, 2), pr_tset(0x40, 6), pr_tset(0x3f, 9);
	pr_tflags(0x3f, 5 | 8); /* greyed: saved, but never clicked */
	pr_tchk[6][0x284] = 1;
	pr_ttype(L"  NNN ");
	pr_ttick();
	check(pr_tweq(pr_trow(PR_SAVE), L"Save these settings as \"NNN\"") && !pr_tgreyed(PR_SAVE), "presets: the typed name in the Save row");
	v = PR_SAVE;
	check(ml_cmd(PR_COMBO_ID, &v) == 1 && pr_pending == PR_SAVE, "presets: a pick of Save never reaches the game; done at the next tick");
	cap_clear();
	pr_ttick();
	check(pr_n == 1 && pr_tweq(pr_list[0].name, L"NNN") && pr_list[0].has[0x38 - PR_FIRST] && pr_list[0].val[0x38 - PR_FIRST] == 5 &&
	          pr_list[0].has[0x3f - PR_FIRST] && !pr_list[0].has[0x4b - PR_FIRST] && (pr_list[0].chk_on >> 6 & 1) && !(pr_list[0].chk_has & 1) &&
	          (pr_list[0].chk_has >> 10 & 1) && count_of("PRESET 1 of 1 saved: 28 settings, 10 boxes, Map Pool off") == 1,
	      "presets: saved: every options dropdown but the scenario lists, the boxes but save-to-profile");
	check(pr_match == 0 && pr_tweq(pr_trow(PR_SUM), L"NNN") && pr_tgreyed(PR_SUM) && pr_tweq(pr_trow(PR_ROW), L"NNN") &&
	          pr_tweq(pr_trow(PR_SAVE), L"Replace \"NNN\" with these settings") && pr_tweq(pr_trow(PR_DEL), L"Delete \"NNN\""),
	      "presets: the settings are NNN's: the summary names it, Save replaces it, Delete offered");
	WCHAR fv[200];
	GetPrivateProfileStringW(L"NNN", L"Checks", L"", fv, 200, pr_file);
	unsigned char bom[2] = {0, 0};
	HANDLE fh = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	DWORD got = 0;
	if (fh != INVALID_HANDLE_VALUE)
		ReadFile(fh, bom, 2, &got, NULL), CloseHandle(fh);
	check(bom[0] == 0xFF && bom[1] == 0xFE && pr_tweq(fv, L"1:0 2:0 3:0 4:0 5:0 6:1 7:0 8:0 9:0 10:0"), "presets: the file in UTF-16, the boxes written");

	/* 4. other settings: no preset; the preset picked: the clicks back, Teams first, Game Rules second */
	pr_tset(0x30, 1), pr_tset(0x36, 2), pr_tset(0x38, 0), pr_tset(0x40, 3), pr_tset(0x3f, 1);
	pr_tchk[6][0x284] = 0;
	pr_ttype(L"");
	pr_ttick();
	check(pr_match == -1 && pr_tweq(pr_trow(PR_SUM), L"Pick a preset, or type a name below to save one") && !lf_entry(pr_tpre.c, PR_DEL),
	      "presets: other settings: the summary asks for a pick, no Delete");
	pr_tpicks = 0, pr_ttoggles = 0, ml_trelayouts = 0;
	v = PR_ROW;
	ml_cmd(PR_COMBO_ID, &v);
	cap_clear();
	pr_ttick();
	check(pr_tval(0x30) == 3 && pr_tval(0x36) == 4 && pr_tval(0x38) == 5 && pr_tval(0x40) == 6 && pr_tchecked(6) && pr_ttoggles == 1 &&
	          pr_tval(0x3f) == 1 && pr_tpicked(0x3f) < 0,
	      "presets: applied: the options and the box as saved; a greyed option is never clicked");
	check(pr_tpicked(0x30) == 0 && pr_tpicked(0x36) == 1 && pr_tpicked(0x38) > 1 && pr_tpicks == 4 && ml_trelayouts >= 1 &&
	          count_of("PRESET 1 of 1 applied: 5 changes (1 pass)") == 1,
	      "presets: Teams & Allies first, then Game Rules (it resets the options below it), then the rest; the game's sync after");
	pr_ttick();
	check(pr_match == 0 && pr_tweq(pr_trow(PR_SUM), L"NNN"), "presets: after it, the summary names the preset");

	/* 5. a later click that changes an earlier option: a second pass; what is skipped */
	pr_list[0].val[0x40 - PR_FIRST] = 5, pr_list[0].val[0x3e - PR_FIRST] = 7;
	pr_list[0].has[0x33 - PR_FIRST] = 1, pr_list[0].val[0x33 - PR_FIRST] = 9; /* hidden now */
	pr_list[0].val[0x39 - PR_FIRST] = 11;
	*(DWORD *)(pr_tc[0x39 - PR_FIRST].ent[11] + 0x38) |= 4; /* that row greyed */
	pr_tpicks = 0;
	cap_clear();
	int passes = 0, n = pr_apply(ml_fsetup, &pr_list[0], &passes);
	check(n == 3 && passes == 2 && pr_tval(0x3e) == 7 && pr_tval(0x40) == 5 && pr_tval(0x33) == 1 && pr_tval(0x39) == 2,
	      "presets: a click that changes an earlier option is followed by a second pass; hidden options and greyed rows skipped");
	pr_tflags(0x38, 5 | 8);
	pr_tset(0x38, 0);
	n = pr_apply(ml_fsetup, &pr_list[0], &passes);
	check(n == 0 && pr_tval(0x38) == 0, "presets: a greyed option stays as the game has it");
	pr_tflags(0x38, 5);

	/* 6. never saved: Teams & Allies' Load Saved Game, the scenario lists */
	pr_tset(0x30, PR_LOADGAME), pr_tset(0x4b, 3);
	pr_read(ml_fsetup, &pr_now, 1);
	check(!pr_now.has[0] && !pr_now.has[0x4b - PR_FIRST] && !pr_now.has[0x4c - PR_FIRST] && pr_now.has[0x33 - PR_FIRST],
	      "presets: Load Saved Game and the scenario lists are never part of a preset");
	pr_tset(0x30, 3), pr_tset(0x4b, 1);

	/* 7. the Map Pool: saved with its maps, chosen again as by a click, and taken off for a preset without it */
	int sv = ML_ROW;
	ml_cmd(ML_STYLE_CONTROL, &sv);
	pr_tset(ML_STYLE_CONTROL, ML_SECRET);
	ml_list = (1u << 9) | (1u << 13);
	ml_texts();
	pr_ttick();
	pr_ttype(L"Pool 1v1");
	pr_ttick();
	v = PR_SAVE;
	ml_cmd(PR_COMBO_ID, &v);
	pr_ttick();
	check(pr_n == 2 && pr_list[1].pool && pr_list[1].maps == ((1u << 9) | (1u << 13)) && pr_list[1].val[1] == ML_SECRET && pr_match == 1,
	      "presets: saved with the Map Pool and its maps");
	sv = 12;
	ml_cmd(ML_STYLE_CONTROL, &sv);
	pr_tset(ML_STYLE_CONTROL, 12);
	ml_list = 1u << 6;
	pr_ttick();
	pr_tpicks = 0;
	v = PR_ROW + 1;
	ml_cmd(PR_COMBO_ID, &v);
	pr_ttick();
	check(ml_pool_on && ml_list == ((1u << 9) | (1u << 13)) && pr_tval(ML_STYLE_CONTROL) == ML_SECRET && pr_tpicked(ML_STYLE_CONTROL) >= 0 &&
	          pr_tpick_val[pr_tpicked(ML_STYLE_CONTROL)] == ML_SECRET && GetPrivateProfileIntA("maps", "Pool", 0, mini) == 1,
	      "presets: the Map Pool chosen again with the preset's maps (the game gets Secret Random)");
	pr_list[0].val[1] = ML_SECRET, pr_list[0].pool = 0, pr_list[0].maps = 0; /* plain Secret Random */
	pr_apply(ml_fsetup, &pr_list[0], &passes);
	check(!ml_pool_on && pr_tval(ML_STYLE_CONTROL) == ML_SECRET, "presets: a preset with plain Secret Random takes the Map Pool off");

	/* 8. not the host: hidden, a pick does nothing; the countdown: nothing done */
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x16;
	pr_ttick();
	check(!(*(DWORD *)(pr_tpre.c + 8) & 1) && !(*(DWORD *)(pr_tedit + 8) & 1), "presets: not the host: both hidden");
	v = PR_ROW;
	ml_cmd(PR_COMBO_ID, &v);
	check(pr_pending == -1, "presets: not the host: a pick does nothing");
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;
	pr_ttick();
	td_frozen = 1;
	v = PR_ROW;
	ml_cmd(PR_COMBO_ID, &v);
	pr_tpicks = 0;
	pr_ttick();
	td_frozen = 0;
	check(pr_tpicks == 0 && pr_pending == PR_ROW, "presets: during the start countdown nothing is applied");
	pr_pending = -1;

	/* 9. Replace: the typed name of a preset (any case); Delete; the limit */
	pr_tset(0x38, 8);
	pr_ttype(L"nnn");
	pr_ttick();
	check(pr_tweq(pr_trow(PR_SAVE), L"Replace \"NNN\" with these settings"), "presets: a preset's name typed: Save replaces it");
	v = PR_SAVE;
	ml_cmd(PR_COMBO_ID, &v);
	pr_ttick();
	check(pr_n == 2 && pr_tweq(pr_list[0].name, L"NNN") && pr_list[0].val[0x38 - PR_FIRST] == 8 && pr_match >= 0, "presets: replaced in place");
	pr_load();
	check(pr_n == 2 && pr_tweq(pr_list[0].name, L"NNN") && pr_tweq(pr_list[1].name, L"Pool 1v1") && pr_list[0].val[0x38 - PR_FIRST] == 8 &&
	          pr_list[1].pool && pr_list[1].maps == ((1u << 9) | (1u << 13)) && (pr_list[0].chk_has >> 1 & 1),
	      "presets: read back from the file in their order");
	int was = pr_match;
	v = PR_DEL;
	ml_cmd(PR_COMBO_ID, &v);
	cap_clear();
	pr_ttick();
	GetPrivateProfileStringW(was == 0 ? L"NNN" : L"Pool 1v1", L"Settings", L"", fv, 200, pr_file);
	check(pr_n == 1 && !fv[0] && count_of("PRESET") >= 1, "presets: Delete removes the preset the settings are, from the file too");
	for (int k = pr_n; k < PR_MAX; k++)
		pr_list[k] = pr_list[0], wsprintfW(pr_list[k].name, L"P%d", k);
	pr_n = PR_MAX;
	pr_ttype(L"new one");
	pr_ttick();
	v = PR_SAVE;
	ml_cmd(PR_COMBO_ID, &v);
	pr_ttick();
	check(pr_tweq(pr_trow(PR_SAVE), L"16 presets: delete one to save another") && *(int *)(pr_tpre.c + 0x274) == 18 + (pr_match >= 0) && pr_n == PR_MAX,
	      "presets: 16 at most: Save says so and does nothing");
	pr_n = 1;

	/* 10. the list open: not filled anew until it closes */
	pr_ttype(L"xyz");
	*(DWORD *)(pr_tpre.c + 0x28c + 8) = 1;
	pr_ttick();
	int same = !pr_tweq(pr_trow(PR_SAVE), L"Save these settings as \"xyz\"");
	*(DWORD *)(pr_tpre.c + 0x28c + 8) = 0;
	pr_ttick();
	check(same && pr_tweq(pr_trow(PR_SAVE), L"Save these settings as \"xyz\""), "presets: while the list is open it is left alone");

	/* 11. the name box: another kind of game string (pointer to the text), no box with its id (kept hidden, Preset <n>) */
	static WCHAR heap_text[16] = L"_ab[c]";
	static WCHAR *heap_ptr = heap_text;
	*(WCHAR ***)(pr_tedit + 0x284) = &heap_ptr;
	*(unsigned short *)(pr_tedit + 0x28a) = 1, *(unsigned short *)(pr_tedit + 0x28c) = 5, pr_tedit[0x28e] = 0;
	check(pr_name_read(pr_tedit, w) && pr_tweq(w, L"ab(c)"), "presets: the name box's text read from the game's string (offset, length)");
	pr_tsetup(2); /* a game alone */
	*(int *)(pr_tedit + 0x0c) = 0;
	*(DWORD *)(pr_tedit + 8) = 5; /* shown, as the copy leaves it */
	pr_ttick();
	check(!pr_name_ok && !(*(DWORD *)(pr_tedit + 8) & 1) && !(*(DWORD *)(pr_tlab.c + 8) & 1) && (*(DWORD *)(pr_tpre.c + 8) & 1) &&
	          pr_tweq(pr_trow(PR_SAVE), L"Save these settings as \"Preset 2\"") && !pr_tgreyed(PR_SAVE),
	      "presets: a name box without its id kept hidden; then saves are named Preset <n>; a game alone counts as host");

	/* 12. the two rows after the lower panel's last row, as high and wide as its rows; shorter steps if they would not fit */
	pr_tsetup(2);
	pr_ttick();
	short tops[ML_CONTROLS];
	int last_bottom = 0;
	pr_tplaced = 0;
	ml_place = pr_fake_place, ml_tvt[0x20 / 4] = (void *)pr_fake_size, pr_tevt[0x20 / 4] = (void *)pr_fake_size;
	pr_tlayout(tops, &last_bottom);
	check(tops[0x38] == 40 && tops[0x39] == 65 && tops[0x43] == 290 && pr_tplaced == 3 && pr_tplace_c[0] == pr_tpre.c && pr_tplace_c[1] == pr_tedit &&
	          pr_tplace_t[0] == 315 && pr_tplace_t[1] == 340 && pr_tsize_w[0] == 560 && pr_tsize_h[1] == 21 && pr_tplace_c[2] == pr_tlab.c &&
	          pr_tplace_t[2] == 340 && pr_tsize_w[2] == 560 && pr_tsize_h[2] == 21,
	      "presets: the Preset row and the name box right after the last lower row, the game's step between them; the label under the box, as large");
	pr_tflags(0x44, 5); /* 12 rows and ours, 25 apart: over the divider above the check boxes (364) */
	pr_tplaced = 0;
	pr_tlayout(tops, &last_bottom);
	check(pr_tplaced == 3 && tops[0x38] == 40 && tops[0x39] == 63 && pr_tplace_c[1] == pr_tedit && pr_tplace_t[1] == 40 + 13 * 23 &&
	          pr_tplace_t[1] + 21 <= 364,
	      "presets: one row too many: every step shorter, the name box above the divider");
	pr_tflags(0x45, 5); /* an online room: 13 rows and ours (live 2026-12-21) */
	pr_tplaced = 0;
	pr_tlayout(tops, &last_bottom);
	check(pr_tplaced == 4 && pr_tplace_c[0] == pr_tcombo_of(0x38) && pr_tplace_t[0] == 35 && tops[0x39] == 57 && tops[0x3a] == 79 &&
	          pr_tplace_c[1] == pr_tpre.c && pr_tplace_t[1] == 35 + 13 * 22 && pr_tplace_c[2] == pr_tedit && pr_tplace_t[2] == 35 + 14 * 22 &&
	          pr_tplace_t[2] + 21 == 364 && pr_tplace_c[3] == pr_tlab.c && pr_tplace_t[3] == pr_tplace_t[2] && pr_tsize_h[2] == 21,
	      "presets: an online room's 13 rows and ours: 1 between the rows, the first one a little higher, the name box ends at the divider");
	ml_place = ml_fake_place, ml_tvt[0x20 / 4] = (void *)ml_fake_size, pr_tevt[0x20 / 4] = (void *)ml_fake_size;

	/* 12b. an online room: the game has shown the controls itself, the label in front of the name box: the box comes to the
	 * front, once; a box that cannot: the label goes, and stays away */
	ml_tvt[0x18 / 4] = (void *)pr_fake_show_front, pr_tevt[0x18 / 4] = (void *)pr_fake_show_front;
	pr_covers = pr_covers_real, pr_tzstuck = 0;
	pr_tsetup(0);
	*(DWORD *)(pr_tpre.c + 8) = 5, *(DWORD *)(pr_tlab.c + 8) = 5, *(DWORD *)(pr_tedit + 8) = 5;
	pr_tzorder(pr_tlab.c, pr_tpre.c, pr_tedit);
	check(pr_covers(ml_fsetup, pr_tlab.c, pr_tedit) && !pr_covers(ml_fsetup, pr_tedit, pr_tlab.c) && !pr_covers(ml_fsetup, pr_tedit, ml_fns),
	      "presets: which control is in front, read from the panel's list");
	cap_clear();
	pr_ttick();
	check(pr_tz[0] == pr_tedit && pr_tz[1] == pr_tlab.c && ml_shown(pr_tedit) && ml_shown(pr_tlab.c) &&
	          count_of("PRESETS the name box was behind its label: in front again") == 1,
	      "presets: a name box behind its label is brought to the front, both shown");
	pr_ttick(), pr_ttick();
	check(count_of("PRESETS the name box was behind") == 1 && pr_tz[0] == pr_tedit, "presets: in front, it is left alone");
	pr_tsetup(0); /* shown by IRoN: the label first, so the box is in front from the start */
	pr_tzorder(pr_tpre.c, pr_tedit, pr_tlab.c);
	cap_clear();
	pr_ttick();
	check(pr_tz[0] == pr_tedit && pr_tz[1] == pr_tlab.c && count_of("PRESETS the name box was behind") == 0,
	      "presets: shown by IRoN, the name box is in front of its label at once");
	pr_tzstuck = 1;
	pr_tzorder(pr_tlab.c, pr_tpre.c, pr_tedit);
	for (int i = 0; i < 6; i++)
		pr_ttick();
	check(!ml_shown(pr_tlab.c) && ml_shown(pr_tedit) && count_of("the label is left out") == 1,
	      "presets: a name box that stays behind: its label goes, once, and the box can be used");
	pr_covers = 0, pr_tzstuck = 0;
	ml_tvt[0x18 / 4] = (void *)ml_fake_show, pr_tevt[0x18 / 4] = (void *)ml_fake_show;
	pr_tsetup(2);
	pr_ttick();

	/* 13. the setupwin copy: the presets after the lower panel's rows, with or without the Pool */
	static const char xml[] =
		"<ROOT>\r\n  <SETUPWIN name=\"setupwin\">\r\n    <RULESWIN name=\"ruleswin\">\r\n      <POSITIONING x=\"192\" y=\"55\">\r\n"
		"        <POSITIONING inc_y=\"24\">\r\n          <COMBOBOX name=\"rules1\" width=\"198\" height=\"21\"/>\r\n"
		"          <COMBOBOX name=\"rules6\" width=\"198\" height=\"21\"/>\r\n        </POSITIONING>\r\n      </POSITIONING>\r\n    </RULESWIN>\r\n"
		"    <CUSTOMWIN name=\"customwin\">\r\n      <POSITIONING x=\"170\" y=\"48\" inc_y=\"24\">\r\n"
		"        <COMBOBOX name=\"rules8\" width=\"155\" height=\"21\"/>\r\n        <COMBOBOX name=\"rules28\" width=\"155\" height=\"21\"/>\r\n"
		"      </POSITIONING>\r\n      <STRINGBOX name=\"description\"/>\r\n    </CUSTOMWIN>\r\n  </SETUPWIN>\r\n</ROOT>\r\n";
	DWORD on = 0;
	char *o = ml_xml_make(xml, sizeof xml - 1, &on);
	int p_pool = o ? uis_find(o, on, "ronfix_pool") : -1, p_pre = o ? uis_find(o, on, "ronfix_preset\"") : -1,
	    p_name = o ? uis_find(o, on, "<EDITBOX name=\"ronfix_preset_name\" id=\"29699\"") : -1, p_r28 = o ? uis_find(o, on, "rules28") : -1,
	    p_desc = o ? uis_find(o, on, "<STRINGBOX") : -1;
	check(o && pr_xml_ok && ml_xml_pool && p_pool > 0 && p_pool < p_r28 && p_r28 < p_pre && p_pre < p_name && p_name < p_desc &&
	          uis_find(o, on, "<COMBOBOX name=\"ronfix_preset\" id=\"29698\" title=\"Preset:   \"") >= 0 && on == sizeof xml - 1 + lstrlenA(ml_xml_ins) + lstrlenA(pr_xml_ins) &&
	          uis_find(o, on, "<COMBOBOX name=\"ronfix_preset_label\" id=\"29700\" title=\"Name:   \"") > p_pre &&
	          uis_find(o, on, "<COMBOBOX name=\"ronfix_preset_label\"") < p_name &&
	          uis_find(o, on, "<COMBOBOX name=\"ronfix_bans\" id=\"29701\"") > p_pre && uis_find(o, on, "<COMBOBOX name=\"ronfix_bans\"") < p_name,
	      "presets: the copy has the Pool and, after the lower panel's rows, the Preset dropdown and the name box");
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	ml_ok = 0;
	o = ml_xml_make(xml, sizeof xml - 1, &on);
	check(o && pr_xml_ok && !ml_xml_pool && uis_find(o, on, "ronfix_pool") < 0, "presets: with the Map Pool off, the presets alone");
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	v = PR_ROW;
	check(ml_cmd(PR_COMBO_ID, &v) == 1 && pr_pending == PR_ROW, "presets: their clicks routed with the Map Pool off too");
	pr_pending = -1;
	ml_ok = 1;
	static const char other[] = "<ROOT><CUSTOMWIN><POSITIONING x=\"170\" y=\"48\" inc_y=\"24\"></POSITIONING></CUSTOMWIN></ROOT>";
	o = ml_xml_make(other, sizeof other - 1, &on);
	check(!o && !pr_xml_ok, "presets: another lower panel: no copy for them");

	/* 14. the help box's lines */
	char lines[4][120];
	check(ml_help(PR_COMBO_ID, lines, 4) == 2 && ml_help(PR_NAME_ID, lines, 4) == 2 && ml_help(PR_LABEL_ID, lines, 4) == 2 && !ml_help(0x7409, lines, 4) &&
	          ml_help(ML_POOL_ID, lines, 4) == 2 && pr_iron_ctl(PR_COMBO_ID) == pr_combo && pr_iron_ctl(PR_LABEL_ID) == pr_label && !pr_iron_ctl(PR_NAME_ID),
	      "presets: help lines for the dropdown and the name box");

	/* 15. the ban list: the host of an online room, the right part of the name box's row */
	char bans[MAX_PATH];
	int save_entry = lf_banentry;
	lstrcpynA(bans, path, MAX_PATH);
	lstrcpyA(bans + lstrlenA(bans) - 4, "-bans.txt");
	lstrcpyA(lf_ban_path, bans);
	lf_enabled = 1, lf_banentry = 1, lf_nbans = 0, lf_ban_check = 0, lf_nouts = 0;
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;
	pr_tban_on = 1;
	pr_tsetup(0);
	cap_clear();
	pr_ttick();
	check(ml_shown(pr_tban.c) && ml_shown(pr_tedit) && *(int *)(pr_tban.c + 0x274) == 2 && *(int *)(pr_tban.c + 0x568) == PB_SUM && !pr_tbgreyed() &&
	          pr_tweq(pr_tbrow(PB_SUM), L"Nobody banned") && pr_tweq(pr_tbrow(PB_HINT), L"Ban: in a slot's list") &&
	          count_of("LOBBY the ban list's dropdown shown next to the name box") == 1,
	      "banlist: shown to the host of an online room; nobody banned: 2 rows, so that it opens");
	ml_place = pr_fake_place, ml_tvt[0x20 / 4] = (void *)pr_fake_size, pr_tevt[0x20 / 4] = (void *)pr_fake_size;
	pr_tplaced = 0;
	pr_tlayout(tops, &last_bottom);
	check(pr_tplaced == 4 && pr_tplace_c[0] == pr_tpre.c && pr_tsize_w[0] == 560 && pr_tplace_c[1] == pr_tedit && pr_tplace_l[1] == 13 && pr_tsize_w[1] == 304 &&
	          pr_tplace_c[2] == pr_tlab.c && pr_tsize_w[2] == 304 && pr_tplace_c[3] == pr_tban.c && pr_tplace_l[3] == 13 + 308 && pr_tsize_w[3] == 252 &&
	          pr_tplace_t[3] == pr_tplace_t[1] && pr_tsize_h[3] == pr_tsize_h[1] && pb_w == 252,
	      "banlist: the name box and its label take the left part of their row, the ban list the right part");
	pr_tflags(0x44, 5), pr_tflags(0x45, 5); /* an online room's 13 rows */
	pr_tplaced = 0;
	pr_tlayout(tops, &last_bottom);
	check(pr_tplaced == 5 && pr_tplace_c[4] == pr_tban.c && pr_tplace_t[4] == 35 + 14 * 22 && pr_tplace_t[4] + 21 == 364 && pr_tplace_t[2] == pr_tplace_t[4],
	      "banlist: no row of its own: an online room's rows as without it, the last one ends at the divider");
	check(pb_width(249) == 128 && pb_width(930) == 418 && pb_width(150) == 90, "banlist: its width: not under 128 at a small screen, never over 3/5");

	lf_ban_add("BBBB2222BBBB2222", "76561198000000002", "Bob");
	pr_ttick();
	const WCHAR *r0 = pr_tbrow(PB_ROW);
	check(*(int *)(pr_tban.c + 0x274) == 2 && pr_tweq(pr_tbrow(PB_SUM), L"Banned (1)") && !pr_tbgreyed() && r0 && lstrlenW(r0) == 21 && r0[8] == L'b' && r0[9] == L' ',
	      "banlist: one ban: its row with the date, the summary stays in the list so that it opens");
	lf_ban_add("CCCC3333CCCC3333", "", "#ICON87 A very long name of a player");
	pr_ttick();
	check(*(int *)(pr_tban.c + 0x274) == 3 && pr_tweq(pr_tbrow(PB_SUM), L"Banned (2)") && pr_tbgreyed() &&
	          pr_tweq(pr_tbrow(PB_ROW), L"Unban ICON87 A very long name of a player") && *(int *)(pr_tban.c + 0x568) == PB_SUM,
	      "banlist: a new ban on top at the next tick; no code in a name, no date where it does not fit; 2 bans: the summary is only the title");

	/* a pick: as the host only; done at the next tick, never for the game; an open list is left alone */
	v = PB_ROW + 1;
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x16;
	pr_tpicks = 0;
	int handled = ml_cmd(PR_BANS_ID, &v), guest = pb_asked;
	pr_ttick();
	int hidden = !ml_shown(pr_tban.c) && !ml_shown(pr_tedit) && lf_banned("BBBB2222BBBB2222");
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;
	pr_ttick();
	check(handled == 1 && !guest && hidden && ml_shown(pr_tban.c), "banlist: a guest: hidden, a pick does nothing");
	v = PB_SUM;
	ml_cmd(PR_BANS_ID, &v);
	v = PB_ROW + 2;
	ml_cmd(PR_BANS_ID, &v);
	check(!pb_asked, "banlist: a pick of the summary, or of a row that is not there, does nothing");
	*(DWORD *)(pr_tban.c + 0x28c + 8) = 1; /* open */
	lf_ban_gen++;
	*(int *)(pr_tban.c + 0x274) = 1;
	pr_ttick();
	int left_alone = *(int *)(pr_tban.c + 0x274) == 1;
	*(DWORD *)(pr_tban.c + 0x28c + 8) = 0;
	pr_ttick();
	check(left_alone && *(int *)(pr_tban.c + 0x274) == 3, "banlist: while it is open it is not filled anew");
	v = PB_ROW + 1;
	*(int *)(pr_tban.c + 0x568) = v;
	handled = ml_cmd(PR_BANS_ID, &v);
	cap_clear();
	pr_ttick();
	check(handled == 1 && pr_tpicks == 0 && !lf_banned("BBBB2222BBBB2222") && !lf_banned("76561198000000002") && lf_banned("CCCC3333CCCC3333") &&
	          count_of("LOBBY ban list: Bob unbanned in the lobby (1 line, 1 ban left)") == 1 && pr_tweq(pr_tbrow(PB_SUM), L"Banned (1)") &&
	          *(int *)(pr_tban.c + 0x274) == 2 && *(int *)(pr_tban.c + 0x568) == PB_SUM,
	      "banlist: the host picks a row: that player is unbanned at the next tick, the list shows the rest");
	v = PB_ROW;
	ml_cmd(PR_BANS_ID, &v);
	pr_ttick();
	check(lf_nbans == 0 && GetFileAttributesA(bans) == INVALID_FILE_ATTRIBUTES && pr_tweq(pr_tbrow(PB_SUM), L"Nobody banned"), "banlist: the last one unbanned: nobody banned");
	check(!pr_tgone, "presets and banlist: every row's text stays where it is while the game shows it");

	/* removed too often from this room: the row says when the player can come back; more than 40 */
	lf_ban_add("BBBB2222BBBB2222", "76561198000000002", "Bob");
	lf_out_new("BBBB2222BBBB2222")->blocked = 1;
	pr_ttick();
	check(pr_tweq(pr_tbrow(PB_ROW), L"Unban Bob (next room)"), "banlist: a player PlayFab keeps out of this room: the row says next room");
	lf_nouts = 0;
	for (int k = 0; k < 44; k++) {
		char id[24], nm[24];
		wsprintfA(id, "%X", 0xB000 + k), wsprintfA(nm, "P%d", k);
		lf_ban_add(id, "", nm);
	}
	pr_ttick();
	check(*(int *)(pr_tban.c + 0x274) == 42 && pr_tweq(pr_tbrow(PB_SUM), L"Banned (45)") && pr_tweq(pr_tbrow(PB_MORE), L"5 more: in the IRoN app"),
	      "banlist: 45 bans: 40 rows, and one that says where the others are");
	v = PB_MORE;
	ml_cmd(PR_BANS_ID, &v);
	check(!pb_asked, "banlist: a pick of that row does nothing");

	/* where it is not shown the name box keeps its row: Ban (IRoN) off, a game alone, a copy without it */
	lf_banentry = 0;
	pr_ttick();
	pr_tplaced = 0;
	pr_tlayout(tops, &last_bottom);
	int off = !ml_shown(pr_tban.c) && pr_tplaced == 4 && pr_tplace_c[2] == pr_tedit && pr_tsize_w[2] == 560;
	lf_banentry = 1;
	pr_ttick();
	int again = ml_shown(pr_tban.c);
	pr_tsetup(2);
	pr_ttick();
	pr_tplaced = 0;
	pr_tlayout(tops, &last_bottom);
	check(off && again && !ml_shown(pr_tban.c) && ml_shown(pr_tedit) && pr_tplaced == 3 && pr_tplace_c[1] == pr_tedit && pr_tsize_w[1] == 560,
	      "banlist: Ban (IRoN) off, or a game alone: no ban list, the name box as wide as before");
	v = PB_ROW;
	ml_cmd(PR_BANS_ID, &v);
	check(!pb_asked && ml_help(PR_BANS_ID, lines, 4) == 2 && lstrlenA(lines[0]) < 119 && lstrlenA(lines[1]) < 119 && pr_iron_ctl(PR_BANS_ID) == pr_bans,
	      "banlist: no pick in a game alone; its help lines");
	ml_place = ml_fake_place, ml_tvt[0x20 / 4] = (void *)ml_fake_size, pr_tevt[0x20 / 4] = (void *)ml_fake_size;
	DeleteFileA(bans);
	lf_ban_path[0] = 0;
	lf_enabled = 0, lf_banentry = save_entry, lf_nbans = 0, lf_ban_check = 0, pr_tban_on = 0, pr_bans = 0;

	lf_add = save_add, lf_colors = save_col, lf_netsys_global = save_ns, lf_cmd_orig = save_cmd;
	ml_ok = 0, ml_list = 0, ml_pool_on = 0, ml_ini[0] = 0, ml_clear = 0, ml_find = 0, ml_place = 0, ml_relayout = 0;
	ml_setup_pp = ml_conn_pp = ml_settings_pp = 0, ml_last_setup = ml_pool = 0, ml_row_combo = 0, ml_rowpatch = 0, ml_help_safe = 0;
	pr_on = 0, pr_rowpatch = 0, pr_cmd = 0, pr_help_fn = 0, pr_pick = 0, pr_toggle = 0, pr_find = 0, pr_n = 0, pr_xml_ok = 0, ml_xml_pool = 0;
	pr_setup_seen = pr_combo = pr_edit = pr_label = 0, pr_name_ok = 0, pr_pending = -1;
	pr_file[0] = 0;
	DeleteFileA(path);
	DeleteFileA(mini);
}
