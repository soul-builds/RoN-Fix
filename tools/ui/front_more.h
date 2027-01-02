/* The three pages behind "More" in the main menu: Workshop (the installed mods, class WorkshopWin with its PaneModManager), Skill Test (class SkillTestWin) and About (class AboutBox).
 * Each is the game's modal window while it is up; its own lists and buttons take what is clicked here. Publishing, downloads and the credits are windows of their own and stay the game's. */
static bool tests_known; /* read once each time the page opens: a finished exercise changes the results */
static int more_at, more_first; /* the chosen test; the first row that is shown */
static float scroll_more, more_high, scroll_inside, inside_high;
static unsigned char *more_kid(const wchar_t *n) { return kid(more_win, n, false); }
static void more_press(const wchar_t *n) /* by the button's name, or for the skill test by the button itself */
{
	unsigned char *b = more_kid(n), *up = more_kind == M_MODS && wcscmp(n, L"btn-back") ? more_kid(L"panemodmanager") : more_win;
	if (!up || !usable(b)) return;
	unsigned char **v = *(unsigned char ***)up;
	more_kind == M_TESTS ? ((void(__thiscall *)(void *, void *))v[0x2A8 / 4])(up, b) : ((void(__thiscall *)(void *, void *))v[0x2AC / 4])(up, b + 0x10);
}
static const wchar_t *more_words(const wchar_t *n, const wchar_t *none) /* what the game writes on that button */
{
	static wchar_t t[8][60];
	static int k;
	wchar_t *o = t[k++ & 7];
	const unsigned char *b = more_kid(n);
	if (b) text_of(b + 0x2C4, o, 60); else o[0] = 0;
	return *o ? o : none;
}
static void more_rows(int n, int *fit, float *top, float *end) /* the left list: how much of it is seen */
{
	*fit = file_rows(), *top = ROW(1) - 20, *end = *top + *fit * 40;
	more_high = fmaxf(0, (n - *fit) * 40.f), scroll_more = fminf(roundf(scroll_more / 40) * 40, more_high), more_first = (int)(scroll_more / 40);
}
static void more_see(int at) { const float y = at * 40.f, see_ = file_rows() * 40.f; if (y < scroll_more) scroll_more = y; else if (y + 40 > scroll_more + see_) scroll_more = y + 40 - see_; }

/* ---- the mods. A row: +8 the name, +0x1C its place in the order. TheModManager 0xED6760: a ring, +0 the next, +8 the mod; a mod: +0x144 its place, +0x150 switched on */
static int mod_rows(unsigned char ***e) { unsigned char *l = more_kid(L"listbox-installedmods"); *e = l ? (unsigned char **)ptr(l, 0xBF8) : 0; return *e ? num(l, 0xBEC) : 0; }
static int mod_place(const unsigned char *row) { wchar_t t[80]; text_of(row + 0x1C, t, 80); const wchar_t *p = t; while (*p && (*p < '0' || *p > '9')) p++; return *p ? _wtoi(p) : -1; }
static unsigned char *mod_of(const unsigned char *row)
{
	const int at = mod_place(row);
	unsigned char *ring = va(0xED6760), *n = ptr(ring, 0);
	for (int i = 0; n && n != ring && i < 1000; i++, n = ptr(n, 0)) if (unsigned char *m = ptr(n, 8)) if (num(m, 0x144) == at) return m;
	return 0;
}
static bool mod_on(const unsigned char *row) { const unsigned char *m = mod_of(row); return m && m[0x150]; }
static int mod_chosen() { unsigned char **e, *l = more_kid(L"listbox-installedmods"), *on = l ? ptr(l, 0x278) : 0; const int n = mod_rows(&e); for (int i = 0; on && i < n; i++) if (e[i] == on) return i; return -1; }
static void mod_choose(int i) { unsigned char **e, *l = more_kid(L"listbox-installedmods"); if (i >= 0 && i < mod_rows(&e) && i != mod_chosen()) ((void(__thiscall *)(void *, void *))va(0x5342A0))(l, e[i]); } /* ListBox2::set_selected */
static bool mods_changed() { return ((bool(__thiscall *)(void *))va(0x6AEB70))(more_win); } /* WorkshopWin::isDirty: the game then starts again on the way out */
static void mods_page()
{
	unsigned char **e;
	const int n = mod_rows(&e), at = mod_chosen();
	int fit;
	float top, end;
	char id[40];
	wchar_t b[200], t[80];
	ground(L"desolation"), ground_draw(), title(L"Workshop"), more_rows(n, &fit, &top, &end);
	swprintf(t, 80, L"%d", n), head(A0, B1, TOP, L"Installed mods", t);
	const float ox = B1 - 120;
	T(L"On", A0, ROW(0), K->dim), T(L"Name", A0 + 48, ROW(0), K->dim), T(L"Order", ox, ROW(0), K->dim);
	for (int k = more_first, i = 0; k < n && i < fit; k++, i++) {
		const float y = ROW(1.f + i);
		const Rect r = box(A0 + 36, y - 18, B1 - A0 - 24, 36);
		if (k == at) band(r);
		text_of(e[k] + 8, b, 200), text_of(e[k] + 0x1C, t, 80);
		sprintf(id, "modon:%d", k), touch(id, box(A0 - 12, y - 18, 46, 36)), tick_at(A0, y, mod_on(e[k]));
		sprintf(id, "mod:%d", k), touch(id, r), F(b, A0 + 48, y, ox - A0 - 68, K->ink, k == at ? BOLD : REG), F(t, ox, y, 120, k == at ? K->ink : K->soft, k == at ? BOLD : REG);
	}
	if (more_high > 0) bar_at(B1 + 8, top, end, scroll_more, n * 40.f);
	if (!n) T(L"No mods are installed.", A0, ROW(1), K->dim);
	/* the chosen one */
	const float w = C1 - C0, half = (w - 14) / 2;
	float y = ROW(0);
	const bool on = at >= 0 && mod_on(e[at]);
	head(C0, C1, TOP, L"Chosen");
	if (at >= 0) {
		text_of(e[at] + 8, b, 200), y = TB(b, C0, y, w, K->ink, BOLD, 22, 32, 3) + 14;
		unsigned char *tags = more_kid(L"listbox-taglist"), **g_ = tags ? (unsigned char **)ptr(tags, 0xBF8) : 0;
		b[0] = 0;
		for (int i = 0, m = g_ ? num(tags, 0xBEC) : 0; i < m; i++) { text_of(g_[i] + 8, t, 80); if (*t && wcslen(b) + wcslen(t) < 190) wcscat(wcscat(b, *b ? L", " : L""), t); }
		T(on ? L"Switched on" : L"Switched off", C0, y, on ? K->ok : K->soft, BOLD), y += 32;
		if (*b) y = TB(b, C0, y, w, K->dim, REG, 18, 27, 2) + 6;
	} else y = TB(n ? L"Choose a mod in the list." : L"Subscribe to a mod in the Steam Workshop: it then stands here.", C0, y, w, K->dim) + 6;
	static const struct { const char *id; const wchar_t *name, *say; } B[] = {{"mup", L"btn-priorityup", L"Priority Up"}, {"mdown", L"btn-prioritydown", L"Priority Down"}, {"mdir", L"btn-opendirectory", L"Open Directory"}, {"mpub", L"btn-publishmod", L"Publish Mod"}, {"munsub", L"btn-unsubscribe", L"Unsubscribe"}};
	for (int i = 0; i < N_OF(B); i++) button(B[i].id, more_words(B[i].name, B[i].say), box(C0 + (i & 1) * (half + 14), y + (i / 2) * 54, half, 44), at >= 0 && usable(more_kid(B[i].name)));
	y += 3 * 54 + 34;
	/* its files */
	unsigned char *files_ = more_kid(L"listbox-filelist"), **f = files_ ? (unsigned char **)ptr(files_, 0xBF8) : 0;
	const int nf = f ? num(files_, 0xBEC) : 0, room_ = (int)((FOOT - 130 - y - 20) / 27);
	inside_high = 0;
	if (nf && room_ > 1) {
		swprintf(t, 80, L"%d", nf), head(C0, C1, y, L"Files", t), y += 46;
		inside_high = fmaxf(0, (nf - room_) * 27.f), scroll_inside = fminf(roundf(scroll_inside / 27) * 27, inside_high);
		const float y0 = y - 14;
		area("inside", box(C0, y0, w, room_ * 27.f));
		for (int k = (int)(scroll_inside / 27), i = 0; k < nf && i < room_; k++, i++, y += 27) text_of(f[k] + 8, b, 200), F(b, C0, y, w - 12, K->soft);
		if (inside_high > 0) bar_at(C1 + 4, y0, y0 + room_ * 27.f, scroll_inside, nf * 27.f);
	}
	if (mods_changed()) TB(L"The game starts again when you leave this page, so that the change counts.", C0, FOOT - 124, w, K->ink, BOLD, 18, 25, 2);
	button("mload", more_words(L"btn-reloadassets", L"Reload Assets"), box(C0, FOOT - 64, half - 20, 64), usable(more_kid(L"btn-reloadassets")));
	main_button("mon", on ? L"Disable" : L"Enable", box(C1 - half - 20, FOOT - 64, half + 20, 64), at >= 0 && usable(more_kid(L"btn-enabletoggle")));
	sheet(A0, B1, fminf(end, ROW(1.f + (n ? n : 1)))), sheet(C0, C1, y - 14), sheet(C0, C1, FOOT, FOOT - (mods_changed() ? 130 : 50));
}

/* ---- the skill tests: +0x51C how many, +0x528 what the file says of each (XMLElement, 0x28), +0x640 the one the mouse is on, +0x6D4 the best results of each (0x1C: +4 how many, +0x10 the numbers, +0x18 the names) */
struct Test { wchar_t name[80], text[1200], who[10][40]; int n, score[10]; bool time; };
static Test tests[32];
static int ntests;
#ifndef FRONT_OFFLINE
static void learn_tests()
{
	unsigned char *all = ptr(more_win, 0x528), *best = ptr(more_win, 0x6D4), *table = ptr(va(0xC06378), 0), *str = table ? ptr(table, 0x10) : 0; /* the names the game's files use, 0x14 each */
	const int n = num(more_win, 0x51C);
	if (tests_known) return;
	tests_known = true, ntests = 0;
	typedef void *(__thiscall *Get)(void *, void *, const void *, const void *);
	typedef void *(__thiscall *Part)(void *, void *, const void *, int, int);
	typedef void *(__thiscall *Text)(void *, void *);
	typedef int(__thiscall *Num)(void *, const void *, int);
	typedef void(__thiscall *End)(void *);
	for (int i = 0; all && str && i < n && i < N_OF(tests); i++) {
		unsigned char *el = all + 0x28 * i, *r = best ? best + 0x1C * i : 0, s[0x20] = {}, part[0x40] = {};
		Test &q = tests[ntests++];
		((Get)va(0xA27900))(el, s, str + 0xC8, va(0xEB437C)), text_of(s, q.name, 80), ((End)va(0xA1CF40))(s); /* "title" */
		(*(Part **)el)[2](el, part, str + 0x7030, 0, 0), memset(s, 0, sizeof s); /* "description" */
		((Text)va(0x42D980))(part, s), text_of(s, q.text, 1200), ((End)va(0xA1CF40))(s), ((End)va(0x41B720))(part);
		q.time = !((Num)va(0xA27580))(el, str + 0x1DD6C, 0); /* "score_type": 0 = seconds */
		const unsigned char *scores = r ? ptr(r, 0x10) : 0, *who = r ? ptr(r, 0x18) : 0;
		q.n = scores && who ? num(r, 4) : 0, q.n = q.n < 0 ? 0 : q.n > 10 ? 10 : q.n;
		for (int k = 0; k < q.n; k++) q.score[k] = num(scores, 4 * k), text_of(who + 0x14 * k, q.who[k], 40);
	}
}
#else
static void learn_tests();
#endif
static void test_run(int i) /* as the mouse on that row and a click: the game remembers the one the mouse was on */
{
	if (i < 0 || i >= ntests || !usable(more_kid(L"selection_button"))) return;
	*(int *)(more_win + 0x640) = i, more_press(L"selection_button");
}
static void tests_page()
{
	int fit;
	float top, end;
	char id[40];
	wchar_t t[80];
	learn_tests(), more_at = more_at < 0 || more_at >= ntests ? 0 : more_at;
	ground(L"savage"), ground_draw(), title(L"Skill Test"), more_rows(ntests, &fit, &top, &end);
	swprintf(t, 80, L"%d", ntests), head(A0, B1, TOP, L"Exercises", t);
	const float bx = B1 - 170;
	T(L"Name", A0 + 48, ROW(0), K->dim), T(L"Best", bx, ROW(0), K->dim);
	const auto result = [&](const Test &q, int k) { q.time ? swprintf(t, 80, L"%d:%02d", q.score[k] / 60, q.score[k] % 60) : swprintf(t, 80, L"%d", q.score[k]); };
	for (int k = more_first, i = 0; k < ntests && i < fit; k++, i++) {
		const Test &q = tests[k];
		const float y = ROW(1.f + i);
		const Rect r = box(A0 - 12, y - 18, B1 - A0 + 24, 36);
		const bool on = k == more_at;
		if (on) band(r);
		sprintf(id, "test:%d", k), touch(id, r), swprintf(t, 80, L"%d", k + 1), T(t, A0, y, K->dim), F(q.name, A0 + 48, y, bx - A0 - 68, K->ink, on ? BOLD : REG);
		if (q.n) result(q, 0), T(t, bx, y, on ? K->ink : K->soft, on ? BOLD : REG); else T(L"-", bx, y, K->dim);
	}
	if (more_high > 0) bar_at(B1 + 8, top, end, scroll_more, ntests * 40.f);
	if (!ntests) T(L"The game offers no exercises here.", A0, ROW(1), K->dim);
	const float w = C1 - C0;
	float y = ROW(0);
	head(C0, C1, TOP, L"Chosen");
	if (ntests) {
		const Test &q = tests[more_at];
		y = TB(q.name, C0, y, w, K->ink, BOLD, 22, 32, 3) + 12, y = TB(q.text, C0, y, w, K->ink, REG, 18, 27, 12) + 26;
		const int most = (int)((FOOT - 100 - y - 40) / 32);
		if (most > 0) {
			head(C0, C1, y, L"Best results"), y += 42;
			for (int k = 0; k < q.n && k < most; k++, y += 32) swprintf(t, 80, L"%d", k + 1), T(t, C0, y, K->dim), F(q.who[k], C0 + 36, y, w - 140, K->ink), result(q, k), T(t, C1 - 90, y, K->ink, BOLD);
			if (!q.n) T(L"Nobody has done it yet.", C0, y, K->dim), y += 32;
		}
	}
	const float mw = fminf(260, w * .6f);
	main_button("trun", L"Start", box(C1 - mw, FOOT - 64, mw, 64), ntests > 0 && usable(more_kid(L"selection_button")));
	sheet(A0, B1, fminf(end, ROW(1.f + (ntests ? ntests : 1)))), sheet(C0, C1, y - 14), sheet(C1 - mw, C1, FOOT, FOOT - 50);
}

/* ---- About: the legal words, which the game keeps broken into the lines of its own narrow window */
static void about_page()
{
	static wchar_t all[6000];
	unsigned char *b = more_kid(L"legal"), *ls = b ? ptr(b, 0xBC8) : 0, **e = 0;
	const int n = ls ? array(ls, &e) : 0;
	static wchar_t q[600];
	size_t longest = 0, before = 0;
	all[0] = 0;
	for (int i = 0; i < n; i++) if (e[i]) { text_of(e[i], q, 600); if (wcslen(q) > longest) longest = wcslen(q); }
	for (int i = 0; i < n; i++) {
		if (!e[i]) continue;
		text_of(e[i], q, 600);
		size_t k = wcslen(q), have = wcslen(all);
		while (k && q[k - 1] == ' ') q[--k] = 0;
		if (have + k + 3 > N_OF(all)) break;
		if (!k) { if (before) wcscat(all, L"\n\n"); } else wcscat(wcscat(all, before * 10 > longest * 6 ? L" " : before ? L"\n" : L""), q); /* a short line ends its paragraph */
		before = k;
	}
	wchar_t t[120];
	ground(L"desolation"), ground_draw(), title(L"About"), head(A0, B1, TOP, L"Rise of Nations: Extended Edition");
	const float y = TB(*all ? all : L"The game has no words here.", A0, ROW(0), B1 - A0, K->ink, REG, 18, 27, 30);
	const float w = C1 - C0, mw = fminf(260, w * .6f);
	float z = ROW(0);
	head(C0, C1, TOP, L"This game");
	if (version_line(t, 120)) z = TB(t, C0, z, w, K->ink) + 8;
	z = TB(L"The new menus are part of IRoN, the unofficial patch.", C0, z, w, K->dim);
	button("credits", more_words(L"credits", L"Credits"), box(C1 - mw - 146, FOOT - 64, 130, 64), usable(more_kid(L"credits")));
	main_button("close", more_words(L"close", L"Close"), box(C1 - mw, FOOT - 64, mw, 64), usable(more_kid(L"close")));
	sheet(A0, B1, y - 20), sheet(C0, C1, z), sheet(C1 - mw - 146, C1, FOOT, FOOT - 50);
}

static void more_page() { more_kind == M_MODS ? mods_page() : more_kind == M_TESTS ? tests_page() : about_page(); }
static void more_act(const char *w, int a)
{
	static const struct { const char *id; const wchar_t *name; } B[] = {{"mon", L"btn-enabletoggle"}, {"mup", L"btn-priorityup"}, {"mdown", L"btn-prioritydown"}, {"mdir", L"btn-opendirectory"}, {"mpub", L"btn-publishmod"}, {"munsub", L"btn-unsubscribe"}, {"mload", L"btn-reloadassets"}, {"credits", L"credits"}, {"close", L"close"}};
	if (!strcmp(w, "back")) more_press(more_kind == M_MODS ? L"btn-back" : more_kind == M_TESTS ? L"back" : L"close");
	else if (!strcmp(w, "mod")) mod_choose(a), scroll_inside = 0;
	else if (!strcmp(w, "modon")) mod_choose(a), scroll_inside = 0, more_press(L"btn-enabletoggle");
	else if (!strcmp(w, "test")) more_at = a;
	else if (!strcmp(w, "trun")) test_run(more_at);
	else for (int i = 0; i < N_OF(B); i++) if (!strcmp(w, B[i].id)) { more_press(B[i].name); return; }
}
static bool more_twice(const char *id) { if (more_kind != M_TESTS || strncmp(id, "test:", 5)) return false; const int a = atoi(id + 5); if (a == more_at) test_run(a); return true; }
static bool more_key(WPARAM w)
{
	if (w == VK_ESCAPE && !*focus) return more_act("back", 0), true;
	if (*focus) return false;
	if (w == VK_RETURN) return more_act(more_kind == M_MODS ? "mon" : more_kind == M_TESTS ? "trun" : "close", 0), true;
	const int d = w == VK_UP ? -1 : w == VK_DOWN ? 1 : w == VK_PRIOR ? 1 - file_rows() : w == VK_NEXT ? file_rows() - 1 : 0;
	if (!d || more_kind == M_ABOUT) return w == VK_SPACE || w == VK_LEFT || w == VK_RIGHT || d;
	unsigned char **e;
	const int n = more_kind == M_MODS ? mod_rows(&e) : ntests, from = more_kind == M_MODS ? mod_chosen() : more_at;
	if (!n) return true;
	const int to = from < 0 ? 0 : from + d < 0 ? 0 : from + d >= n ? n - 1 : from + d;
	return more_act(more_kind == M_MODS ? "mod" : "test", to), more_see(to), true;
}
static unsigned more_state()
{
	unsigned s = more_kind * 77 + num(more_win, 8) + more_at * 31 + (unsigned)(ULONG_PTR)pop + pop_sig();
	if (more_kind == M_MODS) {
		static const wchar_t *const N[] = {L"btn-enabletoggle", L"btn-priorityup", L"btn-prioritydown", L"btn-opendirectory", L"btn-publishmod", L"btn-unsubscribe", L"btn-reloadassets"};
		unsigned char **e;
		const int n = mod_rows(&e);
		s = s * 31 + n + mod_chosen() * 1000 + mods_changed();
		for (int i = 0; i < n; i++) s = s * 31 + (unsigned)(ULONG_PTR)e[i] + mod_on(e[i]) + 7 * mod_place(e[i]);
		for (const wchar_t *k : N) s = s * 2 + usable(more_kid(k));
		static const wchar_t *const M[] = {L"listbox-filelist", L"listbox-taglist"};
		for (const wchar_t *k : M) if (unsigned char *l = more_kid(k)) s = s * 31 + num(l, 0xBEC);
	}
	return s;
}
