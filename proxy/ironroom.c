/* ------------------------------------------------------------------ rooms for IRoN players only (core v36)
 * Included at the end of netproxy.c, after roomlist.c. The user (2026-12-24): "option to host IRoN only lobbies. IRoN only
 * lobbies accept IRoN players alone and are invisible to other others wihtout IRoN."
 *
 * 1. Invisible. Every room says "PUBLIC" or "PRIVATE" in the search property string_key6, and the game's list of rooms asks the
 *    lobby service for "string_key4 eq 'Game' and ... and string_key6 eq 'PUBLIC'" (CrossplayProxy 0x10033300). A room for IRoN
 *    players says a third word there, IR_MARK: the service itself leaves it out of what a game without IRoN gets. IRoN's own
 *    list asks for "string_key6 ne 'PRIVATE'" in the same single search, which finds both. A game that reads the third word
 *    takes it for public (0x100051F0 compares with "PRIVATE" only). From the very call that makes the room, so it is never
 *    seen, not for a second, when the host's choice was made before (it is remembered).
 * 2. Only IRoN players. Nobody else finds the room, but a friend can be invited, and a player can be inside already when the
 *    host ticks the box. The host's IRoN removes whoever has no IRoN, as soon as that is known (lobbytag.c: his game has posted
 *    its slot without our key, 6 s), or has not said that he has it within IR_SILENT_MS. He may come back with IRoN.
 *    Removed = the game's own Boot for his slot: his game leaves by itself and tells him. Taking him out of PlayFab's lobby alone
 *    leaves him in the room on every screen (seen 2026-12-24); that comes 1.5 s later and only if he is still there (lobbyfix.c).
 *    Any IRoN is let in; only those from 2.5.5 on see such rooms in their list.
 * 3. The host's check box "IRoN Players Only", a seventh row under the game's (maplist.c makes the window's copy; the click
 *    comes through nukes.c's hook). The other players see it, ticked and greyed, while the room is one.
 * 4. In the list the room's name gets "[IRoN only]" in front, on IRoN's screens only: the pointer to the name in the
 *    service's answer is ours while the game reads it, and is put back before the service gets its answer back.
 *
 * Fail-safe: should the service ever refuse the wider search, the game's own is sent again (ir_done), and only these rooms are
 * missing from the list. [lobby] IronRooms=1 (0 = no box, no such rooms in the list); IronOnly = the host's last choice. */

#define IR_KEY "string_key6"
#define IR_ID 0x7408          /* the check box (setupwin copy: id 29704) */
#define IR_SILENT_MS 15000    /* from 2.4 on IRoN says it 1.5 s after the room is open, an older one is known from the Steam link */
#define IR_TAG "[" LT_PRODUCT " only] "
#define IR_CLICK_MS 5000      /* after the host's click nobody is removed for so long: time to take it back */
#define IR_AGAIN_MS 10000     /* a removed player who is still there is removed again */
#define IR_FILTER_MAX 500     /* PlayFab's limit for a search's filter */
#define IR_NAMES 64

typedef long(__stdcall *pf_find_fn)(void *, const void *, const void *, void *);
typedef long(__stdcall *pf_finish_fn)(void *, unsigned, const void *const *);
typedef long(__stdcall *pf_create_fn)(void *, const void *, const void *, const void *, void *, void **);
static pf_find_fn pf_find_orig;
static pf_finish_fn pf_finish_orig;
static pf_create_fn pf_create_orig;

static int ir_want;              /* the host's choice, kept in ronfix.ini */
static void *ir_lobby;           /* the room this PC hosts */
static int ir_on;                /* ... is to be for IRoN players only */
static DWORD ir_click_at;        /* ... since this click (0 = since it was made) */
static int ir_said;              /* ... says so now: 1, 0, -1 = not known (a post failed) */
static int ir_private;           /* ... is private: in nobody's list anyway */
static int ir_making;            /* a room is being made: 1 = without, 2 = with our mark, 3 = private */
static char ir_ini[MAX_PATH];
static unsigned char *ir_box, *ir_setup_seen;
static int ir_greyed = -1;
static struct { char id[40]; DWORD at; } ir_out[8]; /* removed lately */
static int ir_nout;

/* ---- reading */
static int ir_prop(void *lobby, const char *key, char *out, int cap)
{
	const char *v = 0;
	out[0] = 0;
	if (gr_kind(lobby) < 0 || gr_search(lobby, key, &v) < 0 || !v) /* gr_kind finds the reader (ghostroom.c) */
		return 0;
	read_cstr(v, out, cap);
	return 1;
}
/* is that room one of these? (any member's PC) */
static int ir_marked(void *lobby)
{
	char v[16];
	return ir_prop(lobby, IR_KEY, v, sizeof v) && !lstrcmpA(v, IR_MARK);
}
/* `n` names and values: where `key` is, -1 = nowhere, -2 = not readable; its value copied */
static int ir_at(const char *const *k, const char *const *v, unsigned n, const char *key, char *out, int cap)
{
	char name[24];
	out[0] = 0;
	for (unsigned i = 0; i < n; i++) {
		const char *kp = 0, *vp = 0;
		if (!safe_read(k + i, &kp, 4) || !safe_read(v + i, &vp, 4))
			return -2;
		read_cstr(kp, name, sizeof name);
		if (!lstrcmpA(name, key)) {
			read_cstr(vp, out, cap);
			return (int)i;
		}
	}
	return -1;
}

/* ---- 1. the search */
static int ir_wide;     /* the search under way: 1 = the wider one, 2 = the game's own as a check, 0 = not one of ours */
static int ir_refused;  /* wider searches refused one after the other */
static int ir_narrow;   /* the service does not take the wider search: not sent any more in this run */

/* the game's filter for the list of rooms, made wider; 0 = another search, or no space */
static const char *ir_filter(const char *filter)
{
	static const char from[] = IR_KEY " eq 'PUBLIC'", to[] = IR_KEY " ne 'PRIVATE'";
	static char f[IR_FILTER_MAX + 2], out[IR_FILTER_MAX + 40];
	read_cstr(filter, f, sizeof f);
	int n = lstrlenA(f), at = uis_find(f, (DWORD)n, from), len = sizeof from - 1;
	if (n > IR_FILTER_MAX - 1 || at < 0 || uis_find(f, (DWORD)n, "string_key4 eq 'Game'") < 0 || uis_find(f + at + len, (DWORD)(n - at - len), from) >= 0)
		return 0;
	int o = 0;
	for (int i = 0; i < at; i++)
		((volatile char *)out)[o++] = f[i];
	for (const char *c = to; *c; c++)
		((volatile char *)out)[o++] = *c;
	for (int i = at + len; i < n; i++)
		((volatile char *)out)[o++] = f[i];
	out[o] = 0;
	return o <= IR_FILTER_MAX ? out : 0;
}
static long __stdcall w_pf_find(void *h, const void *user, const void *cfg, void *ctx)
{
	static const void *c[4]; /* PFLobbySearchConfiguration: friends, filter, sort, how many */
	static int said;
	const char *wide = ir_ready && !ir_narrow && cfg && safe_read(cfg, c, sizeof c) && c[1] ? ir_filter(c[1]) : 0;
	ir_wide = 0;
	if (!wide)
		return pf_find_orig(h, user, cfg, ctx);
	if (ir_refused >= 2) { /* twice refused: is it the wider search, or the service? */
		ir_wide = 2;
		return pf_find_orig(h, user, cfg, ctx);
	}
	c[1] = wide;
	long hr = pf_find_orig(h, user, c, ctx);
	if (hr < 0) {
		ir_narrow = 1;
		logline("IRON ROOMS: the wider search was not taken (%08lx): the list stays the game's own, without rooms for IRoN players only", hr);
		return pf_find_orig(h, user, cfg, ctx);
	}
	ir_wide = 1;
	if (!said++)
		logline("IRON ROOMS: the list of rooms asks for the rooms for IRoN players only as well");
	return hr;
}
/* a search is over (its result) */
static void ir_done(long result)
{
	if (ir_wide == 1)
		ir_refused = result < 0 ? ir_refused + 1 : 0;
	else if (ir_wide == 2) {
		if (result >= 0) {
			ir_narrow = 1;
			logline("IRON ROOMS: the service refuses the wider search and takes the game's own: rooms for IRoN players only are not listed any more");
		}
		ir_refused = 0;
	}
	ir_wide = 0;
}

/* the names in the answer: "[IRoN only] name", while the game reads it */
static struct { const char **at, *was; } ir_undo[IR_NAMES];
static int ir_nundo;
static char ir_names[IR_NAMES][160];
static int ir_writable(const void *p)
{
	MEMORY_BASIC_INFORMATION mi;
	return VirtualQuery(p, &mi, sizeof mi) && mi.State == MEM_COMMIT && (mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE)) && !(mi.Protect & PAGE_GUARD);
}
static int ir_tagged(const char *name)
{
	for (const char *t = IR_TAG; *t; t++, name++)
		if (*t != *name)
			return 0;
	return 1;
}
/* FindLobbiesCompleted (its shape: rl_found) */
static void ir_found(const unsigned char *sc)
{
	unsigned c[7], r[11];
	char v[16];
	if (!safe_read(sc, c, sizeof c))
		return;
	ir_done((long)c[1]);
	if (!ir_ready || (long)c[1] < 0 || !c[6])
		return;
	for (unsigned i = 0; i < c[5] && i < 200 && ir_nundo < IR_NAMES; i++) {
		if (!safe_read((const unsigned char *)c[6] + 0x2c * i, r, sizeof r))
			return;
		const char *const *k = (const char *const *)r[6], *const *val = (const char *const *)r[7];
		if (r[5] > 32 || ir_at(k, val, r[5], IR_KEY, v, sizeof v) < 0 || lstrcmpA(v, IR_MARK))
			continue;
		char *out = ir_names[ir_nundo];
		int n = wsprintfA(out, IR_TAG), at = ir_at(k, val, r[5], "string_key10", out + n, (int)sizeof ir_names[0] - n);
		if (at < 0 || ir_tagged(out + n) || !ir_writable(val + at))
			continue;
		ir_undo[ir_nundo].at = (const char **)(val + at), ir_undo[ir_nundo].was = val[at];
		*ir_undo[ir_nundo++].at = out;
	}
}
static long __stdcall w_pf_finish(void *h, unsigned count, const void *const *changes)
{
	while (ir_nundo > 0) {
		ir_nundo--;
		*ir_undo[ir_nundo].at = ir_undo[ir_nundo].was;
	}
	return pf_finish_orig(h, count, changes);
}

/* ---- 2. the room this PC hosts */
static const char *ir_keys[32], *ir_vals[32];
/* n names and values copied, the visibility (when `word`) replaced at >= 0 or added */
static void ir_copy(const char *const *k, const char *const *v, unsigned n, int at, const char *word)
{
	for (unsigned i = 0; i < n; i++)
		ir_keys[i] = k[i], ir_vals[i] = v[i];
	if (word)
		at = at < 0 ? (int)n : at, ir_keys[at] = IR_KEY, ir_vals[at] = word;
}
static void ir_begin(void *lobby)
{
	ir_lobby = lobby;
	ir_on = ir_making != 3 && ir_want, ir_said = ir_making == 2, ir_private = ir_making == 3;
	ir_nout = 0, ir_click_at = 0;
}
static long __stdcall w_pf_create(void *h, const void *user, const void *cfg, const void *join, void *ctx, void **lobby)
{
	static unsigned c[9]; /* PFLobbyCreateConfiguration: most members, migration, access, then search and lobby properties: count, keys, values */
	char kind[16], vis[16];
	void *l = 0;
	ir_making = 0;
	if (ir_ready && cfg && safe_read(cfg, c, sizeof c) && c[3] && c[3] <= 30) {
		const char *const *k = (const char *const *)c[4], *const *v = (const char *const *)c[5];
		int at = ir_at(k, v, c[3], IR_KEY, vis, sizeof vis);
		if (ir_at(k, v, c[3], "string_key4", kind, sizeof kind) >= 0 && !lstrcmpA(kind, "Game") && at >= 0) {
			ir_making = !lstrcmpA(vis, "PUBLIC") ? 1 + ir_want : 3;
			if (ir_making == 2) {
				ir_copy(k, v, c[3], at, IR_MARK);
				c[4] = (unsigned)ir_keys, c[5] = (unsigned)ir_vals;
				cfg = c;
			}
		}
	}
	long hr = pf_create_orig(h, user, cfg, join, ctx, lobby);
	if (hr >= 0 && ir_making && lobby && safe_read(lobby, &l, 4) && l)
		ir_begin(l);
	return hr;
}
/* CreateAndJoinLobbyCompleted, a good one */
static void ir_on_created(void *lobby)
{
	if (!ir_making)
		return;
	if (lobby != ir_lobby)
		ir_begin(lobby);
	ir_making = 0;
	if (ir_on)
		logline("IRON ROOMS: this room is for IRoN players only: only their lists show it");
}
static void ir_on_gone(void *lobby)
{
	if (lobby == ir_lobby)
		ir_lobby = 0, ir_on = 0, ir_private = 0, ir_nout = 0;
}
/* the host's post: the visibility as it is to be, and the room's name without our tag (a guest who becomes the host has it
 * from the list). 1 = the update is ours now */
static int ir_rewrite(void *lobby, const void **lu)
{
	static unsigned u[10]; /* PFLobbyDataUpdate */
	char v[16];
	if (!ir_ready || !*lu || !safe_read(*lu, u, sizeof u) || u[4] > 28)
		return 0;
	if (lobby != ir_lobby) { /* a room that changed hands: it stays what it was */
		if (!ir_prop(lobby, "string_key4", v, sizeof v) || lstrcmpA(v, "Game") || !ir_prop(lobby, IR_KEY, v, sizeof v))
			return 0;
		ir_lobby = lobby, ir_on = ir_said = !lstrcmpA(v, IR_MARK), ir_private = !lstrcmpA(v, "PRIVATE"), ir_nout = 0, ir_click_at = 0;
		if (ir_on)
			logline("IRON ROOMS: this PC hosts the room now; it stays for IRoN players only");
	}
	const char *const *sk = (const char *const *)u[5], *const *sv = (const char *const *)u[6];
	static char name[160];
	const char *word = 0;
	int at = ir_at(sk, sv, u[4], IR_KEY, v, sizeof v), named = ir_at(sk, sv, u[4], "string_key10", name, sizeof name);
	if (at == -2 || named == -2)
		return 0;
	if (at >= 0) {
		ir_private = lstrcmpA(v, "PUBLIC") != 0;
		word = ir_on && !ir_private ? IR_MARK : 0;
		ir_said = word != 0;
	} else if (!ir_private && ir_said != ir_on)
		word = ir_on ? IR_MARK : "PUBLIC", ir_said = ir_on;
	int tag = named >= 0 && ir_tagged(name);
	if (!word && !tag)
		return 0;
	ir_copy(sk, sv, u[4], at, word);
	if (tag)
		ir_vals[named] = name + sizeof IR_TAG - 1;
	u[4] += word && at < 0, u[5] = (unsigned)ir_keys, u[6] = (unsigned)ir_vals;
	*lu = u;
	return 1;
}
/* a post of ours was refused: what the room says is not known */
static void ir_failed(void)
{
	if (ir_lobby && !ir_private)
		ir_said = -1;
}
/* the room says something else than it is to say: the game is made to send its settings again (its copy of the seed "as sent"
 * differs: maplist.c), and ir_rewrite puts the word in. The game sends a frame or two later */
static void ir_send(DWORD now)
{
	static DWORD at;
	static int tries;
	unsigned char *conn = 0;
	unsigned seed = 0;
	if (ir_private || ir_said == ir_on) {
		if (tries && !ir_private)
			logline("IRON ROOMS: the room is %s now", ir_on ? "for IRoN players only, and gone from everybody else's list" : "open to everybody");
		tries = 0;
		return;
	}
	if (ml_hold() || !ml_send || !ml_conn_pp || !safe_read(ml_conn_pp, &conn, 4) || !conn || !readable(conn + ML_CONN_SENT, 4) ||
	    !safe_read(conn + ML_CONN_SEED, &seed, 4) || (tries && now - at < (tries < 5 ? 1500u : 30000u)))
		return;
	at = now;
	if (tries++)
		logline("IRON ROOMS: the room does not say yet that it is %s: sent again (%d)", ir_on ? "for IRoN players only" : "open to everybody", tries);
	*(unsigned *)(conn + ML_CONN_SENT) = ~seed;
	RQ_GAME(ml_send());
}
/* the game's own Boot for the slot of the player with this id, as if the host had chosen it; 0 = no slot, or no such call */
static int ir_boot(const char *id)
{
	unsigned char *setup = 0;
	if (!lf_cmd_orig || !slots_valid || !ml_setup_pp || !safe_read(ml_setup_pp, &setup, 4) || !setup)
		return 0;
	for (int i = 0; i < 8; i++)
		if (slots[i].a[0] && !lstrcmpiA(slots[i].a, id)) {
			if (slots[i].v[4] != 7)
				RQ_GAME(lf_cmd_orig(setup, i, 7));
			return 1;
		}
	return 0;
}
/* whoever has no IRoN is removed */
static void ir_guard(DWORD now)
{
	if (!ir_on || !lt_enabled || cd_running() || (ir_click_at && now - ir_click_at < IR_CLICK_MS))
		return;
	for (int i = 0; i < LT_MEMBERS; i++) {
		const struct lt_member *m = &ltm[i];
		if (!m->id[0] || !m->here || m->state >= LT_OLD || !lstrcmpiA(m->id, pf_user) || (lt_self[0] && !lstrcmpA(m->id, lt_self)) ||
		    now - m->since < (m->state == LT_NONE ? LT_GRACE_MS : IR_SILENT_MS))
			continue;
		int k = 0;
		while (k < ir_nout && lstrcmpA(ir_out[k].id, m->id))
			k++;
		if (k < ir_nout && now - ir_out[k].at < IR_AGAIN_MS)
			continue;
		if (k == 8)
			k = 0; /* the oldest: never needed in a room of eight */
		else if (k == ir_nout)
			ir_nout++;
		lf_strcpy(ir_out[k].id, m->id, sizeof ir_out[k].id), ir_out[k].at = now;
		const char *name = lt_name(m->id);
		logline("IRON ROOMS: %s %s: removed, this room is for IRoN players only", name ? name : m->id,
		        m->state == LT_NONE ? "plays without IRoN" : "has not said that he has IRoN");
		if (!ir_boot(m->id))
			lf_kick(m->id, name ? name : m->id, "a room for IRoN players only", 0);
	}
}

/* ---- 3. the check box */
static void ir_click(unsigned char *setup)
{
	int host = 0, single = 0;
	if (!ir_ready || nk_window(&host, &single) != setup || !host || single || !ir_lobby || ir_private || td_countdown())
		return;
	ir_on = ir_want = !ir_on, ir_click_at = GetTickCount() | 1;
	if (ir_ini[0])
		WritePrivateProfileStringA("lobby", "IronOnly", ir_want ? "1" : "0", ir_ini);
	logline("IRON ROOMS: the host's choice: %s", ir_on ? "IRoN players only" : "everybody");
}
/* every lobby tick (main thread), after lt_tick and nk_tick */
static void ir_tick(DWORD now)
{
	unsigned char *setup, *like = 0;
	int host = 0, single = 0;
	if (!ir_ready || !(setup = nk_window(&host, &single))) {
		ir_setup_seen = ir_box = 0;
		return;
	}
	if (!safe_read(setup + PR_CHECK_AT(NK_LIKE), &like, 4) || !like)
		return;
	if (setup != ir_setup_seen) {
		ir_setup_seen = setup, ir_greyed = -1;
		ir_box = nk_find ? nk_find(setup, IR_ID) : 0;
		if (ir_box)
			nk_look(ir_box, like);
	}
	int mine = host && !single && ir_lobby && ir_lobby == lf_game_lobby;
	if (mine)
		ir_send(now), ir_guard(now);
	if (!ir_box)
		return;
	static DWORD read_at;
	static int guest;
	if (single || host)
		guest = 0;
	else if (now - read_at >= 1000)
		read_at = now, guest = ir_marked(td_lobby);
	DWORD f = 0;
	unsigned char st = 0;
	safe_read(like + 8, &f, 4);
	int on = mine ? ir_on : guest, grey = !mine || ir_private;
	if (!td_countdown())
		ml_show(ir_box, (f & 1) && (mine || guest));
	if (safe_read(ir_box + 0x284, &st, 1) && (st & 1) != on)
		ir_box[0x284] = (unsigned char)((st & 0xfe) | on);
	if (nk_enable && grey != ir_greyed)
		RQ_GAME(nk_enable(ir_box, !grey));
	ir_greyed = grey;
}
static int ir_help(int control, char (*lines)[120], int max)
{
	if (max < 3 || control != IR_ID)
		return 0;
	lstrcpynA(lines[0], "IRoN: only players with IRoN see this room in their list and can stay in it.", 120);
	lstrcpynA(lines[1], "Everybody else is removed after a few seconds, invited friends too.", 120);
	lstrcpynA(lines[2], "IRoN 2.5 and older do not show the room: those players need an invitation.", 120);
	return 3;
}

/* ---- at start-up */
/* before ml_install, after nk_prepare (which hooks the check boxes) and pf_hooks_install */
static void ir_prepare(const char *ini)
{
	ir_ready = 0;
	if ((int)GetPrivateProfileIntA("lobby", "IronRooms", 1, ini) != 1) {
		logline("IRON ROOMS: off ([lobby] IronRooms=0)");
		return;
	}
	const char *no = !nk_ready ? "they need the check boxes of [lobby] NukeSwitches=1" : !lf_enabled || !lt_enabled ? "they need [lobby] Fixes=1 and Tags=1"
	                 : !pf_find_orig || !pf_finish_orig || !pf_create_orig || !pf_post_orig || !pf_start_orig || !pf_remove_orig ? "the lobby service's calls are not as expected" : 0;
	if (no) {
		logline("IRON ROOMS: NOT possible: %s", no);
		return;
	}
	lstrcpynA(ir_ini, ini, sizeof ir_ini);
	ir_want = GetPrivateProfileIntA("lobby", "IronOnly", 0, ini) == 1;
	ir_ready = 1;
}
/* after nk_install: is the box in the window's copy? Without it no room of this PC's is hidden; the list still shows the others' */
static void ir_install(void)
{
	if (!ir_ready)
		return;
	if (!ir_xml_ok)
		ir_want = 0;
	logline(ir_xml_ok ? "IRON ROOMS: on ([lobby] IronRooms=1): the host's check box IRoN Players Only (now %s)"
	                  : "IRON ROOMS: shown in the list, but NOT to be hosted: setupwin.xml not as expected", ir_want ? "on" : "off");
}
/* from pf_hooks_install: CrossplayProxy's calls (each checked in ir_prepare) */
static void ir_hooks(HMODULE cp, const char *pf)
{
	iat_hook(cp, pf, "PFMultiplayerFindLobbies", (void *)w_pf_find, (void **)&pf_find_orig);
	iat_hook(cp, pf, "PFMultiplayerFinishProcessingLobbyStateChanges", (void *)w_pf_finish, (void **)&pf_finish_orig);
	iat_hook(cp, pf, "PFMultiplayerCreateAndJoinLobby", (void *)w_pf_create, (void **)&pf_create_orig);
}
