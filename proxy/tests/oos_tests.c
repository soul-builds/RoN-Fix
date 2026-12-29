/* Unit tests for the out-of-sync naming (oos_judge) and the suspicious-message checks (sus_kind / sus_check) in
 * netproxy.c (core v29). Included by thunk_test.c after steaminfo_tests.c (reuses peerA / peerB, mk_refstr, the log
 * capture). */

static unsigned char oos_peerC[0x100], oos_peerD[0x100];

static void test_oos(void)
{
	char line[OOS_LINE], log[700];
	unsigned cs[8] = {0};
	unsigned char *peer[8] = {0};
	int rep[8];
	for (int i = 0; i < 8; i++)
		rep[i] = -1;
	zero(peerA, sizeof peerA);
	zero(peerB, sizeof peerB);
	zero(oos_peerC, sizeof oos_peerC);
	zero(oos_peerD, sizeof oos_peerD);
	mk_refstr(peerA + PEER_NAME, L"Hosty", 0);
	*(unsigned *)(peerA + PEER_FLAGS) = 5; /* this PC */
	mk_refstr(peerB + PEER_NAME, L"Bob", 0);
	*(unsigned *)(peerB + PEER_FLAGS) = 2;
	mk_refstr(oos_peerC + PEER_NAME, L"Cleo", 0);
	mk_refstr(oos_peerD + PEER_NAME, L"Dan", 0);
	peer[0] = peerA, peer[1] = peerB, peer[2] = oos_peerC, peer[3] = oos_peerD;

	/* 0. a name is noted for the log upload as it is read, whatever line it goes into (id_note: known = not written again) */
	{
		char nm[48], many[24];
		zero(id_hash, sizeof id_hash), id_count = id_next = 0;
		read_peer_name(oos_peerC, nm, sizeof nm);
		int noted = id_count;
		id_note("Cleo");
		check(!lstrcmpA(nm, "Cleo") && noted == 1 && id_count == 1, "log upload: a player's name is on the list as soon as it has been read");
		for (int k = 0; k < 1100; k++)
			wsprintfA(many, "Somebody %d", k), id_note(many);
		int full = id_count, at = id_next;
		id_note("Somebody 1099"), id_note("Somebody 200");
		int same = id_next == at;
		id_note("Cleo");
		check(full == 1024 && same && id_next == (at + 1) % 1024, "log upload: more players than the memory of one run: only the oldest are written again");
		zero(id_hash, sizeof id_hash), id_count = id_next = 0;
	}

	/* 1. one game differs from the other three */
	cs[0] = cs[1] = cs[3] = 0x1111, cs[2] = 0x2222;
	oos_judge(cs, peer, rep, 100000, line, log);
	check(!lstrcmpA(line, "IRoN: out of sync: Cleo's game differs from the other 3"), "OOS: the one game that differs from the majority is named");

	/* 2. this PC is the one that differs */
	cs[0] = 0x3333, cs[1] = cs[2] = cs[3] = 0x1111;
	oos_judge(cs, peer, rep, 100000, line, log);
	check(!lstrcmpA(line, "IRoN: out of sync: your game differs from the other 3"), "OOS: this PC differing is said so");

	/* 3. two against two: no majority */
	cs[0] = cs[1] = 0x1111, cs[2] = cs[3] = 0x2222;
	oos_judge(cs, peer, rep, 100000, line, log);
	check(!lstrcmpA(line, "IRoN: out of sync: the games disagree, no majority"), "OOS: a tie is no verdict");

	/* 4. the checksums agree, but a game reported out of sync (message 0x87) */
	cs[0] = cs[1] = cs[2] = cs[3] = 0x1111;
	rep[3] = 4400;
	oos_judge(cs, peer, rep, 100000, line, log);
	int reported = !lstrcmpA(line, "IRoN: out of sync reported by Dan; the checksums here agree");
	rep[3] = -1;
	check(reported, "OOS: a report while the checksums here agree names the reporter");

	/* 5. a dropped player (no object) does not count, nor does a checksum of 0 */
	cs[0] = cs[1] = 0x1111, cs[2] = 0x2222, cs[3] = 0;
	peer[2] = 0;
	oos_judge(cs, peer, rep, 100000, line, log);
	check(line[0] == 0, "OOS: a dropped player's stale checksum is not counted (nothing differs among those present)");
	peer[2] = oos_peerC;

	/* 6. two differ from four: both named */
	unsigned char peerE[0x100], peerF[0x100];
	zero(peerE, sizeof peerE);
	zero(peerF, sizeof peerF);
	mk_refstr(peerE + PEER_NAME, L"Eve", 0);
	mk_refstr(peerF + PEER_NAME, L"Finn", 0);
	peer[4] = peerE, peer[5] = peerF;
	cs[0] = cs[1] = cs[4] = cs[5] = 0x1111, cs[2] = cs[3] = 0x2222;
	oos_judge(cs, peer, rep, 100000, line, log);
	check(!lstrcmpA(line, "IRoN: out of sync: the games of Cleo, Dan differ from the other 4"), "OOS: several games that differ are all named");

	/* 6b. three long names (23 Cyrillic letters = 46 bytes each, the longest read_refstr keeps) that differ: the line stays whole in its buffer and under ms_show's 200 */
	unsigned char peerG[0x100];
	zero(peerG, sizeof peerG);
	static const wchar_t longn[] = L"\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416\x0416";
	mk_refstr(oos_peerC + PEER_NAME, longn, 0);
	mk_refstr(oos_peerD + PEER_NAME, longn, 0);
	mk_refstr(peerG + PEER_NAME, longn, 0);
	peer[6] = peerG;
	cs[0] = cs[1] = cs[4] = cs[5] = 0x1111, cs[2] = cs[3] = cs[6] = 0x2222;
	char guard[OOS_LINE + 64];
	for (int i = 0; i < (int)sizeof guard; i++)
		((volatile char *)guard)[i] = 'Z'; /* volatile: no memset */
	oos_judge(cs, peer, rep, 100000, guard, log);
	int z = 1;
	for (int i = OOS_LINE; i < (int)sizeof guard; i++)
		z &= guard[i] == 'Z';
	check(z && lstrlenA(guard) < 199 && !lstrcmpA(guard + lstrlenA(guard) - 29, ", ... differ from the other 4"),
	      "OOS: three long names that differ: whole names, then ', ...'; the line ends properly and stays in its buffer");
	cs[0] = cs[1] = cs[2] = cs[3] = cs[4] = cs[5] = cs[6] = 0x1111;
	rep[2] = rep[3] = rep[6] = 4000;
	oos_judge(cs, peer, rep, 100000, guard, log);
	z = 1;
	for (int i = OOS_LINE; i < (int)sizeof guard; i++)
		z &= guard[i] == 'Z';
	check(z && lstrlenA(guard) < 200, "OOS: three long names that reported: the line stays in its buffer");
	rep[2] = rep[3] = rep[6] = -1;
	mk_refstr(oos_peerC + PEER_NAME, L"Cleo", 0);
	mk_refstr(oos_peerD + PEER_NAME, L"Dan", 0);
	peer[4] = peer[5] = peer[6] = 0;

	/* 6c. a player who calls himself "this PC" is not this PC; a report for a frame still to come does not count */
	mk_refstr(peerB + PEER_NAME, L"this PC", 0);
	cs[0] = cs[2] = cs[3] = 0x1111, cs[1] = 0x2222;
	oos_judge(cs, peer, rep, 100000, line, log);
	int named = !lstrcmpA(line, "IRoN: out of sync: this PC's game differs from the other 3");
	mk_refstr(peerB + PEER_NAME, L"Bob", 0);
	cs[1] = 0x1111;
	rep[3] = 5000;
	oos_judge(cs, peer, rep, 4000, line, log);
	int future = line[0] == 0;
	oos_judge(cs, peer, rep, 5000, line, log);
	int now_ = !lstrcmpA(line, "IRoN: out of sync reported by Dan; the checksums here agree");
	rep[3] = -1;
	check(named && future && now_, "OOS: this PC is told by its flag, not its name; a report counts only up to the frame now");

	/* 6d. a name that ends in "..." does not cut the list */
	mk_refstr(oos_peerC + PEER_NAME, L"Bob...", 0);
	cs[0] = cs[1] = 0x1111, cs[2] = cs[3] = 0x2222;
	peer[4] = peerE, peer[5] = peerF, cs[4] = cs[5] = 0x1111;
	oos_judge(cs, peer, rep, 100000, line, log);
	check(!lstrcmpA(line, "IRoN: out of sync: the games of Bob..., Dan differ from the other 4"), "OOS: a name ending in '...' is not taken for the list's cut");
	mk_refstr(oos_peerC + PEER_NAME, L"Cleo", 0);
	peer[4] = peer[5] = 0, cs[4] = cs[5] = 0;

	/* 7. suspicious messages: a negative command package length is refused (sender cleared), the rest only logged */
	unsigned char m[16];
	zero(m, sizeof m);
	m[0] = 7, m[5] = 1;
	*(short *)(m + 6) = -2;
	int neg = sus_kind(m, 8);
	*(short *)(m + 6) = 600;
	int big = sus_kind(m, 8);
	*(short *)(m + 6) = 4;
	int ok = sus_kind(m, 12);
	int beyond = sus_kind(m, 10);
	m[5] = 9;
	int idx = sus_kind(m, 12);
	m[5] = 0x85; /* the relay bit: the game re-broadcasts it, not a table index */
	int relay = sus_kind(m, 12);
	unsigned char v[8] = {0x0D, 9, 3}, v2[8] = {0x0D, 4, 3}, v3[8] = {0x4D, 9, 3};
	check(neg == 0 && big == 1 && ok == -1 && beyond == 1 && idx == 2 && relay == -1 && sus_kind(v, 3) == 3 && sus_kind(v2, 3) == -1 && sus_kind(v3, 3) == 3,
	      "suspicious: negative length, oversize, length beyond the message, player index 8+, vote index 8+ are told apart from normal packages");
	/* the game ignores bit 0x40 of the type; a package shorter than its header is read from what the buffer holds */
	m[0] = 0x47, m[5] = 1;
	*(short *)(m + 6) = -2;
	int masked = sus_kind(m, 8);
	m[0] = 7;
	int short_neg = sus_kind(m, 1);
	*(short *)(m + 6) = 4;
	int short_ok = sus_kind(m, 1);
	m[5] = 0x81, *(short *)(m + 6) = -2;
	int relay_neg = sus_kind(m, 8);
	m[0] = 0x0F;
	int other = sus_kind(m, 8);
	check(masked == 0 && short_neg == 0 && short_ok == 4 && relay_neg == 0 && other == -1,
	      "suspicious: type 0x47 is a command package too; a 1-byte one with a negative length left in the buffer is refused; a relayed one too");
	/* an empty message is handled with what the buffer holds: a negative package left there is refused again */
	m[0] = 7, m[5] = 1, *(short *)(m + 6) = -2;
	int empty_neg = sus_kind(m, 0);
	/* a vote whose voter index reaches the drop lists (11+) is refused, also as a 1-byte message read from the buffer */
	unsigned char v4[8] = {0x0D, 20, 0x7f}, v5[8] = {0x0D, 22, 0}, v6[8] = {0x0D, 10, 3}, v7[8] = {0x4D, 11, 0};
	unsigned char v8[8] = {0x0D, 8, 3}, v9[8] = {0x0D, 7, 3};
	check(empty_neg == 0 && sus_kind(v4, 3) == 5 && sus_kind(v5, 3) == 5 && sus_kind(v6, 3) == 3 && sus_kind(v7, 3) == 5 && sus_kind(v4, 1) == 5 &&
	          sus_kind(v6, 1) == 3 && sus_kind(v8, 3) == 3 && sus_kind(v9, 3) == -1,
	      "suspicious: a vote with a voter index of 11 or more is refused (8-10 logged, 7 fine), at any length; an empty message is judged by the buffer");
	/* the boundaries of the command package: 518 data bytes fit a turn entry, 519 do not; player index 8 is out */
	static unsigned char big_m[600];
	big_m[0] = 7, big_m[5] = 1;
	*(short *)(big_m + 6) = 518;
	int fits = sus_kind(big_m, 526);
	*(short *)(big_m + 6) = 519;
	int over = sus_kind(big_m, 527);
	*(short *)(big_m + 6) = 4, big_m[5] = 8;
	int p8 = sus_kind(big_m, 12);
	big_m[5] = 7;
	int p7 = sus_kind(big_m, 12);
	check(fits == -1 && over == 1 && p8 == 2 && p7 == -1, "suspicious: 518 data bytes fit, 519 do not; player index 8 is out, 7 is in");
	m[0] = 7;
	void *snd = peerB;
	unsigned len = 8;
	*(short *)(m + 6) = -2, m[5] = 1;
	sus_reset();
	cap_clear();
	sus_check(ns, m, &snd, &len);
	int refused = snd == 0 && count_of("SUSPICIOUS message from Bob: a command package with a negative length") == 1 && count_of("; refused") == 1 &&
	              count_of("IRoN: blocked a message from Bob that would have crashed the game") == 1;
	snd = peerB;
	*(short *)(m + 6) = 600, len = 8;
	sus_check(ns, m, &snd, &len);
	check(refused && snd == peerB && count_of("a command package longer than a turn entry holds") == 1,
	      "suspicious: the sure crash is refused (sender cleared) and named on screen; the others are only logged");
	snd = peerB, len = 3;
	cap_clear();
	sus_check(ns, v5, &snd, &len);
	int vote_refused = snd == 0 && count_of("a drop vote with a voter index of 11 or more") == 1 && count_of("IRoN: blocked a message") == 0;
	sus_reset(); /* the next match: the line may be shown again */
	snd = peerB;
	sus_check(ns, v5, &snd, &len);
	check(vote_refused && snd == 0 && count_of("IRoN: blocked a message") == 1,
	      "suspicious: the far vote index is refused too; the screen line once per match");
	sus_reset();
}

/* ---- the automatic drop vote (av_tick) and the short-stall line (stall_note), on a fake game image */
static int av_f_voter = -9, av_f_choice = -9, av_f_calls, av_f_defer, av_f_late = -9;
static int *av_f_votes; /* the fake game's vote array: the echo records the vote there */
static DWORD av_f_now = 1000000;
static DWORD WINAPI av_fake_clock(void)
{
	return av_f_now;
}
/* as 0x950510: the vote goes out through netsys slot 22 (w_broadcast -> av_note_out); its echo records it, at once or
 * later (av_f_defer) */
static void __stdcall av_fake_send(int voter, int choice)
{
	unsigned char m[3] = {0x0D, (unsigned char)voter, (unsigned char)choice};
	av_f_voter = voter, av_f_choice = choice, av_f_calls++;
	av_note_out(m, 3);
	if (av_f_defer)
		av_f_late = choice;
	else if (av_f_votes && voter >= 0 && voter < 8)
		av_f_votes[voter] = choice;
}
static void test_match_lines(void)
{
	unsigned char *save_base = exe_base;
	unsigned char *img = VirtualAlloc(NULL, 0xac0000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	static unsigned char players[8 * PLAYER_STRIDE + 0x100], gi[0x300], pB[0x100], pC[0x100], pD[0x100];
	if (!img) {
		check(0, "match lines: fake game image");
		return;
	}
	exe_base = img;
	int *modal_n = (int *)(img + RVA_MODAL_COUNT);
	unsigned char **modal = (unsigned char **)(img + RVA_MODAL_STACK);
	modal[0] = img + 0x1000, modal[1] = img + RVA_DROP_WIN, *modal_n = 2; /* the drop window is open (over another) */
	DWORD *clock = (DWORD *)(img + RVA_VOTE_CLOCK);
	zero(players, sizeof players);
	zero(gi, sizeof gi);
	*(unsigned char **)(img + RVA_PLAYERS_PTR) = players;
	*(unsigned char **)(img + RVA_GAMEINFO_PTR) = gi;
	*(int *)(gi + 0x2a0) = 3; /* this PC is player 3 */
	int *votes = (int *)(img + RVA_VOTES), *pending = (int *)(img + RVA_VOTE_PENDING);
	unsigned char *mask = img + RVA_DROP_MASK;
	static int dl[8] = {5, 5, 5, 5, 5, 5, 5, 5}; /* the dropped players the vote is about: Cleo */
	*(int **)(img + RVA_VOTE_LIST) = dl;
	for (int i = 0; i < 8; i++)
		votes[i] = -1;
	zero(pB, sizeof pB);
	zero(pC, sizeof pC);
	zero(pD, sizeof pD);
	mk_refstr(pB + PEER_NAME, L"Bob", 0);
	mk_refstr(pC + PEER_NAME, L"Cleo", 0);
	mk_refstr(pD + PEER_NAME, L"Dan", 0);
	/* players 1 (Bob) and 3 (this PC) are in; player 5 (Cleo) dropped: no object */
	*(unsigned short *)(players + 1 * PLAYER_STRIDE + 0x74) = 1;
	*(unsigned char **)(players + 1 * PLAYER_STRIDE + PLAYER_PEER_OFF) = pB;
	*(unsigned short *)(players + 3 * PLAYER_STRIDE + 0x74) = 1;
	*(unsigned char **)(players + 3 * PLAYER_STRIDE + PLAYER_PEER_OFF) = peerA;
	av_send = av_fake_send, av_clock = av_fake_clock, av_f_votes = votes, av_seconds = 10, av_f_calls = 0, av_f_defer = 0;
	match_end_reset();
	DWORD t = 7000000;
#define AV_END(at)                     \
	do {                               \
		*pending = 0, *clock = 0;      \
		for (int i_ = 0; i_ < 8; i_++) \
			votes[i_] = -1;            \
		av_tick(at);                   \
	} while (0)
#define DAN_IN(on) (*(unsigned short *)(players + 7 * PLAYER_STRIDE + 0x74) = 1, *(unsigned char **)(players + 7 * PLAYER_STRIDE + PLAYER_PEER_OFF) = (on) ? pD : 0)

	/* 1. a vote opens; nothing before 10 s; at 10 s, nobody having voted, option 3 goes out for this player */
	*pending = 1;
	av_tick(t);
	av_tick(t + 5000);
	int early = av_f_calls;
	cap_clear();
	av_tick(t + 10000);
	check(early == 0 && av_f_calls == 1 && av_f_voter == 3 && av_f_choice == 3 && count_of("after 10 s, voted for you to let the AI take over") == 1 &&
	          count_of("voted 3 himself") == 0,
	      "drop vote: with nobody voting, this player's vote is cast after 10 s as the game's own default (its own send is not taken for a click)");
	av_tick(t + 20000);
	check(av_f_calls == 1, "drop vote: nothing more while nothing changes");

	/* 2. Bob votes 1 later: IRoN follows him; Dan joins and votes 2: IRoN takes its vote back; Dan to 1: follows again */
	votes[1] = 1;
	cap_clear();
	av_tick(t + 21000);
	int followed = av_f_calls == 2 && av_f_choice == 1 && count_of("changed your vote to the other players' choice") == 1;
	DAN_IN(1);
	votes[7] = 2;
	cap_clear();
	av_tick(t + 22000);
	int withdrawn = av_f_calls == 3 && av_f_choice == -1 && count_of("took back the vote it cast for you: the other players chose differently") == 1;
	av_tick(t + 23000);
	votes[7] = 1;
	av_tick(t + 24000);
	check(followed && withdrawn && av_f_calls == 4 && av_f_choice == 1,
	      "drop vote: follows a later vote; takes its vote back when the others disagree; follows again when they agree");
	/* 2b. at most 3 casts per vote: a 4th change only takes the vote back, then the players decide */
	votes[7] = 0, votes[1] = 0;
	av_tick(t + 25000);
	int capped = av_f_calls == 5 && av_f_choice == -1;
	votes[7] = 2, votes[1] = 2;
	cap_clear();
	av_tick(t + 26000);
	check(capped && av_f_calls == 5 && count_of("changed 3 times in this vote") == 1, "drop vote: at most 3 casts per vote, then only taking back");
	DAN_IN(0);
	AV_END(t + 27000);

	/* 3. a vote where the player votes himself: nothing; a click going out just before 10 s (echo not back yet): nothing */
	*pending = 1;
	av_tick(t + 28000);
	votes[3] = 0;
	av_tick(t + 39000);
	int self = av_f_calls == 5;
	AV_END(t + 40000);
	*pending = 1;
	av_tick(t + 41000);
	unsigned char click[3] = {0x0D, 3, 2};
	cap_clear();
	av_note_out(click, 3);
	av_tick(t + 51500);
	check(self && av_f_calls == 5 && count_of("voted 2 himself") == 1, "drop vote: never when the player voted himself, even before his vote came back");
	AV_END(t + 52000);

	/* 3b. IRoN's own vote not back yet: it waits for the echo before it changes anything */
	av_f_defer = 1;
	*pending = 1;
	av_tick(t + 53000);
	av_tick(t + 63000); /* 3 goes out; its echo is late */
	votes[1] = 1;
	av_tick(t + 64000);
	int waited = av_f_calls == 6;
	votes[3] = av_f_late, av_f_defer = 0;
	av_tick(t + 65000);
	check(waited && av_f_calls == 7 && av_f_choice == 1, "drop vote: nothing more until IRoN's own vote has come back");
	AV_END(t + 66000);

	/* 4. nobody else left to vote (Bob is the one dropped): the choice stays the player's */
	dl[0] = 1;
	*pending = 1;
	av_tick(t + 67000);
	cap_clear();
	av_tick(t + 78000);
	check(av_f_calls == 7 && count_of("no other player is left to vote") == 1, "drop vote: the dropped player is no voter; never when nobody else is left");
	dl[0] = 5;
	AV_END(t + 79000);

	/* 5. the game's own guard: no vote from a PC whose network player has flag 8, or with unknown code there */
	static unsigned char fake_ns[0x40], fake_me[0x40], fake_code[8] = {0x8b, 0x41, 0x20, 0x83, 0xe0, 0x08, 0xc3};
	static void *fake_vt[8];
	fake_vt[4] = fake_code;
	*(void ***)fake_me = fake_vt;
	*(unsigned *)(fake_me + 0x20) = 8;
	*(unsigned char **)(fake_ns + 0x28) = fake_me;
	*(unsigned char **)(img + RVA_NETSYS) = fake_ns;
	*pending = 1;
	av_tick(t + 80000);
	cap_clear();
	av_tick(t + 91000);
	int guarded = av_f_calls == 7 && count_of("the game takes no vote from this PC") == 1;
	AV_END(t + 92000);
	*(unsigned *)(fake_me + 0x20) = 4; /* flag 8 clear: the vote goes out */
	*pending = 1;
	av_tick(t + 93000);
	av_tick(t + 104000);
	int allowed = av_f_calls == 8 && av_f_choice == 3;
	AV_END(t + 105000);
	fake_code[0] = 0x90;
	*pending = 1;
	av_tick(t + 106000);
	av_tick(t + 117000);
	check(guarded && allowed && av_f_calls == 8, "drop vote: none where the game's button would send none (flag 8, or unknown code)");
	fake_code[0] = 0x8b;
	*(unsigned char **)(img + RVA_NETSYS) = 0;
	AV_END(t + 118000);

	/* 6. while loading (the vote is pending, its window not open yet) nothing starts; 10 s after the window opens */
	*modal_n = 1; /* only the other window */
	*pending = 1;
	av_tick(t + 119000);
	av_tick(t + 136000);
	int loading = av_f_calls == 8;
	*modal_n = 2;
	av_tick(t + 137000);
	av_tick(t + 146000);
	int not_yet = av_f_calls == 8;
	av_tick(t + 147000);
	check(loading && not_yet && av_f_calls == 9, "drop vote: not while loading (no drop window); 10 s after it opens");
	AV_END(t + 148000);

	/* 7. another player dropped into the vote: the delay starts again; a remaining player reported lost lately: wait */
	*pending = 1;
	av_tick(t + 149000);
	av_tick(t + 156000);
	*pending = 2; /* Dan too (no object: not a voter) */
	av_tick(t + 157000);
	av_tick(t + 160000);
	int restarted = av_f_calls == 9;
	mask[1] = 0x08; /* a PC reported Bob lost */
	av_tick(t + 161000);
	cap_clear();
	av_tick(t + 168000);
	int held = av_f_calls == 9 && count_of("player 1 was reported lost") == 1;
	av_tick(t + 192000);
	check(restarted && held && av_f_calls == 10, "drop vote: a growing vote waits again; a fresh report about a voter holds it 30 s");
	/* 7b. with IRoN's vote standing, a fresh report and a disagreeing vote: the vote is taken back at once, not held */
	mask[1] = 0x0c;
	DAN_IN(1);
	votes[7] = 1;
	av_tick(t + 193000);
	check(av_f_calls == 11 && av_f_choice == -1, "drop vote: a hold never keeps IRoN's own vote standing against the players");
	DAN_IN(0);
	AV_END(t + 194000);
	mask[1] = 0x0c; /* the bits stay (the game clears them only when a session ends): old bits hold nothing */
	*pending = 1;
	av_tick(t + 230000);
	av_tick(t + 241000);
	check(av_f_calls == 12, "drop vote: a report bit from long ago holds nothing");
	mask[1] = 0;
	AV_END(t + 242000);

	/* 8. the last 5 s of the vote's 90 s: nothing changes (each PC applies what it sees at its own deadline) */
	*pending = 1;
	av_tick(t + 243000);
	av_tick(t + 254000); /* 3 */
	*clock = av_f_now - 86000;
	votes[1] = 1;
	cap_clear();
	av_tick(t + 255000);
	int frozen = av_f_calls == 13 && count_of("under 5 s left") == 1;
	*clock = av_f_now - 80000;
	av_tick(t + 256000);
	check(frozen && av_f_calls == 14 && av_f_choice == 1, "drop vote: no change in the last 5 s of the 90 s; before that it follows");
	AV_END(t + 257000);

	/* 9. AutoVoteSeconds=0: off */
	av_seconds = 0;
	*pending = 1;
	av_tick(t + 258000);
	av_tick(t + 280000);
	check(av_f_calls == 14, "drop vote: AutoVoteSeconds=0 = off");
	av_seconds = 10;
	AV_END(t + 281000);
#undef AV_END
#undef DAN_IN

	/* 10. short stalls: the third wait for the same player within a minute names him, then quiet for 2 minutes */
	char line[200];
	match_end_reset();
	int a = stall_note(1, t, line), b = stall_note(1, t + 15000, line), c = stall_note(1, t + 30000, line);
	int named = c && !lstrcmpA(line, "IRoN: the game keeps waiting for Bob (3 short stalls in the last minute)");
	int d = stall_note(1, t + 40000, line);
	int other = stall_note(5, t + 41000, line);
	check(!a && !b && named && !d && !other, "stalls: three short waits for one player in a minute name him once; others are counted apart");
	int e = stall_note(1, t + 100000, line), f = stall_note(1, t + 151000, line), g = stall_note(1, t + 152000, line);
	check(!e && !f && g, "stalls: spread-out waits do not count; after 2 minutes a new run is named again");
	stall_note(2, t + 160000, line);
	stall_note(2, t + 161000, line);
	match_end_reset();
	int h = stall_note(2, t + 162000, line);
	check(!h, "stalls: the count starts afresh in the next match");

	match_end_reset();
	av_send = 0, av_clock = 0, av_f_votes = 0;
	exe_base = save_base;
	VirtualFree(img, 0, MEM_RELEASE);
}
