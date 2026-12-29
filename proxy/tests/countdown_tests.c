/* Unit tests for countdown.c (the lobby's start countdown). Included by thunk_test.c after lobbytag_tests.c (mk_wstr, jf_put, the log
 * capture). A fake exe image holds the checked bytes of the installed riseofnations.exe and the pointer to the room's slots; the
 * network list is the core's own (seen). A tick here is what lobby_tick calls. */

static unsigned char *cgt_exe;
static unsigned char *cgt_at(unsigned va) { return cgt_exe + (va - 0x400000u); }
static unsigned char cgt_table[0x1000], cgt_setup[0x2000], cgt_netsys[0x100], cgt_peer[8][0xb0];
static unsigned short cgt_heap[8][20];
static const wchar_t *const cgt_ids[4] = { L"AAAA1111AAAA1111", L"BBBB2222BBBB2222", L"CCCC3333CCCC3333", L"DDDD4444DDDD4444" };
static const char *const cgt_idsa[4] = { "AAAA1111AAAA1111", "BBBB2222BBBB2222", "CCCC3333CCCC3333", "DDDD4444DDDD4444" };
static const char *const cgt_names[4] = { "Anna", "Bert", "Cleo", "Dora" };
static int cgt_pushes, cgt_slot, cgt_ready;
static DWORD cgt_now;

static void THISCALL cgt_push(void *conn, unsigned slot, int force)
{
	(void)force;
	cgt_pushes++, cgt_slot = (int)slot, cgt_ready = ((unsigned char *)conn)[slot * SLOT_SIZE + CG_READY];
}
static unsigned char *cgt_s(int i) { return cgt_table + i * SLOT_SIZE; }
static int cgt_look(void) { return *(int *)(cgt_setup + CG_LOOK); }
static void cgt_empty(int i) { zero(cgt_s(i), SLOT_SIZE), cgt_s(i)[CG_TYPE] = 4; } /* as 0x0094FDE0 leaves it */
static void cgt_person(int i, int who)
{
	zero(cgt_s(i), SLOT_SIZE);
	mk_wstr(cgt_s(i), cgt_ids[who], cgt_heap[i]);
	cgt_s(i)[CG_READY] = 1;
}
/* another nation chosen: the game writes it into the place at once (0x005BA970) */
static void cgt_choose(int i, int nation) { cgt_s(i)[CG_TYPE + 1] = (unsigned char)nation; }
static void cgt_net(int who, int in, unsigned flags)
{
	seen[who].ptr = in ? cgt_peer[who] : 0;
	*(unsigned *)(cgt_peer[who] + PEER_FLAGS) = flags;
	lf_strcpy(seen[who].name, cgt_names[who], sizeof seen[who].name);
	lf_strcpy(seen[who].id, cgt_idsa[who], sizeof seen[who].id);
}
static void cgt_tick(int opened) { cg_tick(cgt_netsys, cgt_setup, opened, cgt_now += 100); }
/* Anna hosts, Bert, Cleo and Dora in slots 1 to 3, everybody ready; `me` is this PC */
static void cgt_room(int me)
{
	zero(cgt_table, sizeof cgt_table), zero(cgt_setup, sizeof cgt_setup), zero(cgt_netsys, sizeof cgt_netsys), zero(seen, sizeof seen);
	for (int i = 0; i < 8; i++)
		cgt_empty(i);
	for (int i = 0; i < 4; i++)
		cgt_person(i, i), cgt_choose(i, 10 + i), cgt_net(i, 1, (i == 0 ? 1u : 0u) | (i == me ? 4u : 0u));
	*(unsigned *)(cgt_netsys + NETSYS_FLAGS) = me == 0 ? 1 : 0;
	*(unsigned char **)(cgt_exe + RVA_SLOT_TABLE_PTR) = cgt_table;
	cg_enabled = 1, cg_push = cgt_push;
	cgt_table[CG_READY] = 1;
	cgt_tick(1), cgt_tick(0);
	cgt_pushes = 0, cgt_slot = cgt_ready = -1;
	cap_clear();
}
static void cgt_ticks(int n) { while (n--) cgt_tick(0); }
static void cgt_count(int ready) { cgt_table[CG_READY] = (unsigned char)ready, cgt_tick(0); }

static void cgt_image(void)
{
	jf_put(cgt_at(0x94ec40), "558bec64a1000000006aff68"), *(void **)cgt_at(0x94ec4c) = cgt_at(0xaa5efa), jf_put(cgt_at(0x94ec50), "506489250000000083ec70");
	jf_put(cgt_at(0x5c3222), "0fb6c083f80c750e6a006a00e80dba3800");
	jf_put(cgt_at(0x5b712d), "6a006a00c6413a01e8067b3900");
	jf_put(cgt_at(0x5b44f3), "c786441f000001000000");
}

static void test_countdown(void)
{
	unsigned char *save = exe_base;
	cgt_exe = VirtualAlloc(NULL, 0xB00000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	check(cgt_exe != 0, "countdown: test image allocated");
	if (!cgt_exe)
		return;
	exe_base = cgt_exe, cgt_now = 1000000;

	/* 0. where it goes in */
	static const unsigned flip[] = { 0x94ec40, 0x94ec4d, 0x94ec58, 0x5c3227, 0x5c322f, 0x5b7133, 0x5b44f5 };
	int refused = 1;
	for (unsigned i = 0; i < sizeof flip / sizeof *flip; i++) {
		cgt_image();
		cgt_at(flip[i])[0] ^= 0x41;
		cg_push = 0, cg_enabled = 1;
		int before = *(int *)cgt_at(0x5c322f);
		refused &= !cg_install() && !cg_push && *(int *)cgt_at(0x5c322f) == before;
		cgt_at(flip[i])[0] ^= 0x41;
	}
	cgt_image();
	cg_enabled = 0;
	int off = !cg_install() && !cg_push && *(int *)cgt_at(0x5c322f) == 0x38ba0d;
	cg_enabled = 1;
	int on = cg_install();
	unsigned char *c = cgt_at(0x5c322e);
	check(refused && off, "countdown: another byte in any of the checked places, or CountdownFix=0: nothing is written");
	check(on && c[0] == 0xe8 && c + 5 + *(int *)(c + 1) == (unsigned char *)(void *)cg_go && (void *)cg_push == cgt_at(0x94ec40),
	      "countdown: the timer's call that sends the go leads to IRoN, which makes the game's own call");

	/* 1. the host: somebody leaves while it counts */
	cgt_room(0);
	for (int r = 2; r < 12; r++)
		cgt_count(r);
	cgt_table[CG_READY] = 12;
	cg_go(cgt_table, 0, 0);
	cgt_tick(0);
	check(cgt_pushes == 1 && cgt_ready == 12 && cgt_table[CG_READY] == 12 && !cgt_look() && !cap_n, "countdown, host: nobody leaves, the go goes out as always");
	int each = 1;
	for (int r = 2; r < 12; r++) {
		cgt_room(0);
		cgt_count(2), cgt_count(r);
		cgt_empty(2);
		cgt_tick(0);
		each &= cgt_table[CG_READY] == 1 && cgt_pushes == 1 && cgt_slot == 0 && cgt_ready == 1 && cgt_look() == 1 && count_of("LOBBY start called off") == 1 && count_of("Cleo left the room") == 1;
	}
	check(each, "countdown, host: a player who leaves in any of its seconds stops it, by the game's own call-off, once");
	*(int *)(cgt_setup + CG_LOOK) = 0;
	for (int i = 0; i < 20; i++)
		cgt_tick(0);
	int quiet = cgt_pushes == 1 && !cgt_look();
	cgt_count(2), cgt_count(7);
	check(quiet && cgt_pushes == 1 && cgt_table[CG_READY] == 7, "countdown, host: afterwards nothing more, and the next start with those who are left runs");

	/* 2. between two ticks, just before the go */
	cgt_room(0);
	cgt_count(2), cgt_count(11);
	cgt_empty(3);
	cgt_table[CG_READY] = 12;
	cg_go(cgt_table, 0, 0);
	check(cgt_pushes == 1 && cgt_slot == 0 && cgt_ready == 1 && cgt_table[CG_READY] == 1 && count_of("in the last moment: Dora left the room") == 1,
	      "countdown, host: a player gone right before the go: the call-off goes out instead of the go");
	cgt_room(0);
	cgt_count(2), cgt_count(11), cgt_count(12);
	cgt_empty(3);
	for (int i = 0; i < 10; i++)
		cgt_tick(0);
	check(!cgt_pushes && cgt_table[CG_READY] == 12, "countdown, host: once the go is out, nothing is called off (the others have started)");

	/* 3. his place is still there, but he is not connected any more */
	cgt_room(0);
	cgt_count(2), cgt_count(5);
	cgt_net(1, 0, 0);
	cgt_tick(0);
	int lost = cgt_table[CG_READY] == 1 && cgt_pushes == 1 && count_of("Bert is not connected any more") == 1;
	cgt_tick(0), cgt_count(2), cgt_count(3);
	check(lost && cgt_pushes == 1 && cgt_table[CG_READY] == 3, "countdown, host: a player whose connection is gone stops it too, but not the next start as well");

	/* 4. what does not stop it */
	cgt_room(0);
	cgt_count(2), cgt_count(4);
	cgt_s(2)[CG_TYPE] = CG_BOOT;
	cgt_tick(0);
	cgt_empty(2), cgt_net(2, 0, 0);
	cgt_tick(0), cgt_count(6);
	check(!cgt_pushes && cgt_table[CG_READY] == 6, "countdown, host: a player the host boots himself does not stop it");
	cgt_room(0);
	cgt_count(2);
	cgt_empty(1), cgt_person(5, 1);
	cgt_tick(0), cgt_count(3);
	check(!cgt_pushes && cgt_table[CG_READY] == 3, "countdown, host: a player who only stands in another place is still here");
	cgt_room(0);
	cgt_empty(2), cgt_s(2)[CG_TYPE] = 3; /* a computer player */
	cgt_net(2, 0, 0), cgt_net(3, 0, 0);  /* Dora's data channel was never seen */
	cgt_tick(0), cgt_count(2), cgt_count(3), cgt_empty(2), cgt_tick(0);
	check(!cgt_pushes && cgt_table[CG_READY] == 3, "countdown, host: computer players, and a player who was not in the network list before, do not count");
	cgt_room(0);
	cgt_table[CG_READY] = 12; /* left over from the match before */
	cgt_tick(1), cgt_empty(1), cgt_tick(0), cgt_tick(0);
	int left = !cgt_pushes && cgt_table[CG_READY] == 12;
	cgt_count(2), cgt_count(3), cgt_empty(2), cgt_tick(0);
	check(left && cgt_pushes == 1 && cgt_table[CG_READY] == 1 && count_of("Cleo left the room") == 1,
	      "countdown, host: a 12 left over from the match before is nothing, and the countdown that follows it is watched like any other");
	cgt_room(0);
	cg_enabled = 0;
	cgt_count(5), cgt_empty(1), cgt_tick(0), cgt_table[CG_READY] = 12, cg_go(cgt_table, 0, 0);
	check(cgt_pushes == 1 && cgt_ready == 12, "countdown: CountdownFix=0: the game's own way");
	cgt_room(3);
	cgt_count(2), cgt_empty(1), cgt_tick(0), cgt_tick(0);
	check(!cgt_pushes && cgt_table[CG_READY] == 2, "countdown, guest: calls nothing off");

	/* 5. a guest who took back "ready" too late */
	cgt_room(3);
	cgt_count(2);
	cgt_s(3)[CG_READY] = 0;
	cgt_count(12);
	for (int i = 0; i < 600; i++)
		cgt_tick(0);
	int alone = !cgt_pushes && !cgt_look() && cgt_s(3)[CG_READY] == 0;
	cg_loads(cgt_peer[1]), cg_loads(cgt_peer[3]), cg_loads(0);
	for (int i = 0; i < 100; i++)
		cgt_tick(0);
	check(alone && !cgt_pushes && !cgt_look(), "countdown, guest: \"not ready\" and the go is here: it waits, also when another guest already loads");
	cg_loads(cgt_peer[0]);
	cgt_tick(0), cgt_tick(0), cgt_tick(0);
	int soon = !cgt_pushes;
	cgt_tick(0);
	check(soon && cgt_pushes == 1 && cgt_slot == 3 && cgt_ready == 1 && cgt_s(3)[CG_READY] == 1 && cgt_look() == 1 && cgt_table[CG_READY] == 12 &&
	          count_of("this PC had not (its own slot said") == 1,
	      "countdown, guest: the host's game loads the match: 0.3 s later this PC is ready again and follows");
	for (int i = 0; i < 100; i++)
		cgt_tick(0);
	check(cgt_pushes == 1, "countdown, guest: once is enough");
	cgt_room(3);
	cgt_count(2), cgt_s(3)[CG_READY] = 0;
	cg_loads(cgt_peer[0]); /* his message can be quicker than the go */
	for (int i = 0; i < 20; i++)
		cgt_tick(0);
	int early = !cgt_pushes;
	cgt_count(12);
	for (int i = 0; i < 4; i++)
		cgt_tick(0);
	check(early && cgt_pushes == 1, "countdown, guest: the host's message before the go: it follows when the go is here");
	cgt_room(3);
	cgt_count(2), cgt_s(3)[CG_READY] = 0, cgt_count(12), cgt_tick(0), cgt_count(1);
	for (int i = 0; i < 50; i++)
		cgt_tick(0);
	check(!cgt_pushes && cgt_s(3)[CG_READY] == 0, "countdown, guest: the host calls the start off: this PC stays \"not ready\"");
	cgt_room(3);
	cgt_count(2), cgt_s(1)[CG_READY] = 0, cg_loads(cgt_peer[0]), cgt_count(12);
	for (int i = 0; i < 5; i++)
		cgt_tick(0);
	check(!cgt_pushes && cgt_s(1)[CG_READY] == 1 && cgt_look() == 1 && count_of("another player's slot said") == 1,
	      "countdown, guest: another player's old \"not ready\" does not keep this PC in the room, and nothing is posted for him");
	cgt_room(3);
	cgt_count(2), cg_loads(cgt_peer[0]), cgt_count(12);
	for (int i = 0; i < 300; i++)
		cgt_s(3)[CG_READY] = 0, cgt_tick(0);
	check(cgt_pushes == 3, "countdown, guest: three tries at most");
	cgt_room(3);
	cgt_count(2), cg_loads(cgt_peer[0]), cgt_count(12);
	for (int i = 0; i < 20; i++)
		cgt_tick(0);
	check(!cgt_pushes && !cgt_look(), "countdown, guest: everybody ready: the game starts by itself, nothing is done");
	cgt_room(3);
	cg_loads(cgt_peer[0]);
	cg_tick(cgt_netsys, 0, 0, cgt_now += 100); /* the room is closed */
	cg_loads(cgt_peer[0]);                     /* the match's own messages */
	cgt_tick(1);
	cgt_count(2), cgt_s(3)[CG_READY] = 0, cgt_count(12);
	for (int i = 0; i < 20; i++)
		cgt_tick(0);
	check(!cgt_pushes, "countdown, guest: messages of the match before do not count in the next room");

	/* 6. he chose something else before he follows: the others start without it */
	cgt_room(3);
	cgt_count(2), cgt_s(3)[CG_READY] = 0, cgt_count(12);
	cgt_choose(3, 20), cgt_s(3)[CG_TYPE + 2] = 5, cgt_s(3)[CG_TYPE + 5] = 7;
	cgt_tick(0);
	int back = cgt_s(3)[CG_TYPE + 1] == 13 && !cgt_s(3)[CG_TYPE + 2] && !cgt_s(3)[CG_TYPE + 5] && cgt_pushes == 1 && cgt_slot == 3 && cgt_ready == 0 && cgt_look() == 1 && count_of("what Dora chose later is taken back") == 1;
	*(int *)(cgt_setup + CG_LOOK) = 0;
	cgt_ticks(20);
	int still = cgt_pushes == 1 && !cgt_look() && cgt_s(3)[CG_READY] == 0;
	check(back && still, "countdown, guest: another nation, colour or team chosen after the go is taken back at once and posted, and that alone starts nothing");
	cgt_choose(3, 21), cg_loads(cgt_peer[0]);
	cgt_ticks(4);
	int after = cgt_s(3)[CG_READY] == 0 && cgt_pushes == 2; /* 0.3 s from the look after the one that put it back */
	cgt_tick(0);
	check(after && cgt_s(3)[CG_TYPE + 1] == 13 && cgt_s(3)[CG_READY] == 1 && cgt_look() == 1 && cgt_pushes == 3 && cgt_ready == 1, "countdown, guest: then he follows with the nation he had in the countdown");
	cgt_room(3);
	cgt_count(2), cgt_s(3)[CG_READY] = 0, cgt_choose(3, 20), cgt_tick(0), cgt_tick(0), cgt_count(12);
	check(cgt_s(3)[CG_TYPE + 1] == 13 && cgt_pushes == 1, "countdown, guest: the same when he chose it before the go was here");
	cgt_room(3);
	cgt_count(2), cgt_s(3)[CG_READY] = 0, cgt_count(12), cgt_choose(3, 20), cgt_s(3)[CG_READY] = 1, cgt_tick(0);
	check(cgt_s(3)[CG_TYPE + 1] == 13 && cgt_look() == 1, "countdown, guest: also when he is ready again by his own click");
	cgt_room(3);
	cgt_count(2), cgt_s(1)[CG_READY] = 0, cgt_choose(1, 20), cg_loads(cgt_peer[0]), cgt_count(12);
	cgt_ticks(5);
	check(cgt_s(1)[CG_TYPE + 1] == 11 && cgt_s(1)[CG_READY] == 1 && cgt_look() == 1 && !cgt_pushes, "countdown, guest: another late player's new nation does not come into this PC's match, and nothing is posted for him");
	cgt_room(3);
	cgt_count(2), cgt_choose(1, 15), cgt_tick(0), cgt_choose(2, 16), cgt_count(12);
	cgt_ticks(5);
	check(cgt_s(1)[CG_TYPE + 1] == 15 && cgt_s(2)[CG_TYPE + 1] == 16 && !cgt_pushes && !cgt_look(), "countdown, guest: everybody ready: what comes in during the countdown or with the go is not touched");
	cgt_room(3);
	cgt_count(2), cgt_s(3)[CG_READY] = 0, cgt_count(12), cgt_choose(3, 20), cgt_tick(0), cgt_count(1);
	cgt_choose(3, 22), cgt_ticks(5);
	check(cgt_s(3)[CG_TYPE + 1] == 22, "countdown, guest: the host calls the start off: he may choose again");
	cgt_count(2);
	cgt_s(3)[CG_READY] = 1, cgt_tick(0), cgt_s(3)[CG_READY] = 0, cgt_choose(3, 23), cgt_count(12);
	check(cgt_s(3)[CG_TYPE + 1] == 22, "countdown, guest: the next countdown counts with what it had");

	cgt_room(3);
	cgt_count(2), cgt_s(3)[CG_READY] = 0, cgt_count(12);
	for (int i = 0; i < 300; i++)
		cgt_choose(3, 20), cgt_tick(0);
	check(cgt_pushes == CG_BACKS, "countdown, guest: something that changes a place again and again: IRoN gives up after some times");

	cgt_room(3);
	cgt_count(2), cgt_s(3)[CG_READY] = 0, cg_loads(cgt_peer[0]), cgt_count(12);
	cgt_ticks(2), cgt_choose(3, 20), cgt_tick(0);
	int put = cgt_s(3)[CG_READY] == 0 && cgt_pushes == 1;
	cgt_ticks(3);
	int wait = cgt_s(3)[CG_READY] == 0;
	cgt_tick(0);
	check(put && wait && cgt_s(3)[CG_READY] == 1 && cgt_s(3)[CG_TYPE + 1] == 13, "countdown, guest: he does not follow in the look that puts something back, but 0.3 s later");

	/* 7. rooms into which nobody follows */
	cgt_room(3);
	cgt_count(2), cgt_s(3)[CG_READY] = 0, cg_loads(cgt_peer[0]), cgt_count(12);
	for (int i = 0; i < 300; i++)
		cgt_s(3)[CG_READY] = 0, cgt_tick(0);
	int three = cgt_pushes == 3;
	cgt_count(1), cgt_s(3)[CG_READY] = 1, cgt_count(2), cgt_s(3)[CG_READY] = 0, cgt_count(12);
	cgt_ticks(50);
	int old = cgt_pushes == 3 && cgt_s(3)[CG_READY] == 0;
	cg_loads(cgt_peer[0]), cgt_ticks(5);
	check(three && old && cgt_pushes == 4 && cgt_s(3)[CG_READY] == 1, "countdown, guest: the next countdown in the same room: the host's old message does not count, a new one does, and the tries begin again");
	cgt_room(3);
	cgt_count(2), cgt_s(3)[CG_READY] = 0, cg_loads(cgt_peer[0]), cgt_count(12);
	cgt_empty(1), cgt_choose(3, 20);
	cgt_ticks(50);
	check(!cgt_pushes && !cgt_look() && cgt_s(3)[CG_READY] == 0, "countdown, guest: somebody has left since: the others started with him, this PC does not follow");
	cgt_room(3);
	cgt_s(3)[CG_READY] = 0, cgt_table[CG_READY] = 12, cgt_tick(1), cg_loads(cgt_peer[0]);
	cgt_ticks(50);
	check(!cgt_pushes && !cgt_look() && cgt_s(3)[CG_READY] == 0, "countdown, guest: a 12 left over from the match before is no go, also when the host's game loads something");
	cgt_room(3);
	cgt_s(3)[CG_READY] = 0, cgt_count(2), cg_loads(cgt_peer[0]), cgt_count(12);
	cgt_ticks(50);
	check(!cgt_pushes && !cgt_look(), "countdown, guest: never saw everybody ready in this countdown: it does not know with what the others started, and stays");

	cg_push = 0, cg_enabled = 1, cg_host = cg_open = cg_runs = cg_kept = cg_out = 0;
	zero(cg_men, sizeof cg_men), zero(cg_was, sizeof cg_was);
	zero(seen, sizeof seen);
	exe_base = save;
	VirtualFree(cgt_exe, 0, MEM_RELEASE);
}
