/* Unit tests for ironroom.c (rooms for IRoN players only): the wider search and its way back, the names in the list, the mark
 * from the first call on and in every post, a room that changes hands, who is removed and who is not, the check box for the
 * host and for a guest, the window's copy with seven rows, the help box.
 * Included by thunk_test.c after roomlist_tests.c (reuses the fakes of nukes_tests.c, maplist_tests.c, ghostroom_tests.c). */

static const char *iq_filter; /* what the last search asked for */
static int iq_finds, iq_finishes, iq_name_at_finish;
static long iq_find_hr;
static const char *iq_v1[4];
static long __stdcall iq_find(void *h, const void *user, const void *cfg, void *ctx)
{
	static char f[600];
	(void)h, (void)user, (void)ctx;
	iq_finds++;
	lstrcpynA(f, ((const char *const *)cfg)[1], sizeof f);
	iq_filter = f;
	return uis_find(f, (DWORD)lstrlenA(f), "ne 'PRIVATE'") >= 0 ? iq_find_hr : 0;
}
static long __stdcall iq_finish(void *h, unsigned n, const void *const *c)
{
	(void)h, (void)n, (void)c;
	iq_finishes++, iq_name_at_finish = iq_v1[1] && !lstrcmpA(iq_v1[1], "My room");
	return 0;
}
static char iq_vis[16];
static void *iq_new;
static long iq_create_hr;
static long __stdcall iq_create(void *h, const void *user, const void *cfg, const void *join, void *ctx, void **lobby)
{
	const unsigned *c = cfg;
	(void)h, (void)user, (void)join, (void)ctx;
	iq_vis[0] = 0;
	for (unsigned i = 0; i < c[3]; i++)
		if (!lstrcmpA(((const char **)c[4])[i], "string_key6"))
			lstrcpynA(iq_vis, ((const char **)c[5])[i], sizeof iq_vis);
	*lobby = iq_new;
	return iq_create_hr;
}
static const char *iq_kind = "Game", *iq_says = "PUBLIC"; /* what the lobby service has for the room */
static long __stdcall iq_search(void *lobby, const char *key, const char **value)
{
	(void)lobby;
	*value = !lstrcmpA(key, "string_key4") ? iq_kind : !lstrcmpA(key, "string_key6") ? iq_says : 0;
	return 0;
}
static const char *iq_make(const char *kind, const char *vis)
{
	static unsigned c[9];
	static const char *k[3] = { "string_key4", "string_key6", "string_key10" }, *v[3];
	void *l = 0;
	v[0] = kind, v[1] = vis, v[2] = "My room";
	c[0] = 8, c[3] = 3, c[4] = (unsigned)k, c[5] = (unsigned)v;
	w_pf_create(0, 0, c, 0, 0, &l);
	return v[1] == vis ? iq_vis : "changed!"; /* the game's own values stay as they are */
}
/* a post of the host's game, with or without the visibility: what goes out for it, "-" = the game's own update */
static const char *iq_title = "My room"; /* the room's name in that post */
static const char *iq_post(void *lobby, const char *vis)
{
	static unsigned u[10];
	static const char *k[2], *v[2];
	static char out[40];
	int n = 0;
	if (vis)
		k[n] = "string_key6", v[n++] = vis;
	k[n] = "string_key10", v[n++] = iq_title;
	zero(u, sizeof u);
	u[4] = n, u[5] = (unsigned)k, u[6] = (unsigned)v;
	const void *lu = u;
	if (!ir_rewrite(lobby, &lu))
		return lu == u ? "-" : "changed!";
	const unsigned *w = lu;
	const char **wk = (const char **)w[5], **wv = (const char **)w[6];
	int at = -1, names = 0;
	for (unsigned i = 0; i < w[4]; i++) {
		if (!lstrcmpA(wk[i], "string_key6"))
			at = at < 0 ? (int)i : 99;
		names += !lstrcmpA(wk[i], "string_key10") && !lstrcmpA(wv[i], "My room");
	}
	if (at == 99 || names != 1 || w[4] != (unsigned)(n + (!vis && at >= 0)))
		return "wrong!";
	if (at < 0)
		return "name only";
	lstrcpynA(out, wv[at], sizeof out);
	return out;
}
static unsigned char iq_box[0x300];
static int iq_enabled;
static void THISCALL iq_enable(void *ctl, int on)
{
	(void)ctl;
	iq_enabled = on;
}
static unsigned char *iq_nofind(unsigned char *setup, int id)
{
	(void)setup;
	return id == IR_ID ? iq_box : 0;
}
static int iq_sends;
static void *iq_room;
static const char *iq_sent;
static void __cdecl iq_send(void) /* the game posts its settings; the visibility is not among them */
{
	iq_sends++;
	*(unsigned *)(ml_fconn + ML_CONN_SENT) = *(unsigned *)(ml_fconn + ML_CONN_SEED);
	iq_sent = iq_post(iq_room, 0);
}
static int iq_boots, iq_boot_slot, iq_boot_value;
static int THISCALL iq_cmd(void *setup, int control, int value)
{
	iq_boots += setup == (void *)ml_fsetup, iq_boot_slot = control, iq_boot_value = value;
	return 0;
}
static int iq_queued(const char *id)
{
	int n = 0;
	for (int k = 0; k < 8; k++)
		n += lf_q[k].id[0] && !lf_q[k].done && !lstrcmpA(lf_q[k].id, id);
	return n;
}
static void iq_member(int i, const char *id, int state, DWORD since)
{
	zero(&ltm[i], sizeof ltm[i]);
	lf_strcpy(ltm[i].id, id, 40), ltm[i].here = 1, ltm[i].state = state, ltm[i].since = since;
}
static int iq_shown(void) { return *(DWORD *)(iq_box + 8) & 1; }
static int iq_ticked(void) { return iq_box[0x284] & 1; }

static void test_ironroom(void)
{
	static const char theirs[] = "string_key4 eq 'Game' and string_key8 eq '311769' and number_key1 ge 0 and string_key6 eq 'PUBLIC'";
	static const char wide[] = "string_key4 eq 'Game' and string_key8 eq '311769' and number_key1 ge 0 and string_key6 ne 'PRIVATE'";
	static const char chat[] = "string_key4 eq 'Global Chat' and string_key8 eq '311769' and lobby/memberCountRemaining gt 0";
	static const char *own[2] = { "BBBB2222BBBB2222", "title_player_account" };
	static const char *k1[4] = { "string_key7", "string_key10", "string_key6", "string_key30" };
	static int R1, R2, R3, R4, R5;
	static struct lt_member s_ltm[LT_MEMBERS];
	static char s_user[sizeof pf_user], s_self[40];
	char ini[MAX_PATH], v[8];
	const void *cfg[4] = { 0, theirs, 0, 0 };
	DWORD n = GetTempPathA(MAX_PATH - 40, ini);
	wsprintfA(ini + n, "ronfix-iron-%lu.ini", GetTickCount());
	void **s_ns = lf_netsys_global, *s_game = lf_game_lobby, *s_td = td_lobby;
	int s_frozen = td_frozen, s_lf = lf_enabled, s_lt = lt_enabled, s_nk = nk_ready;
	ml_send_fn s_send = ml_send;
	gr_search_fn s_search = gr_search;
	void *s_enable = (void *)nk_enable, *s_find = (void *)nk_find;
	for (unsigned i = 0; i < sizeof s_ltm; i++)
		((volatile char *)s_ltm)[i] = ((char *)ltm)[i];
	lf_strcpy(s_user, pf_user, sizeof s_user), lf_strcpy(s_self, lt_self, sizeof s_self);
	zero(ltm, sizeof ltm), zero(lf_q, sizeof lf_q), zero(rl_rooms, sizeof rl_rooms), zero(seen, sizeof seen);
	lf_strcpy(pf_user, "AAAA1111AAAA1111", sizeof pf_user), lt_self[0] = 0;
	lf_enabled = lt_enabled = ir_ready = 1, ir_want = 0, td_frozen = 0;
	lstrcpynA(ir_ini, ini, MAX_PATH);
	pf_find_orig = iq_find, pf_finish_orig = iq_finish, pf_create_orig = iq_create, gr_search = iq_search;
	ir_wide = ir_refused = ir_narrow = ir_nundo = 0, iq_find_hr = 0;
	cap_clear();

	/* 1. the search */
	w_pf_find(0, 0, cfg, 0);
	check(!lstrcmpA(iq_filter, wide) && iq_finds == 1 && cfg[1] == theirs, "iron rooms: the list asks for everything but the private rooms, in one search");
	cfg[1] = chat, w_pf_find(0, 0, cfg, 0);
	check(!lstrcmpA(iq_filter, chat), "iron rooms: the search for the chat room goes out as it is");
	cfg[1] = "string_key4 eq 'Game' and string_key6 eq 'PUBLIC' and string_key6 eq 'PUBLIC'", w_pf_find(0, 0, cfg, 0);
	int f1 = !lstrcmpA(iq_filter, cfg[1]);
	cfg[1] = "string_key4 eq 'Game'", w_pf_find(0, 0, cfg, 0);
	int f2 = !lstrcmpA(iq_filter, cfg[1]);
	cfg[1] = 0;
	const void *none = ir_filter("");
	check(f1 && f2 && !none, "iron rooms: a search that is not as expected goes out as it is");
	static char full[520];
	for (int i = 0; i < 500; i++)
		((volatile char *)full)[i] = ' ';
	for (int i = 0; theirs[i]; i++)
		((volatile char *)full)[i] = theirs[i];
	int l1 = ir_filter(full) != 0;
	full[499] = 0;
	const char *w1 = ir_filter(full);
	check(!l1 && w1 && lstrlenA(w1) == IR_FILTER_MAX, "iron rooms: never longer than the lobby service allows");
	cfg[1] = theirs;

	/* 2. its answer: the room's name while the game reads it, the box under the mouse */
	static unsigned res[2][11], sc[7] = { 12 };
	static const char *v2[4];
	iq_v1[0] = v2[0] = "BBBB2222BBBB2222;Bob;Steam;7", iq_v1[1] = v2[1] = "My room", iq_v1[2] = "IRONLY", v2[2] = "PUBLIC", iq_v1[3] = v2[3] = "1|BB2222|hBob|c4";
	zero(res, sizeof res);
	for (int i = 0; i < 2; i++)
		res[i][0] = (unsigned)(i ? "iq-two" : "iq-one"), res[i][2] = (unsigned)own, res[i][3] = 8, res[i][4] = 1, res[i][5] = 4, res[i][6] = (unsigned)k1, res[i][7] = (unsigned)(i ? v2 : iq_v1);
	sc[5] = 2, sc[6] = (unsigned)res;
	pf_log_change((const unsigned char *)sc, 1000);
	check(!lstrcmpA(iq_v1[1], "[IRoN only] My room") && !lstrcmpA(v2[1], "My room"), "iron rooms: such a room is marked in the list, others are not");
	w_pf_finish(0, 0, 0);
	check(iq_finishes == 1 && iq_name_at_finish && !lstrcmpA(iq_v1[1], "My room"), "iron rooms: the service gets its answer back as it was");
	w_pf_finish(0, 0, 0);
	static char lines[RL_LINES][RL_LINE];
	const struct rl_room *a = rl_find("iq-one"), *b = rl_find("iq-two");
	int na = a ? rl_lines(a, lines) : 0, ok = na == 3 && !lstrcmpA(lines[0], "(for IRoN players only)") && !lstrcmpA(lines[1], "Bob");
	check(ok && b && rl_lines(b, lines) == 2 && !lstrcmpA(lines[0], "Bob"), "iron rooms: the mouse on it says it too, above the names");
	struct rl_room m;
	zero(&m, sizeof m), m.iron = 1, lf_strcpy(m.host_id, "A", 40), lf_strcpy(m.value, "1|A|ha|ha|ha|ha|ha|ha|ha|ha|ha|ha", sizeof m.value);
	check(rl_lines(&m, lines) <= RL_LINES, "iron rooms: never more lines than the box holds");

	/* 3. refused by the service: the game's own search, and back only when that was the reason */
	iq_find_hr = (long)0x80070057, iq_finds = 0;
	w_pf_find(0, 0, cfg, 0);
	int g1 = iq_finds == 2 && !lstrcmpA(iq_filter, theirs) && ir_narrow;
	w_pf_find(0, 0, cfg, 0);
	check(g1 && iq_finds == 3, "iron rooms: a wider search not taken: the game's own at once, and from then on");
	iq_find_hr = 0, ir_narrow = 0, ir_wide = 0, ir_refused = 0;
	sc[1] = 0x89236a01;
	for (int i = 0; i < 2; i++)
		w_pf_find(0, 0, cfg, 0), pf_log_change((const unsigned char *)sc, 2000);
	w_pf_find(0, 0, cfg, 0);
	int g2 = !lstrcmpA(iq_filter, theirs);
	pf_log_change((const unsigned char *)sc, 2000); /* the game's own fails as well: no internet */
	w_pf_find(0, 0, cfg, 0);
	int g3 = !lstrcmpA(iq_filter, wide) && !ir_narrow;
	pf_log_change((const unsigned char *)sc, 2000);
	w_pf_find(0, 0, cfg, 0), pf_log_change((const unsigned char *)sc, 2000);
	w_pf_find(0, 0, cfg, 0);
	sc[1] = 0;
	pf_log_change((const unsigned char *)sc, 2000);
	w_pf_finish(0, 0, 0);
	w_pf_find(0, 0, cfg, 0);
	check(g2 && g3, "iron rooms: refused twice: the game's own search as a check; that fails too, so it is the connection");
	check(ir_narrow && !lstrcmpA(iq_filter, theirs), "iron rooms: ... the game's own is taken: no wider search any more");
	ir_narrow = ir_wide = ir_refused = 0;

	/* 4. a new room */
	iq_new = &R1;
	check(!lstrcmpA(iq_make("Game", "PUBLIC"), "PUBLIC") && ir_lobby == &R1 && !ir_on && !ir_said, "iron rooms: without the choice a room is made as the game makes it");
	iq_new = &R2, ir_want = 1;
	check(!lstrcmpA(iq_make("Global Chat", "PUBLIC"), "PUBLIC") && ir_lobby == &R1, "iron rooms: the chat room is left alone");
	check(!lstrcmpA(iq_make("Game", "IRONLY"), "IRONLY") && ir_private, "iron rooms: an unknown word is not touched");
	check(!lstrcmpA(iq_make("Game", "PRIVATE"), "PRIVATE") && !ir_on && ir_private, "iron rooms: a private room stays private");
	check(!lstrcmpA(iq_make("Game", "PUBLIC"), "IRONLY") && ir_lobby == &R2 && ir_on && ir_said == 1 && !ir_private, "iron rooms: with it the room is hidden from the call that makes it on");
	ir_lobby = 0, ir_on_created(&R2);
	check(ir_lobby == &R2 && ir_on && !ir_making, "iron rooms: ... and known when the service hands it over later");
	iq_create_hr = -1, iq_new = &R3, iq_make("Game", "PUBLIC"), iq_create_hr = 0;
	check(ir_lobby == &R2, "iron rooms: a room that could not be made does not count");
	ir_making = 0;

	/* 5. the host's posts */
	check(!lstrcmpA(iq_post(&R2, 0), "-"), "iron rooms: a post that does not name the visibility goes out as it is");
	check(!lstrcmpA(iq_post(&R2, "PUBLIC"), "IRONLY") && !lstrcmpA(iq_post(&R2, 0), "-"), "iron rooms: one that names it says ours");
	ir_failed();
	check(!lstrcmpA(iq_post(&R2, 0), "IRONLY") && !lstrcmpA(iq_post(&R2, 0), "-"), "iron rooms: after a refused post it is said again, once");
	ir_on = 0;
	check(!lstrcmpA(iq_post(&R2, 0), "PUBLIC") && !lstrcmpA(iq_post(&R2, 0), "-") && !lstrcmpA(iq_post(&R2, "PUBLIC"), "-"), "iron rooms: opened again: said once, then the game's own posts");
	ir_on = 1;
	check(!lstrcmpA(iq_post(&R2, "PRIVATE"), "-") && ir_private && !lstrcmpA(iq_post(&R2, 0), "-"), "iron rooms: made private by the host: private it is");
	iq_kind = "Global Chat";
	check(!lstrcmpA(iq_post(&R4, "PUBLIC"), "-") && ir_lobby == &R2, "iron rooms: a post to another kind of room changes nothing");
	iq_kind = "Game", iq_says = "IRONLY", ir_want = 0;
	check(!lstrcmpA(iq_post(&R4, 0), "-") && ir_lobby == &R4 && ir_on && ir_said == 1 && !ir_want && !lstrcmpA(iq_post(&R4, "PUBLIC"), "IRONLY"),
	      "iron rooms: the host left and this PC has the room now: it stays for IRoN players, the own choice is not touched");
	iq_says = "PUBLIC", ir_want = 1;
	check(!lstrcmpA(iq_post(&R5, "PUBLIC"), "-") && !ir_on, "iron rooms: an open room taken over stays open");

	/* a guest has the name with our tag from the list: it never goes into the room */
	iq_title = "[IRoN only] My room";
	int t1 = !lstrcmpA(iq_post(&R5, 0), "name only"), t2 = !lstrcmpA(iq_post(&R5, "PUBLIC"), "PUBLIC");
	ir_on = 1;
	int t3 = !lstrcmpA(iq_post(&R5, 0), "IRONLY"), t4 = !lstrcmpA(iq_post(&R5, "PUBLIC"), "IRONLY");
	iq_title = "My room", ir_on = 0;
	check(t1 && t2 && t3 && t4, "iron rooms: the tag in the list never becomes part of the room's name");

	/* 6. the box: the host */

	unsigned char *like = nk_tlike;
	static struct slot_seen s_slots[8];
	int s_valid = slots_valid;
	lf_cmd_fn s_cmd = lf_cmd_orig;
	for (unsigned i = 0; i < sizeof s_slots; i++)
		((volatile char *)s_slots)[i] = ((char *)slots)[i];
	slots_valid = 0, lf_cmd_orig = iq_cmd;
	zero(iq_box, sizeof iq_box);
	*(void **)iq_box = ml_tvt, *(DWORD *)(iq_box + 8) = 4;
	ml_tvt[0x18 / 4] = (void *)ml_fake_show, ml_tvt[0x1c / 4] = (void *)ml_fake_hide;
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;
	ml_fns_ptr = ml_fns, lf_netsys_global = (void **)&ml_fns_ptr;
	ml_setup_pp = &ml_fsetup_ptr, ml_fsetup_ptr = ml_fsetup, ml_fsetup[0x1f24] = 0;
	ml_conn_pp = &ml_fconn_ptr, ml_fconn_ptr = ml_fconn;
	*(unsigned *)(ml_fconn + ML_CONN_SEED) = *(unsigned *)(ml_fconn + ML_CONN_SENT) = 0x2222;
	*(unsigned char **)(ml_fsetup + PR_CHECK_AT(NK_LIKE)) = like;
	*(DWORD *)(like + 8) = 5;
	nk_find = (void *)iq_nofind, nk_enable = iq_enable, ml_send = iq_send, nk_ready = 1, nk_toggle_orig = nk_tgame_toggle;
	ir_setup_seen = 0, ir_want = 0, iq_new = iq_room = &R1, iq_make("Game", "PUBLIC");
	ir_on_created(&R1), lf_game_lobby = td_lobby = &R1, iq_says = "PUBLIC";
	DWORD t = GetTickCount();
	iq_sends = 0;
	ir_tick(t);
	check(iq_shown() && !iq_ticked() && iq_enabled && !iq_sends, "iron rooms: the host of an open room: the box is there, free, not ticked, nothing sent");
	nk_tgame_clicks = 0;
	nk_toggle_hook(ml_fsetup, IR_ID);
	ir_tick(t);
	GetPrivateProfileStringA("lobby", "IronOnly", "", v, sizeof v, ini);
	check(iq_ticked() && iq_sends == 1 && !lstrcmpA(iq_sent, "IRONLY") && ir_said == 1 && v[0] == '1' && !nk_tgame_clicks,
	      "iron rooms: a click: ticked, the room says so at once, kept in ronfix.ini, never the game's business");
	ir_tick(t + 1), ir_tick(t + 5000);
	check(iq_sends == 1, "iron rooms: said once");
	ml_fsetup[ML_PENDING_AT] = 1;
	nk_toggle_hook(ml_fsetup, IR_ID);
	ir_tick(t + 5001);
	int p1 = iq_sends;
	ml_fsetup[ML_PENDING_AT] = 0;
	ml_hold(), ml_pending_at -= ML_QUIET_MS;
	ir_tick(t + 5002);
	check(p1 == 1 && iq_sends == 2 && !lstrcmpA(iq_sent, "PUBLIC") && !iq_ticked() && !ir_want, "iron rooms: a click while the host has a change not applied: sent after his Apply; the room is open again");
	td_frozen = 1;
	nk_toggle_hook(ml_fsetup, IR_ID);
	td_frozen = 0;
	check(!ir_on, "iron rooms: no click during the start countdown");

	/* 7. who is removed */
	nk_toggle_hook(ml_fsetup, IR_ID);
	ir_click_at = 0;
	t += 100000;
	iq_member(0, "AAAA1111AAAA1111", LT_NONE, t - 60000); /* this PC */
	iq_member(1, "BBBB2222BBBB2222", LT_NONE, t - LT_GRACE_MS);
	iq_member(2, "CCCC3333CCCC3333", LT_NONE, t - LT_GRACE_MS + 500);
	iq_member(3, "DDDD4444DDDD4444", LT_UNKNOWN, t - IR_SILENT_MS + 500);
	iq_member(4, "EEEE5555EEEE5555", LT_OLD, t - 90000);
	iq_member(5, "FFFF6666FFFF6666", 29, t - 90000);
	iq_member(6, "ABAB7777ABAB7777", LT_NONE, t - 90000), ltm[6].here = 0;
	ir_guard(t);
	check(iq_queued("BBBB2222BBBB2222") == 1 && !iq_queued("CCCC3333CCCC3333") && !iq_queued("DDDD4444DDDD4444"), "iron rooms: a player without IRoN is removed once it is certain, not before");
	check(!iq_queued("AAAA1111AAAA1111") && !iq_queued("EEEE5555EEEE5555") && !iq_queued("FFFF6666FFFF6666") && !iq_queued("ABAB7777ABAB7777"),
	      "iron rooms: the host, players with any IRoN and players who have left are not");
	check(!lf_q[0].ban, "iron rooms: removed is not banned: he may come back with IRoN");
	ir_guard(t + 500);
	check(iq_queued("CCCC3333CCCC3333") == 1 && iq_queued("DDDD4444DDDD4444") == 1, "iron rooms: a player who does not say for fifteen seconds is removed too");
	zero(lf_q, sizeof lf_q);
	ir_guard(t + 600);
	int q1 = iq_queued("BBBB2222BBBB2222");
	ir_guard(t + IR_AGAIN_MS);
	check(!q1 && iq_queued("BBBB2222BBBB2222") == 1, "iron rooms: still there ten seconds later: once more");
	zero(lf_q, sizeof lf_q), ir_nout = 0, ir_click_at = t;
	ir_guard(t + IR_CLICK_MS - 1);
	int q2 = iq_queued("BBBB2222BBBB2222");
	ir_guard(t + IR_CLICK_MS);
	check(!q2 && iq_queued("BBBB2222BBBB2222") == 1, "iron rooms: five seconds after a click to take it back");
	zero(lf_q, sizeof lf_q), ir_nout = 0, ir_click_at = 0;
	zero(slots, sizeof slots), slots_valid = 1, iq_boots = 0;
	lf_strcpy(slots[3].a, "BBBB2222BBBB2222", sizeof slots[3].a);
	ir_guard(t + 20000);
	int b1 = iq_boots == 1 && iq_boot_slot == 3 && iq_boot_value == 7 && !iq_queued("BBBB2222BBBB2222") && iq_queued("CCCC3333CCCC3333") == 1;
	slots[3].v[4] = 7, ir_nout = 0;
	ir_guard(t + 20001);
	check(b1, "iron rooms: a player in a slot is booted the game's own way; one without a slot is taken out of the lobby");
	check(iq_boots == 1, "iron rooms: a slot that is being booted already is left alone");
	zero(lf_q, sizeof lf_q), ir_nout = 0, ir_on = 0, slots[3].v[4] = 0;
	ir_guard(t + 90000);
	check(!iq_queued("BBBB2222BBBB2222") && iq_boots == 1, "iron rooms: an open room keeps everybody");
	for (unsigned i = 0; i < sizeof s_slots; i++)
		((volatile char *)slots)[i] = ((char *)s_slots)[i];
	slots_valid = s_valid, lf_cmd_orig = s_cmd;
	zero(ltm, sizeof ltm);

	/* 8. a room that is private, a guest, a game alone */
	ir_private = 1;
	ir_tick(t);
	check(iq_shown() && !iq_enabled, "iron rooms: a private room: the box is greyed");
	ir_private = 0, ir_click(ml_fsetup), ir_private = 1;
	int was = ir_on;
	ir_click(ml_fsetup);
	check(was && ir_on == was, "iron rooms: ... and does nothing");
	ir_on_gone(&R1);
	check(!ir_lobby && !ir_on && !ir_private && ir_want, "iron rooms: the room is gone: nothing of it is left but the choice");
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x16;
	lf_game_lobby = td_lobby = &R3, iq_says = "IRONLY", iq_sends = 0;
	ir_tick(t + 200000);
	int s1 = iq_shown() && iq_ticked() && !iq_enabled;
	ir_click(ml_fsetup);
	check(s1 && !ir_on && ir_want && !iq_sends, "iron rooms: a guest in such a room sees it ticked and greyed; his click does nothing");
	iq_says = "PUBLIC";
	ir_tick(t + 202000);
	check(!iq_shown(), "iron rooms: a guest in an open room does not see the box");
	ml_fsetup[0x1f24] = 2;
	ir_tick(t + 204000);
	check(!iq_shown(), "iron rooms: a game alone: no box");
	ml_fsetup[0x1f24] = 0;

	/* 9. the help box, the check box's place in the window's copy */
	static char help[4][120];
	check(ml_help(IR_ID, help, 4) == 3 && !ir_help(NK_ARM_ID, help, 4), "iron rooms: the help box explains it");
	static const char xml[] =
	    "<ROOT>\r\n    <PLAYERSWIN height=\"725\">\r\n      <POSITIONING y=\"584\" inc_y=\"26\">\r\n      </POSITIONING>\r\n    </PLAYERSWIN>\r\n    <RULESWIN name=\"ruleswin\" height=\"725\">\r\n"
	    "      <POSITIONING y=\"584\" inc_y=\"26\">\r\n        <CHECK name=\"check0\" show=\"0\"/>\r\n        <CHECK name=\"check4\" show=\"0\"/>\r\n      </POSITIONING>\r\n"
	    "      <POSITIONING x=\"20\" y=\"584\" inc_y=\"26\">\r\n        <CHECK name=\"check5\" show=\"0\"/>\r\n        <CHECK name=\"check9\" show=\"0\"/>\r\n      </POSITIONING>\r\n"
	    "    </RULESWIN>\r\n</ROOT>\r\n";
	int s_ml = ml_ok, s_pr = pr_on;
	DWORD on = 0;
	ml_ok = pr_on = 0;
	char *o = ml_xml_make(xml, sizeof xml - 1, &on);
	int w = o ? uis_find(o, on, "<RULESWIN name=\"ruleswin\" height=\"740\">") : -1, c1 = o ? uis_find(o, on, "<POSITIONING y=\"582\" inc_y=\"21\">") : -1,
	    c2 = o ? uis_find(o, on, "<POSITIONING x=\"20\" y=\"582\" inc_y=\"21\">") : -1, x1 = o ? uis_find(o, on, "<POSITIONING y=\"687\">") : -1,
	    x2 = o ? uis_find(o, on, "<POSITIONING x=\"20\" y=\"687\">") : -1, x3 = o ? uis_find(o, on, "ronfix_irononly\" id=\"29704\"") : -1, e = o ? uis_find(o, on, "</RULESWIN>") : -1;
	check(ir_xml_ok && nk_xml_ok && w > 0 && c1 > w && c2 > c1 && x1 > c2 && x2 > x1 && x3 > x2 && e > x3 && uis_find(o, on, "<PLAYERSWIN height=\"725\">") > 0 &&
	          on == (DWORD)lstrlenA(o) && on == sizeof xml - 1 + (DWORD)lstrlenA(nk_xml_ins) + (DWORD)lstrlenA(ir_xml_ins),
	      "iron rooms: the window's copy: seven rows, closer together, the window higher, other windows untouched");
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	ir_ready = 0;
	o = ml_xml_make(xml, sizeof xml - 1, &on);
	check(o && !ir_xml_ok && nk_xml_ok && uis_find(o, on, "ronfix_irononly") < 0 && uis_find(o, on, "height=\"740\"") < 0 && uis_find(o, on, "<POSITIONING y=\"692\">") > 0,
	      "iron rooms: switched off: six rows as before");
	if (o)
		HeapFree(GetProcessHeap(), 0, o);

	/* 10. switched off: everything as in the game */
	ir_want = 1, ir_lobby = 0, iq_new = &R1;
	w_pf_find(0, 0, cfg, 0);
	int z1 = !lstrcmpA(iq_filter, theirs), z2 = !lstrcmpA(iq_make("Game", "PUBLIC"), "PUBLIC"), z3 = !lstrcmpA(iq_post(&R1, "PUBLIC"), "-");
	*(DWORD *)(iq_box + 8) = 4;
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;
	ir_tick(t + 300000);
	check(z1 && z2 && z3 && !iq_shown() && !ir_lobby, "iron rooms: [lobby] IronRooms=0: the game's own search, rooms and window");

	ml_ok = s_ml, pr_on = s_pr;
	DeleteFileA(ini);
	ir_ini[0] = 0, ir_want = ir_on = ir_said = ir_private = ir_making = 0, ir_lobby = 0, ir_box = ir_setup_seen = 0;
	pf_find_orig = 0, pf_finish_orig = 0, pf_create_orig = 0;
	*(unsigned char **)(ml_fsetup + PR_CHECK_AT(NK_LIKE)) = 0;
	zero(lf_q, sizeof lf_q), zero(rl_rooms, sizeof rl_rooms);
	for (unsigned i = 0; i < sizeof s_ltm; i++)
		((volatile char *)ltm)[i] = ((char *)s_ltm)[i];
	lf_strcpy(pf_user, s_user, sizeof pf_user), lf_strcpy(lt_self, s_self, sizeof lt_self);
	ml_send = s_send, gr_search = s_search, nk_enable = s_enable, nk_find = s_find, nk_ready = s_nk;
	lf_netsys_global = s_ns, lf_game_lobby = s_game, td_lobby = s_td, td_frozen = s_frozen, lf_enabled = s_lf, lt_enabled = s_lt;
	cap_clear();
}
