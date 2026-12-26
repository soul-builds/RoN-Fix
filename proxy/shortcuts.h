/* Steam's shortcuts to the game show IRoN's icon while IRoN is installed (user's wish, 2026-11-29), so players see
 * at a glance that they start the game with IRoN. Shared by:
 *   setup/setup.c    on Install (sc_all 1) and on "Restore original game" (sc_all 0)
 *   proxy/update.c   once, for players who only ever update and so never run the setup again
 * The rules:
 *   - only .url files that start this game through Steam (URL=steam://rungameid/287450), on the desktop (the player's
 *     and the shared one) and in the Start menu's Steam folder: what Steam writes for "Add desktop shortcut";
 *   - only while the icon is still Steam's own (a file in Steam's steam\games folder, or the game's exe, or none): a
 *     player who chose another icon keeps it;
 *   - the icon it had is kept in the same file, section [ronfix] (Windows ignores sections it does not know), and
 *     Restore puts exactly that back and removes the section. Nothing else in the file changes.
 * No CRT (the updater has none): kernel32 and shell32 only, shell32 loaded by name. */
#define SC_URL L"steam://rungameid/287450"
#define SC_APP L"ronfix\\RoN-Fix.exe"

typedef HRESULT(WINAPI *sc_folder_fn)(HWND, int, HANDLE, DWORD, LPWSTR);
typedef void(WINAPI *sc_notify_fn)(LONG, UINT, LPCVOID, LPCVOID);

static int sc_ieq(const WCHAR *a, const WCHAR *b) { return CompareStringOrdinal(a, -1, b, -1, TRUE) == CSTR_EQUAL; }
/* case-insensitive: does s contain part? */
static int sc_has(const WCHAR *s, const WCHAR *part)
{
	int n = lstrlenW(s), m = lstrlenW(part);
	for (int i = 0; i + m <= n; i++)
		if (CompareStringOrdinal(s + i, m, part, m, TRUE) == CSTR_EQUAL)
			return 1;
	return 0;
}
static void sc_notify(const WCHAR *file)
{
	HMODULE sh = GetModuleHandleW(L"shell32.dll");
	if (!sh)
		sh = LoadLibraryW(L"shell32.dll");
	sc_notify_fn f = sh ? (sc_notify_fn)GetProcAddress(sh, "SHChangeNotify") : 0;
	if (f)
		f(0x00002000 /* SHCNE_UPDATEITEM */, 0x0005 /* SHCNF_PATHW */, file, NULL);
}
/* Which icon RoN-Fix.exe carries, kept as [shortcuts] Icon in ronfix.ini: 1 = the bolted letters (up to 2.5.1), 2 = the
 * soldiers in the sunset (2.5.2, with only a helmet in a desktop shortcut's size), 3 = the soldiers there too (from 2.5.3). Windows keeps showing the old picture of a file it has seen, so once per new icon the
 * shell is told to forget its icons (what installers do); no shortcut is changed by that. */
#define SC_APPICON 3
#define SC_APPICON_TEXT L"3"
static void sc_new_icon(void)
{
	HMODULE sh = LoadLibraryW(L"shell32.dll");
	sc_notify_fn f = sh ? (sc_notify_fn)GetProcAddress(sh, "SHChangeNotify") : 0;
	if (f)
		f(0x08000000 /* SHCNE_ASSOCCHANGED */, 0 /* SHCNF_IDLIST */, NULL, NULL);
}
/* Steam's own icon for the game (or none), as opposed to one the player picked */
static int sc_steam_icon(const WCHAR *icon)
{
	return !icon[0] || sc_has(icon, L"\\steam\\games\\") || sc_has(icon, L"riseofnations.exe");
}

/* one .url file. brand 1: IRoN's icon (app = ronfix\RoN-Fix.exe of this game folder); 0: back to what it had.
 * Returns 1 if the file was changed. */
static int sc_file(const WCHAR *file, int brand, const WCHAR *app)
{
	static WCHAR url[64], icon[MAX_PATH], idx[16], kept[MAX_PATH]; /* static: no stack probe without the CRT (one thread) */
	GetPrivateProfileStringW(L"InternetShortcut", L"URL", L"", url, 64, file);
	if (!sc_ieq(url, SC_URL))
		return 0;
	GetPrivateProfileStringW(L"InternetShortcut", L"IconFile", L"", icon, MAX_PATH, file);
	GetPrivateProfileStringW(L"ronfix", L"IconFile", L"\x01", kept, MAX_PATH, file);
	int has_kept = kept[0] != 1;
	if (brand) {
		if (has_kept) { /* already ours: follow the app only if the one it shows is gone (the game folder moved) */
			if (sc_ieq(icon, app) || GetFileAttributesW(icon) != INVALID_FILE_ATTRIBUTES)
				return 0; /* (a second install, such as a test copy, must not take the shortcuts over: seen 2026-11-29) */
		} else {
			if (!sc_steam_icon(icon))
				return 0; /* the player's own choice */
			GetPrivateProfileStringW(L"InternetShortcut", L"IconIndex", L"0", idx, 16, file);
			if (!WritePrivateProfileStringW(L"ronfix", L"IconFile", icon, file) ||
			    !WritePrivateProfileStringW(L"ronfix", L"IconIndex", idx, file))
				return 0;
		}
		if (!WritePrivateProfileStringW(L"InternetShortcut", L"IconFile", app, file) ||
		    !WritePrivateProfileStringW(L"InternetShortcut", L"IconIndex", L"0", file))
			return 0;
	} else {
		if (!has_kept)
			return 0;
		GetPrivateProfileStringW(L"ronfix", L"IconIndex", L"0", idx, 16, file);
		if (kept[0])
			WritePrivateProfileStringW(L"InternetShortcut", L"IconFile", kept, file);
		else
			WritePrivateProfileStringW(L"InternetShortcut", L"IconFile", NULL, file);
		WritePrivateProfileStringW(L"InternetShortcut", L"IconIndex", idx, file);
		WritePrivateProfileStringW(L"ronfix", NULL, NULL, file); /* the whole section */
	}
	sc_notify(file);
	return 1;
}

/* every .url in one folder; returns how many changed */
static int sc_folder(const WCHAR *dir, int brand, const WCHAR *app)
{
	static WCHAR pat[MAX_PATH], f[MAX_PATH];
	static WIN32_FIND_DATAW fd;
	int n = 0;
	if (lstrlenW(dir) + 8 >= MAX_PATH)
		return 0;
	lstrcpyW(pat, dir);
	lstrcatW(pat, L"\\*.url");
	HANDLE h = FindFirstFileW(pat, &fd);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	do {
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY || lstrlenW(dir) + lstrlenW(fd.cFileName) + 2 >= MAX_PATH)
			continue;
		lstrcpyW(f, dir);
		lstrcatW(f, L"\\");
		lstrcatW(f, fd.cFileName);
		n += sc_file(f, brand, app);
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	return n;
}

/* the desktops and the Start menu's Steam folders. app = the game folder's ronfix\RoN-Fix.exe (its icon is IRoN's).
 * Returns how many changed. */
static int sc_all(const WCHAR *app, int brand)
{
	static const int where[4] = { 0x0010 /* CSIDL_DESKTOPDIRECTORY */, 0x0019 /* CSIDL_COMMON_DESKTOPDIRECTORY */,
	                              0x0002 /* CSIDL_PROGRAMS */, 0x0017 /* CSIDL_COMMON_PROGRAMS */ };
	static WCHAR dir[MAX_PATH];
	HMODULE sh = GetModuleHandleW(L"shell32.dll");
	if (!sh)
		sh = LoadLibraryW(L"shell32.dll");
	sc_folder_fn get = sh ? (sc_folder_fn)GetProcAddress(sh, "SHGetFolderPathW") : 0;
	if (!get)
		return 0;
	int n = 0;
	for (int k = 0; k < 4; k++) {
		if (get(NULL, where[k], NULL, 0, dir) != S_OK)
			continue;
		if (k >= 2) { /* Start menu: only Steam's own folder */
			if (lstrlenW(dir) + 7 >= MAX_PATH)
				continue;
			lstrcatW(dir, L"\\Steam");
		}
		n += sc_folder(dir, brand, app);
	}
	return n;
}
