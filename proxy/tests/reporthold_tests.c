/* Unit tests for reporthold.c (fix A's report waits while somebody else is silent). Included by thunk_test.c after reconnect_tests.c.
 * One PC (player 0) waits for player 1 = X, who sends no turns. The clock is ours: the wait loop asks every 20 ms from the first second on,
 * with the game's own count, as slot 62 does. The answers of rh_due are the ones w_waiting acts on. */

#define RHT_T0 7000000u
struct rht_who {
	int from, to; /* silent from .. to (ms after the wait began, 0 = never silent); to = 0: for good */
	int out;      /* the game takes him out at this time, 0 = never */
};
static unsigned char *rht_img, *rht_players, *rht_gi, *rht_peer[8];

/* the first time (ms of the game's count) fix A reports X, -1 = not within `end`. n players; from gap_from to gap_to nobody asks (a vote);
 * from sleep_from to sleep_to this whole PC stands still: nothing comes in either */
static struct { int gap_from, gap_to, sleep_from, sleep_to, repairing; } rht;
static int rht_run(int n, const struct rht_who *w, int end)
{
	int heard[8], first = -1;
	rh_reset();
	for (int i = 0; i < 8; i++) {
		heard[i] = 0;
		*(unsigned short *)(rht_players + i * PLAYER_STRIDE + 0x74) = i < n;
		*(unsigned char **)(rht_players + i * PLAYER_STRIDE + PLAYER_PEER_OFF) = i < n ? rht_peer[i] : 0;
	}
	for (int t = 0; t <= end && first < 0; t += 20) {
		if (t >= rht.sleep_from && t < rht.sleep_to)
			continue;
		for (int i = 0; i < n; i++) {
			int silent = w[i].from && t >= w[i].from && (!w[i].to || t < w[i].to);
			if (!silent && t - heard[i] >= 4000 && t != rht.sleep_to) /* a pulse every 4 s; right after a standstill it is not read yet */
				heard[i] = t;
			if (w[i].to && t >= w[i].to && heard[i] < w[i].to)
				heard[i] = t;
			*(DWORD *)(rht_peer[i] + PEER_PULSE) = RHT_T0 + (DWORD)heard[i];
			if (w[i].out && t >= w[i].out)
				*(unsigned char **)(rht_players + i * PLAYER_STRIDE + PLAYER_PEER_OFF) = 0;
		}
		if (t < 1000 || (t >= rht.gap_from && t < rht.gap_to))
			continue;
		if (!*(unsigned char **)(rht_players + PLAYER_STRIDE + PLAYER_PEER_OFF))
			return -2; /* X himself is out: nobody waits for him any more */
		if (rh_due(1, t, RHT_T0 + (DWORD)t, rht.repairing))
			first = t;
	}
	return first;
}
static void rht_check(int got, int from, int to, const char *what)
{
	char b[300];
	wsprintfA(b, "fix A's hold: %s (%d ms)", what, got);
	check(got >= from && got <= to, b);
}
/* How long can a room stand still? X is heard but sends no turn from 0 on. Up to two others die: the last sign of each at dead[i] (ms, -1 =
 * lives on), and the game takes him out 20 s later, also while a vote is open. Every player taken out opens a vote of `vote` ms, or joins the
 * open one. X goes when this PC has reported him and nobody who died before that is still in (the living ones report as this PC does), and
 * a last vote follows. Returns the ms from his last turn to the end of that last vote; *asked = the part of it without votes. */
static int rht_stand(const int dead[2], int vote, int *asked)
{
	int vote_end = 0, reported = -1, votes = 0;
	rh_reset();
	for (int i = 0; i < 4; i++) { /* 0 = this PC, 1 = X, 2 and 3 may die */
		*(unsigned short *)(rht_players + i * PLAYER_STRIDE + 0x74) = 1;
		*(unsigned char **)(rht_players + i * PLAYER_STRIDE + PLAYER_PEER_OFF) = rht_peer[i];
	}
	for (int t = 1000; t < 900000; t += 50) {
		int in = 0; /* somebody who died before the report and is still in */
		for (int i = 0; i < 4; i++) {
			int d = i < 2 ? -1 : dead[i - 2];
			unsigned char **peer = (unsigned char **)(rht_players + i * PLAYER_STRIDE + PLAYER_PEER_OFF);
			*(DWORD *)(rht_peer[i] + PEER_PULSE) = RHT_T0 + (DWORD)(d < 0 || t < d ? t : d);
			if (d >= 0 && t >= d + 20000 && *peer) {
				*peer = 0;
				if (t >= vote_end && reported < 0)
					vote_end = t + vote, votes += vote;
			}
			in |= d >= 0 && *peer && reported >= 0 && d < reported;
		}
		if (reported >= 0 && !in)
			return *asked = t - votes, t + vote;
		if (t >= vote_end && reported < 0 && rh_due(1, t, RHT_T0 + (DWORD)t, 0))
			reported = t;
	}
	return *asked = -1;
}
/* the longest of all, for `n` others who die at any time */
static int rht_longest(int n, int vote, int *asked)
{
	int most = 0, a;
	*asked = 0;
	for (int i = 0; i <= (n > 0 ? 7 : 0); i++)
		for (int j = 0; j <= (n > 1 ? (vote ? 40 : 15) : 0); j++) {
			int dead[2] = {n > 0 ? i * 4000 : -1, n > 1 ? j * 4000 + 1900 : -1}, all = rht_stand(dead, vote, &a);
			if (a < 0)
				return -1;
			most = all > most ? all : most, *asked = a > *asked ? a : *asked;
		}
	return most;
}
static void test_reporthold(void)
{
	unsigned char *save_base = exe_base;
	int save_ok = exe_ok, save_ms = report_ms, save_on = rh_enabled, save_rc = rc_enabled;
	rht_img = VirtualAlloc(NULL, 0xac0000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	unsigned char *m = VirtualAlloc(NULL, 0x4000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!rht_img || !m) {
		check(0, "fix A's hold: fake game image");
		return;
	}
	rht_players = m, rht_gi = m + 0x1000;
	for (int i = 0; i < 8; i++)
		rht_peer[i] = m + 0x2000 + i * 0x200;
	exe_base = rht_img, exe_ok = 1, report_ms = 20000, rh_enabled = 1, rc_enabled = 1;
	*(unsigned char **)(rht_img + RVA_PLAYERS_PTR) = rht_players, *(unsigned char **)(rht_img + RVA_GAMEINFO_PTR) = rht_gi;
	*(int *)(rht_gi + GAMEINFO_LOCAL_OFF) = 0;
	rht.gap_from = rht.gap_to = rht.sleep_from = rht.sleep_to = rht.repairing = 0;
	cap_clear();

	/* X alone */
	static const struct rht_who none[8];
	rht_check(rht_run(4, none, 90000), 20000, 20020, "X alone hangs, everybody is heard: reported after 20 s, as before");
	check(!count_of("the report waits"), "fix A's hold: nothing is held back then, and no line says so");
	static const struct rht_who x_gone[8] = {{0, 0, 0}, {100, 0, 0}};
	rht_check(rht_run(4, x_gone, 90000), 20000, 20020, "X himself is silent, the others are heard: as before");

	/* X and Y (b1: Y dies, the game takes him out 20 s after it last heard him) */
	static const struct rht_who b1[8] = {{0, 0, 0}, {0, 0, 0}, {100, 0, 20100}};
	cap_clear();
	rht_check(rht_run(3, b1, 90000), 40000, 40020, "Y dies as X stops: no report before the game takes Y out, X has time again, 40 s in all");
	check(count_of("the report waits") == 1, "fix A's hold: one line in the log says that the report waits");
	static const struct rht_who late[8] = {{0, 0, 0}, {0, 0, 0}, {12000, 0, 32000}};
	rht_check(rht_run(3, late, 90000), 40000, 40020, "Y dies 12 s after X stopped: held back as well, 40 s in all");
	static const struct rht_who both[8] = {{0, 0, 0}, {100, 0, 20100}, {100, 0, 20100}};
	rht_check(rht_run(4, both, 90000), -2, -2, "X and Y both silent: the game takes both out after 20 s, no report of ours");
	static const struct rht_who early[8] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 5000}};
	rht_check(rht_run(4, early, 90000), 25000, 25060, "Y leaves 5 s into the wait: X has 20 s from then on");

	/* the vote: nobody asks from Y's removal on */
	rht.gap_from = 20100, rht.gap_to = 60100;
	rht_check(rht_run(3, b1, 120000), 79900, 80200, "a vote of 40 s after Y is out: it does not count, X is not reported the moment it ends");
	rht.gap_from = rht.gap_to = 0;

	/* Y comes back */
	static const struct rht_who back[8] = {{0, 0, 0}, {0, 0, 0}, {2000, 13000, 0}};
	rht_check(rht_run(3, back, 90000), 33000, 33060, "Y is silent and heard again after 13 s: X has 20 s from then on");
	static const struct rht_who back_soon[8] = {{0, 0, 0}, {0, 0, 0}, {4100, 9000, 0}};
	rht_check(rht_run(3, back_soon, 90000), 20000, 20020, "a pulse that is only late (5 s) holds nothing back");

	/* three silent, and somebody who comes and goes: never longer than 40 s */
	static const struct rht_who three[8] = {{0, 0, 0}, {0, 0, 0}, {100, 0, 20100}, {6000, 0, 26000}, {11000, 0, 31000}};
	rht_check(rht_run(5, three, 90000), 40000, 40020, "three silent one after the other: X is reported at 40 s all the same");
	static const struct rht_who for_ever[8] = {{0, 0, 0}, {0, 0, 0}, {100, 0, 0}};
	rht_check(rht_run(3, for_ever, 90000), 40000, 40020, "Y silent and never taken out: 40 s, not longer");

	/* this PC stood still (a window that is dragged): the others' pulses are only read after it */
	rht.sleep_from = 6000, rht.sleep_to = 15000;
	rht_check(rht_run(4, none, 90000), 20000, 20020, "this PC stood still for 9 s: nobody else is called silent for it");
	rht.sleep_from = rht.sleep_to = 0;
	/* the time-outs armed again: a time in the future */
	rh_reset();
	int held = 0;
	for (int i = 0; i < 4; i++) {
		*(unsigned char **)(rht_players + i * PLAYER_STRIDE + PLAYER_PEER_OFF) = rht_peer[i];
		*(DWORD *)(rht_peer[i] + PEER_PULSE) = RHT_T0 + 40000;
	}
	for (int t = 1000; t < 20000; t += 20)
		held |= rh_hold(1, t, RHT_T0 + (DWORD)t);
	check(!held, "fix A's hold: time-outs that were armed again (now + 20 s) are no silence");

	/* the longest a room can stand, all of them with IRoN; a vote takes 90 s from the first vote on, and IRoN votes after 10 s */
	static const int want[3][2] = {{20000, 120000}, {40000, 240000}, {60000, 340000}}; /* how many others die; without votes, with votes of 100 s */
	for (int n = 0; n < 3; n++) {
		char b[200];
		int a0, a1, l0 = rht_longest(n, 0, &a0), l1 = rht_longest(n, 100000, &a1);
		wsprintfA(b, "fix A's hold: X hangs, %d others die at any time: the room stands %d ms at most without votes, %d ms with votes of 100 s", n, l0, l1);
		check(l0 >= want[n][0] - 2500 && l0 <= want[n][0] + 300 && l1 >= want[n][1] - 2500 && l1 <= want[n][1] + 300 && a1 <= want[n][0] + 300, b);
	}

	/* two in the match: every single answer is the one without the hold */
	static const struct rht_who two[4][2] = {{{0, 0, 0}, {0, 0, 0}}, {{0, 0, 0}, {100, 0, 0}}, {{0, 0, 0}, {3000, 11000, 0}}, {{0, 0, 0}, {100, 0, 20100}}};
	static const int gaps[3][4] = {{0, 0, 0, 0}, {5000, 26000, 0, 0}, {0, 0, 5000, 26000}};
	int same = 1;
	for (int i = 0; i < 4; i++)
		for (int j = 0; j < 3; j++)
			for (int r = 0; r < 2; r++) {
				rht.gap_from = gaps[j][0], rht.gap_to = gaps[j][1], rht.sleep_from = gaps[j][2], rht.sleep_to = gaps[j][3], rht.repairing = r;
				rh_enabled = 1;
				int with = rht_run(2, two[i], 90000);
				rh_enabled = 0;
				same &= with == rht_run(2, two[i], 90000) && (with == -1) == (r && i != 3);
			}
	rht.gap_from = rht.gap_to = rht.sleep_from = rht.sleep_to = rht.repairing = 0, rh_enabled = 1;
	check(same, "fix A's hold: two players in the match: 24 waits, each reported at the same moment as without the hold");

	/* the switches */
	rc_enabled = 0;
	rht_check(rht_run(3, b1, 90000), 40000, 40020, "[match] Reconnect=0: the hold works without the repair");
	rht_check(rht_run(4, none, 90000), 20000, 20020, "[match] Reconnect=0: X alone as before");
	rc_enabled = 1, rh_enabled = 0;
	rht_check(rht_run(3, b1, 90000), 20000, 20020, "[netfix] HoldReport=0: reported after 20 s as before");
	rh_enabled = 1, report_ms = 0;
	rht_check(rht_run(3, b1, 90000), -1, -1, "WaitReportSeconds=0: never reported");
	report_ms = 50000;
	rht_check(rht_run(3, b1, 120000), 50000, 50020, "WaitReportSeconds=50: the hold makes it neither shorter nor longer");
	report_ms = 20000;

	/* another player is waited for, and a new wait for the same one: his time begins at 0 */
	rh_reset();
	for (int i = 0; i < 4; i++) { /* four players; player 2 was heard last as the wait began */
		*(unsigned short *)(rht_players + i * PLAYER_STRIDE + 0x74) = 1;
		*(unsigned char **)(rht_players + i * PLAYER_STRIDE + PLAYER_PEER_OFF) = rht_peer[i];
		*(DWORD *)(rht_peer[i] + PEER_PULSE) = RHT_T0 + (i == 2 ? 0 : 19000);
	}
	held = rh_hold(1, 19000, RHT_T0 + 19000);
	*(unsigned char **)(rht_players + 2 * PLAYER_STRIDE + PLAYER_PEER_OFF) = 0;
	int after = rh_hold(1, 19100, RHT_T0 + 19100), other = rh_hold(3, 1000, RHT_T0 + 19200), again = rh_hold(1, 1000, RHT_T0 + 21000);
	check(held && after && !other && !again && !rh.again && rh.waited == 1000, "fix A's hold: a new wait knows nothing of the one before");
	*(unsigned char **)(rht_img + RVA_PLAYERS_PTR) = 0;
	check(!rh_hold(1, 1100, RHT_T0 + 21100), "fix A's hold: no player table: nothing is held back");

	rh_reset();
	exe_base = save_base, exe_ok = save_ok, report_ms = save_ms, rh_enabled = save_on, rc_enabled = save_rc;
	VirtualFree(rht_img, 0, MEM_RELEASE), VirtualFree(m, 0, MEM_RELEASE);
}
