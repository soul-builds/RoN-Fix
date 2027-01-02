/* Options: the game's own window (class OptionsWin, one object, 0xEBFD80) stays underneath and keeps every value; a click here is a click on its own control. Part of newfront.cpp.
 * The game has six pages and builds each when it is first opened (set_pane). Its Graphics page with 110 controls is three here: Graphics, Detail, Notices. At the right always: what the
 * thing under the mouse does. A field to search in all of it. Prototype: options() in tools/ui/menus/pages.js; the table of all options: front_optdata.h.
 * How a click asks the page, as the game's controls do it: Slider vtable +0x348(id, value) and +0x344(name, value) of the page, and it moves when either says yes (Slider::on_mouse_move 0x5411B0);
 * ComboBox::set_selected 0x527B60, CheckBox::on_left_click 0x52B4B0, ListBox2::set_selected 0x5342A0 ask by themselves; a button: the page's +0x2AC(name). */
#include "front_optdata.h"
enum { P_GAME, P_KEYS, P_MOUSE, P_GRAPHICS, P_SOUND, P_PLAYER, KEYS_ = 0x1CD };
enum { T_GAME, T_MOUSE, T_KEYS, T_GRAPHICS, T_DETAIL, T_NOTICES, T_SOUND, T_PLAYER, T_LOOK, TABS_ };
static const struct { const wchar_t *name; int pane; } OPT_TABS[TABS_] = {{L"Game", P_GAME}, {L"Mouse", P_MOUSE}, {L"Hotkeys", P_KEYS}, {L"Graphics", P_GRAPHICS}, {L"Detail", P_GRAPHICS}, {L"Notices", P_GRAPHICS}, {L"Sound", P_SOUND}, {L"Player", P_PLAYER}, {L"New look", P_GRAPHICS}};
static int opt_tab;
static wchar_t opt_seek[40];
static bool opt_types;      /* letters go into the search field */
static bool key_wait;       /* the next key is the new hotkey */
static float scroll_keys, keys_high;
static char opt_told[40];   /* what stands at the right, until the mouse is on something else */
static unsigned char *pane(int p) { return opt_win ? ptr(opt_win, 0xB1A0 + 4 * p) : 0; }
static void set_pane(int p) { if (opt_win && (num(opt_win, 0x518) != p || !pane(p))) ((void(__thiscall *)(void *, int))va(0x8293C0))(opt_win, p); }
static bool no_player() { return num(opt_win, 0x51C) != 0; } /* from a set-up screen or in a match the game locks this page */
static unsigned char *part(int p, const wchar_t *name, int id = -1) /* a control of a page */
{
	unsigned char *w = pane(p);
	const int n = w ? num(w, 0xA0) : 0;
	unsigned char **k = n ? (unsigned char **)ptr(w, 0xAC) : 0;
	wchar_t t[48];
	for (int i = 0; k && i < n; i++) if (k[i] && (id < 0 || num(k[i], 0xC) == id)) { text_of(k[i] + 0x10, t, 48); if (!wcscmp(t, name)) return k[i]; }
	return 0;
}
static const wchar_t *high_of(const Opt &o) { return o.id < 22 ? L"high" : L"high_onoff"; }
static int opt_value(const Opt &o) /* -1 = its page is not built yet, or it is not there */
{
	if (o.kind == O_ONE) { for (int i = 0; i < 6; i++) if (unsigned char *b = part(o.pane, o.name, i)) if (b[0x284] & 1) return i; return -1; }
	if (o.kind == O_LOW) { unsigned char *b = part(o.pane, high_of(o), o.id); return b ? b[0x284] & 1 : -1; }
	unsigned char *w = part(o.pane, o.name);
	return !w ? -1 : o.kind == O_SWITCH ? w[0x284] & 1 : o.kind == O_SLIDE ? num(w, 0x298) : num(w, 0x568);
}
static bool opt_can(const Opt &o) { unsigned char *w = o.kind == O_LOW ? part(o.pane, high_of(o), o.id) : part(o.pane, o.name); return w && !(num(w, 8) & 0x18); }
/* ---- what was there when the window opened: only for the marks and the question on the way out; nothing is written before "OK" but by the game */
static int first_[N_OF(OPTS)], first_key[KEYS_][2];
static bool learnt[6];
static int key_at(int i, int k) { return num(pane(P_KEYS), 0x4BC + 0x50 * i + 4 * k); }
static void learn_options()
{
	static bool open_;
	if (!opt_win) { if (open_) open_ = false, memset(learnt, 0, sizeof learnt), opt_seek[0] = 0, opt_types = key_wait = false, scroll_keys = 0, opt_told[0] = 0; return; }
	open_ = true;
	for (int p = 0; p < 6; p++) if (!learnt[p] && pane(p)) {
		learnt[p] = true;
		for (int i = 0; i < N_OF(OPTS); i++) if (OPTS[i].pane == p) first_[i] = opt_value(OPTS[i]);
		if (p == P_KEYS) for (int i = 0; i < KEYS_; i++) first_key[i][0] = key_at(i, 0), first_key[i][1] = key_at(i, 1);
	}
	if (!visit_tab && OPT_TABS[opt_tab].pane != num(opt_win, 0x518)) for (int i = 0; i < TABS_; i++) if (OPT_TABS[i].pane == num(opt_win, 0x518)) { opt_tab = i; break; }
}
static bool opt_changed(int i) { return learnt[(int)OPTS[i].pane] && opt_value(OPTS[i]) != first_[i]; }
static bool key_changed(int i) { return learnt[P_KEYS] && (key_at(i, 0) != first_key[i][0] || key_at(i, 1) != first_key[i][1]); }
static int opt_changes() { int n = 0; for (int i = 0; i < N_OF(OPTS); i++) n += opt_changed(i); if (learnt[P_KEYS]) for (int i = 0; i < KEYS_; i++) n += key_changed(i); return n; }
static int tab_of(const Opt &o) { if (o.pane != P_GRAPHICS) { for (int i = 0; i < TABS_; i++) if (OPT_TABS[i].pane == o.pane) return i; } return !wcsncmp(o.group, L"Notices", 7) ? T_NOTICES : o.kind == O_LOW ? T_DETAIL : T_GRAPHICS; }
/* ---- sliders: a loudness goes in steps of 5 %, the rest in the game's own */
static int steps_of(const Opt &o, int *at)
{
	unsigned char *w = part(o.pane, o.name);
	const int lo = w ? num(w, 0x29C) : 0, hi = w ? num(w, 0x2A0) : 1, v = w ? num(w, 0x298) : 0, all = hi - lo;
	if (all > 40) return *at = (int)((v - lo) * 20.f / all + .5f), 21;
	return *at = v - lo, all + 1;
}
static void slide_option(int i, int step)
{
	if (i < 0 || i >= N_OF(OPTS)) return;
	const Opt &o = OPTS[i];
	set_pane(o.pane);
	unsigned char *w = part(o.pane, o.name), *p = w ? ptr(w, 0x74) : 0;
	int at, n = steps_of(o, &at);
	if (!p || !opt_can(o) || step == at || step < 0 || step >= n) return;
	const int lo = num(w, 0x29C), hi = num(w, 0x2A0), v = n == 21 && hi - lo > 40 ? lo + (int)((hi - lo) * step / 20.f + .5f) : lo + step;
	const int a = (*(int(__thiscall **)(void *, int, int))(*(unsigned char **)p + 0x348))(p, num(w, 0xC), v), b = (*(int(__thiscall **)(void *, void *, int))(*(unsigned char **)p + 0x344))(p, w + 0x10, v);
	if (a || b) ((void(__thiscall *)(void *, int))va(0x541120))(w, v);
}
static const wchar_t *bare_row(const Opt &o, const wchar_t *t) { const wchar_t *k = !wcsncmp(o.name, L"ronfix_", 7) ? wcsstr(t, L": ") : 0; return k ? k + 2 : t; } /* IRoN's own lists say their name in every row, for the game's page has no words beside them */
static const wchar_t *opt_says(const Opt &o, int v, wchar_t *b, int max) /* a value in words */
{
	b[0] = 0;
	if (v < 0) return b;
	if (o.kind == O_LIST) { static Row q[40]; for (int i = 0, n = rows_in(part(o.pane, o.name), q, 40); i < n; i++) if (q[i].value == v) lstrcpynW(b, bare_row(o, q[i].text), max); return b; }
	if (o.kind == O_LOW) return lstrcpynW(b, o.id < 22 ? v ? L"High" : L"Low" : v ? L"On" : L"Off", max);
	if (o.kind == O_SWITCH) return lstrcpynW(b, v ? L"On" : L"Off", max);
	if (o.words) return lstrcpynW(b, v < (o.kind == O_ONE ? 6 : 8) ? o.words[v] : L"", max);
	unsigned char *w = part(o.pane, o.name);
	const int lo = w ? num(w, 0x29C) : 0, hi = w ? num(w, 0x2A0) : 0;
	if (hi - lo > 40) return swprintf(b, max, v <= lo ? L"Off" : L"%d %%", (int)((v - lo) * 100.f / (hi - lo) + .5f)), b;
	return lstrcpynW(b, v == lo && o.lo ? o.lo : v == hi && o.hi ? o.hi : L"", max), *b ? b : (swprintf(b, max, L"%d", v), b);
}
/* ---- clicks */
static void hit_box(unsigned char *b) { if (usable(b)) ((void(__thiscall *)(void *, int, int))va(0x52B4B0))(b, 0, 0); }
static void press_part(int p, const wchar_t *name) { set_pane(p); unsigned char *w = pane(p), *b = part(p, name); if (usable(b)) (*(void(__thiscall **)(void *, void *))(*(unsigned char **)w + 0x2AC))(w, b + 0x10); }
static void press_options(const wchar_t *name) { unsigned char *b = child(opt_win, name, 0); if (b) ((void(__thiscall *)(void *, void *))va(0x82A250))(opt_win, b + 0x10); }
static void (*own_set)(unsigned char *w, int v); /* for the test outside the game */
static void set_option(int i, int v)
{
	if (i < 0 || i >= N_OF(OPTS)) return;
	const Opt &o = OPTS[i];
	set_pane(o.pane);
	if (!opt_can(o) || opt_value(o) == v) return;
	if (o.kind == O_SWITCH) hit_box(part(o.pane, o.name));
	else if (o.kind == O_ONE) hit_box(part(o.pane, o.name, v));
	else if (o.kind == O_LOW) hit_box(part(o.pane, v ? high_of(o) : o.name, o.id));
	else if (o.kind == O_LIST && !wcsncmp(o.name, L"ronfix_", 7)) { static Row q[40]; unsigned char *w = part(o.pane, o.name); for (int i = 0, n = rows_in(w, q, 40); i < n; i++) if (q[i].value == v && !q[i].grey) { *(int *)(w + 0x568) = v; if (own_set) own_set(w, v); } } /* the game's page knows nothing of IRoN's own lists and would refuse; the core reads them at OK (uiscale.c, uis_opt_read) */
	else if (o.kind == O_LIST) ((void(__thiscall *)(void *, int))va(0x527B60))(part(o.pane, o.name), v);
}
static void find_options() /* what has not been built cannot be found: so all pages are, once */
{
	const int was = num(opt_win, 0x518);
	for (int p = 0; p < 6; p++) if (!pane(p) && !(p == P_PLAYER && no_player())) set_pane(p);
	set_pane(was), learn_options();
}
static unsigned char *key_edit() { unsigned char *p = pane(P_KEYS); return p ? ptr(p, 0x4B4) : 0; }
static int mods() { return (GetKeyState(VK_SHIFT) < 0 ? 0x10000 : 0) | (GetKeyState(VK_CONTROL) < 0 ? 0x20000 : 0) | (GetKeyState(VK_MENU) < 0 ? 0x40000 : 0); }
static bool take_key(UINT m, WPARAM w) /* the new hotkey: any key, the middle button, the wheel or a side button, as in the game's own field */
{
	unsigned char *e = key_edit();
	if (!key_wait || !e || pop) return false;
	if (m == WM_KEYDOWN || m == WM_SYSKEYDOWN) { if (w != VK_SHIFT && w != VK_CONTROL && w != VK_MENU) ((int(__thiscall *)(void *, int))va(0x830EC0))(e, (int)w | mods()), key_wait = false, dirty = true; return true; }
	if (m == WM_KEYUP || m == WM_SYSKEYUP || m == WM_CHAR || m == WM_SYSCHAR) return true;
	if (m == WM_MOUSEWHEEL) return ((void(__thiscall *)(void *, int, int, int))va(0x8311C0))(e, (short)HIWORD(w), 0, 0), key_wait = false, dirty = true;
	if (m == WM_MBUTTONUP) return ((void(__thiscall *)(void *, int, int))va(0x8310E0))(e, 0, 0), key_wait = false, dirty = true;
	if (m == WM_XBUTTONUP) return ((void(__thiscall *)(void *, int, int, int))va(0x831000))(e, HIWORD(w) - 1, 0, 0), key_wait = false, dirty = true;
	return m == WM_MBUTTONDOWN || m == WM_XBUTTONDOWN;
}
static void leave_options(bool ask) { if (ask && opt_changes()) overlay = 3, focus[0] = 0; else overlay = 0, press_options(L"cancel"), size_ask(-2); }
static void options_act(const char *w, int a, const char *id, const char *was)
{
	const bool wait_ = key_wait;
	int b = 0;
	key_wait = false;
	sscanf(id, "%*[^:]:%*d:%d", &b);
	if (!strcmp(w, "opt") && a >= 0 && a < TABS_) opt_seek[0] = 0, opt_types = false, opt_tab = a, set_pane(OPT_TABS[a].pane);
	else if (!strcmp(w, "flipo")) set_option(a, a >= 0 && a < N_OF(OPTS) && !opt_value(OPTS[a]));
	else if (!strcmp(w, "olist")) { if (strcmp(was, id)) open_at(id); }
	else if (!strcmp(w, "oset")) { if (a == 900) { set_pane(P_KEYS); if (unsigned char *c = part(P_KEYS, L"groups")) ((void(__thiscall *)(void *, int))va(0x527B60))(c, b), scroll_keys = 0; } else set_option(a, b); }
	else if (!strcmp(w, "ofind")) opt_types = true;
	else if (!strcmp(w, "sounds")) own_sounds = !own_sounds, keep(L"Sounds", own_sounds);
	else if (!strcmp(w, "ob")) { static const wchar_t *const N[] = {L"all_low", L"all_high", L"render_off", L"render_on"}; if (a >= 0 && a < 4) press_part(P_GRAPHICS, N[a]); }
	else if (!strcmp(w, "accept")) press_part(P_GRAPHICS, L"accept"); /* then the game asks in a box of its own whether to keep it, and goes back after 10 seconds without an answer (OptionsWinGraphics::change_resolution 0x82DAB0): popup_page shows both */
	else if (!strcmp(w, "hk")) { unsigned char *l = part(P_KEYS, L"key"), **e = l ? (unsigned char **)ptr(l, 0xBF8) : 0; for (int i = 0, n = e ? num(l, 0xBEC) : 0; i < n; i++) if (e[i] && num(e[i], 0) == a) { ((void(__thiscall *)(void *, void *))va(0x5342A0))(l, e[i]); break; } }
	else if (!strcmp(w, "presskey")) key_wait = !wait_, opt_types = false;
	else if (!strcmp(w, "assign")) press_part(P_KEYS, L"assign");
	else if (!strcmp(w, "unassign")) press_part(P_KEYS, L"remove");
	else if (!strcmp(w, "prof") || !strcmp(w, "nick")) { unsigned char *l = part(P_PLAYER, *w == 'p' ? L"profile" : L"name"), **e = l ? (unsigned char **)ptr(l, 0xBF8) : 0; if (e && a >= 0 && a < num(l, 0xBEC) && e[a]) ((void(__thiscall *)(void *, void *))va(0x5342A0))(l, e[a]); }
	else if (!strcmp(w, "pb")) { static const wchar_t *const N[] = {L"new", L"rename", L"delete", L"add_name", L"delete_name"}; if (a >= 0 && a < 5) press_part(P_PLAYER, N[a]); }
	else if (!strncmp(w, "lk", 2)) {
		if (!strcmp(w, "lk") && a >= 0 && a < LOOKS_) { if (a == LOOK_MENUS && opt_changes()) return leave_options(true); if (a == LOOK_MENUS && !visit) leave_options(false); look_set(a, !(look_ask(a) & 0xFF)); } /* with changes the page asks first what becomes of them */
		else if (!strcmp(w, "lkm")) look_set(LOOK_MATCH, a);
		else if (!strcmp(w, "lksize") && a >= 0 && a < sizes_here()) size_ask(SIZES[a]), dirty = true;
		else if (!strcmp(w, "lkall")) looks_all();
		else if (!strcmp(w, "lkback")) { if (opt_changes()) return leave_options(true); leave_options(false), looks_back(), go_classic(true); }
		if (unsigned char *l = opt_win && look_line >= 0 ? part(P_GRAPHICS, L"ronfix_graphics") : 0) { *(int *)(l + 0x568) = 1000 + look_line; for (int i = 0; i < N_OF(OPTS); i++) if (!wcscmp(OPTS[i].name, L"ronfix_graphics")) first_[i] = 1000 + look_line; } /* the list on the page Graphics says the same, and OK changes nothing back */
		if (unsigned char *l = opt_win && classic == false ? part(P_GRAPHICS, L"ronfix_uiscale") : 0) if (const int c = size_ask(-1) & 255) { /* the list of sizes, likewise */
			const int v = c == 1 ? 99 : c;
			*(int *)(l + 0x568) = v;
			for (int i = 0; i < N_OF(OPTS); i++) if (!wcscmp(OPTS[i].name, L"ronfix_uiscale")) first_[i] = v;
		}
		look_line = -1;
	}
	else if (!strcmp(w, "defaults")) press_options(L"reset");
	else if (!strcmp(w, "keepall")) overlay = 0, press_options(L"ok"), size_ask(-2);
	else if (!strcmp(w, "drop")) leave_options(false);
	else if (!strcmp(w, "stay")) overlay = 0;
	else if (!strcmp(w, "back")) leave_options(true);
}
/* ---- drawing */
static void told_now(const char *id) { if (over(id)) lstrcpynA(opt_told, id, 40); }
static void opt_row(int i, float x, float y, float w)
{
	const Opt &o = OPTS[i];
	const int v = opt_value(o);
	const bool can_ = opt_can(o), ch = opt_changed(i), sw = o.kind == O_SWITCH || (o.kind == O_LOW && o.id >= 22);
	const int st = ch ? BOLD : REG;
	const float lw = w * (o.kind == O_SLIDE ? .42f : .46f);
	char id[40];
	wchar_t b[80];
	sprintf(id, "hint:o%d", i), area(id, box(x - 6, y - 19, w + 12, 38)), told_now(id);
	if (ch) bar(x - 12, y);
	const unsigned c = can_ ? K->ink : K->off;
	if (sw) {
		sprintf(id, "flipo:%d", i);
		if (can_) touch(id, box(x - 6, y - 18, w + 12, 36)), told_now(id);
		F(o.caption, x, y, w - 34, c, st), tick_at(x + w - 22, y, v == 1, can_);
		return;
	}
	F(o.caption, x, y, lw - 10, c, st), opt_says(o, v, b, 80);
	if (o.kind == O_LOW) { static const wchar_t *const N[] = {L"Low", L"High"}; char k[40]; sprintf(id, "oset:%d", i), parts(id, x + w, y, fminf(150, w - lw), N, 2, v, can_); for (int q = 0; q < 2; q++) sprintf(k, "%s:%d", id, q), told_now(k); return; }
	if (o.kind == O_SLIDE) {
		int at, n = steps_of(o, &at);
		sprintf(id, "slide:o%d", i);
		if (!strcmp(held, id) && slide_at >= 0 && slide_at < n) at = slide_at;
		float vw = 0;
		if (o.words) for (int q = 0; q < n && q < 8; q++) vw = fmaxf(vw, width(o.words[q], BOLD)); else { wchar_t q[80]; vw = fmaxf(width(b, BOLD), width(n == 21 ? L"100 %" : L"10", BOLD)); if (o.lo && n != 21) vw = fmaxf(vw, fmaxf(width(lstrcpynW(q, o.lo, 80), BOLD), width(o.hi, BOLD))); }
		vw += 14, slider(id, x + lw, y, fmaxf(60, w - lw - vw), at, n, can_), TR(b, x + w, y, c, BOLD), told_now(id);
		return;
	}
	sprintf(id, "olist:%d", i);
	if (can_) field(id, b, x + lw, y, w - lw, st), told_now(id); else F(b, x + lw, y, w - lw, K->soft, st);
}
static float opt_block(const wchar_t *group, const wchar_t *name, float x, float y, float w) /* returns where the next one may begin */
{
	int n = 0;
	head(x, x + w, y, name);
	for (int i = 0; i < N_OF(OPTS); i++) if (!wcscmp(OPTS[i].group, group)) opt_row(i, x, y + 52 + 40 * n++, w);
	return y + 52 + 40 * n + 28;
}
static const wchar_t *bare(wchar_t *t) { wchar_t *s = t; while (*s == '{' || *s == '[' || *s == ' ') s++; for (size_t n = wcslen(s); n && (s[n - 1] == '}' || s[n - 1] == ']' || s[n - 1] == ' '); ) s[--n] = 0; return s; }
static bool has_words(const wchar_t *in_, const wchar_t *seek_) /* every word of the search, in any order */
{
	static wchar_t a[1400], b[40];
	lstrcpynW(a, in_, 1400), wcscpy(b, seek_), _wcslwr(a), _wcslwr(b);
	for (wchar_t *p = b; *p; ) { while (*p == ' ') p++; wchar_t *q = p; while (*q && *q != ' ') q++; const bool more = *q; *q = 0; if (*p && !wcsstr(a, p)) return false; p = more ? q + 1 : q; }
	return true;
}
static void keys_tab(float x0, float x1)
{
	const float ex = NARROW ? x0 + (x1 - x0) * .56f : C0, tx = NARROW ? ex - 40 : x1, w = tx - x0, ew = C1 - ex, kx = x0 + w * .68f;
	unsigned char *l = part(P_KEYS, L"key"), **e = l ? (unsigned char **)ptr(l, 0xBF8) : 0, *on = l ? ptr(l, 0x278) : 0, *edit = key_edit(), *used = part(P_KEYS, L"assigned");
	static short show_[KEYS_ + 1];
	wchar_t b[200], c[120], now_[80] = L"";
	char id[40];
	int n = 0;
	for (int i = 0, k = e ? num(l, 0xBEC) : 0; i < k && n < KEYS_; i++) if (e[i]) { text_of(e[i] + 8, b, 100), text_of(e[i] + 0x1C, c, 60), wcscat(wcscat(b, L" "), c); if (!*opt_seek || has_words(b, opt_seek)) show_[n++] = (short)i; }
	/* the group */
	static Row q[40];
	unsigned char *gr = part(P_KEYS, L"groups");
	b[0] = 0;
	for (int i = 0, k = rows_in(gr, q, 40), v = gr ? num(gr, 0x568) : -1; i < k; i++) if (q[i].value == v) lstrcpynW(b, q[i].text, 80);
	const float gw = fminf(width(b, BOLD) + 30, w * .5f);
	swprintf(c, 20, L"%d", n), head(x0, tx, TOP, L"Commands", c), field("olist:900", b, tx - gw, TOP, gw, BOLD), told_now("olist:900");
	T(L"Command", x0, ROW(0), K->dim), T(L"Key", kx, ROW(0), K->dim);
	const float top = ROW(1) - 20, end = top + 12 * 40;
	keys_high = fmaxf(0, (n - 12) * 40.f), scroll_keys = fminf(roundf(scroll_keys / 40) * 40, keys_high);
	area("keys", {x0, top, tx, end});
	for (int k = (int)(scroll_keys / 40), i = 0; k < n && i < 12; k++, i++) {
		unsigned char *r = e[show_[k]];
		const int at = num(r, 0);
		const float y = ROW(1.f + i);
		const int st = r == on ? BOLD : REG;
		if (r == on) chosen_at(x0 - 12, y - 18, w + 24, 36);
		sprintf(id, "hk:%d", at), touch(id, box(x0 - 12, y - 18, w + 24, 36));
		if (at >= 0 && at < KEYS_ && key_changed(at)) bar(x0 - 12, y);
		text_of(r + 8, b, 100), text_of(r + 0x1C, c, 60), T(cut(bare(b), w * .66f, st), x0, y, K->ink, st);
		const wchar_t *kk = at >= 0 && at < KEYS_ && !key_at(at, 0) && !key_at(at, 1) && num(r, 0) >= 0 && !iswalnum(bare(c)[0]) ? L"none" : bare(c);
		T(cut(kk, w * .31f, st), kx, y, K->ink, st);
	}
	if (!n) T(*opt_seek ? L"No command of this group has this word." : L"No command here.", x0, ROW(1), K->dim);
	if (keys_high > 0) bar_at(tx + (NARROW ? 18 : 8), top, end, scroll_keys, n * 40.f);
	/* the chosen command and its key */
	head(ex, C1, TOP, L"Key");
	const int cur = on ? num(on, 0) : -1;
	if (cur < 0 || cur >= KEYS_ || !edit) { TB(L"Click a command to see or change its key.", ex, ROW(0), ew, K->dim); return; }
	text_of(on + 8, b, 100), text_of(on + 0x1C, c, 60), text_of(edit + 0x284, now_, 80);
	T(cut(bare(b), ew, BOLD, 22), ex, ROW(0), K->head, BOLD, 22);
	const bool none = !key_at(cur, 0) && !key_at(cur, 1) && !iswalnum(bare(c)[0]);
	T(L"Key now", ex, ROW(1.5f), K->ink), TR(none ? L"none" : bare(c), C1, ROW(1.5f), K->ink, BOLD);
	const Rect r = box(ex, ROW(3) - 26, ew, 52);
	fill(r, K->box, 4), edge(r, key_wait ? K->acc : lit("presskey") ? K->arrow : K->edge, 4, key_wait ? 2.4f : 1.4f), area("presskey", r), told_now("presskey");
	TC(key_wait ? L"Press the new key" : *now_ ? cut(now_, ew - 20, BOLD) : L"Click here, then press a key", ex, ROW(3), ew, key_wait || *now_ ? K->ink : K->dim, key_wait || *now_ ? BOLD : REG);
	/* who has this key: the game's own list */
	unsigned char **u = used ? (unsigned char **)ptr(used, 0xBF8) : 0;
	const bool has = edit && (num(edit, 0x300) || num(edit, 0x304));
	int others_ = 0;
	b[0] = 0;
	for (int i = 0, k = u ? num(used, 0xBEC) : 0; i < k; i++) if (u[i] && num(u[i], 0) != cur) { wchar_t t[100]; text_of(u[i] + 8, t, 60); if (others_++ < 3) wcscat(wcscat(b, *b ? L", " : L""), bare(t)); }
	if (has && !key_wait) {
		static wchar_t s[300];
		if (others_ > 3) swprintf(s, 300, L"Used already by %ls and %d more.", b, others_ - 3); else swprintf(s, 300, L"Used already by %ls.", b);
		if (others_) TB(s, ex, ROW(4) + 16, ew, K->ink, BOLD, 18, 26, 4); else done_at(ex, ROW(4) + 16), TB(L"No other command has this key.", ex + 30, ROW(4) + 16, ew - 30, K->ink);
	}
	const float bw = (ew - 16) / 2;
	const bool same = has && num(edit, 0x300) == key_at(cur, 0) && num(edit, 0x304) == key_at(cur, 1);
	button("assign", L"Assign", box(ex, ROW(7), bw, 44), has && !same), button("unassign", L"Remove", box(ex + bw + 16, ROW(7), bw, 44), !none), told_now("assign"), told_now("unassign");
	TB(L"A key may be held with Shift, Ctrl or Alt. The middle mouse button, the wheel and the side buttons work, too.", ex, ROW(9), ew, K->dim, REG, 18, 26);
}
static void player_tab(float x0, float x1)
{
	const float cw = fminf(460, (x1 - x0 - 40) / 2);
	static const struct { const wchar_t *list, *name; const char *id; int from, to; } L_[] = {{L"profile", L"Profiles", "prof", 0, 3}, {L"name", L"Names", "nick", 3, 5}};
	static const wchar_t *const B[] = {L"New", L"Rename", L"Delete", L"Add Name", L"Delete Name"}, *const N[] = {L"new", L"rename", L"delete", L"add_name", L"delete_name"};
	wchar_t b[120];
	char id[40];
	for (int s = 0; s < 2; s++) {
		const float x = x0 + s * (cw + 40);
		unsigned char *l = part(P_PLAYER, L_[s].list), **e = l ? (unsigned char **)ptr(l, 0xBF8) : 0, *on = l ? ptr(l, 0x278) : 0;
		const int n = e ? num(l, 0xBEC) : 0;
		swprintf(b, 20, L"%d", n), head(x, x + cw, TOP, L_[s].name, b);
		for (int i = 0; i < n && i < 9; i++) if (e[i]) {
			const float y = ROW((float)i);
			if (e[i] == on) chosen_at(x - 12, y - 18, cw + 24, 36);
			sprintf(id, "%s:%d", L_[s].id, i), touch(id, box(x - 12, y - 18, cw + 24, 36)), told_now(id), text_of(e[i] + 8, b, 100), T(cut(bare(b), cw - 8, e[i] == on ? BOLD : REG), x, y, K->ink, e[i] == on ? BOLD : REG);
		}
		float bx = x;
		for (int k = L_[s].from; k < L_[s].to; k++) { const float w = width(B[k], BOLD) + 30; sprintf(id, "pb:%d", k), button(id, B[k], box(bx, ROW(9), w, 38), usable(part(P_PLAYER, N[k]))), told_now(id), bx += w + 10; }
	}
	head(x0, x0 + cw, ROW(12) - 12, L"Language");
	for (int i = 0; i < N_OF(OPTS); i++) if (OPTS[i].pane == P_PLAYER && !wcscmp(OPTS[i].name, L"language")) opt_row(i, x0, ROW(13), cw);
	T(L"From the next start of the game on.", x0, ROW(14), K->dim);
}
static void look_tab(float x0, float x1) /* one line for each part of the new look, then all of it and none of it */
{
	static const wchar_t *const N[] = {L"Original", L"Faithful", L"Glass"};
	const int kinds = 2 + GLASS_LOOK;
	const int sizes = sizes_here(), size = size_ask(-1) & 255;
	const bool sized = sizes && look_ask(LOOK_MATCH) & 0xFF;
	const float w = fminf(x1 - x0, 700), R = x0 + w;
	wchar_t b[80];
	char id[40];
	int of, on = looks_on(&of);
	swprintf(b, 60, L"%d of %d on", on, of), head(x0, R, TOP, L"New look (beta)", b);
	for (int p = 0; p < LOOKS_; p++) {
		const int s = look_ask(p);
		const bool can_ = (s & LOOK_HERE) != 0;
		const float y = ROW(1.25f * (p + (p > LOOK_MATCH)));
		if (p != LOOK_MATCH) { sprintf(id, "lk:%d", p); if (can_) touch(id, box(x0 - 6, y - 18, w + 12, 36)); else area(id, box(x0 - 6, y - 18, w + 12, 36)); told_now(id); }
		else area("hint:lk1", box(x0 - 6, y - 19, w + 12, 38)), told_now("hint:lk1");
		T(LOOKS[p].name, x0, y, can_ ? K->ink : K->off);
		if (*look_says(p, s, b, 80)) TR(b, R - (p == LOOK_MATCH ? 20 + 103 * kinds : 44), y, K->dim);
		if (p == LOOK_MATCH) { parts("lkm", R, y, 103.f * kinds, N, kinds, s & 0xFF, can_); for (int q = 0; q < kinds; q++) sprintf(id, "lkm:%d", q), told_now(id); }
		else tick_at(R - 22, y, (s & 0xFF) != 0, can_);
	}
	const float ys = ROW(2.5f);
	int at = 0;
	for (int q = 0; q < sizes; q++) if (SIZES[q] == size) at = q;
	area("hint:lks", box(x0 - 6, ys - 19, w + 12, 38)), told_now("hint:lks"), T(L"Its size", x0 + 24, ys, sized ? K->ink : K->off);
	if (sizes) { parts("lksize", R, ys, 98.0f * sizes, SIZE_NAMES, sizes, at, sized); for (int q = 0; q < sizes; q++) sprintf(id, "lksize:%d", q), told_now(id); }
	else TR(L"this screen has room for the original size", R, ys, K->dim);
	const float y = ROW(8.0f), g_ = 16, bw = (w - g_) / 2;
	button("lkall", L"Turn everything on", box(x0, y - 24, bw, 48), on < of), button("lkback", L"Back to the original look", box(x0 + bw + g_, y - 24, bw, 48)), told_now("lkall"), told_now("lkback");
	TB(L"All of this counts at once, the size when you leave the options. Players with and without it play together as always.", x0, ROW(9.35f), w, K->dim, REG, 18, 26);
}
static const Told2 *told_button(int p, const wchar_t *name) { for (const Told2 &t : OPT_BUTTONS) if (t.pane == p && !wcscmp(t.name, name)) return &t; return 0; }
static bool opt_words(const char *id, wchar_t *head_, int max, const wchar_t **does, int *opt) /* what a control is and does; for the column at the right and for the card on narrow screens */
{
	char w[20] = "";
	int a = 0;
	*does = 0, *opt = -1, head_[0] = 0;
	if (!strncmp(id, "hint:o", 6)) a = atoi(id + 6), strcpy(w, "o"); else if (!strncmp(id, "slide:o", 7)) a = atoi(id + 7), strcpy(w, "o"); else sscanf(id, "%19[^:]:%d", w, &a);
	if (!strcmp(w, "o") || !strcmp(w, "flipo") || (!strcmp(w, "olist") && a < 900) || (!strcmp(w, "oset") && a < 900)) { if (a < 0 || a >= N_OF(OPTS)) return false; lstrcpynW(head_, OPTS[a].caption, max), *does = OPTS[a].does, *opt = a; return true; }
	if ((!strcmp(w, "lk") || !strcmp(w, "lkm")) && a >= 0 && a < LOOKS_) return *w && w[2] ? a = LOOK_MATCH : 0, lstrcpynW(head_, LOOKS[a].name, max), *does = LOOKS[a].does, true;
	if (!strcmp(id, "hint:lk1")) return lstrcpynW(head_, LOOKS[LOOK_MATCH].name, max), *does = LOOKS[LOOK_MATCH].does, true;
	if (!strcmp(w, "lksize") || !strcmp(id, "hint:lks")) return lstrcpynW(head_, L"Size of the battle screen", max), *does = L"For the new battle screen, and the game's own menus with it; the original look keeps its size. Every button keeps its place beside the others. It counts when you leave the options; in a match the game menu (F10) has this choice, too.", true;
	if (!strcmp(w, "lkall")) return lstrcpynW(head_, L"Turn everything on", max), *does = L"All parts this PC can have; the battle screen in its faithful form. Each can be turned off again by itself.", true;
	if (!strcmp(w, "lkback")) return lstrcpynW(head_, L"Back to the original look", max), *does = L"Everything as the game has it: menus, battle screen, ground, buildings and units. New look (beta) in the game's main menu leads back here.", true;
	if (!strcmp(w, "opt") && a == T_LOOK) return lstrcpynW(head_, L"New look (beta)", max), *does = L"The parts of IRoN's new look, each with its own switch, all of them at once, and the way back.", true;
	const Told2 *t = 0;
	if (!strcmp(w, "sounds")) return lstrcpynW(head_, L"New sounds (IRoN)", max), *does = L"IRoN's own sounds for the buttons and signals of the menus. The match keeps the game's. It counts at once.", true;
	static const wchar_t *const G[] = {L"all_low", L"all_high", L"render_off", L"render_on"}, *const P[] = {L"new", L"rename", L"delete", L"add_name", L"delete_name"};
	if (!strcmp(w, "ob") && a >= 0 && a < 4) t = told_button(P_GRAPHICS, G[a]);
	else if (!strcmp(w, "pb") && a >= 0 && a < 5) t = told_button(P_PLAYER, P[a]);
	else if (!strcmp(w, "opt") && a >= 0 && a < TABS_) { t = told_button(OPT_TABS[a].pane, L"tab"); if (a == T_DETAIL || a == T_NOTICES) { lstrcpynW(head_, OPT_TABS[a].name, max), *does = a == T_DETAIL ? L"Which parts of the picture are drawn in full and which in a simpler way. Low is faster." : L"What the game tells you during a match."; return true; } }
	else if (!strcmp(w, "olist")) t = told_button(P_KEYS, L"groups"); else if (!strcmp(w, "presskey")) t = told_button(P_KEYS, L"edit"); else if (!strcmp(w, "assign")) t = told_button(P_KEYS, L"assign"); else if (!strcmp(w, "unassign")) t = told_button(P_KEYS, L"remove");
	else if (!strcmp(w, "hk")) t = told_button(P_KEYS, L"key"); else if (!strcmp(w, "prof")) t = told_button(P_PLAYER, L"profile"); else if (!strcmp(w, "nick")) t = told_button(P_PLAYER, L"name"); else if (!strcmp(w, "accept")) t = told_button(P_GRAPHICS, L"accept");
	else if (!strcmp(w, "defaults")) t = told_button(OPT_TABS[opt_tab].pane, L"reset"); else if (!strcmp(w, "keepall")) t = told_button(OPT_TABS[opt_tab].pane, L"ok"); else if (!strcmp(w, "drop")) t = told_button(OPT_TABS[opt_tab].pane, L"cancel");
	if (!t) return false;
	return lstrcpynW(head_, t->caption, max), *does = t->does, true;
}
static void options_page()
{
	wchar_t b[200];
	char id[40];
	ground(L"desolation"), ground_draw();
	const int n = opt_changes(), p = OPT_TABS[opt_tab].pane;
	const float x = title(L"Options"), gi = 40, g2 = GAP(), x0 = A0 + (NARROW ? 176 : 232), x1 = NARROW ? C1 : C0 - g2, w = x1 - x0, tw = x0 - A0 - g2 + 24;
	if (n) swprintf(b, 200, n == 1 ? L"One change, not kept yet" : L"%d changes, not kept yet", n), T(b, x, 57, K->acc, BOLD);
	const float fw = NARROW ? 232 : 272;
	typed("ofind", opt_seek, opt_tab == T_KEYS ? L"Find a command or a key" : L"Find an option", box(E1 - fw, 37, fw, 40), opt_types && !*open_id && !overlay && !pop);
	/* what is found: options of all pages; on the page of the hotkeys the list of commands answers */
	static int hits[N_OF(OPTS)];
	int nh = 0;
	const bool found = *opt_seek && opt_tab != T_KEYS;
	if (found) for (int i = 0; i < N_OF(OPTS); i++) { static wchar_t s[1300]; if (!pane(OPTS[i].pane)) continue; swprintf(s, 1300, L"%ls %ls %ls %ls", OPTS[i].caption, OPTS[i].group, OPTS[i].does, OPT_TABS[tab_of(OPTS[i])].name); if (has_words(s, opt_seek)) hits[nh++] = i; }
	/* the pages */
	for (int i = 0; i < TABS_; i++) {
		const float y = TOP + 44.f * i;
		const bool on = i == opt_tab && !found, off = i == T_PLAYER && no_player(), sub = i == T_DETAIL || i == T_NOTICES;
		bool ch = i == T_KEYS && learnt[P_KEYS];
		if (ch) { ch = false; for (int k = 0; k < KEYS_ && !ch; k++) ch = key_changed(k); }
		for (int k = 0; k < N_OF(OPTS) && !ch; k++) ch = tab_of(OPTS[k]) == i && opt_changed(k);
		if (on) chosen_at(A0 - 12, y - 20, tw, 40);
		sprintf(id, "opt:%d", i);
		if (!off) touch(id, box(A0 - 12, y - 20, tw, 40)), told_now(id);
		T(OPT_TABS[i].name, A0 + (sub ? 20 : 0), y, off ? K->off : on ? K->head : K->soft, on ? BOLD : REG, sub ? 18.f : 21.f);
		if (ch) bar(A0 - 12, y);
	}
	float end = ROW(12) + 28;
	if (found) {
		const float cw = (w - gi) / 2;
		swprintf(b, 60, nh == 1 ? L"%d option" : L"%d options", nh), head(x0, x1, TOP, L"Found", b);
		for (int i = 0; i < nh && i < 26; i++) opt_row(hits[i], x0 + i / 13 * (cw + gi), ROW((float)(i % 13)), cw);
		if (!nh) T(L"No option has this word.", x0, ROW(0), K->dim);
	}
	else if (!pane(p)) T(L"This page is not open yet.", x0, ROW(0), K->dim);
	else if (opt_tab == T_KEYS) keys_tab(x0, x1);
	else if (opt_tab == T_PLAYER) player_tab(x0, x1), end = ROW(14) + 28;
	else if (opt_tab == T_LOOK) look_tab(x0, x1);
	else if (opt_tab == T_DETAIL) {
		const float cw = (w - 2 * gi) / 3, y = ROW(7) + 24;
		int low = 0, k = 0, m = 0;
		for (int i = 0; i < N_OF(OPTS); i++) if (OPTS[i].kind == O_LOW && OPTS[i].id < 22) low += !opt_value(OPTS[i]);
		swprintf(b, 60, L"%d of 21 low", low), head(x0, x1, TOP, L"Detail", low ? b : L"everything high");
		auto pair = [&](float yy, const char *a, const wchar_t *s, const char *c, const wchar_t *t) { const float u = width(t, BOLD); link(c, t, x1 - u, yy), link(a, s, x1 - u - 28 - width(s, BOLD), yy), told_now(a), told_now(c); };
		pair(TOP, "ob:0", L"All low", "ob:1", L"All high"), head(x0, x1, y, L"Effects"), pair(y, "ob:2", L"All off", "ob:3", L"All on");
		for (int i = 0; i < N_OF(OPTS); i++) if (OPTS[i].kind == O_LOW) { if (OPTS[i].id < 22) opt_row(i, x0 + k / 7 * (cw + gi), ROW((float)(k % 7)), cw), k++; else opt_row(i, x0 + m++ * (cw + gi), y + 52, cw); }
	}
	else {
		static const struct { int tab, col; const wchar_t *group, *name; } B[] = {{T_GAME, 0, L"New matches", L"New matches"}, {T_GAME, 0, L"On the screen", L"On the screen"}, {T_GAME, 1, L"Citizens and units", L"Citizens and units"}, {T_GAME, 1, L"Messages", L"Messages"}, {T_MOUSE, 0, L"Mouse", L"Mouse"},
			{T_GRAPHICS, 0, L"Picture", L"Picture"}, {T_GRAPHICS, 1, L"Sizes", L"Sizes"}, {T_SOUND, 0, L"Sound", L"Sound"}, {T_NOTICES, 0, L"Notices: Cities", L"Cities"}, {T_NOTICES, 1, L"Notices: Ages and research", L"Ages and research"}, {T_NOTICES, 2, L"Notices: War", L"War"}, {T_NOTICES, 2, L"Notices: The match", L"The match"}};
		const int cols = opt_tab == T_NOTICES ? 3 : opt_tab == T_GAME || opt_tab == T_GRAPHICS ? 2 : 1;
		const float cw = cols == 1 ? fminf(w, 620) : (w - gi * (cols - 1)) / cols;
		float y[3] = {TOP, TOP, TOP};
		for (const auto &q : B) if (q.tab == opt_tab) {
			const float X = x0 + q.col * (cw + gi);
			y[q.col] = opt_block(q.group, q.name, X, y[q.col], cw);
			if (opt_tab == T_GRAPHICS && !q.col) { const float bw = width(L"Change to Resolution", BOLD) + 36; button("accept", L"Change to Resolution", box(X + cw - bw, y[0] - 34, bw, 38), usable(part(P_GRAPHICS, L"accept"))), told_now("accept"), y[0] += 40; }
			end = fmaxf(end, y[q.col] - 28);
		}
		if (opt_tab == T_SOUND) { const float Y = y[0] - 28 + 20; touch("sounds", box(x0 - 6, Y - 18, cw + 12, 36)), told_now("sounds"), F(L"New sounds (IRoN)", x0, Y, cw - 34, K->ink), tick_at(x0 + cw - 22, Y, own_sounds, true), end = fmaxf(end, Y + 20); }
	}
	/* the right column: what it does */
	const bool side = !NARROW && opt_tab != T_KEYS;
	if (side || (found && !NARROW)) {
		head(C0, C1, TOP, L"What it does");
		const wchar_t *does;
		wchar_t h[120], v[80];
		int o;
		const float cw = C1 - C0;
		float y = ROW(0);
		if (*opt_told && opt_words(opt_told, h, 120, &does, &o)) {
			T(cut(h, cw, BOLD, 22), C0, y, K->head, BOLD, 22), y = TB(does, C0, y + 38, cw, K->ink, REG, 18, 27, 8) + 12;
			if (o >= 0) { const Opt &q = OPTS[o]; if (pane(q.pane)) { T(L"Now", C0, y, K->dim), FR(opt_says(q, opt_value(q), v, 80), C1, y, cw - 60, K->ink, BOLD), y += 32; if (opt_changed(o)) T(L"Before", C0, y, K->dim), FR(opt_says(q, first_[o], v, 80), C1, y, cw - 70, K->ink); } if (found) y += 32, T(L"Page", C0, y, K->dim), TR(OPT_TABS[tab_of(q)].name, C1, y, K->ink); }
		} else TB(opt_tab == T_LOOK ? L"Rest the mouse on a line: here you read what it does." : L"Rest the mouse on an option: here you read what it does. Changes count when you click OK.", C0, y, cw, K->dim);
	}
	sheet(A0, x0 - g2, end), sheet(x0, x1, end);
	if (!NARROW) sheet(C0, C1, end);
	const float bw = NARROW ? 190 : 220, rw = width(L"Reset Defaults", BOLD) + 44;
	main_button("keepall", L"OK", box(E1 - bw, FOOT - 64, bw, 64)), button("drop", L"Cancel", box(E1 - bw - 166, FOOT - 64, 150, 64)), button("defaults", L"Reset Defaults", box(E1 - bw - 182 - rw, FOOT - 64, rw, 64), opt_tab != T_LOOK), told_now("keepall"), told_now("drop"), told_now("defaults");
	sheet(E1 - bw - 182 - rw, E1, FOOT, FOOT - 70);
}
/* ---- the lists that open here, the keys */
static void options_items(int a)
{
	char id[40];
	static Row q[60];
	unsigned char *w = a == 900 ? part(P_KEYS, L"groups") : 0;
	if (a != 900 && (a < 0 || a >= N_OF(OPTS))) return;
	if (a != 900 && OPTS[a].kind == O_ONE) { for (int i = 0; i < 6; i++) if (part(OPTS[a].pane, OPTS[a].name, i)) sprintf(id, "oset:%d:%d", a, i), strcpy(item(OPTS[a].words[i], opt_value(OPTS[a]) == i)->id, id); return; }
	if (!w) w = part(OPTS[a].pane, OPTS[a].name);
	const int v = w ? num(w, 0x568) : -1;
	for (int i = 0, n = rows_in(w, q, 60); i < n; i++) if (!q[i].grey) sprintf(id, "oset:%d:%d", a, q[i].value), strcpy(item(a == 900 ? q[i].text : bare_row(OPTS[a], q[i].text), q[i].value == v)->id, id);
}
static void step_key(int d) /* the arrows go through the list of commands */
{
	unsigned char *l = part(P_KEYS, L"key"), **e = l ? (unsigned char **)ptr(l, 0xBF8) : 0, *on = l ? ptr(l, 0x278) : 0;
	const int n = e ? num(l, 0xBEC) : 0;
	int at = -1;
	for (int i = 0; i < n; i++) if (e[i] == on) at = i;
	wchar_t b[200], c[60];
	for (int i = at < 0 ? 0 : at + d; i >= 0 && i < n; i += d) { if (!e[i]) continue; text_of(e[i] + 8, b, 100), text_of(e[i] + 0x1C, c, 60), wcscat(wcscat(b, L" "), c); if (*opt_seek && !has_words(b, opt_seek)) continue; ((void(__thiscall *)(void *, void *))va(0x5342A0))(l, e[i]); int row = 0; for (int k = 0; k < i; k++) if (e[k]) { text_of(e[k] + 8, b, 100), text_of(e[k] + 0x1C, c, 60), wcscat(wcscat(b, L" "), c); row += !*opt_seek || has_words(b, opt_seek); } const float y = row * 40.f; if (y < scroll_keys) scroll_keys = y; else if (y + 40 > scroll_keys + 480) scroll_keys = y - 440; return; }
}
static bool options_key(WPARAM w)
{
	if (*open_id) return false;
	if (w == VK_ESCAPE) { if (*focus) focus[0] = 0; else if (overlay) overlay = 0; else if (*opt_seek) opt_seek[0] = 0; else if (opt_types) opt_types = false; else leave_options(true); return true; }
	if (overlay) { if (w == VK_RETURN && !*focus) return options_act("keepall", 0, "", ""), true; return false; }
	if ((w == VK_UP || w == VK_DOWN) && !*focus && opt_tab == T_KEYS) return step_key(w == VK_UP ? -1 : 1), true;
	return w == VK_RETURN && !*focus; /* never closes the page by itself: the game's own would, and take an unfinished word with it */
}
static void options_char(WPARAM w)
{
	if (overlay || *open_id || !opt_types || (*focus && w <= 32)) return;
	const int n = (int)wcslen(opt_seek);
	focus[0] = 0;
	if (w == 8 && n) opt_seek[n - 1] = 0; else if (w >= 32 && w != 127 && n < N_OF(opt_seek) - 1 && !(w == 32 && !n)) { opt_seek[n] = (wchar_t)w, opt_seek[n + 1] = 0; if (!n && opt_tab != T_KEYS) find_options(); }
	scroll_keys = 0;
}
static unsigned options_state()
{
	unsigned s = 41 + (unsigned)opt_win;
	learn_options();
	s = s * 31 + num(opt_win, 0x518) + 8 * no_player();
	if (opt_tab == T_LOOK) for (int p = 0; p < LOOKS_; p++) s = s * 31 + look_ask(p);
	for (int p = 0; p < 6; p++) {
		unsigned char *w = pane(p);
		const int n = w ? num(w, 0xA0) : 0;
		unsigned char **k = n ? (unsigned char **)ptr(w, 0xAC) : 0;
		for (int i = 0; k && i < n; i++) if (unsigned char *c = k[i]) {
			unsigned char *kind = *(unsigned char **)c;
			s = s * 31 + (num(c, 8) & 0x19);
			if (kind == va(0xB22A90)) s = s * 31 + (c[0x284] & 1); else if (kind == va(0xB2258C)) s = s * 31 + num(c, 0x568); else if (kind == va(0xB60C14)) s = s * 31 + num(c, 0x278) + num(c, 0xBEC); else if (kind == va(0xB52FFC)) s = s * 31 + num(c, 0x300) + num(c, 0x304);
			else if (kind == va(0xB52210)) s = s * 31 + num(c, 0x298);
		}
	}
	if (pane(P_KEYS)) for (int i = 0; i < KEYS_; i++) s = s * 31 + key_at(i, 0) + key_at(i, 1);
	s = s * 2 + own_sounds;
	return s * 31 + (unsigned)pop + pop_sig();
}
