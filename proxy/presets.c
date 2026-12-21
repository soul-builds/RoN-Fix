/* ------------------------------------------------------------------ the lobby's presets (core v33)
 * Included by netproxy.c after maplist.c (its controls' helpers, the click routing, the setupwin copy, the layout's
 * place and sync calls). The user (2026-12-20): a preset saves the settings chosen now under a name typed when saving
 * (for instance NNN: nomad start, low resources, ...); the presets are picked from a dropdown, and a preset's settings
 * are applied only when it is picked.
 *
 * The controls, in maplist.c's copy of Data\setupwin.xml, after the rows of the lower options panel (CUSTOMWIN, setup
 * window +0x2F04), shown only to the host or in a game alone, in two rows of their own after the panel's last row:
 *   - "Preset:" dropdown "ronfix_preset" (id 0x7402): a summary row (its value: the preset the settings are now, or a
 *     hint), one row per preset (picked: its settings applied), "Save these settings as "<name>"" (or Replace), and,
 *     while the settings are a preset's, "Delete "<name>"".
 *   - "Save as:" name box "ronfix_preset_name" (id 0x7403), the game's EditBox: its text (EditBox +0x284, a game
 *     string: pointer, offset +6, length +8) is the name a save takes. Without the box a save is named "Preset <n>".
 * A pick goes N_commit_selection -> SetupWin vtable +0x398 (lf_cmd_hook) -> ml_cmd -> pr_cmd, never to the game; what it
 * asks for is done at the next lobby tick.
 *
 * Applying a preset = the clicks the player would make, through the same path: each options dropdown (controls
 * 0x30-0x4D: Teams & Allies first, then Game Rules, whose pick resets the options below it, then the rest in order)
 * through lf_cmd_hook, so maplist.c's Map Pool is chosen as by a click; each check box (1-10; 0 is the game's "save to
 * profile", not a setting) through SetupWin vtable +0x31C (C_setup_slot_toggle_selection 0x005C5920), at most once.
 * Only where the control is shown, not greyed, and has that row (not greyed either); up to 3 passes while something
 * changed (a pick can change others), with the game's settings sync (0x005B44B0) after each pass. As host the game
 * sends every change itself (conn +0x268 + control, the boxes at conn +0x2BE), so players without IRoN see the
 * settings change as after the host's own clicks. Never the scenario lists (0x4B, 0x4C) or Teams & Allies' Load Saved
 * Game (13), never during the host's start countdown.
 * Stored in ronfix\presets.ini (UTF-16, so a name keeps its letters), a section per preset in the list's order.
 * [lobby] Presets=1 (0 = none of this). */

#define PR_COMBO_ID 0x7402 /* the Preset dropdown (setupwin copy: id 29698) */
#define PR_NAME_ID 0x7403  /* the name box (29699) */
#define PR_LABEL_ID 0x7404 /* the name box's label: a combo whose title says "Name:" (29700) */
#define PR_SUM 0x100       /* the dropdown's summary row */
#define PR_ROW 0x140       /* a preset's row: PR_ROW + its index */
#define PR_SAVE 0x180
#define PR_DEL 0x181
#define PR_MAX 16
#define PR_NAMELEN 24
#define PR_FIRST 0x30 /* the options dropdowns 0x30-0x4D */
#define PR_N 0x1e
#define PR_CUSTOM 0x2f04 /* the lower options panel */
#define PR_CHECK_AT(k) (0x21f4 + 4 * (k))
#define PR_NCHECK 11
#define PR_LOADGAME 13 /* Teams & Allies' Load Saved Game */
#define PR_ROOM 324  /* the lower panel's rows: from the first one's top (40) to the divider above the check boxes (364) */
#define PR_SHIFT 6   /* the first row may go up by this much: the divider above it ends at 33 */

struct pr_preset {
	WCHAR name[PR_NAMELEN + 1];
	unsigned char has[PR_N], val[PR_N]; /* per options dropdown: saved, its value */
	unsigned short chk_has, chk_on;     /* per check box (bit k) */
	unsigned char pool;                 /* Map Pool chosen, with these maps */
	unsigned maps;
};
static struct pr_preset pr_list[PR_MAX], pr_now; /* pr_now: what the player can change now, as it is */
static int pr_n;
static WCHAR pr_file[MAX_PATH];
static unsigned char *pr_setup_seen, *pr_combo, *pr_edit, *pr_label;
static int pr_dirty = 1, pr_need_layout, pr_pending = -1, pr_match = -1, pr_rowpatch, pr_top0;
static int pr_raised, pr_label_off; /* the name box brought in front of its label: tries in a row; given up: no label */
static int pr_name_ok; /* the name box is there with its id (else an EditBox of the copy without it: kept hidden) */
static WCHAR pr_typed[PR_NAMELEN + 1], pr_sum_text[80], pr_save_text[80], pr_del_text[80];
typedef int(THISCALL *pr_pick_fn)(void *setup, int control, int value);
typedef int(THISCALL *pr_toggle_fn)(void *setup, int k);
static pr_pick_fn pr_pick;     /* lf_cmd_hook: the click path */
static pr_toggle_fn pr_toggle; /* 0x005C5920 (tests: a fake) */
static unsigned char *(*pr_find)(unsigned char *setup, int id); /* an IRoN control of the lower panel (tests: a fake) */
static int (*pr_covers)(unsigned char *setup, unsigned char *a, unsigned char *b); /* a in front of b (tests: a fake) */
static const void *pr_edit_vshow, *pr_edit_vhide;               /* EditBox's show and hide: the name box is one */

static void pr_zero(void *p, int n)
{
	volatile unsigned char *q = p; /* volatile: no memset (no CRT) */
	for (int i = 0; i < n; i++)
		q[i] = 0;
}
static int pr_keep(int id, int v) { return id != 0x4b && id != 0x4c && !(id == ML_TEAM_CONTROL && v == PR_LOADGAME); }

/* a name as a preset takes it: spaces trimmed, no brackets (the file's sections) or control characters, 24 at most */
static void pr_clean(const WCHAR *in, int n, WCHAR *out)
{
	int k = 0, i = 0;
	while (i < n && in[i] == L' ')
		i++;
	for (; i < n && in[i] && k < PR_NAMELEN; i++) {
		WCHAR c = in[i];
		if (c < 0x20 || c == 0x7f)
			continue;
		out[k++] = c == L'[' ? L'(' : c == L']' ? L')' : c;
	}
	while (k > 0 && out[k - 1] == L' ')
		k--;
	out[k] = 0;
}
static int pr_by_name(const WCHAR *name)
{
	for (int k = 0; k < pr_n; k++)
		if (!lstrcmpiW(pr_list[k].name, name))
			return k;
	return -1;
}

/* ---- the file */
static void pr_file_make(void) /* UTF-16 from the first byte: the profile calls then write it so */
{
	if (!pr_file[0] || GetFileAttributesW(pr_file) != INVALID_FILE_ATTRIBUTES)
		return;
	HANDLE h = CreateFileW(pr_file, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE)
		return;
	static const unsigned char bom[2] = {0xFF, 0xFE};
	DWORD w = 0;
	WriteFile(h, bom, 2, &w, NULL);
	CloseHandle(h);
}
static void pr_write(const struct pr_preset *p)
{
	WCHAR v[400];
	int n = 0;
	if (!pr_file[0])
		return;
	pr_file_make();
	v[0] = 0;
	for (int i = 0; i < PR_N; i++)
		if (p->has[i])
			n += wsprintfW(v + n, n ? L" %d:%d" : L"%d:%d", PR_FIRST + i, p->val[i]);
	WritePrivateProfileStringW(p->name, L"Settings", v, pr_file);
	n = 0, v[0] = 0;
	for (int k = 1; k < PR_NCHECK; k++)
		if (p->chk_has >> k & 1)
			n += wsprintfW(v + n, n ? L" %d:%d" : L"%d:%d", k, p->chk_on >> k & 1);
	WritePrivateProfileStringW(p->name, L"Checks", v, pr_file);
	WritePrivateProfileStringW(p->name, L"Pool", p->pool ? L"1" : L"0", pr_file);
	n = 0, v[0] = 0;
	for (int m = ML_FIRST; m <= ML_LAST; m++)
		if (p->maps >> m & 1)
			n += wsprintfW(v + n, n ? L",%d" : L"%d", m);
	WritePrivateProfileStringW(p->name, L"Maps", v, pr_file);
}
/* "48:1 49:7" -> pairs; anything else (a number longer than 4 digits too) skipped */
static int pr_pairs(const WCHAR *s, int *a, int *b, int max)
{
	int n = 0;
	while (*s && n < max) {
		while (*s && (*s < L'0' || *s > L'9'))
			s++;
		int x = 0, y = 0, dx = 0, dy = 0;
		while (*s >= L'0' && *s <= L'9')
			x = dx++ < 4 ? x * 10 + (*s - L'0') : 99999, s++;
		if (*s != L':')
			continue;
		s++;
		while (*s >= L'0' && *s <= L'9')
			y = dy++ < 4 ? y * 10 + (*s - L'0') : 99999, s++;
		if (dx && dy && dx <= 4 && dy <= 4)
			a[n] = x, b[n] = y, n++;
	}
	return n;
}
static void pr_load(void)
{
	static WCHAR names[4096];
	WCHAR v[400];
	int a[64], b[64];
	pr_n = 0;
	if (!pr_file[0])
		return;
	DWORD got = GetPrivateProfileSectionNamesW(names, sizeof names / sizeof names[0], pr_file);
	for (WCHAR *s = names; got && s < names + got && *s && pr_n < PR_MAX; s += lstrlenW(s) + 1) {
		struct pr_preset *p = &pr_list[pr_n];
		pr_zero(p, sizeof *p);
		pr_clean(s, lstrlenW(s), p->name);
		if (!p->name[0] || lstrcmpW(p->name, s) || pr_by_name(p->name) >= 0)
			continue; /* only names as a save writes them, each once */
		GetPrivateProfileStringW(s, L"Settings", L"", v, 400, pr_file);
		for (int i = 0, n = pr_pairs(v, a, b, 64); i < n; i++)
			if (a[i] >= PR_FIRST && a[i] < PR_FIRST + PR_N && b[i] >= 0 && b[i] < 256 && pr_keep(a[i], b[i]))
				p->has[a[i] - PR_FIRST] = 1, p->val[a[i] - PR_FIRST] = (unsigned char)b[i];
		GetPrivateProfileStringW(s, L"Checks", L"", v, 400, pr_file);
		for (int i = 0, n = pr_pairs(v, a, b, 64); i < n; i++)
			if (a[i] >= 1 && a[i] < PR_NCHECK && (b[i] == 0 || b[i] == 1))
				p->chk_has |= (unsigned short)(1u << a[i]), p->chk_on |= (unsigned short)(b[i] << a[i]);
		p->pool = GetPrivateProfileIntW(s, L"Pool", 0, pr_file) == 1;
		GetPrivateProfileStringW(s, L"Maps", L"", v, 400, pr_file);
		for (const WCHAR *c = v; *c;) {
			int m = 0, d = 0;
			while (*c >= L'0' && *c <= L'9')
				m = d++ < 3 ? m * 10 + (*c - L'0') : 999, c++;
			if (d && m >= ML_FIRST && m <= ML_LAST && (ML_ROLLABLE >> m & 1))
				p->maps |= 1u << m;
			while (*c && (*c < L'0' || *c > L'9'))
				c++;
		}
		if (!p->maps)
			p->pool = 0;
		pr_n++;
	}
}

/* ---- the settings */
/* now: every options dropdown and check box there is (all = 1, for a save), or only those the player can change now
 * (all = 0: shown and not greyed, to tell which preset the settings are) */
static void pr_read(unsigned char *setup, struct pr_preset *p, int all)
{
	unsigned char *ptrs[PR_N];
	pr_zero(p, sizeof *p);
	if (!safe_read(setup + ML_COMBO_AT(PR_FIRST), ptrs, sizeof ptrs))
		return;
	for (int i = 0; i < PR_N; i++) {
		DWORD f = 0;
		int v = -1;
		if (!ptrs[i] || !safe_read(ptrs[i] + 8, &f, 4) || !safe_read(ptrs[i] + 0x568, &v, 4) || v < 0 || v > 255 ||
		    !pr_keep(PR_FIRST + i, v) || (!all && (!(f & 1) || (f & 8))))
			continue;
		p->has[i] = 1, p->val[i] = (unsigned char)v;
	}
	for (int k = 1; k < PR_NCHECK; k++) {
		unsigned char *c = 0, st = 0;
		DWORD f = 0;
		if (!safe_read(setup + PR_CHECK_AT(k), &c, 4) || !c || !safe_read(c + 8, &f, 4) || !safe_read(c + 0x284, &st, 1) ||
		    (!all && (!(f & 1) || (f & 8))))
			continue;
		p->chk_has |= (unsigned short)(1u << k);
		if (st & 1)
			p->chk_on |= (unsigned short)(1u << k);
	}
	p->pool = (unsigned char)(ml_ok && ml_active(setup) && ml_list);
	p->maps = p->pool ? ml_list : 0;
}
/* the preset's settings are the ones now (where the player can change them) */
static int pr_same(const struct pr_preset *p, const struct pr_preset *now)
{
	int any = 0;
	for (int i = 0; i < PR_N; i++)
		if (p->has[i] && now->has[i]) {
			if (p->val[i] != now->val[i])
				return 0;
			any++;
		}
	if (((p->chk_on ^ now->chk_on) & p->chk_has & now->chk_has) || p->pool != now->pool || p->maps != now->maps)
		return 0;
	return any > 0;
}
static int pr_live(unsigned char *c)
{
	DWORD f = 0;
	return c && safe_read(c + 8, &f, 4) && (f & 1) && !(f & 8);
}
/* the clicks for a preset; returns the changes made, *passes the passes that made some */
static int pr_apply(unsigned char *setup, const struct pr_preset *p, int *passes)
{
	int total = 0, pass = 0;
	unsigned toggled = 0;
	if (p->pool && ml_ok && ml_list != p->maps) { /* the Pool's maps first: the Map Pool is then chosen with them */
		ml_list = p->maps;
		ml_texts();
		ml_save();
		ml_pool_dirty = 1;
	}
	for (; pass < 3; pass++) {
		int changed = 0;
		for (int j = 0; j < PR_N; j++) {
			int id = j == 0 ? ML_TEAM_CONTROL : j == 1 ? 0x36 : j <= 6 ? PR_FIRST + j - 1 : PR_FIRST + j; /* 0x30, 0x36, the rest */
			if (!p->has[id - PR_FIRST])
				continue;
			unsigned char *c = ml_combo(setup, id), *e;
			if (!pr_live(c))
				continue;
			int want = p->val[id - PR_FIRST], now = ml_value(c);
			if (id == ML_STYLE_CONTROL && ml_ok) {
				int on = ml_active(setup);
				if (want == ML_SECRET && p->pool) { /* Map Pool */
					if (on)
						continue;
					if (lf_entry(c, ML_ROW))
						want = ML_ROW;
					else if (now == want)
						continue;
				} else if (want == ML_SECRET && on)
					want = ML_AWAY; /* Secret Random's row while the Map Pool is on */
				else if (now == want)
					continue;
			} else if (now == want)
				continue;
			DWORD ef = 0;
			if (!(e = lf_entry(c, want)) || !safe_read(e + 0x38, &ef, 4) || (ef & 4))
				continue;
			pr_pick(setup, id, want);
			changed++;
		}
		for (int k = 1; k < PR_NCHECK; k++) {
			unsigned char *c = 0, st = 0;
			if (!(p->chk_has >> k & 1) || (toggled >> k & 1) || !safe_read(setup + PR_CHECK_AT(k), &c, 4) || !pr_live(c) ||
			    !safe_read(c + 0x284, &st, 1) || (st & 1) == (p->chk_on >> k & 1))
				continue;
			pr_toggle(setup, k);
			toggled |= 1u << k;
			changed++;
		}
		total += changed;
		if (!changed)
			break;
		if (ml_relayout)
			ml_relayout(setup, 0, 0); /* the game's settings sync: what is greyed or shown now */
	}
	*passes = pass;
	return total;
}

/* ---- the controls */
/* the name box's text, cleaned; 0 = not readable */
static int pr_name_read(unsigned char *edit, WCHAR *out)
{
	unsigned char s[12];
	WCHAR raw[64];
	unsigned char *data = 0;
	out[0] = 0;
	if (!edit || !safe_read(edit + 0x284, s, sizeof s))
		return 0;
	unsigned short off = *(unsigned short *)(s + 6), len = *(unsigned short *)(s + 8);
	unsigned char *ptr = *(unsigned char **)s;
	if (!len)
		return 1;
	if (len > 255 || !ptr || (!(s[10] & 1) && !safe_read(ptr, &ptr, 4)) || !ptr)
		return 0;
	data = ptr + 2u * off;
	int n = len < 64 ? len : 64;
	if (!safe_read(data, raw, 2 * n))
		return 0;
	pr_clean(raw, n, out);
	return 1;
}
static void pr_quote(WCHAR *out, const WCHAR *before, const WCHAR *name, const WCHAR *after)
{
	wsprintfW(out, L"%s\"%s\"%s", before, name, after);
}
/* the texts, the dropdown filled anew (its list closed): the summary (its value), the presets, Save, Delete. The game
 * opens a list only with 2 rows or more in it, and greyed rows are left out of it (C_combo_box_render_items 0x527C10,
 * live 2026-12-20: with no preset the list never opened), so the summary is greyed only once there is a preset, and
 * Save never: a Save without a name, or at 16, does nothing and says why. */
static void pr_fill(unsigned char *combo, int has_box)
{
	int same = pr_typed[0] ? pr_by_name(pr_typed) : -1;
	if (pr_match >= 0)
		lstrcpynW(pr_sum_text, pr_list[pr_match].name, 80);
	else
		lstrcpynW(pr_sum_text, pr_n ? L"Pick a preset, or type a name below to save one" : L"No preset yet: type a name below, then Save here", 80);
	if (same >= 0)
		pr_quote(pr_save_text, L"Replace ", pr_list[same].name, L" with these settings");
	else if (pr_n >= PR_MAX)
		lstrcpynW(pr_save_text, L"16 presets: delete one to save another", 80);
	else if (pr_typed[0])
		pr_quote(pr_save_text, L"Save these settings as ", pr_typed, L"");
	else if (has_box)
		lstrcpynW(pr_save_text, L"To save these settings, type a name in the box below", 80);
	else
		wsprintfW(pr_save_text, L"Save these settings as \"Preset %d\"", pr_n + 1);
	if (pr_match >= 0)
		pr_quote(pr_del_text, L"Delete ", pr_list[pr_match].name, L"");
	ml_clear(combo);
	ml_add_row(combo, pr_sum_text, PR_SUM);
	for (int k = 0; k < pr_n; k++)
		ml_add_row(combo, pr_list[k].name, PR_ROW + k);
	ml_add_row(combo, pr_save_text, PR_SAVE);
	if (pr_match >= 0)
		ml_add_row(combo, pr_del_text, PR_DEL);
	unsigned char *e = lf_entry(combo, PR_SUM);
	if (e)
		ml_grey(e, pr_n > 0);
	*(int *)(combo + 0x568) = PR_SUM;
}

/* SetupWin vtable +0x398 through ml_cmd: 1 = handled (never for the game) */
static int pr_cmd_real(int control, int value, int host)
{
	if (control == PR_COMBO_ID && host && ((value >= PR_ROW && value < PR_ROW + pr_n) || value == PR_SAVE || value == PR_DEL))
		pr_pending = value; /* done at the next tick */
	pr_dirty = 1;
	return 1;
}
static int pr_help(int control, char (*lines)[120], int max)
{
	if (max < 2 || (control != PR_COMBO_ID && control != PR_NAME_ID && control != PR_LABEL_ID))
		return 0;
	if (control == PR_COMBO_ID) {
		lstrcpynA(lines[0], "IRoN's presets: pick one to set these options as it saved them.", 120);
		lstrcpynA(lines[1], "To save the options as they are now, type a name below, then choose Save in this list.", 120);
	} else {
		lstrcpynA(lines[0], "The name for a new preset of these options (24 letters at most).", 120);
		lstrcpynA(lines[1], "Then choose Save in the Preset list above. Presets are kept in ronfix\\presets.ini.", 120);
	}
	return 2;
}

/* ---- the two rows after the lower panel's last row (live layout notes: maplist.c). The game lays out the lower panel's
 * rows in the same loop as the upper's (C_sync_lobby_settings_to_players 0x005B44B0): a shown control whose parent is
 * the lower panel (setup +0x2F04) is placed at ([EBP-0x3C], [EBP-0x38]), sized (right [EBP-0x3A] - left [EBP-0x18],
 * bottom [EBP-0x36] - top [EBP+0xC]), then top and bottom go down by the step at 0x005B6A96 (MOV EDX,[EBP-0x5C]; ADD
 * [EBP-0x38],DX; ADD [EBP-0x36],DX). Those 11 bytes become a call to pr_row_thunk; after the panel's last row it
 * places our shown controls the same way. The panel is 403 high, but the divider above the check boxes starts at 364 in it
 * (setupwin.xml: RULESWIN's misc_tile2 at 569, CUSTOMWIN at 205): rows that would reach it go closer together, by at
 * least 1 between them, and what is still missing the first row goes up (an online room has 13 rows and our 2: live
 * 2026-12-21, the name box lay over the divider and the first check boxes). */
static int pr_order_id(int k) { return k == 0x36 ? 0x3f : k == 0x3f ? 0x36 : k; } /* the loop's order: id at place k */
static int pr_ours_here(unsigned char *setup) /* our controls shown in the lower panel */
{
	unsigned char *ctl[2] = {pr_combo, pr_name_ok ? pr_edit : 0}, *parent = 0;
	int n = 0;
	for (int j = 0; j < 2; j++)
		if (ctl[j] && setup == pr_setup_seen && safe_read(ctl[j] + 0x74, &parent, 4) && parent == setup + PR_CUSTOM && ml_shown(ctl[j]))
			n++;
	return n;
}
/* the lower panel's rows the game lays out: how many, this one's place among them, the last one's slot */
static int pr_custom_rows(unsigned char *setup, unsigned char *slot, int *index, unsigned char **last)
{
	int n = 0;
	*index = -1, *last = 0;
	for (int k = 0; k < ML_CONTROLS; k++) {
		int id = pr_order_id(k);
		unsigned char *c = ml_combo(setup, id), *parent = 0;
		if (!c || !safe_read(c + 0x74, &parent, 4) || parent != setup + PR_CUSTOM || !ml_shown(c))
			continue;
		if (setup + 4 * id == slot)
			*index = n;
		*last = setup + 4 * id, n++;
	}
	return n;
}
static void pr_row_step(unsigned char *f, unsigned char *setup, unsigned char *slot) __asm__("pr_row_step") __attribute__((used));
static void pr_row_step(unsigned char *f, unsigned char *setup, unsigned char *slot)
{
	short *top = (short *)(f - 0x38), *bottom = (short *)(f - 0x36);
	int step = *(short *)(f - 0x5c), ours = ml_place ? pr_ours_here(setup) : 0, k = -1, h = *bottom - *top;
	unsigned char *last = 0;
	if (ours) {
		int n = pr_custom_rows(setup, slot, &k, &last);
		if (k == 0)
			pr_top0 = *top;
		int room = PR_ROOM * step / 25, rows = n + ours;
		if (k >= 0 && rows > 1 && (rows - 1) * step + h > room) {
			int s = (room - h) / (rows - 1);
			step = s < h + 1 ? h + 1 : s < step ? s : step;
			int up = (rows - 1) * step + h - room;
			unsigned char *first = 0;
			if (up > 0 && k == 0 && safe_read(slot + 0x20bc, &first, 4) && first) { /* already placed: moved up */
				up = up > PR_SHIFT ? PR_SHIFT : up;
				*top = (short)(*top - up), *bottom = (short)(*bottom - up);
				ml_place(first, *(short *)(f - 0x3c), *top);
			}
		}
	}
	*top = (short)(*top + step), *bottom = (short)(*bottom + step);
	if (ours && k >= 0 && slot == last) {
		unsigned char *ctl[2] = {pr_combo, pr_name_ok ? pr_edit : 0};
		for (int j = 0; j < 2; j++) {
			void **vt = 0;
			if (!ctl[j] || !ml_shown(ctl[j]) || !safe_read(ctl[j], &vt, 4) || !vt)
				continue;
			ml_place(ctl[j], *(short *)(f - 0x3c), *top);
			((ml_size_vfn)vt[0x20 / 4])(ctl[j], (short)(*(short *)(f - 0x3a) - *(short *)(f - 0x18)), (short)(*bottom - *top), 0, 0);
			if (j == 1 && pr_label && ml_shown(pr_label) && safe_read(pr_label, &vt, 4) && vt) { /* the box's label, under it */
				ml_place(pr_label, *(short *)(f - 0x3c), *top);
				((ml_size_vfn)vt[0x20 / 4])(pr_label, (short)(*(short *)(f - 0x3a) - *(short *)(f - 0x18)), (short)(*bottom - *top), 0, 0);
			}
			*top = (short)(*top + step), *bottom = (short)(*bottom + step);
		}
	}
}
__attribute__((naked)) static void pr_row_thunk(void)
{
	__asm__ volatile("pushal\n\t"
	                 "pushl %edi\n\t" /* setup + 4 * control */
	                 "pushl %esi\n\t" /* the setup window */
	                 "pushl %ebp\n\t" /* the layout's frame */
	                 "call pr_row_step\n\t"
	                 "addl $12, %esp\n\t"
	                 "popal\n\t"
	                 "movl -0x5c(%ebp), %edx\n\t" /* EDX = the step, as the replaced code left it */
	                 "ret\n");
}

/* an IRoN control of the lower panel by its id, in the panel's child lists (as ml_child): the dropdown a window of the
 * Map Style combo's class, the name box an EditBox (its show and hide); for the name box, without one of that id, any
 * EditBox of the panel (the copy's, its id not taken: then kept hidden, so the mouse never brings its id to the game's
 * help code) */
static unsigned char *pr_find_real(unsigned char *setup, int id)
{
	static const int lists[4] = {0x284, 0x090, 0x0ac, 0x528};
	unsigned char *panel = setup + PR_CUSTOM, *style = ml_combo(setup, ML_STYLE_CONTROL), **arr = 0, *e = 0;
	void *cvt = 0, **evt = 0;
	int n = 0, eid = 0;
	unsigned char *other = 0;
	if (!style || !safe_read(style, &cvt, 4))
		return 0;
	for (int k = 0; k < 4; k++) {
		if (!safe_read(panel + lists[k], &arr, 4) || !arr)
			continue;
		if (!safe_read(panel + lists[k] + 4, &n, 4) || n <= 0 || n > 1024)
			n = 256;
		for (int i = 0; i < n; i++) {
			void *vs[2] = {0, 0};
			if (!safe_read(arr + i, &e, 4) || !e || !safe_read(e, &evt, 4) || !evt || !safe_read(e + 0x0c, &eid, 4))
				continue;
			if ((id == PR_COMBO_ID || id == PR_LABEL_ID) && eid == id && (void *)evt == cvt)
				return e;
			if (id == PR_NAME_ID && safe_read(evt + 0x18 / 4, vs, 8) && vs[0] == pr_edit_vshow && vs[1] == pr_edit_vhide) {
				if (eid == id)
					return e;
				other = other ? other : e;
			}
		}
	}
	return other;
}

/* is a in front of b? The lower panel's list at +0x90 has its controls from the front to the back: what the mouse hits
 * and what is drawn last (C_reorder_const_table_entry_alt 0x00A4F780 moves a control to its start). 0 = no, or unknown */
static int pr_covers_real(unsigned char *setup, unsigned char *a, unsigned char *b)
{
	unsigned char **arr = 0, *e = 0;
	int ia = -1, ib = -1;
	if (!safe_read(setup + PR_CUSTOM + 0x90, &arr, 4) || !arr)
		return 0;
	for (int i = 0; i < 256 && (ia < 0 || ib < 0) && safe_read(arr + i, &e, 4); i++) {
		if (e == a && ia < 0)
			ia = i;
		if (e == b && ib < 0)
			ib = i;
	}
	return ia >= 0 && ib >= 0 && ia < ib;
}
/* The name box lies on its label (as large: it hides the label's frame), so it has to be in front, or the label is seen
 * and takes its clicks. In an online room the game shows the panel's controls itself, in an order that leaves the label
 * in front (live 2026-12-21: no name could be typed). The game's show brings a control to the front, so the box is
 * hidden and shown again; if that does not help 3 times in a row, the label goes and the box stays. */
static void pr_box_front(unsigned char *setup)
{
	if (!pr_name_ok || !pr_label || !pr_covers || !ml_shown(pr_label) || !ml_shown(pr_edit) || !pr_covers(setup, pr_label, pr_edit)) {
		pr_raised = 0;
		return;
	}
	static int logged;
	if (pr_raised++ < 3) {
		ml_show(pr_edit, 0);
		ml_show(pr_edit, 1);
		if (logged++ < 6)
			logline("PRESETS the name box was behind its label: %s", pr_covers(setup, pr_label, pr_edit) ? "still behind" : "in front again");
	} else {
		pr_label_off = 1;
		ml_show(pr_label, 0);
		logline("PRESETS the name box stays behind its label: the label is left out");
	}
}

/* every lobby tick (main thread), after ml_tick */
static void pr_tick(void *self)
{
	unsigned char *setup = 0, mode = 0;
	unsigned flags = 0;
	if (!pr_on || !pr_cmd || !ml_setup_pp || !safe_read(ml_setup_pp, &setup, 4) || !setup || !safe_read(setup + 0x1f24, &mode, 1)) {
		pr_setup_seen = pr_combo = pr_edit = pr_label = 0, pr_pending = -1, pr_name_ok = 0;
		return;
	}
	int single = mode & 2;
	int host = single || (safe_read((char *)self + NETSYS_FLAGS, &flags, 4) && (flags & 1) && !(flags & 0x40));
	if (setup != pr_setup_seen) {
		pr_setup_seen = setup;
		pr_combo = pr_find ? pr_find(setup, PR_COMBO_ID) : 0;
		pr_edit = pr_find ? pr_find(setup, PR_NAME_ID) : 0;
		pr_label = pr_find ? pr_find(setup, PR_LABEL_ID) : 0;
		if (pr_label && ml_clear) /* no row: its title drawn, no arrow, nothing to open (the game takes no empty row) */
			ml_clear(pr_label);
		int eid = 0;
		pr_name_ok = pr_edit && safe_read(pr_edit + 0x0c, &eid, 4) && eid == PR_NAME_ID;
		static int logged;
		if (logged++ < 3)
			logline("PRESETS the setup window %p: the Preset dropdown %s, the name box %s", setup, pr_combo ? "found" : "NOT found",
			        pr_name_ok ? "found" : pr_edit ? "there WITHOUT its id (kept hidden: saves are named Preset <n>)" : "NOT found");
		pr_dirty = 1, pr_need_layout = 1, pr_pending = -1, pr_match = -1, pr_typed[0] = 0, pr_raised = pr_label_off = 0;
	}
	if (pr_edit && !pr_name_ok && !td_countdown())
		ml_show(pr_edit, 0);
	if (pr_label && (!pr_name_ok || !pr_combo) && !td_countdown())
		ml_show(pr_label, 0);
	if (!pr_combo)
		return;
	int dummy = 0, rows = 0;
	unsigned char *last = 0;
	rows = pr_custom_rows(setup, 0, &dummy, &last);
	int want = host && pr_rowpatch && ml_place && ml_relayout && ml_help_safe && ml_clear && rows > 0;
	if (!td_countdown()) {
		int changed = ml_show(pr_combo, want);
		if (pr_name_ok && pr_label) /* before the box: what is shown last is in front */
			changed |= ml_show(pr_label, want && !pr_label_off);
		if (pr_name_ok)
			changed |= ml_show(pr_edit, want);
		pr_box_front(setup);
		if ((changed || pr_need_layout) && ml_relayout) {
			pr_need_layout = 0;
			ml_relayout(setup, 0, 0);
			static int shown_logged;
			if (changed && shown_logged++ < 6)
				logline("PRESETS the Preset dropdown%s %s", pr_name_ok ? " and the name box" : "", want ? "shown after the lower options" : "hidden");
		}
	}
	if (!want)
		return;
	if (pr_pending >= 0 && !td_countdown()) {
		int a = pr_pending, passes = 0;
		pr_pending = -1;
		if (a >= PR_ROW && a < PR_ROW + pr_n) {
			int n = pr_apply(setup, &pr_list[a - PR_ROW], &passes);
			logline("PRESET %d of %d applied: %d change%s (%d pass%s)", a - PR_ROW + 1, pr_n, n, n == 1 ? "" : "s", passes, passes == 1 ? "" : "es");
		} else if (a == PR_SAVE) {
			WCHAR name[PR_NAMELEN + 1];
			int k = -2; /* a name box but no name in it: nothing (the row is greyed) */
			if (pr_typed[0]) { /* the typed name; an existing preset of that name is replaced */
				k = pr_by_name(pr_typed);
				lstrcpynW(name, k >= 0 ? pr_list[k].name : pr_typed, PR_NAMELEN + 1);
			} else if (!pr_name_ok) { /* no name box: "Preset <n>", the first n free */
				for (int i = pr_n + 1; i < 100; i++) {
					wsprintfW(name, L"Preset %d", i);
					if (pr_by_name(name) < 0)
						break;
				}
				k = -1;
			}
			if (k == -1 && pr_n < PR_MAX)
				k = pr_n++;
			if (k >= 0) {
				struct pr_preset *p = &pr_list[k];
				pr_read(setup, p, 1);
				lstrcpynW(p->name, name, PR_NAMELEN + 1);
				pr_write(p);
				int ns = 0;
				for (int i = 0; i < PR_N; i++)
					ns += p->has[i];
				logline("PRESET %d of %d saved: %d settings, %d boxes, Map Pool %s", k + 1, pr_n, ns, ml_count(p->chk_has), p->pool ? "on" : "off");
			}
		} else if (a == PR_DEL && pr_match >= 0) {
			int k = pr_match;
			if (pr_file[0])
				WritePrivateProfileStringW(pr_list[k].name, NULL, NULL, pr_file);
			for (int j = k; j + 1 < pr_n; j++)
				pr_list[j] = pr_list[j + 1];
			pr_n--;
			pr_match = -1;
			logline("PRESET %d deleted (%d left)", k + 1, pr_n);
		}
		pr_dirty = 1;
	}
	WCHAR t[PR_NAMELEN + 1];
	if (pr_name_ok && pr_name_read(pr_edit, t) && lstrcmpW(t, pr_typed))
		lstrcpynW(pr_typed, t, PR_NAMELEN + 1), pr_dirty = 1;
	pr_read(setup, &pr_now, 0);
	int m = -1;
	for (int k = 0; k < pr_n && m < 0; k++)
		if (pr_same(&pr_list[k], &pr_now))
			m = k;
	if (m != pr_match)
		pr_match = m, pr_dirty = 1;
	if (ml_open(pr_combo))
		return;
	if (pr_dirty) {
		pr_fill(pr_combo, pr_name_ok);
		pr_dirty = 0;
	} else if (ml_value(pr_combo) != PR_SUM)
		*(int *)(pr_combo + 0x568) = PR_SUM;
}

/* IRoN's control of that id in the setup window now (lobbyrow.c: where its help box goes) */
static unsigned char *pr_iron_ctl(int id)
{
	return id == ML_POOL_ID ? ml_pool : id == PR_COMBO_ID ? pr_combo : id == PR_LABEL_ID ? pr_label : 0;
}

/* at start-up, after ml_install */
static void pr_install(void)
{
	char p[MAX_PATH + 64];
	if (!pr_enabled) {
		logline("PRESETS off ([lobby] Presets=0)");
		return;
	}
	wsprintfA(p, "%sronfix\\presets.ini", dir);
	MultiByteToWideChar(CP_ACP, 0, p, -1, pr_file, MAX_PATH);
	pr_load();
	/* the lower panel's step (0x005B6A96, then its copy of the top at 0x005B6AA1), its branch (parent +0x2F04), the
	 * check box toggle (SetupWin vtable +0x31C) and EditBox's show and hide, each as in this build */
	unsigned char *at = LF_EX(0x005b6a96), **tslot = (unsigned char **)LF_EX(0x00b3ae60), **evt = (unsigned char **)LF_EX(0x00b2ef1c);
	int code_ok = pr_on && pr_xml_ok && ml_place && ml_relayout && ml_clear && bytes_are(at, "8b55a4660155c8660155ca8b45c889450c") &&
	              bytes_are(LF_EX(0x005b6a5c), "8d96042f0000") && bytes_are(LF_EX(0x005b6a93), "ff5220") && lf_seh_at(0x005c5920, 0x00a86d53) &&
	              *tslot == LF_EX(0x005c5920) && evt[0x18 / 4] == LF_EX(0x00530ae0) && evt[0x1c / 4] == LF_EX(0x00530b30);
	if (code_ok) {
		unsigned char code[11] = {0xE8, 0, 0, 0, 0, 0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00}; /* call pr_row_thunk; a 6-byte nop */
		*(int *)(code + 1) = (int)((unsigned char *)pr_row_thunk - (at + 5));
		if (write_code(at, code, 11)) {
			pr_rowpatch = 1;
			pr_toggle = (pr_toggle_fn)LF_EX(0x005c5920);
			pr_pick = (pr_pick_fn)lf_cmd_hook;
			pr_find = pr_find_real, pr_covers = pr_covers_real;
			pr_edit_vshow = evt[0x18 / 4], pr_edit_vhide = evt[0x1c / 4];
			pr_cmd = pr_cmd_real;
			pr_help_fn = pr_help;
		}
	}
	if (!pr_on)
		logline("PRESETS NOT possible: the lobby's click is not watched (unexpected code)");
	else if (!pr_xml_ok)
		logline("PRESETS NOT possible: setupwin.xml not as expected");
	else if (!pr_rowpatch)
		logline("PRESETS NOT possible: the layout's or the check boxes' code not as expected");
	else
		logline("PRESETS on ([lobby] Presets=1): a Preset dropdown and a name box after the lobby's lower options (host or a game "
		        "alone); %d preset%s in ronfix\\presets.ini", pr_n, pr_n == 1 ? "" : "s");
}
