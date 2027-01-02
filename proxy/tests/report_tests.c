/* Tests for report.h (a player's problem report): what it finds in a log, what goes into a report, and sending it to the real server code
 * (logserver/test/serve.mjs, which writes what it has stored to <RONFIX_TEST_LOGDUMP>.reports). Included by update_tests.c, after the log
 * upload's tests: the game folder is theirs. */

static char rt_dump[3000000];
static void rt_put(const WCHAR *name, const char *t)
{
	WCHAR p[MAX_PATH];
	wjoin(p, MAX_PATH, gdir, name, 0);
	write_file(p, t, (DWORD)lstrlenA(t));
}
static int rt_there(const WCHAR *name)
{
	WCHAR p[MAX_PATH];
	return wjoin(p, MAX_PATH, gdir, name, 0) && GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}
static void rt_stored(void)
{
	WCHAR p[MAX_PATH];
	DWORD n = 0;
	rt_dump[0] = 0;
	if (GetEnvironmentVariableW(L"RONFIX_TEST_LOGDUMP", p, MAX_PATH - 10)) {
		lstrcatW(p, L".reports");
		n = read_file(p, rt_dump, sizeof rt_dump - 1);
	}
	rt_dump[n == (DWORD)-1 ? 0 : n] = 0;
}
static ULONGLONG rt_utc(int y, int mo, int d, int h, int mi) /* of a local time */
{
	SYSTEMTIME l = { (WORD)y, (WORD)mo, 0, (WORD)d, (WORD)h, (WORD)mi, 0, 0 }, u;
	FILETIME f;
	return TzSpecificLocalTimeToSystemTime(NULL, &l, &u) && SystemTimeToFileTime(&u, &f) ? (ULONGLONG)f.dwHighDateTime << 32 | f.dwLowDateTime : 0;
}
static int rt_built_has(const char *w) { return rp_find(up_buf, up_len, w) >= 0; }

static const char rt_net[] =
	"19:58:00.000 [11] ==== RoN-Fix core v37, pid 4711\r\n"
	"19:58:01.000 [11] NET something at the start\r\n"
	"19:59:00.000 [11] GAMEPLAY session set-up: loading the IRoN gameplay fixes (no other player: [gamefix] Solo=1)\r\n"
	"19:59:01.000 [11] LOAD sync point 1 reached by this PC\r\n"
	"20:30:00.000 [11] SOUND shutdown: x\r\n"
	"23:40:00.000 [12] ==== RoN-Fix core v37, pid 4712\r\n"
	"23:50:00.000 [12] GAMEPLAY session set-up: the original game, already loaded (multiplayer: PlayerOne has no IRoN gameplay fixes 4)\r\n"
	"23:50:05.000 [12] LOAD sync point 1 reached by this PC\r\n"
	"23:50:06.000 [12] LOAD sync point 1: player 2 (PlayerOne) arrived 900 ms after this PC\r\n"
	"00:10:00.000 [12] REPORT mark 1: x\r\n"
	"00:20:00.000 [12] GAMEPLAY session set-up: the original game, already loaded (a recording, noted as played with the original game)\r\n"
	"00:30:00.000 [12] LOAD sync point 1 reached by this PC\r\n"
	"00:30:09.000 [12] LOAD sync point 1: player 3 (playertwo x) arrived 10 ms after this PC\r\n"
	"not a line of the log\r\n"
	"00:40:00.000 [12] last line\r\n";

static __attribute__((noinline)) void test_report_scan(void)
{
	static struct rp_log l;
	static struct cl_list c;
	WCHAR w[120];
	SYSTEMTIME d = { 2026, 12, 0, 24, 0, 0, 0, 0 };
	int eve = rp_day_of(&d);
	rt_put(L"ronfix-net.log", rt_net);
	rt_put(L"ronfix-update.log", "2026-10-01 23:39:59 [4712] ==== RoN-Fix loader 0.14\r\n2026-12-24 19:58:00 [4711] ==== RoN-Fix loader 0.14\r\n"
	                             "2026-12-24 19:58:02 [4711] installed release 30\r\n2026-12-24 23:39:59 [4712] ==== RoN-Fix loader 0.14\r\n2026-12-24 23:40:01 [4712] installed release 30\r\n");
	int ok = rp_open(&l, 0);
	check(ok && l.runs == 2 && l.run[0].pid == 4711 && l.run[1].pid == 4712 && l.run[0].end == l.run[1].at && l.run[1].end == l.n, "report: the runs of the game in the log");
	check(l.ms == 6 && l.m[0].what == RP_SOLO && l.m[1].what == RP_ONLINE && l.m[2].what == RP_MARK && l.m[3].what == RP_PLAYBACK && l.m[4].what == RP_ONLINE && l.m[5].what == RP_MENU,
	      "report: the matches in them, a mark, a match seen only by its loading, and the last run as a whole");
	check(l.run[0].day == eve && l.run[1].day == eve && l.m[1].day == eve && l.m[2].day == eve + 1 && l.m[3].day == eve + 1 && l.m[5].day == eve,
	      "report: the days, from the other log, also behind midnight");
	check(l.m[0].stop == l.run[0].end && l.m[1].stop == l.m[3].at && l.m[2].stop == l.m[3].at && l.m[3].stop == l.m[4].at && l.m[4].stop == l.n, "report: where each one ends");
	rp_words(&l.m[1], eve, w);
	int w1 = !lstrcmpW(w, L"Today 23:50, online match");
	rp_words(&l.m[1], eve + 1, w);
	int w2 = !lstrcmpW(w, L"Yesterday 23:50, online match");
	rp_words(&l.m[2], eve + 5, w);
	check(w1 && w2 && !lstrcmpW(w, L"25 December, 00:10, the moment you marked"), "report: in words");
	check(rp_row(&l, 0) == 4 && rp_row(&l, 4) == 0 && rp_row(&l, 5) == 5 && rp_first(&l, RP_MENU) == 4 && rp_first(&l, RP_GONE) == 4 && rp_first(&l, RP_MARK) == 2, "report: the newest match is offered first, or the mark");
	rp_drop(l.text);

	/* Windows' list: a crash of the first run, a hang of the second, one nobody knows */
	zero(&c, sizeof c);
	struct cl_crash a = { rt_utc(2026, 12, 24, 20, 31), 0, 0xc0000005u, 0x1234, 4711, "riseofnations.exe" }, b = { rt_utc(2026, 12, 25, 0, 41), 1, 0, 0, 4712, "" },
	                x = { rt_utc(2026, 12, 20, 0, 41), 0, 1, 1, 4712, "x.dll" };
	cl_add(&c, &x), cl_add(&c, &a), cl_add(&c, &b);
	rp_open(&l, &c);
	rp_words(&l.m[1], eve, w);
	int w3 = !lstrcmpW(w, L"Today 20:31, the game crashed");
	rp_words(&l.m[6], eve + 1, w);
	check(l.ms == 8 && l.m[1].what == RP_GONE && l.m[1].run == 0 && w3 && l.m[6].what == RP_GONE && l.m[6].hang && !lstrcmpW(w, L"Today 00:41, the game stopped answering") && rp_first(&l, RP_GONE) == 6,
	      "report: crashes stand behind the matches of their run; one from before the run is not taken for it");
	rp_drop(l.text);

	/* more than there is room for, and none */
	static char many[60000];
	int n = 0;
	for (int k = 0; k < 12; k++) {
		n += wsprintfA(many + n, "%02d:00:00.000 [1] ==== RoN-Fix core v37, pid %d\r\n", k, 100 + k);
		for (int m = 0; m < 3; m++)
			n += wsprintfA(many + n, "%02d:%02d:00.000 [1] GAMEPLAY session set-up: loading x (no other player: y)\r\n", k, 10 + 10 * m);
	}
	rt_put(L"ronfix-net.log", many);
	rp_open(&l, 0);
	ok = l.runs == RP_RUNS && l.run[7].pid == 111 && l.run[0].pid == 104 && l.ms == RP_MOMENTS && l.m[RP_MOMENTS - 1].what == RP_MENU && l.m[RP_MOMENTS - 2].run == 7;
	for (int k = 0; ok && k < l.ms - 1; k++)
		ok = l.m[k].at >= l.run[l.m[k].run].at && l.m[k].stop <= l.run[l.m[k].run].end && l.m[k].stop > l.m[k].at && !l.m[k].day;
	check(ok, "report: of a long log the newest runs and matches; without a date there is only the time");
	rp_words(&l.m[RP_MOMENTS - 2], eve, w);
	check(!lstrcmpW(w, L"11:30, match against the computer"), "report: in words without a day");
	rp_drop(l.text);
	rt_put(L"ronfix-net.log", "rubbish\r\n\r\n12:\r\n");
	int none = rp_open(&l, &c) && !l.runs && !l.ms && rp_first(&l, RP_GONE) == -1;
	rp_drop(l.text);
	WCHAR p[MAX_PATH];
	wjoin(p, MAX_PATH, gdir, L"ronfix-net.log", 0);
	DeleteFileW(p);
	check(none && !rp_open(&l, &c) && l.error == ERROR_FILE_NOT_FOUND && !l.text, "report: a log without a run, and no log");
}

/* the line more behind the line behind */
static void rp_put_in(char *t, const char *behind, const char *more)
{
	int at = rp_find(t, (DWORD)lstrlenA(t), behind), n = lstrlenA(more);
	if (at < 0)
		return;
	at += lstrlenA(behind);
	for (int k = lstrlenA(t); k >= at; k--)
		t[k + n] = t[k];
	copy(t + at, more, (DWORD)n);
}
/* where in the report its part name begins, and where it ends; 0 = it is not there */
static int rt_part(const char *name, int *end)
{
	char h[60];
	int k = wsprintfA(h, "\nfile %s ", name), at = rp_find(up_buf, up_len, h), n = 0;
	if (at < 0)
		return 0;
	const char *d = up_buf + at + k;
	while (*d >= '0' && *d <= '9')
		d++;
	for (d++; *d >= '0' && *d <= '9'; d++)
		n = n * 10 + (*d - '0');
	at = (int)(d + 1 - up_buf);
	*end = at + n;
	return at;
}
static int rt_part_has(const char *name, const char *w)
{
	int e = 0, at = rt_part(name, &e);
	return at && rp_find(up_buf + at, (DWORD)(e - at), w) >= 0;
}

static __attribute__((noinline)) void test_report_send(void)
{
	static struct rp_log l;
	static struct cl_list c;
	static char t[1500000];
	static WCHAR url[300], old[300], p[MAX_PATH], key[40], keyw[40], ini_was[MAX_PATH], aside[MAX_PATH];
	static char gd8[MAX_PATH * 3], line[200];
	int missing = 0, number = 0, n;
	if (!GetEnvironmentVariableW(L"RONFIX_TEST_LOGS", url, 280)) {
		check(0, "report: RONFIX_TEST_LOGS not set (the runner needs node)");
		return;
	}
	n = lstrlenW(url) - 6; /* .../v1/upload -> .../v1/report */
	lstrcpyW(old, url), lstrcpyW(url + n, L"report"), lstrcpyW(old + n, L"nothing");
	wjoin(p, MAX_PATH, gdir, L"ronfix-update.log", 0);
	narrow(gdir, gd8, sizeof gd8);
	rt_put(L"ronfix.ini", "; a comment\r\n[match]\r\n  WaitLines=1  \r\n\r\n[update]\r\nUrl=http://somewhere/\r\nFolder=C:\\Users\\x\r\n# no\r\nLast=1");
	copy(ini_was, ini, sizeof ini_was);
	wjoin(ini, MAX_PATH, gdir, L"ronfix.ini", 0);
	rt_put(L"ronfix-ids.txt", "PlayerOne\r\nplayertwo x\r\n1A2B3C4D5E6F7081\r\nNobody Here\r\nPlayerOne\r\n");
	lstrcpyA(t, rt_net);
	wsprintfA(t + lstrlenA(t), "00:41:00.000 [12] read %sronfix.ini\r\n", gd8);
	rp_put_in(t, "19:58:01.000 [11] NET something at the start\r\n", "19:58:02.000 [11] PROBE ping location ready (age 3 s): abc=12+3,def=40+4\r\n");
	rt_put(L"ronfix-net.log", t);
	zero(&c, sizeof c);
	struct cl_crash a = { rt_utc(2026, 12, 24, 20, 31), 0, 0xc0000005u, 0x1234, 4711, "riseofnations.exe" };
	cl_add(&c, &a);
	rp_open(&l, &c);

	/* the online match of the second run: only that run, and only up to the recording */
	struct rp_ask q = { RP_LAG, "menu", &l.m[2], L"playerone made it lag\r\nsince minute 5 \x00e4", "windows: 11\nmemory: 16 GB\n", &c, 30, "" };
	int made = rp_new_key(q.key) && lstrlenA(q.key) == 32 && rp_build(&l, &q, &missing);
	check(made && !missing && l.m[2].what == RP_ONLINE && rt_built_has("when 2026-12-24 23:50:00 online\n") && rt_built_has("kind lag\nfrom menu\n") &&
	          rt_built_has("core v37, pid 4712") && rt_built_has("REPORT mark 1") && !rt_part_has("ronfix-net.log", "pid 4711\r") && !rt_built_has("(a recording") && !rt_built_has("last line"),
	      "report: the run it is about, up to the end of the match");
	check(rt_part_has("before.log", "pid 4711\r") && rt_part_has("before.log", "SOUND shutdown") && !rt_part_has("before.log", "pid 4712"), "report: the run before it goes along, as that one crashed");
	check(rt_built_has("PROBE ping location ready........") && !rt_built_has("abc=12") && !rt_built_has("def="), "report: where this PC is never goes along");
	check(rt_built_has("id PlayerOne\n") && !rt_built_has("Nobody Here") && !rt_built_has("id playertwo") && !rt_built_has("id 1A2B"), "report: of the names met only those that occur in it");
	check(rt_built_has("[match]\nWaitLines=1\n[update]\nLast=1\n") && !rt_built_has("somewhere") && !rt_built_has("comment") && !rt_built_has("Folder"),
	      "report: the settings, without comments, addresses and folders");
	check(rt_built_has("[4712] installed release 30") && !rt_built_has("[4711] installed") && !rt_built_has("2026-10-01"), "report: the updater's log from the start of that run on");
	check(rt_built_has("memory: 16 GB") && rt_built_has("riseofnations.exe"), "report: this PC and Windows' list of crashes");

	/* no network: it is kept, and goes later by one click */
	CreateDirectoryW((wjoin(p, MAX_PATH, gdir, L"ronfix", 0), p), NULL);
	WritePrivateProfileStringW(L"report", L"Url", L"http://127.0.0.1:9/v1/report", ini);
	int before = rp_waiting(key), kept = rp_keep(q.key);
	widen(q.key, keyw, 40);
	enum rp_sent s1 = rp_post(up_buf, up_len, &number);
	rp_done(keyw, s1, number);
	check(!before && kept && s1 == RP_NO_NET && !number && rp_waiting(key) == 1 && !lstrcmpW(key, keyw), "report: no network: it is kept");
	WritePrivateProfileStringW(L"report", L"Url", old, ini);
	enum rp_sent s2 = rp_send_kept(key, &number);
	check(s2 == RP_NO_SERVER && rp_waiting(key) == 1, "report: a server that knows no reports yet: it is kept");
	WritePrivateProfileStringW(L"report", L"Url", url, ini);
	enum rp_sent s3 = rp_send_kept(key, &number);
	int first = number;
	rt_stored();
	check(s3 == RP_SENT && first > 0 && !rp_waiting(key) && rt_there(L"ronfix\\reports\\sent.txt"), "report: sent later: it gets a number and does not wait any more");
	check(contains(rt_dump, "made it lag") && contains(rt_dump, "WaitLines=1") && contains(rt_dump, "session set-up") &&
	          !contains(rt_dump, "PlayerOne") && !contains(rt_dump, "playerone") && contains(rt_dump, "P-"),
	      "report: the server has it, and no name in it, however the player wrote it");
	check(contains(rt_dump, "before.log") && contains(rt_dump, "pid 4711"), "report: the server took the part about the run before");
	enum rp_sent s4 = rp_post(up_buf, up_len, &number);
	check(s4 == RP_SENT && number == first, "report: the same one sent again keeps its number");

	/* a file of a kept report that broke: refused, never offered again, but still there */
	wjoin(p, MAX_PATH, gdir, L"ronfix\\reports\\0123456789abcdef0123456789abcdef.txt", 0);
	write_file(p, "ronfix-report 1\nrubbish\n", 24);
	int one = rp_waiting(key);
	enum rp_sent s5 = rp_send_kept(key, &number);
	check(one == 1 && s5 == RP_REFUSED && !rp_waiting(key) && rt_there(L"ronfix\\reports\\0123456789abcdef0123456789abcdef.refused.txt"), "report: a broken one is refused and put aside");
	rp_drop(l.text);

	/* the run as a whole, long: its beginning, the newest part, and no name of its own replaced by the folder's */
	n = wsprintfA(t, "10:00:00.000 [1] ==== RoN-Fix core v37, pid 99\r\n10:00:01.000 [1] read %sronfix.ini\r\n", gd8);
	for (int k = 0; n < 1400000; k++)
		n += wsprintfA(t + n, "10:%02d:%02d.000 [1] line %d of a long evening ................\r\n", k / 1000, k % 60, k);
	n += wsprintfA(t + n, "11:59:00.000 [1] NET - player left: PlayerOne\r\n");
	rt_put(L"ronfix-net.log", t);
	rp_open(&l, 0);
	struct rp_ask q2 = { RP_OTHER, "app", &l.m[0], L"", 0, 0, 30, "" };
	made = rp_new_key(q2.key) && rp_build(&l, &q2, &missing);
	int at = rp_find(up_buf, up_len, "file ronfix-net.log 0 "), len = 0;
	for (const char *d = up_buf + at + 22; at >= 0 && *d >= '0' && *d <= '9'; d++)
		len = len * 10 + (*d - '0');
	check(!rt_built_has("file before.log") && !rt_built_has("file files.txt") && !rt_built_has("file game.txt"), "report: no part for what there is not");
	check(made && !missing && l.ms == 1 && len > 1000000 && len <= 1048576 && rt_built_has("read <game>\\ronfix.ini") && rt_built_has("line 5 of") && rt_built_has(" bytes left out ...]") &&
	          !rt_built_has("line 3000 of") && rt_built_has("player left: PlayerOne") && !rt_built_has("file said.txt"),
	      "report: a run longer than 1 MB: its first lines and the newest part");
	enum rp_sent s6 = rp_post(up_buf, up_len, &number);
	rt_stored();
	check(s6 == RP_SENT && number == first + 1 && !contains(rt_dump, "PlayerOne"), "report: the longest one there can be is taken by the server");

	/* the list of names is locked: no log goes along, the rest does */
	wjoin(p, MAX_PATH, gdir, L"ronfix-ids.txt", 0);
	HANDLE f = CreateFileW(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
	q2.said = L"hello", q2.when = &l.m[0];
	rp_new_key(q2.key);
	made = rp_build(&l, &q2, &missing);
	CloseHandle(f);
	check(made && (missing & RP_NO_NAMES) && !rt_built_has("ronfix-net.log") && !rt_built_has("ronfix-update.log") && rt_built_has("hello") && !rt_built_has("\nid "),
	      "report: names that cannot be looked up: no log goes along");
	rp_drop(l.text);

	/* the log itself is locked */
	wjoin(p, MAX_PATH, gdir, L"ronfix-net.log", 0);
	f = CreateFileW(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
	int opened = rp_open(&l, 0);
	CloseHandle(f);
	q2.when = 0;
	made = rp_build(&l, &q2, &missing);
	check(!opened && l.error == ERROR_SHARING_VIOLATION && made && missing == RP_NO_LOG && rt_built_has("when unknown\n") && rt_built_has("hello"), "report: a locked log: the player's words still go");

	/* it cannot be kept: a file is where the folder should be */
	wjoin(p, MAX_PATH, gdir, L"ronfix\\reports", 0);
	wjoin(aside, MAX_PATH, gdir, L"ronfix\\reports-aside", 0);
	MoveFileW(p, aside);
	write_file(p, "x", 1);
	int cannot = !rp_keep(q2.key) && !rp_waiting(key);
	DeleteFileW(p), MoveFileW(aside, p);
	check(cannot && rp_keep(q2.key), "report: when it cannot be kept, that is said");

	/* ten a day */
	enum rp_sent s7 = RP_SENT;
	int sent = 2;
	for (; sent < 14 && s7 == RP_SENT; sent += s7 == RP_SENT) {
		rp_new_key(q2.key);
		rp_build(&l, &q2, &missing);
		s7 = rp_post(up_buf, up_len, &number);
	}
	check(s7 == RP_ENOUGH && sent == 10, "report: ten a day from one PC");
	wsprintfA(line, "(info) report: last number %d\r\n", first + 9);
	say(line);

	/* put the folder back as it was */
	static const WCHAR *const rm[] = { L"ronfix-net.log", L"ronfix-ids.txt", L"ronfix.ini", L"ronfix\\reports\\sent.txt", L"ronfix\\reports\\0123456789abcdef0123456789abcdef.refused.txt" };
	for (int k = 0; k < 5; k++)
		DeleteFileW((wjoin(p, MAX_PATH, gdir, rm[k], 0), p));
	while (rp_waiting(key) && rp_path(p, key, L".txt") && DeleteFileW(p)) {}
	RemoveDirectoryW((wjoin(p, MAX_PATH, gdir, L"ronfix\\reports", 0), p));
	copy(ini, ini_was, sizeof ini);
}

/* does t have w, whatever the capitals? */
static int rt_has_i(const char *t, const char *w)
{
	for (; *t; t++) {
		int k = 0;
		while (w[k] && lower_a(t[k]) == lower_a(w[k]))
			k++;
		if (!w[k])
			return 1;
	}
	return 0;
}
static __attribute__((noinline)) void test_report_facts(void)
{
	static char t[8000];
	static WCHAR p[MAX_PATH], mods[2000];
	static const char *const rules[] = { "balance.xml", "unitrules.xml", "buildingrules.xml", "craftrules.xml", "resourcerules.xml", "rules.xml" };
	struct rf_text o = { t, sizeof t, 0 };
	char v[100];
	int ok = 1;

	rf_pc(&o, gdir);
	check(rp_begins(t, sizeof t, "windows: 1") && contains(t, "\nprocessor: ") && contains(t, " threads\nmemory: ") && contains(t, "\nfree on the game's disk: ") && contains(t, "\npower: ") && contains(t, "\nnetwork: "),
	      "report: the facts about this PC");
	static const char *const who[] = { "USERNAME", "COMPUTERNAME", "USERDOMAIN" };
	for (int k = 0; k < 3; k++)
		if (GetEnvironmentVariableA(who[k], v, 100) > 3 && rt_has_i(t, v))
			ok = 0;
	check(ok && !contains(t, "\\") && !contains(t, ":\\"), "report: no name of the PC or its user in them, and no folder");
	for (char *c = t; *c; c++) /* one line of the test's output for each fact: a look at a runner's */
		if (c == t || c[-1] == '\n') {
			char line[260];
			int n = 0;
			while (c[n] && c[n] != '\n' && n < 200)
				line[n] = c[n], n++;
			line[n] = 0;
			say("(info) "), say(line), say("\r\n");
		}

	/* a folder with next to nothing */
	o.n = 0, t[0] = 0;
	rf_files(&o, gdir);
	check(contains(t, "riseofnations.exe: not there\n") && contains(t, "Data\\rules.xml: not there\n") && contains(t, "not all could be read") && !contains(t, "mods:") && !contains(t, "add-on"),
	      "report: files that are not there");
	/* ... and one with some of all */
	static const WCHAR *const dirs[] = { L"Data", L"ronfix", L"ronfix\\hires", L"mods" };
	for (int k = 0; k < 4; k++)
		CreateDirectoryW((wjoin(p, MAX_PATH, gdir, dirs[k], 0), p), NULL);
	for (int k = 0; k < 6; k++) {
		WCHAR n[40];
		widen(rules[k], n, 40);
		wjoin(p, MAX_PATH, gdir, L"Data\\", n);
		write_file(p, "abc", 3);
	}
	rt_put(L"riseofnations.exe", "abc"), rt_put(L"dxgi.dll", "abc"), rt_put(L"ronfix\\version.txt", "30 2.6\r\n"), rt_put(L"ronfix\\land.irl", "abc"), rt_put(L"ronfix\\presets.ini", "abc"),
	    rt_put(L"ronfix\\My Friend Bob.exe", "abc"), rt_put(L"ronfix\\Bob.exe", "abc"), rt_put(L"ronfix\\RoN-Fix.exe", "abc"), rt_put(L"ronfix\\hires\\a.dds", "abc"), rt_put(L"ronfix\\hires\\b.dds", "abc");
	lstrcpyW(mods, L"\xfeffID  MOD NAME            PRIORITY  ENABLED  LOCAL  TIMESTAMP  TIMESTAMP2  AUTHOR             WORKSHOPID\r\n"
	               L"0   \"A Patch Yes\"       1         No       No     0          0           76561198000000042  1111111111\r\n"
	               L"1   \"Bobs own maps\"     2         Yes      No     1700000000 1700000001  76561198000000043  2222222222\r\n"
	               L"2   \"Bobs \"very\" secret mod\"   3         Yes      Yes    5 5\r\n"
	               L"3   \"Bobs map pack with a title so long that every column behind it moves by yards 12345\" 4 Yes No 0 0 76561198000000044 3333333333\r\n"
	               L"4   \"Bobs mod without a number\" 5         Yes      No     0          0           76561198000000045\r\n"
	               L"5   \"Bobs number is his own\" 6            Yes      No     0          0           1  76561198000000046\r\n"
	               L"6   broken\r\n\r\n");
	wjoin(p, MAX_PATH, gdir, L"mods\\mod-status.txt", 0);
	write_file(p, (const char *)mods, (DWORD)lstrlenW(mods) * 2);
	o.n = 0, t[0] = 0;
	rf_files(&o, gdir);
	check(contains(t, "riseofnations.exe: 3 bytes, ba7816bf8f, 20") && contains(t, "ronfix\\version.txt: 30 2.6") && contains(t, "ronfix\\land.irl: 3 bytes, ba7816bf") && contains(t, "ronfix\\RoN-Fix.exe: 3 bytes, ba7816bf") && contains(t, "ronfix\\hires: 2 files, 0 KB\n"),
	      "report: the files with sizes and checksums, the packs too");
	check(contains(t, "a match is calculated: CHANGED (") && contains(t, "dxgi.dll: 3 bytes, ba7816bf8f, 20") && contains(t, ", not the game's: an add-on\n"), "report: changed rules files and another add-on are noted");
	check(!contains(t, "Bob") && !contains(t, "presets") && !contains(t, "Patch"), "report: a file IRoN does not know is not named, nor a mod");
	check(contains(t, "mods: 6 in the game's list, 5 on: 2222222222 (not from the Workshop) 3333333333 (not from the Workshop) (not from the Workshop)\nmods: 1 lines of the list could not be read\n") && !contains(t, "76561") && !contains(t, "00004") && !contains(t, "1111111111"), "report: how many mods are on, and which ones of the Workshop");
	wjoin(p, MAX_PATH, gdir, L"mods\\mod-status.txt", 0);
	write_file(p, "ID MOD NAME ENABLED", 19);
	o.n = 0, t[0] = 0;
	rf_files(&o, gdir);
	check(contains(t, "list of them cannot be read"), "report: a list of mods in another form");
	struct rf_text small = { t, 60, 0 };
	t[59] = 0, t[60] = 'x', t[61] = 0;
	rf_files(&small, gdir);
	check(small.n < 60 && lstrlenA(t) == small.n && t[60] == 'x', "report: no more than there is room for, in whole lines");
	static const WCHAR *const rm[] = { L"riseofnations.exe", L"dxgi.dll", L"ronfix\\version.txt", L"ronfix\\land.irl", L"ronfix\\presets.ini", L"ronfix\\My Friend Bob.exe", L"ronfix\\Bob.exe", L"ronfix\\RoN-Fix.exe", L"ronfix\\hires\\a.dds", L"ronfix\\hires\\b.dds",
		                               L"mods\\mod-status.txt", L"Data\\balance.xml", L"Data\\unitrules.xml", L"Data\\buildingrules.xml", L"Data\\craftrules.xml", L"Data\\resourcerules.xml", L"Data\\rules.xml" };
	for (unsigned k = 0; k < sizeof rm / sizeof *rm; k++)
		DeleteFileW((wjoin(p, MAX_PATH, gdir, rm[k], 0), p));
	for (int k = 3; k >= 0; k--) /* only the ones that are empty now */
		RemoveDirectoryW((wjoin(p, MAX_PATH, gdir, dirs[k], 0), p));

	/* the game's options: only the ones on the list, only numbers */
	rt_put(L"rise2.ini", "[RISE OF NATIONS]\r\nFullscreen=3\r\nVSync=C:\\Users\\bob\r\nWindowed Width=3840\r\nForce Profile Menu=1\r\nScenarioDirectory=.\\scenario\r\nAnti-Aliasing=-1\r\nWindowed Height=-\r\nSound Enabled=\r\n");
	wjoin(p, MAX_PATH, gdir, L"rise2.ini", 0);
	o.n = 0, t[0] = 0;
	rf_game(&o, p);
	DeleteFileW(p);
	check(!lstrcmpA(t, "Fullscreen=3\nWindowed Width=3840\nAnti-Aliasing=-1\n"), "report: the game's options, numbers only");
	check(rf_net_kind(6)[0] == 'c' && rf_net_kind(71)[0] == 'W' && rf_net_kind(243)[0] == 'm' && rf_net_kind(131)[0] == 's' && sizeof(struct rf_ifrow) >= 860, "report: cable, Wi-Fi or something else");
}

static __attribute__((noinline)) void test_report_crashed(void)
{
	static struct ronfix_crash c;
	WCHAR gd[MAX_PATH], in[MAX_PATH];
	copy(gd, gdir, sizeof gd), copy(in, ini, sizeof in);
	c.size = sizeof c;
	int none = ronfix_crashed(gd, 0xfffffff0u, &c), zero_pid = ronfix_crashed(gd, 0, &c);
	c.size = 4;
	check(!none && !zero_pid && !ronfix_crashed(gd, 4, &c) && !ronfix_crashed(gd, 4, 0), "report: a run Windows has no crash of, and a core of another version: nothing is asked");
	copy(gdir, gd, sizeof gd), copy(ini, in, sizeof in);
}

static void test_report(void)
{
	WCHAR p[MAX_PATH];
	if (!gdir[0]) {
		check(0, "report: no game folder (run via tools/run-thunk-tests.ps1)");
		return;
	}
	wjoin(p, MAX_PATH, gdir, L"ronfix-update.log", 0);
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL); /* the runner prints it after a failure */
	DWORD was = 0;
	static char log[300000];
	if (f != INVALID_HANDLE_VALUE) {
		ReadFile(f, log, sizeof log, &was, NULL);
		CloseHandle(f);
	}
	test_report_scan();
	test_report_send();
	test_report_facts();
	test_report_crashed();
	write_file(p, log, was);
}
