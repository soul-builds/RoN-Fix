/* Unit tests for safestart.c: which starts count, when IRoN steps aside, and every way back. Included by thunk_test.c. A start here is ss_begin with a
 * made-up process number and clock in a scratch folder; st_dead says which of them Windows has in its list. The same with real crashes in
 * a private copy of the game: tools/bugs/safestart.py. */

static DWORD st_dead[16], st_pid;
static int st_dead_n, st_asked;
static ULONGLONG st_clock;
static WCHAR st_home[MAX_PATH], st_core[MAX_PATH], st_file[MAX_PATH];
static int st_crashed(DWORD pid, ULONGLONG at)
{
	(void)at;
	st_asked++;
	for (int k = 0; k < st_dead_n && k < 16; k++)
		if (st_dead[k] == pid)
			return 1;
	return 0;
}
static int st_there(void) { return GetFileAttributesW(st_file) != INVALID_FILE_ATTRIBUTES; }
static void st_put(const WCHAR *p, const char *t, int n)
{
	DWORD w;
	HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f != INVALID_HANDLE_VALUE)
		WriteFile(f, t, (DWORD)n, &w, NULL), CloseHandle(f);
}
/* the next start, a minute later; it stays open (killed, power cut) unless one of the two below says how it ended */
static enum ss_answer st_go(void)
{
	st_clock += 60 * SS_SECOND;
	return ss_begin(st_home, st_core, ++st_pid, st_clock, st_crashed);
}
static void st_crash(void) { st_dead[st_dead_n++ & 15] = st_pid; }
static int st_go_crash(void)
{
	int r = st_go();
	st_crash();
	return r;
}
static void st_new(void) { DeleteFileW(st_file), st_dead_n = 0, st_asked = 0; }
/* three crashes, and the start that steps aside */
static int st_aside(void)
{
	st_new();
	int on = st_go_crash() == SS_ON && st_go_crash() == SS_ON && st_go_crash() == SS_ON;
	return st_go() == SS_STEPS && on;
}
static unsigned char st_yes;
static unsigned char __cdecl st_quit(void) { return st_yes; }

static void test_safestart(void)
{
	DWORD n = GetTempPathW(MAX_PATH - 60, st_home);
	wsprintfW(st_home + n, L"ronfix-ss-%lu\\", GetCurrentProcessId());
	CreateDirectoryW(st_home, NULL);
	wsprintfW(st_core, L"%sronfix-core.dll", st_home);
	wsprintfW(st_file, L"%sronfix\\starts.txt", st_home);
	st_put(st_core, "one", 3);
	st_clock = 0x01dd000000000000ull, st_pid = 4000;

	/* nowhere to write it down */
	int on = 1;
	for (int k = 0; k < 6; k++)
		on &= st_go_crash() == SS_ON;
	check(on && !st_there(), "safe start: where a start cannot be written down, IRoN stays on");
	WCHAR p[MAX_PATH];
	wsprintfW(p, L"%sronfix", st_home);
	CreateDirectoryW(p, NULL);

	/* what never counts */
	st_new(), on = 1;
	for (int k = 0; k < 8; k++)
		on &= st_go() == SS_ON && st_there(), ss_lived(), on &= !st_there();
	check(on && !st_asked, "safe start: starts that lived are struck out, and Windows is not even asked");
	st_new(), on = 1;
	for (int k = 0; k < 12; k++)
		on &= st_go() == SS_ON;
	check(on && st_asked, "safe start: a game that is killed twelve times in a row keeps IRoN");
	st_new(), on = 1;
	for (int k = 0; k < 12; k++)
		on &= (k % 3 ? st_go_crash() : st_go()) == SS_ON;
	check(on, "safe start: two crashes, a kill, two crashes, a kill ...: never three in a row");
	static const char half[] = "1 3 1dd00000", zeros[40] = "", other[] = "2 3 1 0 0 3 1 2 3 1 1 1 end\r\n", many[] = "1 3 1 0 0 4 1 2 3 1 1 1 end\r\n";
	st_new(), on = 1;
	for (int k = 0; k < 5; k++) { /* what a power cut leaves of the file */
		st_go_crash(), st_go_crash(), st_go_crash();
		k == 0 ? st_put(st_file, "", 0) : k == 1 ? st_put(st_file, half, sizeof half - 1) : k == 2 ? st_put(st_file, zeros, sizeof zeros)
		: k == 3 ? st_put(st_file, other, sizeof other - 1) : st_put(st_file, many, sizeof many - 1);
		on &= st_go() == SS_ON && ss_now.n == 1;
	}
	check(on, "safe start: a file that is empty, cut off, all zeros or from another version counts as none");

	/* stepping aside */
	check(st_aside() && ss_now.aside == st_clock && ss_now.n == 1, "safe start: the start after three crashes in a row steps aside, none before it");
	st_new();
	on = st_go_crash() == SS_ON && st_go() == SS_ON && st_go_crash() == SS_ON && st_go_crash() == SS_ON && st_go_crash() == SS_ON;
	check(on && st_go() == SS_STEPS, "safe start: with a kill among them it takes three more");
	st_new();
	on = st_go_crash() == SS_ON && st_go_crash() == SS_ON && st_go() == SS_ON;
	ss_lived();
	on &= st_go_crash() == SS_ON && st_go_crash() == SS_ON && st_go() == SS_ON;
	check(on, "safe start: a start that lived ends the count");
	st_new(), st_go_crash(), st_go_crash(), st_go_crash();
	SetFileAttributesW(st_file, FILE_ATTRIBUTE_READONLY);
	on = st_go() == SS_ON;
	SetFileAttributesW(st_file, FILE_ATTRIBUTE_NORMAL);
	check(on, "safe start: what cannot be written down is not done");

	/* the ways back */
	on = st_aside() && st_go() == SS_STAYS && st_go() == SS_STAYS;
	ss_lived();
	check(on && st_there() && st_go() == SS_STAYS && st_go() == SS_STAYS, "safe start: it stays aside, also after a good game without IRoN");
	st_put(st_core, "other", 5);
	check(st_go() == SS_ON && !ss_now.aside && ss_now.n == 1, "safe start: another core file, from an update, is on at once");
	on = st_aside();
	st_clock += SS_ASIDE_FOR;
	on &= st_go() == SS_ON_AGAIN;
	ss_lived();
	check(on && !st_there() && st_go_crash() == SS_ON && st_go_crash() == SS_ON && st_go_crash() == SS_ON && st_go() == SS_STEPS,
	      "safe start: after half a day IRoN tries again; when that start lives all is forgotten");
	on = st_aside();
	st_clock += SS_ASIDE_FOR;
	on &= st_go_crash() == SS_ON_AGAIN && st_go() == SS_STEPS;
	st_clock += SS_ASIDE_FOR;
	check(on && st_go() == SS_ON_AGAIN && st_go() == SS_ON && st_go_crash() == SS_ON && st_go() == SS_STEPS, "safe start: when that start crashes too, one crash is enough; a kill is not");
	on = st_aside();
	st_clock -= 2 * SS_ASIDE_FOR;
	check(on && st_go() == SS_ON_AGAIN, "safe start: a clock that was set back does not keep IRoN out");
	st_aside(), st_crash();
	on = st_go_crash() == SS_STAYS && st_go_crash() == SS_STAYS && st_go() == SS_ON_NOT_US;
	check(on && !ss_now.aside && !ss_now.again, "safe start: three crashes without IRoN: it was not IRoN, which is back");
	on = st_go_crash() == SS_ON;
	check(on && st_go() == SS_ON, "safe start: ... and it takes three crashes again");

	/* which answer of Windows is a proof */
	static struct rm_crash c; /* static: no memset (no CRT) */
	c.when = 5000 * SS_SECOND;
	on = ss_proof(&c, 5000 * SS_SECOND) && ss_proof(&c, 4980 * SS_SECOND) && !ss_proof(&c, 5001 * SS_SECOND) && !ss_proof(&c, 4000 * SS_SECOND);
	c.hang = 1;
	check(on && !ss_proof(&c, 4980 * SS_SECOND), "safe start: a crash of that very start counts; one before it, one long after it and a hang do not");

	/* numbers there and back */
	struct ss_state a, b;
	char t[400];
	ss_fresh(&a, 700000, 0x01dd7654fedcba98ull);
	a.aside = 0xffffffffffffffffull, a.again = 1, a.n = 3, a.pid[0] = 0xffffffff, a.at[2] = 0x100000000ull;
	int len = ss_text(&a, t), same = len < 300 && ss_parse(t, &b);
	for (int k = 0; k < SS_FIELDS; k++)
		same &= ((ULONGLONG *)&a)[k] == ((ULONGLONG *)&b)[k];
	check(same && !ss_parse("", &b), "safe start: what is written is what is read");

	/* the player's own way out */
	void *quit_was = vm_quit_orig;
	int quitting_was = vm_quitting;
	vm_quit_orig = (void *)st_quit, vm_quitting = 0;
	st_new(), st_go();
	st_yes = 0, on = !vm_quit_asked() && st_there();
	st_yes = 1, on &= vm_quit_asked() && !st_there();
	check(on, "safe start: quitting from the main menu strikes the start out, changing one's mind does not");
	vm_quit_orig = quit_was, vm_quitting = quitting_was;

	st_new();
	DeleteFileW(st_core);
	RemoveDirectoryW(p);
	RemoveDirectoryW(st_home);
	ss_open = 0, ss_dir[0] = ss_path[0] = 0;
}
