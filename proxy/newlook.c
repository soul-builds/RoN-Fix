/* ------------------------------------------------------------------ "New look (beta)" in the game's own main menu
 * Included at the end of netproxy.c, after looks.c. The user (2026-12-29): "By default 2.6 will mostly look like 2.5.4 with the option to turn on
 * the new ui, art, graphics in it. That option will have (beta written on it) and there would be a way to revert to the original UI art graphics etc."
 *
 * One button more in the main menu, above IRoN's version, made and drawn like that one (versionmenu.c). While the look is off this button is all there is of
 * it: no file is loaded, nothing of the game is changed for it, nothing is fetched (tools/ui/betatest.py off proves it against 2.6 without the look).
 * 1. The art is not here: a click asks, then the updater fetches all of it (gfxfetch.c, artpack.c): signed, in the background, it waits while a match runs
 *    and goes on after a restart ([interface] Want=1). The button says how far it is; a click on it can stop it. Until everything is here the original look stays.
 *    Then all parts go on together, the next time the main menu stands.
 * 2. The art is here: a click opens the page "New look" (tools/ui/front_looks.h): turn everything on, back to the original look, a switch for each part.
 * 3. The way back stands in the same places: on that page, and at the foot of the new main menu.
 * [interface] Card=1: the button is lit until it was clicked once. */
#define NL_BUTTON L"ronfix_look"
#define NL_TEXT L"New look (beta)"
#define NL_MENUS_MB 45   /* what the menus' and the battle screen's packs weigh (tools/ui/packlook.py) */
#define NL_BATTLE_MB 28

static int nl_enabled;      /* this release has the look, and the button may be there */
static int nl_page_on;      /* it is on the main menu's page */
static int nl_lit;          /* never clicked so far */
static int nl_new;          /* [interface] New: the menus are to be the new ones */
static int nl_fail;         /* the last download ended for good: the updater's number */
static int vm_box(const WCHAR *text, const WCHAR *yes, const WCHAR *no); /* versionmenu.c */
static int nl_open;         /* a page is to be opened as soon as the menus' file is loaded: fl_open's number */
static char nl_ini[MAX_PATH];

static void nl_keep(const char *key, int v)
{
	char t[12];
	wsprintfA(t, "%d", v);
	if (nl_ini[0])
		WritePrivateProfileStringA("interface", key, t, nl_ini);
}
/* the version of the menus' (3) or the battle screen's art (4) when it is wanted and not here, else 0 (gfxfetch.c) */
static int nl_lack(int kind)
{
	if (kind == 3)
		return fl_file[0] && (nl_want || nl_new) && look_art(L"menus.irf") != LOOK_MENUS_VERSION ? LOOK_MENUS_VERSION : 0;
	return ml_file[0] && (nl_want || ml_what > 0) && look_art(L"battle.irf") != LOOK_BATTLE_VERSION ? LOOK_BATTLE_VERSION : 0;
}
/* MB to fetch for all of it, as far as this PC can have it; 0 = everything is here */
static int nl_rest(void)
{
	int mb = 0;
	if (fl_file[0] && look_art(L"menus.irf") != LOOK_MENUS_VERSION)
		mb += NL_MENUS_MB;
	if (ml_file[0] && look_art(L"battle.irf") != LOOK_BATTLE_VERSION)
		mb += NL_BATTLE_MB;
	if (gfx_available() && ga_possible()) {
		if (!land_there())
			land_there_k = 0;
		mb += (land_there() ? 0 : GA_LAND_MB) + (PART_BUILD && ga_missing() ? GA_BUILD_MB : 0) + (PART_UNITS && !unit_there() ? GA_UNIT_MB : 0);
	}
	return mb;
}
static int nl_parts(void) /* how many parts are on */
{
	int n = nl_new = nl_ini[0] ? GetPrivateProfileIntA("interface", "New", 0, nl_ini) == 1 : nl_new; /* the pages write it, too */
	for (int p = LOOK_MATCH; p <= LOOK_UNITS; p++)
		n += (ronfix_look(p, -1) & 0xff) != 0;
	return n;
}
static void nl_all_on(void)
{
	nl_want = 0, nl_keep("Want", 0);
	for (int p = LOOK_UNITS; p >= LOOK_MATCH; p--)
		if (!(ronfix_look(p, -1) & 0xff))
			ronfix_look(p, 1);
	nl_new = 1, nl_keep("New", 1);
	logline("NEWLOOK: everything is here: all parts on (land %x, buildings %x, figures %x, battle screen %x)", ronfix_look(LOOK_LAND, -1) & 0xffffff, ronfix_look(LOOK_BUILD, -1) & 0xffffff,
	        ronfix_look(LOOK_UNITS, -1) & 0xffffff, ronfix_look(LOOK_MATCH, -1) & 0xffffff);
	if (fl_state == 2)
		nl_open = 2; /* its file runs already */
	else
		fl_load(); /* it reads New=1 */
}
static void nl_all_off(void)
{
	for (int p = LOOK_UNITS; p >= LOOK_MATCH; p--)
		ronfix_look(p, 0);
	nl_new = 0, nl_keep("New", 0);
}
/* a download has ended (gfxfetch.c, on the game's main thread, no match runs) */
static void nl_ended(int result)
{
	if (ml_what > 0 && !ml_loaded && ml_there())
		ml_bring();
	if (nl_new && !fl_state && fl_there())
		fl_load();
	if (!nl_want || !nl_rest())
		return; /* nl_round sees it */
	if (result == 2 || result == 5 || result == 6 || result == 8 || result < 0) { /* asking again would bring the same */
		nl_fail = result, nl_want = 0, nl_keep("Want", 0);
		logline("NEWLOOK: not fetched (result %d): the original look stays", result);
	}
}

/* ---------------------------------------------------------------- in the main menu (called by versionmenu.c) */
static char *nl_xml_make(const char *src, DWORD n, DWORD *out_n)
{
	return uis_insert_after(src, n, "<MAINMENU |<BUTTON name=\"options_menu\"", "/>",
	                        "\r\n        <BUTTON name=\"ronfix_look\" title=\"New look (beta)\" width=\"454\" height=\"35\"/>", "ronfix_look", out_n);
}
/* is that the text of this button? Then the one it should have now: 1, or 2 = lit */
static int nl_label(const WCHAR *has, WCHAR *o)
{
	static const WCHAR name[] = NL_TEXT;
	if (!nl_page_on)
		return 0;
	for (int i = 0; name[i]; i++)
		if (has[i] != name[i])
			return 0;
	if (nl_want && ga.busy && ga.t.all > 0)
		wsprintfW(o, NL_TEXT L": %d %%", MulDiv(ga.t.done, 100, ga.t.all));
	else if (nl_want)
		lstrcpyW(o, ga.asked && !ga.busy && ga.result ? NL_TEXT L": no connection" : NL_TEXT L": looking...");
	else
		lstrcpyW(o, NL_TEXT);
	return nl_lit && !nl_want ? 2 : 1;
}
static void nl_ask(void)
{
	WCHAR t[500];
	int mb = nl_rest();
	static const WCHAR what[] = L"New menus, a new battle screen, new land, buildings and units, for you alone: other players notice nothing.\nThis is a beta: some of it is not finished.\n";
	switch (nl_fail) {
	case 5:  wsprintfW(t, L"The new look could not be saved on this PC.\nIt needs about 1.5 GB of free disk space."); break;
	case 6:  wsprintfW(t, L"The new look needs Windows 8 or newer."); break;
	case 0:  wsprintfW(t, L"%sIRoN fetches %d MB for it first. Until all of it is here, everything stays as it is. The way back is in this menu, too.", what, mb); break;
	default: wsprintfW(t, L"The new look could not be fetched. Everything stays as it is.\nIRoN needs %d MB for it.", mb);
	}
	if (nl_fail == 6) {
		vm_box(t, L"OK", L"Close");
		return;
	}
	if (!vm_box(t, nl_fail ? L"Try again" : L"Turn it on", L"Not now"))
		return;
	nl_fail = 0, nl_want = 1, nl_keep("Want", 1);
	ga.next = 0, ga.asked = 0, ga.t.stop = 0;
	logline("NEWLOOK: the player wants it: %d MB to fetch", mb);
}
/* 1 = the click was for this button */
static int nl_click(const WCHAR *name)
{
	if (!nl_page_on || lstrcmpW(name, NL_BUTTON))
		return 0;
	((void(__stdcall *)(int))UIS_EX(0x0097f770))(0xaf); /* the menu's click */
	if (nl_lit)
		nl_lit = 0, nl_keep("Card", 0);
	if (nl_want) {
		if (vm_box(L"The new look is on its way. You can play meanwhile: during a match IRoN fetches nothing.\nWhen all of it is here, it goes on by itself in this menu.", L"Stop it", L"Go on") && nl_want) {
			nl_want = 0, nl_keep("Want", 0), ga.t.stop = 1;
			logline("NEWLOOK: the player stops it; what is here so far stays for the next time");
		}
	} else if (nl_rest() && !nl_parts())
		nl_ask();
	else if (fl_state != 3 && fl_there() && fl_load())
		nl_open = 1; /* the page with all the switches */
	else if (nl_parts()) {
		if (vm_box(L"A part of the new look is on.\nBring the original look back?", L"Original look", L"Keep it"))
			nl_all_off();
	} else
		nl_ask();
	return 1;
}
/* a round of the main menu's waiting loop: outside of everything the game does there. 1 = something of ours comes up, no box now */
static int nl_round(void)
{
	if (!nl_page_on)
		return 0;
	if (nl_want && !ga.busy && !nl_rest())
		nl_all_on();
	if (!nl_open)
		return 0;
	if (fl_state == 2 && fl_open) {
		int how = nl_open;
		nl_open = 0;
		if (!fl_open(how))
			logline("NEWLOOK: the page could not be opened");
	} else if (fl_state == 3 || (fl_state == 2 && !fl_open))
		nl_open = 0;
	return 1;
}

/* ---------------------------------------------------------------- one line at the end of every match: what was really drawn of the new look */
static int nl_seen;       /* a match runs, or ran and has not been written down */
static unsigned nl_frame;
static int nl_count(const WCHAR *file, const char *fn) /* since the last question */
{
	HMODULE m = GetModuleHandleW(file);
	int(__cdecl *f)(void) = m ? (void *)GetProcAddress(m, fn) : 0;
	return f ? f() : 0;
}
static int nl_screen, nl_menus; /* the battle screen's pieces and the menus' pages drawn, counted by their own files */
static DWORD nl_say_at;         /* the next "so far" */
static DWORD nl_began;
static void nl_line(const char *when)
{
	nl_screen += nl_count(L"ronfix-match.dll", "ronfix_match_drawn"), nl_menus += nl_count(L"ronfix-front.dll", "ronfix_front_drawn");
	logline("LOOKS %s: land %u of %u pictures, step %d; buildings %u drawn, %u the game's own; figures %u drawn, %u own; screen %d; menus %d", when, looks_all.land, looks_all.pics ? looks_all.pics - 1 : 0, land_easy,
	        looks_all.build, looks_all.build_own, looks_all.unit, looks_all.unit_own, nl_screen, nl_menus);
}
#define NL_MATCH 3000
static void nl_match_over(void)
{
	if (!nl_seen)
		return;
	nl_seen = 0;
	looks_picture();
	if (GetTickCount() - nl_began >= NL_MATCH) /* the counter runs on for a second after a match, and once at the start of the game */
		nl_line("match");
	__builtin_memset(&looks_all, 0, sizeof looks_all), __builtin_memset(&looks_now, 0, sizeof looks_now), nl_screen = nl_menus = 0;
}
#define NL_SOON 30000 /* the first "so far", for matches that end with the program: tests, a crash */
#define NL_EVERY 60000
static void nl_frames(unsigned f) /* the match's frame counter, four times a second while it moves */
{
	DWORD now = GetTickCount();
	if (f < nl_frame)
		nl_match_over(); /* another match, or a recording from its beginning */
	if (f != nl_frame && f) {
		if (!nl_seen)
			nl_began = now, nl_say_at = now + NL_SOON;
		else if ((int)(now - nl_say_at) >= 0) {
			nl_say_at = now + NL_EVERY;
			if (nl_parts()) /* with everything off only the line at the end */
				nl_line("so far");
		}
		nl_seen = 1;
	}
	nl_frame = f;
}

/* before vm_init, which writes the main menu's page */
static void nl_read(const char *inipath)
{
	lstrcpynA(nl_ini, inipath, MAX_PATH);
	nl_enabled = GetPrivateProfileIntA("interface", "Load", 1, inipath) == 1 && look_file(fl_file, L"ronfix-front.dll", L"ronfix\\front\\ronfix-front.dll");
	nl_new = nl_enabled && GetPrivateProfileIntA("interface", "New", 0, inipath) == 1;
	nl_lit = GetPrivateProfileIntA("interface", "Card", 1, inipath) == 1;
	nl_want = nl_enabled && GetPrivateProfileIntA("interface", "Want", 0, inipath) == 1;
}
