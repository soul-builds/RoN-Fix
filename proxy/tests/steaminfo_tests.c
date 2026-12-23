/* Unit tests for steaminfo.c (each player's Steam level and game counts in the lobby, this PC only). Included by
 * thunk_test.c after lobbyfix_tests.c (reuses the fake netsys ns, peerA / peerB, set_list, the log capture). Steam's
 * flat calls are fakes that answer per Steam ID. */

static unsigned long long si_f_info[8], si_f_stats_req[8], si_f_played[8];
static int si_f_ninfo, si_f_nstats, si_f_nplayed;
static int si_f_level_of_b, si_f_counts_ready, si_f_played_b = 120, si_f_won_b = 45;
#define si_nshown count_of("LOBBY info: ") /* the log's line per player */

static unsigned char __cdecl si_fake_reqinfo(void *f, unsigned long long id, unsigned char name_only)
{
	(void)f, (void)name_only;
	if (si_f_ninfo < 8)
		si_f_info[si_f_ninfo++] = id;
	return 1;
}
static int __cdecl si_fake_level(void *f, unsigned long long id)
{
	(void)f;
	return id == 76561198000000002ULL ? si_f_level_of_b : 0;
}
static void __cdecl si_fake_played(void *f, unsigned long long id)
{
	(void)f;
	if (si_f_nplayed < 8)
		si_f_played[si_f_nplayed++] = id;
}
static unsigned long long __cdecl si_fake_reqstats(void *s, unsigned long long id)
{
	(void)s;
	if (si_f_nstats < 8)
		si_f_stats_req[si_f_nstats++] = id;
	return 0x1234;
}
static unsigned char __cdecl si_fake_getstat(void *s, unsigned long long id, const char *name, int *out)
{
	(void)s;
	if (!si_f_counts_ready || id != 76561198000000002ULL)
		return 0;
	if (!lstrcmpA(name, "STAT_MULTI_GAMES_PLAYED"))
		*out = si_f_played_b;
	else if (!lstrcmpA(name, "STAT_MULTI_GAMES_WON"))
		*out = si_f_won_b;
	else if (!lstrcmpA(name, "STAT_GAMES_PLAYED") || !lstrcmpA(name, "STAT_GAMES_WON"))
		*out = 9999; /* the totals, with the matches against the computer: never shown */
	else
		return 0;
	return 1;
}
static void si_reset(void)
{
	zero(si_p, sizeof si_p);
	cap_clear();
	si_f_ninfo = si_f_nstats = si_f_nplayed = 0;
	si_last = 0;
}

static void test_steaminfo(void)
{
	static unsigned short idA[20], idB[20], sB[24], sA[24];
	DWORD t = 5000000;
	si_enabled = 1, si_state = 1;
	si_friends = (void *)0x51, si_stats = (void *)0x52;
	si_req_info = si_fake_reqinfo, si_level = si_fake_level, si_played_with = si_fake_played;
	si_req_stats = si_fake_reqstats, si_get_stat = si_fake_getstat;

	/* this PC (A, Steam ID ...1) and B (Steam ID ...2) in the network list */
	zero(seen, sizeof seen);
	zero(peerA, sizeof peerA);
	zero(peerB, sizeof peerB);
	mk_wstr(peerA + PEER_ID, L"AAAA1111AAAA1111", idA);
	mk_refstr(peerA + PEER_NAME, L"Hosty", 0);
	mk_wstr(peerA + 0x5c, L"76561198000000001", sA);
	*(unsigned *)(peerA + PEER_FLAGS) = 5;
	mk_wstr(peerB + PEER_ID, L"BBBB2222BBBB2222", idB);
	mk_refstr(peerB + PEER_NAME, L"Bob", 0);
	mk_wstr(peerB + 0x5c, L"76561198000000002", sB);
	*(unsigned *)(peerB + PEER_FLAGS) = 2;
	set_list(2, peerA, peerB);
	peer_scan(ns, t);

	/* 1. Steam is asked once about B (never about this PC); the line waits while the level and counts are not in */
	si_reset();
	si_f_level_of_b = 0, si_f_counts_ready = 0;
	si_tick(1, 1, t);
	int asked = si_f_ninfo == 1 && si_f_info[0] == 76561198000000002ULL && si_f_nstats == 1 && si_f_nplayed == 1 && si_nshown == 0;
	si_f_level_of_b = 7;
	si_tick(1, 0, t + 1000);
	check(asked && si_nshown == 0 && si_f_ninfo == 1, "player info: Steam asked once about the other player, never about this PC; the line waits for the counts");

	/* 2. the counts arrive: one line with level, games played and won */
	si_f_counts_ready = 1;
	si_tick(1, 0, t + 2000);
	check(si_nshown == 1 && count_of("LOBBY info: Bob: Steam level 7, 120 multiplayer games, 45 won") == 1 && count_of("9999") == 0,
	      "player info: Steam level, multiplayer games played and won in one line, never the totals");
	si_tick(1, 0, t + 3000);
	si_tick(1, 0, t + 9000);
	const struct si_player *known = si_of_peer(peerB);
	check(si_nshown == 1 && known && known->level == 7 && known->have && known->played == 120 && known->won == 45 && !si_of_peer(peerA) && !si_of_peer(0),
	      "player info: each player logged once; what is known is there for his row's help box, nothing about this PC");

	/* 3. counts hidden: after the wait, the line says so */
	si_reset();
	si_f_level_of_b = 3, si_f_counts_ready = 0;
	si_tick(1, 1, t + 20000);
	si_tick(1, 0, t + 25000);
	int early = si_nshown;
	si_tick(1, 0, t + 20000 + SI_WAIT_MS);
	check(early == 0 && si_nshown == 1 && count_of("LOBBY info: Bob: Steam level 3, game counts hidden") == 1,
	      "player info: counts his Steam hides -> said after a few seconds");

	/* 4. level 0 (a new account, or hidden) is said as such */
	si_reset();
	si_f_level_of_b = 0, si_f_counts_ready = 0;
	si_tick(1, 1, t + 40000);
	si_tick(1, 0, t + 40000 + SI_WAIT_MS);
	check(si_nshown == 1 && count_of("LOBBY info: Bob: Steam level 0 (or hidden), game counts hidden") == 1, "player info: level 0 shown as '0 (or hidden)'");

	/* 5. he leaves and comes back: shown again; a new lobby window starts over */
	set_list(1, peerA, 0);
	peer_scan(ns, t + 50000);
	si_tick(1, 0, t + 50000);
	set_list(2, peerA, peerB);
	peer_scan(ns, t + 51000);
	si_f_level_of_b = 4, si_f_counts_ready = 1;
	si_tick(1, 0, t + 51000);
	check(si_nshown == 2 && si_f_ninfo == 2, "player info: a player who left and came back is asked and shown again");

	/* 6. never with the lobby closed, never with PlayerInfo=0, never for a player without a Steam account */
	si_reset();
	si_tick(0, 0, t + 60000);
	si_enabled = 0;
	si_tick(1, 1, t + 62000);
	si_enabled = 1;
	mk_wstr(peerB + 0x5c, L"2535433461530000", sB); /* an Xbox id, not a Steam ID64 */
	set_list(1, peerA, 0);
	peer_scan(ns, t + 63000);
	set_list(2, peerA, peerB);
	peer_scan(ns, t + 64000);
	si_tick(1, 1, t + 64000);
	si_tick(1, 0, t + 64000 + SI_WAIT_MS);
	check(si_f_ninfo == 0 && si_nshown == 0, "player info: nothing with the lobby closed, with PlayerInfo=0, or for a player without a Steam ID");

	/* 7. Steam's interface not reachable: off, said once */
	si_reset();
	si_state = 0, si_friends = 0;
	cap_clear();
	si_tick(1, 1, t + 80000);
	si_tick(1, 0, t + 81000);
	check(si_state == -1 && count_of("LOBBY player info off") == 1 && si_nshown == 0, "player info: no Steam interface -> off, said once");

	/* 8. the game's own player panel: both names are changed, or none */
	{
		static const char won[] = "STAT_GAMES_WON", played[] = "STAT_GAMES_PLAYED", other[] = "STAT_GAMES_LOST_";
		unsigned char a[8] = { 0x68, 0, 0, 0, 0, 0x83, 0xec, 0x60 }, b[8] = { 0x68, 0, 0, 0, 0, 0x83, 0xec, 0x60 };
		*(const char **)(a + 1) = won, *(const char **)(b + 1) = other;
		int wrong_name = si_panel_at(a, b) == 0 && *(const char **)(a + 1) == won;
		*(const char **)(b + 1) = played, b[5] = 0x90;
		int wrong_code = si_panel_at(a, b) == 0 && *(const char **)(a + 1) == won && *(const char **)(b + 1) == played;
		b[5] = 0x83;
		int done = si_panel_at(a, b) == 1 && !lstrcmpA(*(const char **)(a + 1), "STAT_MULTI_GAMES_WON") &&
		           !lstrcmpA(*(const char **)(b + 1), "STAT_MULTI_GAMES_PLAYED") && a[0] == 0x68 && a[5] == 0x83 && b[5] == 0x83;
		check(wrong_name && wrong_code, "player panel: another name or other code -> nothing is changed, not even the first of the two");
		check(done && si_panel_at(a, b) == 0, "player panel: asks for the multiplayer games played and won, changed once");
	}

	si_state = 0, si_friends = si_stats = 0;
	set_list(2, peerA, peerB);
}
