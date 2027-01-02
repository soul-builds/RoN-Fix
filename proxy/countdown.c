/* ------------------------------------------------------------------ the start countdown ([lobby] CountdownFix)
 * Included by netproxy.c after lobbytag.c (it uses the type of the game's "post this slot" call from there).
 *
 * The host's start countdown is the ready byte of slot 0 (+0x3A): 2 at Start, one more every second (exe 0x005C31F0), 12 =
 * go; only the 2 and the 12 are sent to the others. Two faults of the game itself (reverse/bug-reports.md no. 14):
 *
 * 1. A player who leaves does not stop it. His slot is emptied (0x0094FDE0: type 4, open), and the only check that calls a
 *    countdown off (0x005BD020, from 0x005B6FF6) looks at slots of type 0 with a ready byte of 0 and passes over open ones:
 *    the match starts without him. As host, IRoN remembers who was in the room when the countdown began and calls it off,
 *    the way the game does when somebody takes back "ready" (0x005B7127: the own ready byte 1, slot 0 posted), when one of
 *    them has left his slot or the network. The game itself then writes in every player's chat who left and that the start was
 *    called off, also for players without IRoN. Looked at every lobby tick, and once more in the call that sends the go
 *    (0x005C322E). Once the go is out nothing is called off any more: the others start with it. A player the host boots
 *    himself in these seconds does not stop it, as before.
 *
 * 2. "Ready" taken back while the go is on its way: the others start, this PC's game does not (its own check finds its own
 *    ready byte 0) and stays in the room, the others wait for it (33 s in one log, until its player clicked again). There is
 *    no way back for the others, so IRoN lets this PC follow: the ready byte is set again, the slot posted as a click does,
 *    and the game asked to look at the room again (the setup window's +0x1F44, its own mark for that). Only when the host's
 *    game has really started: his first "I am loading" message (0x0A) is here. Without it the host may just be calling the
 *    start off (his game saw "not ready" before the go went out), and this PC would start alone.
 *    A player who is "not ready" can also choose another nation, team or colour, and the match is built from this PC's own
 *    lists (0x005B3860, compared with nobody): it would go out of sync. So this PC remembers what every place said in the
 *    countdown, and once the go is out puts back what was changed since; the lists follow the table at the next look
 *    (0x005B4AA0), before the game starts. It follows only into a room with the same players in the same places, and only
 *    after a countdown it has seen itself, not on a 12 left over from the match before.
 *
 * [lobby] CountdownFix=1 (0 = off). */

#define CG_GO_CALL 0x1c322e /* CALL 0x0094EC40 in the timer, with slot 0 just turned 12 */
#define CG_PUSH 0x54ec40
#define CG_TYPE 0x34
#define CG_READY 0x3a
#define CG_BOOT 7
#define CG_GO 12
#define CG_LOOK 0x1f44     /* setup window: 1 = look at the room again at the next update */
#define CG_FOLLOW_MS 300   /* the game's own start gets this long */
#define CG_AGAIN_MS 3000
#define CG_BACKS 20        /* so often a place is put back in one countdown, no more */

static int cg_enabled = 1;
static lt_push_fn cg_push; /* the game's own call; 0 = not installed (tests: a fake) */
static struct cg_man {
	char a[48], b[48], name[48]; /* the slot's two ids; a[0] and b[0] both 0 = nobody */
	int net;                     /* he was in the network list */
} cg_men[8];
static int cg_host;                         /* this PC hosts the open room */
static int cg_runs;                         /* a countdown was seen in it: a 12 is its go, not one left over from the match before */
static int cg_host_in, cg_tries, cg_open;   /* cg_host_in: the host's game loads the match */
static DWORD cg_stuck, cg_last;
static struct cg_place {
	char a[48], b[48];
	unsigned char v[6]; /* +0x34 type, +0x35..+0x39 nation, colour, team and the other two choices */
} cg_was[8];                /* a guest: the room in the countdown, everybody ready: what the others start with */
static int cg_kept, cg_out, cg_backs; /* cg_was holds this countdown's room; the go was seen; places put back */

static int cg_same(const struct cg_man *m, const char *a, const char *b)
{
	return m->a[0] ? !lstrcmpA(m->a, a) : m->b[0] && !lstrcmpA(m->b, b);
}

/* who is in the room, besides this PC (slot 0 is the host's) */
static void cg_note(const unsigned char *table)
{
	for (int i = 1; i < 8; i++) {
		struct cg_man *m = &cg_men[i];
		const unsigned char *p = table + i * SLOT_SIZE;
		unsigned char type = 0xff;
		m->a[0] = m->b[0] = 0;
		if (!safe_read(p + CG_TYPE, &type, 1) || type != 0)
			continue;
		read_wstring(p, m->a, sizeof m->a);
		read_wstring(p + 0x18, m->b, sizeof m->b);
		if (!m->a[0] && !m->b[0])
			continue;
		m->net = peer_matching(m->a, m->b) != 0;
		lstrcpynA(m->name, slot_who(m->a, m->b), sizeof m->name);
	}
}

/* somebody who was in the room when the countdown began and is not any more, 0 = all are here */
static const struct cg_man *cg_gone(const unsigned char *table, const char **how)
{
	for (int k = 1; k < 8; k++) {
		struct cg_man *m = &cg_men[k];
		int here = 0;
		if (!m->a[0] && !m->b[0])
			continue;
		for (int i = 0; i < 8 && !here; i++) {
			const unsigned char *p = table + i * SLOT_SIZE;
			char a[48], b[48];
			unsigned char type = 0;
			if (!safe_read(p + CG_TYPE, &type, 1))
				return 0; /* the table is gone: nothing to say */
			read_wstring(p, a, sizeof a);
			read_wstring(p + 0x18, b, sizeof b);
			if (!cg_same(m, a, b))
				continue;
			here = 1;
			if (type == CG_BOOT)
				m->a[0] = m->b[0] = 0; /* the host's own wish */
		}
		if (!m->a[0] && !m->b[0])
			continue;
		if (!here) {
			*how = "left the room";
			return m;
		}
		if (m->net && !peer_matching(m->a, m->b)) {
			*how = "is not connected any more";
			return m;
		}
	}
	return 0;
}

/* in the game's timer, instead of its call that posts slot 0 with the go */
static void THISCALL cg_go(void *conn, unsigned slot, int force)
{
	unsigned char *t = conn;
	const char *how = "";
	if (cg_enabled && cg_host && cg_open && slot == 0 && t[CG_READY] == CG_GO) {
		const struct cg_man *m = cg_gone(t, &how);
		if (m) {
			t[CG_READY] = 1;
			logline("LOBBY start called off in the last moment: %s %s during the countdown", m->name, how);
		}
	}
	cg_push(conn, slot, force);
}

/* a player's game says that it loads the match (0x0A; w_pop, main thread) */
static void cg_loads(const unsigned char *peer)
{
	unsigned f = 0;
	if (cg_open && !cg_host && peer && safe_read(peer + PEER_FLAGS, &f, 4) && (f & 5) == 1)
		cg_host_in = 1;
}

/* the id of this PC's own player */
static int cg_mine(const char *id)
{
	for (int k = 0; k < 8; k++) {
		unsigned f = 0;
		if (id[0] && seen[k].ptr && safe_read(seen[k].ptr + PEER_FLAGS, &f, 4) && (f & 4) && !lstrcmpA(id, seen[k].id))
			return 1;
	}
	return 0;
}

static int cg_read(const unsigned char *table, int i, struct cg_place *w, unsigned char *ready)
{
	const unsigned char *p = table + i * SLOT_SIZE;
	read_wstring(p, w->a, sizeof w->a);
	read_wstring(p + 0x18, w->b, sizeof w->b);
	return safe_read(p + CG_TYPE, w->v, sizeof w->v) && safe_read(p + CG_READY, ready, 1);
}

/* a guest: remembers the room; not while somebody is "not ready", who may be choosing something else */
static void cg_keep(const unsigned char *table)
{
	unsigned char type = 0, ready = 0;
	for (int i = 0; i < 8; i++)
		if (!safe_read(table + i * SLOT_SIZE + CG_TYPE, &type, 1) || !safe_read(table + i * SLOT_SIZE + CG_READY, &ready, 1) || (type == 0 && !ready))
			return;
	cg_kept = 1;
	for (int i = 0; i < 8; i++)
		cg_kept &= cg_read(table, i, &cg_was[i], &ready);
}

/* a guest, the go is out: the others start with the room as it was. 1 = this PC's says the same, 0 = it does not: another room, or
 * something was put back just now. Then nobody follows before the next look, when the lists have it (where players share a colour, the
 * game writes a nation into every list of that colour, 0x005B94A0) */
static int cg_hold(unsigned char *setup, unsigned char *table)
{
	struct cg_place now[8];
	unsigned char ready;
	int same = 1;
	if (!cg_kept || cg_backs >= CG_BACKS)
		return 0;
	for (int i = 0; i < 8; i++)
		if (!cg_read(table, i, &now[i], &ready) || now[i].v[0] != cg_was[i].v[0] || lstrcmpA(now[i].a, cg_was[i].a) || lstrcmpA(now[i].b, cg_was[i].b))
			return 0;
	for (int i = 0; i < 8; i++) {
		int other = 0;
		for (int k = 1; k < 6; k++)
			if (now[i].v[k] != cg_was[i].v[k])
				table[i * SLOT_SIZE + CG_TYPE + k] = cg_was[i].v[k], other = 1;
		if (!other)
			continue;
		same = 0, cg_backs++;
		*(int *)(setup + CG_LOOK) = 1;
		if (cg_mine(now[i].a))
			RQ_GAME(cg_push(table, (unsigned)i, 0));
		logline("LOBBY the others start with the room as it was in the countdown: what %s chose later is taken back", slot_who(now[i].a, now[i].b));
	}
	return same;
}

/* this PC, a guest, did not start with the others */
static void cg_follow(unsigned char *setup, unsigned char *table, DWORD now)
{
	int late[8], n = 0, mine = -1;
	if (!cg_runs || table[CG_READY] != CG_GO || !cg_hold(setup, table) || !cg_host_in) {
		cg_stuck = 0;
		return;
	}
	for (int i = 1; i < 8; i++) {
		const unsigned char *p = table + i * SLOT_SIZE;
		char a[48];
		read_wstring(p, a, sizeof a);
		if (p[CG_TYPE] != 0 || p[CG_READY] != 0 || !a[0])
			continue;
		late[n++] = i;
		if (cg_mine(a))
			mine = i;
	}
	if (!n) {
		cg_stuck = 0;
		return;
	}
	if (!cg_stuck)
		cg_stuck = now ? now : 1;
	if (now - cg_stuck < CG_FOLLOW_MS || cg_tries >= 3 || (cg_tries && now - cg_last < CG_AGAIN_MS))
		return;
	cg_tries++, cg_last = now;
	for (int k = 0; k < n; k++)
		table[late[k] * SLOT_SIZE + CG_READY] = 1;
	if (mine >= 0)
		RQ_GAME(cg_push(table, (unsigned)mine, 0));
	*(int *)(setup + CG_LOOK) = 1;
	logline("LOBBY the others have started, this PC had not (%s \"not ready\"): it follows", mine >= 0 ? "its own slot said" : "another player's slot said");
}

/* every lobby tick (lobby_tick, after slot_scan) */
static void cg_tick(void *self, void *setup, int opened_now, DWORD now)
{
	unsigned flags = 0;
	unsigned char *table = 0, b = 0;
	int look = 0;
	const char *how = "";
	if (opened_now || !setup) {
		for (int i = 0; i < 8; i++)
			cg_men[i].a[0] = cg_men[i].b[0] = 0;
		cg_host_in = cg_tries = cg_runs = cg_kept = cg_out = cg_backs = 0, cg_stuck = 0;
	}
	cg_open = setup != 0;
	if (!cg_enabled || !cg_push || !setup || !safe_read((char *)self + NETSYS_FLAGS, &flags, 4))
		return;
	cg_host = flags & 1;
	if (!safe_read(exe_base + RVA_SLOT_TABLE_PTR, &table, 4) || !safe_read(table + 7 * SLOT_SIZE + CG_READY, &b, 1) ||
	    !safe_read(table + CG_READY, &b, 1) || !safe_read((char *)setup + CG_LOOK, &look, 4))
		return;
	if (b < 2)
		cg_runs = cg_kept = cg_backs = cg_host_in = cg_tries = 0; /* no countdown: nothing of the last one counts in the next */
	else if (b < CG_GO)
		cg_runs = 1;
	if (!cg_host) {
		if (cg_runs && !(cg_out && b == CG_GO))
			cg_keep(table); /* the last time when the go comes in */
		cg_out = b == CG_GO;
		cg_follow(setup, table, now);
		return;
	}
	if (!cg_runs)
		cg_note(table);
	else if (b < CG_GO) {
		const struct cg_man *m = cg_gone(table, &how);
		if (m) {
			table[CG_READY] = 1;
			RQ_GAME(cg_push(table, 0, 0));
			*(int *)((char *)setup + CG_LOOK) = 1;
			logline("LOBBY start called off, %d s before the match: %s %s during the countdown", CG_GO - b, m->name, how);
		}
	}
}

/* at start-up (exe build checked): 1 = on */
static int cg_install(void)
{
	void *orig = 0;
	if (!cg_enabled) {
		logline("countdown fix off ([lobby] CountdownFix=0)");
		return 0;
	}
	/* the call posts a slot; the game's own call-off sets slot 0's ready byte to 1 and makes it; the "look again" mark */
	if (lf_seh2_at(0x0094ec40, 0x00aa5efa) && bytes_are(LF_EX(0x0094ec40) + 24, "83ec70") && bytes_are(LF_EX(0x005c3222), "0fb6c083f80c750e6a006a00e8") &&
	    bytes_are(LF_EX(0x005b712d), "6a006a00c6413a01e8") && bytes_are(LF_EX(0x005b44f3), "c786441f000001000000") &&
	    patch_call(CG_GO_CALL, CG_PUSH, (void *)cg_go, &orig)) {
		cg_push = (lt_push_fn)orig;
		logline("countdown fix on: as host, a player who leaves during the start countdown stops it; as a guest, this PC follows when the others "
		        "have started without it ([lobby] CountdownFix=1)");
		return 1;
	}
	logline("countdown fix NOT possible: unexpected code in the game");
	return 0;
}
