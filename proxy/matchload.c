/* ------------------------------------------------------------------ the match screen's new look ([interface] Match)
 * A file of its own, ronfix-match.dll (tools/ui/match), its art in ronfix\match, loaded like the new menus (frontload.c) and only when it is on.
 * Match=0 (default): the game's own. 1: Faithful, new art on today's places, what the switch turns on. 2: Glass, the new layout, only if chosen (paused: look_glass.h). In a match the choice stands in the game menu (F10);
 * the file tells us when it changes, so that it is kept. Without the file, or when anything is not as expected: the game's own. */
static WCHAR ml_file[MAX_PATH];
static char ml_ini[MAX_PATH];
static int ml_what;
static void __cdecl ml_say(const char *t)
{
	logline("MATCHLOOK: %s", t);
	if (!memcmp(t, "chosen ", 7) && t[7] >= '0' && t[7] <= '2') {
		char v[4] = {t[7], 0};
		ml_what = t[7] - '0';
		uis_by_look(ml_what); /* the size of the other look, with the next ronfix_size(-2) */
		WritePrivateProfileStringA("interface", "Match", v, ml_ini);
	}
}
static int ml_loaded; /* 0 not asked for, 1 there, -1 not possible */
static int ml_bring(void) /* once; at the start on a thread of its own, later on the game's main thread, so that nothing is half changed while it draws */
{
	DWORD was = 0;
	if (ml_loaded)
		return ml_loaded > 0;
	ml_loaded = -1;
	SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &was);
	HMODULE m = LoadLibraryExW(ml_file, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	DWORD e = GetLastError();
	SetThreadErrorMode(was, NULL);
	int(__cdecl *start)(void(__cdecl *)(const char *), int) = m ? (void *)GetProcAddress(m, "ronfix_match_start") : 0;
	if (!start)
		return logline("MATCHLOOK: ronfix-match.dll could not be loaded (error %lu): the game's own match screen", e), 0;
	int ok = start(ml_say, ml_what);
	logline("MATCHLOOK: %s", ok ? "ready" : "not possible here: the game's own match screen");
	return ml_loaded = ok ? 1 : -1, ok;
}
static DWORD WINAPI ml_thread(LPVOID x)
{
	(void)x;
	if (fl_wait())
		ml_bring();
	return 0;
}
static int ml_there(void) /* its file lies beside the game, and its art is whole (uiscale.c asks before the window exists) */
{
	return (ml_file[0] || look_file(ml_file, L"ronfix-match.dll", L"ronfix\\match\\ronfix-match.dll")) && look_art(L"battle.irf") == LOOK_BATTLE_VERSION;
}
static int ml_init(const char *inipath)
{
	lstrcpynA(ml_ini, inipath, MAX_PATH), ml_what = look_kind(GetPrivateProfileIntA("interface", "Match", 0, inipath));
	if (GetPrivateProfileIntA("interface", "MatchLoad", 1, inipath) != 1)
		return ml_file[0] = 0;
	if (!ml_there() || ml_what < 1 || ml_what > 2) /* off: not loaded at all */
		return 0;
	HANDLE t = CreateThread(NULL, 0, ml_thread, NULL, 0, NULL);
	if (t)
		CloseHandle(t);
	return t != 0;
}
