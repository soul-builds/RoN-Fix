/* Unit tests for lobbytag.c (who in the lobby has RoN-Fix, from PlayFab member data). Included by thunk_test.c after
 * turndelay_tests.c: it reuses that file's fake lobby (members with their ronfix_turn and ronfix_ver values), the fake
 * lobby window pointer and the log capture. Time is passed in, so the grace period needs no waiting. */

static void lt_peer(int k, const char *name, const char *id)
{
	static unsigned char obj[8][4];
	seen[k].ptr = obj[k];
	lf_strcpy(seen[k].name, name, 48);
	lf_strcpy(seen[k].id, id, 40);
}
/* the Steam link's first two entries, kept and put back byte by byte (no memcpy without the CRT) */
static struct sl_peer lt_kept[2];
static void lt_slp_keep(int back)
{
	for (unsigned i = 0; i < sizeof lt_kept; i++) {
		volatile unsigned char *a = (unsigned char *)slp + i, *b = (unsigned char *)lt_kept + i;
		if (back)
			*a = *b;
		else
			*b = *a;
	}
}
static void lt_slp_set(int k, const char *id, int ready, int release, int gave_up)
{
	zero(&slp[k], sizeof slp[k]);
	slp[k].ptr = (unsigned char *)0x5000 + k, slp[k].id_len = lstrlenA(id);
	for (int i = 0; id[i]; i++)
		slp[k].id[i] = (unsigned char)id[i];
	slp[k].ready = ready, slp[k].release = release, slp[k].gave_up = gave_up;
}
static const char *const lt_k27[27] = { "_a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m", "n",
	                                    "o", "p", "q", "r", "s", "t", "u", "v", "w", "x", "y", "z", "zz" };

static void test_lobbytag(void)
{
	static const char A[] = "AAAA1111AAAA1111", B[] = "BBBB2222BBBB2222", C[] = "CCCC3333CCCC3333", D[] = "DDDD4444DDDD4444";
	static struct pf_key me = { "AAAA1111AAAA1111", "title_player_account" };
	static unsigned mu3[3], mu27[3], muc[3];
	char name[16];
	const void *mu;
	exe_base = (unsigned char *)&lf_setup_ptr - RVA_SETUPWIN_PTR;
	lf_setup_ptr = (void *)0x1234;
	td_get_members = td_fake_members, td_get_member_prop = td_fake_member_prop, td_get_owner = td_fake_owner;
	lf_game_lobby = 0, td_lobby = (void *)0x9000;
	lt_enabled = 1, lt_self[0] = 0;

	/* 1. what this PC says about itself, and what it accepts from others */
	lt_set_release(16, "0.16");
	int v1 = !lstrcmpA(lt_val, "16:0.16");
	lt_set_release(16, "");
	int v2 = !lstrcmpA(lt_val, "16");
	lt_set_release(16, "0.16 beta!");
	int v3 = !lstrcmpA(lt_val, "16:0.16beta");
	lt_set_release(0, "0.16");
	check(v1 && v2 && v3 && !lt_val[0], "tags: our value is <release>:<name>, plain characters only, nothing without a release number");
	check(lt_parse("16:0.16", name, 16) == 16 && !lstrcmpA(name, "0.16") && lt_parse("17", name, 16) == 17 && !name[0] &&
	          lt_parse("18:0.18:g1", name, 16) == 18 && !lstrcmpA(name, "0.18"),
	      "tags: a member's value gives release and name; a later release may add a third part");
	check(!lt_parse("", name, 16) && !lt_parse("abc", name, 16) && !lt_parse("16x", name, 16) && !lt_parse("12345", name, 16) &&
	          !lt_parse("16:<b>", name, 16) && !lt_parse("0", name, 16),
	      "tags: junk in a member's value is not taken for a release");

	/* 2. the key rides on our own member posts in the game lobby */
	lt_set_release(16, "0.16");
	td_capable = 1, td_host_wants = 0;
	mu3[0] = 3, mu3[1] = (unsigned)tdk, mu3[2] = (unsigned)tdv;
	mu = mu3;
	td_rewrite((void *)0x9000, &mu);
	lt_rewrite(&me, &mu);
	const unsigned *m = mu;
	const char *const *mk = (const char *const *)m[1], *const *mv = (const char *const *)m[2];
	check(m[0] == 5 && !lstrcmpA(mk[1], "_team_0") && !lstrcmpA(mv[1], "8") && !lstrcmpA(mk[3], "ronfix_turn") && !lstrcmpA(mk[4], "ronfix_ver") &&
	          !lstrcmpA(mv[4], "16:0.16") && !lstrcmpA(lt_self, A),
	      "tags: a game-lobby member post gets ronfix_ver after ronfix_turn, the game's keys kept, our own id noted");
	const void *again = mu;
	lt_rewrite(&me, &again);
	muc[0] = 2, muc[1] = (unsigned)tdck, muc[2] = (unsigned)tdcv;
	const void *chat = muc;
	lt_rewrite(&me, &chat);
	mu27[0] = 27, mu27[1] = (unsigned)lt_k27, mu27[2] = (unsigned)lt_k27;
	const void *big = mu27;
	lt_rewrite(&me, &big);
	check(again == mu && chat == muc && big == mu27,
	      "tags: untouched are a post that has the key, the Game Browser's chat lobby, and a post with more than 26 keys");
	lt_enabled = 0;
	const void *off = mu3;
	lt_rewrite(&me, &off);
	lt_enabled = 1, lt_val[0] = 0;
	const void *norel = mu3;
	lt_rewrite(&me, &norel);
	lt_set_release(16, "0.16");
	lf_setup_ptr = 0;
	const void *nowin = mu3;
	lt_rewrite(&me, &nowin);
	lf_setup_ptr = (void *)0x1234;
	check(off == mu3 && norel == mu3 && nowin == mu3, "tags: nothing is added with Tags=0, without a release number, or outside a lobby window");
	td_capable = 0;
	mu = mu3;
	td_rewrite((void *)0x9000, &mu);
	lt_rewrite(&me, &mu);
	td_capable = 1;
	m = mu;
	check(m[0] == 4 && !lstrcmpA(((const char *const *)m[1])[3], "ronfix_ver"), "tags: the key does not depend on the shorter command delay being possible");

	/* 3. who has it: A = this PC and host, B and C other players. PlayFab's key list (core v25) says whether a
	 * member's game has posted its slot; the Steam link is kept out until section 6 */
	td_get_member_keys = td_fake_member_keys;
	lt_slp_keep(0);
	zero(&slp[0], sizeof slp[0]), zero(&slp[1], sizeof slp[1]);
	td_nlob = 3, td_owner = A;
	td_lob[0].id = A, td_lob[0].val = "1", td_lob[0].ver = "16:0.16", td_lob[0].slot = 1;
	td_lob[1].id = B, td_lob[1].val = 0, td_lob[1].ver = 0, td_lob[1].slot = 0;
	td_lob[2].id = C, td_lob[2].val = 0, td_lob[2].ver = 0, td_lob[2].slot = 0;
	zero(slots, sizeof slots);
	lf_strcpy(slots[0].a, A, 48), lf_strcpy(slots[1].a, B, 48), lf_strcpy(slots[2].a, C, 48);
	slots_valid = 1;
	zero(seen, sizeof seen);
	lt_peer(0, "Alpha", A), lt_peer(1, "Bravo", B);
	cap_clear();
	DWORD t = 500000;
	lt_tick(1, 1, t);
	lt_tick(1, 0, t + 500); /* inside the one-second rhythm: no read */
	check(count_of("LOBBY tag:") == 0 && ltm[0].id[0], "tags: a player who has just joined is not judged yet");
	td_lob[1].val = "1", td_lob[1].ver = "16:0.16", td_lob[1].slot = 1;
	lt_tick(1, 0, t + 1000);
	lt_tick(1, 0, t + 2000);
	check(count_of("LOBBY tag: Bravo has IRoN 0.16") == 1,
	      "tags: a player whose member data names a release is noted once in the log");
	lt_tick(1, 0, t + 8000);
	int before_name = count_of("without");
	lt_peer(2, "Charlie", C);
	lt_tick(1, 0, t + 9000);
	int unposted = count_of("Charlie") == 0 && ltm[2].state == LT_UNKNOWN;
	td_lob[2].slot = 1; /* his game posts its slot, without our key */
	lt_tick(1, 0, t + 10000);
	check(before_name == 0 && unposted, "tags: a player whose game has not posted its slot is not called \"without\", however long (core v25: a friend with IRoN 1.2, 2026-11-29)");
	check(count_of("LOBBY tag: Charlie plays without IRoN") == 1,
	      "tags: once his game has posted its slot without our key, after the grace period and once the name is known: said to play without it, once");
	td_lob[2].val = "1";
	lt_tick(1, 0, t + 11000);
	td_lob[2].ver = "banana";
	lt_tick(1, 0, t + 12000);
	check(count_of("LOBBY tag: Charlie has an older version (RoN-Fix 0.11 to 0.15)") == 1 && count_of("Charlie") == 2,
	      "tags: only ronfix_turn = an older release; an unreadable ronfix_ver still counts as having it, nothing said twice");
	td_lob[2].ver = "17:0.17";
	lt_tick(1, 0, t + 13000);
	check(count_of("LOBBY tag: Charlie has IRoN 0.17") == 1, "tags: a newer value for the same player is announced");

	/* 4. the summary when the host's countdown starts */
	td_nlob = 4;
	td_lob[3].id = D, td_lob[3].val = 0, td_lob[3].ver = 0, td_lob[3].slot = 1;
	lf_strcpy(slots[3].a, D, 48);
	lt_peer(3, "Delta", D);
	lt_tick(1, 0, t + 20000);
	lt_tick(1, 0, t + 27000);
	slots[0].v[10] = 2;
	lt_tick(1, 0, t + 28000);
	lt_tick(1, 0, t + 29000);
	check(count_of("LOBBY tag: Delta plays without IRoN") == 1 && count_of("LOBBY tag: IRoN: 3 of 4 players have it; without: Delta") == 1,
	      "tags: at the start countdown one line sums the lobby up and names who plays without it");
	slots[0].v[10] = 1;
	lt_tick(1, 0, t + 30000);
	td_lob[3].val = "2", td_lob[3].ver = "16:0.16";
	slots[0].v[10] = 2;
	lt_tick(1, 0, t + 31000);
	check(count_of("LOBBY tag: Delta has IRoN 0.16") == 1 && count_of("LOBBY tag: IRoN: every player in this lobby has it") == 1,
	      "tags: a cancelled countdown that starts again is summed up again; everybody having it is said so");
	slots[0].v[10] = 1;

	/* 5. leaving, coming back, a new lobby, switched off, alone */
	td_nlob = 3;
	td_lob[1] = td_lob[2], td_lob[2] = td_lob[3]; /* B has left */
	lt_tick(1, 0, t + 40000);
	td_nlob = 4;
	td_lob[3].id = B, td_lob[3].val = "1", td_lob[3].ver = "16:0.16";
	lt_tick(1, 0, t + 41000);
	check(count_of("LOBBY tag: Bravo has IRoN 0.16") == 2, "tags: a player who left and came back is announced again");
	cap_clear();
	lt_tick(1, 1, t + 50000);
	check(count_of("has IRoN") == 3 && count_of("Alpha") == 0, "tags: a new lobby window starts over; this PC is never announced to itself");
	cap_clear();
	lt_enabled = 0;
	lt_tick(1, 1, t + 60000);
	lt_tick(1, 0, t + 70000);
	lt_enabled = 1;
	td_nlob = 1;
	slots[0].v[10] = 2;
	lt_tick(1, 1, t + 80000);
	lt_tick(1, 0, t + 81000);
	check(count_of("LOBBY tag:") == 0, "tags: Tags=0 reads and says nothing; alone in a lobby there is no summary");

	/* 6. core v25: this PC's Steam link says who has it before their game posts anything (a friend on 2026-11-29 joined,
	 * touched nothing, and was called "without" 2 s after his IRoN 1.2 had answered over Steam) */
	char rn[16];
	lt_set_release(20, "1.3");
	lt_relname(20, rn, sizeof rn);
	int r20 = !lstrcmpA(rn, "1.3");
	lt_relname(19, rn, sizeof rn);
	int r19 = !lstrcmpA(rn, "1.2");
	lt_relname(22, rn, sizeof rn);
	int r22 = !lstrcmpA(rn, "2.0");
	lt_relname(27, rn, sizeof rn);
	r22 = r22 && !lstrcmpA(rn, "2.4");
	lt_relname(39, rn, sizeof rn);
	r22 = r22 && !lstrcmpA(rn, "2.5.4");
	lt_relname(21, rn, sizeof rn);
	check(r20 && r19 && r22 && !rn[0], "tags: a release number from the Steam link gets its name: ours, the known ones, none for others");
	slots[0].v[10] = 0;
	td_nlob = 4;
	td_lob[0].id = A, td_lob[0].val = "1", td_lob[0].ver = "20:1.3::r2", td_lob[0].slot = 1;
	td_lob[1].id = B, td_lob[1].val = 0, td_lob[1].ver = 0, td_lob[1].slot = 0;
	td_lob[2].id = C, td_lob[2].val = 0, td_lob[2].ver = 0, td_lob[2].slot = 0;
	td_lob[3].id = D, td_lob[3].val = 0, td_lob[3].ver = 0, td_lob[3].slot = 0;
	lt_slp_set(0, B, 1, 19, 0); /* Bravo's IRoN 1.2 answered our hello */
	lt_slp_set(1, C, 0, 0, 0);  /* Charlie: hellos sent, no answer yet; Delta: no Steam id (no entry) */
	lf_strcpy(lt_self, A, sizeof lt_self);
	sl_enabled = 1, sl_broken = 0;
	cap_clear();
	t += 100000;
	lt_tick(1, 1, t);
	check(count_of("LOBBY tag: Bravo has IRoN 1.2 (from the Steam link: its lobby data does not say it yet)") == 1 && count_of("Charlie") == 0 && count_of("Delta") == 0,
	      "tags: a player whose game has posted nothing is announced from the Steam link at once (the source in the log only); the others are not judged");
	td_lob[1].val = "1", td_lob[1].ver = "19:1.2::r1", td_lob[1].slot = 1;
	td_lob[2].slot = 1, td_lob[3].slot = 1; /* Charlie's and Delta's games post their slots, without our key */
	lt_tick(1, 0, t + 1000);
	lt_tick(1, 0, t + 7000);
	int b_once = count_of("Bravo") == 1, c_wait = count_of("Charlie") == 0, d_none = count_of("LOBBY tag: Delta plays without IRoN") == 1;
	slots[0].v[10] = 2;
	lt_tick(1, 0, t + 8000);
	int sum1 = count_of("LOBBY tag: IRoN: 2 of 4 players have it; without: Delta; not known yet: Charlie") == 1;
	slots[0].v[10] = 1;
	slp[1].gave_up = 1; /* 8 hellos without an answer */
	lt_tick(1, 0, t + 9000);
	check(b_once && c_wait && d_none && sum1 && count_of("LOBBY tag: Charlie plays without IRoN") == 1,
	      "tags: the same release in his key says nothing new; posted without our key: \"without\" once the Steam link gave up (or has no entry), \"not known yet\" before");
	lt_slp_set(1, C, 1, 99, 0); /* Charlie's IRoN answers late (a newer release than we know) */
	lt_tick(1, 0, t + 10000);
	check(count_of("LOBBY tag: Charlie has IRoN (release 99) (from the Steam link") == 1, "tags: a late answer over Steam corrects \"without\"");
	sl_broken = 1; /* this PC's Steam link broke: its entries say nothing */
	td_lob[3].slot = 0;
	cap_clear();
	lt_tick(1, 1, t + 20000);
	lt_tick(1, 0, t + 30000);
	check(count_of("Delta") == 0, "tags: with this PC's Steam link broken, a player whose game has posted nothing stays not known");
	sl_broken = 0;

	slots[0].v[10] = 0;
	lt_val[0] = 0, lt_self[0] = 0;
	for (int i = 0; i < 4; i++)
		td_lob[i].ver = 0, td_lob[i].slot = 0;
	td_get_member_keys = 0;
	lt_slp_keep(1);
	zero(seen, sizeof seen);
	zero(ltm, sizeof ltm);
}

/* the exe's connection data: the slots, and the copy of them as last sent (+0xA87); the game's call that sends one */
static unsigned char lt_tconn[0xd00], *lt_tconn_ptr = lt_tconn;
static unsigned short lt_th[2][20];
static int lt_tpushes, lt_tok, lt_tsays, lt_tteams;
static void THISCALL lt_fake_push(void *conn, unsigned slot, int force)
{
	unsigned char *c = conn, *e = c + slot * LT_SLOT, *sent = c + LT_SENT + slot * LT_SLOT;
	lt_tpushes++;
	lt_tok += c == lt_tconn && slot == 1 && !force && sent[LT_READY] != e[LT_READY];
	lt_tteams += sent[LT_TEAM] != e[LT_TEAM]; /* the team would go out too */
	if (lt_tsays) { /* posted: the copy brought up to date, our key with it (lt_rewrite) */
		sent[LT_READY] = e[LT_READY], sent[LT_TEAM] = e[LT_TEAM];
		lt_said = 1;
	}
}
static void test_lobby_leftover(void)
{
	static unsigned char pb[0xb0], pa[0xb0];
	DWORD t = 500000;
	zero(lt_tconn, sizeof lt_tconn);
	zero(slots, sizeof slots);
	zero(seen, sizeof seen);
	mk_wstr(lt_tconn, L"BBBB2222BBBB2222", lt_th[0]), mk_wstr(lt_tconn + SLOT_SIZE, L"AAAA1111AAAA1111", lt_th[1]);
	lt_tconn[LT_READY] = 12, lt_tconn[SLOT_SIZE + LT_READY] = 1; /* left over from the match before */
	slots_valid = 0;
	td_frozen = 0;
	slot_scan(lt_tconn, t);
	td_tick(1, 0, 1);
	int left = !cd_running() && !td_countdown();
	slot_scan(lt_tconn, t + 100);
	td_tick(1, 0, 0);
	check(left && !cd_running() && !td_countdown(), "countdown: a ready byte left over from the match before (12) is none, however long the window stays open");
	lt_tconn[LT_READY] = 0;
	slot_scan(lt_tconn, t + 200);
	int zero_ = !cd_running();
	lt_tconn[LT_READY] = 2;
	slot_scan(lt_tconn, t + 300);
	td_tick(1, 0, 0);
	int runs = cd_running() && td_countdown();
	slots_valid = 0; /* the next window, opened with 2 left over; the host's next countdown is seen from its first other value */
	slot_scan(lt_tconn, t + 400);
	td_tick(1, 0, 1);
	int next = !cd_running() && !td_countdown();
	lt_tconn[LT_READY] = 3;
	slot_scan(lt_tconn, t + 500);
	check(zero_ && runs && next && cd_running(), "countdown: seen as soon as the host's ready byte is 2 or more and not what the window found");
	lt_tconn[LT_READY] = 0;
	slot_scan(lt_tconn, t + 600);
	td_tick(1, 0, 0);

	/* a guest says that this PC has IRoN before his first click */
	*(unsigned *)(pb + PEER_FLAGS) = 1, *(unsigned *)(pa + PEER_FLAGS) = 4;
	seen[0].ptr = pb, seen[1].ptr = pa;
	lf_strcpy(seen[0].id, "BBBB2222BBBB2222", 40), lf_strcpy(seen[1].id, "AAAA1111AAAA1111", 40);
	lt_tconn[SLOT_SIZE + LT_READY] = 0, lt_tconn[LT_SENT + SLOT_SIZE + LT_READY] = 0;
	slot_scan(lt_tconn, t + 700);
	lt_enabled = 1, lt_push = lt_fake_push, lt_conn_pp = &lt_tconn_ptr, lt_tpushes = lt_tok = 0, lt_tsays = 1;
	void *lob = td_lobby, *lob2 = lf_game_lobby;
	td_lobby = lf_game_lobby = 0; /* not known before this PC's first post */
	lt_set_release(26, "2.4");
	cap_clear();
	lt_tick(1, 1, t);
	lt_tick(1, 0, t + 1000);
	int wait = !lt_tpushes;
	lt_tick(1, 0, t + 2000);
	int one = lt_tpushes == 1 && lt_tok == 1 && lt_tconn[LT_SENT + SLOT_SIZE + LT_READY] == 0;
	for (int i = 3; i < 30; i++)
		lt_tick(1, 0, t + i * 1000);
	check(wait && one && lt_tpushes == 1 && count_of("LOBBY tag: this PC's slot 1 posted") == 1,
	      "tags: a guest's slot is posted by the game's own call 2 s after joining, once, without a click and without the room's handle");
	lt_tteams = 0, lt_tpushes = 0; /* the team: left out when none was sent or received before, else as the game does it */
	unsigned char *team = lt_tconn + SLOT_SIZE + LT_TEAM, *team_sent = team + LT_SENT;
	*team = 8, *team_sent = 0xff;
	lt_tick(1, 1, t += 100000), lt_tick(1, 0, t + 1000), lt_tick(1, 0, t + 3000);
	int out = lt_tpushes == 1 && !lt_tteams && *team == 8 && *team_sent == 0xff;
	*team_sent = 2;
	lt_tick(1, 1, t += 100000), lt_tick(1, 0, t + 1000), lt_tick(1, 0, t + 3000);
	check(out && lt_tpushes == 2 && lt_tteams == 1 && *team_sent == 8, "tags: that first post leaves out a team nobody has chosen, so that the host's own counts");
	*team = *team_sent = 0;
	lt_tsays = 0, lt_tpushes = lt_tok = 0; /* nothing goes out: three tries, and the copy stays as it was */
	lt_tick(1, 1, t += 100000);
	for (int i = 1; i < 40; i++)
		lt_tick(1, 0, t + i * 1000);
	int three = lt_tpushes == 3 && lt_tok == 3 && lt_tconn[LT_SENT + SLOT_SIZE + LT_READY] == 0;
	lt_tpushes = 0;
	*(unsigned *)(pb + PEER_FLAGS) = 0, *(unsigned *)(pa + PEER_FLAGS) = 5; /* this PC hosts */
	lt_tick(1, 1, t += 100000), lt_tick(1, 0, t + 5000), lt_tick(1, 0, t + 10000);
	*(unsigned *)(pb + PEER_FLAGS) = 1, *(unsigned *)(pa + PEER_FLAGS) = 4;
	lt_tconn[LT_READY] = 2; /* the countdown runs */
	slot_scan(lt_tconn, t + 11000);
	lt_tick(1, 1, t += 100000), lt_tick(1, 0, t + 5000), lt_tick(1, 0, t + 10000);
	lt_tconn[LT_READY] = 0, lt_tconn[SLOT_SIZE + 0x34] = 7; /* he is being booted */
	slot_scan(lt_tconn, t + 11000);
	lt_tick(1, 1, t += 100000), lt_tick(1, 0, t + 5000), lt_tick(1, 0, t + 10000);
	lt_tconn[SLOT_SIZE + 0x34] = 0;
	slot_scan(lt_tconn, t + 11000);
	lt_enabled = 0;
	lt_tick(1, 1, t += 100000), lt_tick(1, 0, t + 5000), lt_tick(1, 0, t + 10000);
	lt_enabled = 1;
	check(three && !lt_tpushes, "tags: three tries at most; none as the host, in the countdown, while being booted, or with Tags=0");
	static const char *kc[] = { "chat" }, *ks[] = { "_tribe_1" }, *vv[] = { "1" };
	static struct pf_key me = { "AAAA1111AAAA1111", "title_player_account" };
	static unsigned m1[3], m2[3];
	const void *mu = m1;
	m1[0] = 1, m1[1] = (unsigned)kc, m1[2] = (unsigned)vv, m2[0] = 1, m2[1] = (unsigned)ks, m2[2] = (unsigned)vv;
	lt_said = 0;
	lt_rewrite(&me, &mu);
	int chat = !lt_said;
	mu = m2;
	lt_rewrite(&me, &mu);
	check(chat && lt_said, "tags: this PC's own post of its slot counts as said, a post to the chat lobby does not");

	lt_push = 0, lt_conn_pp = 0, lt_said = 0, lt_val[0] = 0, lt_self[0] = 0;
	td_lobby = lob, lf_game_lobby = lob2;
	zero(slots, sizeof slots);
	zero(cd_found, sizeof cd_found), zero(cd_live, sizeof cd_live);
	zero(seen, sizeof seen);
	zero(ltm, sizeof ltm);
	slots_valid = 0;
	td_tick(0, 1, 0);
}
