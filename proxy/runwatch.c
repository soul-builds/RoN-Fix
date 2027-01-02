/* ------------------------------------------------------------------ how the game runs, for problem reports (IRoN 2.5.5; [telemetry] Run=1)
 * A player's report should say enough to find the cause (the user, 2026-12-29: "make sure it covers EVERYTHING we potentially need"). Four things the
 * log did not have. This PC only; nothing of the game is changed, stopped or written to, and no other player's PC needs it.
 *   MATCH settings / MATCH players   once per match: seed, options, check boxes; per slot nation, number, team, difficulty. No names (they come after
 *                                    these bytes in the slot and are never read). With them a match can be played again here.
 *   RUN minute                       once a minute: how often the game's main loop came round, its longest pauses, memory, processor
 *   RUN stopped / goes on            the loop has not come round for 10 s, 1 min, 5 min: a long load or a freeze. Whether its thread works or waits, and
 *                                    the calls it is in, as far as its stack shows them
 *   RUN fault                        a memory or processor fault: where, and the calls that led there. Windows' own list has only the place, and nothing when
 *                                    the player ends the game himself
 * Only addresses are written (code: the game's as in the decompile, others as file + offset; and the one a fault could not reach): no contents of the memory.
 * The thread that watches only sleeps, looks at the clock and reads memory that is this process's own; it never stops the main thread to look at it
 * (that is what protection programs take for an attack), so the calls of a freeze can have old ones among them.
 *
 * The records (the game's own symbols, sbl\rise.pdb): GameInfo at settings + 0x0C: seed +4, flags +0x14, 30 options from +0x18; Player, 8 x 0x8C at
 * settings + 0x44: flags +0x30, tribe, who, team, handicap, play, pauses, diff; the name comes at +0x40. */
enum { RW_FAULTS = 12, RW_PLACES = 32, RW_STOPS = 12, RW_CALLS = 28, RW_DEEP = 32768, RW_QUIET = 9 };
static int rw_on, rw_setups, rw_new = 1; /* rw_new: a match (a saved game, a recording) begins, its settings are not written yet */
static unsigned rw_frame;
static HANDLE rw_main;                /* the main thread, only to ask how long it has worked */
static const NT_TIB *rw_tib;          /* its stack's limits */
static const char *volatile rw_at;    /* where its stack stood in the last round */
static volatile DWORD rw_last;        /* when that was; 0 = no round yet */
static volatile LONG rw_skip;         /* the PC slept: the next round's pause is not the game's */
static volatile LONG rw_rounds, rw_longest, rw_slow[3]; /* since the last minute's line: rounds, longest pause, pauses of 100 ms / 500 ms / 2 s and more */

/* ---------------------------------------------------------------- addresses */
/* 4 bytes from a. Between asking Windows and reading, another thread can give the memory back: then the read faults, rw_fault sees that it was this one, and
 * goes on at rw_peek_no with 0 */
extern const char rw_peek_at[] __asm__("rw_peek_at"), rw_peek_no[] __asm__("rw_peek_no");
__attribute__((naked, noinline)) static unsigned rw_peek(const void *a)
{
	__asm__ volatile("movl 4(%esp), %eax\n"
	                 ".globl rw_peek_at\n"
	                 "rw_peek_at:\n\t"
	                 "movl (%eax), %eax\n\t"
	                 "ret\n"
	                 ".globl rw_peek_no\n"
	                 "rw_peek_no:\n\t"
	                 "xorl %eax, %eax\n\t"
	                 "ret\n");
}
/* the piece of memory a lies in; 1 = n bytes from there can be read (code: they are a program file's code). Asked anew every time: readable() may
 * remember an answer for a millisecond, which a fault can have made wrong */
static int rw_can(unsigned a, unsigned n, int code, MEMORY_BASIC_INFORMATION *mi)
{
	const DWORD exec = PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
	return a >= 0x10000 && a + n > a && VirtualQuery((const void *)(UINT_PTR)a, mi, sizeof *mi) && mi->State == MEM_COMMIT && !(mi->Protect & PAGE_GUARD) &&
	       (mi->Protect & (code ? exec : exec | PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY)) && (!code || mi->Type == MEM_IMAGE) &&
	       a + n - (unsigned)(UINT_PTR)mi->BaseAddress <= mi->RegionSize;
}
static unsigned rw_u32(unsigned a)
{
	MEMORY_BASIC_INFORMATION mi;
	return rw_can(a, 4, 0, &mi) ? rw_peek((const void *)(UINT_PTR)a) : 0;
}
/* could a be where a call comes back to? Then the bytes before it are a call: e8 and four bytes, or ff /2 of 2 to 7 bytes */
static int rw_returns(unsigned a)
{
	MEMORY_BASIC_INFORMATION mi;
	if (a < 0x10007 || !rw_can(a - 7, 7, 1, &mi))
		return 0;
	unsigned w[2] = { rw_peek((const void *)(UINT_PTR)(a - 7)), rw_peek((const void *)(UINT_PTR)(a - 4)) }; /* 7 bytes: the fourth is in both */
	unsigned char b[7];
	for (int k = 0; k < 7; k++)
		b[k] = (unsigned char)(k < 4 ? w[0] >> 8 * k : w[1] >> 8 * (k - 3));
	int yes = b[2] == 0xe8;
	for (int k = 0; k < 6; k++)
		yes |= b[k] == 0xff && (b[k + 1] & 0x38) == 0x10;
	return yes;
}
/* the game's code as 005bd267, as in the decompile; other files as name+offset; no file: +address */
static int rw_name(char *o, unsigned a)
{
	MEMORY_BASIC_INFORMATION mi;
	if (exe_base && a - (unsigned)(UINT_PTR)exe_base < EXE_IMAGESIZE)
		return wsprintfA(o, "%08x", a - (unsigned)(UINT_PTR)exe_base + 0x400000u);
	if (a < 0x10000 || !VirtualQuery((const void *)(UINT_PTR)a, &mi, sizeof mi) || mi.State != MEM_COMMIT || mi.Type != MEM_IMAGE)
		return wsprintfA(o, "+%x", a);
	/* the name the file gives itself in its list of exports: no question to Windows' loader, whose lock somebody may hold for ever by now */
	unsigned base = (unsigned)(UINT_PTR)mi.AllocationBase, pe = rw_u32(base + 0x3c), ex = pe && pe < 0x10000 ? rw_u32(base + pe + 0x78) : 0, at = ex ? rw_u32(base + ex + 12) : 0;
	int n = 0;
	if (at && rw_can(base + at, 32, 0, &mi))
		for (unsigned v = 0; n < 31; n++) {
			if (!(n & 3))
				v = rw_peek((const void *)(UINT_PTR)(base + at + (unsigned)n));
			char c = (char)(v >> 8 * (n & 3));
			if (c <= ' ' || c >= 127)
				break;
			o[n] = c;
		}
	return n + wsprintfA(o + n, n ? "+%x" : "file+%x", a - base);
}
/* the return addresses on a stack from lo to hi, at most RW_CALLS; down: from hi towards lo. *sum: the same for the same calls */
static int rw_calls(char *o, int cap, const char *lo, const char *hi, int down, unsigned *sum)
{
	int n = 0, seen = 0;
	const unsigned *a = (const unsigned *)(((UINT_PTR)lo + 3) & ~3u), *z = (const unsigned *)((UINT_PTR)hi & ~3u);
	*sum = 2166136261u, o[0] = 0;
	for (int left = (int)(z - a), k = 0; k < left && seen < RW_CALLS && n < cap - 48; k++) {
		unsigned v = rw_peek(down ? z - 1 - k : a + k);
		if ((v >= (unsigned)(UINT_PTR)lo && v < (unsigned)(UINT_PTR)hi) || !rw_returns(v))
			continue;
		o[n++] = ' ';
		n += rw_name(o + n, v);
		*sum = (*sum ^ v) * 16777619u;
		seen++;
	}
	return n;
}

/* ---------------------------------------------------------------- a fault */
static struct { unsigned at; DWORD when; } rw_place[RW_PLACES]; /* the last ones noted */
static int rw_faults;
static int rw_safe; /* the handler is in: a read that fails is caught */
static volatile LONG rw_busy;
static __attribute__((noinline)) void rw_fault_note(const EXCEPTION_RECORD *r, const CONTEXT *c)
{
	static char calls[700];
	char where[64], what[48];
	unsigned at = (unsigned)(UINT_PTR)r->ExceptionAddress, sum;
	const NT_TIB *t = (const NT_TIB *)NtCurrentTeb();
	const char *lo = (const char *)(UINT_PTR)c->Esp, *hi = t->StackBase;
	DWORD now = GetTickCount();
	/* Some programs fault on purpose and go on (an overlay, a driver). They must not use up the lines the real one needs: the same place again only after
	 * ten minutes, and behind the first twelve one a minute */
	for (int k = 0; k < RW_PLACES && k < rw_faults; k++)
		if (rw_place[k].at == at && now - rw_place[k].when < 600000)
			return;
	if (rw_faults >= RW_FAULTS && now - rw_place[(rw_faults - 1) % RW_PLACES].when < 60000)
		return;
	rw_place[rw_faults % RW_PLACES].at = at, rw_place[rw_faults % RW_PLACES].when = now, rw_faults++;
	what[0] = calls[0] = 0;
	if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2)
		wsprintfA(what, " (%s %08x)", r->ExceptionInformation[0] == 8 ? "runs" : r->ExceptionInformation[0] ? "writes" : "reads", (unsigned)r->ExceptionInformation[1]);
	if (lo >= (const char *)t->StackLimit && lo < hi)
		rw_calls(calls, sizeof calls, lo, hi - lo > RW_DEEP ? lo + RW_DEEP : hi, 0, &sum);
	rw_name(where, at);
	logline("RUN fault %08lx%s at %s in %s thread, frame %u; a crash, unless the program is ready for it. Calls:%s", r->ExceptionCode, what, where,
	        t == rw_tib ? "the main" : rw_tib ? "another" : "a", exe_ok && exe_base ? TC(TC_FRAME_COUNTER) : 0, calls[0] ? calls : " not readable");
}
/* the last of all handlers (fix L has had its turn): notes it and goes on as if nothing had been asked */
static LONG CALLBACK rw_fault(EXCEPTION_POINTERS *e)
{
	DWORD c = e->ExceptionRecord->ExceptionCode;
	if (e->ContextRecord && e->ContextRecord->Eip == (DWORD)(UINT_PTR)rw_peek_at) {
		e->ContextRecord->Eip = (DWORD)(UINT_PTR)rw_peek_no;
		return EXCEPTION_CONTINUE_EXECUTION;
	}
	if ((c == EXCEPTION_ACCESS_VIOLATION || c == EXCEPTION_ILLEGAL_INSTRUCTION || c == EXCEPTION_PRIV_INSTRUCTION || c == EXCEPTION_INT_DIVIDE_BY_ZERO) && e->ContextRecord &&
	    !InterlockedExchange(&rw_busy, 1)) {
		rw_fault_note(e->ExceptionRecord, e->ContextRecord);
		InterlockedExchange(&rw_busy, 0);
	}
	return EXCEPTION_CONTINUE_SEARCH;
}

/* ---------------------------------------------------------------- the match */
static __attribute__((noinline)) void rw_match(void)
{
	static const char *const opt[30] = { "teams", "map", "size", "players", "watchers", "speed", "rules", "difficulty", "town", "resources", "resources2", "techcost", "reveal", "poplimit", "rush", "cannon",
		                                 "age", "age2", "endage", "elimination", "victory", "wonder", "score", "popwin", "time", "chairs", "economy", "scenario", "script", "mods" };
	unsigned char *set = 0, h[0x32], p[9];
	char t[900];
	int n = 0;
	if (!safe_read(exe_base + (0xC061E8 - 0x400000), &set, 4) || !set || !safe_read(set + 0x10, h, sizeof h))
		return;
	for (int k = 0; k < 8; k++)
		n += safe_read(set + 0x74 + k * 0x8c, p, 1) && (p[0] & 1);
	if (!n) /* the main menu, whose frame count is not 0 either */
		return;
	n = 0;
	for (int k = 0; k < 30; k++)
		n += wsprintfA(t + n, ", %s %u", opt[k], h[0x14 + k]);
	logline("MATCH settings: seed %u, boxes %08x%s", *(const unsigned *)h, *(const unsigned *)(h + 0x10), t);
	n = 0, t[0] = 0;
	for (int k = 0; k < 8; k++)
		if (safe_read(set + 0x74 + k * 0x8c, p, sizeof p) && (p[0] & 1))
			n += wsprintfA(t + n, " | %u: nation %u, team %u, flags %x, difficulty %u, handicap %u, plays %u", p[3], p[2], p[4], p[0] | p[1] << 8, p[8], p[5], p[6]);
	logline("MATCH players%s", t);
}

/* ---------------------------------------------------------------- the main loop: every round of it */
static DWORD WINAPI rw_thread(void *none);
static void rw_tick(DWORD now)
{
	if (!rw_on)
		return;
	if (!rw_tib) {
		rw_tib = (const NT_TIB *)NtCurrentTeb();
		rw_main = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentThreadId());
#ifndef RONFIX_TEST
		HANDLE t = CreateThread(NULL, 0, rw_thread, NULL, 0, NULL);
		if (t)
			CloseHandle(t);
#endif
	}
	LONG d = rw_last ? (LONG)(now - rw_last) : 0;
	if (d > 8000 && InterlockedExchange(&rw_skip, 0))
		d = 0;
	rw_at = __builtin_frame_address(0);
	rw_last = now ? now : 1;
	InterlockedIncrement(&rw_rounds);
	if (d > rw_longest)
		rw_longest = d;
	if (d >= 100) {
		InterlockedIncrement(&rw_slow[0]);
		if (d >= 500)
			InterlockedIncrement(&rw_slow[1]);
		if (d >= 2000)
			InterlockedIncrement(&rw_slow[2]);
	}
	if (exe_ok && exe_base) {
		unsigned f = TC(TC_FRAME_COUNTER);
		if (f != rw_frame) {
			if (f < rw_frame || gs_setups != rw_setups) /* it counts again */
				rw_setups = gs_setups, rw_new = 1;
			rw_frame = f;
			if (rw_new && f)
				rw_new = 0, rw_match();
		}
	}
}

/* ---------------------------------------------------------------- the thread that watches */
static struct {
	DWORD look, minute, since;     /* the last look, the last minute's line, the round after which it stopped */
	unsigned main0, game0, cpu;    /* the processor times at the last line; the main thread's while the loop still came round */
	unsigned sum;                  /* the calls of the stop's last line */
	int stage, stops, over;
} rw_w;
/* ms of the processor a thread has used, with 0 the whole game */
static unsigned rw_cpu(HANDLE t)
{
	FILETIME a, b, k, u;
	if (!(t ? GetThreadTimes(t, &a, &b, &k, &u) : GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u)))
		return 0;
	unsigned v = (unsigned)(((((ULONGLONG)k.dwHighDateTime << 32) | k.dwLowDateTime) + (((ULONGLONG)u.dwHighDateTime << 32) | u.dwLowDateTime)) >> 10); /* 102.4 us each */
	return v / 10000 * 1024 + v % 10000 * 1024 / 10000;
}
static unsigned rw_largest_free(void)
{
	MEMORY_BASIC_INFORMATION mi;
	SIZE_T most = 0;
	unsigned a = 0x10000;
	for (int k = 0; k < 200000 && VirtualQuery((const void *)(UINT_PTR)a, &mi, sizeof mi); k++) {
		if (mi.State == MEM_FREE && mi.RegionSize > most)
			most = mi.RegionSize;
		unsigned next = (unsigned)(UINT_PTR)mi.BaseAddress + (unsigned)mi.RegionSize;
		if (next <= a)
			break;
		a = next;
	}
	return (unsigned)(most >> 20);
}
static BOOL CALLBACK rw_window(HWND w, LPARAM found)
{
	DWORD pid = 0;
	if (!IsWindowVisible(w) || !GetWindowThreadProcessId(w, &pid) || pid != GetCurrentProcessId())
		return TRUE;
	*(int *)found = IsHungAppWindow(w) ? 2 : 1;
	return *(int *)found != 2;
}
static __attribute__((noinline)) void rw_minute(DWORD now)
{
	char piece[40];
	MEMORYSTATUSEX m;
	DWORD pid = 0, ms = now - rw_w.minute, handles = 0;
	unsigned main_ms = rw_cpu(rw_main), game_ms = rw_cpu(0);
	LONG rounds = InterlockedExchange(&rw_rounds, 0), longest = InterlockedExchange(&rw_longest, 0), a = InterlockedExchange(&rw_slow[0], 0), b = InterlockedExchange(&rw_slow[1], 0),
	     c = InterlockedExchange(&rw_slow[2], 0);
	m.dwLength = sizeof m;
	GlobalMemoryStatusEx(&m);
	unsigned left = (unsigned)(m.ullAvailVirtual >> 20);
	piece[0] = 0;
	if (left < 1500)
		wsprintfA(piece, ", largest piece %u MB", rw_largest_free());
	GetWindowThreadProcessId(GetForegroundWindow(), &pid);
	GetProcessHandleCount(GetCurrentProcess(), &handles);
	ms = ms < 1000 ? 1 : ms / 1000; /* seconds from here on */
	logline("RUN minute: %ld rounds a second, longest pause %ld ms, %ld of 100 ms or more, %ld of 500, %ld of 2000; the game's memory: %u MB free of %u%s, the PC's: %lu%% used, %u MB free; "
	        "processor: the game %u%%, its main thread %u%% of one core; handles %lu, drawing objects %lu, windows %lu; %s", rounds / (LONG)ms, longest, a, b, c, left,
	        (unsigned)(m.ullTotalVirtual >> 20), piece, m.dwMemoryLoad, (unsigned)(m.ullAvailPhys >> 20), (game_ms - rw_w.game0) / 10 / ms, (main_ms - rw_w.main0) / 10 / ms, handles,
	        GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS), GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS), pid == GetCurrentProcessId() ? "in front" : "behind another window");
	rw_w.minute = now, rw_w.main0 = main_ms, rw_w.game0 = game_ms;
}
static __attribute__((noinline)) void rw_stopped(DWORD now, DWORD last)
{
	static char calls[700];
	unsigned sum = 0;
	int win = 0;
	/* a thread's stack can be read between the two as long as it lives; should it end just now, rw_peek gives 0 */
	const char *at = rw_at, *lo = (const char *)(UINT_PTR)rw_peek(&rw_tib->StackLimit), *hi = (const char *)(UINT_PTR)rw_peek(&rw_tib->StackBase);
	EnumWindows(rw_window, (LPARAM)&win);
	calls[0] = 0;
	if (rw_safe && lo && at > lo && at < hi) /* from a little above where the loop's last round stood: what is above that never changes, what is far below is old */
		rw_calls(calls, sizeof calls, at - lo > RW_DEEP ? at - RW_DEEP : lo, hi - at > 2048 ? at + 2048 : hi, 1, &sum);
	logline("RUN stopped: the game's main loop has not come round for %lu s (a long load, or it hangs); its thread worked %u ms in that time; %s; frame %u. Calls, the outermost first:%s", (now - last) / 1000,
	        rw_cpu(rw_main) - rw_w.cpu, win == 2 ? "Windows says its window does not answer" : win ? "its window still answers" : "it has no window", exe_ok && exe_base ? TC(TC_FRAME_COUNTER) : 0,
	        rw_w.stage && sum == rw_w.sum ? " the same as before" : calls[0] ? calls : " not readable");
	rw_w.sum = sum;
}
/* once a second */
static void rw_look(DWORD now)
{
	static const LONG when[3] = { 10000, 60000, 300000 };
	DWORD last = rw_last, gap = now - rw_w.look, code = STILL_ACTIVE;
	if (rw_w.over)
		return;
	if (rw_main && GetExitCodeThread(rw_main, &code) && code != STILL_ACTIVE) {
		logline("RUN the game's main thread has ended (code %lx), but the program is still there", code); /* players see a game "stuck in the background" */
		rw_w.over = 1;
		return;
	}
	if (!rw_w.minute)
		rw_w.minute = now, rw_w.main0 = rw_cpu(rw_main), rw_w.game0 = rw_cpu(0), gap = 0;
	rw_w.look = now;
	if (gap > 8000) { /* not only the loop, this thread too: sleep mode, or a PC with no time for the game */
		logline("RUN the whole game stood still for %lu s (the PC slept, or it had no time for it)", gap / 1000);
		rw_w.since = last, rw_w.stage = RW_QUIET; /* nothing about the loop until it comes round again */
		rw_skip = 1;
		if ((LONG)(now - last) < (LONG)(gap / 2)) { /* it came round already, and counted that */
			rw_skip = 0, rw_longest = 0;
			for (int k = 0; k < 3; k++)
				InterlockedDecrement(&rw_slow[k]);
		}
	}
	if (last != rw_w.since) { /* it came round */
		if (rw_w.stage && rw_w.stage < RW_QUIET && rw_w.stops <= RW_STOPS)
			logline("RUN goes on: the main loop comes round again after %lu s", (last - rw_w.since) / 1000);
		rw_w.stage = 0, rw_w.since = last, rw_w.cpu = rw_cpu(rw_main), rw_skip = 0;
	}
	if (last && rw_w.stage < 3 && (LONG)(now - last) >= when[rw_w.stage]) {
		if (!rw_w.stage)
			rw_w.stops++;
		if (rw_w.stops <= RW_STOPS)
			rw_stopped(now, last);
		rw_w.stage++;
	}
	if (now - rw_w.minute >= 60000)
		rw_minute(now);
}
static __attribute__((unused)) DWORD WINAPI rw_thread(void *none)
{
	(void)none;
	for (;;) {
		Sleep(1000);
		rw_look(GetTickCount());
	}
	return 0;
}
static void rw_init(const char *inipath)
{
	rw_on = (int)GetPrivateProfileIntA("telemetry", "Run", 1, inipath) == 1;
	if (!rw_on) {
		logline("RUN lines off ([telemetry] Run=0)");
		return;
	}
	rw_safe = AddVectoredExceptionHandler(0, rw_fault) != 0;
	logline("RUN lines on: the match's settings, once a minute how the game runs, where it stops%s ([telemetry] Run=1)", rw_safe ? " or crashes" : " (not where it crashes: Windows refused the handler)");
}
