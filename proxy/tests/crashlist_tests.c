/* Unit tests for crashlist.c (the game's crashes from Windows' own list). Included by update_tests.c. The entries are made as Windows 11 and as
 * Windows 10 write them; test_crash_real asks this PC's real list when RONFIX_TEST_CRASHHOME names the game's folder. */
#define CT_GAME L"C:\\Games\\Rise of Nations\\"
static EVT_VARIANT ct_v[16];
static void ct_s(int k, const WCHAR *s) { ct_v[k].Type = EvtVarTypeString, ct_v[k].StringVal = s; }
static void ct_n(int k, DWORD n) { ct_v[k].Type = EvtVarTypeHexInt32, ct_v[k].UInt32Val = n; }
static void ct_crash(const WCHAR *module, const WCHAR *path)
{
	zero(ct_v, sizeof ct_v);
	ct_s(0, L"riseofnations.exe"), ct_s(1, L"0.2009.9.1500"), ct_s(2, L"6674863f"), ct_s(3, module), ct_s(4, L"0.0.0.0"), ct_s(5, L"667485a4");
	ct_s(6, L"c0000409"), ct_s(7, L"0002da71"), ct_n(8, 2736), ct_v[9].Type = EvtVarTypeHexInt64, ct_s(10, path), ct_s(11, L"C:\\Users\\Someone\\x.dll");
}
static int ct_log_has(const WCHAR *file, const char *want) /* how often */
{
	static char b[20000];
	DWORD got = 0;
	int n = 0, w = lstrlenA(want);
	HANDLE f = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return -1;
	ReadFile(f, b, sizeof b - 1, &got, NULL);
	CloseHandle(f);
	for (DWORD i = 0; i + (DWORD)w <= got; i++) {
		int k = 0;
		while (k < w && b[i + k] == want[k])
			k++;
		n += k == w;
	}
	return n;
}

static void test_crashlist(void)
{
	static WCHAR dir[MAX_PATH], state[MAX_PATH], log[MAX_PATH];
	static struct cl_list l;
	struct cl_crash c;
	char t[200];
	WCHAR gd[MAX_PATH], in[MAX_PATH];
	HANDLE was = ulog;
	copy(gd, gdir, sizeof gd), copy(in, ini, sizeof in);
	lstrcpyW(gdir, CT_GAME);

	/* one entry */
	ct_crash(L"ucrtbase.dll", L"c:\\games\\Rise of Nations\\RiseOfNations.exe");
	check(cl_read(1000, ct_v, 15, &c) && !c.hang && c.code == 0xC0000409 && c.at == 0x2DA71 && c.pid == 2736 && streq(c.module, "ucrtbase.dll"),
	      "crash list: an entry of Windows 11: file, position, error, process number; the folder in any case");
	ct_s(8, L"ab0");
	check(cl_read(1000, ct_v, 13, &c) && c.pid == 2736, "crash list: older Windows writes the process number as hexadecimal text");
	ct_crash(L"x.dll", L"D:\\copy\\riseofnations.exe");
	int other = cl_read(1000, ct_v, 15, &c);
	ct_crash(L"x.dll", CT_GAME L"notes.exe");
	int prog = cl_read(1000, ct_v, 15, &c);
	ct_crash(L"x.dll", CT_GAME L"patriots.exe");
	check(!other && !prog && cl_read(1000, ct_v, 15, &c), "crash list: only this folder's game (and its twin), no copy elsewhere, no other program");
	ct_crash(L"x.dll", CT_GAME L"riseofnations.exe");
	int cut = cl_read(1000, ct_v, 10, &c), kind = cl_read(1001, ct_v, 15, &c);
	ct_v[7].StringVal = L"12 34";
	int text = cl_read(1000, ct_v, 15, &c);
	ct_v[7].StringVal = L"123456789";
	int big = cl_read(1000, ct_v, 15, &c);
	ct_v[7].StringVal = 0;
	int none = cl_read(1000, ct_v, 15, &c);
	ct_v[7].StringVal = L"", none |= cl_read(1000, ct_v, 15, &c);
	ct_v[7].Type = EvtVarTypeString | EVT_VARIANT_TYPE_ARRAY, none |= cl_read(1000, ct_v, 15, &c);
	ct_v[10].StringVal = 0, none |= cl_read(1000, ct_v, 15, &c);
	check(!cut && !kind && !text && !big && !none, "crash list: an entry cut short, of another kind or with odd values gives nothing");
	ct_crash(L"C:\\Users\\Someone\\a b\x4e2d%s.dll", CT_GAME L"riseofnations.exe");
	int path = cl_read(1000, ct_v, 15, &c) && streq(c.module, "a_b__s.dll");
	ct_crash(L"a-module-name-that-is-much-longer-than-any-real-one-can-be.dll", CT_GAME L"riseofnations.exe");
	int len = cl_read(1000, ct_v, 15, &c) && lstrlenA(c.module) == 43;
	ct_crash(L"", CT_GAME L"riseofnations.exe");
	check(path && len && cl_read(1000, ct_v, 15, &c) && streq(c.module, "unknown"), "crash list: a file name only, never a folder (it could hold a person's name)");

	/* the line */
	zero(&c, sizeof c);
	c.when = 134424727728867375ull, c.code = 0x80000003, c.at = 0x43A80, c.pid = 69640, lstrcpyA(c.module, "d3dgl.dll");
	cl_line(&c, t);
	check(starts(t, "CRASH 2026-12-2") && streq(t + 22, ":52: d3dgl.dll+0x43a80, error 80000003 (pid 69640)"), /* the hour is this PC's */
	      "crash list: the line says when, where, which error, which process");
	ct_n(2, 36488), ct_s(5, CT_GAME L"riseofnations.exe");
	int hang = cl_read(1002, ct_v, 10, &c);
	cl_line(&c, t);
	check(hang && c.hang && c.pid == 36488 && starts(t, "HANG "), "crash list: a game that hung");

	/* from when on */
	ULONGLONG day = 86400ull * CL_SECOND, now = 1000 * day;
	check(cl_from(now, 0, 0) == now - 14 * day && cl_from(now, now - day, 0) == now - day && cl_from(now, now - 30 * day, 0) == now - 14 * day &&
	          cl_from(now, now - 5 * day, now - 2 * day) == now - 2 * day && cl_from(now, now + day, 0) == now - 14 * day,
	      "crash list: since the last one noted, since IRoN's log began, two weeks at most; a note from the future counts for nothing");

	/* the lines, never the same twice */
	GetTempPathW(MAX_PATH - 60, dir);
	wsprintfW(state, L"%sronfix-crash-%lu.ini", dir, GetCurrentProcessId());
	wsprintfW(log, L"%sronfix-crash-%lu.log", dir, GetCurrentProcessId());
	ulog = CreateFileW(log, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
	zero(&l, sizeof l), zero(&c, sizeof c);
	lstrcpyA(c.module, "m.dll");
	int nothing = cl_tell(&l, state);
	for (int k = 1; k <= 7; k++) {
		c.when = now + (ULONGLONG)k, c.at = (DWORD)k;
		cl_add(&l, &c);
	}
	int told = cl_tell(&l, state);
	check(!nothing && told == 5 && ct_log_has(log, "CRASH ") == 5 && ct_log_has(log, "+0x7,") == 1 && ct_log_has(log, "+0x3,") == 1 && ct_log_has(log, "+0x2,") == 0 &&
	          ct_log_has(log, "7 times since the last look; the last 5") == 1 && cl_seen(state, 0) == now + 7,
	      "crash list: seven crashes: the newest five are written, all seven are noted as seen");
	WritePrivateProfileStringW(L"crash", L"Seen", L"rubbish", state);
	int odd = cl_seen(state, 0) == 0;
	int kept = cl_tell(&l, L"Z:\\no\\such\\folder\\x.ini");
	check(odd && !kept && ct_log_has(log, "CRASH ") == 5, "crash list: where the note cannot be kept there is no line (or every start would repeat it)");
	CloseHandle(ulog);
	DeleteFileW(log), DeleteFileW(state);
	ulog = was;
	copy(gdir, gd, sizeof gd), copy(ini, in, sizeof in);
}

/* this PC's real list, for a look by hand: tools/crashlist-check.ps1. The lines and the note go to the scratch folder */
__declspec(dllexport) int __stdcall run_crash_check(const WCHAR *game, const WCHAR *scratch)
{
	WCHAR p[MAX_PATH];
	if (!wjoin(gdir, MAX_PATH, scratch, L"\\", 0) || !wjoin(ini, MAX_PATH, gdir, L"ronfix.ini", 0) || !wjoin(p, MAX_PATH, gdir, L"ronfix-update.log", 0))
		return -1;
	test_crash_home = game;
	ulog = CreateFileW(p, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	int r = crash_lines();
	CloseHandle(ulog);
	ulog = INVALID_HANDLE_VALUE, test_crash_home = 0;
	return r;
}
