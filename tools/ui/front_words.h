/* The game's own words for its options, and its own explanations, read from its files: Data\rules.xml has the lists of the set-up window with their titles, Data\help.xml what the game
   shows in its help boxes. So a player finds every option under the name he knows, in the language his game has, and an explanation never says something else than the game does.
   (Until 2026-12-25 the page had words of its own; the user: "There is no need to change the text for the options".) */
struct Said_of { int ctl; const char *list, *help; bool alone; }; /* a control: its list in rules.xml, its entries in help.xml ("KEY" what it is, "KEY3" the value 3); alone: a value says by itself what it is about */
static const Said_of WORDS_OF[] = {
	{48, "gamestyles", "GAMESTYLE", true}, {50, "mapsizes", "SIZE", true}, {53, "gamespeeds", "SPEED", false}, {54, "gamerules", "GAMERULES", true}, {56, "startingtowns", "STARTINGTOWN", true},
	{57, "startingresources", "RESOURCES", false}, {59, "techcosts", "TECHCOST", false}, {60, "revealmaps", "REVEALMAP", false}, {61, "poplimits", "POPLIMIT", false}, {62, "rushrules", "RUSHRULES", true},
	{63, "cannontimes", "CANNONTIME", true}, {64, "startingtechs", "STARTINGTECHNOLOGY", false}, {66, "endingtechs", "ENDINGTECHNOLOGY", false}, {67, "eliminations", "ELIMINATION", false},
	{68, "victories", "VICTORY", false}, {69, "wonderwins", "WONDERWIN", true}, {71, "popwins", "POPWIN", true}, {58, "defenderresources", "DEFENDERRESOURCES", false}, {65, "defendertechs", "DEFENDERTECHNOLOGY", false}, {70, "scores", "SCOREGOAL", false}, {72, "timelimits", "TIMELIMIT", false},
	{73, "chairs", "CHAIRS", false}, {74, "econwins", "ECONWIN", false}, {76, "", "SCRIPT", false}, {77, "mods", "MODS", false}, {24, "difficulties", "DIFFICULTY", false}};
static const Said_of *said_of(int ctl) { for (const Said_of &s : WORDS_OF) if (s.ctl == ctl) return &s; return 0; }

static wchar_t *words_file(const wchar_t *name) /* a file of the game's Data folder; 0 = not there. Kept until the game ends */
{
	wchar_t p[MAX_PATH + 40], *t = 0;
	DWORD k = GetEnvironmentVariableW(L"FRONT_GAME", p, MAX_PATH); /* the test program lies somewhere else */
	if (!k) { k = GetModuleFileNameW(0, p, MAX_PATH); while (k && p[k - 1] != '\\') k--; p[k] = 0; } else wcscat(p, L"\\");
	wcscat(p, name);
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
	if (f == INVALID_HANDLE_VALUE) f = CreateFileW(name, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
	if (f == INVALID_HANDLE_VALUE) return 0;
	DWORD n = GetFileSize(f, 0), got = 0;
	char *b = n && n < 8000000 ? (char *)HeapAlloc(GetProcessHeap(), 0, n + 1) : 0;
	if (b && ReadFile(f, b, n, &got, 0) && got == n) {
		const bool two = n > 2 && (unsigned char)b[0] == 0xFF && (unsigned char)b[1] == 0xFE; /* some of the game's languages are UTF-16 */
		const int m = two ? (int)n / 2 : MultiByteToWideChar(CP_UTF8, 0, b, (int)n, 0, 0);
		if (m > 0 && (t = (wchar_t *)HeapAlloc(GetProcessHeap(), 0, 2 * m + 2))) { if (two) memcpy(t, b, 2 * m); else MultiByteToWideChar(CP_UTF8, 0, b, (int)n, t, m); t[m] = 0; }
	}
	if (b) HeapFree(GetProcessHeap(), 0, b);
	CloseHandle(f);
	return t;
}
static wchar_t sign_of(const wchar_t **p) /* the character at *p, with &amp; and its like resolved */
{
	static const struct { const wchar_t *s; wchar_t c; } E[] = {{L"&amp;", '&'}, {L"&quot;", '"'}, {L"&apos;", '\''}, {L"&lt;", '<'}, {L"&gt;", '>'}};
	for (auto &e : E) if (!wcsncmp(*p, e.s, wcslen(e.s))) { *p += wcslen(e.s); return e.c; }
	return *(*p)++;
}
static bool attribute(const wchar_t *tag, const wchar_t *end, const wchar_t *name, wchar_t *out, int max)
{
	const int k = (int)wcslen(name);
	int n = 0;
	out[0] = 0;
	for (const wchar_t *p = tag; p + k + 2 < end; p++) if ((p[-1] == ' ' || p[-1] == '\t') && !wcsncmp(p, name, k) && p[k] == '=' && p[k + 1] == '"') {
		for (p += k + 2; p < end && *p != '"' && n < max - 1; ) {
			if (!wcsncmp(p, L"#ICON", 5)) { for (p += 5; *p >= '0' && *p <= '9'; p++) {} continue; }
			out[n++] = sign_of(&p);
		}
		while (n && (out[n - 1] == ' ' || out[n - 1] == ':')) n--;
		out[n] = 0;
		return true;
	}
	return false;
}
struct Words { char id[24]; wchar_t title[40]; int first, n; };
static Words lists[64];
static wchar_t entry[900][44];
static int nlists, nentries;
static wchar_t *help_file;
static void read_words()
{
	static bool done;
	if (done) return;
	done = true, help_file = words_file(L"Data\\help.xml");
	wchar_t *t = words_file(L"Data\\rules.xml"), a[44];
	Words *w = 0;
	for (const wchar_t *p = t; p && (p = wcschr(p, '<')); ) {
		if (!wcsncmp(p, L"<!--", 4)) { p = wcsstr(p + 4, L"-->"); continue; }
		const wchar_t *e = wcschr(p, '>');
		if (!e) break;
		if (!wcsncmp(p, L"<CATEGORIES", 11)) {
			w = nlists < N_OF(lists) && attribute(p + 11, e, L"id", a, 24) ? &lists[nlists++] : 0;
			if (w) { for (int i = 0; i < 24; i++) w->id[i] = (char)a[i]; attribute(p + 11, e, L"title", w->title, 40), w->first = nentries, w->n = 0; }
		} else if (!wcsncmp(p, L"</CATEGORIES", 12)) w = 0;
		else if (w && !wcsncmp(p, L"<CATEGORY ", 10) && nentries < N_OF(entry)) attribute(p + 10, e, L"name", entry[nentries], 44), nentries++, w->n++;
		p = e;
	}
	if (t) HeapFree(GetProcessHeap(), 0, t);
}
static const Words *list_of(const char *id) { read_words(); for (int i = 0; i < nlists; i++) if (!strcmp(lists[i].id, id)) return &lists[i]; return 0; }
static const wchar_t *word_of(const char *id, int v) { const Words *w = list_of(id); return w && v >= 0 && v < w->n ? entry[w->first + v] : L""; }
static const wchar_t *word_of(int ctl, int v) { const Said_of *s = said_of(ctl); return s ? word_of(s->list, v) : L""; }
/* what a control is called: rules.xml, then what the game wrote at the control itself (ComboBox::title), then ours */
static const wchar_t *title_of(int ctl, const wchar_t *ours)
{
	static wchar_t t[4][40];
	static int at;
	const Said_of *s = said_of(ctl);
	const Words *w = s ? list_of(s->list) : 0;
	if (w && *w->title) return w->title;
	unsigned char *c = setup_win ? combo(ctl) : 0;
	wchar_t *o = t[at++ & 3];
	o[0] = 0;
	if (c) text_of(c + 0x550, o, 40);
	int n = (int)wcslen(o);
	while (n && (o[n - 1] == ' ' || o[n - 1] == ':')) o[--n] = 0;
	return n ? o : ours;
}
static const wchar_t *check_name(int id, const wchar_t *ours) /* a check box; the list has them in the order of their numbers */
{
	const wchar_t *t = id < 32 ? word_of("gameinfo_flags", id) : L"";
	return *t ? t : ours;
}
/* ---- the explanations. The numbers in a nation's text are filled in by the game itself: it does the same before it shows its own help box */
static int help_number(int k) { return k >= 0 && k < 9 ? num(va(0xCC4B50), 4 * k) : 0; } /* parse_numbers */
static bool help(const wchar_t *part, const char *key, wchar_t *out, int max) /* part: the section of help.xml, such as SETUPWIN */
{
	wchar_t q[80];
	int n = 0;
	read_words(), out[0] = 0;
	swprintf(q, 80, L"<%ls>", part);
	const wchar_t *p = help_file ? wcsstr(help_file, q) : 0;
	swprintf(q, 80, L"</%ls>", part);
	const wchar_t *end = p ? wcsstr(p, q) : 0;
	swprintf(q, 80, L"\"%hs\"", key);
	for (const int k = (int)wcslen(q); p && end; p++) if (!(p = wcsstr(p, q)) || p > end) return false; else if (!wcsncmp(p - 5, L"name=", 5)) { p += k; break; }
	const wchar_t *over_ = p ? wcsstr(p, L"</ENTRY>") : 0;
	if (!p || !end || !(p = wcsstr(p, L"<STRING")) || !(end = wcsstr(p, L"</STRING>")) || !(p = wcschr(p, '>')) || p > end || (over_ && end > over_)) return false; /* some entries have no words */
	bool gap = false;
	auto put = [&](wchar_t c) { if (gap && n && out[n - 1] != '\n' && n < max - 1) out[n++] = ' '; gap = false; if (n < max - 1) out[n++] = c; };
	for (p++; p < end; ) {
		if (!wcsncmp(p, L"<!--", 4)) { p = wcsstr(p, L"-->"); if (!p) break; p += 3; continue; }
		if (*p == '<') { if (!wcsncmp(p, L"<BULLET", 7)) { gap = false; if (n && n < max - 3) out[n++] = '\n'; if (n < max - 3) out[n++] = 0x2022, out[n++] = ' '; } p = wcschr(p, '>'); if (!p) break; p++; continue; }
		if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') { gap = true, p++; continue; }
		if (*p == '{') { /* the name in capitals: the card has it already; inside a sentence in small letters */
			const wchar_t *c = wcschr(p, '}');
			if (!c || c > end) break;
			const wchar_t *d = c + 1;
			while (*d == ' ') d++;
			if (!n && *d == ':') { for (p = d + 1; *p == '}' || *p == ':' || *p == ' '; p++) {} continue; }
			bool big = c - p > 2, first = true;
			for (const wchar_t *x = p + 1; x < c; x++) big &= *x != towlower(*x) || *x == ' ' || *x == '-' || (*x >= '0' && *x <= '9');
			for (p++; p < c; ) { if (*p == ' ') { gap = true, p++; continue; } wchar_t s = sign_of(&p); put(big && !first ? towlower(s) : s), first = false; }
			p = c + 1; continue;
		}
		if (*p == '}') { p++; continue; }
		if (!wcsncmp(p, L"#ICON", 5)) { for (p += 5; *p >= '0' && *p <= '9'; p++) {} continue; }
		if (!wcsncmp(p, L"$NUMBER", 7)) { wchar_t t[16]; swprintf(t, 16, L"%d", help_number(p[7] - '0')); for (const wchar_t *x = t; *x; x++) put(*x); p += 8; continue; }
		if (*p == '$' && p[1] >= 'A' && p[1] <= 'Z') { for (p++; (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9'); p++) {} continue; } /* the Russians' text has one that the game does not know either */
		if (p[0] == '-' && p[1] == '-') { gap = true, put(0x2013), gap = true, p += 2; continue; }
		put(sign_of(&p));
	}
	while (n && (out[n - 1] == ' ' || out[n - 1] == '\n')) n--;
	out[n] = 0;
	return n > 0;
}
static bool help_of(int ctl, int v, wchar_t *out, int max) /* a control's value, or with v = -1 what the control is for */
{
	const Said_of *s = said_of(ctl);
	char k[60];
	if (!s) return false;
	if (v < 0) strcpy(k, s->help); else sprintf(k, "%s%d", s->help, v);
	return help(L"SETUPWIN", k, out, max);
}
static bool help_nation(int v, wchar_t *out, int max)
{
	static const char *const KIND[] = {"TRIBERANDOM", "TRIBERANDOMOFFENSIVE", "TRIBERANDOMDEFENSIVE", "TRIBERANDOMECONOMIC", "TRIBERANDOMXPACK"};
	char k[20];
	if (v >= 24) return v < 29 && help(L"TRIBES", KIND[v - 24], out, max);
	if (v < 0) return false;
	unsigned char *all = ptr(va(0xE7FA34), 0); /* the nations, 0x5F0 bytes each; Tribe::parse puts this one's numbers where the texts take them from (SetupWin::on_combo_move does the same) */
#ifndef FRONT_OFFLINE
	if (all) ((void(__thiscall *)(void *))va(0x6F0560))(all + v * 0x5F0);
#else
	(void)all;
#endif
	sprintf(k, "TRIBE%d", v);
	return help(L"TRIBES", k, out, max);
}
