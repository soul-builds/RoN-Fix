/* autosend.c ([lobby] AutoSend), listfirst.c ([lobby] ListFirst) and the kept answers of readable() */
static int at_calls[5], at_n, at_order;
static void *at_self;
static void at_note(int k, void *self) { at_calls[k]++, at_self = self, at_order = at_order * 10 + k + 1; }
static void THISCALL at_c0(void *s) { at_note(0, s); }
static void THISCALL at_c1(void *s) { at_note(1, s); }
static void THISCALL at_c2(void *s) { at_note(2, s); }
static void THISCALL at_c3(void *s) { at_note(3, s); }
static void THISCALL at_c4(void *s) { at_note(4, s); }

static void at_hex(unsigned char *p, const char *hex)
{
	for (; hex[0] && hex[1]; hex += 2, p++) {
		int hi = hex[0] <= '9' ? hex[0] - '0' : hex[0] - 'a' + 10, lo = hex[1] <= '9' ? hex[1] - '0' : hex[1] - 'a' + 10;
		*p = (unsigned char)(hi << 4 | lo);
	}
}

/* the first list */
static int lt_joined, lt_adds;
static volatile unsigned *lt_queue;
static void *lt_who;
static void THISCALL lt_join(void *g) { lt_joined++, lt_who = g, lt_queue[4] += lt_adds; }

static unsigned char *rqt_mem;
static int rqt_inside; /* 1 = the memory was still readable at the start of the call and its answer not kept, 2 = and not once it was freed */
static void rqt_game(void)
{
	rqt_inside = !rq_thread && readable(rqt_mem, 16) && !rq_n;
	VirtualFree(rqt_mem, 0, MEM_RELEASE);
	rqt_inside += rqt_inside && !readable(rqt_mem, 16);
}
static void autosend_tests(void)
{
	static unsigned char setup[0x3400], combo[0x2a0], peer[2][0x40];
	struct peer_seen save_seen[2] = {seen[0], seen[1]};
	struct slot_seen *place = &slots[2];
	char save_id[48];
	unsigned char save_type = place->v[4];
	unsigned char *save_base = exe_base;
	int save_ok = exe_ok, save_frozen = td_frozen;
	const char *none = "C:\\nowhere\\ronfix-none.ini";
	char ini[MAX_PATH];
	DWORD n = GetTempPathA(MAX_PATH - 40, ini), t = 5000000;
	wsprintfA(ini + n, "ronfix-auto-%lu.ini", GetTickCount());
	zero(setup, sizeof setup), zero(combo, sizeof combo), zero(at_calls, sizeof at_calls);

	/* 1. when may something go out: the first at once, one a second, 20 a minute, then every 3 s, a pause after a refusal */
	as_n = 0, as_quiet_until = 0;
	as_told = 0; /* other tests have posted */
	int a1 = as_may(t);
	as_sent[0] = t, as_n = 1;
	check(a1 && !as_may(t) && !as_may(t + 999) && as_may(t + 1000), "auto send: the first change at once, the next after a second");
	as_n = 0;
	for (int i = 0; i < AS_MANY; i++)
		as_sent[as_n++ % AS_MANY] = t + 1000 * i;
	DWORD l = t + 1000 * (AS_MANY - 1);
	check(!as_may(l + 1000) && !as_may(l + 2999) && as_may(l + 3000), "auto send: after 20 in a minute only every three seconds");
	check(as_may(t + AS_MINUTE) && as_may(l + 100000), "auto send: a minute later as before");
	as_n = 0, as_refused();
	DWORD now = GetTickCount();
	check(!as_may(now) && !as_may(now + 9000) && as_may(now + 11000) && !as_quiet_until, "auto send: ten seconds of quiet after the service refused");
	as_n = 0, as_quiet_until = 0, as_told = t;
	check(!as_may(t - 5) && !as_may(t) && !as_may(t + 999) && as_may(t + 1000), "auto send: not in the second after the room's data went out, whose echo could undo the change");
	as_told = 0;
	as_n = 0, as_quiet_until = 0, as_sent[0] = 0xffffff00u, as_n = 1;
	check(!as_may(0x100) && as_may(0x400), "auto send: the clock's jump back to zero does no harm");

	/* 2. the game's code: exactly the button's, or nothing */
	unsigned char *mem = VirtualAlloc(0, 0x40000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!mem) {
		check(0, "auto send: scratch buffer");
		return;
	}
	exe_ok = 1, exe_base = mem - 0x1a0000; /* 0x5a0000 to 0x5e0000 */
	as_install(none);
	int off_empty = !as_on;
	at_hex(LF_EX(0x5c6081), as_button);
	as_install(none);
	int found = as_on && (unsigned char *)as_call[0] == LF_EX(0x5ae660) && (unsigned char *)as_call[1] == LF_EX(0x5c8450) && (unsigned char *)as_call[2] == LF_EX(0x5ae630) &&
	            (unsigned char *)as_call[3] == LF_EX(0x5bbe50) && (unsigned char *)as_call[4] == LF_EX(0x5bbde0);
	LF_EX(0x5c6081)[9] ^= 1;
	as_install(none);
	int off_other = !as_on;
	LF_EX(0x5c6081)[9] ^= 1;
	exe_ok = 0, as_install(none);
	int off_exe = !as_on;
	exe_ok = 1;
	WritePrivateProfileStringA("lobby", "AutoSend", "0", ini);
	as_install(ini);
	int off_ini = !as_on;
	check(off_empty && found && off_other && off_exe, "auto send: the five functions come from the button's own code; any other code, or another exe: off");
	check(off_ini, "auto send: [lobby] AutoSend=0: off");

	/* 3. what is sent and when not */
	as_call[0] = at_c0, as_call[1] = at_c1, as_call[2] = at_c2, as_call[3] = at_c3, as_call[4] = at_c4;
	as_on = 1, as_n = 0, as_quiet_until = 0, td_frozen = 0;
	lstrcpyA(save_id, place->a);
	seen[0].ptr = peer[0], lstrcpyA(seen[0].id, "AAAA"), *(DWORD *)(peer[0] + PEER_FLAGS) = 2;
	seen[1].ptr = peer[1], lstrcpyA(seen[1].id, "BBBB"), *(DWORD *)(peer[1] + PEER_FLAGS) = 4 | 1; /* this PC, the host */
	*(unsigned char **)(setup + AS_COMBOS_AT + 4 * 5) = combo;
	int nothing = !as_tick(setup, t) && !as_tick(0, t);
	setup[AS_WAITS_AT + 8] = 1;
	setup[0x1f24] = 2;
	int single = !as_tick(setup, t);
	setup[0x1f24] = 0, *(DWORD *)(combo + 0x294) = 1;
	int open = !as_tick(setup, t);
	*(DWORD *)(combo + 0x294) = 0, td_frozen = 1;
	int counting = !as_tick(setup, t);
	td_frozen = 0, as_on = 0;
	int off = !as_tick(setup, t);
	as_on = 1;
	check(nothing && single && open && counting && off && !at_order, "auto send: nothing without a change, alone, with a list open, in the countdown or switched off");
	int sent = as_tick(setup, t);
	check(sent && at_order == 12345 && at_self == setup && as_n == 1, "auto send: the button's five calls in its order, with the window");
	at_order = 0;
	int early = !as_tick(setup, t + 500), later = as_tick(setup, t + 1000);
	setup[AS_WAITS_AT + 8] = 0, setup[AS_WAITS_AT + 3] = 1;
	int player = as_tick(setup, t + 2000);
	check(early && later && player && at_order == 1234512345, "auto send: a change that still waits goes out a second later; a player's change too");
	for (int i = 0; i < 100; i++)
		as_tick(setup, t + 10000 + 3000 * i);
	check(as_n >= AS_MANY && as_n < 2 * AS_MANY && as_sent[(as_n - 1) % AS_MANY] == t + 10000 + 3000 * 99, "auto send: the ring of times stays right after many sends");
	/* a guest: only from a place that is still theirs */
	*(DWORD *)(peer[0] + PEER_FLAGS) = 1, *(DWORD *)(peer[1] + PEER_FLAGS) = 4;
	as_n = 0, at_order = 0, lstrcpyA(place->a, ""), place->v[4] = 0;
	int nowhere = !as_tick(setup, t), taken_away = 1;
	lstrcpyA(place->a, "BBBB");
	for (int type = 4; type <= 7; type++)
		if (type != 6)
			place->v[4] = (unsigned char)type, taken_away &= !as_tick(setup, t);
	int silent = !at_order && !as_n;
	place->v[4] = 0;
	int seated = as_tick(setup, t) && at_order == 12345;
	seen[1].ptr = 0;
	int unknown = !as_tick(setup, t + 5000);
	check(nowhere && taken_away && silent && seated, "auto send: a guest sends from their own place only, not once booted or without a place");
	check(unknown && setup[AS_WAITS_AT + 3] == 1, "auto send: nothing while this PC is not in the room's list; the change keeps waiting");
	/* a guest's team that a new team rule changed on every PC by itself: nothing waits, and it goes out all the same */
	static unsigned char table[0x1200];
	const unsigned char *tp = table;
	unsigned char *is = table + 0x3b * 2 + 0x37, *was = is + 0xa87;
	seen[1].ptr = peer[1], as_table_pp = &tp, as_n = 0, at_order = 0, as_team_since = 0, as_team_tries = 0;
	setup[AS_WAITS_AT + 2] = setup[AS_WAITS_AT + 3] = 0, *is = *was = 8;
	int same = !as_tick(setup, t);
	*was = 0xff; /* never sent, nor received */
	same &= !as_tick(setup, t + 10) && !as_tick(setup, t + 1000) && !as_team_since;
	*was = 8, *is = 1, t += 1000;
	int young = !as_tick(setup, t + 100) && !as_tick(setup, t + 200);
	td_frozen = 1;
	int frozen = !as_tick(setup, t + 300);
	td_frozen = 0;
	int goes = !at_order && !setup[AS_WAITS_AT + 2] && as_tick(setup, t + 300) && at_order == 12345 && setup[AS_WAITS_AT + 2] == 1 && !setup[AS_WAITS_AT + 3];
	check(same && young && frozen && goes, "auto send: a guest's team set by a new team rule goes out, after a moment, never in the countdown nor when none was ever sent");
	setup[AS_WAITS_AT + 2] = 0, *was = 1; /* what the game's own sending does */
	int once = !as_tick(setup, t + 5000) && !as_team_since && !as_team_tries;
	*is = 8;
	int tries = 0;
	for (int i = 0; i < 20; i++)
		tries += as_tick(setup, t + 10000 + 4000 * i), setup[AS_WAITS_AT + 2] = 0;
	check(once && tries == AS_TEAM_TRIES, "auto send: the team once, and at most three times when it does not help");
	place->v[4] = 7, as_team_tries = 0;
	int booted = !as_tick(setup, t + 200000);
	place->v[4] = 0, *(DWORD *)(peer[1] + PEER_FLAGS) = 4 | 1;
	int host = !as_tick(setup, t + 210000) && !as_tick(setup, t + 220000);
	*(DWORD *)(peer[1] + PEER_FLAGS) = 4, as_table_pp = 0;
	int no_table = !as_tick(setup, t + 230000);
	check(booted && host && no_table, "auto send: a team is not sent by a booted guest, by the host or without the room's record");
	seen[0] = save_seen[0], seen[1] = save_seen[1], lstrcpyA(place->a, save_id), place->v[4] = save_type;
	VirtualFree(mem, 0, MEM_RELEASE);
	DeleteFileA(ini);

	/* 4. the list of rooms without the pause after the chat */
	mem = VirtualAlloc(0, 0x40000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	unsigned char *cp = VirtualAlloc(0, 0xd0000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
	if (mem && cp) {
		exe_base = mem - 0x550000; /* 0x950000 to 0x990000 */
		unsigned char *call = LF_EX(0x97014e), *mul = cp + LQ_READ + 13;
		at_hex(call, "e8edb8ffff"), at_hex(cp + LQ_READ, "6a006800ca9a3bff771cff7718e801400600"), at_hex(cp + LQ_READ + 18, "0306135604837f10008947208957247440"), at_hex(cp + LQ_SET, "c705");
		*(int *)(cp + LQ_SET + 2) = (int)(cp + LQ_QUEUE + 0x18), *(int *)(cp + LQ_SET + 6) = 5;
		int left = !lq_install_at(cp) && bytes_are(call, "e8edb8ffff") && bytes_are(mul, "e801400600");
		*(int *)(cp + LQ_SET + 6) = 6;
		int put = lq_install_at(cp) == 1 && call + 5 + *(int *)(call + 1) == (unsigned char *)lq_open && mul + 5 + *(int *)(mul + 1) == (unsigned char *)lq_pause;
		check(left && put && (unsigned char *)lq_join == LF_EX(0x96ba40), "first list: two calls redirected, only over exactly the known code");
		int same = lq_pause(6, 0, 1000000000u, 0) == 6000000000ull && lq_pause(0xffffffffu, 2, 1000000000u, 0) == 0xffffffffull * 1000000000u + ((unsigned long long)2000000000u << 32) && lq_pause(7, 0, 3, 1) == 21 + (7ull << 32);
		check(same, "first list: the product is the C runtime's as long as nothing is to be left out");
		volatile unsigned *q = lq_queue;
		lq_join = lt_join, lt_queue = q, q[6] = 6, lq_last = 0, lt_adds = 1;
		lq_open(setup);
		int once = lt_joined == 1 && lt_who == setup && lq_pause(6, 0, 1000000000u, 0) == 0 && lq_pause(6, 0, 1000000000u, 0) == 6000000000ull;
		check(once, "first list: the chat is joined, its pause left out, the next one kept");
		q[4] = 0, lq_open(setup);
		int apart = lq_pause(6, 0, 1000000000u, 0) == 6000000000ull;
		q[4] = 0, lq_last = GetTickCount() - LQ_APART - 5, lq_open(setup);
		int later = lq_pause(6, 0, 1000000000u, 0) == 0;
		check(apart && later, "first list: not twice within half a minute");
		int ok = 1;
		for (int i = 0; i < 4; i++) { /* another request waits; another pause; nothing joined */
			lq_last = 0, lt_adds = i != 3, q[4] = i == 0, q[6] = i == 1 ? 8 : 6, q[7] = i == 2, lt_joined = 0, lq_open(setup);
			ok &= lt_joined == 1 && !lq_skip;
		}
		check(ok, "first list: with another request waiting, another pause or nothing to join all is as in the game");
		VirtualFree(mem, 0, MEM_RELEASE), VirtualFree(cp, 0, MEM_RELEASE);
	} else
		check(0, "first list: scratch buffer");

	/* 5. what readable() keeps: only inside a pass, only for a moment, never what could not be read */
	mem = VirtualAlloc(0, 0x3000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	rq_pass(0);
	int plain = readable(mem, 16) && !rq_n;
	rq_pass(1);
	int kept = readable(mem, 16) && rq_n == 1 && readable(mem + 0x2ff0, 16) && rq_n == 1 && !readable(mem + 0x2ff8, 0x10000000);
	VirtualFree(mem, 0, MEM_RELEASE);
	rq_forget();
	int gone = !readable(mem, 16);
	int no_wrap = !readable((void *)0xfffffff0u, 64) && !readable((void *)16, 4);
	mem = VirtualAlloc(0, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	int again = readable(mem, 16);
	VirtualFree(mem, 0, MEM_RELEASE);
	Sleep(20);
	int stale = !readable(mem, 16);
	rq_pass(0);
	int after = !rq_n && !rq_thread;
	check(plain && kept && gone && no_wrap, "readable: in a pass of the lobby an answer is kept, a no never, and forgotten when told");
	check(again && stale && after, "readable: a kept answer is gone after a moment and at the end of the pass");
	/* 6. a call into the game that frees the memory an answer was about (an outside review, 2026-12-29) */
	rqt_mem = VirtualAlloc(0, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	rq_pass(1);
	kept = readable(rqt_mem, 16) && rq_n == 1;
	RQ_GAME(rqt_game());
	check(kept && rqt_inside == 2 && !readable(rqt_mem, 16), "readable: what the game frees in a call is not readable any more, neither in the call nor after it");
	check(rq_thread == GetCurrentThreadId() && readable(&rqt_inside, 4) && rq_n == 1, "readable: after the call the pass goes on keeping");
	rq_thread = GetCurrentThreadId() ^ 4;
	rq_n = 1;
	RQ_GAME(rqt_inside = 0);
	check(rq_thread == (GetCurrentThreadId() ^ 4) && rq_n == 1 && !rqt_inside, "readable: a call on another thread leaves the pass alone");
	rq_pass(0);
	RQ_GAME(rqt_inside = 7);
	check(!rq_thread && !rq_n && rqt_inside == 7, "readable: outside a pass a call is only a call");

	exe_base = save_base, exe_ok = save_ok, td_frozen = save_frozen;
	as_on = as_n = 0, as_quiet_until = 0, lq_queue = 0, lq_last = 0, lq_skip = 0, lq_logged = 0, as_logged = 0, as_kept = 0, as_team_since = 0, as_team_tries = 0;
}
