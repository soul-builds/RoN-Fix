/* Unit tests for frontload.c, matchload.c and newlook.c (the new look: files of their own, and the main menu's row for it). Included by thunk_test.c. No window
 * of the game here, so nothing is ever loaded: only what decides about it, and that nothing at all happens while the look is off. */
static int __cdecl fl_t_start(void(__cdecl *say)(const char *)) { say("hello"); return 1; }
static void fl_t_put(const WCHAR *path, const char *b, int n)
{
	DWORD w;
	HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	if (f != INVALID_HANDLE_VALUE)
		WriteFile(f, b, (DWORD)n, &w, NULL), CloseHandle(f);
}
static void test_frontload(void)
{
	char ini[MAX_PATH], was_ini[MAX_PATH];
	WCHAR was[MAX_PATH], mwas[MAX_PATH], dll[MAX_PATH], stamp[MAX_PATH], sub[MAX_PATH], label[80];
	LONG state = fl_state;
	int what = ml_what, loaded = ml_loaded;
	DWORD n = GetTempPathA(MAX_PATH - 40, ini);
	lstrcpyW(was, fl_file), lstrcpyW(mwas, ml_file), lstrcpyA(was_ini, nl_ini);
	wsprintfA(ini + n, "ronfix-front-%lu.ini", GetCurrentProcessId());
	WritePrivateProfileStringA("interface", "Load", "0", ini);
	fl_file[0] = 0, fl_state = 0;
	nl_read(ini);
	check(fl_init(ini) == 0 && !fl_file[0] && !nl_enabled && !nl_want, "new menus: Load=0: not even looked for, and no row in the main menu");
	WritePrivateProfileStringA("interface", "Load", NULL, ini);
	nl_read(ini);
	check(fl_init(ini) == 0 && !fl_file[0] && !nl_enabled, "new menus: a release without the file: no thread, no row, the game's own menus");
	/* beside the core first, then beside its pictures (test copies) */
	HMODULE me = 0;
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (const WCHAR *)test_frontload, &me);
	int k = (int)GetModuleFileNameW(me, dll, MAX_PATH);
	while (k && dll[k - 1] != '\\')
		k--;
	dll[k] = 0;
	lstrcpyW(sub, dll), lstrcatW(sub, L"ronfix"), CreateDirectoryW(sub, NULL);
	lstrcpyW(stamp, sub), lstrcatW(stamp, L"\\menus.irf");
	lstrcatW(dll, L"ronfix-front.dll");
	fl_t_put(dll, "no program", 10);
	nl_read(ini);
	int a = nl_enabled && !lstrcmpW(fl_file, dll) && !nl_new && nl_lit;
	fl_t_put(stamp, "IRFD\1\0\0\0", 8);
	a = a && fl_there() && look_art(L"menus.irf") == 1 && !fl_init(ini) && !fl_state;
	check(a, "new menus: New=0: the file and all its pictures are here, and still nothing is loaded and no thread runs");
	int b = !nl_lack(3) && !nl_lack(4);
	fl_t_put(stamp, "IRFD\2\0\0\0", 8);
	b = b && !fl_there() && !nl_lack(3);
	WritePrivateProfileStringA("interface", "New", "1", ini);
	nl_read(ini);
	b = b && nl_new && nl_lack(3) == LOOK_MENUS_VERSION && !fl_init(ini) && !fl_state;
	fl_t_put(stamp, "JUNK\1\0\0\0", 8), b = b && !look_art(L"menus.irf");
	fl_t_put(stamp, "IRF", 3), b = b && !look_art(L"menus.irf");
	DeleteFileW(stamp), b = b && !look_art(L"menus.irf") && nl_lack(3);
	check(b, "new menus: pictures of another version, or none: the game's own menus, and the right ones are fetched");
	WritePrivateProfileStringA("interface", "New", NULL, ini);
	nl_read(ini);
	/* the match screen, likewise */
	ml_file[0] = 'x', ml_loaded = 0;
	WritePrivateProfileStringA("interface", "Match", "0", ini);
	check(!ml_init(ini) && !ml_loaded && !ml_what, "match screen: Match=0: no thread, not loaded");
	/* the row's text */
	int page_was = nl_page_on;
	nl_page_on = 0;
	int c = !nl_label(L"New look (beta)", label);
	nl_page_on = 1, nl_lit = 1, nl_want = 0;
	c = c && nl_label(L"New look (beta)", label) == 2 && !lstrcmpW(label, L"New look (beta)") && !nl_label(L"New look", label) && !nl_label(L"", label) && !nl_label(L"IRoN 2.6: up to date", label);
	nl_want = 1, ga.busy = 1, ga.t.all = 1000, ga.t.done = 420;
	c = c && nl_label(L"New look (beta): 41 %", label) == 1 && !lstrcmpW(label, L"New look (beta): 42 %");
	ga.busy = 0, ga.asked = 1, ga.result = 1;
	c = c && nl_label(L"New look (beta): 42 %", label) == 1 && !lstrcmpW(label, L"New look (beta): no connection");
	ga.asked = 0, ga.result = 0;
	c = c && nl_label(L"New look (beta)", label) == 1 && !lstrcmpW(label, L"New look (beta): looking...");
	nl_ended(5);
	c = c && !nl_want && nl_fail == 5; /* no room on the disk: it does not try for ever */
	nl_fail = 0, nl_want = 0;
	check(c, "new look: the main menu's row says how far it is, and gives up where trying again is of no use");
	static const char page[] = "<MAINMENU name=\"Main Menu\">\r\n        <BUTTON name=\"options_menu\" title=\"Tools\" width=\"454\" height=\"35\"/>\r\n"
	                           "        <BUTTON name=\"quit\" title=\"Exit\"/>\r\n</MAINMENU>";
	DWORD on = 0, rn = 0;
	char *o = vm_xml_make(page, sizeof page - 1, L"2.6", &on), *with = o ? nl_xml_make(o, on, &rn) : 0;
	int at = with ? uis_find(with, rn, "ronfix_look") : -1;
	check(with && at > uis_find(with, rn, "options_menu") && at < uis_find(with, rn, "title=\"IRoN 2.6\"") && !nl_xml_make(with, rn, &on), "new look: its row stands above IRoN's version, once");
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	if (with)
		HeapFree(GetProcessHeap(), 0, with);
	/* the line at a match's end: what was drawn, not what is set */
	zero(&looks_all, sizeof looks_all), zero(&looks_now, sizeof looks_now), nl_seen = 0, nl_frame = 0;
	nl_frames(0);
	int e = !nl_seen;
	nl_frames(5);
	for (int i = 0; i < 4; i++)
		looks_picture(), looks_now.land = i != 2, looks_now.build = 10 + (unsigned)i, looks_now.unit_own = i == 1;
	looks_picture();
	e = e && nl_seen && looks_all.pics == 5 && looks_all.land == 3 && looks_all.build == 13 && looks_all.unit_own == 1 && !looks_all.unit;
	nl_say_at = GetTickCount() - 1, nl_new = 1, nl_frames(6);
	e = e && looks_all.pics == 5 && looks_all.build == 13 && (int)(nl_say_at - GetTickCount()) > NL_EVERY / 2; /* "so far" sets nothing back and comes once a minute */
	nl_frames(3); /* another match */
	e = e && nl_seen && !looks_all.pics && !looks_all.land;
	nl_match_over();
	check(e && !nl_seen, "new look: one line for every match, counted from what was drawn");
	nl_page_on = page_was, zero(&ga, sizeof ga);
	HWND w = 0;
	EnumWindows(fl_window, (LPARAM)&w);
	check(!w, "new menus: only a window of this process and of the game's class counts");
	check(fl_t_start(fl_say) == 1, "new menus: their lines go into the log");
	DeleteFileW(dll), RemoveDirectoryW(sub), DeleteFileA(ini);
	lstrcpyW(fl_file, was), lstrcpyW(ml_file, mwas), lstrcpyA(nl_ini, was_ini), fl_state = state, ml_what = what, ml_loaded = loaded, nl_enabled = nl_new = nl_want = nl_lit = 0;
}
