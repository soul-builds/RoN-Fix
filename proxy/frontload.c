/* ------------------------------------------------------------------ the new menus ([interface])
 * The pages themselves are a file of their own, ronfix-front.dll (tools/ui: frontdll.c, newfront.cpp), their pictures in ronfix\front:
 * they draw with Windows' Direct2D and need the C++ runtime, which the core does without. The core only loads that file, once
 * the game has a window and shows pictures: not earlier, because a DLL loaded while the game starts Steam can lock the two against each
 * other (see WarmCrypto in DllMain). Without the file, with Load=0, or when Windows refuses it, the game's own menus are all there is.
 * [interface] New=1: the new menus. 0 (default): the game's own, and nothing of this is loaded before the player clicks "New look (beta)" in the
 * main menu (newlook.c). Load=0: never.
 * A test copy may have the DLL beside its pictures. The art comes over the network (artpack.c) or from hand, always with ronfix\menus.irf, whose second number
 * says which version it is: a DLL never meets pictures it does not know. */
#define LOOK_MENUS_VERSION 1  /* the pictures, letters and sounds of the menus: one more with every change (artpack.c, tools/ui/packlook.py) */
#define LOOK_BATTLE_VERSION 1 /* the sheets of the match screen, likewise */
/* the full name of a file beside the core, or else in the second place; 0 (and no name) = in neither */
static int look_file(WCHAR *o, const WCHAR *first, const WCHAR *second)
{
	HMODULE me = 0;
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (const WCHAR *)look_file, &me);
	DWORD n = GetModuleFileNameW(me, o, MAX_PATH);
	while (n > 0 && o[n - 1] != '\\')
		n--;
	if (!n || n > MAX_PATH - 48)
		return o[0] = 0;
	lstrcpyW(o + n, first);
	if (GetFileAttributesW(o) != INVALID_FILE_ATTRIBUTES)
		return 1;
	if (second)
		lstrcpyW(o + n, second);
	return second && GetFileAttributesW(o) != INVALID_FILE_ATTRIBUTES ? 1 : (o[0] = 0);
}
static int look_art(const WCHAR *stamp) /* the version of that folder's art; 0 = not here, or not whole */
{
	WCHAR p[MAX_PATH], q[40];
	DWORD h[2] = {0, 0}, got = 0;
	wsprintfW(q, L"ronfix\\%s", stamp);
	if (!look_file(p, q, 0))
		return 0;
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	int ok = f != INVALID_HANDLE_VALUE && ReadFile(f, h, 8, &got, NULL) && got == 8 && h[0] == 0x44465249u; /* "IRFD" */
	if (f != INVALID_HANDLE_VALUE)
		CloseHandle(f);
	return ok ? (int)h[1] : 0;
}
#define FL_WAIT_MS 600000 /* a slow PC's start, with the films */
static WCHAR fl_file[MAX_PATH];
static void __cdecl fl_say(const char *t) { logline("NEWMENUS: %s", t); }
static BOOL CALLBACK fl_window(HWND h, LPARAM l)
{
	DWORD p = 0;
	char c[24] = "";
	GetWindowThreadProcessId(h, &p);
	if (p != GetCurrentProcessId() || !IsWindowVisible(h) || !GetClassNameA(h, c, sizeof c) || lstrcmpA(c, "BigHugeClass"))
		return TRUE;
	*(HWND *)l = h;
	return FALSE;
}
static int fl_wait(void) /* until the game has its window */
{
	HWND w = 0;
	for (DWORD t = GetTickCount(); !w && GetTickCount() - t < FL_WAIT_MS; Sleep(100))
		EnumWindows(fl_window, (LPARAM)&w);
	return w != 0;
}
static volatile LONG fl_state; /* 0 not asked for, 1 on its way, 2 there, 3 not possible */
static int(__cdecl *fl_open)(int); /* 1: the page "New look" over the game's own menus, 2: the new menus from now on */
static DWORD WINAPI fl_thread(LPVOID x)
{
	(void)x;
	if (!fl_wait())
		return logline("NEWMENUS: no window of the game was seen: not loaded"), InterlockedExchange(&fl_state, 3), 0;
	DWORD was = 0;
	SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &was); /* refused by Windows: no message box */
	HMODULE m = LoadLibraryExW(fl_file, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	DWORD e = GetLastError();
	SetThreadErrorMode(was, NULL);
	int(__cdecl *start)(void(__cdecl *)(const char *)) = m ? (void *)GetProcAddress(m, "ronfix_front_start") : 0;
	if (!start)
		return logline("NEWMENUS: ronfix-front.dll could not be loaded (error %lu): the game's own menus", e), InterlockedExchange(&fl_state, 3), 0;
	int ok = start(fl_say);
	fl_open = (void *)GetProcAddress(m, "ronfix_front_open");
	logline("NEWMENUS: %s", ok ? "ready" : "not possible here: the game's own menus");
	InterlockedExchange(&fl_state, ok ? 2 : 3);
	return 0;
}
static int fl_load(void) /* 1 = it is there or on its way */
{
	if (InterlockedCompareExchange(&fl_state, 1, 0))
		return fl_state != 3;
	HANDLE t = CreateThread(NULL, 0, fl_thread, NULL, 0, NULL);
	if (t)
		return CloseHandle(t), 1;
	return InterlockedExchange(&fl_state, 3), 0;
}
static int fl_there(void) { return fl_file[0] && look_art(L"menus.irf") == LOOK_MENUS_VERSION; }
static int fl_init(const char *inipath) /* 1 = it will be loaded */
{
	if (GetPrivateProfileIntA("interface", "Load", 1, inipath) != 1)
		return logline("NEWMENUS: off ([interface] Load=0)"), 0;
	if (!look_file(fl_file, L"ronfix-front.dll", L"ronfix\\front\\ronfix-front.dll"))
		return 0; /* a release without them says nothing */
	if (GetPrivateProfileIntA("interface", "New", 0, inipath) != 1)
		return 0; /* off: not loaded at all */
	if (!fl_there())
		return logline("NEWMENUS: their pictures are not here, or of another version: the game's own menus until IRoN has fetched them"), 0;
	return fl_load();
}
