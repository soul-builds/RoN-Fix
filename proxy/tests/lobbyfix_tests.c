/* Unit tests for lobbyfix.c (host-only lobby fixes). Included by thunk_test.c after lobby_tests.c (reuses its
 * fake netsys / players / slot table helpers and the log capture). PlayFab's PFLobbyForceRemoveMember is a fake
 * that records its arguments. */

static void *rm_lobby;
static char rm_id[40], rm_type[40];
static int rm_prevent, rm_calls;
static long __stdcall lf_fake_remove(void *lobby, const void *key, int prevent, void *ctx)
{
	(void)ctx;
	rm_lobby = lobby;
	read_cstr(((const char *const *)key)[0], rm_id, sizeof rm_id);
	read_cstr(((const char *const *)key)[1], rm_type, sizeof rm_type);
	rm_prevent = prevent & 0xff;
	rm_calls++;
	return 0;
}

static void *lf_setup_ptr; /* the exe's "setup window" global */
static unsigned char lf_lu[0x28];
static unsigned short lfidA[20], lfidB[20], lfsB[24], lfslotB[24];
static struct pf_key lf_user = { "AAAA1111AAAA1111", "title_player_account" };

static void lf_reset(DWORD *t)
{
	zero(seen, sizeof seen);
	zero(ghosts, sizeof ghosts);
	zero(slots, sizeof slots);
	slots_valid = 0;
	zero(lf_q, sizeof lf_q);
	zero(lf_pend, sizeof lf_pend);
	zero(lf_booted, sizeof lf_booted);
	zero(lf_ban_click, sizeof lf_ban_click);
	lf_nouts = 0, lf_nbooted = 0;
	lf_last_kick = 0;
	lf_game_lobby = 0;
	rm_calls = 0;
	*t += 60000;
}

/* the host chooses Boot for B (slot 1): the game writes 7 into the slot's type byte at once */
static void lf_boot_slot_b(DWORD t)
{
	tbl[1 * SLOT_SIZE + 0x34] = 7;
	slot_scan(tbl, t);
}

/* ---- core v28: the slot dropdowns as the game builds them, and its add-entry call */
static unsigned char lf_fsetup[0x2200], lf_fcombo[8][0x300], lf_fent[8][16][0x40], *lf_farr[8][16];
static DWORD lf_fcol[3] = {1, 2, 3};
static const WCHAR *lf_added_text;
static int lf_adds;
static int THISCALL lf_fake_add(void *combo, void *gs, int value, DWORD a, DWORD b, DWORD c, DWORD d, DWORD e, DWORD f, DWORD g, DWORD h)
{
	(void)a, (void)b, (void)c, (void)d, (void)e, (void)f, (void)g, (void)h;
	unsigned char *cb = combo;
	int k = (int)((cb - lf_fcombo[0]) / sizeof lf_fcombo[0]), n = *(int *)(cb + 0x274);
	if (k < 0 || k > 7 || n >= 16)
		return 0;
	zero(lf_fent[k][n], 0x40);
	*(int *)(lf_fent[k][n] + 0x18) = value;
	lf_farr[k][n] = lf_fent[k][n];
	*(int *)(cb + 0x274) = n + 1;
	lf_added_text = *(const WCHAR *const *)gs;
	lf_adds++;
	return 1;
}
static void lf_fake_menus(int boot_greyed_mask)
{
	static const int rows[7] = {0, 4, 5, 7, 1, 2, 3};
	zero(lf_fsetup, sizeof lf_fsetup);
	for (int i = 0; i < 8; i++) {
		zero(lf_fcombo[i], sizeof lf_fcombo[i]);
		for (int r = 0; r < 7; r++) {
			zero(lf_fent[i][r], 0x40);
			*(int *)(lf_fent[i][r] + 0x18) = rows[r];
			if (rows[r] == 7 && (boot_greyed_mask >> i & 1))
				*(DWORD *)(lf_fent[i][r] + 0x38) = 4;
			lf_farr[i][r] = lf_fent[i][r];
		}
		*(int *)(lf_fcombo[i] + 0x274) = 7;
		*(unsigned char ***)(lf_fcombo[i] + 0x280) = lf_farr[i];
		*(unsigned char **)(lf_fsetup + 0x20bc + 4 * i) = lf_fcombo[i];
	}
}
static int lf_rows_with(int i, int value)
{
	int n = 0;
	for (int r = 0; r < *(int *)(lf_fcombo[i] + 0x274); r++)
		if (*(int *)(lf_farr[i][r] + 0x18) == value)
			n++;
	return n;
}
static void *cmd_self;
static int cmd_control, cmd_value, cmd_calls;
static int THISCALL lf_fake_cmd(void *self, int control, int value)
{
	cmd_self = self, cmd_control = control, cmd_value = value, cmd_calls++;
	return 0;
}
static unsigned char *lf_fake_netsys_ptr;

/* a slot as the game fills it: +0x00 PlayFab entity id, +0x18 Steam ID (both longer than 7 chars: heap strings) */
static unsigned short lfh[8][24], lfhb[8][24];
static void lf_set_slot(int i, const wchar_t *ent, const wchar_t *steam, unsigned char ready)
{
	unsigned char *s = tbl + i * SLOT_SIZE;
	zero(s, SLOT_SIZE);
	if (ent) {
		mk_wstr(s, ent, lfh[i]);
		mk_wstr(s + 0x18, steam, lfhb[i]);
		s[0x34] = 1;
		s[SLOT_READY_OFF] = ready;
	} else
		s[0x34] = 4;
}

/* writes the ban file with a time stamp `bump` seconds ahead: what the core watches to see that it changed */
static void lf_write_bans(const char *path, const char *text, int bump)
{
	HANDLE w = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD x;
	FILETIME ft;
	ULARGE_INTEGER u;
	WriteFile(w, text, (DWORD)lstrlenA(text), &x, NULL);
	GetSystemTimeAsFileTime(&ft);
	u.LowPart = ft.dwLowDateTime, u.HighPart = ft.dwHighDateTime;
	for (int i = 0; i < bump; i++)
		u.QuadPart += 10000000ULL;
	ft.dwLowDateTime = u.LowPart, ft.dwHighDateTime = u.HighPart;
	SetFileTime(w, NULL, NULL, &ft);
	CloseHandle(w);
}

/* the ban file is exactly this text; text 0 = there is no file */
static int lf_file_is(const char *path, const char *text)
{
	static char b[4096];
	DWORD got = 0;
	HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return !text;
	ReadFile(f, b, sizeof b - 1, &got, NULL);
	CloseHandle(f);
	b[got] = 0;
	return text && !lstrcmpA(b, text);
}
/* PlayFab reports B joining this room */
static void lf_join_b(void *lobby, DWORD t)
{
	static struct pf_added add = { 2, 0, { "BBBB2222BBBB2222", "title_player_account" } };
	add.lobby = lobby;
	pf_log_change((const unsigned char *)&add, t);
}
/* the ban list in the lobby: a banned player's removals in one room, the rows, the unban */
static void test_banlist(const char *path)
{
	DWORD t = 90000000;
	static char big[8192], newp[MAX_PATH + 8];
	void *room = (void *)0x7d00;
	wsprintfA(newp, "%s.new", path);

	/* 1. removed without preventRejoin at every join, once per join; from the 4th removal in one room with it */
	lf_reset(&t);
	lf_write_bans(path, "BBBB2222BBBB2222 76561198000000002  # Bob, banned 2026-12-22\r\n", 5);
	lf_nbans = 0, lf_ban_check = 0;
	lf_on_lobby_created(room);
	cap_clear();
	int ok = 1;
	for (int i = 1; i <= 3; i++) {
		lf_join_b(room, t);
		lf_tick(ns, t + 10);
		ok &= rm_calls == i && rm_prevent == 0;
		lf_tick(ns, t + 700);
		ok &= rm_calls == i;
		t += 2000;
	}
	check(ok && count_of("(on the ban list): removed from the PlayFab lobby (removal ") == 3 && count_of("removed again at every return until unbanned") == 3,
	      "banlist: a banned player is removed at each of the first 3 joins, once each, rejoin not blocked");
	lf_join_b(room, t);
	lf_tick(ns, t + 10);
	check(rm_calls == 4 && rm_prevent == 1 && count_of("(removal 4 in this room), rejoin blocked: unbanned or not, only a new room lets this player in again") == 1,
	      "banlist: the 4th removal in one room blocks the rejoin, and the log says so");
	lf_join_b(room, t + 1000);
	lf_tick(ns, t + 1010);
	check(rm_calls == 4, "banlist: nothing more to remove once PlayFab keeps the player out");
	lf_ban_rows();
	cap_clear();
	check(lf_nrows == 1 && lf_unban(&lf_rows[0]) == 1 && count_of("Bob unbanned in the lobby (1 line, 0 bans left); removed too often from the room now open") == 1,
	      "banlist: unbanned after the 4th removal: the log says only the next room lets the player in");
	lf_write_bans(path, "BBBB2222BBBB2222  # Bob, banned 2026-12-22\r\n", 6);
	lf_ban_check = 0;
	rm_calls = 0;
	lf_on_lobby_created((void *)0x7d01);
	lf_join_b((void *)0x7d01, t + 3000);
	lf_tick(ns, t + 3010);
	check(rm_calls == 1 && rm_prevent == 0, "banlist: a new room counts from the start");

	/* 2. removed, but his game stays in the network list: once more after 10 s, not at every tick */
	lf_reset(&t);
	lf_on_lobby_created((void *)0x7d02);
	peer_scan(ns, t);
	for (int i = 1; i < 98; i++)
		lf_tick(ns, t + i * 100);
	int before = rm_calls;
	for (int i = 98; i < 110; i++)
		lf_tick(ns, t + i * 100);
	check(before == 1 && rm_calls == 2 && rm_prevent == 0, "banlist: a removed player who stays connected is removed again after 10 s, not before");

	/* 3. unban, then a join in the same room: let in; a removal still waiting is dropped */
	lf_reset(&t);
	lf_on_lobby_created((void *)0x7d03);
	lf_join_b((void *)0x7d03, t);
	lf_tick(ns, t + 10);
	int first = rm_calls;
	lf_join_b((void *)0x7d03, t + 100); /* back already: this removal waits for the gap */
	lf_tick(ns, t + 110);
	lf_ban_rows();
	cap_clear();
	int un = lf_unban(&lf_rows[0]);
	lf_tick(ns, t + 700);
	lf_join_b((void *)0x7d03, t + 6000);
	lf_tick(ns, t + 6010);
	check(first == 1 && un == 1 && rm_calls == 1 && lf_nbans == 0 && lf_file_is(path, 0) && count_of("Bob unbanned in the lobby (1 line, 0 bans left)") == 1 &&
	          count_of("removed too often") == 0,
	      "banlist: unbanned while the room is open: the player can join that room; the last ban takes the file with it");

	/* 4. the rows: newest first; several ids per line, a player on two lines, hand-written lines, comments */
	static const char list[] = "# my bans\r\n"
	                           "AAAA0000AAAA0001 76561198000000011  # Ann, banned 2026-12-01\r\n"
	                           "\r\n"
	                           "BBBB2222BBBB2222  # Bob, banned 2026-12-02\r\n"
	                           "76561198000000013\t# just a note\r\n"
	                           "not-an-id  # nobody\r\n"
	                           "3F\n"
	                           "bbbb2222bbbb2222 76561198000000002 # Bob, banned again, banned 2026-12-20";
	lf_write_bans(path, list, 7);
	lf_ban_check = 0;
	lf_bans_load(t);
	check(lf_nbans == 7 && lf_ban_rows() == 4 && lf_nrows == 4 && !lstrcmpW(lf_rows[0].name, L"Bob, banned again") && !lstrcmpW(lf_rows[0].date, L"2026-12-20") &&
	          lf_rows[0].nid == 2 && !lstrcmpW(lf_rows[1].name, L"3F") && !lf_rows[1].date[0] && !lstrcmpW(lf_rows[2].name, L"just a note") &&
	          !lstrcmpW(lf_rows[3].name, L"Ann") && lf_rows[3].nid == 2,
	      "banlist: a row per banned player, newest first, by name, else the note, else the id; comments are no bans");
	cap_clear();
	un = lf_unban(&lf_rows[0]);
	check(un == 1 && lf_file_is(path, "# my bans\r\nAAAA0000AAAA0001 76561198000000011  # Ann, banned 2026-12-01\r\n\r\n76561198000000013\t# just a note\r\n"
	                                  "not-an-id  # nobody\r\n3F\n") &&
	          !lf_banned("BBBB2222BBBB2222") && !lf_banned("76561198000000002") && lf_banned("AAAA0000AAAA0001") && lf_banned("3f") && lf_nbans == 4 &&
	          count_of("(2 lines, 3 bans left)") == 1 && GetFileAttributesA(newp) == INVALID_FILE_ATTRIBUTES,
	      "banlist: an unban takes every line of that player and leaves every other byte; in memory at once");
	lf_ban_check = 0;
	lf_bans_load(t);
	check(lf_nbans == 4, "banlist: read again from the file: the same bans");
	un = lf_ban_rows();
	for (int k = 0; k < 3; k++)
		un = un * 10 + lf_unban(&lf_rows[k]);
	check(un == 3111 && lf_nbans == 0 && lf_file_is(path, 0) && lf_ban_rows() == 0 && lf_nrows == 0, "banlist: the last ban removed: no file, nobody banned, no row");

	/* 5. names: no '#' (the game's codes in a row), UTF-8, else the ANSI code page, a long one cut */
	lf_write_bans(path, "11  # #ICON87 Bob\x01, banned 2026-12-02\r\n12 # Ren\xC3\xA9" "e\r\n13 # Ren\xE9\r\n"
	                    "14 # 0123456789012345678901234567890123456789012345678901234567890123456789\r\n15 #\r\n", 8);
	check(lf_ban_rows() == 5 && !lstrcmpW(lf_rows[4].name, L"ICON87 Bob") && !lstrcmpW(lf_rows[3].name, L"Ren\x00e9" L"e") && lstrlenW(lf_rows[2].name) == 4 &&
	          lstrlenW(lf_rows[1].name) == 63 && !lstrcmpW(lf_rows[0].name, L"15"),
	      "banlist: odd letters in a name: no '#' or control characters, UTF-8 and ANSI read, long names cut");

	/* 6. more than 40 */
	int n = 0;
	for (int k = 1; k <= 45; k++)
		n += wsprintfA(big + n, "%X  # P%d, banned 2026-12-%02d\r\n", 0xA000 + k, k, 1 + k % 28);
	lf_write_bans(path, big, 9);
	check(lf_ban_rows() == 45 && lf_nrows == 40 && !lstrcmpW(lf_rows[0].name, L"P45") && !lstrcmpW(lf_rows[39].name, L"P6"), "banlist: 45 bans: the newest 40 as rows");

	/* 7. the file held by another program: nothing changed, done once it is free */
	lf_write_bans(path, "BBBB2222BBBB2222  # Bob, banned 2026-12-22\r\nCCCC3333CCCC3333  # Carl", 10);
	lf_ban_check = 0;
	lf_bans_load(t);
	lf_ban_rows();
	HANDLE hold = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	un = lf_unban(&lf_rows[1]);
	int held = lf_banned("BBBB2222BBBB2222") && GetFileAttributesA(newp) == INVALID_FILE_ATTRIBUTES;
	CloseHandle(hold);
	check(un == 0 && held && lf_unban(&lf_rows[1]) == 1 && lf_file_is(path, "CCCC3333CCCC3333  # Carl") && !lf_banned("BBBB2222BBBB2222"),
	      "banlist: a file held by another program: still banned, unbanned when it is free");

	/* 8. a ban after a last line without its end gets a line of its own */
	lf_ban_add("DDDD4444DDDD4444", "", "Dan");
	lf_nbans = 0, lf_ban_check = 0;
	lf_bans_load(t);
	check(lf_nbans == 2 && lf_banned("DDDD4444DDDD4444") && lf_ban_rows() == 2 && !lstrcmpW(lf_rows[0].name, L"Dan") && lf_rows[0].date[0],
	      "banlist: a ban added after a line without its end is not lost in its comment");
	DeleteFileA(path);
	lf_nbans = 0, lf_ban_check = 0;
	lf_reset(&t);
}

/* B leaves his slot 1 (cleared) while staying connected */
static void lf_clear_slot_b(DWORD t)
{
	lf_set_slot(1, 0, 0, 0);
	slot_scan(tbl, t);
}

static void test_lobbyfix(void)
{
	DWORD t = 900000;
	char path[MAX_PATH], buf[600];
	exe_base = (unsigned char *)&lf_setup_ptr - RVA_SETUPWIN_PTR; /* exe_base + RVA_SETUPWIN_PTR = &lf_setup_ptr */
	lf_setup_ptr = (void *)0x1234;
	pf_remove_orig = lf_fake_remove;
	pf_post_orig = fake_post;
	lf_enabled = 1, lf_bootkick = 1, lf_spamkick = 12, lf_test_shift = 0;
	GetTempPathA(MAX_PATH - 40, path);
	lstrcatA(path, "ronfix-test-bans.txt");
	DeleteFileA(path);
	lstrcpyA(lf_ban_path, path);
	lf_nbans = 0, lf_ban_check = 0;
	lstrcpyA(pf_user, "AAAA1111AAAA1111");

	/* host A (this PC), remote B with a Steam ID */
	zero(ns, sizeof ns);
	zero(peerA, sizeof peerA);
	zero(peerB, sizeof peerB);
	mk_wstr(peerA + PEER_ID, L"AAAA1111AAAA1111", lfidA);
	mk_refstr(peerA + PEER_NAME, L"Hosty", 0);
	*(unsigned *)(peerA + PEER_FLAGS) = 5;
	mk_wstr(peerB + PEER_ID, L"BBBB2222BBBB2222", lfidB);
	mk_refstr(peerB + PEER_NAME, L"Bob", 0);
	mk_wstr(peerB + 0x5c, L"76561198000000002", lfsB);
	*(unsigned *)(peerB + PEER_FLAGS) = 2;
	*(unsigned *)(ns + NETSYS_FLAGS) = 0x17; /* lobby, host */
	set_list(2, peerA, peerB);

	lf_reset(&t);
	peer_scan(ns, t);
	lf_set_slot(0, L"AAAA1111AAAA1111", L"76561198000000001", 0);
	lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	for (int i = 2; i < 8; i++)
		lf_set_slot(i, 0, 0, 0);
	slot_scan(tbl, t);
	cap_clear();

	/* 1. game lobby handle not known yet: a boot is not turned into a removal */
	lf_clear_slot_b(t + 100);
	lf_tick(ns, t + 2000);
	check(rm_calls == 0, "lobbyfix: nothing removed while the game lobby's handle is unknown");

	/* 2. the host posts lobby data -> that is the game lobby; the boot becomes a real kick */
	pf_log_post((void *)0x6000, &lf_user, lf_lu, 0, 0, t + 2100);
	ghosts[1].kick_queued = 0;
	lf_tick(ns, t + 2200);
	check(rm_calls == 1 && rm_lobby == (void *)0x6000 && !lstrcmpA(rm_id, "BBBB2222BBBB2222") && !lstrcmpA(rm_type, "title_player_account") && rm_prevent == 0,
	      "lobbyfix: the ghost of a boot -> PFLobbyForceRemoveMember(game lobby, Bob, title_player_account), rejoin allowed");
	check(count_of("LOBBY KICK Bob (booted by the host): removed from the PlayFab lobby, free to join again") == 1, "lobbyfix: the kick is logged (a boot is no ban)");
	if (rm_calls != 1) { say("--- captured log:\r\n"); say(cap); }
	lf_tick(ns, t + 5000);
	check(rm_calls == 1, "lobbyfix: the same player is removed only once");

	/* 3. a slot cleared and taken again within 1.5 s (a move, not a boot): nothing */
	lf_reset(&t);
	peer_scan(ns, t);
	lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	slot_scan(tbl, t);
	pf_log_post((void *)0x6000, &lf_user, lf_lu, 0, 0, t);
	lf_clear_slot_b(t + 100);
	lf_set_slot(2, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	slot_scan(tbl, t + 600);
	lf_tick(ns, t + 3000);
	check(rm_calls == 0, "lobbyfix: a player who is back in a slot within 1.5 s is not removed");
	lf_set_slot(2, 0, 0, 0);

	/* 4. Shift + boot = ban: written to ronfix-bans.txt (entity id + Steam ID) when the boot is chosen, and the
	 * player removed when he is still connected 1.5 s later */
	lf_reset(&t);
	peer_scan(ns, t);
	lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	slot_scan(tbl, t);
	pf_log_post((void *)0x6000, &lf_user, lf_lu, 0, 0, t);
	cap_clear();
	lf_test_shift = 1;
	lf_boot_slot_b(t + 50);
	lf_test_shift = 0;
	lf_tick(ns, t + 60);
	lf_clear_slot_b(t + 300);
	lf_tick(ns, t + 2000);
	DWORD got = 0;
	HANDLE f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f != INVALID_HANDLE_VALUE) {
		ReadFile(f, buf, sizeof buf - 1, &got, NULL);
		CloseHandle(f);
	}
	buf[got] = 0;
	check(rm_calls == 1 && count_of("(booted, on the ban list)") == 1 && count_of("LOBBY ban list: Bob added") == 1 &&
	          count_of("LOBBY Bob booted from slot 1: banned (ronfix-bans.txt), kept out until unbanned") == 1,
	      "lobbyfix: Shift + boot = ban at the boot, and the player who stays connected is removed");
	int has = 0;
	for (char *p = buf; *p; p++)
		if (!has && p[0] == 'B' && p[1] == 'B' && p[2] == 'B' && p[3] == 'B')
			has = 1;
	check(has && got > 40, "lobbyfix: ronfix-bans.txt holds Bob's entity id and Steam ID");

	/* 5. ban list: a banned player is removed as soon as PlayFab reports him joining (new lobby) */
	lf_reset(&t);
	lf_nbans = 0, lf_ban_check = 0;
	lf_on_lobby_created((void *)0x7000);
	static struct pf_added add = { 2, (void *)0x7000, { "BBBB2222BBBB2222", "title_player_account" } };
	cap_clear();
	pf_log_change((const unsigned char *)&add, t);
	lf_tick(ns, t + 10);
	check(rm_calls == 1 && rm_lobby == (void *)0x7000 && count_of("LOBBY KICK BBBB2222BBBB2222 (on the ban list)") == 1 && count_of("LOBBY ban list: 2 entries") == 1,
	      "lobbyfix: a banned player joining is removed at once (ban list read from the file)");

	/* 6. ban by Steam ID alone, found in the network list */
	lf_reset(&t);
	{
		HANDLE w = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		DWORD x;
		static const char only_steam[] = "# test\r\n76561198000000002  # Bob by Steam ID\r\n";
		WriteFile(w, only_steam, sizeof only_steam - 1, &x, NULL);
		CloseHandle(w);
	}
	lf_nbans = 0, lf_ban_check = 0;
	lf_on_lobby_created((void *)0x7100);
	peer_scan(ns, t);
	lf_tick(ns, t + 10);
	check(rm_calls == 1 && !lstrcmpA(rm_id, "BBBB2222BBBB2222"), "lobbyfix: a player banned by Steam ID is removed from the network list");
	/* 6b. he was quicker: PlayFab has let him go, but he holds a place in the room: the game's own Boot as well, not before 1.5 s */
	{
		static unsigned char fsetup[16], *fsetup_ptr = fsetup;
		unsigned char **s_pp = ml_setup_pp;
		lf_cmd_fn s_cmd = lf_cmd_orig;
		ml_setup_pp = &fsetup_ptr, lf_cmd_orig = lf_fake_cmd, cmd_calls = 0;
		lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
		slot_scan(tbl, t + 20);
		lf_tick(ns, t + 1000);
		int early = cmd_calls;
		lf_tick(ns, t + 1700);
		check(!early && cmd_calls == 1 && cmd_self == fsetup && cmd_control == 1 && cmd_value == 7 && rm_calls == 1 && count_of("still has a place in the room: booted") == 1,
		      "lobbyfix: a banned player who holds a place in the room is booted out of it");
		ml_setup_pp = s_pp, lf_cmd_orig = s_cmd;
	}

	/* 6b. unban while the game runs: the RoN-Fix window moves a new ronfix-bans.txt over the old one (or deletes
	 * it when no ban is left). The core sees the new time stamp at its next 5 s check; no restart. */
	lf_reset(&t);
	lf_write_bans(path, "76561198000000002  # Bob, banned 2026-11-27\r\n", 1);
	lf_nbans = 0, lf_ban_check = 0;
	lf_on_lobby_created((void *)0x7300);
	peer_scan(ns, t);
	lf_tick(ns, t + 10);
	int banned = rm_calls;
	lf_write_bans(path, "CCCC3333CCCC3333  # Carl, banned 2026-11-27\r\n", 2); /* Bob unbanned, Carl stays */
	cap_clear();
	rm_calls = 0, lf_last_kick = 0;
	zero(lf_q, sizeof lf_q);
	lf_on_lobby_created((void *)0x7301);
	lf_tick(ns, t + 1000);
	int within_5s = rm_calls;
	rm_calls = 0, lf_last_kick = 0;
	zero(lf_q, sizeof lf_q);
	lf_on_lobby_created((void *)0x7302);
	lf_tick(ns, t + 5100);
	check(banned == 1 && within_5s == 1 && rm_calls == 0 && count_of("LOBBY ban list: 1 entry from") == 1,
	      "lobbyfix: unbanned in the file while the game runs -> let in from the next 5 s check on");
	lf_write_bans(path, "76561198000000002  # Bob, banned 2026-11-28\r\n", 3);
	rm_calls = 0, lf_last_kick = 0;
	zero(lf_q, sizeof lf_q);
	lf_on_lobby_created((void *)0x7303);
	lf_tick(ns, t + 10200);
	banned = rm_calls;
	DeleteFileA(path);
	rm_calls = 0, lf_last_kick = 0;
	zero(lf_q, sizeof lf_q);
	lf_on_lobby_created((void *)0x7304);
	lf_tick(ns, t + 15300);
	check(banned == 1 && rm_calls == 0 && lf_nbans == 0, "lobbyfix: ban file deleted (last ban unbanned) -> nobody banned");

	/* 7. ready spam: 11 toggles in 5 s no, 12 yes */
	lf_reset(&t);
	DeleteFileA(path);
	lf_nbans = 0, lf_ban_check = 0;
	peer_scan(ns, t);
	lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	slot_scan(tbl, t);
	lf_on_lobby_created((void *)0x7200);
	for (int k = 1; k <= 11; k++) {
		tbl[1 * SLOT_SIZE + SLOT_READY_OFF] = (unsigned char)(k & 1);
		slot_scan(tbl, t + k * 300);
	}
	lf_tick(ns, t + 3400);
	check(rm_calls == 0, "lobbyfix: 11 ready toggles in 5 s are not removed");
	tbl[1 * SLOT_SIZE + SLOT_READY_OFF] = 0;
	slot_scan(tbl, t + 3600);
	tbl[1 * SLOT_SIZE + SLOT_READY_OFF] = 0; /* (no change) */
	lf_tick(ns, t + 3700);
	check(rm_calls == 1 && count_of("(ready toggled 12 times in 5 s)") == 1, "lobbyfix: 12 ready toggles in 5 s remove the spammer");

	/* 8. never as non-host, never in a running game, never during the start countdown, never ourselves */
	lf_reset(&t);
	peer_scan(ns, t);
	lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	slot_scan(tbl, t);
	lf_on_lobby_created((void *)0x7300);
	*(unsigned *)(ns + NETSYS_FLAGS) = 0x16; /* not host */
	lf_clear_slot_b(t + 100);
	cap_clear();
	lf_tick(ns, t + 2000);
	check(rm_calls == 0, "lobbyfix: a non-host never removes anyone");
	lf_kick("BBBB2222BBBB2222", "Bob", "test", 0);
	lf_tick(ns, t + 2100);
	check(rm_calls == 0 && count_of("LOBBY not removing Bob (test): not the host") == 1, "lobbyfix: a queued removal is dropped (and said) when not the host");
	*(unsigned *)(ns + NETSYS_FLAGS) = 0x57; /* in game */
	lf_kick("BBBB2222BBBB2222", "Bob", "test", 0);
	lf_tick(ns, t + 2200);
	check(rm_calls == 0 && count_of("the game is running") == 1, "lobbyfix: nothing in a running game");
	*(unsigned *)(ns + NETSYS_FLAGS) = 0x17;
	zero(ghosts, sizeof ghosts); /* forget the boot made while not host */
	lf_set_slot(0, L"AAAA1111AAAA1111", L"76561198000000001", 5); /* countdown */
	slot_scan(tbl, t + 2300);
	lf_kick("BBBB2222BBBB2222", "Bob", "test", 0);
	lf_tick(ns, t + 2400);
	check(rm_calls == 0 && count_of("the game is starting") == 1, "lobbyfix: nothing during the start countdown");
	lf_set_slot(0, L"AAAA1111AAAA1111", L"76561198000000001", 0);
	slot_scan(tbl, t + 2500);
	lf_setup_ptr = 0;
	lf_kick("BBBB2222BBBB2222", "Bob", "test", 0);
	lf_tick(ns, t + 2600);
	check(rm_calls == 0 && count_of("no lobby open") == 1, "lobbyfix: nothing without an open lobby");
	lf_setup_ptr = (void *)0x1234;
	lf_kick("AAAA1111AAAA1111", "Hosty", "test", 0);
	lf_tick(ns, t + 2700);
	check(rm_calls == 0, "lobbyfix: never this PC's own player");

	/* 9. two removals queued: one now, the next after 500 ms */
	lf_reset(&t);
	lf_on_lobby_created((void *)0x7400);
	slot_scan(tbl, t);
	lf_kick("BBBB2222BBBB2222", "Bob", "one", 0);
	lf_kick("CCCC3333CCCC3333", "Cy", "two", 0);
	lf_tick(ns, t + 10);
	lf_tick(ns, t + 200);
	check(rm_calls == 1, "lobbyfix: at most one removal per 500 ms");
	lf_tick(ns, t + 600);
	check(rm_calls == 2 && !lstrcmpA(rm_id, "CCCC3333CCCC3333"), "lobbyfix: the next one follows");

	/* 10. core v28: a booted player's own game leaves within 0.1-0.5 s (every boot in the logs). A boot is no ban (the
	 * user, 2026-12-06): nothing removed while he leaves, and he may join the same room again */
	lf_reset(&t);
	DeleteFileA(path);
	lf_nbans = 0, lf_ban_check = 0;
	set_list(2, peerA, peerB);
	peer_scan(ns, t);
	lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	slot_scan(tbl, t);
	lf_on_lobby_created((void *)0x7500);
	cap_clear();
	lf_boot_slot_b(t + 50);
	lf_tick(ns, t + 60);
	int early = rm_calls;
	set_list(1, peerA, 0); /* his game left 250 ms after the boot */
	peer_scan(ns, t + 300);
	lf_clear_slot_b(t + 320);
	lf_tick(ns, t + 2500);
	int while_gone = rm_calls;
	check(early == 0 && while_gone == 0 && count_of("LOBBY Bob booted from slot 1: free to join again") == 1 && lf_nbans == 0 && lf_nbooted == 0,
	      "lobbyfix: a boot is noted at once; nothing removed while his game leaves; no ban without Shift; forgotten once he left");
	lf_on_member_added((void *)0x7500, "BBBB2222BBBB2222");
	set_list(2, peerA, peerB); /* he is back in the same room */
	peer_scan(ns, t + 8000);
	lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	slot_scan(tbl, t + 8100);
	lf_tick(ns, t + 9000);
	lf_tick(ns, t + 12000);
	check(rm_calls == 0, "lobbyfix: a booted player may join the same room again (a boot is not a ban)");

	/* 11. Shift + boot, gone in 250 ms (the case 2.0 lost): banned all the same, and removed from every later room */
	lf_reset(&t);
	set_list(2, peerA, peerB);
	peer_scan(ns, t);
	lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	slot_scan(tbl, t);
	lf_on_lobby_created((void *)0x7600);
	cap_clear();
	lf_test_shift = 1;
	lf_boot_slot_b(t + 50);
	lf_test_shift = 0;
	lf_tick(ns, t + 60);
	set_list(1, peerA, 0);
	peer_scan(ns, t + 300);
	lf_clear_slot_b(t + 320);
	lf_tick(ns, t + 2500);
	int banned_once = count_of("LOBBY ban list: Bob added");
	lf_on_lobby_created((void *)0x7601);
	lf_on_member_added((void *)0x7601, "BBBB2222BBBB2222");
	lf_tick(ns, t + 9000);
	check(banned_once == 1 && rm_calls == 1 && count_of("(on the ban list)") == 1,
	      "lobbyfix: Shift + boot bans even when he leaves at once; the ban holds in the next room");
	DeleteFileA(path);
	lf_nbans = 0, lf_ban_check = 0;

	/* 12. the Ban (IRoN) row's click: turned into Boot (7) after noting the ban; other values pass unchanged; never
	 * as non-host */
	lf_reset(&t);
	set_list(2, peerA, peerB);
	peer_scan(ns, t);
	lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	slot_scan(tbl, t);
	lf_on_lobby_created((void *)0x7700);
	lf_cmd_orig = lf_fake_cmd;
	lf_fake_netsys_ptr = ns;
	lf_netsys_global = (void **)&lf_fake_netsys_ptr;
	cmd_calls = 0;
	cap_clear();
	int r = lf_cmd_hook((void *)0x5e70, 1, LF_BAN_VALUE);
	check(r == 0 && cmd_calls == 1 && cmd_self == (void *)0x5e70 && cmd_control == 1 && cmd_value == 7 && lf_ban_click[1],
	      "lobbyfix: Ban (IRoN) reaches the game as Boot, with the ban noted for that slot");
	lf_boot_slot_b(t + 50);
	lf_tick(ns, t + 60);
	check(count_of("LOBBY ban list: Bob added") == 1 && count_of("LOBBY Bob booted from slot 1: banned (ronfix-bans.txt)") == 1 && !lf_ban_click[1],
	      "lobbyfix: the boot that follows bans him (no Shift needed)");
	lf_cmd_hook((void *)0x5e70, 2, 3);
	lf_cmd_hook((void *)0x5e70, 0x4b, LF_BAN_VALUE);
	check(cmd_calls == 3 && cmd_control == 0x4b && cmd_value == LF_BAN_VALUE && !lf_ban_click[2], "lobbyfix: other slot values and other controls pass unchanged");
	*(unsigned *)(ns + NETSYS_FLAGS) = 0x16; /* not host */
	r = lf_cmd_hook((void *)0x5e70, 3, LF_BAN_VALUE);
	check(r == 0 && cmd_calls == 3 && !lf_ban_click[3], "lobbyfix: Ban (IRoN) as non-host never reaches the game");
	*(unsigned *)(ns + NETSYS_FLAGS) = 0x17;
	lf_test_shift = 1;
	lf_cmd_hook((void *)0x5e70, 4, 7);
	lf_test_shift = 0;
	check(cmd_calls == 4 && cmd_value == 7 && lf_ban_click[4], "lobbyfix: Boot with Shift is noted at the click itself");
	DeleteFileA(path);
	lf_nbans = 0, lf_ban_check = 0;
	lf_netsys_global = 0;

	/* 13. the row: added once to each slot dropdown that has Boot, greyed exactly where Boot is; only as host, only
	 * in a multiplayer lobby */
	lf_reset(&t);
	lf_fake_menus(0x01); /* Boot greyed in slot 0 (this PC's own) */
	lf_setup_ptr = lf_fsetup;
	lf_add = lf_fake_add;
	lf_colors = lf_fcol;
	lf_menu_ok = 1, lf_banentry = 1, lf_adds = 0;
	lf_menu_tick(ns);
	int all = 1;
	for (int i = 0; i < 8; i++)
		if (lf_rows_with(i, LF_BAN_VALUE) != 1)
			all = 0;
	check(all && lf_adds == 8 && lf_added_text && !lstrcmpW(lf_added_text, L"Ban (IRoN)"), "lobbyfix: one Ban (IRoN) row per slot dropdown");
	check((*(DWORD *)(lf_fent[0][7] + 0x38) & 4) && !(*(DWORD *)(lf_fent[1][7] + 0x38) & 4), "lobbyfix: the row is greyed where Boot is, and only there");
	*(DWORD *)(lf_fent[1][3] + 0x38) = 4; /* the game greys Boot in slot 1 (the player left) */
	lf_menu_tick(ns);
	check(lf_adds == 8 && lf_rows_with(1, LF_BAN_VALUE) == 1 && (*(DWORD *)(lf_fent[1][7] + 0x38) & 4), "lobbyfix: no second row; the grey state follows Boot's");
	lf_fake_menus(0);
	lf_adds = 0;
	*(unsigned *)(ns + NETSYS_FLAGS) = 0x16; /* not host */
	lf_menu_tick(ns);
	*(unsigned *)(ns + NETSYS_FLAGS) = 0x17;
	lf_fsetup[0x1f24] = 2; /* single-player set-up */
	lf_menu_tick(ns);
	lf_fsetup[0x1f24] = 0;
	lf_banentry = 0;
	lf_menu_tick(ns);
	lf_banentry = 1;
	check(lf_adds == 0, "lobbyfix: no row as non-host, in a single-player set-up, or with BanEntry=0");
	lf_menu_ok = 0, lf_add = 0, lf_colors = 0;
	/* 13b. the leftover that makes "Teams of 2" refuse to start: cleared, and only that byte */
	lf_fsetup[LF_TEAMRULE_AT - 1] = 0x11, lf_fsetup[LF_TEAMRULE_AT] = 0x70, lf_fsetup[LF_TEAMRULE_AT + 1] = 0x3a;
	lf_tick(ns, t);
	lf_tick(ns, t);
	check(!lf_fsetup[LF_TEAMRULE_AT] && lf_fsetup[LF_TEAMRULE_AT - 1] == 0x11 && lf_fsetup[LF_TEAMRULE_AT + 1] == 0x3a && count_of("LOBBY teams: a leftover") == 1,
	      "lobbyfix: the leftover behind \"not enough players for Teams of 2\" is cleared, nothing beside it, one line in the log");
	lf_enabled = 0, lf_fsetup[LF_TEAMRULE_AT] = 0x70;
	lf_tick(ns, t);
	check(lf_fsetup[LF_TEAMRULE_AT] == 0x70, "lobbyfix: left alone with Fixes=0");
	lf_enabled = 1, lf_fsetup[LF_TEAMRULE_AT] = 0;
	lf_setup_ptr = (void *)0x1234;

	/* 14. a booted player who stays connected while his slot never clears (no ghost watch): removed from the network
	 * list after 1.5 s, not before, and free to join again (not banned) */
	lf_reset(&t);
	DeleteFileA(path);
	lf_nbans = 0, lf_ban_check = 0;
	set_list(2, peerA, peerB);
	peer_scan(ns, t);
	lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	slot_scan(tbl, t);
	lf_on_lobby_created((void *)0x7800);
	cap_clear();
	lf_boot_slot_b(t + 50);
	lf_tick(ns, t + 60);
	peer_scan(ns, t + 1000);
	lf_tick(ns, t + 1500);
	int in_grace = rm_calls;
	lf_tick(ns, t + 1600);
	check(in_grace == 0 && rm_calls == 1 && rm_prevent == 0 && !lstrcmpA(rm_id, "BBBB2222BBBB2222") &&
	          count_of("LOBBY KICK Bob (booted, still connected): removed from the PlayFab lobby, free to join again") == 1 &&
	          !ghosts[1].peer && lf_nbans == 0 && lf_nbooted == 0,
	      "lobbyfix: a booted player who stays connected without his slot clearing is removed after 1.5 s, not before, free to rejoin");

	/* the click hook for the next cases */
	lf_cmd_orig = lf_fake_cmd;
	lf_fake_netsys_ptr = ns;
	lf_netsys_global = (void **)&lf_fake_netsys_ptr;

	/* 15. PlayFab ids without leading zeros (15 hex digits: 35 of 590 ids in the user's log; the user: as short as one
	 * character): banned and kept out like any other; the ban file keeps such ids, but never a Steam ID cut short */
	lf_reset(&t);
	DeleteFileA(path);
	lf_nbans = 0, lf_ban_check = 0;
	set_list(2, peerA, peerB);
	peer_scan(ns, t);
	lf_set_slot(1, L"BBBB2222BBBB222", L"76561198000000005", 0);
	slot_scan(tbl, t);
	lf_on_lobby_created((void *)0x7900);
	cap_clear();
	lf_cmd_hook((void *)0x5e70, 1, LF_BAN_VALUE);
	lf_boot_slot_b(t + 50);
	lf_tick(ns, t + 60);
	int short_banned = count_of("LOBBY ban list: BBBB2222BBBB222 added") == 1;
	lf_on_lobby_created((void *)0x7901);
	lf_on_member_added((void *)0x7901, "BBBB2222BBBB222");
	lf_tick(ns, t + 9000);
	check(short_banned && rm_calls == 1 && rm_prevent == 0 && !lstrcmpA(rm_id, "BBBB2222BBBB222"),
	      "lobbyfix: a 15-digit PlayFab id is banned and removed when he comes back");
	rm_calls = 0, lf_last_kick = 0;
	lf_kick("7", "Seven", "test", 0);
	lf_tick(ns, t + 9600);
	check(rm_calls == 1 && !lstrcmpA(rm_id, "7"), "lobbyfix: a one-character PlayFab id can be removed");
	lf_write_bans(path, "ABCDEF012345678  # Dee\r\nF  # Eve\r\n765611980000000  # cut short\r\n", 4);
	lf_nbans = 0, lf_ban_check = 0;
	lf_bans_load(t + 20000);
	check(lf_nbans == 2 && lf_banned("ABCDEF012345678") && lf_banned("F") && !lf_banned("765611980000000"),
	      "lobbyfix: the ban file keeps 15- and 1-character PlayFab ids and skips a Steam ID cut short");
	/* 300 bans of entity id + Steam ID (600 ids; before: only the first 256 ids held, the newest bans silently lost) */
	{
		static char big[40000];
		int bn = 0;
		for (int k = 0; k < 300; k++)
			bn += wsprintfA(big + bn, "%016X 765611980%08d  # p%d, banned 2026-12-06\r\n", 0x10000000 + k, k, k);
		lf_write_bans(path, big, 5);
	}
	lf_nbans = 0, lf_ban_check = 0;
	cap_clear();
	lf_bans_load(t + 30000);
	check(lf_nbans == 600 && lf_banned("0000000010000000") && lf_banned("000000001000012B") && lf_banned("76561198000000299") &&
	          count_of("FULL") == 0,
	      "lobbyfix: 300 bans (600 ids) are all held, the newest included");
	int keep = lf_nbans;
	lf_nbans = LF_MAXBANS;
	lf_ban_add("ABCD", "", "Zed");
	check(count_of("LOBBY ban list FULL: Zed written to ronfix-bans.txt but NOT enforced") == 1 && lf_nbans == LF_MAXBANS,
	      "lobbyfix: a ban that cannot be held any more is said so, not claimed");
	lf_nbans = keep;
	DeleteFileA(path);
	lf_nbans = 0, lf_ban_check = 0;

	/* 16. Ban (IRoN) during the start countdown (the game still lets the host boot then): the ban is written at once,
	 * only the removal waits */
	lf_reset(&t);
	set_list(2, peerA, peerB);
	peer_scan(ns, t);
	lf_set_slot(0, L"AAAA1111AAAA1111", L"76561198000000001", 0);
	lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	slot_scan(tbl, t);
	lf_on_lobby_created((void *)0x7a00);
	lf_set_slot(0, L"AAAA1111AAAA1111", L"76561198000000001", 5); /* the countdown runs */
	slot_scan(tbl, t + 40);
	cap_clear();
	lf_cmd_hook((void *)0x5e70, 1, LF_BAN_VALUE);
	lf_boot_slot_b(t + 50);
	lf_tick(ns, t + 60);
	check(count_of("LOBBY ban list: Bob added") == 1 && rm_calls == 0 && count_of("the removal waits: the game is starting") == 1 &&
	          lf_booted_find("BBBB2222BBBB2222", 0) != 0,
	      "lobbyfix: a ban chosen during the countdown is written at once; the removal waits");
	lf_set_slot(0, L"AAAA1111AAAA1111", L"76561198000000001", 0);
	DeleteFileA(path);
	lf_nbans = 0, lf_ban_check = 0;

	/* 17. Ban (IRoN) on a slot that already reads Boot (his game has not left yet): no new change for the slot scan,
	 * the ban is handed over at the click */
	lf_reset(&t);
	set_list(2, peerA, peerB);
	peer_scan(ns, t);
	lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	slot_scan(tbl, t);
	lf_on_lobby_created((void *)0x7b00);
	cap_clear();
	lf_cmd_hook((void *)0x5e70, 1, 7);
	lf_boot_slot_b(t + 50);
	lf_tick(ns, t + 60);
	int plain = count_of("LOBBY Bob booted from slot 1: free to join again") == 1 && count_of("LOBBY ban list: Bob added") == 0;
	lf_cmd_hook((void *)0x5e70, 1, LF_BAN_VALUE);
	lf_tick(ns, t + 160);
	check(plain && count_of("LOBBY ban list: Bob added") == 1 && !lf_ban_click[1], "lobbyfix: Ban (IRoN) on a slot already at Boot still bans");
	DeleteFileA(path);
	lf_nbans = 0, lf_ban_check = 0;

	/* 18. with the click watched, Shift counts only at the click: a plain Boot followed by a Shift press (a capital
	 * letter in the chat) before the scan bans nobody; a mark never outlives its player or the room */
	lf_menu_ok = 1;
	lf_reset(&t);
	set_list(2, peerA, peerB);
	peer_scan(ns, t);
	lf_set_slot(1, L"BBBB2222BBBB2222", L"76561198000000002", 0);
	slot_scan(tbl, t);
	lf_on_lobby_created((void *)0x7c00);
	cap_clear();
	lf_cmd_hook((void *)0x5e70, 1, 7);
	lf_test_shift = 1;
	lf_boot_slot_b(t + 50);
	lf_test_shift = 0;
	lf_tick(ns, t + 60);
	check(count_of("LOBBY ban list: Bob added") == 0 && count_of("LOBBY Bob booted from slot 1: free to join again") == 1,
	      "lobbyfix: Shift pressed after a plain Boot's click does not ban");
	lf_set_slot(3, L"DDDD4444DDDD4444", L"76561198000000004", 0);
	slot_scan(tbl, t + 100);
	lf_cmd_hook((void *)0x5e70, 2, LF_BAN_VALUE);
	lf_cmd_hook((void *)0x5e70, 3, LF_BAN_VALUE);
	lf_set_slot(3, 0, 0, 0);
	slot_scan(tbl, t + 200); /* slot 3 cleared before any Boot showed */
	int gone = !lf_ban_click[3] && lf_ban_click[2];
	lf_on_lobby_created((void *)0x7c01);
	check(gone && !lf_ban_click[2], "lobbyfix: a Ban mark is dropped when its slot clears, and with a new room");

	/* 19. the mark is the click's tick with bit 0 set: a scan in the same clock tick as an even-numbered click must
	 * still count it (it came out at -1 ms = 49 days old, and the ban was lost: found by the tests, 2026-12-06) */
	DWORD tk0 = GetTickCount(), tk = tk0;
	while ((tk & 1) && GetTickCount() - tk0 < 500)
		tk = GetTickCount();
	zero(lf_pend, sizeof lf_pend);
	lf_ban_click[5] = tk | 1;
	lf_on_boot(5, "EEEE5555EEEE5555", "76561198000000006", "Eve", 0);
	check(!(tk & 1) ? lf_pend[5].ban == 1 : 1, "lobbyfix: a Ban mark from an even clock tick counts in that same tick");
	lf_ban_click[5] = (GetTickCount() - LF_BAN_CLICK_MS - 50) | 1;
	lf_on_boot(5, "EEEE5555EEEE5555", "76561198000000006", "Eve", 0);
	check(lf_pend[5].ban == 0, "lobbyfix: a Ban mark older than 3 s does not count");
	zero(lf_pend, sizeof lf_pend);
	lf_menu_ok = 0;
	lf_netsys_global = 0;
	DeleteFileA(path);
	lf_nbans = 0, lf_ban_check = 0;

	test_banlist(path);
	DeleteFileA(path);
	lf_ban_path[0] = 0;
	lf_enabled = 0;
}
