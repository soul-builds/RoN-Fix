/* ------------------------------------------------------------------ what a problem report says about the PC and the game's files (IRoN 2.5.5)
 * The user (2026-12-29): "make sure it covers EVERYTHING we potentially need". Three texts, all shown to the player before anything is sent:
 *   pc.txt     Windows, processor, memory, graphics cards and their drivers, screens, free disk space, mains or battery, and how it is connected
 *              (cable, Wi-Fi, mobile; the kind and the speed only: asking Windows' own table which way leads out sends nothing)
 *   files.txt  IRoN's files and the game's program and rules files: name, size, the beginning of the checksum, date; whether the six files a match is
 *              calculated from are the game's own; how many mods are on, with the Workshop's public number, never a mod's or its maker's name
 *   game.txt   the game's own options (rise2.ini), only the ones listed here and only numbers
 * Never: the name of the PC or its user, an address, the name of a network, a serial number, a list of programs, a file that is not in the lists below.
 *
 * For setup/report.c; the updater's tests run it too (proxy/tests/report_tests.c). Included after report.h's helpers. No CRT. Whatever cannot be found out
 * is left out. */
#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)

struct rf_text { char *b; int cap, n; };
/* a line, or a part of one; what does not fit is left out whole */
static void rf_add(struct rf_text *o, const char *fmt, ...)
{
	char t[1100]; /* wvsprintfA writes 1024 at most */
	va_list ap;
	va_start(ap, fmt);
	int n = wvsprintfA(t, fmt, ap);
	va_end(ap);
	if (n <= 0 || o->n + n >= o->cap)
		return;
	copy(o->b + o->n, t, (DWORD)n + 1);
	o->n += n;
}
static void *rf_fn(const WCHAR *dll, const char *name)
{
	HMODULE m = LoadLibraryExW(dll, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32); /* stays loaded */
	return m ? (void *)GetProcAddress(m, name) : 0;
}

/* ---------------------------------------------------------------- the PC */
/* a text from the registry, as UTF-8; 0 = there is none */
static int rf_reg(HKEY root, const WCHAR *key, const WCHAR *name, char *o, int cap)
{
	static LSTATUS(WINAPI *get)(HKEY, LPCWSTR, LPCWSTR, DWORD, LPDWORD, PVOID, LPDWORD);
	WCHAR v[300];
	DWORD n = sizeof v - sizeof(WCHAR);
	o[0] = 0;
	if (!get && !(get = (LSTATUS(WINAPI *)(HKEY, LPCWSTR, LPCWSTR, DWORD, LPDWORD, PVOID, LPDWORD))rf_fn(L"advapi32.dll", "RegGetValueW")))
		return 0;
	if (get(root, key, name, RRF_RT_REG_SZ, NULL, v, &n) != ERROR_SUCCESS)
		return 0;
	v[299] = 0;
	if (WideCharToMultiByte(CP_UTF8, 0, v, -1, o, cap, NULL, NULL) < 2) {
		o[0] = 0;
		return 0;
	}
	for (char *c = o; *c; c++) /* one line, whatever a driver's maker wrote */
		if ((unsigned char)*c < ' ')
			*c = ' ';
	return 1;
}
/* what the row of a network adapter holds (MIB_IFROW): only dwType and dwSpeed are looked at */
struct rf_ifrow { WCHAR name[256]; DWORD index, type, mtu, speed, rest[143]; };
static const char *rf_net_kind(DWORD type)
{
	return type == 6 ? "cable" : type == 71 ? "Wi-Fi" : type == 243 || type == 244 ? "mobile network" : "something else (a VPN, for example)";
}
static __attribute__((noinline)) void rf_network(struct rf_text *o) /* noinline here and below: a stack of more than 4 KB would need the CRT */
{
	DWORD(WINAPI *best)(DWORD, DWORD *) = (DWORD(WINAPI *)(DWORD, DWORD *))rf_fn(L"iphlpapi.dll", "GetBestInterface");
	DWORD(WINAPI *entry)(struct rf_ifrow *) = (DWORD(WINAPI *)(struct rf_ifrow *))rf_fn(L"iphlpapi.dll", "GetIfEntry");
	static struct rf_ifrow r;
	DWORD k = 0;
	zero(&r, sizeof r);
	if (!best || !entry || best(0x01010101u, &k) != NO_ERROR) { /* which way would a packet to the internet go? Windows looks it up, nothing is sent */
		rf_add(o, "network: none found\n");
		return;
	}
	r.index = k;
	if (entry(&r) == NO_ERROR)
		rf_add(o, "network: %s, %lu Mbit/s\n", rf_net_kind(r.type), r.speed == ~0u ? 4294 : r.speed / 1000000);
}
static __attribute__((noinline)) void rf_screens(struct rf_text *o)
{
	UINT(WINAPI *dpi)(void) = (UINT(WINAPI *)(void))rf_fn(L"user32.dll", "GetDpiForSystem");
	int n = 0;
	static DISPLAY_DEVICEW dd;
	for (DWORD k = 0; k < 16; k++) {
		static DEVMODEW d;
		zero(&dd, sizeof dd), zero(&d, sizeof d);
		dd.cb = sizeof dd, d.dmSize = sizeof d;
		if (!EnumDisplayDevicesW(NULL, k, &dd, 0))
			break;
		if ((dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && EnumDisplaySettingsW(dd.DeviceName, ENUM_CURRENT_SETTINGS, &d))
			rf_add(o, "screen %d: %lu x %lu, %lu Hz%s\n", ++n, d.dmPelsWidth, d.dmPelsHeight, d.dmDisplayFrequency, dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE ? ", the main one" : "");
	}
	if (dpi)
		rf_add(o, "text size in Windows: %u %%\n", dpi() * 100 / 96);
}
/* dir: the game's folder, ends in '\\' */
static void rf_pc(struct rf_text *o, const WCHAR *dir)
{
	static const WCHAR cpu[] = L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", nt[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
	LONG(WINAPI *version)(OSVERSIONINFOW *) = (LONG(WINAPI *)(OSVERSIONINFOW *))(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
	OSVERSIONINFOW v;
	char a[200], b[80], c[40];
	WCHAR w[MAX_PATH + 40];
	zero(&v, sizeof v);
	v.dwOSVersionInfoSize = sizeof v;
	if (version)
		version(&v);
	rf_reg(HKEY_LOCAL_MACHINE, nt, L"EditionID", a, sizeof a), rf_reg(HKEY_LOCAL_MACHINE, nt, L"DisplayVersion", b, sizeof b);
	rf_add(o, "windows: %lu %s %s, build %lu\n", v.dwMajorVersion == 10 && v.dwBuildNumber >= 22000 ? 11 : v.dwMajorVersion, a, b, v.dwBuildNumber);
	SYSTEM_INFO si;
	GetNativeSystemInfo(&si);
	rf_reg(HKEY_LOCAL_MACHINE, cpu, L"ProcessorNameString", a, sizeof a);
	for (int k = lstrlenA(a); k > 0 && a[k - 1] == ' '; k--) /* some makers fill the name up */
		a[k - 1] = 0;
	rf_add(o, "processor: %s, %lu threads\n", a[0] ? a : "?", si.dwNumberOfProcessors);
	MEMORYSTATUSEX m;
	m.dwLength = sizeof m;
	if (GlobalMemoryStatusEx(&m))
		rf_add(o, "memory: %lu MB, %lu MB free now\n", (DWORD)(m.ullTotalPhys >> 20), (DWORD)(m.ullAvailPhys >> 20));

	/* the graphics cards, all of them; which ones have a screen */
	static WCHAR lit[4][128];
	int lits = 0;
	static DISPLAY_DEVICEW dd;
	zero(&dd, sizeof dd);
	dd.cb = sizeof dd;
	for (DWORD k = 0; k < 16 && lits < 4 && EnumDisplayDevicesW(NULL, k, &dd, 0); k++)
		if (dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
			lstrcpynW(lit[lits++], dd.DeviceString, 128);
	for (int k = 0; k < 16; k++) {
		WCHAR key[120], n[200];
		wsprintfW(key, L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}\\%04d", k);
		if (!rf_reg(HKEY_LOCAL_MACHINE, key, L"DriverDesc", a, sizeof a))
			continue;
		rf_reg(HKEY_LOCAL_MACHINE, key, L"DriverVersion", b, sizeof b), rf_reg(HKEY_LOCAL_MACHINE, key, L"DriverDate", c, sizeof c);
		int on = 0;
		if (MultiByteToWideChar(CP_UTF8, 0, a, -1, n, 200))
			for (int i = 0; i < lits; i++)
				on |= !lstrcmpW(lit[i], n);
		rf_add(o, "graphics: %s, driver %s of %s%s\n", a, b, c, on ? ", has a screen" : "");
	}
	/* what Windows was told about the game: which card it takes (Settings > Display > Graphics), and its Compatibility page */
	static const WCHAR gpu[] = L"Software\\Microsoft\\DirectX\\UserGpuPreferences", compat[] = L"Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers";
	if (wjoin(w, MAX_PATH + 40, dir, L"riseofnations.exe", 0)) {
		if (rf_reg(HKEY_CURRENT_USER, gpu, w, a, sizeof a))
			rf_add(o, "graphics choice in Windows for the game: %s\n", a);
		if (rf_reg(HKEY_CURRENT_USER, compat, w, a, sizeof a) || rf_reg(HKEY_LOCAL_MACHINE, compat, w, a, sizeof a))
			rf_add(o, "compatibility settings in Windows for the game: %s\n", a);
	}
	rf_screens(o);
	ULARGE_INTEGER left;
	if (GetDiskFreeSpaceExW(dir, &left, NULL, NULL))
		rf_add(o, "free on the game's disk: %lu MB\n", (DWORD)(left.QuadPart >> 20));
	SYSTEM_POWER_STATUS p;
	if (GetSystemPowerStatus(&p)) {
		if (p.BatteryFlag & 128) /* also: 255 = unknown */
			rf_add(o, "power: %s\n", p.BatteryFlag == 255 ? "unknown" : "mains, no battery");
		else
			rf_add(o, "power: %s, battery %u %%%s\n", p.ACLineStatus == 1 ? "mains" : "battery", p.BatteryLifePercent, p.SystemStatusFlag == 1 ? ", battery saver on" : "");
	}
	rf_network(o);
}

/* ---------------------------------------------------------------- the files */
#define RF_HASH_MAX (32u << 20) /* a bigger file is listed without a checksum: the art packs have hundreds of MB */
/* the first 10 hex digits of a file's SHA-256 (12 or more could look like a player's id to the server, which would put a code in their place), and into
 * *fnv the running FNV-1a (gameswitch.c); 0 = it cannot be read */
static int rf_hash(const WCHAR *p, char o[11], unsigned *fnv)
{
	static const char hx[] = "0123456789abcdef";
	BCRYPT_ALG_HANDLE alg = 0;
	BCRYPT_HASH_HANDLE h = 0;
	unsigned char d[32], *b = HeapAlloc(GetProcessHeap(), 0, 65536);
	DWORD got = 0;
	int ok = 0;
	o[0] = 0;
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (b && f != INVALID_HANDLE_VALUE && !BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) && !BCryptCreateHash(alg, &h, NULL, 0, NULL, 0, 0)) {
		ok = 1;
		while (ok && (ok = ReadFile(f, b, 65536, &got, NULL)) && got) {
			ok = !BCryptHashData(h, b, got, 0);
			for (DWORD i = 0; fnv && i < got; i++)
				*fnv = (*fnv ^ b[i]) * 16777619u;
		}
		ok = ok && !BCryptFinishHash(h, d, 32, 0);
	}
	for (int k = 0; ok && k < 5; k++)
		o[2 * k] = hx[d[k] >> 4], o[2 * k + 1] = hx[d[k] & 15], o[2 * k + 2] = 0;
	if (h)
		BCryptDestroyHash(h);
	if (alg)
		BCryptCloseAlgorithmProvider(alg, 0);
	if (f != INVALID_HANDLE_VALUE)
		CloseHandle(f);
	if (b)
		HeapFree(GetProcessHeap(), 0, b);
	return ok;
}
/* one line: name, size, checksum, date. always: say so when it is not there. 1 = it is there and could be read */
static __attribute__((noinline)) int rf_file(struct rf_text *o, const WCHAR *dir, const char *name, int always, unsigned *fnv)
{
	WCHAR p[MAX_PATH], n[120];
	WIN32_FILE_ATTRIBUTE_DATA a;
	FILETIME l;
	SYSTEMTIME t;
	char h[11];
	widen(name, n, 120);
	if (!wjoin(p, MAX_PATH, dir, n, 0) || !GetFileAttributesExW(p, GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
		if (always)
			rf_add(o, "%s: not there\n", name);
		return 0;
	}
	int small = !a.nFileSizeHigh && a.nFileSizeLow <= RF_HASH_MAX, ok = small && rf_hash(p, h, fnv);
	zero(&t, sizeof t);
	FileTimeToLocalFileTime(&a.ftLastWriteTime, &l), FileTimeToSystemTime(&l, &t);
	rf_add(o, "%s: %lu bytes, %s, %04d-%02d-%02d\n", name, a.nFileSizeLow, ok ? h : small ? "cannot be read" : "big", t.wYear, t.wMonth, t.wDay);
	return ok;
}
/* the files of a folder, not of the folders in it */
static __attribute__((noinline)) void rf_folder(struct rf_text *o, const WCHAR *dir, const char *name)
{
	WCHAR p[MAX_PATH], n[60];
	WIN32_FIND_DATAW d;
	ULONGLONG bytes = 0;
	int files = 0;
	widen(name, n, 60);
	if (!wjoin(p, MAX_PATH, dir, n, L"\\*"))
		return;
	HANDLE f = FindFirstFileW(p, &d);
	if (f == INVALID_HANDLE_VALUE)
		return;
	do
		if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
			files++, bytes += (ULONGLONG)d.nFileSizeHigh << 32 | d.nFileSizeLow;
	while (FindNextFileW(f, &d));
	FindClose(f);
	rf_add(o, "%s: %d files, %lu KB\n", name, files, (DWORD)(bytes >> 10));
}
/* IRoN's program files (ronfix..., RoN-Fix..., IRoN...) and its packs (.irl, .iru, ...) in ronfix\, whatever a later version calls them */
static int rf_own(const WCHAR *n)
{
	int len = lstrlenW(n), dot = len;
	while (dot > 0 && n[dot - 1] != '.')
		dot--;
	if (len > 40 || dot < 2)
		return 0;
	for (int k = 0; k < len; k++)
		if (!((n[k] >= 'a' && n[k] <= 'z') || (n[k] >= 'A' && n[k] <= 'Z') || (n[k] >= '0' && n[k] <= '9') || n[k] == '.' || n[k] == '-' || n[k] == '_'))
			return 0;
	int i = lower_w(n[0]) == 'i';
	int name = lower_w(n[i]) == 'r' && lower_w(n[i + 1]) == 'o' && lower_w(n[i + 2]) == 'n';
	return (name && (!lstrcmpiW(n + dot, L"exe") || !lstrcmpiW(n + dot, L"dll"))) || (len - dot >= 3 && len - dot <= 4 && lower_w(n[dot]) == 'i' && lower_w(n[dot + 1]) == 'r');
}
/* mods\mod-status.txt, a table: a number, the mod's name in quotation marks, priority, Yes or No (is it on?), Yes or No (is it from this PC?), two times, the
 * maker's Steam number, the Workshop's number. The game fills the columns up but does not cut them, so a long name moves the rest: the row is read from
 * the name's end on, by its words. How many are on; of those the Workshop's number, which everybody can look up; never the name or its maker */
static __attribute__((noinline)) void rf_mods(struct rf_text *o, const WCHAR *dir)
{
	WCHAR p[MAX_PATH];
	DWORD n = 0, size;
	char *t = wjoin(p, MAX_PATH, dir, L"mods\\mod-status.txt", 0) ? rp_read(p, 256 * 1024, &n, &size) : 0;
	const WCHAR *w = (const WCHAR *)t;
	int all = 0, on = 0, odd = 0;
	if (!t)
		return;
	if (n < 4 || (t[1] && w[0] != 0xfeff)) { /* it is UTF-16, with or without a mark at its beginning */
		rf_add(o, "mods: the game's list of them cannot be read\n");
		rp_drop(t);
		return;
	}
	int len = (int)(n / 2);
	char ids[200];
	struct rf_text l = { ids, sizeof ids, 0 };
	ids[0] = 0;
	for (int i = w[0] == 0xfeff, e; i < len; i = e + 1) {
		for (e = i; e < len && w[e] != '\n'; e++) {}
		while (i < e && w[i] <= ' ')
			i++;
		if (i == e || w[i] < '0' || w[i] > '9') /* an empty line, or the names of the columns */
			continue;
		int q = e, words = 0, yes = 0, k = 0;
		char id[13];
		while (q > i && w[q - 1] != '"')
			q--;
		for (int x = q; q > i && x < e;) {
			while (x < e && w[x] <= ' ')
				x++;
			if (x == e)
				break;
			words++;
			if (words == 2)
				yes = lower_w(w[x]) == 'y';
			for (k = 0; x < e && w[x] > ' '; x++)
				if (k >= 0)
					k = k < 12 && w[x] >= '0' && w[x] <= '9' ? (id[k] = (char)w[x], k + 1) : -1; /* 17 digits are a player's Steam number, never the Workshop's */
		}
		if (words < 2) {
			odd++;
			continue;
		}
		all++;
		if (!yes)
			continue;
		on++;
		id[words == 7 && k > 0 ? k : 0] = 0;
		rf_add(&l, " %s", words == 7 && k > 3 ? id : "(not from the Workshop)");
	}
	rp_drop(t);
	rf_add(o, "mods: %d in the game's list, %d on%s%s\n", all, on, on ? ":" : "", ids);
	if (odd)
		rf_add(o, "mods: %d lines of the list could not be read\n", odd);
}
#define RF_RULES 0xb05193f9u /* gameswitch.c, GS_RULES_DATA: the six files as the game has them */
static void rf_files(struct rf_text *o, const WCHAR *dir)
{
	static const char *const own[] = { "ronfix-core.dll", "ronfix-update.dll", "CrossplayNetLib.dll", "CrossplayNetLib_orig.dll" };
	static const char *const game[] = { "riseofnations.exe", "patriots.exe", "CrossplayProxy.dll", "PartyWin.dll", "PlayFabMultiplayerWin.dll", "steam_api.dll", "d3dgl.dll", "dssl.dll", "xasl.dll" };
	/* other people's graphics and sound add-ons stand in for one of these in the game's folder; the game itself has none of them there */
	static const char *const addon[] = { "dxgi.dll", "d3d9.dll", "d3d10.dll", "d3d10core.dll", "d3d11.dll", "opengl32.dll", "dinput8.dll", "dsound.dll", "winmm.dll", "version.dll", "xinput1_3.dll", "ReShade.ini" };
	static const char *const rules[] = { "Data\\balance.xml", "Data\\unitrules.xml", "Data\\buildingrules.xml", "Data\\craftrules.xml", "Data\\resourcerules.xml", "Data\\rules.xml" }; /* in this order: gs_rfiles */
	static const char *const more[] = { "Data\\building_graphics.xml", "Data\\unit_graphics.xml", "Data\\typenames.xml", "Data\\interface.xml", "Data\\help.xml", "Data\\setupwin.xml", "Data\\topmenu.xml", "Data\\soundtypes.xml" };
	static const char *const folders[] = { "ronfix\\hires", "ronfix\\fonts", "ronfix\\taunts", "ronfix\\maps", "ronfix\\sounds", "ronfix\\pending", "ronfix\\gameplay1", "ronfix\\land", "ronfix\\units", "ronfix\\buildings", "ronfix\\interface", "ronfix\\ui", "ronfix\\skins" };
	WCHAR p[MAX_PATH];
	DWORD n = 0, size;
	rf_add(o, "name: size, checksum (SHA-256, its beginning), date\n");
	char *t = wjoin(p, MAX_PATH, dir, L"ronfix\\version.txt", 0) ? rp_read(p, 60, &n, &size) : 0;
	for (DWORD k = 0; k < n; k++)
		if ((unsigned char)t[k] < ' ')
			t[k] = k + 1 < n ? ' ' : 0;
	rf_add(o, "ronfix\\version.txt: %s\n", t ? t : "not there");
	rp_drop(t);
	for (unsigned k = 0; k < sizeof own / sizeof *own; k++)
		rf_file(o, dir, own[k], 1, 0);
	if (wjoin(p, MAX_PATH, dir, L"ronfix\\*", 0)) {
		WIN32_FIND_DATAW d;
		HANDLE f = FindFirstFileW(p, &d);
		int seen = 0;
		if (f != INVALID_HANDLE_VALUE) {
			do
				if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && seen < 24 && rf_own(d.cFileName)) {
					char m[60];
					copy(m, "ronfix\\", 8);
					WideCharToMultiByte(CP_UTF8, 0, d.cFileName, -1, m + 7, sizeof m - 7, NULL, NULL);
					rf_file(o, dir, m, 0, 0);
					seen++;
				}
			while (FindNextFileW(f, &d));
			FindClose(f);
		}
	}
	for (unsigned k = 0; k < sizeof folders / sizeof *folders; k++)
		rf_folder(o, dir, folders[k]);
	for (unsigned k = 0; k < sizeof game / sizeof *game; k++)
		rf_file(o, dir, game[k], k < 2, 0);
	unsigned h = 2166136261u;
	int ok = 1;
	for (unsigned k = 0; k < sizeof rules / sizeof *rules; k++)
		ok &= rf_file(o, dir, rules[k], 1, &h);
	rf_add(o, ok ? "the six files above, from which a match is calculated: %s (%08x)\n" : "the six files above, from which a match is calculated: not all could be read\n", h == RF_RULES ? "the game's own" : "CHANGED", h);
	for (unsigned k = 0; k < sizeof more / sizeof *more; k++)
		rf_file(o, dir, more[k], 0, 0);
	for (unsigned k = 0; k < sizeof addon / sizeof *addon; k++) {
		int was = o->n;
		rf_file(o, dir, addon[k], 0, 0);
		if (o->n > was)
			o->n--, rf_add(o, ", not the game's: an add-on\n");
	}
	rf_mods(o, dir);
}

/* ---------------------------------------------------------------- the game's own options */
static void rf_game(struct rf_text *o, const WCHAR *file)
{
	static const WCHAR *const key[] = { L"Fullscreen", L"Windowed Width", L"Windowed Height", L"VSync", L"Anti-Aliasing", L"IgnoreMinimizeOnTabOut", L"ForceHardwareCursor", L"ForceGDICursor",
		                                L"ForceBWCursor", L"ForceStaticCursor", L"Sound Enabled", L"EnableGraphicsToggles", L"RebuildBalance", L"EnableMinimap", L"RenderMinimap", L"SkipIntroMovies" };
	for (unsigned k = 0; k < sizeof key / sizeof *key; k++) {
		WCHAR v[12];
		char a[40], b[16];
		int n = (int)GetPrivateProfileStringW(L"RISE OF NATIONS", key[k], L"", v, 12, file), i = 0;
		while (i < n && ((v[i] >= '0' && v[i] <= '9') || (!i && n > 1 && v[i] == '-')))
			i++;
		if (n && i == n)
			rf_add(o, "%s=%s\n", narrow(key[k], a, sizeof a), narrow(v, b, sizeof b));
	}
}
static __attribute__((unused)) int rf_game_file(WCHAR p[MAX_PATH])
{
	WCHAR w[MAX_PATH];
	DWORD n = GetEnvironmentVariableW(L"APPDATA", w, MAX_PATH);
	return n && n < MAX_PATH && wjoin(p, MAX_PATH, w, L"\\Microsoft Games\\Rise of Nations\\rise2.ini", 0);
}
#pragma clang attribute pop
