/* Unit tests for lobbyline.c (lines in a match's message area) and the Steam pings lobbytag.c logs. Included by
 * thunk_test.c after lobbytag_tests.c. The game functions are fakes that record what they were called with and in
 * which order. */

static int ll_order[12], ll_n;
static void *ll_ref_ctor, *ll_ref_free;
static wchar_t ll_text[200];
static void *THISCALL ll_fake_ctor(void *ref, const wchar_t *text, int unused)
{
	(void)unused;
	if (ll_n < 12)
		ll_order[ll_n++] = 1;
	ll_ref_ctor = ref;
	int i = 0;
	for (; text[i] && i < 199; i++)
		ll_text[i] = text[i];
	ll_text[i] = 0;
	return ref;
}
static void THISCALL ll_fake_free(void *ref)
{
	if (ll_n < 12)
		ll_order[ll_n++] = 3;
	ll_ref_free = ref;
}
static void *ll_ms_win;
static const void *ll_ms_text, *ll_ms_arg;
static int ll_ms_a[8];
static void THISCALL ll_fake_msadd(void *win, const void *text, int a, int b, int c, const void *arg, int d, int e, int f, int g, int h)
{
	if (ll_n < 12)
		ll_order[ll_n++] = 4;
	ll_ms_win = win, ll_ms_text = text, ll_ms_arg = arg;
	ll_ms_a[0] = a, ll_ms_a[1] = b, ll_ms_a[2] = c, ll_ms_a[3] = d, ll_ms_a[4] = e, ll_ms_a[5] = f, ll_ms_a[6] = g, ll_ms_a[7] = h;
}
static int ll_weq(const wchar_t *a, const wchar_t *b)
{
	for (; *a && *a == *b; a++, b++)
		;
	return *a == *b;
}
static void ll_fill(unsigned char *b, int site, unsigned char reloc)
{
	volatile unsigned char *o = b;
	for (int i = 0; i < 16; i++)
		o[i] = (ls_sites[site].mask >> i & 1) ? ls_sites[site].want[i] : reloc;
}

static void test_lobbyline(void)
{
	static unsigned char s_ctor[16], s_free[16];
	static const char A[] = "AAAA1111AAAA1111", B[] = "BBBB2222BBBB2222";

	/* 1. only the functions this was written against */
	ll_fill(s_ctor, 0, 0x22), ll_fill(s_free, 1, 0);
	int ok = ls_site_ok(s_ctor, &ls_sites[0]) && ls_site_ok(s_free, &ls_sites[1]);
	ll_fill(s_ctor, 0, 0x77);
	int reloc = ls_site_ok(s_ctor, &ls_sites[0]);
	s_ctor[15] = 0x89, s_free[14] = 0x75;
	check(ok && reloc && !ls_site_ok(s_ctor, &ls_sites[0]) && !ls_site_ok(s_free, &ls_sites[1]) && !ls_site_ok(0, &ls_sites[0]),
	      "lines: the game's string functions must start with the expected bytes; relocated bytes are not compared");

	/* the lobby: Alpha (this PC) and Bravo with IRoN */
	td_get_members = td_fake_members, td_get_member_prop = td_fake_member_prop, td_get_owner = td_fake_owner;
	lf_game_lobby = 0, td_lobby = (void *)0x9000;
	td_nlob = 2, td_owner = A;
	td_lob[0].id = A, td_lob[0].val = "1", td_lob[0].ver = "16:0.16";
	td_lob[1].id = B, td_lob[1].val = "1", td_lob[1].ver = "16:0.16";
	zero(slots, sizeof slots);
	lf_strcpy(slots[0].a, A, 48), lf_strcpy(slots[1].a, B, 48);
	slots_valid = 1;
	zero(seen, sizeof seen);
	lt_peer(0, "Alpha", A), lt_peer(1, "Bravo", B);
	lf_strcpy(lt_self, A, sizeof lt_self);
	lt_enabled = 1;
	cap_clear();
	lt_tick(1, 1, 900000);

	/* 5. the Steam pings at the countdown (core v24): Bravo's link entry, matched by his PlayFab id */
	static struct sl_peer keep0; /* static and copied byte by byte: no stack probe or memcpy without the CRT */
	for (unsigned i = 0; i < sizeof keep0; i++)
		((volatile unsigned char *)&keep0)[i] = ((unsigned char *)&slp[0])[i];
	zero(&slp[0], sizeof slp[0]);
	slp[0].ptr = (unsigned char *)0x5000, slp[0].pong_at = 1, slp[0].srtt = 45, slp[0].id_len = 16;
	for (int i = 0; i < 16; i++)
		slp[0].id[i] = (unsigned char)B[i];
	cap_clear();
	lt_pings();
	int p1 = count_of("LOBBY tag: IRoN: Steam ping Bravo 45 ms") == 1;
	slp[0].srtt = 320;
	cap_clear();
	lt_pings();
	int p2 = count_of("LOBBY tag: IRoN: Steam ping Bravo 320 ms (slow)") == 1;
	slp[0].pong_at = 0;
	cap_clear();
	lt_pings();
	check(p1 && p2 && count_of("Steam ping") == 0, "lines: at the countdown the Steam ping to each IRoN player, marked slow from 300 ms; nothing before a pong");
	for (unsigned i = 0; i < sizeof keep0; i++)
		((volatile unsigned char *)&slp[0])[i] = ((unsigned char *)&keep0)[i];

	/* 6. in a match: the message window (core v24), with the chat handler's arguments, our string released */
	static unsigned char msw[0x610];
	static void *mswp;
	mswp = msw, ms_win_pp = (void *const *)(void *)&mswp;
	ms_add = ll_fake_msadd, ms_arg = (const void *)0x5555;
	ls_ctor = ll_fake_ctor, ls_free = ll_fake_free, ls_thread = GetCurrentThreadId();
	msw[0x604] = 1;
	ll_n = 0;
	ms_show("IRoN: waiting for Bravo (3 s)");
	int m1 = ll_n == 3 && ll_order[0] == 1 && ll_order[1] == 4 && ll_order[2] == 3 && ll_ms_win == msw && ll_ms_text == ll_ref_ctor &&
	         ll_ref_free == ll_ref_ctor && ll_ms_arg == (const void *)0x5555 && ll_ms_a[0] == -1 && ll_ms_a[1] == -1 && ll_ms_a[2] == 0 &&
	         ll_ms_a[3] == -1 && ll_ms_a[4] == -8 && ll_ms_a[5] == -3 && ll_ms_a[6] == 0 && ll_ms_a[7] == -8 &&
	         ll_weq(ll_text, L"IRoN: waiting for Bravo (3 s)");
	msw[0x604] = 0;
	ll_n = 0;
	ms_show("IRoN: waiting for Bravo (3 s)");
	int m2 = ll_n == 0;
	msw[0x604] = 1, mswp = 0;
	ms_show("IRoN: waiting for Bravo (3 s)");
	int m3 = ll_n == 0;
	mswp = msw, ls_thread = GetCurrentThreadId() + 1;
	ms_show("IRoN: waiting for Bravo (3 s)");
	check(m1 && m2 && m3 && ll_n == 0,
	      "lines: in a match a line goes to the message window with the chat handler's arguments; not when it is inactive, absent, or off the game's thread");
	ms_add = 0, ms_arg = 0, ms_win_pp = 0;

	ls_ctor = 0, ls_free = 0, ls_thread = 0, lt_self[0] = 0;
	for (int i = 0; i < 4; i++)
		td_lob[i].ver = 0;
	zero(seen, sizeof seen);
	zero(ltm, sizeof ltm);
}
