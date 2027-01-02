/* The main menu (included by newfront.cpp, before front_online.h's page is chosen). The game's own menu, class TopMenuSelection, stays underneath and waits for a name; a click here gives it one,
 * through the same function its own buttons call (vtable + 0x2AC, which IRoN's update button hooks, too). The name need not be a button of the menu that is up: TopMenu::check_result 0x59B1E0 does
 * not ask, so what is two menus down in the game is one click here. Only what is online goes through the game's own online menu: that logs in, and opens its buttons when it has. */
struct Way { const wchar_t *name, *t, *sub; int tab; }; /* one line = one tile. The game's name for it; tab 0 Play, 1 Create, 2 the list of recordings, 3 the page has a control of its own for it */
static const Way WAYS[] = {
	{L"ctw", L"Conquer the World Campaigns", L"The campaign on the world map.", 0},
	{L"load_solo", L"Load Saved Game", L"Go on with a saved game.", 0},
	{L"tutorial", L"Learn to Play", L"Short lessons, from the first town to the last age.", 0},
	{L"main_load_scenario", L"Load a Scenario", L"Matches with a story, made by the game or by players.", 0},
	{L"editor", L"Scenario Editor", L"Draw your own maps and scenarios.", 1},
	{L"script_ide", L"Script Editor", L"Rules for a scenario, written as a small program.", 1},
	{L"workshop", L"Steam Workshop", L"Choose which mods are on, or publish your own.", 1},
	{L"skilltest", L"Skill Test", L"Short exercises against the clock.", 1},
	{L"credits", L"View Credits", L"Who made the game.", 1},
	{L"about", L"About Rise of Nations", L"The game's version and its makers.", 1},
	{L"solo_recorded", L"Recorded Solo Games", L"Watch your own again.", 2},
	{L"mp_recorded", L"Recorded Multiplayer Games", L"Everything that was played with others.", 2},
	{L"solo", L"", L"", 3}, {L"options", L"", L"", 3}, {L"quit", L"", L"", 3}, {L"steamlobby", L"", L"", 3}, {L"steamqm", L"", L"", 3}, {L"steamleaderboards", L"", L"", 3},
	{L"ronfix_version", L"", L"", 3}, {L"solo_menu", L"", L"", 3}, {L"mp_menu", L"", L"", 3}, {L"options_menu", L"", L"", 3}, {L"back", L"", L"", 3}};
static int home_tab;
static const wchar_t *wanted_way; /* what the player asked for online, until the game has logged in */
static DWORD wanted_since;
static int wanted_step;
static int wanted_map = -1; /* the map clicked here, until the set-up window is open */
static bool map_waits() { if (wanted_map >= 0 && GetTickCount() - wanted_since > 60000) wanted_map = -1; return wanted_map >= 0 && setup_win && !room && ours() && usable(combo(49)); }
static void take_map() { const int to = map_now(wanted_map); wanted_map = -1; if (to >= 0 && to != value_of(49)) choose(49, to); }
static void go_on_online();
static unsigned char *in_menu(const wchar_t *name) { return home_win ? child(home_win, name, 1) : 0; }
static void press_menu(const wchar_t *name)
{
	unsigned char s[0x14];
	if (home_win && menu_waits) game_string(s, name), (*(int(__thiscall **)(void *, void *))(*(unsigned char **)home_win + 0x2AC))(home_win, s);
}
static int others(unsigned char **o, int max) /* buttons of the menu that this page does not know: a leaderboard, or something a later IRoN adds */
{
	int n = home_win ? num(home_win, 0xA0) : 0, k = 0;
	unsigned char **c = n ? (unsigned char **)ptr(home_win, 0xAC) : 0;
	for (int i = 0; c && i < n && k < max; i++) {
		wchar_t t[48];
		bool known = false;
		if (!seen(c[i])) continue;
		text_of(c[i] + 0x10, t, 48);
		for (const Way &w : WAYS) known |= !_wcsicmp(w.name, t);
		if (!known && *t) o[k++] = c[i];
	}
	return k;
}
static bool own_list() { unsigned char *o[12]; return others(o, 12) && !in_menu(L"solo_menu") && !in_menu(L"solo") && !in_menu(L"steamlobby") && !in_menu(L"editor"); } /* a menu of which this page knows nothing but the way back */
static void want_online(const wchar_t *name) { wanted_way = name, wanted_since = GetTickCount(), wanted_step = in_menu(name) && !usable(in_menu(name)) ? 0 : 1, go_on_online(); }
static bool wanted_version;
static void go_on_online() /* a step at a time: the game closes one menu and opens the next in between. After a login that failed its buttons stay grey, so the online menu is left and entered again */
{
	if (wanted_version && menu_waits && !pop && in_menu(L"ronfix_version")) { wanted_version = false, press_menu(L"ronfix_version"); return; }
	if (!wanted_way || !home_win || !menu_waits || pop) return;
	unsigned char *b = in_menu(wanted_way);
	if (GetTickCount() - wanted_since > 60000) wanted_way = 0;
	else if (!wanted_step && b) wanted_step = 1, press_menu(L"back");
	else if (wanted_step == 1 && usable(b)) { const wchar_t *w = wanted_way; wanted_way = 0, press_menu(w); }
	else if (wanted_step == 1 && !b) wanted_step = 2, press_menu(L"mp_menu");
	else if (wanted_step == 2 && usable(b)) { const wchar_t *w = wanted_way; wanted_way = 0, press_menu(w); }
}
static bool go_on_now() { if (wanted_version && menu_waits && !pop && in_menu(L"ronfix_version")) return true; unsigned char *b = wanted_way && !pop ? in_menu(wanted_way) : 0; return wanted_way && home_win && menu_waits && !pop && (GetTickCount() - wanted_since > 60000 || (!wanted_step && b) || (wanted_step == 1 && !b) || (wanted_step && usable(b))); }
/* ---- drawing */
static wchar_t version_text[80]; /* IRoN's button as last seen: the menus below the main one do not have it, and after a match one stands in such a menu */
static void go_classic(bool on), looks_back();
static bool own_sounds = true; /* front_sound.h */
static void keep(const wchar_t *what, int v);
static bool version_line(wchar_t *o, int max);
static bool is_gone(const Map &m) { return !wcscmp(m.name, L"Hot Gates") || !wcscmp(m.name, L"Isthmus"); } /* no longer offered since NM_VERSION 5; only for old recordings */
static bool is_secret(const Map &m) { return !wcsncmp(m.pic, L"map-secret", 10); }
/* The page: the picture has the whole screen. On its dark side stand IRoN's word, the menu in large capitals and, beside it, what the chosen line holds: no cards, one filled button at most */
enum { TOP_ = 316, NEWS_ = 849 };
static float left_() { return NARROW ? 56 : 96; }
static float sub_x() { return left_() + (NARROW ? 244 : 256); } /* beyond the longest word of the menu */
static float sub_w() { return NARROW ? 396 : 424; }
static void line_button(const char *id, const wchar_t *t, float y, bool on) /* a line of the menu; y = its middle */
{
	const float x = left_(), tw = width(t, CAP5, 28), w = fminf(fmaxf(tw + 48, sub_x() - x - 16), sub_x() - x + 20);
	if (on) chosen_at(x - 24, y - 24, w, 48);
	else if (over(id)) fill(box(x - 24, y - 24, w, 48), K->hov, 4);
	area(id, box(x - 24, y - 26, w, 52)), T(t, x, y, on || over(id) ? 0xFFFFF0CF : 0xFFCDBDA5, CAP5, 28);
}
static float row_y;
static void row_button(const char *id, const wchar_t *t, const wchar_t *sub, bool main = false, bool can = true) /* what the chosen line holds, one below the other */
{
	const float x = sub_x(), w = sub_w(), y = row_y;
	if (main) {
		main_button(id, L"", box(x, y, w, 76), can);
		F(t, x + 28, y + 27, w - 44, can ? K->bink : K->off, CAP6, 24), F(sub, x + 28, y + 54, w - 44, can ? 0xFF2A1608 : K->off), row_y += 92;
		return;
	}
	const float h = *sub ? 64 : 48;
	if (can) touch(id, box(x, y, w, h));
	F(t, x + 28, y + (*sub ? 21 : 24), w - 44, can ? 0xFFFFF3DC : K->off, BOLD, 20);
	if (*sub) F(sub, x + 28, y + 45, w - 44, can ? K->soft : K->off);
	row_y += h + 4;
}
static wchar_t ini[MAX_PATH]; /* the player's ronfix.ini, beside the game */
#include "front_news.h"
static bool update_waits() { return !wcsncmp(version_text, L"Update to ", 10) || wcsstr(version_text, L" is out"); }
static void foot() /* the versions at the left, the way back to the game's own menus at the right */
{
	wchar_t t[100];
	float x = left_();
	if (version_line(t, 100)) { if (wchar_t *p = *version_text ? wcsstr(t, L",  IRoN") : 0) *p = 0; x += T(t, x, 1052, K->dim) + 28; }
	if (*version_text && !update_waits()) link("version", version_text, x, 1052);
	const wchar_t *own = L"The original look";
	const float w = width(own), R = STAGE - left_();
	touch("classic", box(R - w - 12, 1034, w + 24, 36)), T(own, R - w, 1052, K->soft);
}
static void home_ground()
{
	ground(L"back-home"), ground_draw();
	const float w = sub_x() + sub_w() + 120; /* on narrower screens the picture's first soldier stands nearer: the words keep a dark ground, without an edge */
	if (STAGE < 1900) g->FillRectangle({-OX / scale, -OY / scale, w, 1080 + OY / scale}, blend(0xD0080504, 0x00080504, w * .45f, 0, w, 0));
	picture(L"iron-word", box(left_() - 10, 92, 420, 122)), T(L"Rise of Nations: Extended Edition", left_(), 234, K->soft);
	if (update_waits()) { const float q = fminf(width(version_text, CAP10, 18) + 60, 440); main_button("version", version_text, box(STAGE - left_() - q, 40, q, 48)); } /* a new version is there */
}
static void own_page() /* a menu of the game's that is not one of ours, such as the leaderboards: its own buttons, in our style */
{
	unsigned char *o[12];
	const int n = others(o, 12);
	wchar_t t[80];
	char id[20];
	T(in_menu(L"Deathmatch") ? L"Ranks" : L"Choose", left_(), 344, 0xFFFFF0CF, CAP5, 28), link("back", L"Back", left_(), 404);
	row_y = TOP_;
	for (int i = 0; i < n; i++) text_of(o[i] + 0x2C4, t, 80), sprintf(id, "other:%d", i), row_button(id, t, L"", false, usable(o[i]));
}
static void home_rows()
{
	char id[40];
	if (home_tab == 2) {
		const bool waits_ = wanted_way, failed = !waits_ && in_menu(L"steamlobby") && !usable(in_menu(L"steamlobby"));
		row_button("online", waits_ ? L"Connecting" : failed ? L"Try again" : L"Game Browser", failed ? L"The online service did not let this PC in." : L"Rooms of other players, or one of your own.", true, !waits_);
		row_button("quick", L"Quick Match", L"The game looks for an opponent.", false, !waits_), row_button("ranks", L"Leaderboards", L"Who has won how many ranked matches.", false, !waits_);
		return;
	}
	if (!home_tab) {
		row_button("setup", L"Quick Battle", L"Your rules, map and teams, against computers.", true);
		int last = -1;
		if (nlately < 0) lately_file(false);
		for (int i = nlately - 1; i >= 0; i--) if (map_of(lately[i]) && !is_gone(*map_of(lately[i])) && !is_secret(*map_of(lately[i]))) last = lately[i];
		if (last >= 0) { wchar_t t[80]; swprintf(t, 80, L"%ls again", map_of(last)->name), sprintf(id, "onmap:%d", last), row_button(id, t, L"The map you played last."); }
	}
	bool first = home_tab != 0;
	for (int i = 0; i < N_OF(WAYS); i++) if (WAYS[i].tab == (home_tab == 3 ? 2 : home_tab)) sprintf(id, "go:%d", i), row_button(id, WAYS[i].t, WAYS[i].sub, first), first = false;
	unsigned char *o[12];
	const int n = home_tab ? 0 : others(o, 12);
	for (int i = 0; i < n; i++) { wchar_t t[80]; text_of(o[i] + 0x2C4, t, 80), sprintf(id, "other:%d", i), row_button(id, t, L"", false, usable(o[i])); }
}
static void home_page()
{
	home_ground(), foot();
	if (own_list()) { own_page(); return; }
	static const struct { const char *id; const wchar_t *t; } LINES[] = {{"tab:0", L"Solo"}, {"tab:2", L"Multiplayer"}, {"tab:3", L"Recordings"}, {"tab:1", L"Tools"}, {"settings", L"Options"}, {"exit", L"Exit"}};
	char id[40];
	for (int i = 0; i < N_OF(LINES); i++) sprintf(id, "tab:%d", home_tab), line_button(LINES[i].id, LINES[i].t, 344 + i * 60 + (i > 3 ? 20.f : 0), !strcmp(id, LINES[i].id));
	row_y = TOP_, home_rows();
	if (row_y < NEWS_ - 24) news_section(); /* always at the same place; when the rows need it, it is they who stay */
}
/* ---- lists, clicks, keys */
static void home_act(const char *w, int a, const char *id, const char *was)
{
	unsigned char *o[12];
	if (strcmp(w, "online") && strcmp(w, "quick") && strcmp(w, "ranks")) wanted_way = 0, wanted_map = -1, wanted_version = false; /* the player has gone elsewhere meanwhile */
	if (!strcmp(w, "tab")) home_tab = a;
	else if (!strcmp(w, "classic")) { if (!in_menu(L"solo_menu") && in_menu(L"back")) press_menu(L"back"); looks_back(), go_classic(true); } /* the game may stand in a menu below: its main one is what the player expects */
	else if (!strcmp(w, "go") && a >= 0 && a < N_OF(WAYS)) press_menu(WAYS[a].name);
	else if (!strcmp(w, "other")) { if (a >= 0 && a < others(o, 12) && usable(o[a])) { wchar_t t[48]; text_of(o[a] + 0x10, t, 48), press_menu(t); } }
	else if (!strcmp(w, "setup")) press_menu(L"solo");
	else if (!strcmp(w, "onmap")) wanted_map = a, wanted_since = GetTickCount(), press_menu(L"solo");
	else if (!strcmp(w, "online")) want_online(L"steamlobby");
	else if (!strcmp(w, "quick")) want_online(L"steamqm");
	else if (!strcmp(w, "ranks")) want_online(L"steamleaderboards");
	else if (!strcmp(w, "settings")) press_menu(L"options");
	else if (!strcmp(w, "version")) { if (in_menu(L"ronfix_version")) press_menu(L"ronfix_version"); else wanted_version = true, press_menu(L"back"); }
	else if (!strcmp(w, "back")) press_menu(L"back");
	else if (!strcmp(w, "exit")) press_menu(L"quit"); /* the game asks first */
}
static bool home_key(WPARAM w)
{
	if (*open_id || w != VK_ESCAPE) return false;
	if (*focus) focus[0] = 0; else if (wanted_way) wanted_way = 0; else if (own_list()) press_menu(L"back"); else if (home_tab) home_tab = 0; else press_menu(L"quit"); /* as in the game's own menu */
	return true;
}
static unsigned home_state()
{
	unsigned s = 29;
	int n = home_win ? num(home_win, 0xA0) : 0;
	unsigned char **c = n ? (unsigned char **)ptr(home_win, 0xAC) : 0;
	for (int i = 0; c && i < n; i++) if (c[i]) s = s * 31 + (unsigned)c[i] + (num(c[i], 8) & 0x19);
	if (unsigned char *v = in_menu(L"ronfix_version")) text_of(v + 0x2C4, version_text, 80);
	for (wchar_t *p = version_text; *p; p++) s = s * 31 + *p;
	return (s * 31 + (wanted_way != 0)) * 31 + (unsigned)pop + pop_sig();
}
