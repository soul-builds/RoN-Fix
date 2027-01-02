/* ------------------------------------------------------------------ the players' rows in the lobby (core v32), THIS PC ONLY
 * Included at the end of netproxy.c. The user (2026-12-14): "[IRoN <version>] prefixed before the names [of] all players
 * who have IRoN in the lobby. No more messages in the chat saying who has what or doesn't. ... About the ping and other
 * information, find a way to display that too in the UI and not as messages in the lobby chat."
 *
 * 1. The name. Each row's player dropdown (SetupWin +0x20BC + 4 * slot) shows the text of its entry with value 0
 *    (entry +0x24, a game string). The game writes it in one function only, the settings sync C_sync_lobby_settings_to_
 *    players 0x5B44B0, in two places: CALL assign 0xA1EEB0 at 0x5B5085 and at 0x5B56B1, both with
 *    the player's network object in [ebp-0x14] and the address of the row's dropdown pointer in [ebp-0x10]. Both calls
 *    go through lr_assign_thunk: the game's own text (platform glyph, name, host mark) gets "[IRoN 2.2]" added when
 *    lobbytag.c knows that this player has IRoN. Nothing reads that text back as data: matching and chat use the network
 *    player's name, which is not touched. The sync only runs when something in the lobby changes, so when a release
 *    becomes known later, the lobby tick writes the remembered game text again with the tag, only while the entry still
 *    holds exactly what was written last.
 * 2. The rest, in the game's own help box. With the mouse on a control, the game calls SetupWin vtable +0x3A4
 *    (0x5C3640: control, two more; ret 0xC), which looks a text up in help.xml and shows it in the window's help box
 *    (SetupWin +0x2274): its lines are a list at +0x284 of the same kind as the lobby chat's (append 0xA29420, clear
 *    0xA29900), laid out and shown by 0x7B94F0(rect, 0, 1000). Controls 0..7 are the player dropdowns, whose help only
 *    says what the column is for. For a row with a human player that text is replaced by what IRoN knows: his release,
 *    the Steam ping to him, his Steam level and game counts; in this PC's own row, what the gameplay fixes do here. The
 *    game rebuilds the box only when the mouse moves to another control, so each visit is filled once.
 * Everything runs on the game's main thread inside the game's own calls, sends nothing, and is installed only on the
 * exact exe build with the expected code at every place. [lobby] NameTags=1 (0 = plain names); PlayerInfo=1 (0 = no
 * Steam level and counts). */

/* Since core v35 (2026-12-22; players: "they don't want the IRON logo next to their names", the user: "a smaller logo to
 * display after their names", "the ping moved to the extreme right"): the mark is a small bolt head BEHIND the name (the
 * tag "[IRoN 2.2]" too, without the fonts), and the ping stands at the right edge of the name's box in its own colour: the
 * setup window draws its closed dropdowns itself (vtable +0x18C, 0x5C47C0), the text with CALL 0x50F6E0 at 0x5C54D1; there
 * lr_draw_c draws the ping with the same function, right-aligned. Where that call is not as expected, or the name leaves
 * no room, the ping follows the name as before, or is left to the help box. Since 2.5.2 the mark is a small Greek helmet
 * (the new logo, 2026-12-24) in the bolt head's place. */

#define LR_TEXT 128   /* characters of a row's text, the tag included */
#define LR_LINES 4
#define LR_LINE 120
#define LR_COMBOS 0x20bc
#define LR_HELPBOX 0x2274

static int lr_names = 1; /* [lobby] NameTags */
struct lr_row {
	const unsigned char *rowp;        /* &setup->dropdown[slot]: which row of which lobby window */
	unsigned char *dst;               /* the entry's text this row was written to; 0 = nothing known */
	const unsigned char *peer;        /* only compared with the network list, never read through later */
	char id[40];                      /* his PlayFab id */
	WCHAR base[LR_TEXT];              /* the text as the game wrote it */
	WCHAR shown[LR_TEXT];             /* the text as it stands */
	WCHAR ping[24];                   /* drawn at the right edge; "" = nothing */
	int level;                        /* 3 good, 2 fair, 1 slow */
};
/* By the row's own address, not by a slot number: the first sync of a new lobby window runs (0x5C7BDE) before the game
 * sets its window pointer (0x5C7CD2). The 8 rows of a window lie 4 bytes apart, so each has its own entry here. */
static struct lr_row lr_rows[8];
static struct lr_row *lr_row_at(const unsigned char *rowp)
{
	return &lr_rows[(unsigned)(UINT_PTR)rowp >> 2 & 7];
}

typedef int(THISCALL *lr_append_fn)(void *list, const void *line, const void *aux, int, int, int);
typedef void(THISCALL *lr_clear_fn)(void *list);
typedef int(THISCALL *lr_layout_fn)(void *box, const void *rect, int, int);
typedef void(THISCALL *lr_help_fn)(void *setup, unsigned control, int, int);
static void *lr_assign_orig;      /* 0xA1EEB0: refstr *thiscall(refstr *dst, const refstr *src), ret 4; 0 = names off */
static lr_append_fn lr_append;
static lr_clear_fn lr_clear;
static lr_layout_fn lr_layout;
static lr_help_fn lr_help_orig;   /* 0 = help box off */
static const void *lr_empty;      /* the game's empty string */
typedef int(THISCALL *lr_text_fn)(void *ctx, const void *ref, const short *rect, int len);
typedef int(THISCALL *lr_width_fn)(void *ctx, const void *ref);
static lr_text_fn lr_text;        /* 0x50F6E0, the call replaced in the window's drawing; 0 = the ping follows the name */
static lr_width_fn lr_width;      /* 0x50EF40: a text's width in that font */
static WCHAR lr_help_first[LR_LINE]; /* the first line put into the help box last */

static int lr_wlen(const WCHAR *s)
{
	volatile const WCHAR *p = s; /* volatile: no wcslen without the CRT */
	int n = 0;
	while (p[n])
		n++;
	return n;
}
static int lr_weq(const WCHAR *a, const WCHAR *b)
{
	for (; *a && *a == *b; a++, b++)
		;
	return *a == *b;
}
static void lr_wcpy(WCHAR *out, const WCHAR *in, int cap)
{
	volatile WCHAR *o = out;
	int i = 0;
	for (; in[i] && i < cap - 1; i++)
		o[i] = in[i];
	o[i] = 0;
}
/* a game string's text, whole; 0 = unreadable or longer than cap - 1 (out: ""), else 1 */
static int lr_read(const void *ref, WCHAR *out, int cap)
{
	unsigned char s[12];
	out[0] = 0;
	if (!ref || !safe_read(ref, s, 12))
		return 0;
	const unsigned char *base = *(const unsigned char *const *)s;
	unsigned off = *(const unsigned short *)(s + 6), len = *(const unsigned short *)(s + 8);
	if (!len)
		return 1;
	if (len > (unsigned)cap - 1 || !base || (!(s[10] & 1) && (!safe_read(base, &base, 4) || !base)) || !safe_read(base + off * 2, out, (int)len * 2)) {
		out[0] = 0;
		return 0;
	}
	out[len] = 0;
	return 1;
}
static void *lr_assign(void *dst, const void *src)
{
	void *r;
	RQ_GAME(r = ((assign_fn)lr_assign_orig)(dst, (void *)src));
	return r;
}
static void lr_put(void *dst, const WCHAR *text)
{
	unsigned char ref[LS_REF_SIZE];
	RQ_GAME(ls_ctor(ref, text, 0)); /* our reference; the entry takes its own */
	lr_assign(dst, ref);
	RQ_GAME(ls_free(ref));
}

static int lr_is_self(const char *id, const unsigned char *peer)
{
	unsigned flags = 0;
	return (lt_self[0] && !lstrcmpA(id, lt_self)) || (peer && safe_read(peer + PEER_FLAGS, &flags, 4) && (flags & 4));
}
static const struct lt_member *lr_member(const char *id)
{
	for (int i = 0; i < LT_MEMBERS; i++)
		if (ltm[i].id[0] && ltm[i].here && !lstrcmpA(ltm[i].id, id))
			return &ltm[i];
	return 0;
}
/* behind the name: " [IRoN 2.2]" for a player known to have IRoN, or a space and IRoN's mark when the fonts have it
 * (fontmark.c; the version is in the help box); "" for anybody else (out: 40 characters) */
static void lr_tag(const char *id, int self, WCHAR *out)
{
	char name[16], tag[40];
	out[0] = 0;
	if (!lr_names || !lt_enabled)
		return;
	name[0] = 0;
	if (self) {
		if (!lt_val[0] || !lt_parse(lt_val, name, sizeof name))
			return;
	} else {
		const struct lt_member *m = lr_member(id);
		if (!m || m->state < LT_OLD)
			return;
		if (m->state == LT_OLD) { /* 0.11 to 0.15 carried the old name */
			lr_wcpy(out, L" [RoN-Fix]", 40);
			return;
		}
		lf_strcpy(name, m->vname, sizeof name); /* checked characters only (lt_parse), 15 at most */
	}
	if (lr_mark) {
		static const WCHAR mark[] = {L' ', 0xE001, 0};
		lr_wcpy(out, mark, 40);
		return;
	}
	wsprintfA(tag, name[0] ? " [" LT_PRODUCT " %s]" : " [" LT_PRODUCT "]", name);
	MultiByteToWideChar(CP_UTF8, 0, tag, -1, out, 40);
}
/* the ping's text and level (user, 2026-12-14): the Steam ping to an IRoN player, as signal bars (the fonts' glyphs U+E002..E004:
 * 3 under 100 ms, 2 under 200, 1 from 200) and the number, rounded to 5 ms so a row is not rewritten for every 1 ms;
 * "67 ms" when the fonts have no marks. Nothing for this PC's own row or a player without a Steam link answer */
static int lr_ping(const struct lr_row *r, int self, WCHAR *out)
{
	out[0] = 0;
	if (self || !lr_names || !lt_enabled)
		return 0;
	unsigned ms = lt_ping(r->id);
	if (!ms)
		return 0;
	ms = (ms + 2) / 5 * 5;
	if (!ms)
		ms = 1;
	int level = ms < 100 ? 3 : ms < 200 ? 2 : 1;
	if (lr_mark)
		wsprintfW(out, L"%c %u ms", (WCHAR)(0xE001 + level), ms);
	else
		wsprintfW(out, L"%u ms", ms);
	return level;
}
/* the game's text and the tag; the ping for the right edge, or after the tag when it cannot be drawn there (it goes
 * first when the row's text gets too long; then the tag) */
static void lr_compose(struct lr_row *r, int self, WCHAR *out)
{
	WCHAR tag[40], ping[32];
	lr_tag(r->id, self, tag);
	r->level = lr_ping(r, self, r->ping);
	ping[0] = 0;
	if (!lr_text && r->ping[0])
		wsprintfW(ping, lr_mark ? L"  %s" : L"  (%s)", r->ping);
	int n = lr_wlen(tag), b = lr_wlen(r->base), p = lr_wlen(ping);
	if (b + n + p >= LR_TEXT)
		ping[0] = 0, p = 0;
	lr_wcpy(out, r->base, LR_TEXT);
	if (b && b + n + p < LR_TEXT) {
		lr_wcpy(out + b, tag, LR_TEXT - b);
		lr_wcpy(out + b + n, ping, LR_TEXT - b - n);
	}
}

/* the game writes a row's name: dst = the entry's text, src = the game's text, peer = that player's network object,
 * rowp = the address of the row's dropdown pointer inside the setup window */
__attribute__((used)) static void *__cdecl lr_assign_c(void *dst, const void *src, const unsigned char *peer, const unsigned char *rowp) __asm__("lr_assign_c");
static void *__cdecl lr_assign_c(void *dst, const void *src, const unsigned char *peer, const unsigned char *rowp)
{
	if (!rowp || !ls_ctor || !ls_free || !ls_thread || GetCurrentThreadId() != ls_thread)
		return lr_assign(dst, src);
	struct lr_row *r = lr_row_at(rowp);
	r->dst = 0;
	if (!peer || !lr_read(src, r->base, LR_TEXT))
		return lr_assign(dst, src);
	read_wstring(peer + PEER_ID, r->id, sizeof r->id);
	if (!r->id[0])
		return lr_assign(dst, src);
	r->dst = dst, r->peer = peer, r->rowp = rowp;
	lr_compose(r, lr_is_self(r->id, peer), r->shown);
	if (lr_weq(r->shown, r->base))
		return lr_assign(dst, src);
	lr_put(dst, r->shown);
	return dst;
}
/* in place of CALL 0xA1EEB0 (ecx = dst, one stack argument, ret 4), inside the sync's frame */
__attribute__((naked, used)) static void lr_assign_thunk(void)
{
	__asm__ volatile("movl 4(%esp), %eax\n\t"
	                 "pushl -0x10(%ebp)\n\t"
	                 "pushl -0x14(%ebp)\n\t"
	                 "pushl %eax\n\t"
	                 "pushl %ecx\n\t"
	                 "call lr_assign_c\n\t"
	                 "addl $16, %esp\n\t"
	                 "ret $4\n");
}

/* the dropdown of a row we know, while this window still has it with the same entry; 0 = not any more */
static unsigned char *lr_combo(const unsigned char *setup, const struct lr_row *r)
{
	unsigned char *combo = 0, *e;
	if (!r->dst || !setup || (unsigned)(r->rowp - (setup + LR_COMBOS)) >= 0x20 || !safe_read(r->rowp, &combo, 4) || !combo)
		return 0;
	e = lf_entry(combo, 0);
	return e && e + 0x24 == r->dst ? combo : 0;
}

/* The setup window draws a closed dropdown's text (CALL 0x50F6E0 at 0x5C54D1): that, then the ping of the player in that
 * row, right-aligned in the same place (its right edge already leaves out the arrow), in green, amber or red. The text
 * context keeps its colour in 12 bytes at +0x90 (0xAABBGGRR, the same in 5-6-5 and 5-5-5 bits, a kind), which the window
 * sets before every text; put back all the same. Not when the ping would touch the name. Nothing is kept by the game: the
 * string is a constant one to it (as its own literals are), in the row's own buffer. */
#define LR_CTX_COLOR 0x90
#define LR_EDGE 6
static const DWORD lr_colors[4][3] = {
	{ 0, 0, 0 }, { 0xFF0000C0, 0xC0006000, 2 }, { 0xFF0064B4, 0xB3205980, 2 }, { 0xFF008000, 0x04000200, 2 } /* the last: the game's green */
};
__attribute__((used)) static int __cdecl lr_draw_c(unsigned char *ctx, const void *ref, const short *rect, int len, unsigned char *combo) __asm__("lr_draw_c");
static int __cdecl lr_draw_c(unsigned char *ctx, const void *ref, const short *rect, int len, unsigned char *combo)
{
	int ret = lr_text(ctx, ref, rect, len), sel = -1;
	unsigned char *setup = 0, gs[24];
	struct lr_row *r = 0;
	if (!ls_thread || GetCurrentThreadId() != ls_thread || !safe_read(exe_base + RVA_SETUPWIN_PTR, &setup, 4) || !setup)
		return ret;
	for (int i = 0; i < 8; i++)
		if (lr_rows[i].dst && lr_rows[i].ping[0] && lr_combo(setup, &lr_rows[i]) == combo)
			r = &lr_rows[i];
	if (!r || !safe_read(combo + 0x568, &sel, 4) || sel != 0)
		return ret;
	unsigned short n = (unsigned short)lr_wlen(r->ping);
	*(const WCHAR **)gs = r->ping, *(unsigned short *)(gs + 4) = n, *(unsigned short *)(gs + 6) = 0, *(unsigned short *)(gs + 8) = n;
	gs[10] = 1, gs[11] = 0, *(DWORD *)(gs + 12) = 0, *(DWORD *)(gs + 16) = 0;
	safe_read(LF_EX(0x00cc2311), gs + 11, 1);
	short at[4] = {0, (short)(rect[1] - LR_EDGE), rect[2], rect[3]};
	int name = lr_width(ctx, ref), w = lr_width(ctx, gs);
	if (w <= 0 || at[1] - w < rect[0] + name + 2 * LR_EDGE)
		return ret; /* no room: the help box has it */
	at[0] = (short)(at[1] - w);
	DWORD *color = (DWORD *)(ctx + LR_CTX_COLOR), was[3] = {color[0], color[1], color[2]};
	color[0] = lr_colors[r->level & 3][0], color[1] = lr_colors[r->level & 3][1], color[2] = lr_colors[r->level & 3][2];
	lr_text(ctx, gs, at, n);
	color[0] = was[0], color[1] = was[1], color[2] = was[2];
	return ret;
}
/* in place of that call: ecx = the text context, three stack arguments (ret 12), ebx = the dropdown */
__attribute__((naked, used)) static void lr_draw_thunk(void)
{
	__asm__ volatile("pushl %ebx\n\t"
	                 "pushl 0x10(%esp)\n\t"
	                 "pushl 0x10(%esp)\n\t"
	                 "pushl 0x10(%esp)\n\t"
	                 "pushl %ecx\n\t"
	                 "call lr_draw_c\n\t"
	                 "addl $20, %esp\n\t"
	                 "ret $12\n");
}

/* every lobby tick, after lt_tick and si_tick: a release that became known (or changed) since the game wrote the name */
static void lr_tick(int setup_open)
{
	unsigned char *setup = 0;
	if (!lr_assign_orig || !ls_ctor || !ls_free || !ls_thread || GetCurrentThreadId() != ls_thread)
		return;
	if (!setup_open || !safe_read(exe_base + RVA_SETUPWIN_PTR, &setup, 4) || !setup) {
		for (int i = 0; i < 8; i++)
			lr_rows[i].dst = 0;
		return;
	}
	for (int i = 0; i < 8; i++) {
		struct lr_row *r = &lr_rows[i];
		static WCHAR now[LR_TEXT], want[LR_TEXT]; /* main thread only */
		if (!r->dst)
			continue;
		if (!lr_combo(setup, r) || !lr_read(r->dst, now, LR_TEXT) || !lr_weq(now, r->shown)) {
			r->dst = 0; /* another window, or the game wrote something else there: its text, not ours to change */
			continue;
		}
		int listed = 0;
		for (int k = 0; k < 8; k++)
			listed |= seen[k].ptr == r->peer;
		lr_compose(r, lr_is_self(r->id, listed ? r->peer : 0), want);
		if (!lr_weq(want, r->shown)) {
			lr_put(r->dst, want);
			lr_wcpy(r->shown, want, LR_TEXT);
		}
	}
}

/* ---- the help box */
static const unsigned char *lr_peer_of(const char *id)
{
	for (int k = 0; k < 8; k++)
		if (seen[k].ptr && !lstrcmpA(seen[k].id, id))
			return seen[k].ptr;
	return 0;
}
/* what is known about the player in that row, as lines for the help box; 0 = nothing: the game's own text stays */
static int lr_info(const struct lr_row *r, char out[LR_LINES][LR_LINE])
{
	const unsigned char *peer = lr_peer_of(r->id);
	int n = 0;
	if (!r->dst || !peer)
		return 0;
	if (lr_is_self(r->id, peer)) {
		char name[16];
		if (!lt_val[0] || !lt_parse(lt_val, name, sizeof name))
			return 0;
		wsprintfA(out[n++], "You have " LT_PRODUCT " %s", name);
		if (gs_rules_ready && gs_decided >= 0) /* -1: no other player yet, or nobody has said anything */
			lf_strcpy(out[n++], gs_decided == GS_M_RULES ? "Gameplay fixes: on (every player has them)" : "Gameplay fixes: off (not every player has them)", LR_LINE);
		return n;
	}
	const struct lt_member *m = lr_member(r->id);
	if (m && m->state > LT_OLD)
		wsprintfA(out[n++], m->vname[0] ? "Has " LT_PRODUCT " %s" : "Has " LT_PRODUCT, m->vname);
	else if (m && m->state == LT_OLD)
		lf_strcpy(out[n++], "Has an older version (RoN-Fix 0.11 to 0.15)", LR_LINE);
	else if (m && m->state == LT_NONE)
		lf_strcpy(out[n++], "Plays without " LT_PRODUCT, LR_LINE);
	unsigned ms = lt_ping(r->id);
	if (ms)
		wsprintfA(out[n++], "Steam ping: %u ms%s", ms, ms >= 300 ? " (slow)" : "");
	const struct si_player *p = si_of_peer(peer);
	if (p)
		si_text(p->level, p->have, p->played, p->won, out[n++]);
	return n;
}
/* the game has just been asked to show the help of that row's player dropdown */
/* the help box's lines (shown, the game's own just put in) replaced by ours */
static void lr_help_set(unsigned char *box, char (*lines)[LR_LINE], int n)
{
	static WCHAR w[LR_LINE];
	unsigned char *list = box + 0x284, rect[8];
	if (!n || !safe_read(box + 0x308, rect, 8))
		return;
	lr_clear(list);
	for (int i = 0; i < n; i++) {
		unsigned char ref[LS_REF_SIZE];
		MultiByteToWideChar(CP_UTF8, 0, lines[i], -1, w, LR_LINE);
		w[LR_LINE - 1] = 0;
		if (!i)
			lr_wcpy(lr_help_first, w, LR_LINE);
		ls_ctor(ref, w, 0);
		lr_append(list, ref, lr_empty, 0, 1, 0); /* as the game adds a chat line: the entry takes its own reference */
		ls_free(ref);
	}
	lr_layout(box, rect, 0, 1000); /* the game's own last step: size, place and show the box */
}
static void lr_help_fill(unsigned char *setup, int slot)
{
	static char lines[LR_LINES][LR_LINE]; /* main thread only */
	static WCHAR first[LR_TEXT];
	unsigned char *box = setup + LR_HELPBOX, *list = box + 0x284, *combo, *e = 0, **arr = 0;
	int count = 0, sel = -1;
	if (!safe_read(list + 4, &count, 4) || count <= 0 || !safe_read(list + 0x10, &arr, 4) || !arr || !safe_read(arr, &e, 4) || !e)
		return; /* the box is not shown */
	if (lr_help_first[0] && lr_read(e, first, LR_TEXT) && lr_weq(first, lr_help_first))
		return; /* still ours: the game rebuilds it when the mouse has been elsewhere */
	const struct lr_row *r = lr_row_at(setup + LR_COMBOS + 4 * slot);
	if (!(combo = lr_combo(setup, r)) || !safe_read(combo + 0x568, &sel, 4) || sel != 0)
		return; /* no human player in that row */
	int n = lr_info(r, lines);
	if (n)
		lr_help_set(box, lines, n);
}
/* IRoN's own controls (maplist.c, presets.c: ids 0x7400-0x74FF): never the game's call, whose tables (help, controls)
 * end at control 0x4D: the Pool's id read far past them and crashed the game (live 2026-12-20, 0x005C3734). The box is
 * shown with IRoN's text the way the game shows its own (C_xml_rect_node_update 0x7B9840): reset as for a new control
 * (0x7B97C0, which also empties the text paths it remembers, so the game's next row shows its own help again), the
 * row's rect from its render object (+0x184, vtable +0xCC) to the screen (0xA53FE0) and 170 to the left as for the
 * game's option rows, kept at box +0x308, then the lines and the game's layout. Not while the game's hover help is off
 * (0xCB7E8C). Without those calls: only a box already shown gets IRoN's text. */
typedef void(__attribute__((fastcall)) *lr_reset_fn)(void *box);
typedef void(THISCALL *lr_screen_fn)(void *ctl, void *rect);
typedef void(THISCALL *lr_rect_fn)(void *render, void *rect);
static lr_reset_fn lr_reset;   /* 0x7B97C0 (tests: a fake) */
static lr_screen_fn lr_screen; /* 0xA53FE0 */
static const int *lr_help_off; /* 0xCB7E8C */
static unsigned lr_help_ctl;   /* the IRoN control the box shows now */
static void lr_help_iron(unsigned char *setup, unsigned control)
{
	static char lines[LR_LINES][LR_LINE];
	unsigned char *box = setup + LR_HELPBOX, *list = box + 0x284, *e = 0, **arr = 0, *ctl = pr_iron_ctl((int)control), *render = 0;
	static WCHAR first[LR_TEXT];
	int count = 0, off = 0, n = ml_help((int)control, lines, LR_LINES);
	DWORD bf = 0, cf = 0;
	if (!n)
		return;
	int shown = safe_read(box + 8, &bf, 4) && (bf & 1) && safe_read(list + 4, &count, 4) && count > 0 && safe_read(list + 0x10, &arr, 4) &&
	            arr && safe_read(arr, &e, 4) && e;
	if (shown && lr_help_ctl == control && lr_help_first[0] && lr_read(e, first, LR_TEXT) && lr_weq(first, lr_help_first))
		return; /* already ours */
	if (!lr_reset || !lr_screen || !ctl || !safe_read(ctl + 8, &cf, 4) || !(cf & 1) || (lr_help_off && safe_read(lr_help_off, &off, 4) && off)) {
		if (shown)
			lr_help_set(box, lines, n), lr_help_ctl = control;
		return;
	}
	short rect[4] = {0, 0, 0, 0};
	void **vt = 0;
	if (safe_read(ctl + 0x184, &render, 4) && render && safe_read(render, &vt, 4) && vt)
		((lr_rect_fn)vt[0xcc / 4])(render, rect);
	lr_screen(ctl, rect);
	if (control < 0x7406 || control > 0x7408) /* the check boxes' help is beside them (0x005C3BF0) */
		rect[0] = (short)(rect[0] - 0xaa);
	lr_reset(box);
	*(DWORD *)(box + 0x308) = *(DWORD *)rect, *(DWORD *)(box + 0x30c) = *(DWORD *)(rect + 2);
	lr_help_set(box, lines, n);
	lr_help_ctl = control;
}
static void THISCALL lr_help_hook(void *setup, unsigned control, int a, int b)
{
	if (control >= 0x7400 && control <= 0x74ff) {
		if (ls_thread && GetCurrentThreadId() == ls_thread)
			lr_help_iron(setup, control);
		return;
	}
	lr_help_orig(setup, control, a, b);
	if (control < 8 && ls_thread && GetCurrentThreadId() == ls_thread)
		lr_help_fill(setup, (int)control);
}

/* the check boxes have their own help function, vtable +0x328 (0x005C3BF0: the box's number, ret 4), which takes any
 * number for a place in its table: the mouse on one of IRoN's crashed the game (2026-12-23, a private copy) */
typedef void(THISCALL *lr_boxhelp_fn)(void *setup, unsigned box);
static lr_boxhelp_fn lr_boxhelp_orig;
static void THISCALL lr_boxhelp_hook(void *setup, unsigned box)
{
	if (box < 0x7400 || box > 0x74ff)
		lr_boxhelp_orig(setup, box);
	else if (ls_thread && GetCurrentThreadId() == ls_thread)
		lr_help_iron(setup, box);
}

/* the ping at the row's right edge: 1 = drawn there */
#define LR_VA_TEXT_CALL 0x5c54d1u
#define LR_VA_TEXT 0x50f6e0u
#define LR_VA_WIDTH 0x50ef40u
static int lr_install_ping(void)
{
	/* mov edi,[ebx+0x568] ... lea edi,[ebx+0x154]: ebx = the dropdown, edi = its text context; then the arguments and the call */
	if (!bytes_are(LF_EX(0x5c4f52), "8bbb68050000397818" "8dbb54010000") || !bytes_are(LF_EX(0x5c54b9), "668345e4046685d274130fb7c28bcf508d45e4508d45b450e8") ||
	    !bytes_are(LF_EX(LR_VA_TEXT), "558bec83e4f883ec0c8bc18b4d08535657") || !bytes_are(LF_EX(LR_VA_WIDTH), "558bec518b55080fb742086685c07507"))
		return 0;
	void *orig = 0;
	lr_width = (lr_width_fn)LF_EX(LR_VA_WIDTH);
	lr_text = (lr_text_fn)LF_EX(LR_VA_TEXT); /* before the first call can come through */
	if (!patch_call(LR_VA_TEXT_CALL - 0x400000u, LR_VA_TEXT - 0x400000u, (void *)lr_draw_thunk, &orig))
		lr_text = 0;
	return lr_text != 0;
}
/* at start-up (exe build checked, after ls_init) */
#define LR_VA_CALL1 0x5b5085u
#define LR_VA_CALL2 0x5b56b1u
#define LR_VA_HELP_SLOT 0xb3aee8u /* SetupWin vtable +0x3A4 */
#define LR_VA_BOXHELP_SLOT 0xb3ae6cu /* +0x328 */
static int lr_install_names(void)
{
	/* lea eax,[ebp-x]; push eax; mov .,[ebp-0x10]; ...; add ecx,0x24; call: the frame the thunk reads */
	if (!bytes_are(LF_EX(0x5b5073), "508b45f08b008b80800200008b0c9083c124e8") || !bytes_are(LF_EX(0x5b504c), "8b4dec8b018b4010ffd0") ||
	    !bytes_are(LF_EX(0x5b5699), "8b4df08d45a8508b018b4de88b80800200008b0c8883c124e8") || !bytes_are(LF_EX(0x5b5678), "8b4dec8b018b4010ffd0"))
		return 0;
	void *o1 = 0, *o2 = 0;
	lr_assign_orig = exe_base + RVA_WSTR_ASSIGN; /* before the first call can come through */
	if (!patch_call(LR_VA_CALL1 - 0x400000u, RVA_WSTR_ASSIGN, (void *)lr_assign_thunk, &o1)) {
		lr_assign_orig = 0;
		return 0;
	}
	return patch_call(LR_VA_CALL2 - 0x400000u, RVA_WSTR_ASSIGN, (void *)lr_assign_thunk, &o2); /* one alone does no harm */
}
static int lr_install_help(void)
{
	unsigned char **slot = (unsigned char **)LF_EX(LR_VA_HELP_SLOT);
	if (!lf_seh_at(0x5c3640, 0xa86cac) || *slot != LF_EX(0x5c3640) || !bytes_are(LF_EX(0x5c3b7e), "8d8f74220000e8") ||
	    !bytes_are(LF_EX(0x7b9a71), "8d8e84020000e8") || !bytes_are(LF_EX(0xa29420), "558bec568bf1578b46043b46087521") ||
	    !bytes_are(LF_EX(0xa29900), "568bf15733ff397e047e60") || !bytes_are(LF_EX(0x7b94f0), "558bec83e4f88b450883ec0c538bd9") ||
	    !bytes_are(LF_EX(0x7b9dec), "8bce68e8030000ff751457e8"))
		return 0;
	lr_append = (lr_append_fn)LF_EX(0xa29420), lr_clear = (lr_clear_fn)LF_EX(0xa29900), lr_layout = (lr_layout_fn)LF_EX(0x7b94f0);
	/* to show the box for IRoN's own controls: the reset (MOV EAX,[0x00E335A0]; PUSH ESI; MOV ESI,ECX; TEST EAX,EAX), the
	 * rect to the screen, the game's own check of its help-off flag (CMP [0x00CB7E8C],0 at 0x7B994B) */
	unsigned char *rs = LF_EX(0x7b97c0), *hf = LF_EX(0x7b994b);
	if (rs[0] == 0xa1 && *(unsigned char **)(rs + 1) == LF_EX(0xe335a0) && bytes_are(rs + 5, "568bf185c0") &&
	    bytes_are(LF_EX(0xa53fe0), "558bec83ec0c894df4837d0800") && bytes_are(LF_EX(0xa54024), "c20400") && bytes_are(hf, "833d") &&
	    *(unsigned char **)(hf + 2) == LF_EX(0xcb7e8c) && hf[6] == 0) {
		lr_reset = (lr_reset_fn)rs, lr_screen = (lr_screen_fn)LF_EX(0xa53fe0);
		lr_help_off = (const int *)LF_EX(0xcb7e8c);
	}
	lr_empty = LF_EX(LS_VA_EMPTY);
	lr_help_orig = (lr_help_fn)*slot;
	void *hook = (void *)lr_help_hook;
	if (write_code((unsigned char *)slot, (const unsigned char *)&hook, 4)) {
		ml_help_safe = 1; /* IRoN's own controls are kept away from the game's help code */
		slot = (unsigned char **)LF_EX(LR_VA_BOXHELP_SLOT), hook = (void *)lr_boxhelp_hook;
		if (lf_seh_at(0x5c3bf0, 0xa86cc6) && *slot == LF_EX(0x5c3bf0) && bytes_are(LF_EX(0x5c3da3), "8be55dc20400")) {
			lr_boxhelp_orig = (lr_boxhelp_fn)*slot;
			ml_boxhelp_safe = write_code((unsigned char *)slot, (const unsigned char *)&hook, 4);
		}
		return 1;
	}
	lr_help_orig = 0;
	return 0;
}
static void lr_init(void)
{
	if (!ls_ctor || !ls_free) {
		logline("LOBBY rows: the game's own (its string code is not what was expected)");
		return;
	}
	int names = lr_install_names(), edge = names && lr_install_ping(); /* also with NameTags=0: the help box needs to know who is in which row */
	logline(!names                         ? "LOBBY names: the game's own (the code that writes them is not what was expected)"
	        : lr_names && lt_enabled       ? "LOBBY names: [" LT_PRODUCT " <version>] behind the name of every player who has it, on this PC only ([lobby] NameTags=1)"
	                                       : "LOBBY names: the game's own ([lobby] NameTags=0 or Tags=0)");
	if (names)
		logline(edge ? "LOBBY pings: at the right edge of the players' rows" : "LOBBY pings: after the names (the window's drawing is not what was expected)");
	logline(names && lr_install_help() ? "LOBBY help box: a player's IRoN, Steam ping, Steam level and game counts appear with the mouse on his name, on this PC only"
	                                   : "LOBBY help box: the game's own (its code is not what was expected): pings and player info are in this log only");
}
