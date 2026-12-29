/* ------------------------------------------------------------------ a player's problem report (IRoN 2.5.5)
 * The user (2026-12-25): "Can we also add some way for players to report issues? Something that automatically collects lag/crash/freeze/bug
 * data? Allows players to immediately report it?"
 *
 * The Start menu app shows the window (setup/report.c); this is what stands behind it: which matches the log knows, what goes into a report,
 * where it is kept until it is sent, and the sending. Here and not in the updater, because the app still has to do it when IRoN has just been
 * taken out (Restore deletes ronfix-update.dll). The updater's tests run it against the real server code (proxy/tests/report_tests.c).
 *
 * Nothing goes out but by the player's click on Send, also when the log upload is off. What goes (PRIVACY.md, "Problem reports"):
 *   said.txt        the player's own words
 *   pc.txt          Windows, processor, graphics cards and drivers, memory, screens, disk, power, cable or Wi-Fi (reportfacts.h, as the next two)
 *   files.txt       IRoN's files and the game's program and rules files: names, sizes, checksums; how many mods are on
 *   game.txt        the game's own display options: numbers only
 *   crash.txt       the game's crashes and hangs of the last two weeks from Windows' own list (crashlist.c)
 *   settings.txt    ronfix.ini without comments, addresses and folders
 *   ronfix-net.log  of the one run of the game it is about: its first lines, and up to 1 MB up to the end of the match
 *   ronfix-update.log  from the start of that run on, 128 KB at most
 *   before.log      ronfix-net.log of the run before it, 128 KB at most, only when Windows has a crash or hang of that one
 * The server knows a few more names (logserver/src/index.js, REPORT_FILES), so that a later IRoN can add a part without a new server.
 * Every text loses the game folder and the Windows profile folder here. Names and ids are replaced with codes by the server before anything is
 * stored, with codes that only this report has; the report lists for that only those of the names in ronfix-ids.txt that occur in it.
 *
 *   ronfix-report 1
 *   install <32 hex>     the log upload's code; the server keeps only another one made from it, so that a report leads to nobody's uploaded logs
 *   release <n>
 *   key <32 hex>         this report's own: sent twice (the answer got lost), it is stored once and gets the same number
 *   kind lag | crash | freeze | sync | other
 *   from menu | app | crash | restore
 *   when 2026-12-25 20:34:10 online      (the player's clock; "unknown" = no log)
 *   id <a name or id>    (repeated)
 *   file <name> <offset> <length>        then exactly <length> bytes, then "\n"   (repeated)
 *
 * A finished report is written to ronfix\reports\<key>.txt first and deleted when the server has it, so whatever goes wrong it can be sent later.
 * ronfix\reports\sent.txt keeps the numbers. Included after upload.h and crashlist.c; ini and gdir are set. No CRT. */
#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)

#define REPORT_DEFAULT L"https://ronfix-logs.ronfix-logs.workers.dev/v1/report"
#define RP_SAID 2000            /* letters the player may write */
#ifndef RP_LOG_MAX
#define RP_LOG_MAX UP_FILE_MAX  /* of ronfix-net.log */
#endif
#define RP_HEAD (16u * 1024)    /* of a run of the game that is longer than that: its first lines ... */
#define RP_UPD_MAX (128u * 1024)
#define RP_SCAN (24u << 20)     /* so much of the end of ronfix-net.log is looked at */
#define RP_RUNS 8
#define RP_MOMENTS 14
#define RP_TICKS_DAY 864000000000ull

enum rp_kind { RP_LAG, RP_CRASH, RP_FREEZE, RP_SYNC, RP_OTHER, RP_KINDS };
static const char *const rp_kind_word[RP_KINDS] = { "lag", "crash", "freeze", "sync", "other" };

enum rp_what { RP_MENU, RP_ONLINE, RP_SOLO, RP_PLAYBACK, RP_MARK, RP_GONE };
static const char *const rp_what_word[] = { "menu", "online", "solo", "playback", "mark", "crash" };

struct rp_run { DWORD at, end, pid; int day, secs, wraps; }; /* a run of the game: where in the text, when (day since 1601, 0 = unknown) */
struct rp_moment { enum rp_what what; int run, hang; DWORD at, stop; int day, secs; };
struct rp_log {
	char *text;       /* the end of ronfix-net.log */
	DWORD n, base;    /* its length, and where in the file it begins */
	DWORD error;      /* Windows' error when it could not be read */
	struct rp_run run[RP_RUNS];
	int runs;
	struct rp_moment m[RP_MOMENTS];
	int ms;
};

/* ---------------------------------------------------------------- small things */
static int rp_find(const char *t, DWORD n, const char *w)
{
	DWORD k = (DWORD)lstrlenA(w);
	for (DWORD i = 0; i + k <= n; i++)
		if (t[i] == w[0]) {
			DWORD j = 1;
			while (j < k && t[i + j] == w[j])
				j++;
			if (j == k)
				return (int)i;
		}
	return -1;
}
static int rp_begins(const char *t, DWORD n, const char *w)
{
	DWORD k = 0;
	while (w[k] && k < n && t[k] == w[k])
		k++;
	return !w[k];
}
static int rp_digits(const char *t, int n)
{
	int v = 0;
	for (int k = 0; k < n; k++) {
		if (t[k] < '0' || t[k] > '9')
			return -1;
		v = v * 10 + (t[k] - '0');
	}
	return v;
}
/* "HH:MM:SS", -1 = it is not one */
static int rp_clock(const char *t, DWORD n)
{
	if (n < 8 || t[2] != ':' || t[5] != ':')
		return -1;
	int h = rp_digits(t, 2), m = rp_digits(t + 3, 2), s = rp_digits(t + 6, 2);
	return h < 0 || m < 0 || s < 0 || h > 23 || m > 59 || s > 59 ? -1 : h * 3600 + m * 60 + s;
}
static int rp_day_of(const SYSTEMTIME *t)
{
	SYSTEMTIME d;
	FILETIME f;
	zero(&d, sizeof d);
	d.wYear = t->wYear, d.wMonth = t->wMonth, d.wDay = t->wDay;
	return SystemTimeToFileTime(&d, &f) ? (int)(((ULONGLONG)f.dwHighDateTime << 32 | f.dwLowDateTime) / RP_TICKS_DAY) : 0;
}
static void rp_date(int day, SYSTEMTIME *t)
{
	ULONGLONG v = (ULONGLONG)day * RP_TICKS_DAY;
	FILETIME f = { (DWORD)v, (DWORD)(v >> 32) };
	if (!FileTimeToSystemTime(&f, t))
		zero(t, sizeof *t);
}
/* a file, or its last max bytes; *size = how long it is. 0 = it cannot be read (GetLastError) */
static char *rp_read(const WCHAR *p, DWORD max, DWORD *n, DWORD *size)
{
	*n = *size = 0;
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	DWORD s = GetFileSize(f, NULL), cut = s > max ? s - max : 0, got = 0, e = 0;
	char *b = s != INVALID_FILE_SIZE ? HeapAlloc(GetProcessHeap(), 0, s - cut + 1) : 0;
	int ok = b && SetFilePointer(f, (LONG)cut, NULL, FILE_BEGIN) == cut;
	while (ok && got < s - cut) {
		DWORD k = 0;
		if (!ReadFile(f, b + got, s - cut - got, &k, NULL))
			ok = 0, e = GetLastError();
		else if (!k)
			break;
		got += k;
	}
	CloseHandle(f);
	if (!ok) {
		if (b)
			HeapFree(GetProcessHeap(), 0, b);
		SetLastError(e ? e : ERROR_NOT_ENOUGH_MEMORY);
		return 0;
	}
	b[got] = 0;
	*n = got, *size = s;
	return b;
}
static void rp_drop(void *p)
{
	if (p)
		HeapFree(GetProcessHeap(), 0, p);
}

/* ---------------------------------------------------------------- what the log knows */
/* ronfix-net.log has times without dates; the loader's line in ronfix-update.log has the date, and the same process number */
static void rp_days(struct rp_log *l)
{
	WCHAR p[MAX_PATH];
	DWORD n, size;
	char *t = wjoin(p, MAX_PATH, gdir, L"ronfix-update.log", 0) ? rp_read(p, 1u << 20, &n, &size) : 0;
	if (!t)
		return;
	for (DWORD i = 0, e; i < n; i = e + 1) {
		for (e = i; e < n && t[e] != '\n'; e++) {}
		if (e - i < 40 || t[i + 4] != '-' || t[i + 7] != '-' || t[i + 19] != ' ' || t[i + 20] != '[' || rp_find(t + i, e - i, "] ==== ") < 0)
			continue;
		SYSTEMTIME d;
		zero(&d, sizeof d);
		int y = rp_digits(t + i, 4), mo = rp_digits(t + i + 5, 2), da = rp_digits(t + i + 8, 2), secs = rp_clock(t + i + 11, 8);
		DWORD pid = 0;
		for (DWORD k = i + 21; k < e && t[k] >= '0' && t[k] <= '9'; k++)
			pid = pid * 10 + (DWORD)(t[k] - '0');
		if (y < 0 || mo < 0 || da < 0 || secs < 0)
			continue;
		d.wYear = (WORD)y, d.wMonth = (WORD)mo, d.wDay = (WORD)da;
		for (int k = 0; k < l->runs; k++) { /* the last such line counts: process numbers come back */
			int apart = l->run[k].secs - secs;
			if (l->run[k].pid == pid && (apart < 0 ? -apart : apart) < 300)
				l->run[k].day = rp_day_of(&d);
		}
	}
	rp_drop(t);
}
static struct rp_moment *rp_moment_add(struct rp_log *l, enum rp_what what, int run, DWORD at, int secs)
{
	if (l->ms == RP_MOMENTS) {
		for (int k = 1; k < RP_MOMENTS; k++)
			copy(&l->m[k - 1], &l->m[k], sizeof l->m[0]);
		l->ms--;
	}
	struct rp_moment *m = &l->m[l->ms++];
	m->what = what, m->run = run, m->hang = 0, m->at = at, m->stop = 0, m->secs = secs;
	m->day = l->run[run].wraps; /* days since the run's start; the day itself comes when it is known */
	return m;
}
/* the runs of the game and the matches in them, oldest first */
static void rp_scan(struct rp_log *l)
{
	const char *t = l->text;
	int last = -1, setup = -1; /* the clock of the line before; when the present match was set up */
	l->runs = l->ms = 0;
	for (DWORD i = 0, e; i < l->n; i = e + 1) {
		for (e = i; e < l->n && t[e] != '\n'; e++) {}
		int secs = rp_clock(t + i, e - i);
		if (secs < 0)
			continue;
		DWORD k = i;
		while (k < e && t[k] != ']')
			k++;
		if (k + 2 >= e)
			continue;
		const char *x = t + k + 2;
		DWORD n = e - k - 2;
		if (rp_begins(x, n, "==== RoN-Fix core v")) {
			if (l->runs)
				l->run[l->runs - 1].end = i;
			if (l->runs == RP_RUNS) {
				int gone = 0;
				for (int r = 1; r < RP_RUNS; r++)
					copy(&l->run[r - 1], &l->run[r], sizeof l->run[0]);
				l->runs--;
				for (int m = 0; m < l->ms; m++) /* the matches of the run that falls out */
					if (l->m[m].run == 0)
						gone++;
				for (int m = gone; m < l->ms; m++) {
					copy(&l->m[m - gone], &l->m[m], sizeof l->m[0]);
					l->m[m - gone].run--;
				}
				l->ms -= gone;
			}
			struct rp_run *r = &l->run[l->runs++];
			int p = rp_find(x, n, ", pid ");
			zero(r, sizeof *r);
			r->at = i, r->end = l->n, r->secs = secs;
			for (const char *q = p < 0 ? "" : x + p + 6; *q >= '0' && *q <= '9'; q++)
				r->pid = r->pid * 10 + (DWORD)(*q - '0');
			last = secs, setup = -1;
			continue;
		}
		if (!l->runs) { /* the start of this run is further back than was read: what there is counts as one */
			struct rp_run *r = &l->run[l->runs++];
			zero(r, sizeof *r);
			r->end = l->n, r->secs = secs;
		}
		struct rp_run *r = &l->run[l->runs - 1];
		if (last >= 0 && secs + 43200 < last)
			r->wraps++;
		last = secs;
		int since = setup < 0 ? 86400 : (secs - setup + 86400) % 86400;
		if (rp_begins(x, n, "GAMEPLAY session set-up: ") || (rp_begins(x, n, "LOAD sync point 1 reached") && since > 150)) {
			enum rp_what w = rp_find(x, n, "(multiplayer: ") >= 0 || rp_find(x, n, "(other players are connected") >= 0 ? RP_ONLINE
			               : rp_find(x, n, "(a recording") >= 0 ? RP_PLAYBACK : RP_SOLO;
			rp_moment_add(l, w, l->runs - 1, i, secs);
			setup = secs;
		} else if (setup >= 0 && rp_begins(x, n, "LOAD sync point ") && rp_find(x, n, ") arrived ") >= 0) {
			for (int m = l->ms - 1; m >= 0 && l->m[m].run == l->runs - 1; m--)
				if (l->m[m].what != RP_MARK) { /* somebody else was in it */
					if (l->m[m].what == RP_SOLO)
						l->m[m].what = RP_ONLINE;
					break;
				}
		} else if (rp_begins(x, n, "REPORT mark"))
			rp_moment_add(l, RP_MARK, l->runs - 1, i, secs);
	}
	rp_days(l);
	for (int m = 0; m < l->ms; m++) {
		struct rp_moment *a = &l->m[m];
		a->day = l->run[a->run].day ? l->run[a->run].day + a->day : 0;
		a->stop = l->run[a->run].end;
		for (int b = m + 1; b < l->ms; b++)
			if (l->m[b].run == a->run && l->m[b].what != RP_MARK) {
				a->stop = l->m[b].at; /* the next match of the same run */
				break;
			}
	}
}
/* a crash or hang from Windows' list whose run the log has: a moment of its own, at its place in time */
static void rp_add_crash(struct rp_log *l, const struct cl_crash *c)
{
	FILETIME f = { (DWORD)c->when, (DWORD)(c->when >> 32) };
	SYSTEMTIME u, t;
	if (!FileTimeToSystemTime(&f, &u) || !SystemTimeToTzSpecificLocalTime(NULL, &u, &t))
		return;
	int day = rp_day_of(&t), secs = t.wHour * 3600 + t.wMinute * 60 + t.wSecond, run = -1;
	for (int k = 0; k < l->runs; k++)
		if (l->run[k].pid == c->pid && (!l->run[k].day || (l->run[k].day <= day && day - l->run[k].day < 3)))
			run = k;
	if (run < 0)
		return;
	struct rp_moment *m = rp_moment_add(l, RP_GONE, run, l->run[run].at, secs);
	m->day = day, m->stop = l->run[run].end, m->hang = c->hang;
	for (int k = l->ms - 1; k > 0 && l->m[k - 1].run > run; k--) { /* behind everything of its own run */
		struct rp_moment x;
		copy(&x, &l->m[k], sizeof x);
		copy(&l->m[k], &l->m[k - 1], sizeof x);
		copy(&l->m[k - 1], &x, sizeof x);
	}
}
/* reads the log; 0 = there is none, or it cannot be read (l->error) */
static int rp_open(struct rp_log *l, const struct cl_list *crashes)
{
	WCHAR p[MAX_PATH];
	DWORD size;
	zero(l, sizeof *l);
	if (!wjoin(p, MAX_PATH, gdir, L"ronfix-net.log", 0) || !(l->text = rp_read(p, RP_SCAN, &l->n, &size))) {
		l->error = GetLastError();
		return 0;
	}
	l->base = size - l->n;
	rp_scan(l);
	for (int k = 0; crashes && k < crashes->all && k < CL_LINES; k++)
		rp_add_crash(l, &crashes->c[k]);
	if (l->runs) { /* always there, behind all others: the last run as a whole */
		int r = l->runs - 1;
		struct rp_moment *m = rp_moment_add(l, RP_MENU, r, l->run[r].at, l->run[r].secs);
		m->day = l->run[r].day, m->stop = l->run[r].end;
	}
	return 1;
}
/* which one the window offers first: the newest of the kind asked for (RP_GONE, RP_MARK), else the newest. -1 = the log has nothing */
static int rp_first(const struct rp_log *l, enum rp_what want)
{
	for (int k = l->ms - 1; want != RP_MENU && k >= 0; k--)
		if (l->m[k].what == want)
			return k;
	return l->ms > 1 ? l->ms - 2 : l->ms - 1; /* the last entry is the run as a whole */
}
/* the window's list: the newest first, the run as a whole last. From a row to its moment, and from a moment to its row */
static int rp_row(const struct rp_log *l, int k) { return k < l->ms - 1 ? l->ms - 2 - k : k; }
/* "Today 20:34, online match" */
static void rp_words(const struct rp_moment *m, int today, WCHAR *o)
{
	static const WCHAR *const what[] = { L"the last start of the game, not in a match", L"online match", L"match against the computer", L"recorded game",
		                                 L"the moment you marked", L"the game crashed" };
	static const WCHAR *const month[] = { L"January", L"February", L"March", L"April", L"May", L"June", L"July", L"August", L"September", L"October", L"November", L"December" };
	WCHAR d[40];
	SYSTEMTIME t;
	d[0] = 0;
	if (m->day && m->day == today)
		lstrcpyW(d, L"Today ");
	else if (m->day && m->day == today - 1)
		lstrcpyW(d, L"Yesterday ");
	else if (m->day) {
		rp_date(m->day, &t);
		wsprintfW(d, L"%d %s, ", t.wDay, t.wMonth >= 1 && t.wMonth <= 12 ? month[t.wMonth - 1] : L"");
	}
	wsprintfW(o, L"%s%02d:%02d, %s", d, m->secs / 3600, m->secs / 60 % 60, m->hang ? L"the game stopped answering" : what[m->what]);
}

/* ---------------------------------------------------------------- what goes into a report */
struct rp_ask {
	enum rp_kind kind;
	const char *from;             /* menu, app, crash, restore */
	const struct rp_moment *when; /* 0 = the log has nothing */
	const WCHAR *said;
	const char *pc;
	const struct cl_list *crashes;
	int release;
	char key[33];
	const char *files, *game; /* 0 = none */
};
#define RP_NO_LOG 1   /* ronfix-net.log could not be read */
#define RP_NO_NAMES 2 /* nor the list of names, so no log goes along: its names could not be replaced */

static char *rp_sec; /* the files of the report, before the names in them are known */
static DWORD rp_sec_n;
static char rp_dir8[MAX_PATH * 3], rp_prof8[MAX_PATH * 3];

/* one file of the report, without the player's folders. 0 = no room or no memory: it is left out */
static int rp_file(const char *name, DWORD off, const char *t, DWORD n)
{
	const char *pat[2] = { rp_dir8, rp_prof8 }, *rep[2] = { "<game>\\", "<profile>" };
	char h[100];
	DWORD cap = n + 8192;
	char *c = HeapAlloc(GetProcessHeap(), 0, cap);
	if (!c)
		return 0;
	n = scrub_paths(t, n, c, cap, pat, rep, 2);
	for (DWORD at = 0; at < n;) { /* where this PC is: a test switch ([probe] SteamNet) writes it into the log, it never goes along */
		static const char place[] = "PROBE ping location ready";
		int k = rp_find(c + at, n - at, place);
		if (k < 0)
			break;
		for (at += (DWORD)k + sizeof place - 1; at < n && c[at] != '\r' && c[at] != '\n'; at++)
			c[at] = '.';
	}
	DWORD k = (DWORD)wsprintfA(h, "file %s %lu %lu\n", name, off, n);
	int ok = rp_sec_n + k + n + 1 <= UP_MAX - UP_IDS_MAX - 1024;
	if (ok) {
		copy(rp_sec + rp_sec_n, h, k);
		copy(rp_sec + rp_sec_n + k, c, n);
		rp_sec[rp_sec_n + k + n] = '\n';
		rp_sec_n += k + n + 1;
	}
	HeapFree(GetProcessHeap(), 0, c);
	return ok;
}
/* a log from at to stop; when that is more than cap: the first lines, a note, and the newest part */
static int rp_part(const char *name, DWORD base, const char *t, DWORD at, DWORD stop, DWORD cap)
{
	if (stop - at <= cap)
		return rp_file(name, base + at, t + at, stop - at);
	DWORD head = at + RP_HEAD, tail = stop - (cap - RP_HEAD - 100);
	while (head > at && t[head - 1] != '\n')
		head--;
	while (tail < stop && t[tail - 1] != '\n')
		tail++;
	char *b = HeapAlloc(GetProcessHeap(), 0, cap + 200);
	if (!b)
		return 0;
	DWORD n = head - at;
	copy(b, t + at, n);
	n += (DWORD)wsprintfA(b + n, "[... %lu bytes left out ...]\r\n", tail - head);
	copy(b + n, t + tail, stop - tail);
	int ok = rp_file(name, base + at, b, n + stop - tail);
	HeapFree(GetProcessHeap(), 0, b);
	return ok;
}
/* ronfix.ini without comments, empty lines, addresses and folders */
static void rp_settings(void)
{
	DWORD n, size, k = 0;
	char *t = rp_read(ini, 64 * 1024, &n, &size);
	if (!t)
		return;
	for (DWORD i = 0, e; i < n; i = e + 1) {
		for (e = i; e < n && t[e] != '\n'; e++) {}
		DWORD z = e, s = i;
		while (z > s && (t[z - 1] == '\r' || t[z - 1] == ' ' || t[z - 1] == '\t'))
			z--;
		while (s < z && (t[s] == ' ' || t[s] == '\t'))
			s++;
		if (s == z || t[s] == ';' || t[s] == '#' || rp_find(t + s, z - s, "//") >= 0 || rp_find(t + s, z - s, "\\") >= 0)
			continue;
		while (s < z) /* never ahead of what is still to be read */
			t[k++] = t[s++];
		if (k <= e)
			t[k++] = '\n';
	}
	rp_file("settings.txt", 0, t, k);
	rp_drop(t);
}
/* Of the lines "id ..." in up_buf from at on, only those stay whose name is in the report. A name is looked for only when all its groups of
 * three letters are somewhere in the text: that sorts out nearly all of thousands of names at once. 0 = no memory */
static int rp_only_met(DWORD at)
{
	unsigned char *has = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 1u << 21); /* a bit for each group of three */
	DWORD o = at;
	if (!has)
		return 0;
	for (DWORD i = 0; i + 2 < rp_sec_n; i++) {
		DWORD g = (DWORD)(unsigned char)rp_sec[i] << 16 | (DWORD)(unsigned char)rp_sec[i + 1] << 8 | (unsigned char)rp_sec[i + 2];
		has[g >> 3] |= (unsigned char)(1 << (g & 7));
	}
	for (DWORD i = at, e; i < up_len; i = e + 1) {
		char w[96];
		for (e = i; e < up_len && up_buf[e] != '\n'; e++) {}
		DWORD n = e - i > 3 ? e - i - 3 : 0; /* behind "id " */
		int in = n > 2 && n < sizeof w;
		for (DWORD k = 0; in && k + 2 < n; k++) {
			const unsigned char *u = (const unsigned char *)up_buf + i + 3 + k;
			DWORD g = (DWORD)u[0] << 16 | (DWORD)u[1] << 8 | u[2];
			in = has[g >> 3] >> (g & 7) & 1;
		}
		if (in) {
			copy(w, up_buf + i + 3, n);
			w[n] = 0;
			in = rp_find(rp_sec, rp_sec_n, w) >= 0;
		}
		for (DWORD k = i; in && k <= e; k++)
			up_buf[o++] = up_buf[k];
	}
	up_len = o;
	HeapFree(GetProcessHeap(), 0, has);
	return 1;
}
/* 32 random hex digits; 0 = none to be had */
static int rp_new_key(char o[33])
{
	static const char hx[] = "0123456789abcdef";
	unsigned char r[16];
	if (BCryptGenRandom(NULL, r, 16, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
		return 0;
	for (int k = 0; k < 16; k++)
		o[2 * k] = hx[r[k] >> 4], o[2 * k + 1] = hx[r[k] & 15];
	o[32] = 0;
	return 1;
}
/* the whole report into up_buf/up_len, exactly as it is sent; *missing = RP_NO_... 0 = no memory */
static int rp_build(const struct rp_log *l, const struct rp_ask *a, int *missing)
{
	WCHAR w[MAX_PATH];
	char line[400], code[33];
	int ok = 0;
	*missing = 0;
	if (!up_buf && !(up_buf = HeapAlloc(GetProcessHeap(), 0, UP_MAX)))
		return 0;
	char *raw = HeapAlloc(GetProcessHeap(), 0, UP_FILE_MAX), *said = HeapAlloc(GetProcessHeap(), 0, RP_SAID * 4 + 8);
	DWORD *seen = HeapAlloc(GetProcessHeap(), 0, UP_SEEN * sizeof *seen);
	if (!rp_sec)
		rp_sec = HeapAlloc(GetProcessHeap(), 0, UP_MAX);
	if (!raw || !said || !seen || !rp_sec)
		goto done;
	narrow(gdir, rp_dir8, sizeof rp_dir8);
	w[0] = 0;
	GetEnvironmentVariableW(L"USERPROFILE", w, MAX_PATH);
	narrow(w, rp_prof8, sizeof rp_prof8);
	install_code(code);

	/* can the names be replaced? Asked before a log is taken in */
	up_len = 0;
	int names = up_ids(raw, seen);
	rp_sec_n = 0;
	int n = WideCharToMultiByte(CP_UTF8, 0, a->said, -1, said, RP_SAID * 4 + 8, NULL, NULL);
	if (n > 1)
		rp_file("said.txt", 0, said, (DWORD)n - 1);
	const struct { const char *name, *text; } own[] = { { "pc.txt", a->pc }, { "files.txt", a->files }, { "game.txt", a->game } };
	for (int k = 0; k < 3; k++)
		if (own[k].text && own[k].text[0])
			rp_file(own[k].name, 0, own[k].text, (DWORD)lstrlenA(own[k].text));
	if (a->crashes && a->crashes->all) {
		char c[CL_LINES * 170 + 80];
		DWORD k = 0;
		if (a->crashes->all > CL_LINES)
			k = (DWORD)wsprintfA(c, "%d in the last two weeks, the last %d:\n", a->crashes->all, CL_LINES);
		for (int i = 0; i < a->crashes->all && i < CL_LINES; i++) {
			cl_line(&a->crashes->c[i], c + k);
			k += (DWORD)lstrlenA(c + k);
			c[k++] = '\n';
		}
		rp_file("crash.txt", 0, c, k);
	}
	rp_settings();
	if (!names)
		*missing |= RP_NO_NAMES;
	else if (!l->text)
		*missing |= RP_NO_LOG;
	else if (a->when) {
		const struct rp_run *r = &l->run[a->when->run];
		if (!rp_part("ronfix-net.log", l->base, l->text, r->at, a->when->stop, RP_LOG_MAX))
			*missing |= RP_NO_LOG;
		int gone = 0; /* did the run before it crash? Then what it did last goes along */
		for (int k = 0; k < l->ms; k++)
			gone |= l->m[k].what == RP_GONE && l->m[k].run == a->when->run - 1;
		if (gone)
			rp_part("before.log", l->base, l->text, r[-1].at, r[-1].end, RP_UPD_MAX);
		DWORD un = 0, size = 0, from = 0;
		char mark[40];
		char *u = wjoin(w, MAX_PATH, gdir, L"ronfix-update.log", 0) ? rp_read(w, 1u << 20, &un, &size) : 0;
		wsprintfA(mark, " [%lu] ==== ", r->pid);
		for (DWORD i = 0, e; u && i < un; i = e + 1) { /* from the last start with this process number on */
			for (e = i; e < un && u[e] != '\n'; e++) {}
			if (e - i > 24 && rp_begins(u + i + 19, e - i - 19, mark))
				from = i;
		}
		if (u)
			rp_part("ronfix-update.log", size - un, u, from, un, RP_UPD_MAX);
		rp_drop(u);
	}

	up_len = 0;
	wsprintfA(line, "ronfix-report 1\ninstall %s\nrelease %d\nkey %s\nkind %s\nfrom %s\n", code, a->release, a->key, rp_kind_word[a->kind], a->from);
	up_str(line);
	if (a->when) {
		SYSTEMTIME d;
		int s = a->when->secs;
		rp_date(a->when->day, &d);
		if (a->when->day)
			wsprintfA(line, "when %04d-%02d-%02d %02d:%02d:%02d %s\n", d.wYear, d.wMonth, d.wDay, s / 3600, s / 60 % 60, s % 60, rp_what_word[a->when->what]);
		else
			wsprintfA(line, "when %02d:%02d:%02d %s\n", s / 3600, s / 60 % 60, s % 60, rp_what_word[a->when->what]);
		up_str(line);
	} else
		up_str("when unknown\n");
	DWORD ids_at = up_len;
	if (names && (!up_ids(raw, seen) || !rp_only_met(ids_at)))
		goto done; /* it was readable a moment ago */
	ok = up_put(rp_sec, rp_sec_n);
done:
	rp_drop(raw);
	rp_drop(said);
	rp_drop(seen);
	return ok;
}

/* ---------------------------------------------------------------- kept until it is sent */
static int rp_path(WCHAR *o, const WCHAR *key, const WCHAR *ext)
{
	WCHAR name[80];
	if (lstrlenW(key) > 40)
		return 0;
	wsprintfW(name, L"ronfix\\reports\\%s%s", key, ext);
	return wjoin(o, MAX_PATH, gdir, name, 0);
}
/* up_buf into ronfix\reports\<key>.txt; 0 = it cannot be kept (disk full, folder locked) */
static int rp_keep(const char *key)
{
	WCHAR k[40], p[MAX_PATH], t[MAX_PATH];
	DWORD w = 0;
	if (wjoin(p, MAX_PATH, gdir, L"ronfix", 0))
		CreateDirectoryW(p, NULL);
	if (wjoin(p, MAX_PATH, gdir, L"ronfix\\reports", 0))
		CreateDirectoryW(p, NULL);
	widen(key, k, 40);
	if (!rp_path(p, k, L".txt") || !rp_path(t, k, L".tmp"))
		return 0;
	HANDLE f = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	int ok = WriteFile(f, up_buf, up_len, &w, NULL) && w == up_len;
	CloseHandle(f);
	if (!ok || !MoveFileExW(t, p, MOVEFILE_REPLACE_EXISTING)) {
		DeleteFileW(t);
		return 0;
	}
	return 1;
}
/* how many wait; key = one of them (the first Windows names) */
static int rp_waiting(WCHAR key[40])
{
	WCHAR p[MAX_PATH];
	WIN32_FIND_DATAW fd;
	int n = 0;
	if (!wjoin(p, MAX_PATH, gdir, L"ronfix\\reports\\*.txt", 0))
		return 0;
	HANDLE h = FindFirstFileW(p, &fd);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	do {
		int k = 0;
		while (k < 32 && ((fd.cFileName[k] >= '0' && fd.cFileName[k] <= '9') || (fd.cFileName[k] >= 'a' && fd.cFileName[k] <= 'f')))
			k++;
		if (k != 32 || lstrcmpiW(fd.cFileName + 32, L".txt"))
			continue;
		if (!n++)
			lstrcpynW(key, fd.cFileName, 33);
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	return n;
}

/* ---------------------------------------------------------------- sending */
enum rp_sent { RP_SENT, RP_NO_NET, RP_NO_SERVER, RP_ENOUGH, RP_REFUSED }; /* RP_NO_SERVER: it answered, but not as it should: too old, or in trouble */

/* a report to the server. RP_SENT: *number is what the player can name */
static enum rp_sent rp_post(const char *b, DWORD n, int *number)
{
	WCHAR url[400];
	char reply[200];
	DWORD status = 0;
	*number = 0;
	GetPrivateProfileStringW(L"report", L"Url", REPORT_DEFAULT, url, 400, ini);
	if (n < 16 || !rp_begins(b, n, "ronfix-report 1\n"))
		return RP_REFUSED;
	long r = url[0] ? http_req(url, b, n, reply, sizeof reply - 1, INVALID_HANDLE_VALUE, 0, &status) : -1;
	if (r > 3 && rp_begins(reply, (DWORD)r, "ok "))
		for (long k = 3; k < r && reply[k] >= '0' && reply[k] <= '9' && *number < 100000000; k++)
			*number = *number * 10 + (reply[k] - '0');
	ulogf("problem report: %lu bytes, %s (HTTP %lu, number %d)", n, *number ? "sent" : "NOT sent", status, *number);
	if (*number)
		return RP_SENT;
	return !status ? RP_NO_NET : status == 429 ? RP_ENOUGH : status == 400 || status == 413 ? RP_REFUSED : RP_NO_SERVER;
}
/* the server has it: its file goes, its number stays. Refused: it is never offered again, but nothing of it gets lost */
static void rp_done(const WCHAR *key, enum rp_sent r, int number)
{
	WCHAR p[MAX_PATH], q[MAX_PATH];
	char line[80];
	SYSTEMTIME t;
	DWORD w;
	if (!rp_path(p, key, L".txt"))
		return;
	if (r == RP_REFUSED && rp_path(q, key, L".refused.txt"))
		MoveFileExW(p, q, MOVEFILE_REPLACE_EXISTING);
	if (r != RP_SENT)
		return;
	DeleteFileW(p);
	HANDLE f = wjoin(p, MAX_PATH, gdir, L"ronfix\\reports\\sent.txt", 0) ? CreateFileW(p, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL)
	                                                                      : INVALID_HANDLE_VALUE;
	if (f == INVALID_HANDLE_VALUE)
		return;
	GetLocalTime(&t);
	int n = wsprintfA(line, "%04d-%02d-%02d %02d:%02d  report %d\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, number);
	WriteFile(f, line, (DWORD)n, &w, NULL);
	CloseHandle(f);
}
/* one that waits, by its key */
static enum rp_sent rp_send_kept(const WCHAR *key, int *number)
{
	WCHAR p[MAX_PATH];
	DWORD n, size;
	char *b = rp_path(p, key, L".txt") ? rp_read(p, UP_MAX, &n, &size) : 0;
	*number = 0;
	if (!b)
		return RP_NO_SERVER;
	enum rp_sent r = n == size ? rp_post(b, n, number) : RP_REFUSED;
	rp_drop(b);
	rp_done(key, r, *number);
	return r;
}
#pragma clang attribute pop
