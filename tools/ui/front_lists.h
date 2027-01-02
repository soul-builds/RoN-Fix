/* What opens over a page: the lists, the questions, the game's own message boxes. Part of newfront.cpp.
 * A list has every row the game offers and nothing it does not; the rows it greys out are left out. */
struct Item { wchar_t text[80]; char id[40]; bool on, line, bad, name; unsigned swatch; }; /* line: a line above it; bad: takes something away; name: a heading, not to be clicked */
static Item items[90];
static int nitems;
static float scroll_list, list_high, list_row = 36;
static Rect list_at, list_box; /* the control it belongs to; where the open list stands */
static Item *item(const wchar_t *t, bool on = false) { if (nitems == N_OF(items)) nitems--; Item *i = &items[nitems++]; memset(i, 0, sizeof *i), lstrcpynW(i->text, t, 80), i->on = on; return i; }
/* one control can stand on the page several times: against computers only, the game keeps ONE strength for all of them, and every row shows it. Which one is meant: the nth, or the one under the mouse */
static int focus_nth;
static int twin(const char *id, int nth)
{
	int last_ = -1, n = 0;
	for (int i = 0; i < nareas; i++) if (!strcmp(areas[i].id, id)) {
		const Rect &r = areas[i].r;
		last_ = i;
		if (nth < 0 ? mx >= r.left && mx < r.right && my >= r.top && my < r.bottom : n == nth) break;
		n++;
	}
	return last_;
}
static void open_at(const char *id) { strcpy(open_id, id), scroll_list = -1; const int i = !strcmp(focus, id) ? twin(id, focus_nth) : twin(id, -1); if (i >= 0) list_at = areas[i].r; }
static void veil() { nareas = 0, area("nothing", box(-3000, -3000, 9000, 9000)), fill(box(-3000, -200, 9000, 1480), 0x80060A10), over_page(); }
static bool has_seat_menu(int k) { return has_rows(k) || (!room && k && is_player(k)); }

/* ---- "Same as last match": what was set at the last start, kept beside the pictures */
static void last_file(wchar_t *p) { swprintf(p, MAX_PATH + 20, L"%lslastmatch.txt", folder); }
static bool has_last() { wchar_t p[MAX_PATH + 20]; return last_file(p), GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }
static void keep_match()
{
	wchar_t p[MAX_PATH + 20];
	last_file(p);
	FILE *f = _wfopen(p, L"w");
	if (!f) return;
	fprintf(f, "mode %d\nset %d\nmap %d\nsize %d\nrules18 %d\n", value_of(48), value_of(54), map_now(), value_of(50), value_of(66));
	for (const Rule &r : RULES) if (here(r) && r.check && r.check != 29704 && r.ctl != 76 && r.ctl != 77 && now(r) >= 0) fprintf(f, "%s %d %d\n", r.id, now(r), r.where);
	fclose(f);
}
static void mode(int v);
static void last_match() /* and back: first what moves the rest */
{
	struct { char id[24]; int v, where; } l[60];
	int n = 0, m = -1, set_ = -1, map = -1, size = -1, end = -1;
	char line[60];
	wchar_t p[MAX_PATH + 20];
	last_file(p);
	FILE *f = _wfopen(p, L"r");
	if (!f || !may_edit()) { if (f) fclose(f); return; }
	while (n < 60 && fgets(line, sizeof line, f)) {
		l[n].where = 0;
		if (sscanf(line, "%23s %d %d", l[n].id, &l[n].v, &l[n].where) < 2) continue;
		if (!strcmp(l[n].id, "mode")) m = l[n].v; else if (!strcmp(l[n].id, "set")) set_ = l[n].v; else if (!strcmp(l[n].id, "map")) map = l[n].v; else if (!strcmp(l[n].id, "size")) size = l[n].v; else if (!strcmp(l[n].id, "rules18")) end = l[n].v; else n++;
	}
	fclose(f);
	if (m >= 0 && m != value_of(48)) mode(m);
	const bool own = own_rules();
	if (!own && set_ >= 0 && set_ != 7 && set_ != 8 && set_ != value_of(54)) choose(54, set_);
	for (int pass = 0; pass < 3; pass++) for (int i = 0; i < n; i++) for (const Rule &r : RULES) /* some rules open or change others; a box answers later than the lists: once, at the end */
		if (!strcmp(r.id, l[i].id) && here(r) && (!r.where || r.where == l[i].where) && (r.check < 0 || pass == 2)) set_rule(r, l[i].v);
	if (!own && end >= 0 && end != value_of(66) && open_to(66)) make_own(), choose(66, end);
	if (map >= 0 && map != map_now() && map_now(map) >= 0) choose(49, map_now(map));
	if (size >= 0 && size != value_of(50)) choose(50, size);
}

/* ---- the lists of the match page */
static const wchar_t *const COLOR[] = {L"Red", L"Blue", L"Purple", L"Green", L"Yellow", L"Light blue", L"White", L"Orange"};
static void match_items(const char *w, int a)
{
	static Row q[60];
	char id[40];
	wchar_t t[80];
	if (!strcmp(w, "man")) { /* who plays here: the game's own rows for this place; what fits it already is marked, "Human" is no choice in a room */
		const int n = usable(combo(a)) ? rows_of(a, q, 60) : 0, v = value_of(a);
		if (room) {
			static const int R[] = {1, 2, 3, 4, 5, 7, 64};
			bool first = true;
			for (int k : R) for (int i = 0; i < n; i++) if (q[i].value == k && !q[i].grey) {
				Item *o = item(q[i].text, v == k);
				o->bad = k == 7 || k == 64, o->line = nitems > 1 && ((k > 3 && k < 7 && first) || k == 7), sprintf(o->id, "who:%d:%d", a, k);
				if (k > 3 && k < 7) first = false;
			}
			return;
		}
		int kinds = 0;
		for (int i = 0; i < n; i++) kinds += !q[i].grey && q[i].value != 6;
		for (int i = 0; i < n && kinds > 1; i++) if (!q[i].grey && q[i].value != 6) sprintf(item(q[i].text, q[i].value == v)->id, "who:%d:%d", a, q[i].value); /* 8 and 9 are done once and leave 0 or 1 in every row */
		if (a) { Item *o = item(L"Take out of the match"); o->bad = true, o->line = nitems > 1, sprintf(o->id, "drop:%d", a); }
		return;
	}
	if (a == 49) { /* all maps, in three groups, the random ones first as in the game's own list; the same as pictures: the map page */
		static const wchar_t *const G[] = {L"IRoN's own maps", L"The game's maps", L"Random"};
		static const int ORDER[] = {2, 0, 1};
		const int v = map_now();
		strcpy(item(L"All maps as pictures")->id, "maps");
		for (int k_ = 0; k_ < 3; k_++) {
			const int k = ORDER[k_];
			bool first = true;
			for (const Map &m : EVERY) if (kind_of(m) == k && map_now(m.value) >= 0) { if (first) { Item *o = item(G[k]); o->name = true, first = false; } sprintf(item(m.name, v == m.value)->id, "map:%d", m.value); }
			if (k == 2 && map_now(63) >= 0) { if (first) item(G[k])->name = true; strcpy(item(SET_NAME, v == 63)->id, "map:63"); }
		}
		return;
	}
	if (a == 1000) { /* the rule sets: ours and the game's; whatever else its list has, too */
		wchar_t mine[80] = L"";
		const bool is = own_now(mine, 80);
		for (int k = 0; k < N_OF(PRESETS); k++) sprintf(item(preset_name(k), !is && preset_now(k))->id, "pick:%d", k);
		for (int i = 0, n = rows_of(54, q, 60), v = value_of(54); i < n; i++) {
			bool known = q[i].grey || q[i].value == 1;
			for (const Preset &p : PRESETS) known |= p.game == q[i].value;
			if (!known) { Item *o = item(q[i].text, v == q[i].value); sprintf(o->id, "set54:%d", q[i].value); }
		}
		return;
	}
	if (a == 1003) { /* whole setups: rules, teams, map and size */
		const bool is = own_now(t, 80);
		wchar_t mine[80];
		wcscpy(mine, is ? t : L"");
		if (has_last()) strcpy(item(L"Same as last match")->id, "again");
		const int n = usable(combo(SETS)) ? rows_of(SETS, q, 60) : 0;
		bool first = true;
		for (int i = 0; i < n; i++) if (q[i].value >= S_FIRST && q[i].value < S_SAVE) { Item *o = item(q[i].text, is && !wcscmp(q[i].text, mine)); sprintf(o->id, "mine:%d", q[i].value), o->line = first && nitems > 1, first = false; }
		if (n) { Item *o = item(L"Save this setup"); o->line = nitems > 1, strcpy(o->id, "name"); }
		if (is) { Item *o = item(L""); swprintf(t, 80, L"Delete \"%.60ls\"", mine), wcscpy(o->text, t), o->bad = true, sprintf(o->id, "mine:%d", S_DELETE); }
		if (!nitems) item(L"Nothing is kept yet: start a match first.")->name = true;
		return;
	}
	if (a == 1004) { /* how many more players may come in */
		int most = 0;
		for (int k = 1; k < 8; k++) most += !is_player(k) && usable(combo(k));
		for (int i = 0; i <= most; i++) swprintf(t, 80, !i ? L"No free place" : i == 1 ? L"One free place" : L"%d free places", i), sprintf(item(t, free_places() == i)->id, "free:%d", i);
		return;
	}
	const int n = rows_of(a, q, 60), v = value_of(a);
	for (int i = 0; i < n; i++) {
		if (q[i].grey || (a == BANS && q[i].value >= 512)) continue; /* a row the game leaves out; the core's own notes */
		Item *o = item(q[i].text, a != BANS && q[i].value == v);
		sprintf(id, "pick:%d", q[i].value), strcpy(o->id, id);
		if (a >= 8 && a < 16) o->line = nitems > 1 && q[i].value < 24 && i && q[i - 1].value >= 24; /* the kinds of random stand first */
		if (a >= 40 && a < 48) wcscpy(o->text, team_name(q[i].value)); /* the game has "-", "?", "1" there */
		if (a >= 16 && a < 24 && q[i].value >= 0 && q[i].value < 8) wcscpy(o->text, COLOR[q[i].value]), o->swatch = COL[q[i].value];
	}
	if (a == BANS && nitems) { Item o = {}; wcscpy(o.text, L"Click a name to let that player in again"), o.name = true; for (int i = nitems < N_OF(items) - 1 ? nitems++ : nitems - 1; i > 0; i--) items[i] = items[i - 1]; items[0] = o; }
}
static void make_items()
{
	char w[20] = "";
	int a = 0;
	nitems = 0, sscanf(open_id, "%19[^:]:%d", w, &a);
	if (opt_win) options_items(a); else if (online_win) online_items(a); else if (setup_win) match_items(w, a);
}
static void show_item(int i) /* rolls the list so that this row can be seen */
{
	float y = 0;
	for (int k = 0; k < i; k++) y += list_row + (items[k].line ? 9 : 0);
	const float see = list_box.bottom - list_box.top - 12;
	if (y < scroll_list) scroll_list = y; else if (y + list_row > scroll_list + see) scroll_list = y + list_row - see;
}
static void open_list()
{
	make_items();
	if (!nitems) { open_id[0] = 0; return; }
	float w = list_at.right - list_at.left, h = 0;
	int on = -1;
	for (int i = 0; i < nitems; i++) { const Item &t = items[i]; w = fmaxf(w, width(t.text, t.on ? BOLD : REG) + 52 + (t.swatch ? 32 : 0)), h += t.line ? 9 : 0; if (t.on && on < 0) on = i; }
	w = fminf(w, STAGE - 32), list_row = fminf(36, fmaxf(30, floorf((1024 - h) / nitems)));
	const float all = nitems * list_row + h;
	float high = all;
	if (all > 1030) high = 14 * list_row; /* too long for the screen: it can be rolled */
	const float H_ = high + 12, x = list_at.left + w > STAGE - 16 ? list_at.right - w : list_at.left;
	float y = list_at.bottom + 4;
	if (y + H_ > 1068) y = list_at.top - 4 - H_ >= 12 ? list_at.top - 4 - H_ : 1068 - H_;
	list_high = fmaxf(0, all - high), list_box = box(x, y, w, H_);
	if (scroll_list < 0) { scroll_list = 0; if (on > 0) show_item(on), scroll_list += list_high > 0 ? 4 * list_row : 0; }
	scroll_list = fmaxf(0, fminf(scroll_list, list_high));
	area("nothing", box(-3000, -3000, 9000, 9000)), paper(list_box), area("list", list_box), over_page();
	const float top = y + 6, end = top + high;
	g->PushAxisAlignedClip({x, top, x + w, end}, D2D1_ANTIALIAS_MODE_ALIASED);
	float Y = top - scroll_list;
	for (int i = 0; i < nitems; i++) {
		const Item &t = items[i];
		if (t.line) flat(x + 14, Y + 4, w - 28, 1, K->l1), Y += 9;
		const Rect r = box(x + 6, Y, w - 12, list_row);
		Y += list_row;
		if (r.bottom <= top + 1 || r.top >= end - 1) continue;
		if (t.name) { F(t.text, r.left + 12, r.top + list_row * .58f, r.right - r.left - 24, K->dim, REG, 16); continue; }
		if (t.on) band(r);
		if (over(t.id) || !strcmp(focus, t.id)) fill(r, K->hov, 4);
		float X = r.left + 12;
		if (t.swatch) fill(box(X + 1, (r.top + r.bottom) / 2 - 10, 18, 20), t.swatch, 3), g->DrawRoundedRectangle({box(X + 1, (r.top + r.bottom) / 2 - 10, 18, 20), 3, 3}, ink(K->edge), 1.5f), X += 32;
		F(t.text, X, (r.top + r.bottom) / 2, r.right - X - 10, t.bad ? K->bad : K->ink, t.on ? BOLD : REG);
		area(t.id, {r.left, fmaxf(r.top, top), r.right, fminf(r.bottom, end)});
	}
	g->PopAxisAlignedClip();
	if (list_high > 0) bar_at(x + w - 10, top, end, scroll_list, all);
}
/* ---- a question over the page: its words, its buttons, a field where one is asked for. The last button is the main one */
struct Answer { const char *id; const wchar_t *s; bool can; };
struct Field { const wchar_t *text; int caret; const wchar_t *hint; int from; };
static void question(const wchar_t *head_, const wchar_t *text, const Answer *a, int n, bool main_, const Field *f = 0, int nf = 0)
{
	static wchar_t one[600];
	static struct { wchar_t t[160]; } L[24];
	int k = 0;
	float bw = 0, each[12];
	for (int i = 0; i < n; i++) each[i] = fmaxf(120, width(a[i].s, BOLD) + 48), bw += each[i] + 12;
	const float w = fminf(fmaxf(560, bw + 36), STAGE - 64);
	for (const wchar_t *p = text; *p && k < 24; ) { /* its own line ends stay */
		int m = 0;
		while (p[m] && p[m] != '\n' && p[m] != '\r' && m < 599) one[m] = p[m], m++;
		one[m] = 0, p += m;
		while (*p == '\r') p++;
		if (*p == '\n') p++;
		if (!*one) { if (k) L[k++].t[0] = 0; continue; }
		const Lines l = lines(one, w - 48);
		for (int i = 0; i < l.n && k < 24; i++) wcscpy(L[k++].t, l.t[i]);
	}
	while (k && !*L[k - 1].t) k--;
	const float h = 20 + (*head_ ? 44 : 0) + 28 * k + 56 * nf + (n ? 22 + 44 : 0) + 22, x = (STAGE - w) / 2, y = fmaxf(16, fminf(330, (1080 - h) / 2));
	paper(box(x, y, w, h));
	float Y = y + 20;
	if (*head_) T(cut(head_, w - 48, CAP, 24), x + 24, Y + 16, K->head, CAP, 24), Y += 44;
	for (int i = 0; i < k; i++) if (*L[i].t) T(L[i].t, x + 24, Y + 14 + 28 * i, K->ink);
	Y += 28 * k;
	for (int i = 0; i < nf; i++) typed("field", f[i].text, f[i].hint, box(x + 24, Y + 14, w - 48, 42), !*focus, f[i].caret, true, f[i].from), Y += 56;
	float R = x + w - 24;
	for (int i = n - 1; i >= 0; i--) { const Rect r = box(R - each[i], y + h - 22 - 44, each[i], 44); if (i == n - 1 && main_) main_button(a[i].id, a[i].s, r, a[i].can); else button(a[i].id, a[i].s, r, a[i].can); R -= each[i] + 12; }
}
/* some of the game's boxes close by themselves (BasePop::time_out, time_out_start; 0 = this one does not): the seconds left, counted as the game does */
static int pop_left() { const int all = pop ? num(pop, 0x1768) : 0, from = pop ? num(pop, 0x176C) : 0, left = all - (int)(GetTickCount() - (DWORD)from); return !from || all <= 0 ? 0 : left < 0 ? 1 : left > all ? all / 1000 : left / 1000 + 1; }
static unsigned pop_sig() { return pop ? num(pop, 0x9C0 + 0xBEC) + 7 * pop_left() : 0; } /* what a page must be drawn again for */
/* the game's message boxes (class Popup): its words, its buttons; a click calls the function its own buttons call. Some have a field for a name (class EditGroup): the letters go to the game */
static int pop_fields(Field *f)
{
	static wchar_t t[3][200];
	unsigned char *d = ptr(pop, 0x1690);
	int n = 0;
	for (int i = 0; d && i < 10 && n < 3; i++) if (unsigned char *e = ptr(d, 0x390 + 4 * i)) text_of(e + 0x284, t[n], 200), f[n] = {t[n], num(e, 0x2F0), L"", num(e, 0x2E4)}, n++;
	return n;
}
/* the game's own "Time remaining:" with the seconds below it goes out of the words t: our line says the same */
static void drop_time(wchar_t *t)
{
	wchar_t *e = t + wcslen(t), *d;
	auto trim = [&]() { while (e > t && e[-1] <= L' ') e--; };
	trim(), d = e;
	while (e > t && e[-1] >= L'0' && e[-1] <= L'9') e--;
	if (e == d || (e > t && e[-1] != L'\n')) return; /* only a line of nothing but digits */
	trim();
	if (e == t || e[-1] != L':') return;
	while (e > t && e[-1] != L'\n') e--;
	trim(), *e = 0;
}
static void popup_page()
{
	static wchar_t head_[120], t[1200], said[12][60];
	static char ids[12][16];
	int id[12], n = 0;
	unsigned char *b[12], *ls = ptr(pop, 0x9C0 + 0xBC8), **e = 0;
	auto take_ = [&](unsigned char *w) { if (seen(w) && n < 12) { text_of(w + 0x2C4, said[n], 60); if (said[n][0]) b[n] = w, id[n++] = num(w, 0xC); } };
	text_of(pop + 0x290, head_, 120), t[0] = 0;
	for (int i = 0, m = ls ? array(ls, &e) : 0; i < m; i++) if (e[i]) { wchar_t q[400]; text_of(e[i], q, 400); if (wcslen(t) + wcslen(q) < 1190) { if (*t) wcscat(t, L"\n"); wcscat(t, q); } }
	if (ptr(pop, 0x1690)) if (unsigned char **c = (unsigned char **)ptr(pop, 0x1600)) for (int i = 0; i < num(pop, 0x15F4) && i < 3; i++) if (c[i]) { wchar_t q[200]; text_of(c[i], q, 200); if (wcslen(t) + wcslen(q) < 1190) { if (*t && *q) wcscat(t, L"\n"); wcscat(t, q); } } /* what the fields ask for */
	if (const int left = pop_left()) if (drop_time(t), wcslen(t) < 1100) swprintf(t + wcslen(t), 90, opt_win ? L"%lsWithout an answer the old setting comes back in %d s." : L"%lsThis closes by itself in %d s.", *t ? L"\n" : L"", left);
	take_(pop + 0x5D4);
	const int back = n; /* 1 = there is a "no", it stands left of the others */
	for (int i = 0, m = num(pop, 0x8FC); i < m && i < 8; i++) if (unsigned char *w = ptr(pop, 0x900 + 4 * i)) take_(w);
	take_(pop + 0x2AC);
	Answer a[12];
	Field f[3];
	for (int i = 0; i < n; i++) sprintf(ids[i], "box:%d", id[i]), a[i] = {ids[i], said[i], !(num(b[i], 8) & 0x18)};
	veil(), question(head_, t, a, n, !(back && n == 1), f, pop_fields(f));
}
/* our own: the name of a setup; Options with changes */
static void name_page()
{
	int n, old = own_named(set_name, &n);
	const bool full = n >= 16 && old < 0, ok = *set_name && !full;
	const Answer a[] = {{"nameno", L"Cancel", true}, {"nameok", old >= 0 ? L"Replace" : L"Save", ok}};
	const Field f = {set_name, -1, L"A name, such as \"Friday 4v4\"", -1};
	veil(), question(L"Save this setup", full ? L"Sixteen setups are kept already. Delete one first, or take the name of one of them." : old >= 0 ? L"A setup of this name is there already. It will be replaced." : L"The rules, the teams, the map and its size are kept under a name.", a, 2, true, &f, 1);
}
static void options_ask()
{
	wchar_t t[160];
	const int n = opt_changes();
	const Answer a[] = {{"stay", L"Stay here", true}, {"drop", L"Do not keep", true}, {"keepall", L"Keep", true}};
	swprintf(t, 160, n == 1 ? L"You have changed one option." : L"You have changed %d options.", n), veil(), question(L"Keep the changes?", t, a, 3, true);
}
