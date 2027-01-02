/* The card that explains what the mouse rests on: every button, every rule and its value, every row of a list, every player, nation, map and room (the user, 2026-12-25: "Let's definitely
   have more information displayed when hovering over something"). The game's own explanation wherever it has one (front_words.h), then what only this page knows: what the standard is, why
   something cannot be changed, who else is in that team. Part of newfront.cpp. offtest.py asks for the card of every control of every page: one without words is a fault. */
struct Tip { wchar_t head[120], text[1900], note[260]; const Rect *beside; bool close; }; /* beside: the card stands next to this, not on it; close: right beside the control itself */
static char tip_for[40], tip_off[40]; /* what the mouse is on; what was clicked: no card until the mouse has gone somewhere else */
static DWORD tip_since, tip_seen;
static bool tip_on;
static Rect tip_box; /* where the last card stood, for the test */
static void add(Tip &t, const wchar_t *s) { const size_t n = wcslen(t.text), k = wcslen(s); if (!k || n + k + 2 > N_OF(t.text)) return; if (n) wcscat(t.text, L"\n"); wcscat(t.text, s); }
static void add(Tip &t, const wchar_t *name, const wchar_t *s) { static wchar_t b[1300]; if (*s) swprintf(b, 1300, L"%.80ls: %.1200ls", name, s), add(t, b); }
static const wchar_t *helped(const wchar_t *part, const char *key) { static wchar_t b[1300]; return help(part, key, b, 1300) ? b : L""; }
static const wchar_t *set_help(const char *key) { return helped(L"SETUPWIN", key); }
static const wchar_t *menu_help(const char *key) { return helped(L"TOPMENU", key); }
static const wchar_t *value_help(int ctl, int v) { static wchar_t b[1300]; return help_of(ctl, v, b, 1300) ? b : L""; }
static const wchar_t *told_of(const char *key) /* what a control is for. The game has it twice: "click here to ..." and, for whoever may not change it, what it does. The second says more in fewer words */
{
	char k[40];
	sprintf(k, "%.36sX", key);
	const wchar_t *t = set_help(k);
	return *t ? t : set_help(key);
}
static const wchar_t *what_is(int ctl) { const Said_of *s = said_of(ctl); return s ? told_of(s->help) : L""; }
static const wchar_t *standard_of(const Line &l)
{
	const Rule &r = RULES[l.rule];
	if (r.check >= 0) return r.std ? L"On" : L"Off";
	const wchar_t *t = word_of(l.ctl, r.kind == AGES ? l.last ? 6 : 0 : l.ctl == 69 && fixed_teams() ? 8 : r.std); /* the standard of the list 68 is its first row and its value 0 */
	return *t ? t : r.kind == AGES ? r.opt[l.last ? 7 : 0] : r.opt[r.std];
}
static void tip_rule(Tip &t, const Line &l)
{
	const Rule &r = RULES[l.rule];
	const bool can_ = usable_line(l);
	wchar_t v[80];
	char k[40];
	value(l, v, 80), t.close = true;
	if (r.check >= 0) wcscpy(t.head, name_of(l)); else swprintf(t.head, 120, L"%.60ls: %.50ls", name_of(l), v);
	if (r.check >= 100) add(t, r.help);
	else if (r.check >= 0) {
		sprintf(k, "SETUPCHECK%d", r.check), add(t, set_help(k));
		if (r.check == 6) add(t, L"It also takes the limit away: without it each player can pause 10 times."); /* TurnControl::toggle_pause; the game's own text does not say so */
	} else add(t, what_is(l.ctl)), add(t, v, value_help(l.ctl, value_of(l.ctl)));
	if (!can_) wcscpy(t.note, own_rules() ? L"Belongs to the game mode." : room && !host ? L"The host decides this." : !may_edit() ? L"Nothing changes any more: the match is about to start." : r.ctl == 63 && !room ? L"Only in online matches." : L"Fixed by the other rules.");
	if (differs(l)) { wchar_t b[100]; swprintf(b, 100, L"%lsStandard: %.60ls", *t.note ? L" " : L"", standard_of(l)), wcscat(t.note, b); }
}
static void tip_map(Tip &t, int id)
{
	const Map *m = map_of(id);
	char k[20];
	if (!m) { wcscpy(t.head, id == 63 ? SET_NAME : L"Map"), add(t, id == 63 ? L"The match starts on one of the maps you have ticked, drawn by lot." : set_help("MAPSTYLE")); return; }
	wcscpy(t.head, m->name);
	if (!m->iron && id >= 0 && id < 23) sprintf(k, "MAPSTYLE%d", id), add(t, set_help(k));
	if (!*t.text) add(t, m->text);
	if (m->iron) add(t, L"One of IRoN's own maps. It is played when everybody in the room has IRoN; otherwise the game takes one of its own maps that comes close.");
}
static void tip_value(Tip &t, int ctl, int v) /* a value of a list, or the list itself with what is chosen */
{
	wchar_t b[96] = L"";
	static Row q[60];
	for (int i = 0, n = rows_of(ctl, q, 60); i < n; i++) if (q[i].value == v) wcscpy(b, q[i].text);
	if (ctl == 50 || ctl == 48 || ctl == 54) lstrcpynW(t.head, b, 120);
	else if (ctl >= 24 && ctl < 32) lstrcpynW(t.head, b, 120);
	else swprintf(t.head, 120, L"%.60ls", b);
	add(t, value_help(ctl, v));
}
static void names(wchar_t *out, int max, int team) /* who is in this team */
{
	wchar_t b[96];
	int n = 0;
	out[0] = 0;
	for (int k = 0; k < 8; k++) if (is_player(k) && value_of(40 + k) == team) { room ? (void)person(k, b, 96) : k ? row_text(8 + k, b, 96) : (void)wcscpy(b, L"you"); if ((int)(wcslen(out) + wcslen(b)) < max - 4) wcscat(wcscat(out, n++ ? L", " : L""), b); }
}
static void tip_team(Tip &t, int v)
{
	wchar_t who[200], b[260];
	if (v == 5) { add(t, L"The game draws the team when the match starts."); return; }
	if (v < 0 || v > 3) { add(t, L"In no team."); return; }
	names(who, 200, v);
	*who ? swprintf(b, 260, L"In team %d: %ls", v + 1, who) : swprintf(b, 260, L"Nobody is in team %d yet.", v + 1), add(t, b);
}
static void tip_nation(Tip &t, int v, const wchar_t *name)
{
	static wchar_t b[1300];
	lstrcpynW(t.head, name, 120);
	if (help_nation(v, b, 1300)) add(t, b);
}
static bool skill_of_a_person(int k) { return room && !value_of(k); }
static void tip_seat(Tip &t, int k)
{
	wchar_t b[200], c[96];
	char key_[20];
	const int kind = value_of(k);
	t.beside = &seats_at;
	if (!is_player(k)) { row_text(k, t.head, 120), sprintf(key_, "NAME%d", kind), add(t, set_help(key_)); if (has_rows(k)) add(t, L"The plus at the right opens or closes the place, or puts a computer in it."); return; }
	if (!kind && room) {
		int line = -1;
		const bool iron = person(k, t.head, 120, &line);
		if (k == me) wcscat(t.head, L" (you)");
		add(t, !k ? L"The host: chooses the rules and starts the match." : is_ready(k) ? L"Ready to start." : L"Not ready yet: the match starts when everybody is.");
		add(t, iron ? L"Has IRoN." : L"No sign of IRoN here.");
		static const wchar_t *const LINE_[] = {L"The connection is good.", L"The connection is middling: orders may come a little late.", L"The connection is bad: expect waits in the match."};
		if (line >= 0 && line < 3) add(t, LINE_[line]);
		if (value_of(24 + k) > 0) row_text(24 + k, c, 96), swprintf(b, 200, L"%ls: this player's opponents gather faster.", c), add(t, b);
	} else {
		row_text(k, t.head, 120), sprintf(key_, "NAME%d", kind);
		if (!room && !k) wcscpy(t.head, L"You");
		add(t, set_help(key_));
		if (kind) { const int d = room ? 24 + k : 24; row_text(d, c, 96); if (*c) sprintf(key_, "DIFFICULTY%d", value_of(d)), add(t, c, set_help(key_)); }
	}
	row_text(8 + k, c, 96);
	if (value_of(8 + k) >= 0 && value_of(8 + k) < 24) { static wchar_t n[1300]; if (help_nation(value_of(8 + k), n, 1300)) { if (wchar_t *e = wcschr(n, '\n')) *e = 0; add(t, c, n); } }
}
static void tip_preset(Tip &t, int k)
{
	char key_[24];
	wchar_t b[160];
	if (k < 0 || k >= N_OF(PRESETS)) return;
	wcscpy(t.head, preset_name(k));
	if (PRESETS[k].game >= 0) sprintf(key_, "GAMERULES%d", PRESETS[k].game), add(t, set_help(key_));
	for (const Set *s = PRESETS[k].set; s->id; s++) for (int i = 0; i < N_OF(RULES); i++) {
		const bool last = !strcmp(s->id, "rules18") && RULES[i].kind == AGES;
		if (!last && strcmp(s->id, RULES[i].id)) continue;
		const Rule &r = RULES[i];
		const Line l = {i, last ? 66 : r.ctl, last};
		const wchar_t *w = r.check >= 0 ? s->value ? L"On" : L"Off" : word_of(l.ctl, l.ctl == 68 ? (int)"\0\2\10\5\3\1\11\7\4\6"[s->value] : s->value);
		swprintf(b, 160, L"\x2022 %.60ls: %.60ls", name_of(l), w), add(t, b);
	}
	if (!*t.text) add(t, L"Everything as the game sets it by itself.");
}
static void tip_room(Tip &t, const Room &m)
{
	wchar_t b[700] = L"", c[200];
	const Map *map = map_of(said_by(m, 49));
	lstrcpynW(t.head, m.name, 120);
	swprintf(c, 200, L"%ls, %ls%ls%ls", map ? map->name : L"Another map", size_of(said_by(m, 50)), *mode_of(said_by(m, 48)) ? L", " : L"", mode_of(said_by(m, 48))), add(t, c);
	add(t, L"Rules", m.what);
	for (int i = 0; i < m.npeople; i++) wcscat(wcscat(b, *b ? L", " : L""), m.people[i]);
	swprintf(c, 200, L"Players, %d of %d", m.in, m.max), add(t, c, *b ? b : m.host);
	if (m.npeople < 0) add(t, L"Only the host is named: the others are shown when the host has IRoN.");
	wcscpy(t.note, !is_free(m) ? L"Full." : m.locked ? L"It asks for a password." : m.only ? L"For IRoN players only." : L"A double click takes you in.");
}
static Rect menu_at; /* the main menu's two columns */
static bool a_line(const char *id) { static const char *const L_[] = {"tab:0", "tab:1", "tab:2", "tab:3", "settings", "exit", "setup", "online", "quick", "ranks"}; for (const char *q : L_) if (!strcmp(q, id)) return true; return false; }
static bool tip_of(const char *id, Tip &t) /* false = there is nothing to say: what is written there says it all */
{
	static const struct { const char *id; const wchar_t *head, *text; const char *key; const wchar_t *part; } PLAIN[] = { /* ours, or the game's own words for the same button */
		{"list:1003", L"Setups", L"Whole setups: the rules with the teams, the map and its size. The last match's, and those you keep under a name.", 0, 0}, {"again", L"Same as last match", L"The rules, the teams, the map and its size as they were when the last match started here.", 0, 0},
		{"name", L"Save this setup", L"Keeps the rules, the teams, the map and its size under a name of your own. It then stands in this list.", 0, 0}, {"nameno", L"Cancel", L"Nothing is saved.", 0, 0},
		{"list:1004", L"Free places", L"How many more players can come in. A place that is not free is closed; you can open it again at any time.", 0, 0}, {"hint:rules", L"Rules", L"The set of rules the host has chosen. What is not the standard has a bar before it.", 0, 0},
		{"mapsok", L"Back", L"Back to the match, with the map that is chosen now. Escape does the same.", 0, 0}, {"pool", L"Random from Set", L"Tick the maps of your set: the match starts on one of them, drawn by lot. The others in the room see Secret Random. New World and Colonial Powers are not offered: the game never draws them.", 0, 0}, {"usepool", L"Use this set", L"From now on each match starts on one of the ticked maps, drawn by lot.", 0, 0},
		{"kind:0", L"IRoN's own", L"Maps that only IRoN has. They are played when everybody in the room has IRoN.", 0, 0}, {"kind:1", L"The game's", L"The maps that came with the game.", 0, 0}, {"kind:2", L"Random", L"The game draws the map. On a secret one nobody knows it before the match.", 0, 0},
		{"chatin:0", L"Room", L"The chat of this room.", 0, 0}, {"chatin:1", L"Lobby", L"The chat with everybody who is online. The room stays open.", 0, 0}, {"press:1", L"Lobby", L"The chat with everybody who is online. The room stays open.", 0, 0}, {"press:0", L"Options", L"", "OPTIONS", L"SETUPWIN"},
		{"menu:4", L"Order", L"What stands first in the list. A click on a column's title sorts by it, a second one turns the order round.", 0, 0}, {"do:lobby", L"Lobby", L"Shows the chat of the lobby again.", 0, 0},
		{"f_ok", L"OK", L"The list shows only what fits these ticks.", 0, 0}, {"f_no", L"Cancel", L"Back to the rooms. The ticks stay as they were before.", 0, 0}, {"f_off", L"Clear All", L"Takes every tick away: all rooms are shown.", 0, 0},
		{"slide:places", L"Places", L"For how many players and computers together. Places can be closed and opened again inside.", 0, 0}, {"stay", L"Stay here", L"Nothing is decided yet.", 0, 0},
		{"ofind", L"Find", L"Type a part of an option's name or of what it does. On the page of the hotkeys: a command or a key.", 0, 0}, {"sounds", L"New sounds", L"IRoN's own sounds for the buttons and signals of the menus. The match keeps the game's.", 0, 0},
		{"invite", L"Invite Friend", L"", "INVITE", L"SETUPWIN"}, 
		{"add", L"Add a computer", L"Another nation, led by the computer. How strong the computers are is chosen above; the nation and the team beside its name.", 0, 0},
		{"send", L"Send to everybody", L"The others do not have your last changes yet. IRoN sends them by itself; this sends them at once.", 0, 0}, {"reset", L"Reset", L"", "RESET", L"SETUPWIN"},
		{"maps", L"Change the map", L"Shows all maps as pictures, IRoN's own among them. With Random from Set the game draws one of those you tick.", 0, 0},
		
		
		
		{"every", L"Tick all", L"All maps that are shown now.", 0, 0}, {"none", L"Untick all", L"All maps that are shown now.", 0, 0}, 
		
		{"nameok", L"Save", L"A set of the same name is replaced.", 0, 0}, 
		{"find", L"Search", L"Type a part of a room's name, a player, a map or a rule. Several words narrow it further.", 0, 0}, {"refresh", L"Refresh", L"", "REFRESH", L"GAMESPYTITLE"}, {"join", L"Join", L"Takes you into the chosen room. A double click on the room does the same.", 0, 0},
		{"create", L"Create a room", L"", "CREATE", L"GAMESPYTITLE"}, {"chatopen", L"Lobby chat", L"What everybody online writes to each other, and who is here.", 0, 0}, {"say", L"Chat", L"Everybody online reads this. Enter sends it.", 0, 0}, {"saysend", L"Send", L"Everybody online reads this.", 0, 0}, {"clear", L"Show all rooms", L"Takes every filter and the search away.", 0, 0},
		{"menu:3", L"Region", L"Where the rooms are looked for. A near region means a shorter way and less waiting.", 0, 0}, {"do:groupchat", L"Group Chat", L"", "GROUPCHAT", L"GAMESPYTITLE"},
		{"do:filter", L"The game's own filters", L"They hide rooms by kind of match, map, size and more, on this page too.", 0, 0}, {"title", L"Name", L"What the others read in the list. Say what you play: \"4v4 Nomad\".", 0, 0},
		{"ranked", L"Ranked", L"The match counts for the leaderboards.", 0, 0}, {"c_ok", L"Create the room", L"Opens it at once. You choose the rules inside, while others come in.", 0, 0}, {"c_no", L"Cancel", L"Back to the list of rooms.", 0, 0},
		{"tab:0", L"Solo", L"", "solo_menu", L"TOPMENU"}, {"tab:1", L"Tools", L"Also the Steam Workshop, the Skill Test, the Script Editor and the credits.", "options_menu", L"TOPMENU"}, {"tab:2", L"Multiplayer", L"The list of rooms, a quick match against somebody the game finds, and the leaderboards.", "mp_menu", L"TOPMENU"}, {"tab:3", L"Recordings", L"Watch your matches again, against computers or online. IRoN adds a time bar to jump forward and back.", 0, 0},
		{"settings", L"Options", L"The picture, the sound, the mouse and the hotkeys are there too.", "options", L"TOPMENU"}, {"exit", L"Exit", L"", "quit", L"TOPMENU"}, {"setup", L"Quick Battle", L"", "solo", L"TOPMENU"}, {"online", L"Game Browser", L"", "steamlobby", L"TOPMENU"}, {"quick", L"Quick Match", L"", "steamqm", L"TOPMENU"},
		{"ranks", L"Leaderboards", L"", "steamleaderboards", L"TOPMENU"}, {"version", L"IRoN", L"The version that runs here. Click to look for a newer one; IRoN then fetches it and starts the game again.", 0, 0},
		{"classic", L"The original look", L"Everything as the game has it: menus, battle screen, ground, buildings and units. New look (beta) in the menu there leads back. Each part has its own switch in the options, on the page New look.", 0, 0},
		};
	static const wchar_t *const WANTED[WANTS] = {L"Rooms one can still come into.", L"Rooms whose host has IRoN: their players and the short delay are known.", L"Rooms in which no rule is changed.", L"Rooms that ask for no password.", L"Matches that count for the leaderboards.", L"Matches that do not count for the leaderboards.", L"Rooms with at least one computer player."};
	static const wchar_t *const SORTS[] = {L"Rooms with a free place first, as the service sends them.", L"By name.", L"The fullest rooms first.", L"By the map's name.", L"The rooms closest to the standard rules first.", L"By the host's ELO.", L"By the size of the map.", L"By the teams."};
	char w[20] = "";
	int a = 0, b = 0;
	memset(&t, 0, sizeof t), sscanf(id, "%19[^:]:%d:%d", w, &a, &b);
	const int in_list = !strncmp(open_id, "list:", 5) ? atoi(open_id + 5) : -1;
	if (home_win) menu_at = {left_() - 24, TOP_, sub_x() + sub_w(), 1000};
	if (opt_win) { const wchar_t *does = 0; int o; for (auto &p : PLAIN) if (!strcmp(p.id, id)) return wcscpy(t.head, p.head), add(t, p.text), true; if (!strcmp(id, "back")) return wcscpy(t.head, L"Back"), add(t, L"With changes the page asks first whether to keep them."), true; const bool is = opt_words(id, t.head, 120, &does, &o); if (does) add(t, does); if (is && o >= 0 && opt_changed(o)) { wchar_t v[80]; swprintf(t.note, 260, L"Before: %.80ls", opt_says(OPTS[o], first_[o], v, 80)); } return is && *t.text; }
	if (*open_id) t.beside = &list_box;
	for (auto &p : PLAIN) if (!strcmp(p.id, id)) { wcscpy(t.head, p.head); if (p.key) add(t, helped(p.part, p.key)); add(t, p.text); if (home_win && !setup_win && !online_win && !*open_id && a_line(id)) t.beside = &menu_at; return *t.text != 0; }
	if (!strncmp(id, "hint:news", 9)) { const int i = id[9] - '0'; if (i < 0 || i >= nnews) return false; wcscpy(t.head, news[i].title), add(t, news[i].more), t.beside = &menu_at; if (!news[i].here) wcscpy(t.note, L"Planned. IRoN brings it with an update when it is ready."); return true; }
	if (load_win) {
		wchar_t c[MAX_PATH], d[80];
		if (!strcmp(w, "file") && a >= 0 && a < nfiles) {
			const File &f = files[a];
			file_name(f, c, MAX_PATH), swprintf(t.head, 120, L"%.110ls", c), day_of(f.at, d, 80, true);
			if (f.dir) add(t, f.up ? L"Leads one folder up." : L"A folder. Two clicks open it."); else { swprintf(c, MAX_PATH, *d ? L"Last changed: %ls." : L"A file.%ls", d), add(t, c), wcscpy(t.note, L"Two clicks load it at once."); }
		}
		else if (!strcmp(w, "load")) { const File *f = chosen_file(); wcscpy(t.head, f && f->dir ? L"Open" : L"Load"), add(t, f && f->dir ? L"Shows what lies in this folder." : L"Starts what is chosen in the list. Enter does the same."); }
		else if (!strcmp(w, "del")) wcscpy(t.head, L"Delete"), add(t, L"Takes the chosen file off this PC. The game asks once more before it does.");
		else if (!strcmp(w, "lsort")) wcscpy(t.head, a == 1 ? L"Name" : L"Last changed"), add(t, a == 1 ? L"Puts the list in the order of the names." : L"Puts the newest first."), wcscpy(t.note, L"A second click turns the order round.");
		else if (!strcmp(w, "lfind")) wcscpy(t.head, L"Find"), add(t, L"Type a part of the name. Several words narrow it further.");
		else if (!strcmp(w, "lclear")) wcscpy(t.head, L"Show all"), add(t, L"Takes the word you looked for away.");
		else if (!strcmp(w, "back")) wcscpy(t.head, L"Back"), add(t, L"Nothing is loaded.");
	}
	else if (more_win) {
		wchar_t c[200], d[80];
		unsigned char **e;
		if ((!strcmp(w, "mod") || !strcmp(w, "modon")) && a >= 0 && a < mod_rows(&e)) {
			text_of(e[a] + 8, c, 120), wcscpy(t.head, c), text_of(e[a] + 0x1C, d, 80), swprintf(c, 200, mod_on(e[a]) ? L"Switched on. Its place in the order: %ls." : L"Switched off. Its place in the order: %ls.", d), add(t, c);
			wcscpy(t.note, *w && w[3] ? L"A click switches it on or off." : L"A click chooses it.");
		}
		else if (!strcmp(w, "mon")) wcscpy(t.head, L"Enable or disable"), add(t, L"Switches the chosen mod on or off.");
		else if (!strcmp(w, "mup") || !strcmp(w, "mdown")) wcscpy(t.head, w[1] == 'u' ? L"Priority Up" : L"Priority Down"), add(t, L"Changes the chosen mod's place in the order. Where two mods change the same file, the order decides.");
		else if (!strcmp(w, "mdir")) wcscpy(t.head, L"Open Directory"), add(t, L"Opens the chosen mod's folder in Windows.");
		else if (!strcmp(w, "mpub")) wcscpy(t.head, L"Publish Mod"), add(t, L"Puts a mod of your own into the Steam Workshop. Only for mods that lie in your own folder.");
		else if (!strcmp(w, "munsub")) wcscpy(t.head, L"Unsubscribe"), add(t, L"Ends your subscription to the chosen mod in the Steam Workshop.");
		else if (!strcmp(w, "mload")) wcscpy(t.head, L"Reload Assets"), add(t, L"Reads the game's files again, with the mods that are switched on.");
		else if (!strcmp(w, "test") && a >= 0 && a < ntests) wcscpy(t.head, tests[a].name), add(t, tests[a].text), wcscpy(t.note, L"Two clicks start it at once.");
		else if (!strcmp(w, "trun")) wcscpy(t.head, L"Start"), add(t, L"Starts the chosen exercise. Enter does the same.");
		else if (!strcmp(w, "credits")) wcscpy(t.head, L"Credits"), add(t, L"The people who made the game.");
		else if (!strcmp(w, "back") || !strcmp(w, "close")) wcscpy(t.head, L"Back"), add(t, L"Back to the main menu.");
	}
	else if (setup_win) {
		wchar_t c[96];
		if (!strcmp(w, "hint")) {
			if (id[5] == 's' && id[6] >= '0' && id[6] < '8') tip_seat(t, id[6] - '0');
			else if (!strcmp(id, "hint:map")) tip_map(t, map_now()), t.beside = &map_box;
			else if (!strcmp(id, "hint:mode")) tip_value(t, 48, value_of(48));
			else if (!strcmp(id, "hint:size")) tip_value(t, 50, value_of(50));
			else if (a >= 0 && a < N_OF(RULES)) tip_rule(t, {a, b ? 66 : RULES[a].ctl, b != 0});
		}
		else if (!strcmp(w, "flip") && a >= 0 && a < N_OF(RULES)) tip_rule(t, {a, RULES[a].ctl, false});
		else if (!strcmp(id, "slide:61")) { for (int i = 0; i < N_OF(RULES); i++) if (RULES[i].ctl == 61) tip_rule(t, {i, 61, false}); }
		else if (!strcmp(id, "say") || !strcmp(id, "saysend")) wcscpy(t.head, L"Chat"), add(t, lobby_side ? L"Everybody online reads this." : set_help("CHAT_SEND")), add(t, L"Enter sends it.");
		else if (!strcmp(w, "list")) {
			for (int i = 0; i < N_OF(RULES); i++) if (RULES[i].ctl == a || (a == 66 && RULES[i].kind == AGES)) tip_rule(t, {i, a, a == 66});
			if (a == 49) tip_map(t, map_now()), wcscpy(t.note, L"Click for the list of all maps.");
			else if (a >= 8 && a < 16) { row_text(a, c, 96), tip_nation(t, value_of(a), c), t.beside = &seats_at; if (value_of(a) > 23 || !*t.text) add(t, set_help("TRIBE")); }
			else if (a >= 16 && a < 24) wcscpy(t.head, L"Color"), add(t, told_of("WHO")), t.beside = &seats_at;
			else if (a >= 40 && a < 48) wcscpy(t.head, team_name(value_of(a))), tip_team(t, value_of(a)), add(t, told_of("TEAM")), t.beside = &seats_at;
			else if (a >= 24 && a < 32) { row_text(a, c, 96); if (skill_of_a_person(a - 24)) wcscpy(t.head, wcsncmp(c, L"Skill", 5) ? L"Skill" : c), add(t, told_of("HANDICAP")); else { char k[20]; sprintf(k, "DIFFICULTY%d", value_of(a)), swprintf(t.head, 120, L"%ls: %ls", title_of(24, L"Difficulty"), c), add(t, told_of("DIFFICULTY")), add(t, set_help(k)); } }
			else if (a == 48) tip_value(t, 48, value_of(48)), add(t, title_of(48, L"Teams & Allies"), told_of("GAMESTYLE"));
			else if (a == 50) tip_value(t, 50, value_of(50)), add(t, told_of("SIZE"));
			else if (a == 1000) { swprintf(t.head, 120, L"%ls", title_of(54, L"Game Rules")), add(t, told_of("GAMERULES")), add(t, L"Your own are kept under \"Setups\", at the top."); }
			else if (a == 2000) wcscpy(t.head, L"Banned players"), add(t, L"They cannot come into any room you host. Choose one to let that player in again.");
			if (*open_id) t.beside = &list_box;
		}
		else if (!strcmp(w, "pick")) {
			for (int i = 0; i < nitems; i++) if (!strcmp(items[i].id, id)) wcscpy(t.head, items[i].text);
			if (in_list == 1000) tip_preset(t, a);
			else if (in_list >= 8 && in_list < 16) tip_nation(t, a, t.head);
			else if (in_list >= 16 && in_list < 24) {
				for (int k = 0; k < 8; k++) if (is_player(k) && k != in_list - 16 && value_of(16 + k) == a && room) { person(k, c, 96); wchar_t s[160]; swprintf(s, 160, L"%ls has this color.", c), add(t, s); }
				if (!*t.text) add(t, L"Free.");
			}
			else if (in_list >= 24 && in_list < 32) { char k[20]; sprintf(k, "DIFFICULTY%d", a), add(t, skill_of_a_person(in_list - 24) ? told_of("HANDICAP") : set_help(k)); if (!*t.text) add(t, told_of(wcsncmp(t.head, L"Skill", 5) ? "DIFFICULTY" : "HANDICAP")); }
			else if (in_list >= 40 && in_list < 48) { wchar_t s[120]; swprintf(s, 120, L"Team: %ls", t.head), wcscpy(t.head, s), tip_team(t, a); }
			else if (in_list == 2000) add(t, L"Click to let this player into your rooms again.");
			else {
				add(t, value_help(in_list, a));
				for (int i = 0; i < N_OF(RULES); i++) if (RULES[i].ctl == in_list || (in_list == 66 && RULES[i].kind == AGES)) { const Line l = {i, in_list, in_list == 66}; if (!wcscmp(standard_of(l), t.head)) wcscpy(t.note, L"The standard."); if (!*t.text) add(t, what_is(in_list)); }
			}
		}
		else if (!strcmp(w, "free")) { for (int i = 0; i < nitems; i++) if (!strcmp(items[i].id, id)) wcscpy(t.head, items[i].text); add(t, a ? L"The other empty places are closed." : L"Every empty place is closed: nobody else can come in."); }
		else if (!strcmp(w, "set54")) { char k[20]; sprintf(k, "GAMERULES%d", a), wcscpy(t.head, word_of(54, a)), add(t, set_help(k)); if (!*t.text) add(t, L"One of the game's own sets of rules."); }
		else if (!strcmp(w, "who")) { char k[20]; for (int i = 0; i < nitems; i++) if (!strcmp(items[i].id, id)) wcscpy(t.head, items[i].text); sprintf(k, "NAME%d", b), add(t, b == 64 ? L"Sends this player out, and keeps them out of every room you host until you take the ban back (\"Banned\", under the players)." : set_help(k)); }
		else if (!strcmp(w, "man")) { if (is_player(a) && (room || a)) tip_seat(t, a); else wcscpy(t.head, L"This place"), add(t, L"Lead one nation or all of them, or watch the computers play."); wcscpy(t.note, room ? L"Click for who plays here." : a ? L"Click for the kinds of computers, or to take this one out." : L"Click to choose."); }
		else if (!strcmp(w, "drop")) wcscpy(t.head, L"Take out of the match"), add(t, L"One opponent or ally less.");
		else if (!strcmp(w, "mine")) { for (int i = 0; i < nitems; i++) if (!strcmp(items[i].id, id)) wcscpy(t.head, items[i].text); add(t, a == S_DELETE ? L"Takes these rules out of the list. The match keeps them." : L"Your own rules, with their teams, map and size."); }
		else if (!strcmp(w, "map")) tip_map(t, a);
		else if (!strcmp(w, "tick")) { const Map *m = map_of(a); tip_map(t, a), wcscpy(t.note, m && ticked(*m) ? L"In your set. A click takes it out." : L"Not in your set. A click puts it in."); }
		else if (!strcmp(w, "fit")) value_text(50, a, t.head, 80), add(t, L"Changes the map size to the one that is made for this many players.");
		else if (!strcmp(w, "ready")) wcscpy(t.head, me >= 0 && is_ready(me) ? L"Not ready" : L"Ready"), add(t, set_help("READYBOX"));
		else if (!strcmp(w, "start")) {
			int who[8];
			const int m = room ? waited_for(who) : 0, silent = room && host && !m ? silent_ones(who) : 0;
			wcscpy(t.head, m ? L"Remind them" : L"Start"), add(t, m ? L"The match starts when everybody is ready. This writes a line into the chat to those who are not." : set_help("START"));
			if (!*t.text) add(t, L"Starts the match.");
			if (silent) { wchar_t p_[96]; person(who[0], p_, 60); if (silent == 1) swprintf(t.note, N_OF(t.note), L"%.40ls is not answering. Wait until they are back, or start all the same.", p_); else swprintf(t.note, N_OF(t.note), L"%d players are not answering. Wait until they are back, or start all the same.", silent); }
		}
		else if (!strcmp(w, "back")) wcscpy(t.head, room && counting() >= 0 ? L"Stop" : room ? L"Leave the room" : L"Back"), add(t, room && counting() >= 0 ? L"Stops the countdown. The room stays open." : room ? host ? L"Closes the room for everybody." : L"Back to the list of rooms." : set_help("CANCEL"));
	} else if (online_win) {
		if (!strcmp(w, "room")) { if (const Room *m = room_by((unsigned)strtoul(id + 5, 0, 10))) tip_room(t, *m); }
		else if (!strcmp(w, "want") && a >= 0 && a < WANTS) wcscpy(t.head, WANT[a]), add(t, WANTED[a]), wcscpy(t.note, want[a] ? L"On. A click takes the filter away." : L"");
		else if (!strcmp(w, "sort") && a >= 0 && a < N_OF(SORTS)) wcscpy(t.head, L"Order"), add(t, SORTS[a]), wcscpy(t.note, *open_id ? L"" : L"A second click turns the order round.");
		else if (!strcmp(w, "region")) wcscpy(t.head, L"Region"), add(t, L"Where the rooms are looked for. A near region means a shorter way and less waiting.");
		else if (!strcmp(w, "fil") && a >= 0 && a < N_OF(FILTER)) { unsigned char *x = filter_box(FILTER[a].box_, b); if (x) text_of(x + 0x270, t.head, 120);
			if (!wcsncmp(t.head, L"#ICON", 5)) { wchar_t *z = t.head + 5; while (iswdigit(*z)) z++; wmemmove(t.head, z, wcslen(z) + 1); }
			 add(t, L"Ticked: rooms of this kind are shown. In a group without any tick all are shown."); if (x && !usable(x)) wcscpy(t.note, L"Not together with another tick of this group."); }
		else if (!strcmp(w, "folk")) wcscpy(t.head, L"A player online"), add(t, L"A click shows what the service knows about them.");
		else if (!strcmp(w, "open")) wcscpy(t.head, a == 2 ? L"Everybody" : L"With an invitation"), add(t, a == 2 ? L"The room stands in the list, and whoever likes comes in." : L"The list does not show the room. Friends come in through an invitation.");
		else if (!strcmp(w, "back")) wcscpy(t.head, L"Back"), add(t, L"To the main menu.");
	} else if (home_win) {
		if (!*open_id && strcmp(w, "back")) t.beside = &menu_at;
		if (!strcmp(w, "go") && a >= 0 && a < N_OF(WAYS)) { char k[40]; int i = 0; for (const wchar_t *p = WAYS[a].name; *p && i < 39; p++) k[i++] = (char)*p; k[i] = 0; wcscpy(t.head, WAYS[a].t), add(t, menu_help(k)); if (!*t.text) add(t, WAYS[a].sub); }
		else if (!strcmp(w, "onmap")) { tip_map(t, a); wcscpy(t.note, L"Opens Quick Battle with this map."); }
		else if (!strcmp(w, "other")) { unsigned char *o[12]; if (a >= 0 && a < others(o, 12)) text_of(o[a] + 0x2C4, t.head, 120), add(t, in_menu(L"Deathmatch") ? L"The players with the most won ranked matches of this kind." : L"Opens the game's own page."); }
		else if (!strcmp(w, "back")) wcscpy(t.head, L"Back"), add(t, menu_help("back"));
	}
	return *t.head && *t.text;
}
static bool needs_card(const char *id) { static const char *const NO[] = {"nothing", "chat", "people", "keys", "list", "field", "stay", "drop", "keepall"}; for (const char *n : NO) if (!strcmp(n, id)) return opt_win && !overlay && !strcmp(id, "keepall"); return *id && strncmp(id, "box:", 4) && strncmp(id, "oset:900:", 9); } /* a message box says itself what its buttons do, a group of hotkeys what is in it */
static bool behind(const char *id) /* a list is open and this lies under it or beside it: a click there only closes the list. What belongs to the list comes after its "nothing" */
{
	for (int i = nareas - 1; i >= 0 && *open_id; i--) if (!strcmp(areas[i].id, id)) return false; else if (!strcmp(areas[i].id, "nothing")) return true;
	return *open_id != 0;
}
static void tip_draw()
{
	static Tip t;
	const char *id = *hover ? hover : focus;
	const Rect *a = 0;
	tip_box = {};
	if (!tip_on || pop || !needs_card(id) || behind(id) || (opt_win && !NARROW && opt_tab != T_KEYS && !*open_id && !overlay)) return; /* Options has a column of its own for it */
	for (int i = nareas - 1; i >= 0 && !a; i--) if (!strcmp(areas[i].id, id) && areas[i].r.bottom - areas[i].r.top > 2) a = &areas[i].r;
	if (!a || !tip_of(id, t)) return;
	const size_t k = wcslen(t.text);
	float most = k > 700 ? 560 : k > 420 ? 480 : 380;
	const Rect *q = t.close && !t.beside ? a : t.beside;
	const float right = q ? STAGE - 16 - q->right - 10 : 0, left = q ? q->left - 10 - 16 : 0;
	const bool to_right = right >= 320, to_left = !to_right && left >= 320;
	if (to_right || to_left) most = fminf(most, to_right ? right : left); else q = 0;
	const float in_ = most - 36;
	DWRITE_TEXT_METRICS mh = {}, mt = {}, mn = {};
	IDWriteTextLayout *lh = set(t.head, BOLD, 20, in_, true), *lt = set(t.text, REG, 18, in_, true), *ln = *t.note ? set(t.note, BOLD, 17, in_, true) : 0;
	if (lt) lt->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, 26, 20);
	if (lh) lh->GetMetrics(&mh);
	if (lt) lt->GetMetrics(&mt);
	if (ln) ln->GetMetrics(&mn);
	const float w = fminf(ceilf(fmaxf(fmaxf(mh.width, mt.width), mn.width)) + 38, most), h = 14 + mh.height + 4 + mt.height + (ln ? mn.height + 8 : 0) + 14;
	float x, y;
	if (q) x = to_right ? q->right + 10 : q->left - 10 - w, y = a->top - 6;
	else {
		x = a->right - a->left > 500 && mx > a->left && mx < a->right ? mx + 12 : a->left, y = a->bottom + 8;
		if (y + h > 1064) y = a->top - 8 - h;
	}
	if (x + w > STAGE - 16) x = STAGE - 16 - w;
	if (x < 16) x = 16;
	if (y + h > 1064) y = 1064 - h;
	if (y < 16) y = 16;
	x = floorf(x), y = floorf(y), tip_box = box(x, y, w, h), word(L"[card]", x, y);
	paper(tip_box);
	float Y = y + 13;
	if (lh) g->DrawTextLayout({x + 18, Y}, lh, ink(K->head)), word(t.head, x + 18, Y, mh.width, mh.height), lh->Release();
	Y += mh.height + 4;
	if (lt) g->DrawTextLayout({x + 18, Y}, lt, ink(K->ink)), word(t.text, x + 18, Y, mt.width, mt.height), lt->Release();
	Y += mt.height + 7;
	if (ln) g->DrawTextLayout({x + 18, Y}, ln, ink(K->acc)), word(t.note, x + 18, Y, mn.width, mn.height), ln->Release();
}
static void tip_clock() /* every frame: a card comes when the mouse has rested a moment, the next one at once */
{
	const DWORD now_ = GetTickCount();
	const char *id = *hover ? hover : focus;
	if (strcmp(tip_for, id)) { strcpy(tip_for, id), tip_since = now_; if (strcmp(tip_off, id)) tip_off[0] = 0; }
	if (tip_on) tip_seen = now_;
	const bool on = *id && !*held && !*tip_off && needs_card(id) && !behind(id) && now_ - tip_since >= (DWORD)(!*hover ? 900 : now_ - tip_seen < 400 ? 60 : 350);
	if (on != tip_on) tip_on = on, dirty = true;
}
