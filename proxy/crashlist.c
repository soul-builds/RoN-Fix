/* ------------------------------------------------------------------ the game's crashes, from Windows' own list (updater v7)
 * From 1.2 to 2.5 the core meant to log a crash itself, by a hook at 0xA38AE0 (MiniDumpFunction). Nothing in the game calls that function,
 * so no such line was ever written, although the logs and PRIVACY.md promised one (found 2026-12-24 by the code-health review: Windows
 * had 13 crashes of the user's game that IRoN's log knew nothing of). A better hook would still miss abort(), which asks no handler.
 *
 * Windows writes every crash down (event log "Application": Application Error 1000, Application Hang 1002), and an ordinary program may
 * read that. At the next start of the game the updater's thread asks for the game's own entries only and adds a line for each to
 * ronfix-update.log: when, which program file, the position in it, the kind of error, and the process number, which the core's start line in
 * ronfix-net.log has too. Nothing else is taken: no path, no name of the PC or its user, no memory. [crash] Lines=0 = off.
 *
 * Only what happened since IRoN's log began and in the last 14 days, never the same twice (update-state.ini [crash] Seen), five lines
 * at most. Anything unexpected = no line. Included by update.c. */
#include <winevt.h>

#define CL_LINES 5
#define CL_DAYS 14
#define CL_SECOND 10000000ull
#define CL_BUF 16384

struct cl_crash {
	ULONGLONG when; /* FILETIME, UTC */
	int hang;
	DWORD code, at, pid;
	char module[44];
};

/* a number from an entry: a number, or on older Windows its text, hexadecimal with or without 0x. 1 = ok */
static int cl_num(const EVT_VARIANT *v, DWORD *n)
{
	const WCHAR *s = v->StringVal;
	DWORD r = 0;
	int k = 0;
	switch (v->Type) {
	case EvtVarTypeInt32: case EvtVarTypeUInt32: case EvtVarTypeHexInt32:
		*n = v->UInt32Val;
		return 1;
	case EvtVarTypeUInt64: case EvtVarTypeHexInt64: /* a position in a 32-bit program fits */
		*n = (DWORD)v->UInt64Val;
		return !(v->UInt64Val >> 32);
	case EvtVarTypeString:
		if (!s)
			return 0;
		if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
			s += 2;
		while (*s == '0')
			s++, k = 1;
		for (int d = 0; *s; s++, k = 1, d++) {
			int c = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : -1;
			if (c < 0 || d >= 8)
				return 0;
			r = r << 4 | (DWORD)c;
		}
		*n = r;
		return k;
	}
	return 0;
}

#ifdef RONFIX_TEST
static const WCHAR *test_crash_home; /* the game folder whose crashes are asked for; the lines still go to the scratch folder */
#define CL_HOME (test_crash_home ? test_crash_home : gdir)
#else
#define CL_HOME gdir
#endif
/* is this the game in our own folder (or its Thrones and Patriots twin)? */
static int cl_ours(const EVT_VARIANT *v)
{
	static const WCHAR *const exe[] = { L"riseofnations.exe", L"patriots.exe" };
	WCHAR want[MAX_PATH + 24];
	if (v->Type != EvtVarTypeString || !v->StringVal)
		return 0;
	for (int k = 0; k < 2; k++)
		if (wjoin(want, MAX_PATH + 24, CL_HOME, exe[k], 0) && !lstrcmpiW(want, v->StringVal))
			return 1;
	return 0;
}

/* a program file's name: never a path, nothing that is not a plain letter */
static void cl_module(const EVT_VARIANT *v, char *o, int cap)
{
	const WCHAR *s = v->Type == EvtVarTypeString && v->StringVal ? v->StringVal : L"";
	int n = 0;
	for (const WCHAR *p = s; *p; p++)
		if (*p == '\\' || *p == '/' || *p == ':')
			s = p + 1;
	for (; *s && n + 1 < cap; s++) {
		WCHAR c = *s;
		o[n++] = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' ? (char)c : '_';
	}
	o[n] = 0;
	if (!n)
		lstrcpyA(o, "unknown");
}

/* an entry's own values, by position (older Windows gives them no names). 1 = a crash or hang of our game */
static int cl_read(DWORD id, const EVT_VARIANT *v, DWORD n, struct cl_crash *c)
{
	if (id == 1000 && n >= 11 && cl_ours(&v[10])) {
		c->hang = 0;
		cl_module(&v[3], c->module, sizeof c->module);
		return cl_num(&v[6], &c->code) && cl_num(&v[7], &c->at) && cl_num(&v[8], &c->pid);
	}
	if (id == 1002 && n >= 6 && cl_ours(&v[5])) {
		c->hang = 1, c->code = c->at = 0, c->module[0] = 0;
		return cl_num(&v[2], &c->pid);
	}
	return 0;
}

static void cl_line(const struct cl_crash *c, char *o)
{
	FILETIME f = { (DWORD)c->when, (DWORD)(c->when >> 32) };
	SYSTEMTIME u, t;
	char when[32] = "?";
	if (FileTimeToSystemTime(&f, &u) && SystemTimeToTzSpecificLocalTime(NULL, &u, &t))
		wsprintfA(when, "%04d-%02d-%02d %02d:%02d:%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
	if (c->hang)
		wsprintfA(o, "HANG %s: the game did not answer and was closed (pid %lu)", when, c->pid);
	else
		wsprintfA(o, "CRASH %s: %s+0x%lx, error %08lx (pid %lu)", when, c->module, c->at, c->code, c->pid);
}

/* from when on: after the last one noted, after IRoN's log began, at most two weeks back. A note from the future (the clock was wrong) counts
 * for nothing */
static ULONGLONG cl_from(ULONGLONG now, ULONGLONG seen, ULONGLONG log_began)
{
	ULONGLONG from = now - CL_DAYS * 86400ull * CL_SECOND;
	if (seen > from && seen <= now)
		from = seen;
	return log_began > from ? log_began : from;
}

static ULONGLONG cl_seen(const WCHAR *state, const ULONGLONG *set)
{
	WCHAR t[32];
	ULONGLONG r = 0;
	if (set) {
		wsprintfW(t, L"%08lx%08lx", (DWORD)(*set >> 32), (DWORD)*set);
		WritePrivateProfileStringW(L"crash", L"Seen", t, state);
	}
	GetPrivateProfileStringW(L"crash", L"Seen", L"", t, 32, state);
	for (const WCHAR *s = t; *s; s++) {
		int c = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 : -1;
		if (c < 0)
			return 0;
		r = r << 4 | (ULONGLONG)c;
	}
	return r;
}

/* the newest CL_LINES of what Windows has, oldest first; how many there were in all */
struct cl_list { struct cl_crash c[CL_LINES]; int all; };
static void cl_add(struct cl_list *l, const struct cl_crash *c)
{
	if (l->all >= CL_LINES)
		for (int k = 1; k < CL_LINES; k++)
			copy(&l->c[k - 1], &l->c[k], sizeof l->c[0]);
	copy(&l->c[l->all < CL_LINES ? l->all : CL_LINES - 1], c, sizeof *c);
	l->all++;
}

/* writes the lines; 0 = nothing new. The note comes first: where it cannot be kept, no line, or every start would repeat them */
static int cl_tell(const struct cl_list *l, const WCHAR *state)
{
	char t[160];
	int n = l->all < CL_LINES ? l->all : CL_LINES;
	if (!n)
		return 0;
	ULONGLONG last = l->c[n - 1].when;
	if (cl_seen(state, &last) != last)
		return 0;
	if (l->all > n)
		ulogf("the game crashed or hung %d times since the last look; the last %d:", l->all, n);
	for (int k = 0; k < n; k++) {
		cl_line(&l->c[k], t);
		ulogf("%s", t);
	}
	return n;
}

/* The game's entries in Windows' list after from (FILETIME, UTC) and up to now; pid = only that run of the game's, 0 = all. 0 = the list cannot be
 * asked. The app's problem report (report.h) asks it too. */
static int cl_query(ULONGLONG from, ULONGLONG now, DWORD pid, struct cl_list *list)
{
	static struct {
		EVT_HANDLE(WINAPI *Query)(EVT_HANDLE, LPCWSTR, LPCWSTR, DWORD);
		EVT_HANDLE(WINAPI *CreateRenderContext)(DWORD, LPCWSTR *, DWORD);
		BOOL(WINAPI *Next)(EVT_HANDLE, DWORD, EVT_HANDLE *, DWORD, DWORD, PDWORD);
		BOOL(WINAPI *Render)(EVT_HANDLE, EVT_HANDLE, DWORD, DWORD, PVOID, PDWORD, PDWORD);
		BOOL(WINAPI *Close)(EVT_HANDLE);
	} ev;
	static const char *const names[] = { "EvtQuery", "EvtCreateRenderContext", "EvtNext", "EvtRender", "EvtClose" };
	static const WCHAR ask[] = L"*[System[(EventID=1000 or EventID=1002) and Provider[@Name='Application Error' or @Name='Application Hang'] and "
	                           L"TimeCreated[timediff(@SystemTime) <= 1209600000]] and EventData[Data='riseofnations.exe' or Data='patriots.exe']]";
	zero(list, sizeof *list);
	HMODULE m = LoadLibraryExW(L"wevtapi.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (!m)
		return 0;
	for (int k = 0; k < 5; k++)
		if (!(((void **)&ev)[k] = (void *)GetProcAddress(m, names[k]))) {
			FreeLibrary(m);
			return 0;
		}
	EVT_VARIANT *b = HeapAlloc(GetProcessHeap(), 0, CL_BUF);
	EVT_HANDLE q = b ? ev.Query(NULL, L"Application", ask, EvtQueryChannelPath) : NULL;
	EVT_HANDLE sys = q ? ev.CreateRenderContext(0, NULL, EvtRenderContextSystem) : NULL, own = q ? ev.CreateRenderContext(0, NULL, EvtRenderContextUser) : NULL;
	EVT_HANDLE e;
	DWORD got, used, n;
	for (int guard = 0; sys && own && guard < 500 && ev.Next(q, 1, &e, 2000, 0, &got) && got; guard++) {
		struct cl_crash c;
		DWORD id = 0;
		zero(&c, sizeof c);
		if (ev.Render(sys, e, EvtRenderEventValues, CL_BUF, b, &used, &n) && n > EvtSystemTimeCreated && b[EvtSystemEventID].Type == EvtVarTypeUInt16 &&
		    b[EvtSystemTimeCreated].Type == EvtVarTypeFileTime) {
			id = b[EvtSystemEventID].UInt16Val;
			c.when = b[EvtSystemTimeCreated].FileTimeVal;
		}
		if (id && c.when > from && c.when <= now && ev.Render(own, e, EvtRenderEventValues, CL_BUF, b, &used, &n) && cl_read(id, b, n, &c) && (!pid || c.pid == pid))
			cl_add(list, &c);
		ev.Close(e);
	}
	int asked = sys && own;
	if (own)
		ev.Close(own);
	if (sys)
		ev.Close(sys);
	if (q)
		ev.Close(q);
	if (b)
		HeapFree(GetProcessHeap(), 0, b);
	FreeLibrary(m);
	return asked;
}
static ULONGLONG cl_now(void)
{
	FILETIME ft;
	GetSystemTimeAsFileTime(&ft);
	return (ULONGLONG)ft.dwHighDateTime << 32 | ft.dwLowDateTime;
}

static __attribute__((unused)) int crash_lines(void) /* not used by the app */
{
	static struct cl_list list;
	WCHAR p[MAX_PATH], state[MAX_PATH];
	WIN32_FILE_ATTRIBUTE_DATA a;
	if (!GetPrivateProfileIntW(L"crash", L"Lines", 1, ini) || !wjoin(state, MAX_PATH, gdir, L"ronfix\\update-state.ini", 0) ||
	    !wjoin(p, MAX_PATH, gdir, L"ronfix-net.log", 0) || !GetFileAttributesExW(p, GetFileExInfoStandard, &a))
		return 0;
	ULONGLONG now = cl_now();
	ULONGLONG from = cl_from(now, cl_seen(state, 0), (ULONGLONG)a.ftCreationTime.dwHighDateTime << 32 | a.ftCreationTime.dwLowDateTime);
	return cl_query(from, now, 0, &list) ? cl_tell(&list, state) : 0;
}
