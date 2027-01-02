/* The lines for problem reports (runwatch.c). Included by thunk_test.c. The clock is made up; the stack looked at is this test's own. */
static __attribute__((noinline)) unsigned rwt_here(void) { return (unsigned)(UINT_PTR)__builtin_return_address(0); }
static int rwt_has(const char *t, const char *w, int front) /* w is in t, front: at its beginning */
{
	for (; *t; t++) {
		int k = 0;
		while (w[k] && t[k] == w[k])
			k++;
		if (!w[k])
			return 1;
		if (front)
			break;
	}
	return 0;
}
static void rwt_u32(unsigned va, unsigned v) { *(unsigned *)(exe_base + (va - 0x400000u)) = v; }

static __attribute__((noinline)) void rwt_faults(unsigned me)
{
	volatile unsigned st[64]; /* a made-up stack, on the real one */
	static CONTEXT c;
	EXCEPTION_RECORD r;
	EXCEPTION_POINTERS e = { &r, &c };
	char a[80], line[200];
	unsigned code = (unsigned)(UINT_PTR)exe_base + 0x1BD267, own = (unsigned)(UINT_PTR)rw_look, k32 = (unsigned)(UINT_PTR)GetProcAddress(GetModuleHandleA("kernel32.dll"), "Sleep");
	for (int k = 0; k < 64; k++)
		st[k] = k & 1 ? (unsigned)k : (unsigned)(UINT_PTR)&st[k];
	st[7] = me;
	check(rw_returns(me) && !rw_returns(0) && !rw_returns(6) && !rw_returns(0x10003) && !rw_returns((unsigned)(UINT_PTR)st) && !rw_returns((unsigned)(UINT_PTR)cap) && !rw_returns(0xFFFFFFFFu),
	      "run watch: a return address is code right behind a call, nothing else is");
	rw_name(a, code);
	int n1 = !lstrcmpA(a, "005bd267");
	rw_name(a, own);
	int n2 = rwt_has(a, "thunk_test.dll+", 1);
	rw_name(a, k32);
	int n3 = rwt_has(a, "KERNEL32.dll+", 1);
	rw_name(a, 0x18);
	check(n1 && n2 && n3 && !lstrcmpA(a, "+18"), "run watch: the game's code as in the decompile, other files by their name, and no file at all");

	zero(&c, sizeof c), zero(&r, sizeof r);
	c.Esp = (DWORD)(UINT_PTR)st;
	r.ExceptionCode = 0xE06D7363, r.ExceptionAddress = (void *)(UINT_PTR)code;
	cap_clear();
	int s = rw_fault(&e) == EXCEPTION_CONTINUE_SEARCH;
	r.ExceptionCode = EXCEPTION_BREAKPOINT;
	s = s && rw_fault(&e) == EXCEPTION_CONTINUE_SEARCH && !cap_n;
	r.ExceptionCode = EXCEPTION_ACCESS_VIOLATION, r.NumberParameters = 2, r.ExceptionInformation[0] = 0, r.ExceptionInformation[1] = 0x18;
	s = s && rw_fault(&e) == EXCEPTION_CONTINUE_SEARCH;
	rw_name(a, me);
	wsprintfA(line, "Calls: %s", a);
	check(s && count_of("RUN fault c0000005 (reads 00000018) at 005bd267 in a thread, frame 0;") == 1 && count_of(line) == 1, "run watch: a fault is noted with its place and the calls before it, a program's own signals are not, and it goes on to the others");
	s = rw_fault(&e) == EXCEPTION_CONTINUE_SEARCH;
	check(s && count_of("RUN fault") == 1, "run watch: the same place is noted once");
	rw_busy = 1, r.ExceptionAddress = (void *)(UINT_PTR)(code + 1);
	s = rw_fault(&e) == EXCEPTION_CONTINUE_SEARCH && count_of("RUN fault") == 1;
	rw_busy = 0;
	c.Esp = 4; /* the stack pointer is nonsense */
	r.ExceptionInformation[0] = 8;
	s = s && rw_fault(&e) == EXCEPTION_CONTINUE_SEARCH && count_of("(runs 00000018)") == 1 && count_of("Calls: not readable") == 1;
	c.Esp = (DWORD)(UINT_PTR)st;
	for (unsigned k = 2; k < 40; k++)
		r.ExceptionAddress = (void *)(UINT_PTR)(code + k), rw_fault(&e);
	check(s && count_of("RUN fault") == RW_FAULTS, "run watch: a fault while one is noted, a stack pointer that is nonsense, and not more than twelve places");
	cap_clear();
	rw_place[RW_FAULTS - 1].when -= 60000; /* a minute later */
	r.ExceptionAddress = (void *)(UINT_PTR)(code + 50), rw_fault(&e);
	r.ExceptionAddress = (void *)(UINT_PTR)(code + 51), rw_fault(&e);
	int later = count_of("RUN fault") == 1 && count_of("at 005bd299 in") == 1;
	rw_place[RW_FAULTS].when -= 60000, rw_place[0].when -= 600000; /* the first place again, ten minutes later */
	r.ExceptionAddress = (void *)(UINT_PTR)code, rw_fault(&e);
	check(later && count_of("RUN fault") == 2 && count_of("at 005bd267 in") == 1, "run watch: later on one a minute, and the same place again after ten minutes");
	for (unsigned k = 0; k < 40; k++) { /* round and round in the list of places */
		rw_place[(rw_faults - 1) % RW_PLACES].when -= 60000;
		r.ExceptionAddress = (void *)(UINT_PTR)(code + 100 + k), rw_fault(&e);
	}
	check(rw_faults == RW_FAULTS + 42, "run watch: more places than the list holds");
	rw_faults = 0;
	r.ExceptionCode = EXCEPTION_INT_DIVIDE_BY_ZERO, r.NumberParameters = 0;
	cap_clear();
	rw_fault(&e);
	check(count_of("RUN fault c0000094 at 005bd2f2") == 1, "run watch: a division by zero");
	rw_faults = 0;
}

/* memory that is gone between the question and the read */
static DWORD WINAPI rwt_ends(void *none) { return none ? 1 : 7; }
static __attribute__((noinline)) void rwt_gone(void)
{
	unsigned char *m = VirtualAlloc(0, 0x2000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	DWORD old;
	if (!m) {
		check(0, "run watch: memory for the test");
		return;
	}
	*(unsigned *)(m + 0xFFC) = 0x12345678;
	VirtualProtect(m + 0x1000, 0x1000, PAGE_NOACCESS, &old);
	cap_clear();
	int there = rw_peek(m + 0xFFC) == 0x12345678, closed = !rw_peek(m + 0x1000) && !rw_peek(m + 0xFFE);
	VirtualFree(m, 0, MEM_RELEASE);
	check(there && closed && !rw_peek(m) && !cap_n, "run watch: a read of memory that is gone gives nothing, no crash and no line");
}
/* the main thread has ended, the program has not */
static __attribute__((noinline)) void rwt_over(void)
{
	HANDLE was = rw_main, t = CreateThread(NULL, 0, rwt_ends, NULL, 0, NULL);
	if (!t || WaitForSingleObject(t, 10000)) {
		check(0, "run watch: a thread for the test");
		return;
	}
	cap_clear();
	rw_main = t;
	for (DWORD k = 0; k < 20; k++)
		rw_look(rw_w.look + 1000);
	rw_main = was, rw_w.over = 0;
	CloseHandle(t);
	check(count_of("RUN ") == 1 && count_of("RUN the game's main thread has ended (code 7), but the program is still there") == 1, "run watch: a game whose main thread has ended and that stays: one line, and it is left alone");
}

static __attribute__((noinline)) void rwt_match(void)
{
	static unsigned char set[0x600];
	unsigned char *s = set;
	rwt_u32(0xC061E8, 0), rwt_u32(0xE863E8, 0);
	cap_clear();
	rw_frame = 0, rw_new = 1, rw_setups = gs_setups;
	rw_tick(1000);
	rwt_u32(0xE863E8, 1);
	rw_tick(1010);
	int none = !cap_n; /* no settings record: nothing, and no crash */
	zero(set, sizeof set);
	rwt_u32(0xC061E8, (unsigned)(UINT_PTR)s);
	rwt_u32(0xE863E8, 0);
	rw_tick(1012);
	rwt_u32(0xE863E8, 7);
	rw_tick(1014);
	check(!cap_n, "run watch: nothing in the main menu, where the frame count is not 0 and nobody is in the match");
	*(unsigned *)(s + 0x10) = 4242424242u, *(unsigned *)(s + 0x20) = 0x20;
	s[0x25] = 44, s[0x26] = 3, s[0x2B] = 5, s[0x41] = 1;
	unsigned char *p = s + 0x74 + 2 * 0x8c;
	p[0] = 3, p[2] = 17, p[3] = 6, p[4] = 1, p[5] = 100, p[8] = 5;
	for (int k = 0; k < 40; k++) /* what comes behind: a name, and things that belong to a person */
		p[12 + k] = 'Q';
	s[0x74 + 3 * 0x8c + 2] = 9; /* a slot nobody is in */
	rwt_u32(0xE863E8, 0);
	rw_tick(1020);
	int wait = !cap_n; /* the count is back at 0: not yet */
	rwt_u32(0xE863E8, 1);
	rw_tick(1030);
	rwt_u32(0xE863E8, 2);
	rw_tick(1040);
	check(none && wait && count_of("MATCH settings: seed 4242424242, boxes 00000020, teams 0, map 44, size 3, ") == 1 && count_of(", rules 0, difficulty 5, town 0, ") == 1 && count_of(", mods 1\r\n") == 1 &&
	          count_of("MATCH players | 6: nation 17, team 1, flags 3, difficulty 5, handicap 100, plays 0\r\n") == 1,
	      "run watch: a match's settings once, when its first frame has run");
	check(count_of("Q") == 0 && count_of("nation 9") == 0, "run watch: no name and nothing behind it, and no slot without a player");
	gs_setups++;
	rw_tick(1050);
	int same = count_of("MATCH settings") == 1;
	rwt_u32(0xE863E8, 900); /* a saved game goes on at a later frame */
	rw_tick(1060);
	gs_setups--;
	check(same && count_of("MATCH settings") == 2, "run watch: a saved game that goes on later than the last match ended");
}

static __attribute__((noinline)) void rwt_loop(void)
{
	DWORD t = 5000000;
	zero(&rw_w, sizeof rw_w);
	rw_last = 0, rw_rounds = rw_longest = rw_slow[0] = rw_slow[1] = rw_slow[2] = 0;
	cap_clear();
	for (int k = 0; k < 61; k++, t += 1000) { /* a minute: 20 rounds a second, one second with a pause of 700 ms */
		for (int i = k == 30 ? 14 : 0; i < 20; i++)
			rw_tick(t + (DWORD)i * 50);
		rw_look(t + 990);
	}
	check(count_of("RUN minute: 20 rounds a second, longest pause 750 ms, 1 of 100 ms or more, 1 of 500, 0 of 2000; the game's memory: ") == 1 && count_of("RUN ") == 1, "run watch: a line a minute");
	cap_clear();
	DWORD last = rw_last;
	for (int k = 0; k < 58; k++, t += 1000)
		rw_look(t + 990);
	check(count_of("RUN stopped: the game's main loop has not come round for 10 s") == 1 && count_of("RUN stopped") == 1 && count_of("the outermost first: not readable") == 0, "run watch: after ten seconds without a round one line says so, with the calls");
	for (int k = 0; k < 10; k++, t += 1000)
		rw_look(t + 990);
	int two = count_of("RUN stopped") == 2 && count_of("round for 60 s") == 1;
	rw_tick(t);
	rw_look(t + 1);
	wsprintfA(cap + 20000, "comes round again after %lu s\r\n", (t - last) / 1000);
	check(two && count_of(cap + 20000) == 1, "run watch: another line after a minute, and one when it goes on");
	cap_clear();
	rw_tick(t + 100);
	rw_look(t + 1000);
	t += 3600000; /* the PC slept for an hour */
	rw_look(t);
	int slept = count_of("RUN the whole game stood still for 3599 s") == 1 && !count_of("RUN stopped");
	rw_look(t + 1000);
	rw_tick(t + 1500);
	rw_look(t + 2000);
	int quiet = !rw_longest && !rw_skip;
	rw_tick(t + 1600);
	rw_tick(t += 3600000); /* and again; this time the loop is quicker than the thread that watches */
	rw_look(t += 1);
	rw_look(t += 1000);
	check(slept && quiet && !count_of("RUN stopped") && !count_of("goes on") && rw_longest < 8000 && !rw_slow[2] && !rw_skip, "run watch: sleep mode is not taken for a freeze, nor for a long pause");
	cap_clear();
	for (int n = 0; n < 20; n++) { /* a game that stops for 11 s again and again (a menu whose loop does not come here) */
		rw_tick(t);
		for (int k = 0; k < 12; k++, t += 1000)
			rw_look(t + 1);
	}
	check(count_of("RUN stopped") == RW_STOPS - 1 && count_of("goes on") == RW_STOPS - 1, "run watch: twelve stops at most in one run of the game");
}

static __attribute__((noinline)) void test_runwatch(void)
{
	unsigned char *save_base = exe_base, *img = VirtualAlloc(0, EXE_IMAGESIZE, MEM_RESERVE, PAGE_NOACCESS);
	int save_ok = exe_ok;
	if (!img || !VirtualAlloc(img + 0x806000, 0x1000, MEM_COMMIT, PAGE_READWRITE) || !VirtualAlloc(img + 0xA86000, 0x1000, MEM_COMMIT, PAGE_READWRITE)) {
		check(0, "run watch: an image for the test");
		return;
	}
	exe_base = img, exe_ok = 1;
	cap_clear();
	rw_tick(1000);
	check(!rw_tib && !rw_last && !cap_n, "run watch: off: nothing at all");
	void *handler = AddVectoredExceptionHandler(0, rw_fault);
	rw_safe = handler != 0;
	rwt_faults(rwt_here());
	rwt_gone();
	rw_on = 1;
	rwt_match();
	check(rw_tib == (const NT_TIB *)NtCurrentTeb() && rw_main && rw_at > (const char *)rw_tib->StackLimit && rw_at < (const char *)rw_tib->StackBase, "run watch: the first round says which thread is the main one");
	rwt_loop();
	rwt_over();
	RemoveVectoredExceptionHandler(handler), rw_safe = 0;
	rw_on = 0, rw_tib = 0, rw_last = 0, exe_base = save_base, exe_ok = save_ok;
	CloseHandle(rw_main), rw_main = 0;
	VirtualFree(img, 0, MEM_RELEASE);
	cap_clear();
}
