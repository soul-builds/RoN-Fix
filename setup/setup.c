/* RoN-Fix setup: one file, double-click, Install (setup v1, 2026-11-26).
 *
 * Naming: players read "IRoN" (the name since 1.0 = release 16; "RoN-Fix" up to 0.15). Everything on disk keeps its name:
 * ronfix.ini, ronfix-*.dll, the ronfix folder and this app's installed copy, ronfix\RoN-Fix.exe. Only the Start menu
 * entry is renamed (shortcut_in). Texts that name a release up to 0.15 still call it RoN-Fix.
 *
 * Carries every RoN-Fix file as a resource (setup.rc). Finds the game through Steam, checks that the game files
 * are the builds RoN-Fix was written for, keeps the originals (CrossplayNetLib_orig.dll, dssl_orig.dll) and puts
 * RoN-Fix's files in. "Restore original game" puts the originals back. Copies itself to <game>\ronfix\RoN-Fix.exe
 * with a Start menu entry, so the restore button is always one click away, and the updater can keep this copy
 * current too. The same window lists the players banned from rooms this player hosts and unbans them (bans.c).
 *
 * Command line (used by the tests, and by the elevated copy when the game folder needs admin rights):
 *   IRoN-Setup.exe --install "<game folder>" [--no-updates] [--logs yes|no] [--no-shortcut] [--quiet]
 *                    [--result <file>]
 *   (--graphics <anything> is still accepted and ignored: 0.13 dropped better graphics, every install removes 0.12's)
 *   IRoN-Setup.exe --restore "<game folder>" [--quiet] [--result <file>]
 *   IRoN-Setup.exe --taunts "<game folder>" "<pack.zip>" / --taunt-pack "<game folder>" "<downloads>"   (taunts.c)
 * Exit code 0 = done, 1 = refused (message says why), 2 = needs admin rights, 3 = bad arguments. */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <bcrypt.h>
#include <imagehlp.h>
#include <shellapi.h>
#include <urlmon.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#if __has_include("version.h")
#include "version.h" /* written by tools/build-setup.ps1: RONFIX_RELEASE, RONFIX_NAME */
#endif
#ifndef RONFIX_RELEASE
#define RONFIX_RELEASE 0
#endif
#ifndef RONFIX_NAME
#define RONFIX_NAME L"dev"
#endif

/* builds RoN-Fix was written for (Steam build of 2024-06-20) */
#define EXE_STAMP 0x6674863fu
#define EXE_SIZE 0xbb4000u
#define NET_STAMP 0x667485bau
#define NET_SIZE 0x133000u
#define SND_STAMP 0x667485aeu
#define SND_SIZE 0x121000u

enum { R_LOADER = 101, R_CORE, R_UPDATE, R_INI = 105, R_FRONT, R_MATCH }; /* 104 was the dssl.dll stand-in, until 0.14 */
#define LAST_RONFIX_RELEASE 15 /* releases up to 0.15 were called RoN-Fix, later ones IRoN */

static WCHAR msg[2048]; /* result of the last action, shown to the player */
static int no_shortcut;  /* --no-shortcut (tests): no Start menu entry */
static HMODULE resmod;   /* where the embedded files are: NULL = this exe (a test DLL sets its own) */
static WCHAR selfpath[MAX_PATH]; /* this setup's file, copied to ronfix\RoN-Fix.exe */

static void say(const WCHAR *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	_vsnwprintf(msg, 2047, fmt, ap);
	msg[2047] = 0;
	va_end(ap);
}

static int path(WCHAR *out, const WCHAR *dir, const WCHAR *name)
{
	int n = _snwprintf(out, MAX_PATH, L"%ls\\%ls", dir, name);
	return n > 0 && n < MAX_PATH;
}

static int exists(const WCHAR *p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }

/* PE TimeDateStamp + SizeOfImage */
static int pe_build(const WCHAR *p, DWORD *stamp, DWORD *size)
{
	unsigned char h[1024];
	DWORD got = 0;
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	ReadFile(f, h, sizeof h, &got, NULL);
	CloseHandle(f);
	if (got < 0x40)
		return 0;
	DWORD e = *(DWORD *)(h + 0x3c);
	if (e + 24 + 60 > got)
		return 0;
	*stamp = *(DWORD *)(h + e + 8);
	*size = *(DWORD *)(h + e + 24 + 56);
	return 1;
}

static int is_build(const WCHAR *p, DWORD stamp, DWORD size)
{
	DWORD s, z;
	return pe_build(p, &s, &z) && s == stamp && z == size;
}

/* The game's processes, riseofnations.exe and patriots.exe. A game that hangs while quitting loses its window but
 * stays in the list; Task Manager's first page shows only programs with a window, so the player sees nothing
 * running (a friend's setup on 2026-12-01). So the setup tells the two apart: G_OPEN = a game with a visible window
 * that answers (the player closes it), G_STUCK = running with no visible window, or only windows that do not answer
 * (the window offers to end it), G_NONE = not running. */
enum { G_NONE = 0, G_OPEN = 1, G_STUCK = 2 };
static int game_pids(DWORD *pids, int cap)
{
	PROCESSENTRY32W e;
	int n = 0;
	HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snap == INVALID_HANDLE_VALUE)
		return 0;
	e.dwSize = sizeof e;
	for (BOOL ok = Process32FirstW(snap, &e); ok; ok = Process32NextW(snap, &e))
		if ((!_wcsicmp(e.szExeFile, L"riseofnations.exe") || !_wcsicmp(e.szExeFile, L"patriots.exe")) && n < cap)
			pids[n++] = e.th32ProcessID;
	CloseHandle(snap);
	return n;
}
struct game_windows {
	const DWORD *pids;
	int n, shown, hung;
};
static BOOL CALLBACK game_window(HWND w, LPARAM lp)
{
	struct game_windows *s = (struct game_windows *)lp;
	DWORD pid = 0;
	GetWindowThreadProcessId(w, &pid);
	for (int i = 0; i < s->n; i++)
		if (pid == s->pids[i] && IsWindowVisible(w)) {
			s->shown++;
			s->hung += IsHungAppWindow(w) != 0;
		}
	return TRUE;
}
static int game_classify(int procs, int shown, int hung)
{
	return !procs ? G_NONE : shown > hung ? G_OPEN : G_STUCK;
}
static int game_running(void)
{
	DWORD pids[16];
	struct game_windows s = { pids, game_pids(pids, 16), 0, 0 };
	if (s.n)
		EnumWindows(game_window, (LPARAM)&s);
	return game_classify(s.n, s.shown, s.hung);
}
/* ends every game process (only when the player said so); 1 = none is left */
static int game_end(void)
{
	DWORD pids[16];
	int n = game_pids(pids, 16);
	for (int i = 0; i < n; i++) {
		HANDLE h = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pids[i]);
		if (!h)
			continue;
		if (TerminateProcess(h, 1))
			WaitForSingleObject(h, 5000);
		CloseHandle(h);
	}
	return game_pids(pids, 16) == 0;
}
#define GAME_STUCK_TEXT L"Rise of Nations is still running in the background, without a window or not responding: it " \
	L"probably hung while closing. "
/* the refusal for an install or a restore (`what`: "Install" / "Restore"), for the command line and the elevated copy;
 * the window asks first and can end a stuck game itself */
static void say_game_running(int g, const WCHAR *what)
{
	if (g == G_STUCK)
		say(GAME_STUCK_TEXT L"End it in Task Manager (Ctrl+Shift+Esc, \"Details\" tab: riseofnations.exe, \"End task\") or "
		    L"restart Windows, then press %ls again.", what);
	else
		say(L"Rise of Nations is running. Close the game, then press %ls again.", what);
}

/* ------------------------------------------------------------------ finding the game */
static int find_game(WCHAR *out)
{
#ifdef TEST_GAME /* tools\menu\reporttest.py: a made-up game folder, never the player's own, and nobody's shortcuts */
	no_shortcut = 1;
	return GetEnvironmentVariableW(L"IRON_TEST_GAME", out, MAX_PATH) != 0;
#endif
	WCHAR steam[MAX_PATH], vdf[MAX_PATH], cand[MAX_PATH];
	DWORD sz = sizeof steam;
	const WCHAR *def = L"C:\\Program Files (x86)\\Steam";
	if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, NULL, steam, &sz) != ERROR_SUCCESS)
		lstrcpyW(steam, def);
	for (WCHAR *c = steam; *c; c++)
		if (*c == '/')
			*c = '\\';
	_snwprintf(cand, MAX_PATH, L"%ls\\steamapps\\common\\Rise of Nations", steam);
	cand[MAX_PATH - 1] = 0;
	if (path(vdf, cand, L"riseofnations.exe") && exists(vdf)) {
		lstrcpyW(out, cand);
		return 1;
	}
	/* other Steam libraries: "path"  "D:\\SteamLibrary" lines in libraryfolders.vdf */
	if (!path(vdf, steam, L"steamapps\\libraryfolders.vdf"))
		return 0;
	HANDLE f = CreateFileW(vdf, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	static char buf[65536];
	DWORD got = 0;
	ReadFile(f, buf, sizeof buf - 1, &got, NULL);
	CloseHandle(f);
	buf[got] = 0;
	for (char *p = buf; (p = strstr(p, "\"path\"")) != NULL;) {
		p += 6;
		char *q = strchr(p, '"');
		if (!q)
			break;
		char *e = strchr(q + 1, '"');
		if (!e)
			break;
		char lib[MAX_PATH];
		int n = 0;
		for (char *s = q + 1; s < e && n < MAX_PATH - 1; s++) {
			if (s[0] == '\\' && s[1] == '\\')
				s++;
			lib[n++] = *s;
		}
		lib[n] = 0;
		WCHAR wl[MAX_PATH];
		MultiByteToWideChar(CP_UTF8, 0, lib, -1, wl, MAX_PATH);
		_snwprintf(cand, MAX_PATH, L"%ls\\steamapps\\common\\Rise of Nations", wl);
		cand[MAX_PATH - 1] = 0;
		if (path(vdf, cand, L"riseofnations.exe") && exists(vdf)) {
			lstrcpyW(out, cand);
			return 1;
		}
		p = e + 1;
	}
	return 0;
}

/* ------------------------------------------------------------------ state */
enum state { S_NO_GAME, S_WRONG_BUILD, S_ORIGINAL, S_INSTALLED, S_OLD_RONFIX };

static int installed_release(const WCHAR *dir, WCHAR *name, int cap)
{
	WCHAR p[MAX_PATH];
	char b[64] = { 0 };
	DWORD got = 0;
	if (name)
		name[0] = 0;
	if (!path(p, dir, L"ronfix\\version.txt"))
		return 0;
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	ReadFile(f, b, sizeof b - 1, &got, NULL);
	CloseHandle(f);
	int v = atoi(b);
	char *sp = strchr(b, ' ');
	if (sp && name) {
		char *e = sp + 1;
		while (*e && *e != '\r' && *e != '\n')
			e++;
		*e = 0;
		MultiByteToWideChar(CP_UTF8, 0, sp + 1, -1, name, cap);
	}
	return v;
}

static enum state game_state(const WCHAR *dir)
{
	WCHAR p[MAX_PATH], o[MAX_PATH];
	if (!dir[0] || !path(p, dir, L"riseofnations.exe") || !exists(p))
		return S_NO_GAME;
	if (!is_build(p, EXE_STAMP, EXE_SIZE))
		return S_WRONG_BUILD;
	path(p, dir, L"CrossplayNetLib.dll");
	path(o, dir, L"CrossplayNetLib_orig.dll");
	if (is_build(p, NET_STAMP, NET_SIZE) || !exists(o))
		return S_ORIGINAL;
	path(p, dir, L"ronfix-core.dll");
	return exists(p) ? S_INSTALLED : S_OLD_RONFIX;
}

/* ------------------------------------------------------------------ files */
static int write_all(const WCHAR *p, const void *data, DWORD n)
{
	WCHAR tmp[MAX_PATH];
	DWORD w;
	if (_snwprintf(tmp, MAX_PATH, L"%ls.ronfix-new", p) <= 0)
		return 0;
	tmp[MAX_PATH - 1] = 0;
	HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	BOOL ok = WriteFile(f, data, n, &w, NULL) && w == n;
	CloseHandle(f);
	if (!ok || !MoveFileExW(tmp, p, MOVEFILE_REPLACE_EXISTING)) {
		DWORD e = GetLastError();
		DeleteFileW(tmp);
		SetLastError(e ? e : ERROR_WRITE_FAULT);
		return 0;
	}
	return 1;
}

static const void *res(int id, DWORD *n)
{
	HRSRC r = FindResourceW(resmod, MAKEINTRESOURCEW(id), (LPCWSTR)RT_RCDATA);
	HGLOBAL g = r ? LoadResource(resmod, r) : NULL;
	*n = r ? SizeofResource(resmod, r) : 0;
	return g ? LockResource(g) : NULL;
}

/* 1 when the file at p holds exactly these n bytes */
static int file_equals(const WCHAR *p, const void *data, DWORD n)
{
	unsigned char buf[65536];
	DWORD got, at = 0;
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	int same = GetFileSize(f, NULL) == n;
	while (same && at < n && ReadFile(f, buf, sizeof buf, &got, NULL) && got) {
		same = at + got <= n && !memcmp(buf, (const unsigned char *)data + at, got);
		at += got;
	}
	CloseHandle(f);
	return same && at == n;
}

/* A file that already holds exactly these bytes is not written again. Windows' Smart App Control keeps its verdict
 * on a DLL with the file: a rewritten copy of the very same DLL is judged afresh, and on 2026-11-27 that turned an
 * allowed dssl.dll into a blocked one (reverse/reshade-steam-overlay.md, "Side effect"). */
static int put_res(const WCHAR *dir, const WCHAR *name, int id)
{
	WCHAR p[MAX_PATH];
	DWORD n;
	const void *d = res(id, &n);
	if (!d || !n) {
		SetLastError(ERROR_RESOURCE_DATA_NOT_FOUND);
		return 0;
	}
	if (!path(p, dir, name))
		return 0;
	return file_equals(p, d, n) || write_all(p, d, n);
}

/* the same for copying a whole file (this setup as ronfix\RoN-Fix.exe) */
static int files_equal(const WCHAR *a, const WCHAR *b)
{
	HANDLE f = CreateFileW(a, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	DWORD n = GetFileSize(f, NULL), got = 0;
	void *d = n && n != INVALID_FILE_SIZE ? HeapAlloc(GetProcessHeap(), 0, n) : NULL;
	int ok = d && ReadFile(f, d, n, &got, NULL) && got == n;
	CloseHandle(f);
	int same = ok && file_equals(b, d, n);
	if (d)
		HeapFree(GetProcessHeap(), 0, d);
	return same;
}

/* 4 GB flag (IMAGE_FILE_LARGE_ADDRESS_AWARE) with a correct header checksum. The old checksum is kept in
 * ronfix\laa.txt so "Restore original game" can put the file back byte for byte. */
static int set_laa(const WCHAR *dir, const WCHAR *exe, int on)
{
	WCHAR p[MAX_PATH], rec[MAX_PATH];
	if (!path(p, dir, exe) || !exists(p))
		return 1;
	path(rec, dir, L"ronfix\\laa.txt");
	HANDLE f = CreateFileW(p, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	DWORD size = GetFileSize(f, NULL), got = 0;
	unsigned char *b = HeapAlloc(GetProcessHeap(), 0, size ? size : 1);
	int ok = b && ReadFile(f, b, size, &got, NULL) && got == size && size > 0x400;
	if (ok) {
		DWORD e = *(DWORD *)(b + 0x3c);
		WORD *ch = (WORD *)(b + e + 22);
		DWORD *sum = (DWORD *)(b + e + 24 + 64);
		WCHAR key[64], val[64];
		_snwprintf(key, 64, L"%ls", exe);
		if (on && !(*ch & IMAGE_FILE_LARGE_ADDRESS_AWARE)) {
			_snwprintf(val, 64, L"%08lx %08lx", *(DWORD *)(b + e + 8), *sum);
			WritePrivateProfileStringW(L"laa", key, val, rec);
			*ch |= IMAGE_FILE_LARGE_ADDRESS_AWARE;
			DWORD hs, cs;
			if (CheckSumMappedFile(b, size, &hs, &cs))
				*sum = cs;
		} else if (!on && (*ch & IMAGE_FILE_LARGE_ADDRESS_AWARE)) {
			DWORD stamp = 0, old = 0;
			GetPrivateProfileStringW(L"laa", key, L"", val, 64, rec);
			if (val[0] && swscanf(val, L"%lx %lx", &stamp, &old) == 2 && stamp == *(DWORD *)(b + e + 8)) {
				*ch &= ~IMAGE_FILE_LARGE_ADDRESS_AWARE; /* RoN-Fix set it: undo, old checksum back */
				*sum = old;
				WritePrivateProfileStringW(L"laa", key, NULL, rec);
			} else {
				HeapFree(GetProcessHeap(), 0, b);
				CloseHandle(f);
				return 1; /* was set before RoN-Fix (another 4GB patch): leave it */
			}
		} else {
			HeapFree(GetProcessHeap(), 0, b);
			CloseHandle(f);
			return 1;
		}
		DWORD w;
		ok = SetFilePointer(f, 0, NULL, FILE_BEGIN) == 0 && WriteFile(f, b, size, &w, NULL) && w == size;
	}
	if (b)
		HeapFree(GetProcessHeap(), 0, b);
	CloseHandle(f);
	return ok;
}

/* adds the keys of the default ronfix.ini that the player's ini does not have yet, keeps everything else */
static void merge_ini(const WCHAR *ini)
{
	DWORD n;
	const char *d = res(R_INI, &n);
	char line[512], sec[64] = "";
	for (DWORD i = 0; d && i < n;) {
		int k = 0;
		while (i < n && d[i] != '\n' && k < 511)
			line[k++] = d[i++];
		i++;
		line[k] = 0;
		while (k && (line[k - 1] == '\r' || line[k - 1] == ' '))
			line[--k] = 0;
		if (line[0] == '[') {
			char *e = strchr(line, ']');
			if (e && e - line < 63) {
				*e = 0;
				lstrcpyA(sec, line + 1);
			}
		} else if (line[0] && line[0] != ';' && sec[0]) {
			char *eq = strchr(line, '=');
			if (!eq)
				continue;
			*eq = 0;
			WCHAR ws[64], wk[128], wv[256], cur[16];
			MultiByteToWideChar(CP_UTF8, 0, sec, -1, ws, 64);
			MultiByteToWideChar(CP_UTF8, 0, line, -1, wk, 128);
			MultiByteToWideChar(CP_UTF8, 0, eq + 1, -1, wv, 256);
			GetPrivateProfileStringW(ws, wk, L"\x01", cur, 16, ini);
			if (cur[0] == 1)
				WritePrivateProfileStringW(ws, wk, wv, ini);
		}
	}
}

/* The Start menu entry "IRoN", in progs (the Start menu's Programs folder). Up to 0.15 the entry was "RoN-Fix", and
 * test builds of release 16 called it "Accord" (never released): an entry under an old name is renamed (or deleted, if the
 * new one is there already), so there is never a second entry. */
static const WCHAR *const old_links[] = { L"RoN-Fix.lnk", L"Accord.lnk" };
static void shortcut_in(const WCHAR *progs, const WCHAR *target)
{
	WCHAR lnk[MAX_PATH], old[MAX_PATH];
	IShellLinkW *sl = NULL;
	IPersistFile *pf = NULL;
	if (!path(lnk, progs, L"IRoN.lnk"))
		return;
	for (int k = 0; k < 2; k++)
		if (path(old, progs, old_links[k]) && exists(old) && (exists(lnk) || !MoveFileExW(old, lnk, 0)))
			DeleteFileW(old);
	if (SUCCEEDED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&sl))) {
		IShellLinkW_SetPath(sl, target);
		/* the icon named explicitly: Windows keeps an icon it cached for the app's path (the blank one of 0.15's app)
		 * even after the file changed; an entry that names its icon is drawn afresh (seen 2026-11-29 on 1.0) */
		IShellLinkW_SetIconLocation(sl, target, 0);
		IShellLinkW_SetDescription(sl, L"IRoN: install, update or restore the original Rise of Nations");
		if (SUCCEEDED(IShellLinkW_QueryInterface(sl, &IID_IPersistFile, (void **)&pf))) {
			IPersistFile_Save(pf, lnk, TRUE);
			IPersistFile_Release(pf);
		}
		IShellLinkW_Release(sl);
	}
	/* and Explorer is told that both changed, so the Start menu shows the new icon now */
	SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, target, NULL);
	SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, lnk, NULL);
}

/* When the installed app (ronfix\RoN-Fix.exe) starts: an update from 0.15 or older replaced the app's file but left
 * the Start menu entry under its old name, so it is renamed now. A setup that was only downloaded and opened leaves
 * the entry alone until Install is pressed: the entry may still lead to an older app. */
static void shortcut_rename_in(const WCHAR *progs, const WCHAR *self)
{
	static const WCHAR tail[] = L"\\ronfix\\RoN-Fix.exe";
	WCHAR old[MAX_PATH];
	int n = lstrlenW(self), t = lstrlenW(tail);
	if (n <= t || _wcsicmp(self + n - t, tail))
		return;
	for (int k = 0; k < 2; k++)
		if (path(old, progs, old_links[k]) && exists(old)) {
			shortcut_in(progs, self);
			return;
		}
}

/* app_start 0: after an install, the entry is written; 1: the window opens, an entry under the old name is renamed */
static void shortcut(const WCHAR *target, int app_start)
{
	PWSTR progs = NULL;
	if (FAILED(SHGetKnownFolderPath(&FOLDERID_Programs, 0, NULL, &progs)))
		return;
	if (app_start)
		shortcut_rename_in(progs, target);
	else
		shortcut_in(progs, target);
	CoTaskMemFree(progs);
}

/* ------------------------------------------------------------------ the two actions. 0 ok, 1 refused, 2 admin */
static int fail_io(const WCHAR *what)
{
	DWORD e = GetLastError();
	if (e == ERROR_ACCESS_DENIED)
		return 2;
	say(L"Could not %ls (Windows error %lu). Nothing else was changed.", what, e);
	return 1;
}

/* The privacy notice, shown before the player decides (PRIVACY.md has the full text). */
static const WCHAR logs_short[] =
	L"IRoN can send its own log files to its developer, to find and fix lag, disconnects and crashes.";
static const WCHAR logs_details[] =
	L"What is sent, at each game start: the new parts of IRoN's own logs (lobby joins and leaves, ready clicks, "
	L"match settings, match timing such as ping and lag per player, loading times, how smoothly the game runs and how much memory it has left, "
	L"problems IRoN caught, when and where the game hung or crashed, update results), "
	L"IRoN's version and a random install code.\n\n"
	L"Not sent: your files, saved games, chat, passwords, or anything outside IRoN's logs.\n\n"
	L"Player names of three letters or more and Steam/PlayFab IDs (yours and other players') are replaced with codes before anything is "
	L"stored; your Windows user name never leaves your PC. Only the IRoN developer sees the logs; they are "
	L"deleted after 180 days.\n\nYou can change this any time: open IRoN from the Start menu.";

static int consent_known(const WCHAR *dir)
{
	WCHAR p[MAX_PATH], v[8];
	if (!path(p, dir, L"ronfix.ini"))
		return 0;
	GetPrivateProfileStringW(L"upload", L"Consent", L"\x01", v, 8, p);
	return v[0] != 1;
}

static int consent_now(const WCHAR *dir)
{
	WCHAR p[MAX_PATH];
	return path(p, dir, L"ronfix.ini") && GetPrivateProfileIntW(L"upload", L"Consent", 0, p) == 1;
}

#include "graphics.c"
#include "../proxy/cbp_clean.h" /* the Community Balance Patch taken off the PC on every Install (user, 2026-12-20) */
#include "packs.c" /* the interface art pack: downloaded from soul-builds/IRoN-packs when the box is ticked */
#include "taunts.c" /* the Rise of Babel taunts: downloaded from soul-builds/IRoN-packs when the box is ticked */
#include "bans.c" /* the ban list: what the "Banned players" window shows and edits */
#include "../proxy/shortcuts.h" /* Steam's shortcuts to the game show IRoN's icon */
#include "report.c" /* "Report a problem": the window, and what goes into a report */

/* Windows' Smart App Control: 0 off, 1 on, 2 evaluation (watches only), -1 not reported (older Windows) */
static int sac_state(void)
{
	DWORD v = 0, n = sizeof v;
	if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\CI\\Policy", L"VerifiedAndReputablePolicyState",
	                 RRF_RT_REG_DWORD, NULL, &v, &n) != ERROR_SUCCESS)
		return -1;
	return (int)v;
}

static const WCHAR sac_text[] = L"Smart App Control is a Windows protection that blocks programs Microsoft does not know yet. It has no "
	L"exceptions for single programs. IRoN is not code-signed yet, so Windows may refuse a new IRoN version on "
	L"this PC. When it does, IRoN steps aside: the game runs as normal without the fixes, and IRoN tries that "
	L"version again a week later.\n\n"
	L"You can:\n"
	L"\x2022  Wait. IRoN has applied for free code signing, and Windows allows signed programs.\n"
	L"\x2022  Switch Smart App Control off yourself: Windows Security > App & browser control > Smart App Control "
	L"settings. That turns the protection off for every program, not only IRoN (Microsoft Defender keeps running). "
	L"With Windows 11's April 2026 update or later you can switch it back on there; on older versions only by "
	L"reinstalling Windows.\n\n"
	L"IRoN never changes this setting itself.";

#ifdef SETUP_TEST
static int test_refuse_loader;
#endif
/* Would Windows load this DLL? Mapped as an image without running any of it, as the updater does (update.c). */
static int image_refused(const WCHAR *p)
{
#ifdef SETUP_TEST
	if (test_refuse_loader)
		return 1;
#endif
	DWORD old = 0;
	BOOL set = SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &old);
	HMODULE m = LoadLibraryExW(p, NULL, DONT_RESOLVE_DLL_REFERENCES);
	DWORD e = GetLastError();
	if (set)
		SetThreadErrorMode(old, NULL);
	if (m) {
		FreeLibrary(m);
		return 0;
	}
	return e == 4551 /* ERROR_SYSTEM_INTEGRITY_POLICY_VIOLATION */ || e == ERROR_INVALID_IMAGE_HASH;
}

/* Until 0.14 the quit-crash fix was a stand-in dssl.dll with the game's own kept as dssl_orig.dll. Since 0.15 the
 * core fixes the game's own dssl.dll in memory: put the original back, the stand-in goes to ronfix\\previous. */
static int sound_restore(const WCHAR *dir)
{
	WCHAR p[MAX_PATH], o[MAX_PATH], keep[MAX_PATH];
	path(p, dir, L"dssl.dll");
	path(o, dir, L"dssl_orig.dll");
	if (!is_build(o, SND_STAMP, SND_SIZE))
		return 0; /* no original kept aside (or an unknown file): nothing to do */
	if (is_build(p, SND_STAMP, SND_SIZE)) {
		DeleteFileW(o); /* the original is in place already */
		return 0;
	}
	path(keep, dir, L"ronfix\\previous");
	CreateDirectoryW(keep, NULL);
	path(keep, dir, L"ronfix\\previous\\dssl-standin.dll");
	if (exists(p) && !MoveFileExW(p, keep, MOVEFILE_REPLACE_EXISTING))
		return 0;
	if (!MoveFileExW(o, p, MOVEFILE_REPLACE_EXISTING)) {
		MoveFileExW(keep, p, MOVEFILE_REPLACE_EXISTING);
		return 0;
	}
	return 1;
}

/* The notes that keep IRoN out of the game: starts that crashed (proxy/safestart.c), and a core that did not survive being loaded (loader.c).
 * They name the core file by its size and time, and an Install that finds the same bytes in place does not write it again. */
static void starts_forget(const WCHAR *dir)
{
	static const WCHAR *const notes[] = { L"ronfix\\starts.txt", L"ronfix\\core-skip.txt", L"ronfix\\core-loading.txt" };
	WCHAR p[MAX_PATH];
	for (int k = 0; k < 3; k++)
		if (path(p, dir, notes[k]))
			DeleteFileW(p);
}

/* logs: 1 send, 0 don't, -1 leave as it is */
static int do_install(const WCHAR *dir, int updates, int logs)
{
	WCHAR p[MAX_PATH], o[MAX_PATH], copy_to[MAX_PATH];
	int move_orig;

	int g = game_running();
	if (g) {
		say_game_running(g, L"Install");
		return 1;
	}
	switch (game_state(dir)) {
	case S_NO_GAME:
		say(L"There is no Rise of Nations in that folder. Use \"Change...\" to pick the folder that has riseofnations.exe.");
		return 1;
	case S_WRONG_BUILD:
		say(L"This Rise of Nations is a different version from the one IRoN %ls was made for, so nothing was "
		    L"changed. Steam may have updated the game: a new version of IRoN will follow.", RONFIX_NAME);
		return 1;
	default:
		break;
	}
	/* 1. the game's own CrossplayNetLib.dll must be there (as itself, or kept aside by RoN-Fix) before anything changes */
	path(p, dir, L"CrossplayNetLib.dll");
	path(o, dir, L"CrossplayNetLib_orig.dll");
	if (is_build(p, NET_STAMP, NET_SIZE))
		move_orig = 1; /* the game's own file: becomes _orig (also after Steam restored it) */
	else if (is_build(o, NET_STAMP, NET_SIZE))
		move_orig = 0; /* RoN-Fix is in already, original kept */
	else {
		say(L"CrossplayNetLib.dll is not the version IRoN was made for, so nothing was changed. In Steam: right-click "
		    L"Rise of Nations > Properties > Installed Files > Verify integrity of game files, then try again.");
		return 1;
	}
	path(p, dir, L"ronfix");
	if (!CreateDirectoryW(p, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
		return fail_io(L"create the ronfix folder");
	/* 1b. the loader is the one file the game cannot start without. Before it goes in, Windows is asked whether it
	 *     would load it (Smart App Control): written to ronfix\loader-check.dll and test-loaded, no code runs. */
	{
		DWORD n;
		const void *d = res(R_LOADER, &n);
		WCHAR chk[MAX_PATH];
		path(p, dir, L"CrossplayNetLib.dll");
		path(chk, dir, L"ronfix\\loader-check.dll");
		if (!d || !n)
			return fail_io(L"read IRoN's files from this setup");
		if (!file_equals(p, d, n)) {
			int refused = write_all(chk, d, n) && image_refused(chk);
			DeleteFileW(chk);
			if (refused) {
				say(L"Windows' Smart App Control refused IRoN's files on this PC, so nothing was installed: the game "
				    L"would not have started. Press the \"Smart App Control...\" button to see what you can do.");
				return 1;
			}
		}
	}
	/* 2. RoN-Fix's own new files first (harmless alone), then the loader: the original aside, the loader in, and the
	 *    original straight back if that fails, so the game is never left without a file it needs. The loader goes
	 *    last: it is the file that switches RoN-Fix on. */
	if (!put_res(dir, L"ronfix-core.dll", R_CORE) || !put_res(dir, L"ronfix-update.dll", R_UPDATE))
		return fail_io(L"copy IRoN's files into the game folder");
#ifdef RONFIX_LOOK /* the new look's two programs: the core loads them only when the player has turned it on */
	if (!put_res(dir, L"ronfix-front.dll", R_FRONT) || !put_res(dir, L"ronfix-match.dll", R_MATCH))
		return fail_io(L"copy IRoN's files into the game folder");
#endif
	path(p, dir, L"CrossplayNetLib.dll");
	path(o, dir, L"CrossplayNetLib_orig.dll");
	if (move_orig && !MoveFileExW(p, o, MOVEFILE_REPLACE_EXISTING))
		return fail_io(L"keep the original game file aside");
	if (!put_res(dir, L"CrossplayNetLib.dll", R_LOADER)) {
		DWORD e = GetLastError();
		if (move_orig)
			MoveFileExW(o, p, MOVEFILE_REPLACE_EXISTING);
		SetLastError(e);
		return fail_io(L"copy IRoN's files into the game folder");
	}
	/* the quit-crash fix needs no stand-in dssl.dll any more (since 0.15): the game's own goes back */
	sound_restore(dir);
	/* 3. settings */
	path(p, dir, L"ronfix.ini");
	if (!exists(p) && !put_res(dir, L"ronfix.ini", R_INI))
		return fail_io(L"write ronfix.ini");
	merge_ini(p);
	WritePrivateProfileStringW(L"update", L"Enabled", updates ? L"1" : L"0", p);
	WritePrivateProfileStringW(L"ronfix", L"Off", L"0", p);
	if (logs >= 0)
		WritePrivateProfileStringW(L"upload", L"Consent", logs ? L"1" : L"0", p);
	/* 4. the Community Balance Patch (CBP) is taken off this PC (the user, 2026-12-20: every IRoN installation removes
	 * it; proxy/cbp_clean.h has the rules): its files in the game folder, the game files it changed put back from its
	 * backups, its rows of the game's mod list off, its settings and profile icons, and the Workshop's copy. The core
	 * ends the Workshop subscription at the next game start. Before the 4 GB setting, which then also covers the
	 * game's own launcher when it came back from CBP's copy. */
	struct cbp_result cbp = { 0 };
	cbp_clean_game(dir, &cbp);
	cbp_clean_user(&cbp);
	cbp_clean_workshop(dir, &cbp);
	const WCHAR *cbp_note = cbp.left ? L"\n\nThe Community Balance Patch (CBP) was removed, but some game files it changed have no clean copy: "
	                                   L"in Steam, open the game's Properties, Installed Files, and let Steam verify the game's files."
	                      : (cbp.files || cbp.dirs || cbp.restored || cbp.modlist || cbp.profile)
	                          ? L"\n\nThe Community Balance Patch (CBP) was removed from this PC: IRoN removes it on every install, "
	                            L"and ends its Steam Workshop subscription at the next game start."
	                          : L"";
	/* 4b. memory: 4 GB */
	int laa = set_laa(dir, L"riseofnations.exe", 1) && set_laa(dir, L"patriots.exe", 1);
	/* 5. this setup as <game>\ronfix\RoN-Fix.exe + Start menu entry; the release number for the updater */
	if (!selfpath[0])
		GetModuleFileNameW(NULL, selfpath, MAX_PATH);
	path(copy_to, dir, L"ronfix\\RoN-Fix.exe");
	if (_wcsicmp(selfpath, copy_to) && !files_equal(selfpath, copy_to))
		CopyFileW(selfpath, copy_to, FALSE);
	if (!no_shortcut) {
		shortcut(copy_to, 0);
		sc_all(copy_to, 1); /* Steam's shortcuts to the game show IRoN's icon (proxy/shortcuts.h) */
		path(p, dir, L"ronfix.ini");
		if ((int)GetPrivateProfileIntW(L"shortcuts", L"Icon", 0, p) < SC_APPICON)
			sc_new_icon(); /* an older IRoN's icon was here: Windows would go on showing it */
		WritePrivateProfileStringW(L"shortcuts", L"Icon", SC_APPICON_TEXT, p); /* done: the updater leaves them alone */
	}
	path(p, dir, L"ronfix\\version.txt");
	char v[64];
	int vn = _snprintf(v, sizeof v, "%d %ls\r\n", RONFIX_RELEASE, RONFIX_NAME);
	if (!file_equals(p, v, (DWORD)vn))
		write_all(p, v, (DWORD)vn);
	starts_forget(dir); /* pressing Install switches IRoN on, whatever kept it out of the game before */
	/* 6. 0.12's better graphics (ReShade) is taken out: with the Steam overlay on it could stop the game at start */
	const WCHAR *gfx_note = graphics_remove(dir) ? L"\n\nBetter graphics (ReShade) from RoN-Fix 0.12 was removed: with Steam's "
	                                               L"overlay on it could stop the game from starting." : L"";
	say(L"IRoN %ls is installed. Start Rise of Nations from Steam as usual.%ls%ls%ls%ls", RONFIX_NAME,
	    updates ? L" New versions download by themselves while you play and are used from the next start." : L" Automatic updates are off: the main menu tells you when a new version is out, and IRoN installs it only when you say so.",
	    laa ? L"" : L"\n\n(The 4 GB memory setting could not be applied; everything else is in.)", gfx_note, cbp_note);
	return 0;
}

/* What IRoN's interface size left in the game folder (2026-12-03, user: Restore should remove it): the interface art
 * pack the player unzipped (ronfix\hires: index.txt, the sheets *.rgba.x, cursors\*.cur; its readme in the game
 * folder, 352 MB in all) and the core's copies of the Options layout and help (ronfix\*-ronfix.xml, and what the game
 * wrote in place of its own files). Only those names: anything else in those folders stays, and the folders with it. */
static void art_remove(const WCHAR *dir)
{
	static const WCHAR *const files[] = { L"ronfix\\optionswin-ronfix.xml", L"ronfix\\help-ronfix.xml",
		                              L"ronfix\\game-wrote-help.xml", L"ronfix\\game-wrote-string_lookup.xml",
		                              L"ronfix\\hires\\index.txt", L"IRoN-interface-art-README.txt",
		                              L"ronfix\\topmenu-ronfix.xml", L"ronfix\\restart.txt" };
	static const WCHAR *const globs[] = { L"ronfix\\hires\\*.rgba.x", L"ronfix\\hires\\cursors\\*.cur" };
	WCHAR p[MAX_PATH];
	for (unsigned k = 0; k < sizeof files / sizeof files[0]; k++)
		if (path(p, dir, files[k]))
			DeleteFileW(p);
	for (unsigned k = 0; k < sizeof globs / sizeof globs[0]; k++) {
		WIN32_FIND_DATAW fd;
		HANDLE h;
		if (!path(p, dir, globs[k]) || (h = FindFirstFileW(p, &fd)) == INVALID_HANDLE_VALUE)
			continue;
		WCHAR *name = wcsrchr(p, L'\\') + 1;
		do {
			if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && name - p + wcslen(fd.cFileName) < MAX_PATH) {
				wcscpy(name, fd.cFileName);
				DeleteFileW(p);
			}
		} while (FindNextFileW(h, &fd));
		FindClose(h);
	}
	if (path(p, dir, L"ronfix\\hires\\cursors")) /* only if empty */
		RemoveDirectoryW(p);
	if (path(p, dir, L"ronfix\\hires"))
		RemoveDirectoryW(p);
}

/* the enhanced graphics' files, fetched by the game for a player who chose them (proxy/artpack.c) */
static void enhanced_remove(const WCHAR *dir)
{
	static const WCHAR *const f[] = { L"ronfix\\land.irl", L"ronfix\\land.irl.new", L"ronfix\\land.irl.part", L"ronfix\\build.irb",
	                                  L"ronfix\\build.irb.new", L"ronfix\\build.irb.part", L"ronfix\\units.iru", L"ronfix\\units.iru.new",
	                                  L"ronfix\\units.iru.part", L"ronfix\\menus.irf", L"ronfix\\battle.irf", L"ronfix\\menus.irf.part",
	                                  L"ronfix\\battle.irf.part", L"ronfix\\art.ini", L"ronfix-front.dll", L"ronfix-match.dll" };
	/* the new look's folders and what a download left behind */
	static const WCHAR *const d[] = { L"ronfix\\front", L"ronfix\\ui-sounds", L"ronfix\\match", L"ronfix\\pending" };
	WCHAR p[MAX_PATH], leaf[MAX_PATH];
	WIN32_FIND_DATAW fd;
	for (int k = 0; k < (int)(sizeof f / sizeof *f); k++)
		if (path(p, dir, f[k]))
			DeleteFileW(p);
	for (int k = 0; k < 4; k++) {
		_snwprintf(leaf, MAX_PATH - 1, k < 3 ? L"%ls\\*" : L"%ls\\art-*.part", d[k]);
		path(p, dir, leaf);
		HANDLE h = FindFirstFileW(p, &fd);
		if (h == INVALID_HANDLE_VALUE)
			continue;
		do {
			_snwprintf(leaf, MAX_PATH - 1, L"%ls\\%ls", d[k], fd.cFileName);
			leaf[MAX_PATH - 1] = 0;
			if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && path(p, dir, leaf))
				DeleteFileW(p);
		} while (FindNextFileW(h, &fd));
		FindClose(h);
		if (k < 3 && path(p, dir, d[k]))
			RemoveDirectoryW(p);
	}
}

static int do_restore(const WCHAR *dir)
{
	WCHAR p[MAX_PATH], o[MAX_PATH];
	static const WCHAR *const names[2] = { L"CrossplayNetLib", L"dssl" };
	int g = game_running();
	if (g) {
		say_game_running(g, L"Restore");
		return 1;
	}
	if (game_state(dir) == S_NO_GAME) {
		say(L"There is no Rise of Nations in that folder.");
		return 1;
	}
	graphics_remove(dir);
	if (!no_shortcut) { /* Steam's shortcuts get the icon back they had before IRoN */
		path(p, dir, L"ronfix\\RoN-Fix.exe");
		sc_all(p, 0);
	}
	for (int k = 0; k < 2; k++) {
		WCHAR n1[64], n2[64];
		_snwprintf(n1, 64, L"%ls.dll", names[k]);
		_snwprintf(n2, 64, L"%ls_orig.dll", names[k]);
		path(p, dir, n1);
		path(o, dir, n2);
		if (exists(o) && !MoveFileExW(o, p, MOVEFILE_REPLACE_EXISTING))
			return fail_io(L"put the original game file back");
	}
	path(p, dir, L"ronfix-core.dll");
	DeleteFileW(p);
	path(p, dir, L"ronfix-update.dll");
	DeleteFileW(p);
	path(p, dir, L"ronfix\\version.txt");
	DeleteFileW(p);
	starts_forget(dir);
	packs_remove_all(dir); /* the packs the setup installed (each one's own list of files) */
	tp_remove(dir);        /* the taunts (proxy/taunt_pack.h) */
	art_remove(dir);       /* and an art pack unzipped by hand */
	enhanced_remove(dir);  /* and the enhanced graphics */
	int laa = set_laa(dir, L"riseofnations.exe", 0) && set_laa(dir, L"patriots.exe", 0);
	path(p, dir, L"ronfix.ini");
	int pack = GetPrivateProfileIntW(L"gamefix", L"Version", 0, p);
	if (exists(p))
		WritePrivateProfileStringW(L"gamefix", L"Version", L"0", p);
	say(L"The original game is back: Rise of Nations runs exactly as Steam installed it.%ls%ls\n\nIRoN stays in the "
	    L"Start menu if you want it again.",
	    laa ? L"" : L"\n\n(The 4 GB memory setting could not be undone; Steam's \"Verify integrity of game files\" does it.)",
	    pack > 0 ? L"\n\nThe gameplay pack from the old zip version changed game data files: use Steam's \"Verify "
	               L"integrity of game files\" to put those back too."
	             : L"");
	return 0;
}

#ifndef SETUP_TEST /* tests/setup_tests.c builds the actions above into a DLL */
/* run the action, in an elevated copy of this exe if the folder needs admin rights */
static int run_action(HWND owner, int restore, const WCHAR *dir, int updates, int logs)
{
	int r = restore ? do_restore(dir) : do_install(dir, updates, logs);
	if (r != 2)
		return r;
	WCHAR self[MAX_PATH], args[2 * MAX_PATH + 128], res_file[MAX_PATH];
	GetModuleFileNameW(NULL, self, MAX_PATH);
	GetTempPathW(MAX_PATH - 40, res_file);
	lstrcatW(res_file, L"ronfix-setup-result.txt");
	DeleteFileW(res_file);
	_snwprintf(args, 2 * MAX_PATH + 127, L"%ls \"%ls\" --quiet%ls%ls --result \"%ls\"", restore ? L"--restore" : L"--install", dir,
	           updates ? L"" : L" --no-updates", logs < 0 ? L"" : logs ? L" --logs yes" : L" --logs no", res_file);
	args[2 * MAX_PATH + 127] = 0;
	SHELLEXECUTEINFOW se = { sizeof se };
	se.fMask = SEE_MASK_NOCLOSEPROCESS;
	se.hwnd = owner;
	se.lpVerb = L"runas";
	se.lpFile = self;
	se.lpParameters = args;
	se.nShow = SW_HIDE;
	if (!ShellExecuteExW(&se) || !se.hProcess) {
		say(L"Windows needs your permission to change the game folder, and it was not given. Nothing was changed.");
		return 1;
	}
	WaitForSingleObject(se.hProcess, INFINITE);
	DWORD code = 1;
	GetExitCodeProcess(se.hProcess, &code);
	CloseHandle(se.hProcess);
	HANDLE f = CreateFileW(res_file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f != INVALID_HANDLE_VALUE) {
		DWORD got = 0;
		ReadFile(f, msg, sizeof msg - sizeof(WCHAR), &got, NULL);
		msg[got / sizeof(WCHAR)] = 0;
		CloseHandle(f);
		DeleteFileW(res_file);
	}
	return (int)code;
}

/* ------------------------------------------------------------------ window */
enum { ID_CHANGE = 10, ID_INSTALL, ID_RESTORE, ID_CLOSE, ID_UPDATES, ID_STATUS, ID_DIR, ID_LOGS, ID_LOGS_INFO, ID_BANS, ID_BAN_LIST,
       ID_BAN_UNBAN, ID_SAC, ID_PACKS, ID_CHECK, ID_REPORT };
#define S_REPORT 34 /* so much lower ends the window with the line about problem reports */
static WCHAR gamedir[MAX_PATH];
static HWND h_dir, h_status, h_install, h_restore, h_updates, h_logs, h_bans_text, h_bans, h_sac, h_packs, h_check;

/* asks once, before the first install: 1 send, 0 don't, -1 the player closed the question (install cancelled) */
static int ask_logs(HWND w)
{
	TASKDIALOG_BUTTON b[2] = { { 100, L"Send logs\nHelps find and fix lag, disconnects and crashes" },
		                       { 101, L"Don't send" } };
	TASKDIALOGCONFIG c = { sizeof c };
	int pressed = 0;
	c.hwndParent = w;
	c.dwFlags = TDF_USE_COMMAND_LINKS | TDF_ALLOW_DIALOG_CANCELLATION | TDF_EXPAND_FOOTER_AREA;
	c.pszWindowTitle = L"IRoN";
	c.pszMainInstruction = L"Help fix Rise of Nations?";
	c.pszContent = logs_short;
	c.pszExpandedInformation = logs_details;
	c.pszExpandedControlText = L"Hide what is sent";
	c.pszCollapsedControlText = L"What is sent?";
	c.pButtons = b;
	c.cButtons = 2;
	c.nDefaultButton = 100;
	if (FAILED(TaskDialogIndirect(&c, &pressed, NULL, NULL)) || pressed == IDCANCEL)
		return -1;
	return pressed == 100;
}
static HFONT font, bold;
static int dpi = 96;

static int S(int v) { return MulDiv(v, dpi, 96); }

/* the main window's ban line: how many players are banned from rooms this player hosts */
static void bans_line(void)
{
	WCHAR t[160];
	int n = bans_read(gamedir);
	if (n < 0)
		lstrcpyW(t, L"Banned players: ronfix-bans.txt is too big for this window, edit it in Notepad.");
	else if (!n)
		lstrcpyW(t, L"Nobody is banned. When you host, Shift + Boot Player bans someone.");
	else
		_snwprintf(t, 160, L"Players banned from the rooms you host: %d", n);
	t[159] = 0;
	SetWindowTextW(h_bans_text, t);
	EnableWindow(h_bans, n > 0);
}

/* ------------------------------------------------------------------ "Check for updates"
 * The installed updater does it (ronfix-update.dll, ronfix_check: the same check the game makes at its start), on a thread of its own. */
struct checked { DWORD size; int before, now, feed; char name[32]; }; /* update.c, struct ronfix_checked */
#define WM_CHECKED (WM_APP + 1) /* wParam: ronfix_check's result, -1 = no updater, -2 = one from before 2.5.5 */
static struct checked check_got;
static int checking;
static WCHAR check_dir[MAX_PATH];

static DWORD WINAPI check_thread(void *w)
{
	WCHAR p[MAX_PATH];
	int r = -1;
	memset(&check_got, 0, sizeof check_got);
	check_got.size = sizeof check_got;
	if (path(p, check_dir, L"ronfix-update.dll")) {
		HMODULE m = LoadLibraryExW(p, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
		int(__cdecl *check)(const WCHAR *, struct checked *) = m ? (int(__cdecl *)(const WCHAR *, struct checked *))(void *)GetProcAddress(m, "ronfix_check") : NULL;
		WCHAR d[MAX_PATH];
		if (m)
			r = -2;
		if (check && path(d, check_dir, L""))
			r = check(d, &check_got);
		if (m)
			FreeLibrary(m); /* the next check, or an install, meets the new file */
	}
	PostMessageW((HWND)w, WM_CHECKED, (WPARAM)r, 0);
	return 0;
}
/* what came of it; 1 = good news */
static int check_words(int r, const struct checked *c, const WCHAR *installed, int game, WCHAR *t, int cap)
{
	if (r == 0 && c->now > c->before)
		_snwprintf(t, cap, L"IRoN %hs is installed.\n\n%ls", c->name, game ? L"The game still runs the old version: quit it and start it again."
		                                                                 : L"It is there the next time you start the game.");
	else if (r == 0 && c->feed < c->now)
		_snwprintf(t, cap, L"You have IRoN %ls, a test version. It is newer than the newest release, IRoN %hs.", installed, c->name);
	else if (r == 0)
		_snwprintf(t, cap, L"You have IRoN %ls, the newest version.", installed);
	else if (r == 1)
		_snwprintf(t, cap, L"You have IRoN %ls. IRoN could not reach its download page to see whether there is a newer version. Try again later.", installed);
	else if (r == 3)
		_snwprintf(t, cap, L"IRoN %hs is out, but it is made for another version of the game than yours. You keep IRoN %ls.", c->name, installed);
	else if (r == 6)
		_snwprintf(t, cap, L"IRoN %hs is out, but Windows does not let its files run on this PC. You keep IRoN %ls, and IRoN tries again in a few days.", c->name, installed);
	else if (c->feed)
		_snwprintf(t, cap, L"IRoN %hs is out, but it could not be installed. You keep IRoN %ls.\n\nGet IRoN-Setup.exe from IRoN's page, close the game and run it: "
		                   L"soul-builds.github.io/RoN-Fix", c->name, installed);
	else
		_snwprintf(t, cap, L"You have IRoN %ls, but its updater %ls.\n\nTo be sure, get the newest IRoN-Setup.exe from IRoN's page, close the game and run it: "
		                   L"soul-builds.github.io/RoN-Fix", installed,
		           r == -2 ? L"cannot be asked from here yet" : r == 2 ? L"was offered files that did not come from IRoN, so nothing was changed" : L"could not be started");
	t[cap - 1] = 0;
	return r == 0;
}

static void refresh(void)
{
	WCHAR t[512], name[32];
	SetWindowTextW(h_dir, gamedir[0] ? gamedir : L"(not found: press Change...)");
	enum state s = game_state(gamedir);
	int rel = installed_release(gamedir, name, 32);
	switch (s) {
	case S_NO_GAME:
		lstrcpyW(t, L"Rise of Nations was not found. Press \"Change...\" and pick the game's folder.");
		break;
	case S_WRONG_BUILD:
		_snwprintf(t, 512, L"This is a different version of Rise of Nations from the one IRoN %ls was made for.", RONFIX_NAME);
		break;
	case S_ORIGINAL:
		lstrcpyW(t, L"Status: original game, IRoN is not installed.");
		break;
	case S_INSTALLED:
		if (rel > RONFIX_RELEASE)
			_snwprintf(t, 512, L"Status: IRoN %ls is installed (newer than this setup, %ls).", name, RONFIX_NAME);
		else if (rel == RONFIX_RELEASE)
			_snwprintf(t, 512, L"Status: IRoN %ls is installed.", RONFIX_NAME);
		else
			_snwprintf(t, 512, L"Status: %ls %ls is installed; Install updates it to IRoN %ls.",
			           rel > LAST_RONFIX_RELEASE ? L"IRoN" : L"RoN-Fix", name[0] ? name : L"(older)", RONFIX_NAME);
		break;
	case S_OLD_RONFIX:
		_snwprintf(t, 512, L"Status: an older RoN-Fix (zip version) is installed; Install updates it to IRoN %ls.", RONFIX_NAME);
		break;
	}
	t[511] = 0;
	SetWindowTextW(h_status, t);
	EnableWindow(h_install, s != S_NO_GAME && s != S_WRONG_BUILD);
	EnableWindow(h_restore, s == S_INSTALLED || s == S_OLD_RONFIX);
	SendMessageW(h_logs, BM_SETCHECK, consent_now(gamedir) ? BST_CHECKED : BST_UNCHECKED, 0);
	if (s == S_INSTALLED) /* the box shows what is there; before the first install it keeps the player's choice */
		SendMessageW(h_packs, BM_SETCHECK, packs_any(gamedir) ? BST_CHECKED : BST_UNCHECKED, 0);
	SetWindowTextW(h_install, s == S_INSTALLED || s == S_OLD_RONFIX ? (rel >= RONFIX_RELEASE ? L"Reinstall" : L"Update") : L"Install");
	EnableWindow(h_check, s == S_INSTALLED && !checking);
	bans_line();
	ShowWindow(h_sac, sac_state() == 1 ? SW_SHOW : SW_HIDE);
}

static void pick_folder(HWND w)
{
	IFileOpenDialog *d = NULL;
	if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d)))
		return;
	FILEOPENDIALOGOPTIONS o;
	IFileOpenDialog_GetOptions(d, &o);
	IFileOpenDialog_SetOptions(d, o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
	IFileOpenDialog_SetTitle(d, L"Pick the Rise of Nations folder (the one with riseofnations.exe)");
	if (SUCCEEDED(IFileOpenDialog_Show(d, w))) {
		IShellItem *it;
		if (SUCCEEDED(IFileOpenDialog_GetResult(d, &it))) {
			PWSTR p;
			if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p))) {
				lstrcpynW(gamedir, p, MAX_PATH);
				CoTaskMemFree(p);
			}
			IShellItem_Release(it);
		}
	}
	IFileOpenDialog_Release(d);
	refresh();
}

static HWND ctl(HWND p, const WCHAR *cls, const WCHAR *text, DWORD style, int x, int y, int w, int h, int id, HFONT f)
{
	HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), p, (HMENU)(INT_PTR)id, NULL, NULL);
	SendMessageW(c, WM_SETFONT, (WPARAM)f, TRUE);
	return c;
}

/* ------------------------------------------------------------------ "Banned players" window */
static HWND h_ban_list, h_ban_unban, h_ban_info;

static void ban_col(int i, const WCHAR *title, int width)
{
	LVCOLUMNW c = { LVCF_TEXT | LVCF_WIDTH };
	c.pszText = (WCHAR *)title;
	c.cx = S(width);
	SendMessageW(h_ban_list, LVM_INSERTCOLUMNW, i, (LPARAM)&c);
}

static void ban_fill(void)
{
	int n = bans_read(gamedir);
	SendMessageW(h_ban_list, LVM_DELETEALLITEMS, 0, 0);
	for (int k = 0; k < nbans; k++) {
		WCHAR ids[64];
		LVITEMW it = { LVIF_TEXT | LVIF_PARAM };
		it.iItem = k;
		it.pszText = bans[k].name;
		it.lParam = k;
		int row = (int)SendMessageW(h_ban_list, LVM_INSERTITEMW, 0, (LPARAM)&it);
		LVITEMW sub = { 0 };
		sub.iSubItem = 1;
		sub.pszText = bans[k].date[0] ? bans[k].date : L"-";
		SendMessageW(h_ban_list, LVM_SETITEMTEXTW, row, (LPARAM)&sub);
		_snwprintf(ids, 64, L"%hs", bans[k].id[0]); /* the first id: two do not fit the column */
		ids[63] = 0;
		sub.iSubItem = 2;
		sub.pszText = ids;
		SendMessageW(h_ban_list, LVM_SETITEMTEXTW, row, (LPARAM)&sub);
	}
	SetWindowTextW(h_ban_info, n < 0 ? L"ronfix-bans.txt (in the game folder) is too big for this window: edit it in Notepad."
	                           : n == 0 ? L"Nobody is banned. When you host, hold Shift and press Boot Player to ban a player."
	                                    : L"These players are removed from every room you host. Select a player and press Unban "
	                                      L"to let them in again.");
	EnableWindow(h_ban_unban, FALSE);
}

static void ban_unban_selected(HWND d)
{
	static char ids[BAN_MAX * 4][24]; /* copied out: bans_unban reads the file again into bans[] */
	WCHAR q[200];
	int nids = 0, picked = 0, first = -1;
	for (int row = -1; (row = (int)SendMessageW(h_ban_list, LVM_GETNEXTITEM, row, LVNI_SELECTED)) >= 0;) {
		LVITEMW it = { LVIF_PARAM };
		it.iItem = row;
		SendMessageW(h_ban_list, LVM_GETITEMW, 0, (LPARAM)&it);
		int k = (int)it.lParam;
		if (k < 0 || k >= nbans)
			continue;
		if (first < 0)
			first = k;
		picked++;
		for (int i = 0; i < bans[k].nid; i++)
			lstrcpynA(ids[nids++], bans[k].id[i], 24);
	}
	if (!picked)
		return;
	if (picked == 1)
		_snwprintf(q, 200, L"Unban %ls? They can join the rooms you host again.", bans[first].name);
	else
		_snwprintf(q, 200, L"Unban these %d players? They can join the rooms you host again.", picked);
	q[199] = 0;
	if (MessageBoxW(d, q, L"IRoN", MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
		return;
	int r = bans_unban(gamedir, ids, nids);
	if (r)
		MessageBoxW(d, r == 1 ? L"ronfix-bans.txt (in the game folder) is too big for this window: edit it in Notepad."
		                      : L"Windows did not let IRoN change ronfix-bans.txt in the game folder. Nobody was unbanned.",
		            L"IRoN", MB_OK | MB_ICONWARNING);
	ban_fill();
}

static INT_PTR CALLBACK bans_dlgproc(HWND d, UINT m, WPARAM wp, LPARAM lp)
{
	switch (m) {
	case WM_INITDIALOG: {
		SetWindowTextW(d, L"IRoN: banned players");
		RECT r = { 0, 0, S(480), S(344) }, o;
		AdjustWindowRectEx(&r, (DWORD)GetWindowLongW(d, GWL_STYLE), FALSE, (DWORD)GetWindowLongW(d, GWL_EXSTYLE));
		GetWindowRect(GetParent(d), &o);
		int cw = r.right - r.left, ch = r.bottom - r.top;
		SetWindowPos(d, NULL, (o.left + o.right - cw) / 2, (o.top + o.bottom - ch) / 2, cw, ch, SWP_NOZORDER);
		h_ban_info = ctl(d, L"STATIC", L"", 0, 16, 14, 448, 36, 0, font);
		h_ban_list = ctl(d, WC_LISTVIEWW, L"", LVS_REPORT | LVS_SHOWSELALWAYS | WS_BORDER | WS_TABSTOP, 16, 54, 448, 190,
		                 ID_BAN_LIST, font);
		SendMessageW(h_ban_list, LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_FULLROWSELECT, LVS_EX_FULLROWSELECT);
		ban_col(0, L"Player", 190);
		ban_col(1, L"Banned on", 90);
		ban_col(2, L"ID", 144);
		h_ban_unban = ctl(d, L"BUTTON", L"Unban", BS_PUSHBUTTON | WS_TABSTOP, 16, 256, 120, 30, ID_BAN_UNBAN, font);
		ctl(d, L"BUTTON", L"Close", BS_PUSHBUTTON | WS_TABSTOP, 364, 256, 100, 30, IDCANCEL, font);
		ctl(d, L"STATIC", L"An unban works within a few seconds, also while the game is running. The player can then normally "
		                  L"join the room that is open now, too. The host's lobby has this list as well, next to the presets.",
		    0, 16, 296, 448, 40, 0, font);
		ban_fill();
		SetFocus(h_ban_list);
		return FALSE;
	}
	case WM_NOTIFY: {
		NMHDR *h = (NMHDR *)lp;
		if (h->idFrom == ID_BAN_LIST && h->code == LVN_ITEMCHANGED)
			EnableWindow(h_ban_unban, SendMessageW(h_ban_list, LVM_GETSELECTEDCOUNT, 0, 0) > 0);
		else if (h->idFrom == ID_BAN_LIST && h->code == LVN_KEYDOWN && ((NMLVKEYDOWN *)lp)->wVKey == VK_DELETE)
			ban_unban_selected(d);
		return FALSE;
	}
	case WM_COMMAND:
		if (LOWORD(wp) == ID_BAN_UNBAN)
			ban_unban_selected(d);
		else if (LOWORD(wp) == IDCANCEL)
			EndDialog(d, 0);
		return TRUE;
	case WM_CTLCOLORDLG:
		return (INT_PTR)GetSysColorBrush(COLOR_WINDOW);
	case WM_CTLCOLORSTATIC:
		SetBkMode((HDC)wp, TRANSPARENT);
		return (INT_PTR)GetSysColorBrush(COLOR_WINDOW);
	}
	return FALSE;
}

static void bans_window(HWND owner)
{
	/* an empty dialog template: the controls are made in WM_INITDIALOG like the main window's */
	static struct {
		DLGTEMPLATE t;
		WORD menu, cls, title;
	} __attribute__((aligned(4))) tpl;
	tpl.t.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
	tpl.t.cx = 300;
	tpl.t.cy = 200;
	DialogBoxIndirectParamW(GetModuleHandleW(NULL), &tpl.t, owner, bans_dlgproc, 0);
	bans_line();
}

/* a game stuck in the background: say so and offer to end it, instead of "close the game"; 1 = go on */
static int end_stuck_game(HWND w)
{
	if (game_running() != G_STUCK)
		return 1;
	if (MessageBoxW(w, GAME_STUCK_TEXT L"\n\nEnd it now? (If you are in the middle of a game, choose No and close it "
	                                   L"from the game.)", L"IRoN", MB_YESNO | MB_ICONQUESTION) != IDYES)
		return 0;
	if (!game_end()) {
		MessageBoxW(w, L"IRoN could not end it. Restart Windows, then try again.", L"IRoN", MB_OK | MB_ICONWARNING);
		return 0;
	}
	return 1;
}

static LRESULT CALLBACK wndproc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
	switch (m) {
	case WM_CREATE: {
		WCHAR title[64];
		_snwprintf(title, 64, L"IRoN %ls", RONFIX_NAME);
		ctl(w, L"STATIC", title, 0, 20, 16, 500, 26, 0, bold);
		ctl(w, L"STATIC", L"IRoN, the unofficial patch for Rise of Nations: Extended Edition (formerly RoN-Fix). It fixes "
		                  L"the freeze at start-up, crashes and frozen players. You can still play with people who don't "
		                  L"have it.",
		    0, 20, 46, 520, 36, 0, font);
		ctl(w, L"STATIC", L"Game folder:", 0, 20, 92, 90, 20, 0, font);
		h_dir = ctl(w, L"EDIT", L"", ES_READONLY | ES_AUTOHSCROLL | WS_BORDER, 20, 112, 420, 24, ID_DIR, font);
		ctl(w, L"BUTTON", L"Change...", BS_PUSHBUTTON | WS_TABSTOP, 450, 111, 90, 26, ID_CHANGE, font);
		h_status = ctl(w, L"STATIC", L"", 0, 20, 146, 380, 36, ID_STATUS, font);
		/* only when Smart App Control is on: it can refuse unsigned RoN-Fix files */
		h_sac = ctl(w, L"BUTTON", L"Smart App Control...", BS_PUSHBUTTON | WS_TABSTOP, 405, 146, 135, 26, ID_SAC, font);
		h_updates = ctl(w, L"BUTTON", L"Keep IRoN up to date (recommended; if off, it only tells you)", BS_AUTOCHECKBOX | WS_TABSTOP, 20, 186,
		                 380, 22, ID_UPDATES, font);
		SendMessageW(h_updates, BM_SETCHECK, BST_CHECKED, 0);
		h_check = ctl(w, L"BUTTON", L"Check for updates", BS_PUSHBUTTON | WS_TABSTOP, 405, 180, 135, 26, ID_CHECK, font);
		h_logs = ctl(w, L"BUTTON", L"Send IRoN's logs to help fix the game", BS_AUTOCHECKBOX | WS_TABSTOP, 20, 212, 400, 22,
		             ID_LOGS, font);
		ctl(w, L"BUTTON", L"What is sent?", BS_PUSHBUTTON | WS_TABSTOP, 430, 210, 110, 26, ID_LOGS_INFO, font);
		h_packs = ctl(w, L"BUTTON", L"Sharper interface art (a one-time download of about 350 MB)", BS_AUTOCHECKBOX | WS_TABSTOP, 20, 238,
		              520, 22, ID_PACKS, font);
		SendMessageW(h_packs, BM_SETCHECK, BST_CHECKED, 0);
		h_install = ctl(w, L"BUTTON", L"Install", BS_DEFPUSHBUTTON | WS_TABSTOP | WS_GROUP, 20, 278, 150, 32, ID_INSTALL, font);
		h_restore = ctl(w, L"BUTTON", L"Restore original game", BS_PUSHBUTTON | WS_TABSTOP, 180, 278, 180, 32, ID_RESTORE, font);
		ctl(w, L"BUTTON", L"Close", BS_PUSHBUTTON | WS_TABSTOP, 440, 278, 100, 32, ID_CLOSE, font);
		h_bans_text = ctl(w, L"STATIC", L"", 0, 20, 328, 410, 20, 0, font);
		h_bans = ctl(w, L"BUTTON", L"Unban...", BS_PUSHBUTTON | WS_TABSTOP, 440, 324, 100, 26, ID_BANS, font);
		int rep = report_there(gamedir) ? S_REPORT : 0; /* the line about problem reports, and room for it */
		ctl(w, L"STATIC", L"To play the original game just once: hold Shift while the game starts, or add -original to "
		                  L"its launch options in Steam.",
		    0, 20, 362 + rep, 520, 36, 0, font);
		if (rep) {
			ctl(w, L"STATIC", L"Lag, a crash, something odd in the game? Please tell us.", 0, 20, 362, 380, 20, 0, font);
			ctl(w, L"BUTTON", L"Report a problem...", BS_PUSHBUTTON | WS_TABSTOP, 405, 358, 135, 26, ID_REPORT, font);
		}
		refresh();
		return 0;
	}
	case WM_COMMAND:
		switch (LOWORD(wp)) {
		case ID_CHANGE:
			pick_folder(w);
			return 0;
		case ID_INSTALL:
		case ID_RESTORE: {
			int restore = LOWORD(wp) == ID_RESTORE;
			if (restore && MessageBoxW(w, L"Put the original game files back and switch IRoN off?", L"IRoN",
			                           MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
				return 0;
			int logs = -1;
			if (!restore) {
				/* the first install asks (and shows what is sent); after that the checkbox is the answer */
				logs = consent_known(gamedir) ? SendMessageW(h_logs, BM_GETCHECK, 0, 0) == BST_CHECKED : ask_logs(w);
				if (logs < 0)
					return 0;
			}
			if (!end_stuck_game(w))
				return 0;
			HCURSOR old = SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_WAIT));
			int want_packs = SendMessageW(h_packs, BM_GETCHECK, 0, 0) == BST_CHECKED;
			int was = installed_release(gamedir, NULL, 0);
			int r = run_action(w, restore, gamedir, SendMessageW(h_updates, BM_GETCHECK, 0, 0) == BST_CHECKED, logs);
			SetCursor(old);
			refresh();
			if (restore && r == 0 && report_asked(gamedir)) { /* it is done; the question changes nothing about that */
				lstrcpynW(msg + lstrlenW(msg), L"\n\nWould you tell us why you took it out? It takes a minute, and it helps us to make IRoN better.", 2048 - lstrlenW(msg));
				if (MessageBoxW(w, msg, L"IRoN", MB_YESNO | MB_ICONINFORMATION) == IDYES)
					report_window(w, gamedir, "restore", "", was);
				return 0;
			}
			MessageBoxW(w, msg, L"IRoN", MB_OK | (r == 0 ? MB_ICONINFORMATION : MB_ICONWARNING));
			if (!restore && r == 0) { /* then the interface art pack as its box says, and the taunts (every IRoN player has them) */
				packs_apply(w, gamedir, want_packs);
				taunts_apply(w, gamedir);
				refresh();
			}
			return 0;
		}
		case ID_LOGS_INFO: {
			static WCHAR t[2048];
			_snwprintf(t, 2047, L"%ls\n\n%ls\n\nFull text: PRIVACY.md at github.com/soul-builds/RoN-Fix", logs_short, logs_details);
			t[2047] = 0;
			MessageBoxW(w, t, L"IRoN: what is sent", MB_OK | MB_ICONINFORMATION);
			return 0;
		}
		case ID_CHECK: {
			HANDLE t;
			if (checking)
				return 0;
			lstrcpyW(check_dir, gamedir);
			t = CreateThread(NULL, 0, check_thread, w, 0, NULL);
			if (!t)
				return 0;
			CloseHandle(t);
			checking = 1;
			SetWindowTextW(h_check, L"Checking...");
			EnableWindow(h_check, FALSE);
			EnableWindow(h_install, FALSE); /* not both at once */
			EnableWindow(h_restore, FALSE);
			return 0;
		}
		case ID_BANS:
			bans_window(w);
			return 0;
		case ID_REPORT:
			report_window(w, gamedir, "app", "", 0);
			return 0;
		case ID_SAC:
			MessageBoxW(w, sac_text, L"IRoN: Windows' Smart App Control is on", MB_OK | MB_ICONINFORMATION);
			return 0;
		case ID_CLOSE:
			DestroyWindow(w);
			return 0;
		}
		break;
	case WM_CHECKED: {
		WCHAR t[600], name[32];
		checking = 0;
		SetWindowTextW(h_check, L"Check for updates");
		refresh();
		installed_release(check_dir, name, 32);
		int good = check_words((int)wp, &check_got, name, game_running() != G_NONE, t, 600);
		MessageBoxW(w, t, L"IRoN", MB_OK | (good ? MB_ICONINFORMATION : MB_ICONWARNING));
		return 0;
	}
	case WM_ACTIVATE: /* the game may have banned someone while this window was open */
		if (LOWORD(wp) != WA_INACTIVE && h_bans_text)
			bans_line();
		break;
	case WM_CTLCOLORSTATIC:
		if ((HWND)lp != h_dir) {
			SetBkMode((HDC)wp, TRANSPARENT);
			return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
		}
		break;
	case WM_DESTROY:
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(w, m, wp, lp);
}

static void write_result(const WCHAR *file)
{
	if (!file)
		return;
	HANDLE f = CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return;
	DWORD w;
	WriteFile(f, msg, (DWORD)(lstrlenW(msg) * sizeof(WCHAR)), &w, NULL);
	CloseHandle(f);
}

/* ------------------------------------------------------------------ "Restart now" in the game's menu
 * The game (proxy/versionmenu.c) writes its process number to ronfix\restart.txt, has Windows open this app and quits. The app waits until
 * it is gone, for Steam too, and has Steam start it again. An old order (the PC was switched off in between) counts for nothing. */
#ifndef RESTART_URL
#define RESTART_URL L"steam://rungameid/287450"
#endif
#define RESTART_KEY L"Software\\Valve\\Steam\\Apps\\287450"
/* the order next to this app: the process number, 0 = none. It is taken away. */
static DWORD restart_order(void)
{
	WCHAR p[MAX_PATH];
	char b[32] = { 0 };
	DWORD got = 0;
	FILETIME made, now;
	lstrcpynW(p, selfpath, MAX_PATH - 16);
	WCHAR *e = wcsrchr(p, '\\');
	if (!e)
		return 0;
	lstrcpyW(e + 1, L"restart.txt");
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	ReadFile(f, b, sizeof b - 1, &got, NULL);
	GetFileTime(f, NULL, NULL, &made);
	CloseHandle(f);
	DeleteFileW(p);
	GetSystemTimeAsFileTime(&now);
	ULONGLONG age = ((ULONGLONG)now.dwHighDateTime << 32 | now.dwLowDateTime) - ((ULONGLONG)made.dwHighDateTime << 32 | made.dwLowDateTime);
	return age < 120ull * 10000000 ? strtoul(b, NULL, 10) : 0;
}
static void restart_game(DWORD pid)
{
	HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid);
	DWORD r = h ? WaitForSingleObject(h, 60000) : WAIT_OBJECT_0;
	if (h)
		CloseHandle(h);
	if (r != WAIT_OBJECT_0) {
		MessageBoxW(NULL, L"Rise of Nations takes very long to close. When it is gone, start it again: the new IRoN is in place.", L"IRoN",
		            MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
		return;
	}
	for (int k = 0; k < 60; k++) { /* Steam refuses to start a game it takes for running */
		DWORD on = 0, sz = sizeof on;
		if (RegGetValueW(HKEY_CURRENT_USER, RESTART_KEY, L"Running", RRF_RT_REG_DWORD, NULL, &on, &sz) != ERROR_SUCCESS || !on)
			break;
		Sleep(250);
	}
	Sleep(500);
	if ((INT_PTR)ShellExecuteW(NULL, L"open", RESTART_URL, NULL, NULL, SW_SHOWNORMAL) <= 32)
		MessageBoxW(NULL, L"The new IRoN is in place. Start Rise of Nations again from Steam.", L"IRoN", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND);
}

/* the game this app was installed into; a setup elsewhere looks for it */
static void own_game(WCHAR *dir)
{
	WCHAR p[MAX_PATH], q[MAX_PATH];
	lstrcpynW(p, selfpath, MAX_PATH);
	for (int k = 0; k < 2; k++) {
		WCHAR *e = wcsrchr(p, '\\');
		if (e)
			*e = 0;
	}
	if (path(q, p, L"riseofnations.exe") && exists(q))
		lstrcpyW(dir, p);
	else
		find_game(dir);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show)
{
	int argc;
	(void)prev, (void)cmd;
	LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

	/* the packs, in the elevated copy packs_elevated() starts: --packs "<game>" "<downloads>" / --packs-off "<game>" */
	if (argc >= 3 && (!wcscmp(argv[1], L"--packs") || !wcscmp(argv[1], L"--packs-off"))) {
		int installed = 0, r;
		if (game_state(argv[2]) != S_INSTALLED)
			r = 42;
		else if (!wcscmp(argv[1], L"--packs-off"))
			packs_remove_all(argv[2]), r = 0;
		else
			r = argc >= 4 ? packs_install_from(argv[2], argv[3], &installed) : 3;
		return r;
	}
	/* the taunts: --taunt-pack "<game>" "<downloads>" (the hosted pack, in the elevated copy taunts.c starts),
	 * --taunts "<game>" "<pack.zip>" (a .zip given by hand: tests, a newer pack before it is hosted) */
	if (argc >= 4 && (!wcscmp(argv[1], L"--taunt-pack") || !wcscmp(argv[1], L"--taunts"))) {
		if (game_state(argv[2]) != S_INSTALLED)
			return 42;
		return !wcscmp(argv[1], L"--taunts") ? taunts_install(argv[2], argv[3], NULL) : taunts_from_download(argv[2], argv[3], NULL);
	}
	/* command line mode */
	if (argc >= 3 && (!wcscmp(argv[1], L"--install") || !wcscmp(argv[1], L"--restore"))) {
		int updates = 1, quiet = 0, logs = -1;
		const WCHAR *result = NULL;
		for (int i = 3; i < argc; i++) {
			if (!wcscmp(argv[i], L"--no-updates"))
				updates = 0;
			else if (!wcscmp(argv[i], L"--quiet"))
				quiet = 1;
			else if (!wcscmp(argv[i], L"--logs") && i + 1 < argc)
				logs = !wcscmp(argv[++i], L"yes");
			else if (!wcscmp(argv[i], L"--graphics") && i + 1 < argc)
				i++; /* 0.12's option: ignored, every install removes 0.12's better graphics */
			else if (!wcscmp(argv[i], L"--no-shortcut"))
				no_shortcut = 1;
			else if (!wcscmp(argv[i], L"--result") && i + 1 < argc)
				result = argv[++i];
			else
				return 3;
		}
		int r = !wcscmp(argv[1], L"--restore") ? do_restore(argv[2]) : do_install(argv[2], updates, logs);
		if (r == 2)
			say(L"Windows did not allow IRoN to change the game folder (access denied).");
		write_result(result);
		if (!quiet)
			MessageBoxW(NULL, msg, L"IRoN", MB_OK | (r == 0 ? MB_ICONINFORMATION : MB_ICONWARNING));
		return r;
	}

	GetModuleFileNameW(NULL, selfpath, MAX_PATH);
	DWORD again = argc == 1 ? restart_order() : 0;
	if (again) {
		restart_game(again);
		CoUninitialize();
		return 0;
	}
	char order[16] = "";
	int report = argc == 1 ? report_order(selfpath, order, sizeof order) : argc == 2 && !wcscmp(argv[1], L"--report");

	/* window */
	INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES };
	InitCommonControlsEx(&icc);
	HDC dc = GetDC(NULL);
	dpi = GetDeviceCaps(dc, LOGPIXELSY);
	ReleaseDC(NULL, dc);
	NONCLIENTMETRICSW ncm = { sizeof ncm };
	SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
	font = CreateFontIndirectW(&ncm.lfMessageFont);
	ncm.lfMessageFont.lfWeight = FW_BOLD;
	ncm.lfMessageFont.lfHeight = MulDiv(ncm.lfMessageFont.lfHeight, 3, 2);
	bold = CreateFontIndirectW(&ncm.lfMessageFont);
	if (report)
		own_game(gamedir);
	if (report && report_there(gamedir)) { /* only that window: the game asked for it */
#ifdef REPORT_MARK /* the menu test (tools\menu\restart_mark.h): no window on the desktop of whoever sits here */
		REPORT_MARK(order);
#else
		report_window(NULL, gamedir, !strcmp(order, "crash") ? "crash" : order[0] ? "menu" : "app", order, 0);
#endif
		CoUninitialize();
		return 0;
	}
	find_game(gamedir);
	shortcut(selfpath, 1); /* the installed app after an update from 0.15 or older: its Start menu entry gets the new name */

	WNDCLASSW wc = { 0 };
	wc.lpfnWndProc = wndproc;
	wc.hInstance = inst;
	wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
	wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
	wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
	wc.lpszClassName = L"RoNFixSetup";
	RegisterClassW(&wc);
	RECT r = { 0, 0, S(560), S(410 + (report_there(gamedir) ? S_REPORT : 0)) };
	DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
	AdjustWindowRect(&r, style, FALSE);
	WCHAR title[64];
	_snwprintf(title, 64, L"IRoN %ls setup", RONFIX_NAME);
	HWND w = CreateWindowW(L"RoNFixSetup", title, style, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
	                       NULL, NULL, inst, NULL);
	ShowWindow(w, show);
	MSG mm;
	while (GetMessageW(&mm, NULL, 0, 0) > 0)
		if (!IsDialogMessageW(w, &mm)) {
			TranslateMessage(&mm);
			DispatchMessageW(&mm);
		}
	CoUninitialize();
	return 0;
}
#endif /* SETUP_TEST */
