/* The match on ONE page: the game room and Quick Battle (the user, 26 December 2026: "everything about the game room menu must be laid out in the single page"). Prototype: tools/ui/menus/room.js.
 * Left to right as one works: what is played (the map, what is unusual, the chat) - all rules in one column - who is here, whom we wait for, the start.
 * Part of newfront.cpp. The rules are not kept here: the game's own window has them, and every click calls what a click there calls. */
static const wchar_t *set_help(const char *key);

/* ---- what changed lately: a guest sees which rule the host has just touched; the host sees that a change is on its way */
static struct { char id[40]; wchar_t s[140]; DWORD at; } fresh_;
static char sent_id[40]; /* the control this PC changed last, while the others do not have it yet */
static bool is_fresh(const char *id) { return fresh_.at && !strcmp(fresh_.id, id); }
static bool on_its_way(const char *id) { return room && host && waits() && !strcmp(sent_id, id); }
static void watch_rules() /* after every change in the game's window */
{
	static int was[N_OF(RULES) + 5];
	static unsigned char *of;
	static DWORD since;
	int is[N_OF(RULES) + 5], n = 0;
	for (const Rule &r : RULES) is[n++] = here(r) ? now(r) : -1;
	is[n++] = value_of(66), is[n++] = map_now(), is[n++] = value_of(50), is[n++] = value_of(48), is[n++] = value_of(54);
	if (of != setup_win || !room) of = setup_win, since = GetTickCount(), fresh_.at = 0;
	else if (!host && GetTickCount() - since > 4000) /* what comes in the first moments is no news */
		for (int i = 0; i < n; i++) if (is[i] != was[i] && is[i] >= 0) {
			const int k = i - N_OF(RULES);
			wchar_t v[80] = L"";
			if (k < 0) { const Line l = {i, RULES[i].ctl, false}; if (!there(l)) continue; value(l, v, 80), swprintf(fresh_.s, 140, L"%.60ls: %.70ls", name_of(l), v), RULES[i].check >= 0 ? sprintf(fresh_.id, "flip:%d", i) : sprintf(fresh_.id, "list:%d", RULES[i].ctl); }
			else if (k == 1) { const Map *m = map_of(is[i]); swprintf(fresh_.s, 140, L"Map: %ls", m ? m->name : SET_NAME), strcpy(fresh_.id, "list:49"); }
			else { const int c = k == 0 ? 66 : k == 2 ? 50 : k == 3 ? 48 : 54; if (c == 54) continue; row_text(c, v, 80), swprintf(fresh_.s, 140, L"%.60ls: %.70ls", title_of(c, L"Rule"), v), sprintf(fresh_.id, "list:%d", c); }
			fresh_.at = tick_now();
			break;
		}
	memcpy(was, is, sizeof was);
}
static bool fresh_over() { if (!fresh_.at || GetTickCount() - fresh_.at < 25000) return false; return fresh_.at = 0, true; }

/* ---- the connections. In words, with a sign of its own shape, never by colour alone. What is not known is not claimed */
enum { L_GOOD, L_SLOW, L_SHAKY, L_LIVE, L_QUIET, L_JOIN };
struct Link { int kind, n; }; /* n: thousandths of a second, or seconds of silence; -1 = not known */
typedef int(__cdecl *Told)(int place, int *ms, int *lost, int *quiet); /* ronfix-core.dll, proxy/lobbylink.c: 1 = known. ms the way there and back, -1 = not measured; lost of the last 32 pings, -1; quiet: seconds since the last sign of life */
#ifdef FRONT_OFFLINE
static int __cdecl link_told(int place, int *ms, int *lost, int *quiet);
static Told links() { return link_told; }
#else
static Told links() { static Told f; static bool looked; if (!looked) { HMODULE m = GetModuleHandleW(L"ronfix-core.dll"); f = m ? (Told)GetProcAddress(m, "ronfix_link") : 0, looked = true; } return f; }
#endif
/* A game without IRoN whose player touches nothing never tells about itself (lobbytag.c), so "joining" would stand there for ever: it is said only for the first moments of a name in its place */
static bool just_came(int k, const wchar_t *name)
{
	static struct { unsigned who; DWORD at; } s[8];
	unsigned h = 2166136261u;
	for (; *name; name++) h = (h ^ *name) * 16777619u;
	if (s[k].who != h || !s[k].at) s[k] = {h, tick_now()};
	return GetTickCount() - s[k].at < 12000;
}
static Link link_of(int k)
{
	int ms = -1, lost = -1, quiet = 0, line;
	wchar_t b[96];
	person(k, b, 96, &line);
	const bool came = just_came(k & 7, b);
	if (links()) {
		if (!links()(k, &ms, &lost, &quiet)) return {came && !is_ready(k) ? L_JOIN : L_LIVE, -1};
		if (quiet >= 6) return {L_QUIET, quiet};
		if (ms >= 0) return {lost > 2 ? L_SHAKY : ms >= 200 ? L_SLOW : L_GOOD, ms};
	}
	return line < 0 ? Link{L_LIVE, -1} : Link{line, -1}; /* the sign the core writes beside the name: good, middling, bad */
}
static const wchar_t *link_words(const Link &l)
{
	static wchar_t t[4][40];
	static int at;
	static const wchar_t *const W1[] = {L"good, %d ms", L"slow, %d ms", L"unstable, %d ms", L"", L"No answer for %d s", L""}, *const W0[] = {L"good", L"slow", L"unstable", L"in the room, delay not known", L"No answer", L"joining"};
	if (l.n < 0 || !*W1[l.kind]) return W0[l.kind];
	wchar_t *o = t[at++ & 3];
	return swprintf(o, 40, W1[l.kind], l.n), o;
}
static void link_sign(int kind, float x, float y, unsigned c, unsigned back) /* 24 x 20 */
{
	y -= 10;
	if (kind <= L_SHAKY) for (int i = 0; i < 3; i++) {
		const Rect r = box(x + 1 + i * 7, y + 13 - 5 * i, 5, 5.f + 5 * i);
		if (kind == L_GOOD || !i) { fill(r, c); continue; }
		if (kind == L_SLOW) { g->DrawRectangle(r, ink(c), 1.2f); continue; }
		for (float q = r.top; q < r.bottom; q += 4) fill({r.left, q, r.right, fminf(q + 1.6f, r.bottom)}, c); /* in pieces */
	}
	else if (kind == L_LIVE) sign("M2 11L8 17L20 3", x, y, c, 2);
	else if (kind == L_QUIET) sign("M11 1L21.5 19H.5Z", x, y, c, 0, true), sign("M11 7V13M11 15V17", x, y, back, 2.2f);
	else for (int i = 0; i < 3; i++) fill(box(x + 1 + i * 8, y + 9, 4, 4), c, 2);
}
static void link_at(int k, float x, float y, float w)
{
	const Link l = link_of(k);
	const bool q = l.kind == L_QUIET, bad = l.kind == L_SLOW || l.kind == L_SHAKY;
	const unsigned c = q ? 0xFFFFF6E6 : bad ? K->bad : K->soft;
	const unsigned red = dark() ? 0xFF9A1B12 : K->bad;
	if (q) fill(box(x - 8, y - 15, w + 8, 30), red, 3);
	link_sign(l.kind, x, y, c, red);
	F(l.kind == L_LIVE && width(link_words(l)) > w - 34 ? L"delay not known" : link_words(l), x + 32, y, w - 34, c, q || bad ? BOLD : REG);
}

/* ---- the rules */
static float rule_end; /* how far down they go */
static void rule_row(const Line &l, float x, float y, float w, float h, float lw)
{
	const Rule &r = RULES[l.rule];
	const bool sw = r.check >= 0, mark = differs(l), own = usable_line(l), guest = !may_edit();
	const int st = mark ? BOLD : REG;
	char id[40], hint[40];
	wchar_t v[80];
	value(l, v, 80), sprintf(hint, "hint:%d:%d", l.rule, l.last), sprintf(id, sw ? "flip:%d" : "list:%d", sw ? l.rule : l.ctl);
	const Rect all = box(x - 6, y - h / 2, w + 12, h);
	if (is_fresh(id)) chosen_at(x - 12, y - h / 2 + 1, w + 24, h - 2);
	if (mark) bar(x - 12, y);
	area(hint, all);
	const unsigned c = own || guest || own_rules() ? K->ink : K->off;
	if (sw) {
		if (own) touch(id, all);
		F(name_of(l), x, y, w - 34 - (on_its_way(id) ? 22 : 0), c, st);
		if (on_its_way(id)) TR(L"\x2026", x + w - 28, y, K->acc, BOLD);
		tick_at(x + w - 22, y, now(r) == 1, own || guest);
		return;
	}
	F(name_of(l), x, y, lw - 10, c, st);
	static Row q[40];
	int n = 0, at = -1;
	if (l.ctl == 61 && own) for (int i = 0, m = rows_of(61, q, 40), is = value_of(61); i < m; i++) if (!q[i].grey) { if (q[i].value == is) at = n; q[n++] = q[i]; }
	if (n > 1 && at >= 0) { /* the population limit: a slider that stands only where the game has a value */
		const float vw = width(L"200", BOLD) + 14;
		if (!strcmp(held, "slide:61") && slide_at >= 0 && slide_at < n) at = slide_at;
		slider("slide:61", x + lw, y, w - lw - vw, at, n, true, h), TR(q[at].text, x + w, y, K->ink, BOLD);
		return;
	}
	if (own) field(id, v, x + lw, y, w - lw, st, h); else F(v, x + lw, y, w - lw, mark ? c : K->soft, st);
	if (on_its_way(id)) TR(L"\x2026", x + w - 18, y, K->acc, BOLD);
}
static void rule_column(float x0, float x1)
{
	const float w = x1 - x0, hw = (w - 28) / 2;
	const bool edit = may_edit() && !own_rules();
	const wchar_t *set = own_rules() ? L"" : word_of(54, 1);
	wchar_t mode_name[80];
	if (own_rules()) row_text(54, mode_name, 80), set = mode_name; else { if (!*set) set = L"Custom"; for (int k = N_OF(PRESETS) - 1; k >= 0; k--) if (preset_now(k)) set = preset_name(k); if (value_of(54) == 10) set = word_of(54, 10); }
	const float z = head(x0, x1, TOP, L"Rules") + 4;
	const bool any = edit && changes();
	const float rw = any ? width(L"Reset", BOLD) + 22 : 0;
	if (edit) { field("list:1000", set, z, TOP, fminf(x1 - z - rw - 10, width(set, BOLD) + 30), BOLD); if (any) link("reset", L"Reset", x1 - rw + 22, TOP + 1); }
	else F(set, z, TOP + 1, x1 - z, K->ink, BOLD), area("hint:rules", {z - 6, TOP - 16, x1, TOP + 16});
	/* the rows: switches stand two in a row where their words fit */
	struct Cell { Line l; signed char side; }; /* 0 left, 1 right, -1 alone */
	static Cell cells[N_OF(GROUPS)][14];
	int count_[N_OF(GROUPS)], rows = 0, groups = 0;
	for (int k = 0; k < N_OF(GROUPS); k++) {
		Line l[14];
		int n = lines_of(k, l), m = 0, wait = -1;
		for (int i = 0; i < n; i++) if (RULES[l[i].rule].check < 0) cells[k][m++] = {l[i], -1}, rows++;
		for (int i = 0; i < n; i++) if (RULES[l[i].rule].check >= 0) {
			if (width(name_of(l[i]), BOLD, 15) > hw - 36) { cells[k][m++] = {l[i], -1}, rows++; continue; }
			if (wait >= 0) { for (int j = m; j > wait + 1; j--) cells[k][j] = cells[k][j - 1]; cells[k][wait + 1] = {l[i], 1}, m++, wait = -1; }
			else wait = m, cells[k][m++] = {l[i], 0}, rows++;
		}
		count_[k] = m, groups += m > 0;
	}
	const bool late = room && host && waits() && waited > 2500; /* the core sends by itself; without that somebody has to */
	const float h = fminf(33, (FOOT - 174 - groups * 9 - (late ? 44 : 0)) / (float)(rows + groups)), lw = w * .43f;
	float y = 176;
	for (int k = 0; k < N_OF(GROUPS); k++) {
		if (!count_[k]) continue;
		label(!room && !wcscmp(GROUPS[k].name, L"Room") ? L"More" : GROUPS[k].name, x0, y, w), y += h + 1;
		for (int i = 0; i < count_[k]; i++) {
			const Cell &c = cells[k][i];
			if (c.side == 1) { rule_row(c.l, x0 + hw + 28, y - h, hw, h, lw); continue; }
			rule_row(c.l, x0, y, c.side ? w : hw, h, lw), y += h;
		}
		y += 8;
	}
	rule_end = y - 8 - h / 2;
	if (late) { const float bw = fminf(w, 220); button("send", L"Send to everybody", box(x1 - bw, FOOT - 36, bw, 36)); }
	sheet(x0, x1, room ? FOOT : ceilf(rule_end / 80) * 80);
}

/* ---- the chat of the room; the lobby's beside it */
static bool lobby_side; /* the page shows the lobby's chat */
static int chat_lines(unsigned char *b, float x, float w, float y0, float y1) /* the game's own lines (class StringBox), the newest at the bottom */
{
	unsigned char *ls = b ? ptr(b, 0xBC8) : 0, **e = 0;
	const int n = ls ? array(ls, &e) : 0, fit = (int)((y1 - y0) / 28), skip = (int)(scroll_chat / 28 + .5f);
	int k = 0;
	for (int i = n - 1; i >= 0 && k < fit + skip; i--) {
		wchar_t t[340], by[60];
		Said s;
		if (!e[i]) continue;
		text_of(e[i], t, 340), text_of(e[i] + 0x14, by, 60), split(t, by, &s);
		if (*s.who) wcscat(s.who, L":");
		const float first = *s.who ? width(s.who, BOLD) + 8 : 0;
		const Lines L = lines(s.what, w - 12, REG, 18, 8, first);
		for (int j = L.n - 1; j >= 0; j--, k++) {
			const float y = y1 - 14 - 28 * (k - skip);
			if (k < skip || k >= skip + fit) continue;
			if (!j && first) T(s.who, x, y, K->acc, BOLD);
			T(L.t[j], x + (j ? 0 : first), y, *s.who ? K->ink : K->dim);
		}
		if (!i) chat_high = fmaxf(0, (k - fit) * 28.f);
	}
	if (k >= fit + skip) chat_high = fmaxf(chat_high, scroll_chat + 28 * 4); /* there is more above; how much is seen when one gets there */
	if (!n) chat_high = 0;
	if (scroll_chat > chat_high) scroll_chat = chat_high, dirty = true;
	if (chat_high > 0) { const float all = chat_high + (y1 - y0); bar_at(x + w - 6, y0, y1, chat_high - scroll_chat, all); }
	area("chat", {x, y0, x + w, y1});
	return n;
}
static unsigned char *lobby_child(const wchar_t *name, bool field);
static wchar_t lobby_text[200]; /* what is being written to the lobby */
static void chat_column(float x0, float x1, float y)
{
	static const wchar_t *const N[] = {L"Room", L"Lobby"};
	const float w = x1 - x0;
	unsigned char *lobby = lobby_child(L"receive_chat", false);
	const bool free_ = !*focus && !*open_id && !overlay && !pop;
	lobby_side = lobby_side && lobby;
	head(x0, x1, y, L"Chat");
	if (lobby) parts("chatin", x1, y - 1, 176, N, 2, lobby_side);
	chat_lines(lobby_side ? lobby : chat_box(), x0, w, y + 34, FOOT - 50);
	const Rect r = box(x0, FOOT - 42, w - 88, 40);
	bool can_ = false;
	if (lobby_side) typed("say", lobby_text, L"Write to everybody online", r, free_), can_ = *lobby_text != 0;
	else if (unsigned char *f = say_box()) {
		static wchar_t t[300];
		text_of(f + 0x284, t, 300);
		const int at = num(f, 0x2F0), n = (int)wcslen(t);
		typed("say", t, L"Write to the room", r, free_, at < 0 ? 0 : at > n ? n : at), can_ = n > 0;
	}
	button("saysend", L"Send", box(x1 - 76, FOOT - 42, 76, 40), can_);
	sheet(x0, x1, FOOT, y);
}
/* ---- the match: the map, what is unusual in it */
static void match_column(float x0, float x1)
{
	const float w = x1 - x0, pw = fminf(w, 560), ph = pw * .53f, px0 = x0 + (w - pw) / 2, L = 104;
	const int mv = map_now(), nt = mv == 63 ? (read_pool(), ticks()) : 0;
	const Map *m = map_of(mv);
	const bool may = usable(combo(49));
	wchar_t b[200];
	map_box = box(px0, 162, pw, ph);
	head(x0, x1, TOP, L"Match");
	if (may) touch("maps", map_box); else area("hint:map", map_box);
	map_at(m ? m->pic : 0, px0, 162, pw);
	float y = 162 + ph + 30;
	T(L"Map", x0, y, K->soft);
	const wchar_t *name = m ? m->name : mv == 63 ? SET_NAME : L"";
	if (!*name) row_text(49, b, 200), name = b;
	if (is_fresh("list:49")) chosen_at(x0 - 12, y - 17, w + 24, 34);
	if (may) field("list:49", name, x0 + L, y, w - L, BOLD); else F(name, x0 + L, y, w - L, K->ink, BOLD);
	y += 36;
	wchar_t size[80];
	row_text(50, size, 80), T(title_of(50, L"Size"), x0, y, K->soft);
	if (is_fresh("list:50")) chosen_at(x0 - 12, y - 17, w + 24, 34);
	if (usable(combo(50))) field("list:50", size, x0 + L, y, w - L); else area("hint:size", box(x0 - 6, y - 17, w + 12, 34)), F(size, x0 + L, y, w - L, K->ink);
	y += 36;
	if (mv == 63) {
		swprintf(b, 200, nt ? L"%d of %d maps" : L"no map ticked", nt, npool_maps()), T(L"Map Set", x0, y, K->soft);
		if (may && npool) field("maps", b, x0 + L, y, w - L); else F(b, x0 + L, y, w - L, K->ink);
		y += 36;
	} else {
		char k[20];
		const wchar_t *t = m ? m->text : L"";
		if (m && !m->iron && m->value >= 0 && m->value < 23) { sprintf(k, "MAPSTYLE%d", m->value); if (*set_help(k)) t = set_help(k); }
		y = TB(t, x0, y, w, K->dim, REG, 18, 25, 2) + 11;
	}
	/* what is not as usual, in one look: for whoever comes into a room, and before one starts */
	static wchar_t odd[900];
	odd[0] = 0;
	if (own_rules()) row_text(54, odd, 80);
	else for (int q = 0; q < N_OF(GROUPS); q++) { Line l[14]; for (int i = 0, n = lines_of(q, l); i < n; i++) if (differs(l[i])) { wchar_t s[120]; short_words(l[i], s, 120); if (wcslen(odd) + wcslen(s) < 890) wcscat(wcscat(odd, *odd ? L", " : L""), s); } }
	y += 22;
	const wchar_t *says = *odd ? odd : L"Standard rules"; /* no heading over it (the user: "let's not write 'what is unusual here'"): the words say it themselves */
	const float z = lines(says, w, BOLD, 22).n > 3 ? 18.f : 22.f, end = room ? FOOT - 220 : FOOT;
	y = TB(says, x0, y, w, K->ink, BOLD, z, z + 9, (int)fmaxf(1, fminf(7, (end - y) / (z + 9))));
	if (room && fresh_.at) { y += 2, bar(x0 - 12, y); wchar_t s[160]; swprintf(s, 160, L"Just changed: %ls", fresh_.s), y = TB(s, x0, y, w - 4, K->acc, BOLD, 18, 27, 2); }
	sheet(x0, x1, room ? FOOT : ceilf((y - 10) / 80) * 80);
	if (room) chat_column(x0, x1, fmaxf(y + 22, 700));
}

/* ---- the people. A place is two lines: who it is and how the connection is; nation, team, strength or head start, ready */
static float SEAT = 60; /* how high a place is: more where there is room (people_column) */
/* The order of the players never changes: whoever picks a team stays where they are, nothing jumps under the mouse. The team is a word in the row, and one line
   above says who is against whom, in every kind of match (sides). What the kinds do: reverse/ui-redesign.md, "Teams" */
static bool with_teams() /* by the match, not by what this player may change: the page looks the same for host and guest, before and after "ready" */
{
	const int m = value_of(48);
	if (m == 7 || m == 11 || m == 12) return true;
	if (m < 3 || m == 8 || m == 9) return false; /* a guest's "?" from the rules before can still stand in the host's table: it means nothing here */
	for (int k = 0; k < 8; k++) if (const int v = value_of(40 + k); is_player(k) && ((v >= 0 && v < 4) || v == 5)) return true;
	return false;
}
static const wchar_t *team_name(int v) { static const wchar_t *const N[] = {L"Team 1", L"Team 2", L"Team 3", L"Team 4", L"", L"Random team"}; return v >= 0 && v < 6 ? N[v] : value_of(48) == 7 ? L"Neutral" : L"No team"; }
static int partner(int k) /* two people of one colour play one nation together (cooperative and custom matches) */
{
	const int c = value_of(16 + k), m = value_of(48);
	if (m >= 8 && m <= 12 && c >= 0 && c < 8) for (int i = 0; i < 8; i++) if (i != k && is_player(i) && value_of(16 + i) == c) return i;
	return -1;
}
static void sides(wchar_t *o, int max) /* who is against whom, in one line */
{
	const int m = value_of(48);
	int team[4] = {}, lone = 0, open = 0, pairs = 0, named = 0, all = 0;
	for (int k = 0; k < 8; k++) if (is_player(k)) {
		const int v = value_of(40 + k);
		all++, pairs += partner(k) > k;
		if (v >= 0 && v < 4) named += !team[v]++; else v == 5 ? open++ : lone++;
	}
	const wchar_t *one = m == 0 ? L"Everybody starts alone, alliances are possible" : m == 1 ? L"Every nation for itself" : m == 2 ? L"Every nation for itself, each has one to hunt" : m == 8 ? L"Two players share a nation, alliances are possible" : m == 9 ? L"Two players share a nation, each nation for itself" : 0;
	*o = 0;
	if (m == 13) return;
	if (one) { lstrcpynW(o, one, max); return; }
	if (m == 3 && named) { swprintf(o, max, L"Team 1 defends, team 2 attacks: %d v %d", team[0], team[1]); return; }
	if (open == all) lstrcpynW(o, L"All teams are drawn at the start", max);
	else if (lone == all) lstrcpynW(o, m == 11 ? L"Everybody starts alone, alliances are possible" : L"Every nation for itself", max);
	else {
		auto more = [&](const wchar_t *f, auto... a) { const int n = (int)wcslen(o); if (n < max - 2) swprintf(o + n, max - n, f, a...); };
		for (int t = 0; t < 4; t++) if (team[t]) more(*o ? L" v %d" : L"%d", team[t]);
		if (m == 7) { if (lone) more(*o ? L", %d neutral" : L"%d neutral", lone); }
		else if (open) { if (lone) more(*o ? L", %d without a team" : L"%d without a team", lone); }
		else for (int i = 0; i < lone; i++) more(*o ? L" v %d" : L"%d", 1);
		if (open) more(*o ? L", %d drawn at the start" : L"%d drawn at the start", open);
	}
	if (pairs) { const int n = (int)wcslen(o); swprintf(o + n, max - n, pairs > 1 ? L"; %d nations are shared by two" : L"; one nation is shared by two", pairs); }
}
static void seat(int k, float x, float y, float w)
{
	const float a = y - 13, b = y + 14, kx = x + w * .55f, nx = x + 32, tx = nx + w * .27f;
	const int kind = value_of(k), who = value_of(16 + k), hc = room ? 24 + k : 24;
	const bool you = room ? k == me : !k, man = !kind, menu = has_seat_menu(k);
	char id[40];
	wchar_t name[96], t[96];
	int line = -1;
	bool iron = false;
	if (room) iron = person(k, name, 96, &line); else row_text(k, name, 96);
	if (!room && !k && !kind) wcscpy(name, L"You");
	if (you) chosen_at(x - 12, y - SEAT / 2 + 1, w + 24, SEAT - 2);
	sprintf(id, "hint:s%d", k), area(id, box(x - 12, y - SEAT / 2, w + 24, SEAT));
	/* the first line */
	const int shade = room ? who : k ? k : value_of(16);
	if (usable(combo(16 + k))) sprintf(id, "list:%d", 16 + k), touch(id, box(x - 6, a - 15, 27, 30));
	colour(x, a, shade);
	const bool is_host = room && !k && man;
	const float mark = room && iron && man ? 46 : 0, tag = is_host ? width(L"host", REG, 15) + 10 : 0, most = (room && man ? kx : x + w) - nx - 14 - mark - tag, nw = fminf(most, width(name, you ? BOLD : REG) + (menu ? 26 : 4));
	sprintf(id, "man:%d", k);
	if (menu) field(id, name, nx, a, nw, you ? BOLD : REG, 28); else F(name, nx, a, nw, K->ink, you ? BOLD : REG);
	float z = nx + nw + (menu ? 10 : 6);
	if (mark > 0) picture(dark() ? L"iron-mark-light" : L"iron-mark", box(z, a - 7, 36, 13)), z += 46;
	if (tag > 0) T(L"host", z, a, K->dim, REG, 15);
	if (room && man && !you) link_at(k, kx, a, w - (kx - x)); else if (room && you) {
		const int by = partner(k);
		if (by >= 0 && with_teams()) person(by, t, 96), t[60] = 0, swprintf(name, 96, L"your PC, with %ls", t); else wcscpy(name, L"your PC");
		F(name, kx + 32, a, x + w - kx - 32, K->dim);
	}
	if (room && man && !you && link_of(k).kind == L_JOIN) return;
	/* the second */
	row_text(8 + k, t, 96);
	if (box_of_id("check9") && room && (box_of_id("check9")[0x284] & 1)) wcscpy(t, L"Random");
	if (usable(combo(8 + k))) sprintf(id, "list:%d", 8 + k), field(id, t, nx, b, tx - nx - 21, REG, 27); else F(t, nx, b, tx - nx - 14, K->soft);
	if (with_teams()) {
		const int v = value_of(40 + k);
		const wchar_t *n = team_name(v);
		if (usable(combo(40 + k))) sprintf(id, "list:%d", 40 + k), field(id, n, tx, b, kx - tx - 21, REG, 27); else F(n, tx, b, kx - tx - 10, K->soft);
	}
	const int with = partner(k);
	auto shared = [&](float at, float room_for) { wchar_t of[96], b2[120]; if (room) person(with, of, 96); else with ? row_text(with, of, 96) : (void)wcscpy(of, L"you"); swprintf(b2, 120, L"with %.90ls", of), F(b2, at, b, room_for, K->soft); };
	if (with >= 0 && !with_teams()) shared(tx, kx - tx - 10);
	t[0] = 0;
	if (kind || value_of(hc) > 0 || (room && you)) row_text(hc, t, 96); /* of a person only a head start: "Standard" says nothing */
	if (man && value_of(hc) <= 0 && !(you && usable(combo(hc)))) t[0] = 0;
	if (man && !room) t[0] = 0;
	if (*t) {
		if (man && value_of(hc) <= 0) wcscpy(t, L"No head start");
		const float sw = fminf(w - (kx - x) - (room && man && !is_host ? 112 : 0), width(t) + 30);
		if (usable(combo(hc))) sprintf(id, "list:%d", hc), field(id, t, kx, b, sw, REG, 27); else F(t, kx, b, sw, K->soft);
	}
	else if (with >= 0 && with_teams()) shared(kx, w - (kx - x) - (room && man && !is_host ? 112 : 0));
	if (!room || !man || is_host) return;
	if (is_ready(k)) TR(L"ready", x + w, b, K->ok), done_at(x + w - width(L"ready") - 26, b); else TR(L"not ready", x + w, b, K->dim); /* red is for what is wrong: slow, unstable, no answer */
}
static void person_or_you(int k, wchar_t *o) { if (room) person(k, o, 96); else if (k) row_text(k, o, 96); else wcscpy(o, L"You"); }
/* whom and what the start waits for: the worst first and by name */
struct Reason { int kind; wchar_t s[420]; int fit; }; /* 0 to know, 1 done, 2 it holds the start up, 3 something is wrong with it; fit: the map size that would be right, one more than its number */
static int reasons(Reason *o, int max)
{
	const int n = count(), size = value_of(50), left = counting();
	int k = 0, m = 0, who[8], late = 0;
	wchar_t b[96], sz[80];
	auto put = [&](int kind, const wchar_t *f, auto... a) { if (k < max) o[k].kind = kind, o[k].fit = 0, swprintf(o[k++].s, 420, f, a...); };
	row_text(50, sz, 80);
	if (wchar_t *p = wcschr(sz, '(')) p[p > sz ? -1 : 0] = 0;
	const bool odd = size >= 0 && size < 7 && (n < FITS_LO[size] || n > FITS_HI[size]);
	if ((host || !room) && n > 1 && left < 0) { /* what the game itself refuses at the start (SetupWin::validate_start, 0x5BAC20), said before the click; the button stays the game's */
		const int mode = value_of(48), fits = mode >= 4 && mode <= 6 ? mode - 2 : 8;
		int team[4] = {}, most = 0, apart = -1;
		for (int i = 0; i < 8; i++) if (is_player(i)) {
			const int v = value_of(40 + i), p = partner(i);
			if (v >= 0 && v < 4 && ++team[v] > team[most]) most = v;
			if (p > i && value_of(40 + p) != v) apart = i;
		}
		wchar_t c[96];
		if (mode == 13) ;
		else if (apart >= 0) person_or_you(apart, b), person_or_you(partner(apart), c), put(2, L"%.40ls and %.40ls share a nation: they need the same team.", b, c);
		else if (team[most] == n) put(2, L"All are in team %d: nobody to play against.", most + 1);
		else if (team[most] > fits) put(2, L"Team %d has %d players, in this kind of match %d are the most.", most + 1, team[most], fits);
		else if (fits < 8 && n < 2 * fits - 1) put(2, L"Teams of %d need at least %d players.", fits, 2 * fits - 1);
	}
	if (!room) {
		if (n < 2) put(2, L"%ls", L"Add a computer to play against."); else put(1, n == 2 ? L"One computer is in." : L"%d computers are in.", n - 1);
		if (odd) put(0, L"%ls maps are made for %ls.", sz, SIZE_FOR[size]), o[k - 1].fit = size_for(n) + 1;
		return k;
	}
	struct { int k; Link l; bool late; } all[8];
	for (int i = 0; i < 8; i++) if (is_player(i) && !value_of(i) && i != me) { /* silent, not ready, joining */
		const Link l = link_of(i);
		const bool unready = i && !is_ready(i);
		if (l.kind == L_QUIET || l.kind == L_JOIN || unready) all[m++] = {i, l, unready};
	}
	auto worth = [](const Link &l) { return l.kind == L_QUIET ? 1000 + l.n : l.kind == L_JOIN ? 0 : 1; };
	for (int i = 1; i < m; i++) for (int j = i; j && worth(all[j].l) > worth(all[j - 1].l); j--) { auto q = all[j]; all[j] = all[j - 1], all[j - 1] = q; }
	auto why = [&](const Link &l, wchar_t *t) { if (l.kind == L_QUIET) l.n < 0 ? (void)wcscpy(t, L"no answer") : (void)swprintf(t, 60, L"no answer for %d s", l.n); else wcscpy(t, l.kind == L_JOIN ? L"joining" : L"not ready"); };
	if (left >= 0) put(1, L"%ls", host ? L"It begins. You can still stop it." : L"It begins.");
	else if (!host && me >= 0 && !is_ready(me)) put(2, L"%ls", L"You are not ready yet.");
	if (host && left < 0 && reminded && GetTickCount() - reminded < 5000) put(1, L"%ls", L"The chat reminds them now.");
	if (m) {
		wchar_t t[60], more[320] = L"";
		bool waits = false; /* all are ready: the host may start, whoever is silent */
		for (int i = 0; i < m; i++) waits |= all[i].late;
		person(all[0].k, b, 96), why(all[0].l, t), put(all[0].l.kind == L_QUIET ? 3 : 2, waits ? L"Waiting for %.60ls: %ls" : L"%.60ls: %ls", b, t);
		for (int i = 1; i < m && i < 4; i++) person(all[i].k, b, 60), why(all[i].l, t), swprintf(more + wcslen(more), 90, all[i].l.kind == L_QUIET ? L"%ls%.40ls gives %ls" : L"%ls%.40ls is %ls", i > 1 ? L", " : L"", cut(b, 210), t);
		if (m > 4) swprintf(more + wcslen(more), 30, L" and %d more", m - 4);
		if (*more) put(0, L"%ls", more);
	} else if (host && n < 2) put(2, L"%ls", L"Nobody else is here yet.");
	else if (left < 0 && (host || (me >= 0 && is_ready(me)))) { if (host) put(1, L"%ls", L"Everybody is ready."); else person(0, b, 96), put(1, L"Everybody is ready. %.60ls starts the match.", b); }
	wchar_t weak[200] = L"";
	for (int i = 0; i < 8 && late < 2; i++) if (is_player(i) && !value_of(i) && i != me) { const Link l = link_of(i); if (l.kind == L_SLOW || l.kind == L_SHAKY) person(i, b, 40), swprintf(weak + wcslen(weak), 90, L"%ls%.40ls: connection %ls", late++ ? L"; " : L"", cut(b, 210), link_words(l)); }
	if (*weak) put(0, L"%ls", weak);
	if (odd && n > 1) put(0, L"%ls maps are made for %ls.", sz, SIZE_FOR[size]), o[k - 1].fit = size_for(n) + 1;
	wchar_t need[80] = L"", bare[100] = L"";
	int nb = 0;
	for (const Rule &r : RULES) if ((r.check == 29703 || r.check == 29702) && now(r) == 1) wcscat(wcscat(need, *need ? L" and " : L""), r.label);
	for (int i = 0; i < 8 && *need; i++) if (is_player(i) && !value_of(i) && i != me && !person(i, b, 40)) { if (nb++ < 2) wcscat(wcscat(bare, *bare ? L" and " : L""), cut(b, 200)); }
	if (nb) put(0, nb > 1 ? L"%ls works only when everybody has IRoN: %ls do not." : L"%ls works only when everybody has IRoN: %ls does not.", need, bare);
	(void)who;
	return k;
}
static int silent_ones(int *who) { int n = 0; for (int k = 0; k < 8; k++) if (is_player(k) && !value_of(k) && k != me && link_of(k).kind == L_QUIET) who[n++] = k; return n; } /* ready or not */
static int free_places() { int n = 0; for (int k = 0; k < 8; k++) n += !is_player(k) && value_of(k) == 4; return n; }
static void people_column(float x0, float x1)
{
	const float w = x1 - x0;
	const int n = count(), left = counting();
	const bool edit = may_edit();
	wchar_t b[160], mode_[80];
	seats_at = {x0 - 12, 88, x1 + 12, FOOT};
	swprintf(b, 160, L"%d of %d", n, room && n + free_places() < 8 ? n + free_places() : 8), row_text(48, mode_, 80); /* the places the room has: closed ones do not count */
	const float z = head(x0, x1, TOP, L"Players", b), tw = fminf(x1 - z, width(mode_, BOLD) + 30);
	if (is_fresh("list:48")) chosen_at(x1 - tw - 10, TOP - 17, tw + 20, 34);
	if (usable(combo(48))) field("list:48", mode_, x1 - tw, TOP, tw, BOLD); else FR(mode_, x1, TOP + 1, tw, K->ink, BOLD), area("hint:mode", box(x1 - tw, TOP - 16, tw, 32));
	float y = 176;
	sides(b, 160), F(b, x0, y, w, K->soft), y += 22;
	{ /* as high for eight as for two and the same in every kind of match, so that nothing moves when somebody comes in or a rule changes */
		const float used = y + 22 + 8 + 30, below = FOOT - 96 - (room ? 4 : 2) * 27 - 12;
		SEAT = floorf((below - used) / 8), SEAT = SEAT < 56 ? 56 : SEAT > 72 ? 72 : SEAT;
	}
	for (int k = 0; k < 8; k++) if (is_player(k)) seat(k, x0, y + SEAT / 2, w), y += SEAT;
	y += 22;
	y += 8;
	float x = x0;
	if (room && usable(child(setup_win, L"invite", 3))) x += link("invite", L"Invite", x, y) + 26;
	if (edit && n < 8) x += link("add", L"Add a computer", x, y) + 26;
	if (room) {
		const int f = free_places();
		swprintf(b, 160, n > 7 ? L"All places taken" : !f ? L"No free place" : f == 1 ? L"One free place" : L"%d free places", f);
		if (edit && n < 8) field("list:1004", b, x, y, width(b) + 28), x += width(b) + 54; else T(b, x, y, K->dim), x += width(b) + 26;
		static Row r[60];
		int bans = 0;
		for (int i = 0, k = host && usable(combo(BANS)) ? rows_of(BANS, r, 60) : 0; i < k; i++) bans += r[i].value < 512;
		if (bans) { swprintf(b, 160, L"Banned: %d", bans); const float cw = width(b) + 28; if (x + cw > x1) x = x0, y += 34; field("list:2000", b, x, y, cw); }
	}
	sheet(x0, x1, FOOT);
	/* below, always at the same place: the reason, then the button */
	static Reason why[10];
	const int nr = reasons(why, 10);
	struct { const wchar_t *s; int kind, i, j, fit; } show_[24];
	static wchar_t kept[24][160];
	char fit_[12];
	int k = 0, room_ = (int)((FOOT - 96 - y - 24) / 27);
	if (room_ < 1) room_ = 1;
	for (int i = 0; i < nr && k < room_; i++) { /* what does not fit ends in dots */
		const Lines L = lines(why[i].s, w - (why[i].kind == 1 ? 30 : 0), why[i].kind ? BOLD : REG, i || !why[i].kind ? 18.f : 21.f, room_ - k < 2 ? 1 : 2);
		for (int j = 0; j < L.n && k < 24; j++) wcscpy(kept[k], L.t[j]), show_[k] = {kept[k], why[i].kind, i, j, j == L.n - 1 ? why[i].fit : 0}, k++;
	}
	float yy = FOOT - 92 - 27.f * (k - 1);
	for (int i = 0; i < k; i++, yy += 27) {
		const auto &s = show_[i];
		if (s.kind == 1 && !s.j) done_at(x0, yy);
		T(s.s, x0 + (s.kind == 1 ? 30 : 0), yy, s.kind == 3 ? K->bad : K->ink, s.kind ? BOLD : REG, s.i || !s.kind ? 18.f : 21.f);
		if (s.fit && edit && usable(combo(50))) { /* and what would be right, one click away */
			wchar_t name[80], z_[100];
			const float at = x0 + width(s.s) + 14;
			value_text(50, s.fit - 1, name, 80, true);
			if (*name) swprintf(z_, 100, L"Take %ls", name);
			if (wchar_t *p = *name && at + width(z_, BOLD) > x1 ? wcschr(z_, '(') : 0) p[p[-1] == ' ' ? -1 : 0] = 0;
			if (*name && at + width(z_, BOLD) <= x1 + 2) { sprintf(fit_, "fit:%d", s.fit - 1), link(fit_, z_, at, yy); }
		}
	}
	const float bw = fminf(300, w * .5f);
	const Rect big = box(x1 - bw, FOOT - 64, bw, 64);
	if (!room) { main_button("start", L"Start", big, n > 1 && usable(child(setup_win, L"start", 3))); return; }
	if (left >= 0) { swprintf(b, 160, host ? L"Stop  %d" : L"Starts in %d", left), main_button(host ? "back" : "ready", b, big, left > 0); return; } /* the game's own Back stops a countdown */
	if (!host) { main_button("ready", me >= 0 && is_ready(me) ? L"Not ready" : L"Ready", big, me >= 0 && usable(ptr(setup_win, 0x2220 + 4 * me))); return; }
	int who[8];
	const int late = waited_for(who);
	if (late && n > 1) {
		if (late == 1) person(who[0], mode_, 60), swprintf(b, 160, L"Remind %ls", mode_); else swprintf(b, 160, L"Remind these %d", late);
		const float sw = fminf(w - bw - 16, width(b, BOLD) + 40);
		button("start", cut(b, sw - 24, BOLD), box(x1 - bw - 16 - sw, FOOT - 64, sw, 64), !(reminded && GetTickCount() - reminded < 5000));
	}
	const bool can_ = !late && n > 1 && usable(child(setup_win, L"start", 3));
	const int silent = can_ ? silent_ones(who) : 0;
	if (silent) {
		if (silent == 1) person(who[0], mode_, 60), swprintf(b, 160, L"%ls is not answering", cut(mode_, bw - 160, REG, 17)); else swprintf(b, 160, L"%d are not answering", silent);
		main_button_but("start", L"Start anyway", b, big);
	} else main_button(late ? "" : "start", L"Start", big, can_);
}
static void match_page()
{
	ground(room ? L"consummation" : L"savage"), ground_draw();
	const float g2 = GAP(), w = E1 - E0 - 2 * g2, a1 = E0 + w * .3125f, b0 = a1 + g2, b1 = b0 + w * .307f;
	wchar_t name[80] = L"Quick Battle", b[120] = L"";
	if (room) {
		const int open = room_name(name, 80);
		wchar_t of[80];
		if (host) wcscpy(b, open < 0 ? L"" : open == 0 ? L"only with an invitation" : L"open to everybody"); else person(0, of, 80), swprintf(b, 120, L"room of %.60ls", of);
		if (!*name) wcscpy(name, host ? L"Your room" : L"Game room");
	}
	float x = title(name, "back", w * .42f);
	if (may_edit()) button("list:1003", L"Setups", box(x, 39, 104, 36)), x += 104 + 24;
	if (*b) F(b, x, 57, E1 - 134 - x, K->dim);
	if (usable(child(setup_win, room ? L"options" : L"options_solo", 3))) button("press:0", L"Options", box(E1 - 110, 39, 110, 36));
	match_column(E0, a1), rule_column(b0, b1), people_column(b1 + g2, E1);
}
