/* Unit tests for roomlist.c (who is in a room of the online list: the host's search property, what the searches return,
 * the box under the mouse). Included by thunk_test.c after lobbyrow_tests.c (reuses its fake game strings). */

static const char *rq_members[8][2]; /* id, name */
static long __stdcall rq_get_prop(void *lobby, const void *entity, const char *key, const char **value)
{
	const char *id = *(const char *const *)entity;
	(void)lobby;
	*value = 0;
	for (int i = 0; i < 8; i++)
		if (!lstrcmpA(key, "name") && rq_members[i][0] && !lstrcmpA(rq_members[i][0], id))
			*value = rq_members[i][1];
	return 0;
}
static const char *rq_sk[30], *rq_sv[30], *rq_lk[8], *rq_lv[8];
static unsigned rq_lu[10];
static const char *const rq_me[2] = { "AAAA1111AAAA1111", "title_player_account" };
/* a post of the game: its search values and its packed slots; what goes out as string_key30, or "" */
static const char *rq_post(void *lobby, const char *kind, const char *big, const char *slots, const char *slots2)
{
	int n = 0;
	zero(rq_lu, sizeof rq_lu);
	rq_sk[n] = "string_key4", rq_sv[n++] = kind;
	rq_sk[n] = "string_key7", rq_sv[n++] = "AAAA1111AAAA1111;Soul;Steam;1";
	rq_sk[n] = "string_key11", rq_sv[n++] = big;
	rq_sk[n] = "string_key12", rq_sv[n++] = "EOP";
	rq_lu[4] = n, rq_lu[5] = (unsigned)rq_sk, rq_lu[6] = (unsigned)rq_sv;
	rq_lk[0] = "1", rq_lv[0] = slots, rq_lk[1] = "2", rq_lv[1] = slots2, rq_lk[2] = "3", rq_lv[2] = "EOP";
	rq_lu[7] = 3, rq_lu[8] = (unsigned)rq_lk, rq_lu[9] = (unsigned)rq_lv;
	const void *lu = rq_lu;
	int ours = rl_rewrite(lobby, rq_me, &lu);
	const unsigned *u = lu;
	if (!ours)
		return lu == rq_lu ? "" : "changed!";
	if (u[4] != (unsigned)n + 1 || lstrcmpA(((const char **)u[5])[n], "string_key30") || lstrcmpA(((const char **)u[5])[0], "string_key4") ||
	    ((const char **)u[6])[2] != big || u[7] != 3 || u[9] != (unsigned)rq_lv)
		return "wrong!";
	return ((const char **)u[6])[n];
}
static int rq_lines(const char *value, const char *host_id, const char *host, int people, const char *want)
{
	static char got[600], lines[RL_LINES][RL_LINE];
	struct rl_room m;
	zero(&m, sizeof m);
	lf_strcpy(m.value, value, sizeof m.value), lf_strcpy(m.host_id, host_id, 40), lf_strcpy(m.host, host, 48);
	m.people = people;
	int n = rl_lines(&m, lines), k = 0;
	got[0] = 0;
	for (int i = 0; i < n; i++)
		k += wsprintfA(got + k, "%s%s", i ? "/" : "", lines[i]);
	return !lstrcmpA(got, want);
}

/* the box and the list */
static int rq_opened, rq_closed, rq_grown, rq_ticks, rq_drawn;
static short rq_at[4];
static unsigned char rq_pop[0x400], rq_strings[16][LS_REF_SIZE], rq_win[0xa00], rq_list[0xc00], rq_render[8], rq_sys[0x480], rq_ent[3][0x50];
static void *rq_arr_vt[1], *rq_render_vt[0x40], *rq_sysp, *rq_ents[3];
static int THISCALL rq_grow(void *arr, int by)
{
	(void)by;
	rq_grown++;
	*(int *)((unsigned char *)arr + 8) += 4, *(void **)((unsigned char *)arr + 0x10) = rq_strings;
	return 0;
}
static int THISCALL rq_open(void *box, const void *rect, int a, int b)
{
	(void)box, (void)a, (void)b;
	rq_opened++;
	for (int i = 0; i < 4; i++)
		rq_at[i] = ((const short *)rect)[i];
	return 0;
}
static void __attribute__((fastcall)) rq_close(void *box) { (void)box, rq_closed++; }
static void THISCALL rq_screen(void *ctl, void *rect) { (void)ctl; for (int i = 0; i < 4; i++) ((short *)rect)[i] += 100; }
static void THISCALL rq_rect(void *render, void *rect) { (void)render; short *r = rect; r[0] = 0, r[1] = 500, r[2] = 0, r[3] = 60; }
static int THISCALL rq_row(unsigned char *w, unsigned char *l, const short *r, unsigned char *e) { (void)w, (void)l, (void)r, (void)e; rq_drawn++; return 1; }
static void THISCALL rq_tick(unsigned char *w) { (void)w; rq_ticks++; }
static void rq_mouse(int x, int y)
{
	*(int *)(rq_sys + 0x460) = x, *(int *)(rq_sys + 0x464) = y;
	rl_tick_hook(rq_win);
	rl_over_at -= RL_REST_MS; /* it has rested there */
	rl_tick_hook(rq_win);
}
static int rq_line_is(int i, const WCHAR *want)
{
	WCHAR t[LR_TEXT];
	lr_read(rq_strings[i], t, LR_TEXT);
	return !lstrcmpW(t, want);
}

static void test_roomlist(void)
{
	static int L1, L2;
	static char big[1000];
	void *save_get = (void *)td_get_member_prop, *save_members = (void *)td_get_members, *save_owner = (void *)td_get_owner;
	const char *v;
	td_get_member_prop = rq_get_prop;
	if (!td_get_members)
		td_get_members = (void *)rq_get_prop; /* only that it is there */
	if (!td_get_owner)
		td_get_owner = (void *)rq_get_prop;
	zero(rq_members, sizeof rq_members), zero(seen, sizeof seen);
	rl_enabled = 1, rl_mute = rl_fails = 0, rl_forget();
	rq_members[0][0] = rq_me[0], rq_members[0][1] = "Soul";
	rq_members[1][0] = "BBBB2222BBBB2222", rq_members[1][1] = "Big|Bad\x01";

	/* the host's part */
	v = rq_post(&L1, "Game", "a:1;", "NET_DESC:abc", "x");
	check(!lstrcmpA(v, ""), "rooms: before the slots are known nothing is said");
	v = rq_post(&L1, "Game", "a:1;", "slot_type_0:0;diff_0:2;player_id0:AAAA1111AAAA1111;platform_player_id0:99;who_0:0;slot_type_1:0;player_id1:BBBB2222BBBB2222;",
	            "slot_type_2:3;diff_2:5;who_2:2;slot_type_3:4;slot_type_4:5;slot_type_5:0;player_id5:;slot_type_6:1;diff_6:0;");
	check(!lstrcmpA(v, "1|AA1111|hSoul|hBig?Bad?|c5|c0"), "rooms: the host says who is in it: people, computer players with their level");
	v = rq_post(&L1, "Game", "a:1;", "slot_type_0:0;", "");
	check(!lstrcmpA(v, ""), "rooms: nothing changed: the post goes out as the game made it");
	v = rq_post(&L1, "Game", "a:1;", "slot_type_1:4;player_id1:;", "slot_type_2:5");
	check(!lstrcmpA(v, "1|AA1111|hSoul|c0"), "rooms: a player left, a slot closed (last pair without its semicolon)");
	rl_forget();
	v = rq_post(&L1, "Game", "a:1;", "slot_type_0:0;player_id0:AAAA1111AAAA1111;", "slot_type_6:1;diff_6:0;");
	check(!lstrcmpA(v, "1|AA1111|hSoul|c0"), "rooms: a new room at the same address says it again");
	v = rq_post(&L2, "Chat", "a:1;", "slot_type_0:0;player_id0:AAAA1111AAAA1111;", "");
	check(!lstrcmpA(v, ""), "rooms: the browser's chat room is left alone");
	for (int i = 0; i < 899; i++)
		((volatile char *)big)[i] = 'x';
	v = rq_post(&L1, "Game", big, "slot_type_0:0;player_id0:AAAA1111AAAA1111;", "");
	check(lstrlenA(v) <= RL_MAX_TOTAL - 899 - 36 && lstrlenA(v) > 9, "rooms: ours fits into what the game's values leave of PlayFab's 1024 bytes");
	for (int i = 899; i < 965; i++)
		((volatile char *)big)[i] = 'x';
	v = rq_post(&L1, "Game", big, "", "");
	check(!lstrcmpA(v, "0"), "rooms: the game's values have grown: ours gives the space back");
	v = rq_post(&L1, "Game", big, "", "");
	check(!lstrcmpA(v, ""), "rooms: ... once");
	rl_forget();
	v = rq_post(&L1, "Game", big, "slot_type_0:0;player_id0:AAAA1111AAAA1111;", "");
	rq_sk[2] = "string_key13", rq_sv[2] = "x";
	const void *lu = rq_lu;
	check(!v[0] && !rl_rewrite(&L1, rq_me, &lu), "rooms: a post that does not name a long value leaves it in the room: still no space");
	static const char longname[] = "\xE6\xBC\xA2\xE6\xBC\xA2\xE6\xBC\xA2\xE6\xBC\xA2\xE6\xBC\xA2\xE6\xBC\xA2\xE6\xBC\xA2\xE6\xBC\xA2\xE6\xBC\xA2\xE6\xBC\xA2";
	static char ids[8][20], slots[600];
	int n = 0;
	for (int i = 0; i < 8; i++) {
		wsprintfA(ids[i], "CCCC3333CCCC333%d", i);
		rq_members[i][0] = ids[i], rq_members[i][1] = longname;
		n += wsprintfA(slots + n, "slot_type_%d:0;player_id%d:%s;", i, i, ids[i]);
	}
	v = rq_post(&L2, "Game", "a:1;", slots, "");
	WCHAR w[300];
	check(lstrlenA(v) > 150 && lstrlenA(v) <= RL_MAX_VALUE && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, v, -1, w, 300) > 0,
	      "rooms: eight long names are cut to fit, never inside a character");
	rl_failed(1);
	v = rq_post(&L2, "Game", "a:1;", "", "");
	check(v[0] == '1' && !rl_mute, "rooms: a failed post: said again with the next one");
	rl_failed(0);
	v = rq_post(&L2, "Game", "a:1;", "", "");
	check(!v[0] && rl_mute, "rooms: failed twice: never again in this run");
	rl_mute = rl_fails = 0;

	/* what a room shows */
	check(rq_lines("1|AA|hSoul|hBob|c5|c3|c15", "AA", "Soul", 2, "Soul/Bob/Computer (Toughest)/Computer (Tough)/Computer"), "rooms: names and computer players, line by line");
	check(rq_lines("1|AA|hSoul|c5", "BB", "Bob", 3, "Host: Bob/3 people in the room/(names only when the host has IRoN)"), "rooms: the list of an earlier host does not count");
	check(rq_lines("", "BB", "Bob", 1, "Host: Bob/1 person in the room/(names only when the host has IRoN)"), "rooms: a host without IRoN: host and number of people");
	check(rq_lines("1|AA", "AA", "", 0, "") && rq_lines("1|AA|", "AA", "", 0, "") && rq_lines("1|AA|h|zq|", "AA", "", 0, "") && rq_lines("2|AA|hX", "AA", "", 0, ""),
	      "rooms: broken or newer text: nothing, no crash");
	check(rq_lines("1|A|ha|ha|ha|ha|ha|ha|ha|ha|ha|ha|ha", "A", "", 0, "a/a/a/a/a/a/a/a"), "rooms: never more than eight lines");
	/* the same for our own page */
	static char said[64];
	zero(rl_rooms, sizeof rl_rooms), lf_strcpy(rl_rooms[0].id, "R1", 64), lf_strcpy(rl_rooms[0].host_id, "AA", 40), lf_strcpy(rl_rooms[0].value, "1|AA|hSoul|c5", 64);
	check(ronfix_room("R1", said, sizeof said) == 1 && !lstrcmpA(said, "1|hSoul|c5"), "rooms: our own page gets the people as the host says them");
	rl_rooms[0].iron = 1;
	check(ronfix_room("R1", said, sizeof said) == 1 && !lstrcmpA(said, "2|hSoul|c5") && ronfix_room("R1", said, 5) == 1 && !lstrcmpA(said, "2|hS"), "rooms: ... that the room is for IRoN players only, and never more than fits");
	rl_rooms[0].iron = 0, lf_strcpy(rl_rooms[0].host_id, "BB", 40);
	check(ronfix_room("R1", said, sizeof said) == 1 && !lstrcmpA(said, "0") && !ronfix_room("R2", said, sizeof said) && !ronfix_room(0, said, sizeof said) && !ronfix_room("R1", said, 1), "rooms: ... an earlier host's list does not count, an unknown room gives nothing");
	zero(rl_rooms, sizeof rl_rooms);

	/* the searches */
	static const char *own[2] = { "BBBB2222BBBB2222", "title_player_account" };
	static const char *k1[] = { "string_key7", "string_key10", "string_key30" }, *v1[] = { "BBBB2222BBBB2222;Bob;Steam;7", "room", "1|BB2222|hBob|c4" };
	static unsigned res[2][11], sc[7] = { 12 };
	zero(res, sizeof res), zero(rl_rooms, sizeof rl_rooms);
	res[0][0] = (unsigned)"room-one", res[0][2] = (unsigned)own, res[0][3] = 8, res[0][4] = 1, res[0][5] = 3, res[0][6] = (unsigned)k1, res[0][7] = (unsigned)v1;
	res[1][0] = (unsigned)"room-two", res[1][2] = (unsigned)own, res[1][3] = 8, res[1][4] = 4, res[1][5] = 1, res[1][6] = (unsigned)k1, res[1][7] = (unsigned)v1;
	sc[5] = 2, sc[6] = (unsigned)res;
	pf_log_change((const unsigned char *)sc, 1000);
	const struct rl_room *a = rl_find("room-one"), *b = rl_find("room-two");
	check(a && b && a != b && !lstrcmpA(a->host, "Bob") && !lstrcmpA(a->value, v1[2]) && a->people == 1 && b->people == 4 && !b->value[0] && b->max == 8 &&
	      !lstrcmpA(b->host_id, own[0]), "rooms: a search's rooms are kept with host, people and names");
	res[0][5] = 1;
	pf_log_change((const unsigned char *)sc, 2000);
	check(rl_find("room-one") == a && !a->value[0], "rooms: a newer search replaces the older one");
	res[0][5] = 3;
	pf_log_change((const unsigned char *)sc, 3000);
	char id[16];
	for (int i = 0; i < 300; i++) {
		wsprintfA(id, "r%d", i);
		res[1][0] = (unsigned)id;
		pf_log_change((const unsigned char *)sc, 4000 + i);
	}
	check(rl_find("room-one") && rl_find("r299") && !rl_find("r0"), "rooms: a full table drops the ones not seen for longest");
	sc[1] = 0x80004005, res[1][0] = (unsigned)"never";
	pf_log_change((const unsigned char *)sc, 5000);
	check(!rl_find("never"), "rooms: a failed search is ignored");
	sc[1] = 0;

	/* the box under the mouse: two rows at y 100-120 and 120-140 on the screen */
	static unsigned head[11], n5[11], n9[11];
	static const WCHAR long_id[] = L"room-one";
	zero(rq_win, sizeof rq_win), zero(rq_list, sizeof rq_list), zero(rq_pop, sizeof rq_pop), zero(head, sizeof head), zero(n5, sizeof n5), zero(n9, sizeof n9);
	head[1] = (unsigned)n5, head[3] = 0x100;
	n5[0] = n5[1] = (unsigned)head, n5[2] = (unsigned)n9, n5[4] = 5, n5[9] = 8, n5[10] = 15, n5[5] = (unsigned)long_id;
	n9[0] = n9[2] = (unsigned)head, n9[1] = (unsigned)n5, n9[4] = 9, n9[9] = 4, n9[10] = 7;
	lstrcpyW((WCHAR *)&n9[5], L"r299");
	*(void **)(rq_win + 0x868) = rq_list, *(void **)(rq_win + 0x92c) = head, *(int *)(rq_win + 8) = 1, *(int *)(rq_list + 8) = 1;
	*(void **)(rq_list + 0x184) = rq_render, *(void ***)rq_render = rq_render_vt, rq_render_vt[0xcc / 4] = (void *)rq_rect;
	for (int i = 0; i < 3; i++)
		rq_ents[i] = rq_ent[i];
	*(int *)(rq_ent[0] + 0x44) = 5, *(int *)(rq_ent[1] + 0x44) = 9, *(int *)(rq_ent[2] + 0x44) = 7;
	*(int *)(rq_list + 0xbec) = 3, *(void **)(rq_list + 0xbf8) = rq_ents;
	rq_arr_vt[0] = (void *)rq_grow, *(void ***)(rq_pop + 0x318) = rq_arr_vt;
	rq_sysp = rq_sys, rl_sys = &rq_sysp, rl_pop = rq_pop, rl_arr_vt = rq_arr_vt, rl_assign = (void *)lw_assign, ls_ctor = lw_ctor, ls_free = lw_free;
	rl_open = rq_open, rl_close = rq_close, rl_screen = rq_screen, rl_row_orig = rq_row, rl_tick_orig = rq_tick;
	rl_nrows = 0, rl_over = 0, rl_shown = 0, lw_live = 0;
	for (int i = 0; i < 3; i++) {
		short r[4] = { 0, 480, (short)(20 * i), (short)(20 * i + 20) };
		check(rl_row_hook(rq_win, rq_list, r, rq_ent[i]) == 1 && rl_row_hook(rq_win, rq_render, r, rq_ent[i]) == 1, "rooms: a row is drawn as before");
	}
	check(rq_drawn == 6 && rl_nrows == 3, "rooms: only the room list's rows are noted");
	rq_mouse(50, 50);
	check(rq_opened == 0 && rq_ticks == 2, "rooms: the mouse elsewhere: no box, the window's own tick runs");
	rq_mouse(150, 110);
	check(rq_opened == 1 && rq_grown == 1 && *(int *)(rq_pop + 0x31c) == 2 && rq_line_is(0, L"Bob") && rq_line_is(1, L"Computer (Tougher)") && lw_live == 0,
	      "rooms: the mouse rests on a room: who is in it, computer players too");
	check(rq_at[0] == 150 && rq_at[1] == 151 && rq_at[2] == 100 && rq_at[3] == 120 && ((short *)(rq_pop + 0x308))[0] == 100 && ((short *)(rq_pop + 0x308))[1] == 580 &&
	      ((short *)(rq_pop + 0x308))[2] == 100 && ((short *)(rq_pop + 0x308))[3] == 120, "rooms: ... beside the mouse, open while it stays on that row");
	rq_mouse(160, 112);
	check(rq_opened == 1, "rooms: opened once while the mouse stays on the row");
	rq_mouse(150, 130);
	check(rq_opened == 2 && *(int *)(rq_pop + 0x31c) == 3 && rq_line_is(0, L"Host: Bob") && rq_line_is(1, L"4 people in the room"), "rooms: the next row, a host without IRoN (short id in its node)");
	rq_mouse(150, 150);
	check(rq_opened == 2, "rooms: a row whose room is not known: no box");
	rq_mouse(150, 130);
	rq_closed = 0;
	*(int *)(rq_list + 0xbec) = 0;
	rq_mouse(150, 130);
	check(rq_opened == 3 && rq_closed == 1, "rooms: the list was emptied under the mouse: the box closes, the old rows count no more");
	*(int *)(rq_list + 0xbec) = 3;
	rq_mouse(150, 110);
	*(int *)(rq_ent[2] + 0x44) = 5, rl_seen_rows[0].entry = rq_ent[2];
	rl_tick_hook(rq_win);
	check(rq_opened == 5 && rq_closed == 1, "rooms: the list was filled anew under the mouse: the box follows at once");
	rq_closed = 0;
	*(int *)(rq_win + 8) = 0;
	rl_tick_hook(rq_win);
	rl_tick_hook(rq_win);
	check(rq_opened == 5 && rq_closed == 1, "rooms: the window goes away: the box closes, once");
	*(int *)(rq_win + 8) = 1, rl_enabled = 0;
	rq_mouse(150, 110);
	check(rq_opened == 5, "rooms: [lobby] RoomPlayers=0 shows nothing");
	rl_enabled = 1, rl_arr_vt = 0;
	rq_mouse(150, 130);
	check(rq_opened == 5, "rooms: a box that is not what was expected stays untouched");
	rl_row_orig = 0, rl_tick_orig = 0;
	zero(rq_members, sizeof rq_members);
	td_get_member_prop = (pf_get_member_prop_fn)save_get, td_get_members = (pf_get_members_fn)save_members, td_get_owner = (pf_get_owner_fn)save_owner;
	rl_enabled = 1, rl_forget();
}
