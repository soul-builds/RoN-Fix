/* The Online page: the list of rooms, the lobby's chat and "Create a room". Part of newfront.cpp.
 * The game's own window (class GameSpyGroup) stays loaded underneath and does the work: it asks the service for the list, keeps the chosen row, joins, creates, leaves.
 * What the page adds: every rule of a room before one joins (the search brings them all along, the old list shows three of them), a search field, filters, and
 * people, map and rules in one place. It asks the service for nothing by itself: a new list only comes with "Refresh" or F5, as in the game.
 * Rows -> rooms: a row's entry +0x44 is the key of the window's map at +0x92C, whose value is the room's id; the lobby manager's vtable +0x54 gives the room (class Lobby). */
struct Room {
	unsigned id; /* made from the service's id: the same room after a new list */
	unsigned char *entry;
	wchar_t name[80], host[40], elo[16], what[300], find[560];
	int in, max, cpu, flags, changes;
	signed char v[30]; /* the settings under the numbers of the set-up window's lists, 48 to 77; -1 = not said */
	bool locked, ranked, iron, only; /* only: for IRoN players only */
	int npeople; /* -1 = the names are not known */
	wchar_t people[8][40];
};
static Room rooms[200];
static int nrooms, order_of[200], norder;
static wchar_t seek[40], chat_text[200], room_title[80];
enum { W_FREE, W_IRON, W_STD, W_OPEN, W_RANKED, W_UNRANKED, W_COMPUTERS, WANTS };
static bool want[WANTS], chat_on, chat_types; /* chat_on: the lobby's chat is open; chat_types: letters go into it, else into the search field */
static int sort_by, sort_down;
static float scroll_rooms, rooms_high, scroll_people, people_high;
static DWORD asked; /* when the last new list was asked for */
static const wchar_t *const WANT[WANTS] = {L"Has a free place", L"IRoN host", L"Standard rules", L"No password", L"Ranked", L"Not ranked", L"Against computers"};
static const wchar_t *const SIZE_NAME[] = {L"Tiny", L"Arena", L"Small", L"Standard", L"Large", L"Huge", L"Big Huge"};
/* the names under which a room tells its settings; the byte in the settings (ConnectionData +0x298 on) has the number of the set-up window's list */
static const struct { const char *key; int ctl; } SAYS[] = {{"teamstyle", 48}, {"map_style", 49}, {"map_size", 50}, {"gamespeed", 53}, {"gamerules", 54}, {"starting_town", 56}, {"starting_resources", 57}, {"tech_cost", 59}, {"reveal_map", 60}, {"pop_limit", 61}, {"rush_rules", 62},
	{"cannontime", 63}, {"starting_technology", 64}, {"ending_technology", 66}, {"elimination", 67}, {"victory", 68}, {"wonderwin", 69}, {"popwin", 71}, {"script_type", 76}};

static unsigned char *kid(unsigned char *w, const wchar_t *name, bool field, int depth = 3) /* like child(), but a field and a button may have the same name ("send") */
{
	int n = w ? num(w, 0xA0) : 0;
	unsigned char **k = w ? (unsigned char **)ptr(w, 0xAC) : 0;
	wchar_t t[48];
	for (int i = 0; k && i < n; i++) {
		if (!k[i]) continue;
		text_of(k[i] + 0x10, t, 48);
		if (!_wcsicmp(t, name) && (*(unsigned char **)k[i] == va(0xB2EF1C)) == field) return k[i]; /* class EditBox */
		if (depth) if (unsigned char *r = kid(k[i], name, field, depth - 1)) return r;
	}
	return 0;
}
static void game_string(unsigned char *s, const wchar_t *t) { size_t n = wcslen(t); memset(s, 0, 0x14), memcpy(s, &t, 4), *(unsigned short *)(s + 4) = *(unsigned short *)(s + 8) = (unsigned short)n, s[10] = 1, s[11] = *va(0xCC2311); } /* class String over letters of ours */
static void put_text(unsigned char *e, const wchar_t *t) /* EditBox::set_text */
{
	unsigned char s[0x14];
	if (e) game_string(s, t), ((void(__thiscall *)(void *, void *))va(0x530F70))(e, s);
}
static bool can_press(const wchar_t *name) { return usable(kid(online_win, name, false)); }
static void press_online(const wchar_t *name) { unsigned char *b = kid(online_win, name, false); if (usable(b)) (*(void(__thiscall **)(void *, void *))(*(unsigned char **)online_win + 0x2A8))(online_win, b); }
static void press_create(const wchar_t *name) { unsigned char *b = kid(create_win, name, false); if (usable(b)) (*(void(__thiscall **)(void *, void *))(*(unsigned char **)create_win + 0x2AC))(create_win, b + 0x10); }
/* ---- reading the rooms */
static const unsigned char *key_of(unsigned char *win, unsigned char *entry) /* std::map<int, std::wstring>: node left, parent, right, end mark at +0xD, key +0x10, text +0x14 */
{
	unsigned char *head = ptr(win, 0x92C), *q = head ? ptr(head, 4) : 0;
	const int key = num(entry, 0x44);
	for (int deep = 0; q && q != head && deep < 64; deep++) {
		if (IsBadReadPtr(q, 0x2C) || q[0xD]) return 0;
		if (num(q, 0x10) == key) return num(q, 0x24) > 0 && num(q, 0x24) < 200 ? q + 0x14 : 0;
		q = ptr(q, num(q, 0x10) < key ? 8 : 0);
	}
	return 0;
}
static const wchar_t *wide_of(const unsigned char *s) { return (const wchar_t *)(num(s, 20) > 7 ? ptr(s, 0) : s); }
static unsigned char *lobbies() { unsigned char *p = ptr(va(0xCC4B40), 0); if (p) p = ptr(p, 0); if (p) p = ptr(p, 0); return p ? ptr(p, 0x28) : 0; }
static int row_at(int ctl, int v) /* the row of a value: only two lists are not in the order of their values */
{
	static const signed char WIN[] = {0, 2, 8, 5, 3, 1, 9, 7, 4, 6};
	if (ctl != 68) return v;
	for (int i = 0; i < 10; i++) if (WIN[i] == v) return i;
	return -1;
}
static int said_by(const Room &r, int ctl) { return ctl >= 48 && ctl < 78 ? r.v[ctl - 48] : -1; }
/* a rule of the room in the game's own words: its name, its value, and both as short as they can be understood ("Nomad", "Resources: Low", "Free Pause"); false = as usual, or not said. all: also the room's own switches */
static bool rule_words(const Room &m, const Line &l, wchar_t *label, wchar_t *value, wchar_t *say_, bool all)
{
	const Rule &r = RULES[l.rule];
	const int v = r.check >= 0 ? (m.flags < 0 || r.check > 31 ? -1 : m.flags >> r.check & 1) : said_by(m, l.ctl), mode = said_by(m, 48);
	label[0] = value[0] = say_[0] = 0;
	if (v < 0 || r.where == 2 || r.check == 0 || r.ctl == 77 || (r.where == 1 && !all && r.check != 6 && r.check != 9 && r.check != 10)) return false; /* the pause, drawn teams and drawn nations concern whoever comes in */
	const int i = r.check >= 0 ? v : row_at(l.ctl, v), std = l.last ? 6 : r.kind == AGES ? 0 : r.std;
	if (i < 0 || i == std || (l.ctl == 69 && i == 8 && mode >= 4 && mode <= 6)) return false; /* 14 wonder points are the standard of the fixed teams */
	const wchar_t *w = r.check >= 0 ? i ? L"On" : L"Off" : word_of(l.ctl, v);
	if (!*w) w = r.kind == AGES ? v < r.n - l.last ? r.opt[v + l.last] : L"" : i < r.n ? r.opt[i] : L"";
	if (!*w) return false;
	const Said_of *s = said_of(l.ctl);
	lstrcpynW(label, name_of(l), 60), lstrcpynW(value, w, 80);
	if (r.check >= 0 && i) wcscpy(say_, label); else if (s && s->alone) wcscpy(say_, value); else swprintf(say_, 80, L"%.38ls: %.38ls", label, value);
	return true;
}
template <class F> static void every_rule(F f) { for (int i = 0; i < N_OF(RULES); i++) { f(Line{i, RULES[i].ctl, false}); if (RULES[i].kind == AGES) f(Line{i, 66, true}); } }
static const wchar_t *mode_of(int v) { const wchar_t *t = word_of(48, v); if (*t) return t; for (const Mode &m : MODES) if (m.value == v) return m.name; return L""; }
static const wchar_t *size_of(int v) /* without the number of players, which stands beside it */
{
	static wchar_t t[4][40];
	static int at;
	wchar_t *o = t[at++ & 3];
	lstrcpynW(o, word_of(50, v), 40);
	if (!*o && v >= 0 && v < N_OF(SIZE_NAME)) wcscpy(o, SIZE_NAME[v]);
	if (wchar_t *p = wcschr(o, '(')) p[p > o ? -1 : 0] = 0;
	return o;
}
/* who is inside, from IRoN's own part (proxy/roomlist.c), when it says so: "2|hName|hName|c3" after the host's id */
typedef int(__cdecl *Inside)(const char *id, char *out, int max);
#ifdef FRONT_OFFLINE
static int __cdecl room_inside(const char *id, char *out, int max);
static Inside inside() { return room_inside; }
#else
static Inside inside() { static Inside f; static bool looked; if (!looked) { HMODULE m = GetModuleHandleW(L"ronfix-core.dll"); f = m ? (Inside)GetProcAddress(m, "ronfix_room") : 0, looked = true; } return f; }
#endif
static void people_of(Room &m, const wchar_t *id)
{
	char u[96], b[300];
	m.npeople = -1, m.iron = m.only = false;
	if (!inside() || !WideCharToMultiByte(CP_UTF8, 0, id, -1, u, sizeof u, 0, 0) || inside()(u, b, sizeof b) <= 0) return;
	m.iron = b[0] == '1' || b[0] == '2', m.only = b[0] == '2'; /* 0 the host has no IRoN, 1 he has, 2 a room for IRoN players only */
	for (char *p = strchr(b, '|'); p && m.npeople < 8; p = strchr(p, '|')) {
		char *e = strchr(++p, '|');
		if (m.npeople < 0) m.npeople = 0;
		if (m.npeople == 8) break;
		wchar_t *o = m.people[m.npeople++];
		if (e) *e = 0;
				if (*p == 'c') *word_of("difficulties", p[1] - '0') ? swprintf(o, 40, L"Computer, %.20ls", word_of("difficulties", p[1] - '0')) : swprintf(o, 40, L"Computer"); else if (!MultiByteToWideChar(CP_UTF8, 0, p + 1, -1, o, 40)) o[39] = 0;
		if (!e) break;
		*e = '|', p = e;
	}
}
static void read_room(Room &m, unsigned char *entry)
{
	memset(&m, 0, sizeof m), m.entry = entry, m.flags = m.npeople = -1, memset(m.v, -1, sizeof m.v);
	const unsigned char *id = key_of(online_win, entry);
	unsigned char *all = lobbies(), *p = id && all ? (*(unsigned char *(__thiscall **)(void *, const void *))(*(unsigned char **)all + 0x54))(all, id) : 0;
	if (!p || IsBadReadPtr(p, 0xBC)) return;
	for (const wchar_t *c = wide_of(id); *c; c++) m.id = m.id * 31 + *c;
	unsigned char *vt = *(unsigned char **)p;
	const char *s = (const char *)ptr(p, 8);
	auto of = [&](const char *k) { return (*(int(__thiscall **)(void *, const char *))(vt + 0x48))(p, k); };
	auto str = [&](const char *k) { const char *q = ((const char *(__thiscall *)(void *, const char *))va(0xA47E50))(p, k); return q ? q : ""; };
	if (!s || IsBadReadPtr(s, 1) || !MultiByteToWideChar(CP_UTF8, 0, s, -1, m.name, 80)) m.name[79] = 0;
	if (num(p, 0xC + 16) > 0 && num(p, 0xC + 16) < 64) lstrcpynW(m.host, wide_of(p + 0xC), 40);
	m.in = (*(int(__thiscall **)(void *))(vt + 0x38))(p), m.max = (*(int(__thiscall **)(void *))(vt + 0x3C))(p), m.cpu = num(p, 0xA0);
	for (auto &k : SAYS) { int v = of(k.key); m.v[k.ctl - 48] = v >= 0 && v < 127 ? (signed char)v : -1; }
	m.flags = of("lobby_flags"), m.ranked = of("is_ranked") > 0, m.locked = *str("has_password") != 0;
	MultiByteToWideChar(CP_UTF8, 0, str("elorank"), -1, m.elo, 16), m.elo[15] = 0;
	people_of(m, wide_of(id));
	if (!wcsncmp(m.name, L"[IRoN only] ", 12)) m.iron = m.only = true, wmemmove(m.name, m.name + 12, wcslen(m.name + 12) + 1); /* how the core marks such a room in the old list */
	wchar_t a[80], b[80], c[80];
	every_rule([&](const Line &l) { if (rule_words(m, l, a, b, c, false)) { m.changes++; if (wcslen(m.what) + wcslen(c) < 296) wcscat(wcscat(m.what, *m.what ? L", " : L""), c); } });
	if (!*m.what) { const int set = said_by(m, 54); wcscpy(m.what, set == 10 ? L"A scenario" : L"Standard rules"); }
	const Map *map = map_of(said_by(m, 49));
	swprintf(m.find, 560, L"%ls %ls %ls %ls %ls %ls%ls%ls%ls", m.name, m.host, map ? map->name : L"", size_of(said_by(m, 50)), mode_of(said_by(m, 48)), m.what, m.iron ? L" iron" : L"", m.ranked ? L" ranked" : L"", m.locked ? L" password" : L"");
	for (int i = 0; i < m.npeople; i++) if (wcslen(m.find) < 510) wcscat(wcscat(m.find, L" "), m.people[i]);
	_wcslwr(m.find);
}
static unsigned char *room_list() { unsigned char *w = online_win ? ptr(online_win, 0x868) : 0; return w && !IsBadReadPtr(w, 0xBFC) ? w : 0; }
static int entries(unsigned char ***e) { unsigned char *w = room_list(); *e = w ? (unsigned char **)ptr(w, 0xBF8) : 0; int n = *e ? num(w, 0xBEC) : 0; return n < 0 ? 0 : n; }
static void read_rooms() /* when the game has made its list anew */
{
	static unsigned char *of;
	static int stamp, count;
	static DWORD at;
	unsigned char **e;
	int n = entries(&e);
	const int now_ = online_win ? num(online_win, 0x86C) : 0;
	if (of == online_win && stamp == now_ && count == n && GetTickCount() - at < 3000) return; /* the names from IRoN may come a little later */
	of = online_win, stamp = now_, count = n, at = GetTickCount(), nrooms = 0;
	for (int i = 0; i < n && nrooms < N_OF(rooms); i++) if (e[i]) { read_room(rooms[nrooms], e[i]); if (rooms[nrooms].id) nrooms++; }
}
static Room *chosen() { unsigned char *w = room_list(), *e = w ? ptr(w, 0x278) : 0; for (int i = 0; e && i < nrooms; i++) if (rooms[i].entry == e) return &rooms[i]; return 0; }
static Room *room_by(unsigned id) { for (int i = 0; i < nrooms; i++) if (rooms[i].id == id) return &rooms[i]; return 0; }
static bool still_there(const Room *m) { unsigned char **e; int n = entries(&e); for (int i = 0; i < n; i++) if (e[i] == m->entry) return true; return false; }
static void choose_room(Room *m) { if (m && still_there(m)) ((void(__thiscall *)(void *, void *))va(0x5342A0))(room_list(), m->entry); } /* ListBox2::set_selected */
static bool is_free(const Room &m) { return m.max <= 0 || m.in < m.max; }
static bool wanted_room(const Room &m)
{
	if ((want[W_FREE] && !is_free(m)) || (want[W_IRON] && !m.iron) || (want[W_STD] && m.changes) || (want[W_OPEN] && m.locked) || (want[W_RANKED] && !m.ranked) || (want[W_UNRANKED] && m.ranked) || (want[W_COMPUTERS] && m.cpu <= 0)) return false;
	wchar_t q[40], *next = 0;
	wcscpy(q, seek), _wcslwr(q);
	for (wchar_t *t = wcstok(q, L" ,", &next); t; t = wcstok(0, L" ,", &next)) if (!wcsstr(m.find, t)) return false; /* every word, wherever it stands */
	return true;
}
static int before(const Room &a, const Room &b)
{
	int d = 0;
	const Map *p = map_of(said_by(a, 49)), *q = map_of(said_by(b, 49));
	switch (sort_by) {
	case 1: d = _wcsicmp(a.name, b.name); break;
	case 2: d = b.in - a.in; break;
	case 3: d = _wcsicmp(p ? p->name : L"", q ? q->name : L""); break;
	case 4: d = a.changes - b.changes; if (!d) d = _wcsicmp(a.what, b.what); break;
	case 5: d = _wtoi(b.elo) - _wtoi(a.elo); break;
	case 6: d = said_by(b, 50) - said_by(a, 50); break;
	case 7: d = _wcsicmp(mode_of(said_by(a, 48)), mode_of(said_by(b, 48))); break;
	}
	if (d) return sort_down ? -d : d;
	if (is_free(a) != is_free(b)) return is_free(a) ? -1 : 1; /* what one can join first, the fullest on top: those start soonest */
	return b.in - a.in;
}
static void in_order()
{
	norder = 0;
	for (int i = 0; i < nrooms; i++) if (wanted_room(rooms[i])) {
		int k = norder++;
		for (; k > 0 && before(rooms[i], rooms[order_of[k - 1]]) < 0; k--) order_of[k] = order_of[k - 1];
		order_of[k] = i;
	}
}
static bool old_filter() { static const unsigned AT[] = {0xECD3C5, 0xECD3D4, 0xECD3EC, 0xECD3F4, 0xECD3FA, 0xECD407, 0xECD40D, 0xECD40E, 0xECD40F, 0xECD410, 0xECD411, 0xECD412, 0xECD413}; for (unsigned a : AT) if (*va(a)) return true; return false; } /* the filter window's switches: they hide rooms from this page too */
/* ---- drawing. Prototype: rooms() in tools/ui/menus/pages.js */
static const wchar_t *sort_name(int k) { static const wchar_t *const N[] = {L"Free places first", L"Sorted by name", L"Sorted by players", L"Sorted by map", L"Sorted by rules", L"Sorted by ELO", L"Sorted by map size", L"Sorted by teams"}; return k >= 0 && k < N_OF(N) ? N[k] : N[0]; }
enum { SORTS_ = 8, ROWS_ = 12 };
static float tick_word(const char *id, const wchar_t *s, float xr, bool on) /* a tick with its words, ending at xr; returns where the next one ends */
{
	const float w = width(s, BOLD);
	touch(id, box(xr - w - 40, TOP - 18, w + 46, 36)), T(s, xr - w, TOP + 1, K->ink, on ? BOLD : REG), tick_at(xr - w - 32, TOP, on);
	return xr - w - 62;
}
static void create_side(float x0, float x1);
static void room_side(float x0, float x1)
{
	Room *m = chosen();
	const float w = x1 - x0, pw = fminf(392, w - 8), ph = pw * .53f, mw = (w + 16) * .6f;
	const wchar_t *why = L"";
	wchar_t b[200];
	if (!m) head(x0, x1, TOP, L"No room chosen"), map_at(0, (x0 + x1 - pw) / 2, 276 - ph / 2, pw), T(L"Click a room: its map, rules and players stand here.", x0, ROW(6), K->dim);
	else {
		const Map *map = map_of(said_by(*m, 49));
		const wchar_t *size = size_of(said_by(*m, 50));
		head(x0, x1, TOP, cut(m->name, w, BOLD, 22), 0, true), map_at(map ? map->pic : 0, (x0 + x1 - pw) / 2, 276 - ph / 2, pw);
		TR(size, x1, ROW(6) + 2, K->dim), F(map ? map->name : L"Another map", x0, ROW(6), w - width(size) - 16, K->head, BOLD, 24);
		T(L"Teams", x0, ROW(7) - 4, K->dim), F(mode_of(said_by(*m, 48)), x0 + 64, ROW(7) - 4, w - 64 - (*m->elo ? 90 : 0), K->ink);
		if (*m->elo) swprintf(b, 200, L"ELO %ls", m->elo), TR(b, x1, ROW(7) - 4, K->dim);
		/* every rule that is not the standard, also the room's own switches: as many lines as there are */
		static wchar_t what[600];
		wchar_t label_[60], value_[80], say_[80];
		what[0] = 0;
		every_rule([&](const Line &l) { if (rule_words(*m, l, label_, value_, say_, true) && wcslen(what) + wcslen(say_) < 590) wcscat(wcscat(what, *what ? L", " : L""), say_); });
		if (!*what) wcscpy(what, said_by(*m, 54) == 10 ? L"A scenario: its own rules" : L"Standard");
		T(L"Rules", x0, ROW(7) + 24, K->dim), TB(what, x0 + 64, ROW(7) + 24, w - 64, K->ink, m->changes ? BOLD : REG, 18, 26, 2);
		swprintf(b, 200, L"%d of %d", m->in, m->max), head(x0, x1, TOP + 424, L"Players", b);
		int n = 0;
		auto place_ = [&](const wchar_t *s, unsigned c, int st) { F(s, x0 + n % 2 * w / 2, ROW(10.6f + n / 2), w / 2 - 12, c, st), n++; };
		if (m->npeople > 0) for (int i = 0; i < m->npeople; i++) place_(m->people[i], K->ink, !_wcsicmp(m->people[i], m->host) ? BOLD : REG); /* the host in bold */
		else { place_(m->host, K->ink, BOLD); if (m->cpu > 0) swprintf(b, 200, m->cpu == 1 ? L"%d computer" : L"%d computers", m->cpu), place_(b, K->ink, REG); }
		const int free_ = m->max - m->in;
		if (free_ > 0) swprintf(b, 200, free_ == 1 ? L"One free place" : L"%d free places", free_), place_(b, K->dim, REG);
		float y = ROW(10.6f + (n + 1) / 2) + 4;
		if (m->npeople < 0) y = TB(L"Only the host is named: the others are known when the host has IRoN.", x0, y, w, K->dim, REG, 18, 25);
		why = !is_free(*m) ? L"This room is full." : m->locked ? L"It asks for a password." : m->only ? L"For IRoN players only: you can come in." : m->iron ? L"The host has IRoN." : L"";
	}
	if (*why) T(why, x0, FOOT - 92, m && !is_free(*m) ? K->bad : K->ink, BOLD);
	button("create", L"Create", box(x0, FOOT - 64, w - mw - 16, 64), can_press(L"create")), main_button("join", L"Join", box(x1 - mw, FOOT - 64, mw, 64), m && can_press(L"join") && is_free(*m));
}
static void talk_page(float y) /* the lobby's chat and who is there, over the page: opened from its line */
{
	unsigned char *said_ = kid(online_win, L"receive_chat", false), *who = kid(online_win, L"players", false), *more = kid(online_win, L"playerDetails", false), **e = 0;
	const float w = fminf(860, B1 - A0 + 24), x = A0 - 12, h = 410, pw = 250, L = x + 20, R = x + w - 20, c = R - pw;
	const int n = who && !IsBadReadPtr(who, 0xBFC) && ptr(who, 0xBF8) ? num(who, 0xBEC) : 0;
	wchar_t b[100];
	char id[20];
	area("chatopen", box(-3000, -3000, 9000, 9000)), y -= h + 10, paper(box(x, y, w, h)), area("nothing", box(x, y, w, h)), over_page();
	float X = L - 12;
	auto way = [&](const char *a, const wchar_t *name, const wchar_t *t) { if (!kid(online_win, name, false)) return; const float q = width(t, BOLD) + 24; const Rect r = box(X, y + 14, q, 34); if (can_press(name)) touch(a, r); T(t, X + 12, y + 32, can_press(name) ? K->ink : K->off, BOLD), X += q + 8; };
	way("do:lobby", L"tab_room_chat", L"Lobby Chat"), way("do:groupchat", L"groupchat", L"Group Chat");
	chat_lines(said_, L, c - 24 - L, y + 58, y + h - 70);
	typed("say", chat_text, L"Write to everybody here", box(L, y + h - 58, c - 24 - L - 88, 40), chat_types && !*focus && !*open_id && !pop), button("saysend", L"Send", box(c - 24 - 76, y + h - 58, 76, 40), *chat_text != 0);
	flat(c - 8, y + 16, 1, h - 32, K->l1);
	const float top = y + 14, end = y + h - 112;
	e = n ? (unsigned char **)ptr(who, 0xBF8) : 0, people_high = fmaxf(0, n * 32 - (end - top)), scroll_people = fminf(scroll_people, people_high);
	const unsigned char *on = who ? ptr(who, 0x278) : 0;
	area("people", {c, top, R, end}), g->PushAxisAlignedClip({c, top, R + 4, end}, D2D1_ANTIALIAS_MODE_ALIASED);
	for (int i = 0; i < n; i++) {
		const float Y = top + 16 + i * 32 - scroll_people;
		if (!e || !e[i] || Y < top - 16 || Y > end + 16) continue;
		const Rect r = {c, fmaxf(Y - 16, top), R, fminf(Y + 16, end)};
		if (e[i] == on) band(box(c, Y - 16, R - c, 32));
		sprintf(id, "folk:%d", i), touch(id, r), text_of(e[i] + 8, b, 100), T(cut(b, pw - 24, e[i] == on ? BOLD : REG), c + 12, Y, K->ink, e[i] == on ? BOLD : REG);
	}
	g->PopAxisAlignedClip(), bar_at(R - 2, top, end, scroll_people, n * 32.f);
	/* what the game knows of the chosen one (a list of its own: level, matches, wins) */
	e = more && !IsBadReadPtr(more, 0xBFC) ? (unsigned char **)ptr(more, 0xBF8) : 0;
	for (int i = 0, k = e ? num(more, 0xBEC) : 0; i < k && i < 4; i++) if (e[i]) { wchar_t v[60] = L""; text_of(e[i] + 8, b, 60); if (num(e[i], 0) >= 0 && !IsBadReadPtr(e[i] + 0x1C, 0x14)) text_of(e[i] + 0x1C, v, 60); F(b, c + 12, end + 18 + i * 24, pw - 20 - (*v ? width(v) + 8 : 0), K->dim); if (*v) TR(v, R - 4, end + 18 + i * 24, K->ink); }
}
static float talk_y;
static void online_page()
{
	const float X[] = {A0, A0 + (B1 - A0) * .44f, A0 + (B1 - A0) * .535f, A0 + (B1 - A0) * .79f, B1};
	wchar_t b[200];
	char id[40];
	ground(L"twilight"), ground_draw(), title(L"Game Browser");
	in_order();
	if (nrooms > norder) swprintf(b, 200, L"%d of %d", norder, nrooms); else swprintf(b, 200, L"%d", nrooms);
	const float hx = head(A0, B1, TOP, L"Rooms", b);
	/* at the top right: where, again, and a word to look for */
	const float fw = NARROW ? 232 : 272, rw = width(L"Refresh", BOLD) + 32;
	typed("find", seek, NARROW ? L"Room, player, map" : L"Room, player, map or rule", box(E1 - fw, 37, fw, 40), !chat_types && !chat_on && !create_win && !pop && !*focus && !*open_id);
	float x = E1 - fw - 16 - rw;
	button("refresh", L"Refresh", box(x, 39, rw, 36), can_press(L"refresh") && GetTickCount() - asked > 2000), x -= 24;
	if (unsigned char *rg = kid(online_win, L"region", false)) {
		static Row q[20];
		b[0] = 0;
		for (int i = 0, n = rows_in(rg, q, 20), v = num(rg, 0x568); i < n; i++) if (q[i].value == v) lstrcpynW(b, q[i].text, 60);
		const float w = width(b) + 30;
		x -= w; if (usable(rg)) field("menu:3", b, x, 57, w); else T(b, x, 57, K->dim);
		TR(L"Region", x - 14, 57, K->soft);
	}
	/* over the list: ticks, the game's filter, the order */
	bool some = want[W_IRON]; /* the IRoN tick only where IRoN can tell */
	for (int i = 0; i < nrooms; i++) some |= rooms[i].iron;
	x = tick_word("want:2", WANT[W_STD], B1, want[W_STD]), x = tick_word("want:0", L"Free place", x, want[W_FREE]);
	if (some && !NARROW) x = tick_word("want:1", WANT[W_IRON], x, want[W_IRON]);
	const wchar_t *f = old_filter() ? L"Filter: on" : L"Filter";
	const float f1 = width(f, BOLD) + 28;
	x += 20, button("do:filter", f, box(x - f1, TOP - 18, f1, 34), can_press(L"filter")), x -= f1 + 24;
	const float sw = fminf(width(sort_name(sort_by)) + 28, x - hx - 10);
	if (sw > 60) field("menu:4", sort_name(sort_by), x - sw, TOP, sw);
	static const wchar_t *const HEADS[] = {L"Room", L"Players", L"Map", L"Rules"};
	for (int i = 0; i < 4; i++) sprintf(id, "sort:%d", i + 1), touch(id, box(X[i] - 8, ROW(0) - 16, i < 3 ? fminf(width(HEADS[i], BOLD) + 32, X[i + 1] - X[i] - 2) : width(HEADS[i], BOLD) + 32, 32)), T(HEADS[i], X[i], ROW(0), sort_by == i + 1 ? K->ink : K->dim, sort_by == i + 1 ? BOLD : REG), sort_by == i + 1 ? sign(sort_down ? "M0 6L5 0L10 6Z" : "M0 0L5 6L10 0Z", X[i] + width(HEADS[i], BOLD) + 8, ROW(0) - 3, K->acc, 0, true) : (void)0;
	/* the rooms */
	const float top = ROW(1) - 20, end = top + ROWS_ * 40;
	rooms_high = fmaxf(0, (norder - ROWS_) * 40.f), scroll_rooms = fminf(roundf(scroll_rooms / 40) * 40, rooms_high);
	Room *on = chosen();
	for (int k = (int)(scroll_rooms / 40), i = 0; k < norder && i < ROWS_; k++, i++) {
		const Room &m = rooms[order_of[k]];
		const Map *map = map_of(said_by(m, 49));
		const float y = ROW(1.f + i), full = X[1] - X[0] - 16;
		const bool is = &m == on, open_ = is_free(m);
		const int st = is ? BOLD : REG;
		const unsigned c = open_ ? K->ink : is ? K->dim : K->off; /* the palest ink is too weak on the light of the chosen row */
		const Rect r = box(A0 - 12, y - 18, B1 - A0 + 24, 36);
		if (is) band(r);
		sprintf(id, "room:%u", m.id), touch(id, r);
		const float w = width(m.name, st), nx = X[0] + fminf(w, full);
		T(cut(m.name, full, st), X[0], y, c, st);
		swprintf(b, 200, L"%ls%ls%ls%ls", m.host, m.only ? L", IRoN players only" : m.iron ? L", IRoN" : L"", m.ranked ? L", ranked" : L"", m.locked ? L", password" : L"");
		if (nx + 14 + 60 < X[0] + full) T(cut(b, X[0] + full - nx - 14), nx + 14, y, is ? c : open_ ? K->dim : K->off);
		swprintf(b, 200, L"%d of %d", m.in, m.max), F(b, X[1], y, X[2] - X[1] - 10, c, st);
		map_at(map ? map->pic : 0, X[2], y - 14, 52, true), F(map ? map->name : L"Another map", X[2] + 64, y, X[3] - X[2] - 72, c, st);
		T(cut(m.what, X[4] - X[3], st), X[3], y, c, st);
	}
	if (rooms_high > 0) bar_at(B1 + 8, top, end, scroll_rooms, norder * 40.f);
	if (!norder) {
		T(nrooms ? L"No room fits. Take a word or a tick away." : old_filter() ? L"No room is shown. The filter is on and may hide some." : L"No room is open right now. Create one, or look again in a moment.", A0, ROW(1), K->ink);
		if (nrooms) link("clear", L"Show all rooms", A0, ROW(2));
	}
	/* the lobby: its last line; a click opens it */
	unsigned char *said_ = kid(online_win, L"receive_chat", false), *who = kid(online_win, L"players", false), *ls = said_ ? ptr(said_, 0xBC8) : 0, **e = 0;
	const int n = who && !IsBadReadPtr(who, 0xBFC) ? num(who, 0xBEC) : 0, k = ls ? array(ls, &e) : 0;
	talk_y = ROW(13) + 16;
	touch("chatopen", box(A0 - 12, talk_y - 19, B1 - A0 + 24, 38));
	float q = A0 + T(L"Lobby chat", A0, talk_y, K->acc, BOLD) + 14;
	swprintf(b, 200, n == 1 ? L"%d person here" : L"%d people here", n), q += T(b, q, talk_y, K->dim) + 30;
	if (k && e[k - 1]) { Said s; wchar_t t[340], by[60]; text_of(e[k - 1], t, 340), text_of(e[k - 1] + 0x14, by, 60), split(t, by, &s); if (*s.who) wcscat(s.who, L":"), q += T(s.who, q, talk_y, K->ink, BOLD) + 8; T(cut(s.what, B1 - q - 12), q, talk_y, K->ink); }
	sheet(A0, B1, talk_y + 30), sheet(C0, C1, create_win ? ROW(9) : talk_y + 30), sheet(C0, C1, FOOT, FOOT - 80);
	if (create_win) nareas = 0, area("nothing", box(-3000, -3000, 9000, 9000)), over_page(), create_side(C0, C1); else room_side(C0, C1);
	if (chat_on && !create_win) talk_page(talk_y);
}
/* ---- "Create a room": the game's own window (class GameSpyCreate) has the values; it stands in the right column, beside the rooms that are there */
static int create_of(const wchar_t *name) { unsigned char *w = kid(create_win, name, false); return w ? num(w, 0x568) : -1; }
static bool create_box() { unsigned char *w = kid(create_win, L"ranked", false); return w && (w[0x284] & 1); }
static int place_rows(Row *q, int max) { static Row all[20]; int n = 0; for (int i = 0, k = rows_in(kid(create_win, L"max_players", false), all, 20); i < k && n < max; i++) if (!all[i].grey) q[n++] = all[i]; return n; }
static void create_side(float x0, float x1)
{
	static unsigned char *of;
	static Row q[20];
	wchar_t t[80];
	char id[40];
	if (of != create_win) { of = create_win; if (unsigned char *e = kid(create_win, L"description", true)) text_of(e + 0x284, room_title, 80); }
	const float w = x1 - x0, mw = (w + 16) * .6f;
	head(x0, x1, TOP, L"A new room"), T(L"Name", x0, ROW(0), K->dim), typed("title", room_title, L"What the others read in the list", box(x0, ROW(1) - 18, w, 40), !*focus && !*open_id && !pop);
	int n = place_rows(q, 20), at = 0;
	const int v = create_of(L"max_players");
	for (int i = 0; i < n; i++) if (q[i].value == v) at = i;
	if (n) { if (!strcmp(held, "slide:places") && slide_at >= 0 && slide_at < n) at = slide_at; T(L"Places", x0, ROW(3), K->ink), slider("slide:places", x0 + 120, ROW(3), w - 170, at, n), TR(q[at].text, x1, ROW(3), K->ink, BOLD); }
	/* who may come in: the words of the prototype; the values are the game's */
	n = rows_in(kid(create_win, L"visibility", false), q, 20);
	T(L"Who may come in", x0, ROW(4), K->ink);
	const float pw = fminf(280, w - width(L"Who may come in") - 16), px_ = n ? pw / n : 0;
	if (n) {
		fill(box(x1 - pw, ROW(4) - 16, pw, 32), K->box, 4), edge(box(x1 - pw, ROW(4) - 16, pw, 32), K->edge, 4);
		for (int i = 0; i < n; i++) {
			const Rect r = box(x1 - pw + px_ * i, ROW(4) - 16, px_, 32), in_ = {r.left + 2.4f, r.top + 2.4f, r.right - 2.4f, r.bottom - 2.4f};
			const bool on = q[i].value == create_of(L"visibility");
			const wchar_t *s = q[i].value == 2 ? L"Everybody" : q[i].value ? q[i].text : L"Invited";
			sprintf(id, "open:%d", q[i].value);
			if (on) fill(in_, K->sel, 3); else if (over(id)) fill(in_, K->hov, 3);
			TC(s, r.left, ROW(4), px_, K->ink, on ? BOLD : REG), area(id, r);
		}
	}
	float y = ROW(5);
	if (seen(kid(create_win, L"ranked", false))) touch("ranked", box(x0 - 6, y - 18, w + 12, 36)), F(L"Ranked: the match counts for the ranking", x0, y, w - 34, K->ink), tick_at(x1 - 22, y, create_box()), y += 40;
	TB(L"Map and rules are set in the room, where everybody can see them.", x0, y - 8, w, K->dim);
	wcscpy(t, room_title);
	for (size_t k = wcslen(t); k && t[k - 1] == ' '; ) t[--k] = 0;
	button("c_no", L"Cancel", box(x0 - 8, FOOT - 64, w - mw, 64)), main_button("c_ok", L"Create", box(x1 + 8 - mw, FOOT - 64, mw, 64), *t != 0);
}
/* ---- the game's own filter (class GameSpyFilterWin), all 69 ticks of it: nothing ticked in a group = everything is shown. A click is a click on the game's own box */
static const struct { const wchar_t *box_, *name; int col, row, from, to; } FILTER[] = {{L"team_style", L"Teams & Allies", 0, 0, 0, 13}, {L"map_style", L"Map Style", 1, 0, 0, 12}, {L"map_style", L"", 2, 0, 12, 40}, {L"game_rules", L"Rules", 3, 0, 0, 14}, {L"map_size", L"Map Size", 0, 1, 0, 9}, {L"game_speed", L"Game Speed", 1, 1, 0, 6}, {L"cannon_time", L"Cannon Time", 2, 1, 0, 8}, {L"flag", L"Room", 3, 1, 0, 10}};
static unsigned char *filter_box(const wchar_t *name, int id)
{
	const int n = filter_win ? num(filter_win, 0xA0) : 0;
	unsigned char **k = n ? (unsigned char **)ptr(filter_win, 0xAC) : 0;
	wchar_t t[24];
	for (int i = 0; k && i < n; i++) if (k[i] && num(k[i], 0xC) == id && *(unsigned char **)k[i] == va(0xB22A90)) { text_of(k[i] + 0x10, t, 24); if (!wcscmp(t, name)) return k[i]; }
	return 0;
}
static void press_filter(const wchar_t *name) { unsigned char *b = child(filter_win, name, 0); if (usable(b)) (*(void(__thiscall **)(void *, void *))(*(unsigned char **)filter_win + 0x2AC))(filter_win, b + 0x10); }
static void filter_page()
{
	const float gi = 40, cw = (C1 - A0 - 3 * gi) / 4;
	int all = 0;
	wchar_t t[80];
	char id[40];
	ground(L"twilight"), ground_draw();
	const float x = title(L"Filter", "f_no");
	if (!NARROW) T(L"Nothing ticked in a group means: all of them.", x, 57, K->dim);
	for (int q = 0; q < N_OF(FILTER); q++) {
		const auto &f = FILTER[q];
		const float x0 = A0 + f.col * (cw + gi), y0 = TOP + 508.f * f.row;
		if (*f.name) head(x0, x0 + cw + (q == 1 ? cw + gi : 0), y0, f.name);
		for (int i = f.from, k = 0; i < f.to; i++) {
			unsigned char *b = filter_box(f.box_, i);
			if (!b) continue;
			const float y = y0 + 50 + 32 * k++;
			const bool on = b[0x284] & 1, can_ = usable(b);
			all += on, text_of(b + 0x270, t, 80), sprintf(id, "fil:%d:%d", q, i);
			if (!wcsncmp(t, L"#ICON", 5)) { wchar_t *z = t + 5; while (iswdigit(*z)) z++; wmemmove(t, z, wcslen(z) + 1); }
			if (can_) touch(id, box(x0 - 6, y - 15, cw + 12, 30));
			F(t, x0, y, cw - 32, can_ ? K->ink : K->off, on ? BOLD : REG), tick_at(x0 + cw - 22, y, on, can_);
		}
	}
	static const int OURS[] = {W_IRON, W_OPEN, W_COMPUTERS};
	const float x1 = A0 + cw + gi, y1 = TOP + 508 + 50 + 4 * 32 + 14;
	label(L"Added by IRoN", x1, y1, cw);
	for (int i = 0; i < 3; i++) { const float y = y1 + 34 + 32 * i; const bool on = want[OURS[i]]; sprintf(id, "want:%d", OURS[i]), touch(id, box(x1 - 6, y - 15, cw + 12, 30)), F(WANT[OURS[i]], x1, y, cw - 32, K->ink, on ? BOLD : REG), tick_at(x1 + cw - 22, y, on); }
	main_button("f_ok", L"OK", box(E1 - 260, FOOT - 64, 260, 64)), button("f_no", L"Cancel", box(E1 - 406, FOOT - 64, 130, 64)), button("f_off", L"Clear All", box(E1 - 552, FOOT - 64, 130, 64), all > 0);
	sheet(A0, C1, 924), sheet(E1 - 552, E1, FOOT, FOOT - 60);
}
/* ---- the lists that open here */
static void online_items(int a)
{
	auto add = [&](const wchar_t *t, const char *id, bool on) { strcpy(item(t, on)->id, id); };
	static Row q[20];
	unsigned char *rg = kid(online_win, L"region", false);
	int n = rg ? rows_in(rg, q, 20) : 0, v = rg ? num(rg, 0x568) : -1;
	char id[20];
	if (a == 4) for (int i = 0; i < SORTS_; i++) sprintf(id, "sort:%d", i), add(sort_name(i), id, sort_by == i);
	else if (a == 3) for (int i = 0; i < n; i++) if (!q[i].grey) sprintf(id, "region:%d", q[i].value), add(q[i].text, id, q[i].value == v);
}
/* ---- what a click does */
static void send_chat()
{
	unsigned char *e = kid(online_win, L"send", true);
	wchar_t *t = chat_text;
	while (*t == ' ') t++;
	if (!e || !*t) return;
	put_text(e, t), press_online(L"send"), chat_text[0] = 0, scroll_chat = 0;
}
static void join_room() { Room *m = chosen(); if (m && is_free(*m)) press_online(L"join"); }
static void new_list() { if (GetTickCount() - asked > 2000 && can_press(L"refresh")) asked = GetTickCount(), press_online(L"refresh"); }
static void online_act(const char *w, int a, const char *id, const char *was) /* was: the list this row stood in */
{
	if (create_win) {
		if (!strcmp(w, "open")) { if (unsigned char *c = kid(create_win, L"visibility", false)) ((void(__thiscall *)(void *, int))va(0x527B60))(c, a); }
		else if (!strcmp(w, "ranked")) { if (unsigned char *c = kid(create_win, L"ranked", false)) ((void(__thiscall *)(void *, int, int))va(0x52B4B0))(c, 0, 0); } /* CheckBox::on_left_click */
		else if (!strcmp(w, "c_ok")) { put_text(kid(create_win, L"description", true), room_title), press_create(L"create"); }
		else if (!strcmp(w, "c_no")) press_create(L"cancel");
		return;
	}
	if (filter_win) {
		int i = 0;
		if (!strcmp(w, "fil") && a >= 0 && a < N_OF(FILTER) && sscanf(id, "fil:%*d:%d", &i) == 1) { unsigned char *b = filter_box(FILTER[a].box_, i); if (usable(b)) ((void(__thiscall *)(void *, int, int))va(0x52B4B0))(b, 0, 0); }
		else if (!strcmp(w, "want") && a >= 0 && a < WANTS) want[a] ^= 1, scroll_rooms = 0;
		else if (!strcmp(w, "f_ok")) press_filter(L"okay");
		else if (!strcmp(w, "f_off")) press_filter(L"all_off");
		else if (!strcmp(w, "f_no")) press_filter(L"cancel");
		return;
	}
	if (!strcmp(w, "back")) press_online(L"quit");
	else if (!strcmp(w, "refresh")) new_list();
	else if (!strcmp(w, "menu")) { if (*was) strcpy(open_id, id); else open_at(id); } /* a list from a list opens where the first one was */
	else if (!strcmp(w, "want")) { want[a] ^= 1; if (want[a] && (a == W_RANKED || a == W_UNRANKED)) want[a == W_RANKED ? W_UNRANKED : W_RANKED] = false; scroll_rooms = 0, strcpy(open_id, was); } /* the list stays open: one may want more than one */
	else if (!strcmp(w, "clear")) memset(want, 0, sizeof want), seek[0] = 0, scroll_rooms = 0;
	else if (!strcmp(w, "sort")) { if (sort_by != a) sort_by = a, sort_down = 0; else if (*was) {} else if (!sort_down) sort_down = 1; else sort_by = sort_down = 0; }
	else if (!strcmp(w, "room")) choose_room(room_by((unsigned)strtoul(id + 5, 0, 10)));
	else if (!strcmp(w, "join")) join_room();
	else if (!strcmp(w, "create")) press_online(L"create");
	else if (!strcmp(w, "chatopen")) chat_on = chat_types = !chat_on, scroll_chat = 0;
	else if (!strcmp(w, "say")) chat_types = true;
	else if (!strcmp(w, "find")) chat_types = false;
	else if (!strcmp(w, "do")) press_online(!strcmp(id, "do:filter") ? L"filter" : !strcmp(id, "do:lobby") ? L"tab_room_chat" : L"groupchat"), chat_on &= strcmp(id, "do:filter") != 0;
	else if (!strcmp(w, "saysend")) send_chat();
	else if (!strcmp(w, "folk")) { unsigned char *l = kid(online_win, L"players", false), **e = l ? (unsigned char **)ptr(l, 0xBF8) : 0; if (e && a >= 0 && a < num(l, 0xBEC) && e[a]) ((void(__thiscall *)(void *, void *))va(0x5342A0))(l, e[a]); }
	else if (!strcmp(w, "region")) { if (unsigned char *c = kid(online_win, L"region", false)) ((void(__thiscall *)(void *, int))va(0x527B60))(c, a); }
}
static bool online_twice(const char *id) { if (create_win || filter_win || strncmp(id, "room:", 5)) return false; Room *m = room_by((unsigned)strtoul(id + 5, 0, 10)); if (m && m == chosen()) join_room(); return m; } /* a double click joins, as in the game */
static void step_room(int d) /* the arrows go through the list */
{
	Room *m = chosen();
	int at = -1;
	in_order();
	for (int i = 0; i < norder; i++) if (&rooms[order_of[i]] == m) at = i;
	if (!norder) return;
	at = at < 0 ? 0 : at + d < 0 ? 0 : at + d >= norder ? norder - 1 : at + d, choose_room(&rooms[order_of[at]]);
	const float y = at * 40.f, see_ = ROWS_ * 40;
	if (y < scroll_rooms) scroll_rooms = y; else if (y + 40 > scroll_rooms + see_) scroll_rooms = y + 40 - see_;
}
static bool online_key(WPARAM w) /* true = done; false: as on every page (Tab, arrows between the controls, Enter on one) */
{
	if (*open_id) return false;
	if (w == VK_ESCAPE) {
		if (*focus) focus[0] = 0;
		else if (create_win) press_create(L"cancel");
		else if (filter_win) press_filter(L"cancel");
		else if (chat_types && *chat_text) chat_text[0] = 0;
		else if (chat_on) chat_on = chat_types = false;
		else if (*seek) seek[0] = 0;
		else press_online(L"quit");
		return true;
	}
	if (w == VK_F5 && !create_win && !filter_win) return new_list(), true;
	if (*focus) return false;
	if (filter_win) { if (w == VK_RETURN) press_filter(L"okay"); return w == VK_RETURN; }
	if (create_win) { if (w == VK_RETURN && *room_title) online_act("c_ok", 0, "c_ok", ""); return w == VK_RETURN || w == VK_SPACE || (w >= VK_LEFT && w <= VK_DOWN); }
	if (w == VK_RETURN) return chat_types ? send_chat() : join_room(), true;
	if ((w == VK_UP || w == VK_DOWN) && !chat_types) return step_room(w == VK_UP ? -1 : 1), true;
	return w == VK_SPACE || w == VK_LEFT || w == VK_RIGHT || w == VK_UP || w == VK_DOWN;
}
static void online_char(WPARAM w)
{
	wchar_t *q = create_win ? room_title : chat_types ? chat_text : seek;
	unsigned char *e = create_win ? kid(create_win, L"description", true) : chat_types ? kid(online_win, L"send", true) : 0;
	int n = (int)wcslen(q), most = create_win ? N_OF(room_title) : chat_types ? N_OF(chat_text) : N_OF(seek), limit = e ? num(e, 0x29C) : 0; /* EditBox: the most it takes */
	if (limit > 0 && limit < most - 1) most = limit + 1;
	if (*open_id || filter_win || (*focus && w <= 32)) return; /* the space bar has pressed what the keyboard stands on */
	focus[0] = 0;
	if (w == 8 && n) q[n - 1] = 0; else if (w >= 32 && w != 127 && n < most - 1 && !(w == 32 && !n)) q[n] = (wchar_t)w, q[n + 1] = 0;
	if (q == seek) scroll_rooms = 0;
}
static unsigned online_state()
{
	unsigned s = 23;
	read_rooms();
	unsigned char *w = room_list(), *c = kid(online_win, L"receive_chat", false), *who = kid(online_win, L"players", false), **e;
	s = s * 31 + (w ? num(w, 0x278) + num(w, 0xBEC) : 0) + num(online_win, 0x86C);
	for (int i = 0; i < nrooms; i++) s = s * 31 + rooms[i].id + rooms[i].in * 7 + rooms[i].cpu * 77 + rooms[i].npeople + rooms[i].changes * 1001 + rooms[i].flags;
	if (c) s = s * 31 + num(c, 0xBEC) + (ptr(c, 0xBC8) ? array(ptr(c, 0xBC8), &e) * 65536 : 0);
	if (who) s = s * 31 + num(who, 0xBEC);
	static const wchar_t *const N[] = {L"join", L"create", L"refresh", L"filter", L"groupchat", L"region"};
	for (auto n : N) s = s * 31 + can_press(n);
	s = s * 31 + old_filter() * 2 + (GetTickCount() - asked > 2000);
	if (unsigned char *r = kid(online_win, L"region", false)) s = s * 31 + num(r, 0x568);
	if (create_win) { s = s * 31 + (unsigned)create_win + create_of(L"max_players") * 9 + create_of(L"visibility") * 99 + create_box(); static Row q[20]; int n = rows_in(kid(create_win, L"max_players", false), q, 20); for (int i = 0; i < n; i++) s = s * 31 + q[i].grey; }
	if (filter_win) { const int n = num(filter_win, 0xA0); unsigned char **k = (unsigned char **)ptr(filter_win, 0xAC); for (int i = 0; k && i < n; i++) if (k[i] && *(unsigned char **)k[i] == va(0xB22A90)) s = s * 31 + (k[i][0x284] & 1) * 7 + (num(k[i], 8) & 0x19); s = s * 31 + (unsigned)filter_win; }
	if (who) s = s * 31 + num(who, 0x278);
	if (unsigned char *m = kid(online_win, L"playerDetails", false)) s = s * 31 + num(m, 0xBEC);
	s = s * 31 + (unsigned)pop + pop_sig();
	return s;
}
/* ---- in a room: the lobby lies under it and its chat goes on (front_match.h shows it beside the room's) */
static unsigned char *lobby_child(const wchar_t *name, bool field_) { return lobby_win ? kid(lobby_win, name, field_) : 0; }
static void say_send()
{
	if (!lobby_side) { press(L"send"), scroll_chat = 0; return; } /* the room's chat: the game's own field has the words */
	unsigned char *e = lobby_child(L"send", true), *b = lobby_child(L"send", false);
	wchar_t *t = lobby_text;
	while (*t == ' ') t++;
	if (e && b && *t) put_text(e, t), (*(void(__thiscall **)(void *, void *))(*(unsigned char **)lobby_win + 0x2A8))(lobby_win, b + 0x10), lobby_text[0] = 0, scroll_chat = 0;
}
