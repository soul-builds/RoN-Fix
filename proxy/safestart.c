/* ------------------------------------------------------------------ a version that keeps crashing at the start steps aside (core v36)
 * Included at the end of netproxy.c. IRON-35.
 *
 * The updater gets its turn 20 s after the start of the game. A release that crashes the game before that would crash it at every start and
 * could never be replaced by a repaired one: the player would have to find the setup again. The loader (frozen) only covers a core that does
 * not survive being loaded.
 *
 * So the core writes each start down before it touches anything (ronfix\starts.txt: process number and time, and which core file this is), and
 * strikes it out once the game has run for a minute or the player quits. What is left over are starts that ended early. After three of them in a
 * row Windows' own list is asked (ronfix_crashed of the updater, crashlist.c), and only when it has a crash for every one of the three, the core
 * leaves the game alone in this start: no setting read, no hook, the original network DLL. The loader does not know that and runs
 * the updater as always. The player is told once.
 *
 *   A killed game, a game that hung and was closed, a power cut, a normal quit: Windows has no crash for them, so they never count, and three
 *   crashes with one of them in between are not three in a row. No list, no updater, no file that can be written: IRoN stays on.
 *   The way back: another core file (an update, or Install in the app, which deletes starts.txt) starts from nothing. Without one IRoN tries again after
 *   half a day; then one crash is enough to step aside again, and a start that lives forgets everything.
 *   Three crashes in a row without IRoN: it was not IRoN, which comes back at once.
 *
 * [startup] SafeStart=0: never. */

#define SS_FORMAT 1
#define SS_RUNS 3
#define SS_LIVES_MS 60000                  /* the updater's turn comes at 20 s, and it needs a moment to download */
#define SS_SECOND 10000000ull              /* times are FILETIMEs, UTC */
#define SS_CRASH_IN (300 * SS_SECOND)      /* a crash later than that after the start belongs to another run with the same number */
#define SS_ASIDE_FOR (12 * 3600 * SS_SECOND)

struct ss_state { ULONGLONG format, size, time, aside, again, n, pid[SS_RUNS], at[SS_RUNS]; }; /* only ULONGLONGs: written as a list */
#define SS_FIELDS ((int)(sizeof(struct ss_state) / sizeof(ULONGLONG)))
enum ss_answer { SS_ON, SS_ON_AGAIN, SS_ON_NOT_US, SS_STEPS, SS_STAYS };
typedef int (*ss_crashed_fn)(DWORD pid, ULONGLONG at);

static WCHAR ss_dir[MAX_PATH], ss_path[MAX_PATH + 24];
static struct ss_state ss_now;
static volatile LONG ss_open; /* this start is written down and not struck out yet */

/* ---------------------------------------------------------------- what is remembered */
static void ss_fresh(struct ss_state *s, ULONGLONG size, ULONGLONG time)
{
	for (int k = 0; k < SS_FIELDS; k++)
		((volatile ULONGLONG *)s)[k] = 0; /* volatile: no memset (no CRT in the core) */
	s->format = SS_FORMAT, s->size = size, s->time = time;
}
/* one line of hexadecimal numbers with a word at its end: half a line, or what a power cut leaves, is no line */
static int ss_text(const struct ss_state *s, char *o)
{
	int n = 0;
	for (int k = 0; k < SS_FIELDS; k++) {
		ULONGLONG v = ((const ULONGLONG *)s)[k];
		n += v >> 32 ? wsprintfA(o + n, "%lx%08lx ", (DWORD)(v >> 32), (DWORD)v) : wsprintfA(o + n, "%lx ", (DWORD)v);
	}
	return n + wsprintfA(o + n, "end\r\n");
}
static int ss_parse(const char *t, struct ss_state *s)
{
	for (int k = 0; k < SS_FIELDS; k++) {
		ULONGLONG v = 0;
		int d = 0;
		for (; d < 16; d++, t++) {
			int c = *t >= '0' && *t <= '9' ? *t - '0' : *t >= 'a' && *t <= 'f' ? *t - 'a' + 10 : -1;
			if (c < 0)
				break;
			v = v << 4 | (ULONGLONG)c;
		}
		if (!d || *t++ != ' ')
			return 0;
		((ULONGLONG *)s)[k] = v;
	}
	return t[0] == 'e' && t[1] == 'n' && t[2] == 'd' && s->format == SS_FORMAT && s->n <= SS_RUNS;
}
static int ss_read(struct ss_state *s)
{
	char b[400];
	DWORD got = 0;
	HANDLE f = CreateFileW(ss_path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	int ok = ReadFile(f, b, sizeof b - 1, &got, NULL);
	CloseHandle(f);
	b[ok ? got : 0] = 0;
	return ss_parse(b, s);
}
static int ss_write(const struct ss_state *s)
{
	char b[400];
	DWORD w = 0;
	int n = ss_text(s, b);
	HANDLE f = CreateFileW(ss_path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	int ok = WriteFile(f, b, (DWORD)n, &w, NULL) && w == (DWORD)n;
	CloseHandle(f);
	return ok;
}

/* ---------------------------------------------------------------- the decision */
/* s: what was remembered, and afterwards what to remember. size and time: this core file */
static enum ss_answer ss_decide(struct ss_state *s, ULONGLONG size, ULONGLONG time, DWORD pid, ULONGLONG now, ss_crashed_fn crashed)
{
	enum ss_answer r = SS_ON;
	if (s->format != SS_FORMAT || s->size != size || s->time != time)
		ss_fresh(s, size, time);
	int n = (int)s->n, need = s->again && !s->aside ? 1 : SS_RUNS, proven = n >= need;
	for (int k = n - need; proven && k < n; k++)
		proven = crashed((DWORD)s->pid[k], s->at[k]);
	if (s->aside) {
		if (proven)
			s->aside = s->again = s->n = 0, r = SS_ON_NOT_US;
		else if (now >= s->aside && now - s->aside < SS_ASIDE_FOR) /* a clock that was set back ends it */
			r = SS_STAYS;
		else
			s->aside = s->n = 0, s->again = 1, r = SS_ON_AGAIN;
	} else if (proven)
		s->aside = now, s->n = 0, r = SS_STEPS;
	if (s->n == SS_RUNS) {
		s->pid[0] = s->pid[1], s->at[0] = s->at[1];
		s->pid[1] = s->pid[2], s->at[1] = s->at[2];
		s->n--;
	}
	s->pid[s->n] = pid, s->at[s->n] = now, s->n++;
	return r;
}

/* Windows' answer about a run that began at `at`: did it crash right after its start? A hang is no proof: the player closed it */
static int ss_proof(const struct rm_crash *c, ULONGLONG at) { return !c->hang && c->when >= at && c->when - at <= SS_CRASH_IN; }
static int ss_crashed(DWORD pid, ULONGLONG at)
{
	static rm_crashed_fn ask;
	static int looked;
	struct rm_crash c;
	if (!looked) {
		WCHAR p[MAX_PATH + 24];
		DWORD mode = 0;
		looked = 1;
		wsprintfW(p, L"%sronfix-update.dll", ss_dir);
		SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &mode); /* no box when Windows refuses the file */
		HMODULE m = LoadLibraryExW(p, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
		SetThreadErrorMode(mode, NULL);
		ask = m ? (rm_crashed_fn)GetProcAddress(m, "ronfix_crashed") : 0;
	}
	c.size = sizeof c, c.hang = 1, c.when = 0;
	return ask && ask(ss_dir, pid, &c) == 1 && ss_proof(&c, at);
}

/* ---------------------------------------------------------------- this start */
/* it lived, or the player quits by himself: struck out */
static void ss_lived(void)
{
	if (!InterlockedExchange(&ss_open, 0))
		return;
	ss_now.n = 0;
	if (ss_now.aside)
		ss_write(&ss_now);
	else
		DeleteFileW(ss_path);
}
static DWORD WINAPI ss_minute(void *unused)
{
	(void)unused;
	Sleep(SS_LIVES_MS);
	ss_lived();
	return 0;
}
static ULONGLONG ss_ft(FILETIME f) { return (ULONGLONG)f.dwHighDateTime << 32 | f.dwLowDateTime; }
/* writes this start of the core file `core` in the folder gamedir down and decides */
static enum ss_answer ss_begin(const WCHAR *gamedir, const WCHAR *core, DWORD pid, ULONGLONG now, ss_crashed_fn crashed)
{
	WIN32_FILE_ATTRIBUTE_DATA a;
	lstrcpynW(ss_dir, gamedir, MAX_PATH);
	wsprintfW(ss_path, L"%sronfix\\starts.txt", ss_dir);
	if (!GetFileAttributesExW(core, GetFileExInfoStandard, &a))
		return SS_ON;
	if (!ss_read(&ss_now))
		ss_now.format = 0;
	enum ss_answer r = ss_decide(&ss_now, a.nFileSizeLow, ss_ft(a.ftLastWriteTime), pid, now, crashed);
	if (!ss_write(&ss_now)) /* what cannot be written down could not be taken back either */
		return SS_ON;
	InterlockedExchange(&ss_open, 1);
	return r;
}
/* called once, by the game's first call and before anything else is done to it. 1 = the core stays out of this start */
static int ss_start(const char *inipath)
{
	HMODULE me = 0;
	WCHAR core[MAX_PATH], folder[MAX_PATH];
	FILETIME ft;
	if (gamefix_version || !GetPrivateProfileIntA("startup", "SafeStart", 1, inipath)) /* the old gameplay pack has changed the game already */
		return 0;
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (const WCHAR *)ss_start, &me);
	DWORD n = GetModuleFileNameW(me, core, MAX_PATH);
	if (!n || n >= MAX_PATH - 40)
		return 0;
	lstrcpyW(folder, core);
	while (n > 0 && folder[n - 1] != '\\')
		n--;
	folder[n] = 0;
	GetSystemTimeAsFileTime(&ft);
	enum ss_answer r = ss_begin(folder, core, GetCurrentProcessId(), ss_ft(ft), ss_crashed);
	HANDLE t = CreateThread(NULL, 0, ss_minute, NULL, 0, NULL);
	if (t)
		CloseHandle(t);
	ss_off = r >= SS_STEPS;
	if (r == SS_ON)
		return 0;
	if (ss_off) { /* the line every start begins with, for the tools that look for it */
		SYSTEMTIME day;
		GetLocalTime(&day);
		logline("==== RoN-Fix core v" CORE_V ", pid %lu; SAFE START: %s, this is the original game; %04d-%02d-%02d", GetCurrentProcessId(),
		        r == SS_STEPS ? "the game crashed right after its last starts, IRoN stays out of it for now" : "IRoN still stays out of the game", day.wYear, day.wMonth, day.wDay);
	} else
		logline("SAFE START: %s", r == SS_ON_NOT_US ? "the game crashed without IRoN too, so IRoN is back" : "half a day has passed, IRoN tries again");
	if (r == SS_STEPS) { /* once; on the game's main thread, before its window (as the gameplay pack's box below) */
		WCHAR b[700];
		wsprintfW(b,
		          L"The game keeps crashing right after its start, so IRoN has switched itself off for now.\n\n"
		          L"This is the original game. You can play it as always, alone and online.\n\n%s"
		          L"To switch IRoN on at once, close the game, open IRoN from Windows' Start menu and press \"Reinstall\".",
		          GetPrivateProfileIntA("update", "Enabled", 1, inipath) ? L"IRoN looks for a repaired version by itself, and it tries again after half a day. "
		                                                                 : L"IRoN tries again after half a day. ");
		MessageBoxW(NULL, b, L"IRoN", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST);
	}
	return ss_off;
}
