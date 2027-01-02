/* Unit tests for lobbyrow.c (the IRoN tag behind the names in the lobby's rows, the ping at their right edge, and the help box). Included by
 * thunk_test.c after lobbyline_tests.c. A fake setup window with 8 player dropdowns, each with an entry of value 0 whose
 * text is a game string, and fakes of the game's functions that really copy texts, so what a row shows can be read. */

#define LW_STRS 64
static WCHAR lw_pool[LW_STRS][LR_TEXT]; /* texts the fake strings point to */
static int lw_npool, lw_live, lw_assigns;
static void lw_set(void *ref, const WCHAR *text)
{
	unsigned char *r = ref;
	WCHAR *p = lw_pool[lw_npool++ % LW_STRS];
	lr_wcpy(p, text, LR_TEXT);
	*(WCHAR **)r = p, *(unsigned short *)(r + 6) = 0, *(unsigned short *)(r + 8) = (unsigned short)lr_wlen(p), r[10] = 1;
}
static void *THISCALL lw_ctor(void *ref, const wchar_t *text, int unused)
{
	(void)unused;
	lw_set(ref, text), lw_live++;
	return ref;
}
static void THISCALL lw_free(void *ref) { (void)ref, lw_live--; }
static void *THISCALL lw_assign(void *dst, void *src)
{
	WCHAR t[LR_TEXT];
	lw_assigns++;
	lr_read(src, t, LR_TEXT);
	lw_set(dst, t);
	return dst;
}

static unsigned char lw_setup[0x2c00], lw_combo[8][0x600], lw_ent[8][2][0x40], *lw_arr[8][2], lw_peer[3][0xb0];
static unsigned short lw_h[3][20], lw_hs[3][20];
static void lw_window(void)
{
	zero(lw_setup, sizeof lw_setup);
	for (int i = 0; i < 8; i++) {
		zero(lw_combo[i], sizeof lw_combo[i]);
		*(unsigned char **)(lw_setup + LR_COMBOS + 4 * i) = lw_combo[i];
		for (int k = 0; k < 2; k++) {
			zero(lw_ent[i][k], 0x40);
			*(int *)(lw_ent[i][k] + 0x18) = k ? 4 : 0; /* the human player; open */
			lw_arr[i][k] = lw_ent[i][k];
		}
		*(int *)(lw_combo[i] + 0x274) = 2;
		*(unsigned char ***)(lw_combo[i] + 0x280) = lw_arr[i];
	}
}
static int lw_row_is(int i, const WCHAR *text)
{
	WCHAR t[LR_TEXT];
	return lr_read(lw_ent[i][0] + 0x24, t, LR_TEXT) && lr_weq(t, text);
}
/* the game writes that row's name, through the same thunk and frame layout as the patched CALL: [ebp-0x14] = the player,
 * [ebp-0x10] = the address of the row's dropdown pointer, ecx = the entry's text, the game's text on the stack */
__attribute__((naked)) static void *__cdecl lw_call(void *dst, const void *src, const void *peer, const void *rowp)
{
	__asm__ volatile("pushl %ebp\n\t"
	                 "movl %esp, %ebp\n\t"
	                 "subl $0x20, %esp\n\t"
	                 "movl 16(%ebp), %eax\n\t"
	                 "movl %eax, -0x14(%ebp)\n\t"
	                 "movl 20(%ebp), %eax\n\t"
	                 "movl %eax, -0x10(%ebp)\n\t"
	                 "pushl %ebx\n\t"
	                 "movl %esp, %ebx\n\t"
	                 "movl 8(%ebp), %ecx\n\t"
	                 "pushl 12(%ebp)\n\t"
	                 "calll *lw_thunk\n\t"
	                 "subl %esp, %ebx\n\t" /* 0: the callee removed its one argument */
	                 "addl %ebx, lw_unbalanced\n\t"
	                 "addl %ebx, %esp\n\t"
	                 "popl %ebx\n\t"
	                 "movl %ebp, %esp\n\t"
	                 "popl %ebp\n\t"
	                 "ret\n");
}
__attribute__((used)) static void *lw_thunk __asm__("lw_thunk") = (void *)lr_assign_thunk;
__attribute__((used)) static int lw_unbalanced __asm__("lw_unbalanced");
static void lw_sync(int row, int peer, const WCHAR *text)
{
	unsigned char src[LS_REF_SIZE];
	zero(src, sizeof src);
	lw_set(src, text);
	lw_call(lw_ent[row][0] + 0x24, src, peer < 0 ? 0 : lw_peer[peer], lw_setup + LR_COMBOS + 4 * row);
}

/* the help box: a list of lines; the game's own help fills it when the control changes */
static int lw_clears, lw_layouts, lw_helps, lw_last_control = -1, lw_box_off;
static unsigned char lw_line[8][0x40], *lw_lines[8];
static int THISCALL lw_append(void *list, const void *line, const void *aux, int a, int b, int c)
{
	int *n = (int *)((char *)list + 4);
	WCHAR t[LR_TEXT];
	if (*n < 8 && aux == lr_empty && !a && b == 1 && !c) {
		lr_read(line, t, LR_TEXT);
		lw_set(lw_line[*n], t);
		++*n;
	}
	return 0;
}
static void THISCALL lw_clear(void *list) { *(int *)((char *)list + 4) = 0, lw_clears++; }
static int THISCALL lw_layout(void *box, const void *rect, int a, int b)
{
	lw_layouts += box == (void *)(lw_setup + LR_HELPBOX) && *(const int *)rect == 0x00640032 && !a && b == 1000;
	return 0;
}
static int lw_boxhelps;
static void THISCALL lw_boxhelp(void *setup, unsigned box) { (void)setup, (void)box, lw_boxhelps++; }
static void THISCALL lw_help(void *setup, unsigned control, int a, int b)
{
	unsigned char *list = lw_setup + LR_HELPBOX + 0x284;
	lw_helps += setup == (void *)lw_setup && a == 7 && b == 8;
	if ((int)control == lw_last_control)
		return; /* the box stands as it is */
	lw_last_control = (int)control;
	*(int *)(list + 4) = 0;
	if (lw_box_off)
		return;
	lw_set(lw_line[0], L"{PLAYER}: what the column is for");
	*(int *)(list + 4) = 1;
	*(int *)(lw_setup + LR_HELPBOX + 0x308) = 0x00640032;
}
static int lw_help_is(int i, const WCHAR *text)
{
	WCHAR t[LR_TEXT];
	return *(int *)(lw_setup + LR_HELPBOX + 0x288) > i && lr_read(lw_line[i], t, LR_TEXT) && lr_weq(t, text);
}
static int lw_help_n(void) { return *(int *)(lw_setup + LR_HELPBOX + 0x288); }
/* showing the box for IRoN's own controls: the game's reset, the rect to the screen, the render object's rect */
static int lw_resets, lw_off;
static void __attribute__((fastcall)) lw_fake_reset(void *box)
{
	lw_resets++;
	*(int *)((char *)box + 0x284 + 4) = 0;
}
static void THISCALL lw_fake_screen(void *ctl, void *rect) { (void)ctl, (void)rect; }
static void THISCALL lw_fake_rect(void *render, void *rect)
{
	short *r = rect;
	(void)render;
	r[0] = 220, r[1] = 100, r[2] = 300, r[3] = 121;
}

/* the window's drawing of a closed dropdown: the call at 0x5C54D1 through the same thunk, ecx = the text context, ebx = the
 * dropdown, three arguments the callee removes; a font whose characters are 7 wide */
struct lw_drawn { WCHAR text[LR_TEXT]; short at[4]; int len; DWORD color; };
static struct lw_drawn lw_dr[4];
static int lw_ndr;
static int THISCALL lw_fake_text(void *ctx, const void *ref, const short *rect, int len)
{
	struct lw_drawn *d = &lw_dr[lw_ndr++ & 3];
	lr_read(ref, d->text, LR_TEXT);
	for (int i = 0; i < 4; i++)
		d->at[i] = rect[i];
	d->len = len, d->color = *(DWORD *)((unsigned char *)ctx + LR_CTX_COLOR);
	return 77;
}
static int THISCALL lw_fake_width(void *ctx, const void *ref)
{
	WCHAR t[LR_TEXT];
	(void)ctx;
	return lr_read(ref, t, LR_TEXT) ? 7 * lr_wlen(t) : 0;
}
__attribute__((used)) static void *lw_draw_target __asm__("lw_draw_target") = (void *)lr_draw_thunk;
__attribute__((naked)) static int __cdecl lw_draw_call(void *ctx, const void *ref, const short *rect, int len, void *combo)
{
	__asm__ volatile("pushl %ebp\n\t"
	                 "movl %esp, %ebp\n\t"
	                 "pushl %ebx\n\t"
	                 "pushl %esi\n\t"
	                 "movl %esp, %esi\n\t"
	                 "movl 24(%ebp), %ebx\n\t"
	                 "movl 8(%ebp), %ecx\n\t"
	                 "pushl 20(%ebp)\n\t"
	                 "pushl 16(%ebp)\n\t"
	                 "pushl 12(%ebp)\n\t"
	                 "calll *lw_draw_target\n\t"
	                 "subl %esp, %esi\n\t"
	                 "addl %esi, lw_unbalanced\n\t"
	                 "addl %esi, %esp\n\t"
	                 "cmpl 24(%ebp), %ebx\n\t"
	                 "je 1f\n\t"
	                 "incl lw_unbalanced\n\t"
	                 "1:\n\t"
	                 "popl %esi\n\t"
	                 "popl %ebx\n\t"
	                 "popl %ebp\n\t"
	                 "ret\n");
}
static int lw_draw(int row, short right)
{
	static unsigned char ctx[0x120];
	short rect[4] = {10, right, 40, 60};
	*(DWORD *)(ctx + LR_CTX_COLOR) = 0xFF000000, *(DWORD *)(ctx + LR_CTX_COLOR + 4) = 0x1234, *(DWORD *)(ctx + LR_CTX_COLOR + 8) = 9;
	lw_ndr = 0;
	int ret = lw_draw_call(ctx, lw_ent[row][0] + 0x24, rect, 5, lw_combo[row]);
	return ret == 77 && *(DWORD *)(ctx + LR_CTX_COLOR) == 0xFF000000 && *(DWORD *)(ctx + LR_CTX_COLOR + 4) == 0x1234 &&
	       *(DWORD *)(ctx + LR_CTX_COLOR + 8) == 9 && rect[0] == 10 && rect[1] == right && lw_dr[0].len == 5 && lw_dr[0].color == 0xFF000000;
}
/* lobbylink.c: what the new menus are told about the connection to the player in a place */
static int lw_link(int place, int ret, int ms, int lost, int quiet)
{
	int a = 9, b = 9, c = 9, r = ronfix_link(place, &a, &b, &c);
	return r == ret && a == ms && b == lost && c == quiet;
}
static void lw_link_tests(const char *b)
{
	struct lt_member *m = 0;
	for (int i = 0; i < LT_MEMBERS && !m; i++)
		if (!ltm[i].id[0] || !lstrcmpA(ltm[i].id, b))
			m = &ltm[i];
	char had = m->id[0];
	int state = m->state, here = m->here, posted = m->posted;
	DWORD next = sl_next;
	lf_strcpy(m->id, b, sizeof m->id);
	m->here = 1, m->state = LT_UNKNOWN, m->posted = 0;
	slp[0].ready = 1, slp[0].srtt = 67, slp[0].pong_at = 1, slp[0].seq = 0, slp[0].answered = 0, slp[0].heard_at = 0;
	check(lw_link(0, 0, -1, -1, 0), "link: a player whose game has not posted his slot is still joining");
	m->posted = 1;
	check(lw_link(0, 1, 67, -1, 0), "link: then his delay; no ping counted yet");
	slp[0].seq = 1;
	int one = lw_link(0, 1, 67, -1, 0);
	slp[0].seq = 5, slp[0].answered = 0x1E; /* four answered, the newest under way */
	int all = lw_link(0, 1, 67, 0, 0);
	slp[0].answered = 0x12;
	int two = lw_link(0, 1, 67, 2, 0);
	slp[0].seq = 100, slp[0].answered = ~0u << 1;
	int many = lw_link(0, 1, 67, 0, 0);
	slp[0].answered = 0;
	int none = lw_link(0, 1, 67, 31, 0);
	check(one && all && two && many && none, "link: lost pings of the last 31, the newest one not counted");
	slp[0].answered = ~0u, slp[0].heard_at = 50000, sl_next = 50100 + 5999;
	int q5 = lw_link(0, 1, 67, 0, 5);
	sl_next = 50100 + 11000;
	int q11 = lw_link(0, 1, 67, 0, 11);
	sl_next = 50000;
	check(q5 && q11 && lw_link(0, 1, 67, 0, 0), "link: seconds since the last sign of life, up to this PC's own last look");
	slp[0].pong_at = 0;
	int no_pong = lw_link(0, 1, -1, 0, 0);
	slp[0].pong_at = 1, slp[0].srtt = 0;
	int quick = lw_link(0, 1, 1, 0, 0);
	slp[0].ready = 0;
	int not_ready = lw_link(0, 1, -1, -1, 0);
	slp[0].ready = 1, sl_broken = 1;
	int broken = lw_link(0, 1, -1, -1, 0);
	sl_broken = 0;
	check(no_pong && quick && not_ready && broken, "link: nothing claimed without an answer, a link or Steam");
	ls_thread = GetCurrentThreadId() + 1;
	int thr = lw_link(0, 1, -1, -1, 0);
	ls_thread = GetCurrentThreadId();
	int z = 0;
	check(thr && lw_link(-1, 1, -1, -1, 0) && lw_link(8, 1, -1, -1, 0) && lw_link(5, 1, -1, -1, 0) && ronfix_link(0, 0, &z, &z) == 1,
	      "link: off the game's thread, a wrong place, an empty place, no room for the answer: not known");
	m->state = state, m->here = here, m->posted = posted, sl_next = next;
	if (!had)
		m->id[0] = 0;
	slp[0].srtt = 260, slp[0].pong_at = 1;
}
/* rows: 0 = Bravo, who has a Steam link here, 1 = this PC, 2 = Charlie without one */
static void lw_ping_tests(const char *b)
{
	int save = lr_mark;
	lr_mark = 1;
	lt_slp_keep(0);
	lt_slp_set(0, b, 1, 23, 0);
	slp[0].pong_at = 1, slp[0].srtt = 67, sl_enabled = 1, sl_broken = 0;
	lw_sync(0, 1, L"Bravo"), lw_sync(1, 0, L"Alpha"), lw_sync(2, 2, L"Charlie");
	int inl = lw_row_is(0, L"Bravo \xe001  \xe004 65 ms");
	lr_mark = 0;
	lr_tick(1);
	int inl2 = lw_row_is(0, L"Bravo [IRoN 2.1]  (65 ms)");
	check(inl && inl2, "rows: without a place at the right edge the ping follows the name and the mark");
	lr_mark = 1, lr_text = lw_fake_text, lr_width = lw_fake_width;
	lr_tick(1);
	int name = lw_row_is(0, L"Bravo \xe001");
	int d0 = lw_draw(0, 300) && lw_ndr == 2 && lr_weq(lw_dr[0].text, L"Bravo \xe001") && lr_weq(lw_dr[1].text, L"\xe004 65 ms") && lw_dr[1].len == 7 &&
	         lw_dr[1].at[1] == 294 && lw_dr[1].at[0] == 294 - 49 && lw_dr[1].at[2] == 40 && lw_dr[1].at[3] == 60 && lw_dr[1].color == 0xFF008000;
	check(name && d0 && !lw_unbalanced, "rows: the ping drawn at the right edge of the name's box, on its line, in green; the text's colour, the stack and the registers put back");
	slp[0].srtt = 150;
	lr_tick(1);
	int d1 = lw_draw(0, 300) && lw_ndr == 2 && lr_weq(lw_dr[1].text, L"\xe003 150 ms") && lw_dr[1].color == 0xFF0064B4;
	slp[0].srtt = 260;
	lr_tick(1);
	int before = lw_assigns;
	lr_tick(1);
	int d2 = lw_draw(0, 300) && lw_ndr == 2 && lr_weq(lw_dr[1].text, L"\xe002 260 ms") && lw_dr[1].color == 0xFF0000C0 && lw_assigns == before;
	check(d1 && d2, "rows: 100 ms and more in amber, 200 and more in red; a new ping does not write the row again");
	lw_link_tests(b);
	int fit = lw_draw(0, 10 + 49 + 12 + 56 + 6) && lw_ndr == 2, tight = lw_draw(0, 10 + 49 + 12 + 56 + 5) && lw_ndr == 1;
	check(fit && tight, "rows: no ping where it would touch the name");
	int me = lw_draw(1, 300) && lw_ndr == 1, no = lw_draw(2, 300) && lw_ndr == 1, other = lw_draw(5, 300) && lw_ndr == 1;
	*(int *)(lw_combo[0] + 0x568) = 4; /* the row now shows "open" */
	int open = lw_draw(0, 300) && lw_ndr == 1;
	*(int *)(lw_combo[0] + 0x568) = 0;
	static unsigned char elsewhere[0x40];
	lw_arr[0][0] = elsewhere;
	*(int *)(elsewhere + 0x18) = 0; /* filled anew by the game */
	int gone = lw_draw(0, 300) && lw_ndr == 1;
	lw_arr[0][0] = lw_ent[0][0];
	ls_thread = GetCurrentThreadId() + 1;
	int thr = lw_draw(0, 300) && lw_ndr == 1;
	ls_thread = GetCurrentThreadId();
	check(me && no && other && open && gone && thr && !lw_unbalanced,
	      "rows: no ping in this PC's own row, a row without one, an open slot, a row filled anew or off the game's thread");
	lr_text = 0, lr_width = 0, lr_mark = save;
	lt_slp_keep(1);
	sl_enabled = 0;
	lw_sync(0, 1, L"Bravo"), lw_sync(1, 0, L"Alpha"), lw_sync(2, 2, L"Charlie");
}

static void test_lobbyrow(void)
{
	static const char A[] = "AAAA1111AAAA1111", B[] = "BBBB2222BBBB2222", C[] = "CCCC3333CCCC3333";
	static void *win;
	unsigned char *save_base = exe_base;
	win = 0;
	exe_base = (unsigned char *)&win - RVA_SETUPWIN_PTR;
	lw_window();
	for (int i = 0; i < 3; i++)
		zero(lw_peer[i], sizeof lw_peer[i]);
	mk_wstr(lw_peer[0] + PEER_ID, L"AAAA1111AAAA1111", lw_h[0]), *(unsigned *)(lw_peer[0] + PEER_FLAGS) = 4;
	mk_wstr(lw_peer[1] + PEER_ID, L"BBBB2222BBBB2222", lw_h[1]), mk_wstr(lw_peer[1] + 0x5c, L"76561198000000002", lw_hs[1]);
	mk_wstr(lw_peer[2] + PEER_ID, L"CCCC3333CCCC3333", lw_h[2]), mk_wstr(lw_peer[2] + 0x5c, L"76561198000000003", lw_hs[2]);
	zero(seen, sizeof seen);
	for (int i = 0; i < 3; i++)
		seen[i].ptr = lw_peer[i];
	lf_strcpy(seen[0].id, A, 40), lf_strcpy(seen[1].id, B, 40), lf_strcpy(seen[2].id, C, 40);
	zero(ltm, sizeof ltm);
	zero(lr_rows, sizeof lr_rows);
	lf_strcpy(ltm[0].id, A, 40), ltm[0].here = 1, ltm[0].state = LT_UNKNOWN;
	lf_strcpy(ltm[1].id, B, 40), ltm[1].here = 1, ltm[1].state = 22, lf_strcpy(ltm[1].vname, "2.0", 16);
	lf_strcpy(ltm[2].id, C, 40), ltm[2].here = 1, ltm[2].state = LT_UNKNOWN;
	lt_self[0] = 0, lt_enabled = 1, lr_names = 1;
	lt_set_release(24, "2.2");
	lr_assign_orig = (void *)lw_assign, ls_ctor = lw_ctor, ls_free = lw_free, ls_thread = GetCurrentThreadId();
	lw_live = lw_assigns = lw_unbalanced = 0;

	/* 1. the game writes the names: the tag behind the name of who has IRoN, also before the window pointer is set */
	lw_sync(0, 1, L"\xe000 Bravo (Host)");
	lw_sync(1, 0, L"Alpha");
	lw_sync(2, 2, L"Charlie");
	check(lw_row_is(0, L"\xe000 Bravo (Host) [IRoN 2.0]") && lw_row_is(1, L"Alpha [IRoN 2.2]") && lw_row_is(2, L"Charlie") && !lw_live && !lw_unbalanced,
	      "rows: [IRoN <version>] behind the game's own text for who has IRoN, this PC included, already in the window's first pass; "
	      "nobody else changed; our strings released, the stack as the game left it");
	lr_mark = 1; /* the fonts have IRoN's mark (fontmark.c): the mark and a space instead of the text */
	lw_sync(1, 0, L"Alpha");
	lw_sync(0, 1, L"\xe000 Bravo (Host)");
	int marked = lw_row_is(1, L"Alpha \xe001") && lw_row_is(0, L"\xe000 Bravo (Host) \xe001") && lw_row_is(2, L"Charlie");
	lr_mark = 0;
	lw_sync(1, 0, L"Alpha");
	lw_sync(0, 1, L"\xe000 Bravo (Host)");
	check(marked && lw_row_is(1, L"Alpha [IRoN 2.2]") && !lw_unbalanced, "rows: with the mark in the fonts, the mark behind the name instead of the text");

	/* 2. the lobby tick: what becomes known later is added to the game's text; nothing is written twice */
	win = lw_setup;
	int before = lw_assigns;
	lr_tick(1);
	int quiet = lw_assigns == before;
	ltm[2].state = 24, lf_strcpy(ltm[2].vname, "2.2", 16);
	lr_tick(1);
	int later = lw_row_is(2, L"Charlie [IRoN 2.2]");
	before = lw_assigns;
	lr_tick(1);
	check(quiet && later && lw_assigns == before && !lw_live, "rows: a version that becomes known later is added within a tick, once");
	ltm[2].state = LT_OLD, ltm[2].vname[0] = 0;
	lr_tick(1);
	int old = lw_row_is(2, L"Charlie [RoN-Fix]");
	ltm[2].state = 30;
	lr_tick(1);
	int unnamed = lw_row_is(2, L"Charlie [IRoN]");
	ltm[2].state = LT_NONE;
	lr_tick(1);
	check(old && unnamed && lw_row_is(2, L"Charlie"), "rows: RoN-Fix 0.11 to 0.15 and an unnamed release have their own tag; without IRoN the game's text is back");

	/* 3. a name that looks like a tag is the player's own text: never stripped, never doubled */
	lw_sync(2, 2, L"Charlie [IRoN 9.9]");
	lr_tick(1);
	int fake = lw_row_is(2, L"Charlie [IRoN 9.9]");
	ltm[2].state = 24, lf_strcpy(ltm[2].vname, "2.2", 16);
	lr_tick(1);
	check(fake && lw_row_is(2, L"Charlie [IRoN 9.9] [IRoN 2.2]"), "rows: a player's own name is kept whole, whatever it says");

	/* 4. left alone: text the game wrote another way, a row that shows somebody else, another window, a closed one */
	WCHAR other[] = L"Open";
	lw_set(lw_ent[2][0] + 0x24, other);
	ltm[2].state = 22, lf_strcpy(ltm[2].vname, "2.0", 16);
	lr_tick(1);
	int kept = lw_row_is(2, L"Open") && !lr_row_at(lw_setup + LR_COMBOS + 8)->dst;
	static unsigned char elsewhere[0x40];
	lw_arr[0][0] = elsewhere; /* the dropdown was filled anew */
	*(int *)(elsewhere + 0x18) = 0;
	ltm[1].state = 23, lf_strcpy(ltm[1].vname, "2.1", 16);
	lr_tick(1);
	int refilled = !lr_row_at(lw_setup + LR_COMBOS)->dst && lw_row_is(0, L"\xe000 Bravo (Host) [IRoN 2.0]");
	lw_arr[0][0] = lw_ent[0][0];
	lr_tick(0);
	int closed = 1;
	for (int i = 0; i < 8; i++)
		closed &= !lr_rows[i].dst;
	check(kept && refilled && closed, "rows: only an entry that still holds exactly what was written last is touched; a closed lobby forgets its rows");

	/* 5. no player, no id, a very long name, NameTags=0, Tags=0, another thread */
	lw_sync(3, -1, L"Nobody");
	int nobody = lw_row_is(3, L"Nobody");
	WCHAR longn[LR_TEXT];
	for (int i = 0; i < LR_TEXT - 1; i++)
		longn[i] = L'x';
	longn[LR_TEXT - 1] = 0;
	lw_sync(4, 1, longn);
	int lng = lw_row_is(4, longn);
	lr_names = 0;
	lw_sync(4, 1, L"Bravo");
	int off1 = lw_row_is(4, L"Bravo");
	lr_names = 1, lt_enabled = 0;
	lw_sync(4, 1, L"Bravo");
	int off2 = lw_row_is(4, L"Bravo");
	lt_enabled = 1, ls_thread = GetCurrentThreadId() + 1;
	lw_sync(4, 1, L"Bravo");
	int thr = lw_row_is(4, L"Bravo");
	ls_thread = GetCurrentThreadId();
	check(nobody && lng && off1 && off2 && thr && !lw_unbalanced, "rows: the game's own text for an empty row, a name with no room for the tag, NameTags=0, Tags=0, or off the game's thread");

	/* 5b. the ping at the row's right edge */
	win = lw_setup;
	ltm[2].state = LT_NONE;
	lw_ping_tests(B);

	/* 6. the help box: what is known about the player, in place of the column's own help */
	for (int i = 0; i < 8; i++)
		lw_lines[i] = lw_line[i];
	*(unsigned char ***)(lw_setup + LR_HELPBOX + 0x284 + 0x10) = lw_lines;
	lr_help_orig = lw_help, lr_append = lw_append, lr_clear = lw_clear, lr_layout = lw_layout, lr_empty = (const void *)0x4321;
	lr_help_first[0] = 0;
	lw_sync(0, 1, L"Bravo"), lw_sync(1, 0, L"Alpha"), lw_sync(2, 2, L"Charlie");
	ltm[2].state = LT_NONE;
	lt_slp_keep(0);
	lt_slp_set(0, B, 1, 23, 0);
	slp[0].pong_at = 1, slp[0].srtt = 67, sl_enabled = 1, sl_broken = 0;
	si_enabled = 1, si_state = 1;
	zero(si_p, sizeof si_p);
	si_p[0].sid = 76561198000000002ull, si_p[0].told = 1, si_p[0].level = 4, si_p[0].have = 1, si_p[0].played = 3239, si_p[0].won = 1614;
	si_p[1].sid = 76561198000000003ull, si_p[1].told = 1, si_p[1].level = 0, si_p[1].have = 0;
	lr_help_hook(lw_setup, 0, 7, 8);
	int h1 = lw_help_n() == 3 && lw_help_is(0, L"Has IRoN 2.1") && lw_help_is(1, L"Steam ping: 67 ms") && lw_help_is(2, L"Steam level 4, 3239 multiplayer games, 1614 won") &&
	         lw_clears == 1 && lw_layouts == 1;
	slp[0].srtt = 320;
	lr_help_hook(lw_setup, 0, 7, 8);
	int h2 = lw_clears == 1 && lw_layouts == 1; /* the mouse still there: left as it is */
	lr_help_hook(lw_setup, 2, 7, 8);
	int h3 = lw_help_n() == 2 && lw_help_is(0, L"Plays without IRoN") && lw_help_is(1, L"Steam level 0 (or hidden), game counts hidden");
	lr_help_hook(lw_setup, 0, 7, 8);
	int h4 = lw_help_n() == 3 && lw_help_is(1, L"Steam ping: 320 ms (slow)");
	check(h1 && h2 && h3 && h4 && lw_helps == 4 && !lw_live,
	      "help box: with the mouse on a player: his IRoN, Steam ping, Steam level and games, filled once per visit, the game's own function called every time");
	gs_rules_ready = 1, gs_decided = GS_M_RULES;
	lr_help_hook(lw_setup, 1, 7, 8);
	int me1 = lw_help_n() == 2 && lw_help_is(0, L"You have IRoN 2.2") && lw_help_is(1, L"Gameplay fixes: on (every player has them)");
	gs_decided = GS_M_ORIG;
	lr_help_hook(lw_setup, 0, 7, 8);
	lr_help_hook(lw_setup, 1, 7, 8);
	int me2 = lw_help_is(1, L"Gameplay fixes: off (not every player has them)");
	gs_decided = -1;
	lr_help_hook(lw_setup, 0, 7, 8);
	lr_help_hook(lw_setup, 1, 7, 8);
	check(me1 && me2 && lw_help_n() == 1 && lw_help_is(0, L"You have IRoN 2.2"),
	      "help box: this PC's own row says its IRoN and whether the gameplay fixes are on here (nothing while that is not decided)");

	/* 7. the game's own help stays: other controls, an open slot, nothing known, the box not shown */
	int cl = lw_clears;
	lr_help_hook(lw_setup, 9, 7, 8);
	int o1 = lw_help_n() == 1;
	*(int *)(lw_combo[2] + 0x568) = 4; /* the row now shows "open" */
	lr_help_hook(lw_setup, 2, 7, 8);
	int o2 = lw_help_n() == 1;
	*(int *)(lw_combo[2] + 0x568) = 0;
	lr_help_hook(lw_setup, 5, 7, 8);
	int o3 = lw_help_n() == 1;
	ltm[2].state = LT_UNKNOWN, si_p[1].told = 0;
	lr_help_hook(lw_setup, 2, 7, 8);
	int o4 = lw_help_n() == 1;
	lw_box_off = 1;
	lr_help_hook(lw_setup, 0, 7, 8);
	check(o1 && o2 && o3 && o4 && lw_help_n() == 0 && lw_clears == cl, "help box: the game's own for other controls, a slot without a human, a player nothing is known about; nothing when it is not shown");

	/* 8. IRoN's own controls (the Map Pool's dropdown): never the game's help code; IRoN's text when the box is shown */
	lw_box_off = 0;
	int helps = lw_helps;
	lr_help_hook(lw_setup, 2, 7, 8); /* the game's box for another control first */
	*(DWORD *)(lw_setup + LR_HELPBOX + 8) = 1;
	lr_help_hook(lw_setup, 0x7401, 7, 8);
	int p1 = lw_helps == helps + 1 && lw_help_n() == 2 && lw_help_is(0, L"Random from Set: tick the maps this match may be played on.");
	lr_help_hook(lw_setup, 0x7401, 7, 8);
	lr_help_hook(lw_setup, 0x7402, 7, 8);
	lr_help_hook(lw_setup, 0x74ff, 7, 8);
	check(p1 && lw_helps == helps + 1 && lw_help_n() == 2, "help box: the Pool's id never reaches the game's help code (it read past the game's tables); IRoN's text instead");
	*(int *)(lw_setup + LR_HELPBOX + 0x284 + 4) = 0, *(DWORD *)(lw_setup + LR_HELPBOX + 8) = 0; /* the box not shown */
	lr_help_first[0] = 0;
	lr_help_hook(lw_setup, 0x7401, 7, 8);
	check(lw_helps == helps + 1 && lw_help_n() == 0, "help box: the Pool with the box not shown and no way to show it: nothing, and still not the game's code");

	/* 9. the box shown for IRoN's own control, as the game shows its own */
	static unsigned char wctl[0x200], wrender[0x40];
	static void *wrvt[64];
	wrvt[0xcc / 4] = (void *)lw_fake_rect, *(void ***)wrender = wrvt;
	*(unsigned char **)(wctl + 0x184) = wrender, *(DWORD *)(wctl + 8) = 5;
	ml_pool = wctl;
	lr_reset = lw_fake_reset, lr_screen = lw_fake_screen, lr_help_off = &lw_off, lw_off = 0, lw_resets = 0;
	int lay = lw_layouts;
	lr_help_hook(lw_setup, 0x7401, 7, 8);
	check(lw_resets == 1 && lw_layouts == lay + 1 && *(int *)(lw_setup + LR_HELPBOX + 0x308) == 0x00640032 && lw_help_n() == 2 &&
	          lw_help_is(0, L"Random from Set: tick the maps this match may be played on.") && lw_helps == helps + 1,
	      "help box: shown for the Pool as the game shows its own: reset, the row's rect 170 to the left, IRoN's lines");
	*(DWORD *)(lw_setup + LR_HELPBOX + 8) = 1; /* the game's layout shows it */
	lr_help_hook(lw_setup, 0x7401, 7, 8);
	check(lw_resets == 1, "help box: once for the control, not at every call");
	lr_help_hook(lw_setup, 0x7402, 7, 8);
	check(lw_resets == 1 && lw_help_n() == 2, "help box: a control not on screen: no box of its own");
	*(DWORD *)(lw_setup + LR_HELPBOX + 8) = 0, *(int *)(lw_setup + LR_HELPBOX + 0x284 + 4) = 0, lw_off = 1;
	lr_help_hook(lw_setup, 0x7401, 7, 8);
	check(lw_resets == 1 && lw_help_n() == 0, "help box: not while the game's hover help is off");
	/* 10. IRoN's check boxes: the game asks another function, with the box's number */
	lw_off = 0, lr_help_ctl = 0, lw_boxhelps = 0;
	int s_nk = nk_ready;
	nk_box[0] = nk_box[1] = wctl, lr_boxhelp_orig = lw_boxhelp, nk_ready = 1;
	lr_boxhelp_hook(lw_setup, 0x7407);
	check(!lw_boxhelps && lw_resets == 2 && *(int *)(lw_setup + LR_HELPBOX + 0x308) == 0x006400dc && lw_help_n() >= 2 &&
	          lw_help_is(0, L"IRoN: nobody can build Nuclear Missiles or ICBMs, computer players neither."),
	      "help box: the mouse on IRoN's own check box: its text beside it, never the game's function (it crashed there)");
	lr_boxhelp_hook(lw_setup, 0x74ff);
	int far_one = lw_boxhelps;
	lr_boxhelp_hook(lw_setup, 3), lr_boxhelp_hook(lw_setup, 0xfffffffeu);
	check(!far_one && lw_boxhelps == 2, "help box: the game's own check boxes: its own function");
	nk_box[0] = nk_box[1] = 0, lr_boxhelp_orig = 0, nk_ready = s_nk;
	ml_pool = 0, lr_reset = 0, lr_screen = 0, lr_help_off = 0, lr_help_ctl = 0, lw_off = 0;

	lw_box_off = 0, lw_last_control = -1;
	lt_slp_keep(1);
	zero(si_p, sizeof si_p);
	si_state = 0, gs_rules_ready = 0, gs_decided = -1;
	lr_assign_orig = 0, lr_help_orig = 0, lr_append = 0, lr_clear = 0, lr_layout = 0, lr_empty = 0;
	ls_ctor = 0, ls_free = 0, ls_thread = 0, lt_val[0] = 0, lt_self[0] = 0;
	zero(lr_rows, sizeof lr_rows);
	zero(seen, sizeof seen);
	zero(ltm, sizeof ltm);
	exe_base = save_base;
}
