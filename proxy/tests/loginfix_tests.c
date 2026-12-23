/* Unit tests for loginfix.c (a login error that comes when nobody waits for it any more). Included by thunk_test.c after
 * joinfix_tests.c (jf_put). A fake exe image holds the checked bytes of the installed riseofnations.exe at their places; the
 * game's functions are fakes that do what the game's do: the wait keeps a text on its own stack and starts a login, the login
 * keeps a copy of the error callback for as long as it likes. */

static unsigned char *lgt_exe;
static unsigned char *lgt_at(unsigned va) { return lgt_exe + (va - 0x400000u); }
static struct { void *impl[2]; } lgt_kept[4];     /* copies of the callback, as Steam's ticket object and the login keep them */
static int lgt_logins, lgt_tickets, lgt_now, lgt_got; /* lgt_got: characters written into the running wait's text */
static void *lgt_text;
static int lgt_state(void) { return lgt_now; }
static void THISCALL lgt_write(void *impl, void *text) { *(int *)((void **)impl)[1] = *(int *)text, lgt_got++; }
static void THISCALL lgt_ticket(void *auth, const int *msg) { (void)auth, (void)msg, lgt_tickets++; }
static void __stdcall lgt_start(void *ok, unsigned char *error)
{
	(void)ok;
	void **impl = *(void ***)(error + 0x24);
	lgt_kept[lgt_logins].impl[0] = impl[0], lgt_kept[lgt_logins].impl[1] = impl[1]; /* the class copies its one value */
	lgt_logins++;
}
static void lgt_fail(int login) /* the login's answer: failed */
{
	int text = 1000 + login;
	lg_error(lgt_kept[login].impl, &text);
}
static int lgt_fail_inside = -1, lgt_seen;
static void THISCALL lgt_wait(void *menu)
{
	volatile int text = 0;
	unsigned char ok[0x28] = {0}, error[0x28] = {0};
	void **impl = (void **)error;
	(void)menu;
	impl[0] = lg_at(LG_TABLE), impl[1] = (void *)&text, *(void **)(error + 0x24) = impl;
	lgt_text = (void *)&text;
	lg_start(ok, error);
	if (lgt_fail_inside >= 0)
		lgt_fail(lgt_fail_inside);
	lgt_seen = text;
}
static void lgt_image(void)
{
	static const struct { unsigned va; const char *hex; } b[] = {
		{ 0x59E2F0, "558bec6aff68714aa80064a100000000" }, { 0x59E172, "e879010000e8442c4900" }, { 0x59E860, "558bec6aff68144ba80064a1" },
		{ 0x45A438, "8b4610" }, { 0x45A45E, "c745c8" }, { 0x45A465, "8945cc" }, { 0x45A4AA, "8bc1508d45a050e8aa431400" },
		{ 0x45B110, "558bec8b550883c104e8820c00005dc20400" }, { 0x4F6F30, "558bec83c1e05de9e4515300" },
		{ 0xA2C120, "558bec8b4508c6413c008378040175248379640074" },
	};
	for (unsigned i = 0; i < sizeof b / sizeof *b; i++)
		jf_put(lgt_at(b[i].va), b[i].hex);
	*(void **)lgt_at(0x45A461) = lgt_at(0xB3ED00), *(void **)lgt_at(0xB3ED08) = lgt_at(0x45B110);
}

static void test_loginfix(void)
{
	unsigned char *save = exe_base;
	lgt_exe = VirtualAlloc(NULL, 0xB00000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	check(lgt_exe != 0, "late-login fix: test image allocated");
	if (!lgt_exe)
		return;
	exe_base = lgt_exe;

	/* 1. any other code in one of the checked places: nothing is written */
	static const unsigned flip[] = {0x59E2F0, 0x59E173, 0x59E862, 0x45A439, 0x45A45F, 0x45A462, 0x45A466, 0x45A4AC, 0x45A4B3, 0x45B115, 0x45B11A, 0x4F6F33, 0x4F6F39, 0xA2C126, 0xB3ED08};
	int refused = 1;
	for (unsigned i = 0; i < sizeof flip / sizeof *flip; i++) {
		lgt_image();
		lgt_at(flip[i])[0] ^= 0x41;
		int r = lg_install_at();
		if (r != 0 || *(int *)lgt_at(0x59E173) != (flip[i] == 0x59E173 ? 0x179 ^ 0x41 : 0x179) || *(int *)lgt_at(0x4F6F38) != (flip[i] == 0x4F6F39 ? 0x5351E4 ^ 0x4100 : 0x5351E4) ||
		    (flip[i] != 0xB3ED08 && *(void **)lgt_at(0xB3ED08) != lgt_at(0x45B110)))
			refused = 0;
		lgt_at(flip[i])[0] ^= 0x41;
	}
	check(refused, "late-login fix: one changed byte in any of the 15 checked places and nothing is written");

	/* 2. the known code: two calls, one class slot and one jump lead to IRoN */
	lgt_image();
	int done = lg_install_at();
	unsigned char *w = lgt_at(0x59E172), *s = lgt_at(0x45A4B1), *j = lgt_at(0x4F6F37);
	check(done == 1 && w + 5 + *(int *)(w + 1) == (unsigned char *)(void *)lg_wait && s + 5 + *(int *)(s + 1) == (unsigned char *)(void *)lg_start && s[0] == 0xE8 &&
	          j[0] == 0xE9 && j + 5 + *(int *)(j + 1) == (unsigned char *)(void *)lg_ticket && *(void **)lgt_at(0xB3ED08) == (void *)lg_error &&
	          lg_wait_orig == lgt_at(0x59E2F0) && lg_start_orig == lgt_at(0x59E860) && (void *)lg_error_orig == lgt_at(0x45B110) && (void *)lg_ticket_orig == lgt_at(0xA2C120),
	      "late-login fix: the wait, the login's start, the error callback and Steam's ticket message go through IRoN, the game's own kept");
	lg_wait_orig = (void *)lgt_wait, lg_start_orig = (void *)lgt_start, lg_error_orig = lgt_write, lg_ticket_orig = lgt_ticket, lg_state = lgt_state;

	/* 3. an error while the game waits arrives as before */
	int menu = 0;
	lgt_logins = lgt_got = 0, lgt_fail_inside = 0;
	lg_wait(&menu);
	check(lgt_got == 1 && lgt_seen == 1000 && !lg_text && !lg_waiting && (unsigned)(UINT_PTR)lgt_kept[0].impl[1] != (unsigned)(UINT_PTR)lgt_text && ((unsigned)(UINT_PTR)lgt_kept[0].impl[1] & 1),
	      "late-login fix: a failure during the wait reaches the game's text; the login keeps a number, not the address");
	/* 4. the same callback once more after the wait: dropped (the crash) */
	cap_clear();
	lgt_fail(0);
	check(lgt_got == 1 && count_of("late error is dropped") == 1, "late-login fix: the same error after the wait has ended is dropped and logged");
	/* 5. an old login's error during a new wait is not taken for the new one's; the new one's own still arrives */
	lgt_logins = 1, lgt_got = 0, lgt_fail_inside = 0;
	lg_wait(&menu);
	int old = lgt_got == 0 && lgt_seen == 0;
	lgt_fail_inside = 2;
	lg_wait(&menu);
	check(old && lgt_got == 1 && lgt_seen == 1002, "late-login fix: an old login's error does not end a new wait, its own does");
	/* 6. a wait that ends well (or starts no login) leaves nothing behind */
	lgt_logins = 3, lgt_got = 0, lgt_fail_inside = -1;
	lg_wait(&menu);
	lgt_fail(3), lgt_fail(1);
	check(lgt_got == 0 && !lg_text, "late-login fix: logged in, the wait over, then a failure: dropped");
	/* 7. Steam's ticket message */
	static unsigned char auth[0x98];
	int msg[2] = {7, 1}, t1, t2, t3;
	lgt_tickets = 0;
	auth[0x3C] = 1, lgt_now = 2, lg_ticket(auth, msg), t1 = lgt_tickets; /* asked for: always the game's */
	auth[0x3C] = 0, lgt_now = 0, lg_ticket(auth, msg), t2 = lgt_tickets; /* not asked for, no login: the game's, as before */
	cap_clear();
	lgt_now = 1, lg_ticket(auth, msg), lgt_now = 2, lg_ticket(auth, msg), t3 = lgt_tickets;
	check(t1 == 1 && t2 == 2 && t3 == 2 && count_of("nobody had asked for") == 2, "late-login fix: a ticket nobody asked for is ignored only while logged in or logging in");

	exe_base = save, lg_wait_orig = lg_start_orig = 0, lg_text = 0;
	VirtualFree(lgt_exe, 0, MEM_RELEASE);
}
