/* ------------------------------------------------------------------ the host's switches "No Armageddon" and "No Nukes" (core v35)
 * Included by netproxy.c after presets.c. The user (2026-12-23): "I also want a toggle to turn off armageddon from the
 * host room. ... Another toggle for no nukes i.e. removes nukes from the game."
 *
 * No Armageddon: the game counts every nuke that goes off (settings +0x6E0) in one place only, INC at 0x0092BF09; its
 *   clock is shown from the first counted nuke on, and when the count reaches the limit everybody loses. With the switch
 *   the nuke is not counted: no clock, no end. Everything else of a nuke stays (the damage, the trade embargo).
 * No Nukes: "can this player have this type?" (0x006DB810, thiscall: the player, the type) answers no for the two nukes,
 *   Nuclear Missile (type 0x13B) and Nuclear ICBM (0x13C). Every button, order and computer player asks it. The V2
 *   Rocket, the Cruise Missile and the Missile Silo itself stay. The same for "can he research it?" (0x006DBD10): the
 *   silo's button for the research of the Nuclear Missile asks only that one.
 *
 * Where the switches live: as two more bits of the number that holds the room's check boxes (the game uses bits 0-11 and
 * 31): NK_ARM and NK_NUKE. In the room it is connection +0x2BE, sent to the others by the game itself together with the
 * map's seed (0x0094E200, which compares it with its copy at +0xC85); in the match, settings +0x20, which the game keeps
 * in saved games and recordings. The game copies its own eleven boxes one by one from the window (0x005B3967) and leaves
 * other bits as they are: right after that loop nk_from_window copies ours. A match that does not come out of that
 * window (a campaign, a script) has them cleared at the set-up, a loaded file brings its own.
 *
 * Only with everybody: the host puts the bits into the room only while every player's ronfix_ver says ":o<NK_VERSION>"
 * (gs_decide: nk_everyone, taken again at the countdown and then fixed). Every PC checks the same thing for itself
 * (nk_allowed): a player without them would play on with nukes, and the match would go out of sync.
 *
 * The controls: two check boxes of the game's kind in the copy of setupwin.xml (maplist.c), a sixth row under the game's
 * five (which move closer: 22 pixels apart instead of 26). Shown to the host, in a game alone, and greyed to the other
 * players who have them. A click goes to SetupWin vtable +0x31C with the box's id; ours never reach the game.
 * [lobby] NukeSwitches=1 (0 = none of this); the host's last choice is kept as [lobby] NoArmageddon and NoNukes. */

#define NK_VERSION 1
#define NK_ARM 0x10000000u  /* bit 28: settings +0x23, bit 0x10 (nk_count_thunk) */
#define NK_NUKE 0x20000000u /* bit 29: settings +0x23, bit 0x20 (nk_type_thunk) */
#define NK_BITS (NK_ARM | NK_NUKE)
#define NK_ARM_ID 0x7406 /* the check boxes (setupwin copy: id 29702) */
#define NK_NUKE_ID 0x7407 /* 29703 */
#define NK_CONN_BOXES 0x2be
#define NK_CONN_BOXES_SENT 0xc85
#define NK_SET_BOXES 0x20
#define NK_LIKE 2 /* the game's box ours follow: No Nation Powers (shown and greyed when it is; its look) */

static int nk_on = 1;       /* [lobby] NukeSwitches */
static int nk_ready;        /* this PC can do both: the code is as it must be, and patched */
static int nk_everyone;     /* every player in the room says ":o1" (gs_decide) */
static unsigned nk_want;    /* what the host chose (NK_BITS) */
static int nk_fresh;        /* the match now being set up came out of the setup window */
static int nk_skipped __asm__("nk_skipped") __attribute__((used)), nk_skip_said; /* nukes that went off uncounted in this match */
static int nk_allowed __asm__("nk_allowed") __attribute__((used)); /* in this match the bits count */
static unsigned char **nk_set_pp __asm__("nk_set_pp") __attribute__((used)); /* &settings */
static void *nk_type_back __asm__("nk_type_back") __attribute__((used));
static void *nk_status_back __asm__("nk_status_back") __attribute__((used));
static unsigned char *nk_box[2], *nk_setup_seen;
static int nk_greyed = -1, nk_say; /* the match's line: 1 = to be shown */
static DWORD nk_say_at;
static char nk_ini[MAX_PATH];
typedef int(THISCALL *nk_toggle_fn)(void *setup, int id);
typedef void(THISCALL *nk_enable_fn)(void *ctl, int on);
typedef void(THISCALL *nk_reset_fn)(void *setup);
static nk_toggle_fn nk_toggle_orig;
static nk_enable_fn nk_enable; /* 0x00A54110 (tests: a fake) */
static nk_reset_fn nk_reset_orig; /* 0x005AF9E0: every option to its default */

/* ---- the match */
/* in place of INC [EAX+0x6E0] (EAX = the settings) */
__attribute__((naked)) static void nk_count_thunk(void)
{
	__asm__ volatile("cmpl $0, nk_allowed\n\t"
	                 "je 1f\n\t"
	                 "testb $0x10, 0x23(%eax)\n\t"
	                 "jne 2f\n"
	                 "1:\n\t"
	                 "incl 0x6e0(%eax)\n\t"
	                 "ret\n"
	                 "2:\n\t"
	                 "incl nk_skipped\n\t"
	                 "ret\n");
}
/* the entry of 0x006DB810 (thiscall, one argument, ret 4), its first five bytes done here */
__attribute__((naked)) static void nk_type_thunk(void)
{
	__asm__ volatile("cmpl $0x13b, 4(%esp)\n\t"
	                 "je 1f\n\t"
	                 "cmpl $0x13c, 4(%esp)\n\t"
	                 "je 1f\n"
	                 "2:\n\t"
	                 "pushl %ebp\n\t"
	                 "movl %esp, %ebp\n\t"
	                 "pushl %ecx\n\t"
	                 "pushl %ebx\n\t"
	                 "jmp *nk_type_back\n"
	                 "1:\n\t"
	                 "cmpl $0, nk_allowed\n\t"
	                 "je 2b\n\t"
	                 "movl nk_set_pp, %eax\n\t"
	                 "movl (%eax), %eax\n\t"
	                 "testl %eax, %eax\n\t"
	                 "je 2b\n\t"
	                 "testb $0x20, 0x23(%eax)\n\t"
	                 "je 2b\n\t"
	                 "xorl %eax, %eax\n\t"
	                 "ret $4\n");
}
/* the entry of 0x006DBD10 (thiscall, two arguments, ret 8): "can this player research this type?", asked for the button
 * that upgrades to a type; without this the silo offered the research of a nuke nobody could build. Six bytes done here */
__attribute__((naked)) static void nk_status_thunk(void)
{
	__asm__ volatile("cmpl $0x13b, 4(%esp)\n\t"
	                 "je 1f\n\t"
	                 "cmpl $0x13c, 4(%esp)\n\t"
	                 "je 1f\n"
	                 "2:\n\t"
	                 "pushl %ebp\n\t"
	                 "movl %esp, %ebp\n\t"
	                 "subl $8, %esp\n\t"
	                 "jmp *nk_status_back\n"
	                 "1:\n\t"
	                 "cmpl $0, nk_allowed\n\t"
	                 "je 2b\n\t"
	                 "movl nk_set_pp, %eax\n\t"
	                 "movl (%eax), %eax\n\t"
	                 "testl %eax, %eax\n\t"
	                 "je 2b\n\t"
	                 "testb $0x20, 0x23(%eax)\n\t"
	                 "je 2b\n\t"
	                 "xorl %eax, %eax\n\t"
	                 "ret $8\n");
}

/* the setup window's boxes were just copied into the settings: ours too */
static void nk_from_window(unsigned char *setup, unsigned char *set) __asm__("nk_from_window") __attribute__((used));
static void nk_from_window(unsigned char *setup, unsigned char *set)
{
	unsigned char *conn = 0;
	unsigned bits = 0;
	(void)setup;
	if (nk_ready && ml_conn_pp && safe_read(ml_conn_pp, &conn, 4) && conn)
		safe_read(conn + NK_CONN_BOXES, &bits, 4);
	*(unsigned *)(set + NK_SET_BOXES) = (*(unsigned *)(set + NK_SET_BOXES) & ~NK_BITS) | (bits & NK_BITS);
	nk_fresh = 1;
}
/* in place of INC BYTE [ESI+0x36]; LEA EDX,[EBX+0x20FC] right after the game's loop (ESI = the settings, EBX = the window) */
__attribute__((naked)) static void nk_window_thunk(void)
{
	__asm__ volatile("incb 0x36(%esi)\n\t"
	                 "pushal\n\t"
	                 "pushl %esi\n\t"
	                 "pushl %ebx\n\t"
	                 "call nk_from_window\n\t"
	                 "addl $8, %esp\n\t"
	                 "popal\n\t"
	                 "leal 0x20fc(%ebx), %edx\n\t"
	                 "ret\n");
}

/* the session is being set up (gameswitch.c, before the map exists). agreed: 1 = an online match, everybody has the
 * switches; 0 = an online match, not everybody; -1 = no other player: a game alone or a saved game; -2 = a recording is
 * played back (its own check boxes are in the settings already, and the name at +0x544 is empty: gameswitch.c knows) */
static void nk_at_setup(int agreed)
{
	unsigned char *set = 0;
	unsigned bits = 0;
	unsigned short file = 0;
	int fresh = nk_fresh;
	nk_fresh = 0, nk_say = 0, nk_skipped = 0, nk_skip_said = 0;
	nk_allowed = nk_ready && agreed != 0;
	if (!nk_ready || !nk_set_pp || !safe_read(nk_set_pp, &set, 4) || !set || !safe_read(set + NK_SET_BOXES, &bits, 4))
		return;
	safe_read(set + 0x544, &file, 2); /* the length of the name of the game's file this session is loaded from */
	/* left by the match before (this one did not come out of the setup window), or chosen without everybody having the
	 * switches: gone from the settings, which go into the match's recording and saved games, where they would count */
	unsigned chosen = bits & NK_BITS;
	if (chosen && (!agreed || (!fresh && !file && agreed != -2))) {
		bits &= ~NK_BITS;
		*(unsigned *)(set + NK_SET_BOXES) = bits;
	}
	nk_say = 1, nk_say_at = GetTickCount(); /* what a loaded file brings is there when the match runs: read then (nk_match_tick) */
	if (fresh || (bits & NK_BITS))
		logline("NUKES this match: Armageddon %s, nukes %s%s", nk_allowed && (bits & NK_ARM) ? "OFF" : "as in the game",
		        nk_allowed && (bits & NK_NUKE) ? "OFF" : "as in the game",
		        nk_allowed || !chosen ? "" : " (chosen, but not every player has these switches)");
}
/* one line in the match, once its message area is up, when a switch is on */
static void nk_match_tick(DWORD now)
{
	unsigned char *set = 0;
	unsigned bits = 0;
	int off = nk_skipped;
	if (off && off >= 2 * nk_skip_said) { /* the 1st, 2nd, 4th, 8th ... */
		nk_skip_said = off;
		logline("NUKES No Armageddon: %d nuke%s went off in this match, not counted", off, off == 1 ? "" : "s");
	}
	if (!nk_say || now - nk_say_at < 4000)
		return;
	if (!nk_allowed || !safe_read(nk_set_pp, &set, 4) || !set || !safe_read(set + NK_SET_BOXES, &bits, 4) || !(bits & NK_BITS)) {
		if (now - nk_say_at > 60000)
			nk_say = 0;
		return;
	}
	unsigned before = ms_shown;
	ms_show((bits & NK_BITS) == NK_BITS ? "IRoN: no nukes in this match, and no Armageddon"
	        : bits & NK_NUKE            ? "IRoN: no nukes in this match"
	                                    : "IRoN: no Armageddon in this match: nukes do not end it");
	if (ms_shown != before || now - nk_say_at > 180000)
		nk_say = 0;
}

/* ---- the room */
static void nk_save(void)
{
	if (!nk_ini[0])
		return;
	WritePrivateProfileStringA("lobby", "NoArmageddon", nk_want & NK_ARM ? "1" : "0", nk_ini);
	WritePrivateProfileStringA("lobby", "NoNukes", nk_want & NK_NUKE ? "1" : "0", nk_ini);
}
static void nk_set(unsigned want, const char *how)
{
	want &= NK_BITS;
	if (want == nk_want)
		return;
	nk_want = want;
	nk_save();
	logline("NUKES the host's switches (%s): No Armageddon %s, No Nukes %s", how, want & NK_ARM ? "on" : "off", want & NK_NUKE ? "on" : "off");
}
/* the setup window now, whether this PC decides there, and whether it is a game alone */
static unsigned char *nk_window(int *host, int *single)
{
	unsigned char *setup = 0, mode = 0;
	if (!ml_setup_pp || !safe_read(ml_setup_pp, &setup, 4) || !setup || !safe_read(setup + 0x1f24, &mode, 1))
		return 0;
	*single = (mode & 2) != 0;
	*host = *single || lf_is_host();
	return setup;
}
/* the switches can be used in this room (every player has them) */
static int nk_usable(int single) { return nk_ready && (single || nk_everyone); }

static int THISCALL nk_toggle_hook(void *self, int id)
{
	if (id < 0x7400 || id > 0x74ff)
		return nk_toggle_orig(self, id);
	if (id == 0x7408)
		ir_click(self); /* IRoN Players Only (ironroom.c) */
	int host = 0, single = 0;
	unsigned bit = id == NK_ARM_ID ? NK_ARM : id == NK_NUKE_ID ? NK_NUKE : 0;
	if (bit && nk_window(&host, &single) == (unsigned char *)self && host && nk_usable(single) && !td_countdown())
		nk_set(nk_want ^ bit, "a click");
	return 0; /* never for the game, whose tables end long before our ids */
}
/* the Reset button (its call at 0x005C60D0; the game has checked that this PC decides): ours go back to off with the rest.
 * Before, a host who pressed Reset kept nukes switched off without noticing (seen 2026-12-23) */
static void THISCALL nk_reset_hook(void *setup)
{
	nk_reset_orig(setup);
	nk_set(0, "the Reset button");
}
/* the room's number, sent to the other players when it differs from the copy sent last (see ml_send_seed) */
static void nk_send(unsigned char *conn)
{
	static unsigned tried;
	static int tries;
	unsigned now = 0, sent = 0;
	if (ml_hold() || !ml_send || !safe_read(conn + NK_CONN_BOXES, &now, 4) || !safe_read(conn + NK_CONN_BOXES_SENT, &sent, 4) || !((now ^ sent) & NK_BITS))
		return;
	if (now != tried)
		tried = now, tries = 0;
	if (tries >= 5)
		return;
	tries++;
	RQ_GAME(ml_send());
	safe_read(conn + NK_CONN_BOXES_SENT, &sent, 4);
	logline((now ^ sent) & NK_BITS ? "NUKES the switches could NOT be sent (try %d)" : "NUKES the switches sent to the other players", tries);
}

/* the look of the game's own box: the font, the colours, and two marks set where the game makes its boxes (0x005C16A0) */
static void nk_look(unsigned char *box, unsigned char *like)
{
	static const struct {
		unsigned short at, n;
	} part[] = {{0x1d0, 12}, {0x1e4, 12}, {0x220, 12}, {0x25c, 1}, {0x261, 1}};
	unsigned char b[12];
	for (int i = 0; i < 5; i++)
		if (safe_read(like + part[i].at, b, part[i].n) && readable(box + part[i].at, part[i].n))
			for (int k = 0; k < part[i].n; k++)
				((volatile unsigned char *)box)[part[i].at + k] = b[k];
}
/* our box: a child of the upper panel with the game's boxes' class and our id */
static unsigned char *(*nk_find)(unsigned char *setup, int id); /* (tests: a fake) */
static unsigned char *nk_find_real(unsigned char *setup, int id)
{
	unsigned char *like = 0;
	return safe_read(setup + PR_CHECK_AT(NK_LIKE), &like, 4) && like ? ml_child(like, id) : 0;
}

/* every lobby tick (main thread), after gs_tick: what nk_everyone says is this tick's */
static void nk_tick(void)
{
	unsigned char *setup, *conn = 0, *like = 0;
	unsigned bits = 0;
	int host = 0, single = 0;
	if (!nk_ready || !(setup = nk_window(&host, &single))) {
		nk_setup_seen = nk_box[0] = nk_box[1] = 0;
		return;
	}
	if (!ml_conn_pp || !safe_read(ml_conn_pp, &conn, 4) || !conn || !safe_read(conn + NK_CONN_BOXES, &bits, 4) ||
	    !safe_read(setup + PR_CHECK_AT(NK_LIKE), &like, 4) || !like)
		return;
	if (setup != nk_setup_seen) {
		static int logged;
		nk_setup_seen = setup, nk_greyed = -1;
		nk_box[0] = nk_find ? nk_find(setup, NK_ARM_ID) : 0;
		nk_box[1] = nk_find ? nk_find(setup, NK_NUKE_ID) : 0;
		for (int i = 0; i < 2; i++)
			if (nk_box[i])
				nk_look(nk_box[i], like);
		if (logged++ < 3)
			logline("NUKES the setup window %p: No Armageddon %s, No Nukes %s", setup, nk_box[0] ? "found" : "NOT found", nk_box[1] ? "found" : "NOT found");
	}
	int usable = nk_usable(single), both = nk_box[0] && nk_box[1] && ml_help_safe && nk_toggle_orig;
	if (host) { /* exactly the choice, whatever the match or the room before left there */
		unsigned want = usable && both ? nk_want : 0;
		if ((bits & NK_BITS) != want) {
			bits = (bits & ~NK_BITS) | want;
			*(unsigned *)(conn + NK_CONN_BOXES) = bits;
		}
		if (!single)
			nk_send(conn);
	}
	if (!both)
		return;
	/* shown where the game shows its own box; to the others only while the switches can be used */
	DWORD f = 0;
	safe_read(like + 8, &f, 4);
	int show = (f & 1) && (host || usable), grey = (f & 8) || !host || !usable;
	for (int i = 0; i < 2; i++) {
		unsigned char st = 0;
		int on = usable && (bits & (i ? NK_NUKE : NK_ARM)) != 0;
		if (!td_countdown())
			ml_show(nk_box[i], show);
		if (safe_read(nk_box[i] + 0x284, &st, 1) && (st & 1) != on)
			nk_box[i][0x284] = (unsigned char)((st & 0xfe) | on);
		if (nk_enable && grey != nk_greyed)
			RQ_GAME(nk_enable(nk_box[i], !grey));
	}
	nk_greyed = grey;
}

/* the help box, with the mouse on one of them */
static int nk_help(int control, char (*lines)[120], int max)
{
	int host = 0, single = 0;
	if (max < 2 || (control != NK_ARM_ID && control != NK_NUKE_ID))
		return 0;
	if (control == NK_ARM_ID) {
		lstrcpynA(lines[0], "IRoN: nukes no longer turn the Armageddon clock, so they never end the match.", 120);
		lstrcpynA(lines[1], "Their damage and the trade embargo stay.", 120);
	} else {
		lstrcpynA(lines[0], "IRoN: nobody can build Nuclear Missiles or ICBMs, computer players neither.", 120);
		lstrcpynA(lines[1], "V2 Rockets and Cruise Missiles stay.", 120);
	}
	if (max > 2 && nk_window(&host, &single) && !nk_usable(single)) {
		lstrcpynA(lines[2], "Off now: every player in the room needs a new enough IRoN for it.", 120);
		return 3;
	}
	return 2;
}

/* ---- the presets (presets.c): the switches as two more boxes, 14 and 15 */
static unsigned nk_preset_now(void) /* 0 or 1 per box, as bits 14 and 15 */
{
	return (nk_want & NK_ARM ? 1u << NK_PRESET_ARM : 0) | (nk_want & NK_NUKE ? 2u << NK_PRESET_ARM : 0);
}
static int nk_preset_apply(unsigned has, unsigned on)
{
	unsigned want = nk_want;
	if (!nk_ready)
		return 0;
	if (has >> NK_PRESET_ARM & 1)
		want = (want & ~NK_ARM) | (on >> NK_PRESET_ARM & 1 ? NK_ARM : 0);
	if (has >> (NK_PRESET_ARM + 1) & 1)
		want = (want & ~NK_NUKE) | (on >> (NK_PRESET_ARM + 1) & 1 ? NK_NUKE : 0);
	int n = ml_count(want ^ nk_want);
	nk_set(want, "a preset");
	return n;
}

/* ---- at start-up, after pr_install (the setupwin copy is made, the lobby's click hook is in) and nm_install */
#define NK_VA_COUNT 0x0092bf04u  /* a1 [settings]; ff 80 e0 06 00 00 */
#define NK_VA_TYPE 0x006db810u
#define NK_VA_STATUS 0x006dbd10u
#define NK_VA_WINDOW 0x005b3993u /* fe 46 36; 8d 93 fc 20 00 00 */
#define NK_VA_TOGGLE_SLOT 0x00b3ae60u
#define NK_VA_ENABLE 0x00a54110u
#define NK_VA_RESET 0x005c60d0u /* e8 -> 0x005AF9E0 */
static int nk_jump(unsigned char *at, const void *fn, int op, int len) /* a call or jmp to fn over len bytes */
{
	unsigned char c[12];
	for (int i = 0; i < 12; i++)
		((volatile unsigned char *)c)[i] = i ? 0x90 : (unsigned char)op; /* (no memcpy without the C runtime) */
	*(int *)(c + 1) = (int)((const unsigned char *)fn - (at + 5));
	return write_code(at, c, len);
}
/* before ml_install: the boxes come into the window only when every guard is in: a click on them, and the mouse over them
 * (2.4-test5's first build crashed there: the game's check boxes ask 0x005C3BF0, not the dropdowns' help code) */
static void nk_prepare(const char *ini, int rules_ready)
{
	nk_ready = 0;
	nk_on = (int)GetPrivateProfileIntA("lobby", "NukeSwitches", 1, ini) == 1;
	if (!nk_on) {
		logline("NUKES the host's switches off ([lobby] NukeSwitches=0)");
		return;
	}
	lstrcpynA(nk_ini, ini, sizeof nk_ini);
	nk_want = (GetPrivateProfileIntA("lobby", "NoArmageddon", 0, ini) == 1 ? NK_ARM : 0) | (GetPrivateProfileIntA("lobby", "NoNukes", 0, ini) == 1 ? NK_NUKE : 0);
	unsigned char *count = LF_EX(NK_VA_COUNT), *type = LF_EX(NK_VA_TYPE), *win = LF_EX(NK_VA_WINDOW), *status = LF_EX(NK_VA_STATUS), **slot = (unsigned char **)LF_EX(NK_VA_TOGGLE_SLOT), *reset = LF_EX(NK_VA_RESET);
	const char *no = 0;
	if (!exe_ok || !rules_ready)
		no = "they need the IRoN gameplay fixes";
	else if (!ml_help_safe || !ml_boxhelp_safe)
		no = "the game's help code is not as expected";
	else if (!readable(count, 11) || count[0] != 0xa1 || *(unsigned char **)(count + 1) != LF_EX(0x00c061ec) || !bytes_are(count + 5, "ff80e0060000"))
		no = "the place that counts nukes is not as expected";
	else if (!bytes_are(type, "558bec51538b5d08568bf15781fbb4010000") || !bytes_are(status, "558bec83ec08568b750857568bf9e8edd6ffff83f804740a") || !bytes_are(win - 8, "83c20483f90b7cd4fe46368d93fc200000"))
		no = "the game's code is not as expected";
	else if (!lf_seh_at(0x005c5920, 0x00a86d53) || *slot != LF_EX(0x005c5920) || !bytes_are(LF_EX(NK_VA_ENABLE), "558bec51894dfc837d08007411") ||
	         !bytes_are(reset, "e80b99feff"))
		no = "the check boxes' code is not as expected";
	if (no) {
		logline("NUKES the host's switches NOT possible: %s", no);
		return;
	}
	void *hook = (void *)nk_toggle_hook;
	nk_set_pp = (unsigned char **)LF_EX(0x00c061ec);
	nk_type_back = type + 5;
	nk_status_back = status + 6;
	nk_toggle_orig = (nk_toggle_fn)LF_EX(0x005c5920);
	nk_enable = (nk_enable_fn)LF_EX(NK_VA_ENABLE);
	nk_find = nk_find_real;
	nk_reset_orig = (nk_reset_fn)LF_EX(0x005af9e0);
	if (!write_code((unsigned char *)slot, (const unsigned char *)&hook, 4) || !nk_jump(count + 5, (void *)nk_count_thunk, 0xE8, 6) ||
	    !nk_jump(type, (void *)nk_type_thunk, 0xE9, 5) || !nk_jump(status, (void *)nk_status_thunk, 0xE9, 6) || !nk_jump(win, (void *)nk_window_thunk, 0xE8, 9) || !nk_jump(reset, (void *)nk_reset_hook, 0xE8, 5)) {
		logline("NUKES the host's switches NOT possible: the game's code could not be changed"); /* what was changed does nothing (nk_allowed 0) */
		return;
	}
	nk_ready = 1;
}
/* after pr_install: are the boxes in the window's copy? */
static void nk_install(void)
{
	if (!nk_ready)
		return;
	if (!nk_xml_ok) {
		nk_ready = 0;
		logline("NUKES the host's switches NOT possible: setupwin.xml not as expected, or the map list and the presets both off");
		return;
	}
	logline("NUKES the host's switches on ([lobby] NukeSwitches=1): No Armageddon (now %s), No Nukes (now %s), for rooms where every player has them",
	        nk_want & NK_ARM ? "on" : "off", nk_want & NK_NUKE ? "on" : "off");
}
