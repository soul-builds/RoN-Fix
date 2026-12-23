/* Unit tests for nukes.c (the host's switches No Armageddon and No Nukes): the three pieces of code put into the game, the
 * bits from the window to the match, what a match without them clears, the room as host, as guest and in a game alone, the
 * clicks, the presets, the setupwin copy, the help box, the resend after a refused post, what the lobby agrees on.
 * Included by thunk_test.c after presets_tests.c (reuses the fake setup window of maplist_tests.c). */

static unsigned char nk_tset[0x900], *nk_tset_ptr, nk_tbox[2][0x300], nk_tlike[0x300];
static int nk_tsent;
static void __cdecl nk_tsend(void) /* the game's: both numbers copied as sent */
{
	nk_tsent++;
	*(unsigned *)(ml_fconn + ML_CONN_SENT) = *(unsigned *)(ml_fconn + ML_CONN_SEED);
	*(unsigned *)(ml_fconn + NK_CONN_BOXES_SENT) = *(unsigned *)(ml_fconn + NK_CONN_BOXES);
}
static int nk_tgame_clicks, nk_tgame_id, nk_tenabled[2];

/* what 0x006DB810 does after its first five bytes: here it answers 7 */
__attribute__((naked)) static void nk_tback(void)
{
	__asm__ volatile("popl %ebx\n\t"
	                 "movl %ebp, %esp\n\t"
	                 "popl %ebp\n\t"
	                 "movl $7, %eax\n\t"
	                 "ret $4\n");
}
/* what 0x006DBD10 does after its first six bytes: here it answers 4 */
__attribute__((naked)) static void nk_tsback(void)
{
	__asm__ volatile("movl %ebp, %esp\n\t"
	                 "popl %ebp\n\t"
	                 "movl $4, %eax\n\t"
	                 "ret $8\n");
}
static void *volatile nk_tstatus_fn;
static int nk_tstatus(int type)
{
	nk_tstatus_fn = (void *)nk_status_thunk;
	return ((int(THISCALL *)(void *, int, int))nk_tstatus_fn)(nk_tset, type, 1);
}
static void *volatile nk_ttype_fn; /* (volatile: the compiler must not see that it is a naked function of another type) */
static int nk_ttype(int type)
{
	nk_ttype_fn = (void *)nk_type_thunk;
	return ((int(THISCALL *)(void *, int))nk_ttype_fn)(nk_tset, type);
}
static int nk_tcount(void) /* the counted nukes after one more */
{
	__asm__ volatile("call *%1" : : "a"(nk_tset), "r"((void *)nk_count_thunk) : "cc", "memory");
	return *(int *)(nk_tset + 0x6e0);
}
static int nk_twindow(void) /* the piece after the game's loop: EDX as the game expects it, the byte counted */
{
	int edx = 0;
	__asm__ volatile("pushl %%esi\n\tpushl %%ebx\n\tmovl %1, %%esi\n\tmovl %2, %%ebx\n\tcall *%3\n\tpopl %%ebx\n\tpopl %%esi"
	                 : "=d"(edx) : "a"(nk_tset), "c"(ml_fsetup), "D"((void *)nk_window_thunk) : "cc", "memory");
	return edx == (int)(UINT_PTR)(ml_fsetup + 0x20fc);
}
static int nk_tresets;
static void THISCALL nk_treset(void *setup) { nk_tresets += setup == (void *)ml_fsetup; }
static int THISCALL nk_tgame_toggle(void *setup, int id)
{
	(void)setup;
	nk_tgame_clicks++, nk_tgame_id = id;
	return 0;
}
static void THISCALL nk_tenable(void *ctl, int on)
{
	nk_tenabled[(unsigned char *)ctl == nk_tbox[1]] = on;
	*(DWORD *)((unsigned char *)ctl + 8) = (*(DWORD *)((unsigned char *)ctl + 8) & ~8u) | (on ? 0 : 8);
}
static unsigned char *nk_tfind(unsigned char *setup, int id)
{
	(void)setup;
	return id == NK_ARM_ID ? nk_tbox[0] : id == NK_NUKE_ID ? nk_tbox[1] : 0;
}
static unsigned *nk_tconn(void) { return (unsigned *)(ml_fconn + NK_CONN_BOXES); }
static unsigned *nk_tsettings(void) { return (unsigned *)(nk_tset + NK_SET_BOXES); }
static int nk_tshown(int i) { return *(DWORD *)(nk_tbox[i] + 8) & 1; }
static int nk_tticked(int i) { return nk_tbox[i][0x284] & 1; }

static void test_nukes(void)
{
	char ini[MAX_PATH], v[8];
	DWORD n = GetTempPathA(MAX_PATH - 40, ini);
	wsprintfA(ini + n, "ronfix-nukes-%lu.ini", GetTickCount());
	void **s_ns = lf_netsys_global;
	int s_frozen = td_frozen, s_help = ml_help_safe;
	ml_send_fn s_send = ml_send;
	unsigned char **s_pp = nk_set_pp;

	/* 1. a nuke counted or not; the two types refused or not */
	zero(nk_tset, sizeof nk_tset);
	nk_tset_ptr = nk_tset, nk_set_pp = &nk_tset_ptr, nk_type_back = (void *)nk_tback, nk_status_back = (void *)nk_tsback;
	nk_allowed = 0, *nk_tsettings() = NK_BITS | 0x7ff;
	int c1 = nk_tcount(), t1 = nk_ttype(0x13b), t2 = nk_ttype(0x13c);
	check(c1 == 1 && t1 == 7 && t2 == 7, "nukes: a match where not everybody has the switches: every nuke counted, both types as the game says");
	nk_allowed = 1, nk_skipped = 0;
	int c2 = nk_tcount(), sk = nk_skipped, t3 = nk_ttype(0x13b), t4 = nk_ttype(0x13c), t5 = nk_ttype(0x139), t6 = nk_ttype(0x13a), t7 = nk_ttype(0x13d), t8 = nk_ttype(3);
	check(c2 == 1 && sk == 1 && !t3 && !t4, "nukes: both switches on: no nuke counted, no Nuclear Missile, no Nuclear ICBM");
	int s1 = nk_tstatus(0x13b), s2 = nk_tstatus(0x13c), s3 = nk_tstatus(0x13a), s4 = nk_tstatus(0x13d), s5 = nk_tstatus(3);
	check(!s1 && !s2 && s3 == 4 && s4 == 4 && s5 == 4, "nukes: No Nukes: the two nukes cannot be researched either, everything else as the game says");
	check(t5 == 7 && t6 == 7 && t7 == 7 && t8 == 7, "nukes: V2 Rocket, Cruise Missile and every other type stay as the game says");
	*nk_tsettings() = NK_ARM;
	int c3 = nk_tcount(), t9 = nk_ttype(0x13b), s6 = nk_tstatus(0x13b);
	*nk_tsettings() = NK_NUKE | 0xffff;
	int c4 = nk_tcount(), t10 = nk_ttype(0x13b);
	*nk_tsettings() = 0x7ff | 0x80000000u;
	int c5 = nk_tcount(), t11 = nk_ttype(0x13b);
	nk_tset_ptr = 0;
	int t12 = nk_ttype(0x13b), s7 = nk_tstatus(0x13c);
	nk_tset_ptr = nk_tset, *nk_tsettings() = NK_BITS, nk_allowed = 0;
	int s8 = nk_tstatus(0x13b);
	nk_allowed = 1, *nk_tsettings() = 0x7ff | 0x80000000u;
	check(s6 == 4 && s7 == 4 && s8 == 4, "nukes: without No Nukes, without settings or with a player who has no switches: research as in the game");
	nk_tset_ptr = nk_tset;
	check(c3 == 1 && t9 == 7 && c4 == 2 && t10 == 0 && c5 == 3 && t11 == 7 && t12 == 7, "nukes: each switch alone does only its own part; without them, or without settings, the game's");

	/* 2. from the window into the match, and what the set-up makes of it */
	ml_conn_pp = &ml_fconn_ptr, ml_fconn_ptr = ml_fconn;
	nk_ready = 1, nk_fresh = 0;
	nk_tset[0x36] = 6;
	*nk_tsettings() = 0x80000605u | NK_ARM, *nk_tconn() = NK_NUKE | 0x5;
	int edx = nk_twindow();
	check(edx && nk_tset[0x36] == 7 && *nk_tsettings() == (0x80000605u | NK_NUKE) && nk_fresh, "nukes: the room's two bits go into the match after the game's own boxes, nothing else changed");
	cap_clear();
	nk_at_setup(1);
	check(nk_allowed && !nk_fresh && *nk_tsettings() == (0x80000605u | NK_NUKE) && count_of("NUKES this match: Armageddon as in the game, nukes OFF") == 1,
	      "nukes: an online match, everybody has the switches: they count");
	nk_twindow(), nk_at_setup(0);
	check(!nk_allowed && count_of("not every player has these switches") == 1 && *nk_tsettings() == 0x80000605u,
	      "nukes: an online match, not everybody has them: they do not count, and its recording does not carry them either");
	*nk_tsettings() = 0x80000605u | NK_BITS;
	nk_at_setup(-1);
	check(nk_allowed && *nk_tsettings() == 0x80000605u, "nukes: a match not from the setup window (a campaign): what the last match left is cleared");
	*nk_tsettings() = NK_BITS, *(unsigned short *)(nk_tset + 0x544) = 12;
	nk_at_setup(-1);
	check(nk_allowed && *nk_tsettings() == NK_BITS, "nukes: a saved game keeps the switches of its match");
	*(unsigned short *)(nk_tset + 0x544) = 0;
	cap_clear();
	nk_at_setup(-2);
	check(nk_allowed && *nk_tsettings() == NK_BITS && count_of("NUKES this match: Armageddon OFF, nukes OFF") == 1, "nukes: a recording played back keeps them too (its file is not named in the settings)");
	nk_ready = 0, nk_twindow(), nk_at_setup(1);
	check(!nk_allowed && !(*nk_tsettings() & NK_BITS), "nukes: a PC that cannot do them never has them on");

	/* 3. the room, as host */
	zero(ml_fns, sizeof ml_fns), zero(ml_fconn, sizeof ml_fconn);
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;
	ml_fns_ptr = ml_fns, lf_netsys_global = (void **)&ml_fns_ptr;
	ml_setup_pp = &ml_fsetup_ptr, ml_fsetup_ptr = ml_fsetup;
	ml_fsetup[0x1f24] = 0;
	*(unsigned char **)(ml_fsetup + PR_CHECK_AT(NK_LIKE)) = nk_tlike;
	zero(nk_tlike, sizeof nk_tlike), zero(nk_tbox, sizeof nk_tbox);
	for (int i = 0; i < 2; i++)
		*(void **)nk_tbox[i] = ml_tvt;
	ml_tvt[0x18 / 4] = (void *)ml_fake_show, ml_tvt[0x1c / 4] = (void *)ml_fake_hide;
	*(DWORD *)(nk_tlike + 8) = 5, *(DWORD *)(nk_tlike + 0x1d0) = 0x1234, *(DWORD *)(nk_tlike + 0x220) = 0x5678, nk_tlike[0x261] = 1;
	*(DWORD *)(nk_tbox[0] + 8) = *(DWORD *)(nk_tbox[1] + 8) = 4;
	lstrcpynA(nk_ini, ini, MAX_PATH);
	nk_find = nk_tfind, nk_enable = nk_tenable, nk_toggle_orig = nk_tgame_toggle, ml_send = nk_tsend, ml_help_safe = 1;
	nk_ready = 1, nk_everyone = 1, nk_want = 0, nk_setup_seen = 0, td_frozen = 0;
	*nk_tconn() = 0x181 | NK_BITS; /* left by the match before */
	nk_tsent = 0;
	nk_tick();
	check(*nk_tconn() == 0x181 && nk_tshown(0) && nk_tshown(1) && !nk_tticked(0) && !nk_tticked(1) && nk_tenabled[0] && nk_tenabled[1],
	      "nukes: a new room: both boxes shown, free, not ticked, and what the last match left is gone");
	check(*(DWORD *)(nk_tbox[1] + 0x1d0) == 0x1234 && *(DWORD *)(nk_tbox[0] + 0x220) == 0x5678 && nk_tbox[0][0x261] == 1, "nukes: they look like the game's own boxes");
	ml_fsetup[ML_PENDING_AT] = 1; /* a slot changed and not applied yet */
	nk_tsent = 0;
	int r = nk_toggle_hook(ml_fsetup, NK_NUKE_ID);
	nk_tick();
	int before = nk_tsent;
	ml_fsetup[ML_PENDING_AT] = 0;
	nk_tick();
	int after = nk_tsent;
	ml_pending_at -= ML_QUIET_MS;
	nk_tick();
	check(!before && !after && nk_tsent == 1 && nk_tticked(1), "nukes: a click while the host has a change not applied: ticked at once, sent after his Apply");
	nk_toggle_hook(ml_fsetup, NK_NUKE_ID), nk_tick();
	nk_tsent = 0;
	r = nk_toggle_hook(ml_fsetup, NK_NUKE_ID);
	nk_tick();
	GetPrivateProfileStringA("lobby", "NoNukes", "", v, sizeof v, ini);
	check(r == 0 && *nk_tconn() == (0x181 | NK_NUKE) && nk_tticked(1) && !nk_tticked(0) && nk_tsent == 1 && *(unsigned *)(ml_fconn + NK_CONN_BOXES_SENT) == *nk_tconn() && v[0] == '1',
	      "nukes: a click: ticked, sent to the others at once, kept in ronfix.ini");
	nk_tick(), nk_tick();
	check(nk_tsent == 1, "nukes: sent once, not every tick");
	nk_toggle_hook(ml_fsetup, 0x7401), nk_toggle_hook(ml_fsetup, 7);
	check(nk_tgame_clicks == 1 && nk_tgame_id == 7, "nukes: the game's own boxes go to the game, IRoN's ids never");
	nk_everyone = 0; /* somebody without them comes in */
	nk_tick();
	check(*nk_tconn() == 0x181 && !nk_tticked(1) && !nk_tenabled[1] && nk_tshown(1) && nk_want == NK_NUKE && nk_tsent == 2,
	      "nukes: a player without them in the room: off and greyed for everybody, the host's choice remembered");
	nk_toggle_hook(ml_fsetup, NK_ARM_ID);
	check(nk_want == NK_NUKE, "nukes: a click on a greyed box does nothing");
	nk_everyone = 1;
	nk_tick();
	check(*nk_tconn() == (0x181 | NK_NUKE) && nk_tticked(1) && nk_tenabled[1], "nukes: he leaves: the choice is back");
	td_frozen = 1;
	nk_toggle_hook(ml_fsetup, NK_NUKE_ID);
	check(nk_want == NK_NUKE, "nukes: no click during the start countdown");
	td_frozen = 0;
	*(DWORD *)(nk_tlike + 8) = 4; /* Load Saved Game: the game hides its boxes */
	nk_tick();
	check(!nk_tshown(0) && !nk_tshown(1), "nukes: hidden where the game hides its own");
	*(DWORD *)(nk_tlike + 8) = 5;

	/* 4. as a guest: what the host sent, greyed; hidden while not everybody has them */
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x16;
	*nk_tconn() = 0x181 | NK_ARM;
	nk_tsent = 0;
	nk_tick();
	check(nk_tshown(0) && nk_tticked(0) && !nk_tticked(1) && !nk_tenabled[0] && *nk_tconn() == (0x181 | NK_ARM) && !nk_tsent, "nukes: a guest sees the host's switches, greyed, and changes nothing");
	nk_toggle_hook(ml_fsetup, NK_ARM_ID);
	check(nk_want == NK_NUKE && *nk_tconn() == (0x181 | NK_ARM), "nukes: a guest's click does nothing");
	nk_everyone = 0;
	nk_tick();
	check(!nk_tshown(0) && !nk_tshown(1), "nukes: a guest in a room with a player without them does not see them");

	/* 5. a game alone: nobody to ask */
	ml_fsetup[0x1f24] = 2;
	nk_tick();
	check(nk_tshown(0) && nk_tenabled[1] && nk_tticked(1) && *nk_tconn() == (0x181 | NK_NUKE) && !nk_tsent, "nukes: a game alone: free to choose, nothing sent");
	ml_fsetup[0x1f24] = 0;

	/* 6. the presets: boxes 14 and 15 */
	check(nk_preset_now() == 1u << 15, "nukes: a preset takes the host's choice");
	/* the Reset button */
	unsigned was = nk_want;
	nk_want = NK_ARM | NK_NUKE, nk_reset_orig = nk_treset, nk_tresets = 0;
	nk_reset_hook(ml_fsetup);
	check(nk_tresets == 1 && !nk_want, "nukes: the Reset button: the game's options and both switches back to their defaults");
	nk_want = was;
	int d1 = nk_preset_apply(3u << 14, 1u << 14), w1 = nk_want == NK_ARM, d2 = nk_preset_apply(0, 0), w2 = nk_want == NK_ARM, d3 = nk_preset_apply(3u << 14, 1u << 14);
	check(d1 == 2 && w1 && !d2 && w2 && !d3, "nukes: a preset sets both; one saved before them leaves them alone");

	/* 7. the help box */
	static char lines[4][120];
	*(unsigned *)(ml_fns + NETSYS_FLAGS) = 0x17;
	nk_everyone = 0;
	int h1 = ml_help(NK_ARM_ID, lines, 4);
	nk_everyone = 1;
	int h2 = ml_help(NK_NUKE_ID, lines, 4), h3 = nk_help(PR_COMBO_ID, lines, 4);
	check(h1 == 3 && h2 == 2 && h3 == 0, "nukes: the help box explains each, and why they are off");

	/* 8. what the players say: ":o1" after the rules, with or without the maps */
	check(gs_oparse("27:2.4::r3:m3:o1") == 1 && gs_oparse("27:2.4::r3:o1") == 1 && gs_oparse("27:2.4::r3:m3:a2:o12") == 12 && gs_oparse("25:2.3::r3") == 0 &&
	          gs_oparse("25:2.3::r3:m3") == 0 && gs_oparse("27:2.4:o1") == 0 && gs_oparse("27:2.4::r3:o") == 0 && gs_oparse("27:2.4::r3:o1x") == 0 && gs_mparse("27:2.4::r3:m3:o1") == 3 &&
	          gs_mparse("27:2.4::r3:o1") == 0 && gs_rparse("27:2.4::r3:o1") == 3,
	      "nukes: a player's \":o1\" read, older IRoN's lines have none, and it disturbs neither rules nor maps");

	/* 9. a refused post: the seed and the boxes go out again */
	*(unsigned *)(ml_fconn + ML_CONN_SEED) = 0x1111, *(unsigned *)(ml_fconn + ML_CONN_SENT) = 0x1111;
	*(unsigned *)(ml_fconn + NK_CONN_BOXES_SENT) = *nk_tconn();
	nk_tsent = 0, ml_refused = ml_again = 0; /* (an earlier test had a post refused) */
	ml_resend(ml_fconn);
	int q0 = nk_tsent;
	ml_post_refused();
	ml_resend(ml_fconn);
	int q1 = nk_tsent, same = *(unsigned *)(ml_fconn + ML_CONN_SENT) == 0x1111 && *(unsigned *)(ml_fconn + NK_CONN_BOXES_SENT) == *nk_tconn();
	for (int k = 0; k < 20; k++)
		ml_post_refused(), ml_resend(ml_fconn);
	check(!q0 && q1 == 1 && same && nk_tsent == 5, "nukes: an update the lobby service refused: the seed and the check boxes sent again, five times at most");

	/* 10. the setupwin copy: a sixth row in both columns */
	static const char xml[] =
		"<ROOT>\r\n    <PLAYERSWIN>\r\n      <POSITIONING y=\"584\" inc_y=\"26\">\r\n      </POSITIONING>\r\n    </PLAYERSWIN>\r\n    <RULESWIN name=\"ruleswin\" height=\"725\">\r\n"
		"      <POSITIONING y=\"584\" inc_y=\"26\">\r\n        <CHECK name=\"check0\" show=\"0\"/>\r\n        <CHECK name=\"check4\" show=\"0\"/>\r\n      </POSITIONING>\r\n"
		"      <POSITIONING x=\"20\" y=\"584\" inc_y=\"26\">\r\n        <CHECK name=\"check5\" show=\"0\"/>\r\n        <CHECK name=\"check9\" show=\"0\"/>\r\n      </POSITIONING>\r\n"
		"    </RULESWIN>\r\n</ROOT>\r\n";
	int s_ml = ml_ok, s_pr = pr_on, s_on = nk_ready;
	DWORD on = 0;
	ml_ok = pr_on = 0, nk_ready = 1;
	char *o = ml_xml_make(xml, sizeof xml - 1, &on);
	int a = o ? uis_find(o, on, "<POSITIONING y=\"582\" inc_y=\"22\">") : -1, b = o ? uis_find(o, on, "<POSITIONING x=\"20\" y=\"582\" inc_y=\"22\">") : -1,
	    l = o ? uis_find(o, on, "ronfix_noarmageddon\" id=\"29702\"") : -1, m = o ? uis_find(o, on, "ronfix_nonukes\" id=\"29703\"") : -1,
	    e = o ? uis_find(o, on, "</RULESWIN>") : -1, w = o ? uis_find(o, on, "<RULESWIN ") : -1;
	check(nk_xml_ok && w >= 0 && a > w && b > a && l > b && m > l && e > m && uis_find(o, on, "<POSITIONING y=\"584\" inc_y=\"26\">") < w &&
	          on == sizeof xml - 1 + (DWORD)lstrlenA(nk_xml_ins) && uis_find(o, on, "name=\"check9\" show=\"0\"/>\r\n      </POSITIONING>") > b,
	      "nukes: the copy: the game's two columns closer together, ours under them, other windows untouched");
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	nk_ready = 0;
	o = ml_xml_make(xml, sizeof xml - 1, &on);
	check(!o && !nk_xml_ok, "nukes: switched off: nothing in the copy");

	ml_ok = s_ml, pr_on = s_pr, nk_ready = s_on, ml_help_safe = s_help;
	DeleteFileA(ini);
	nk_ini[0] = 0, nk_ready = nk_allowed = nk_everyone = nk_fresh = 0, nk_want = 0, nk_set_pp = s_pp, nk_setup_seen = 0;
	*(unsigned char **)(ml_fsetup + PR_CHECK_AT(NK_LIKE)) = 0;
	ml_send = s_send, lf_netsys_global = s_ns, td_frozen = s_frozen, nk_find = 0;
	cap_clear();
}
