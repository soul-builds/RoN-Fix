/* A changed room reaches the others by itself (core v36, 2026-12-24; user: "The current lobby is slow as hell").
 * Included by netproxy.c after nukes.c; as_tick runs in lobby_tick, on the game's main thread.
 *
 * In an online room the game keeps every change of a list or a check box on this PC until its player presses Apply Changes, host and guest
 * alike; until then the ready box is dead too, without a word why. The room looks slow, and players start with rules nobody has seen. What the
 * button does is five calls (0x005C6081, the only place), made here as soon as a change waits: the first at once, further ones together, at
 * most one a second and 20 in a minute. (In one player's log of a month the service took 17 changes within five seconds and refused none: its
 * refusals were all for joining rooms and asking for the list.) What goes out is what the button would have sent, in the game's own order, so
 * players without IRoN see nothing new, and the button stays.
 * Never while a list is open (what is sent also redraws the window), never in the start countdown, never in a match set up alone, and never for a
 * guest whose place is gone (as_seated).
 *
 * One change marks nothing as waiting: a rule that gives every place its team (Barbarians, Survival of the Fittest) is worked out by every PC on its
 * own (0x005B94A0). A guest who has sent their row before is still known to the service with the old team, and the service's word goes over the
 * host's own: the host showed "1 v 0" until that guest sent something again, their ready mark at the latest (seen between copies, 2026-12-27). So a
 * guest whose own team is not the one last sent or received sends their row, as their next change would have done anyway (as_team_unsent).
 * Nor in the second after the room's data went to the service for another reason (a player came, the map's seed): the service sends that data back,
 * and it put a place that had just been opened back to closed for a moment. The next word to the list of rooms went out in it: the room showed the
 * place open, the list said full, and nobody could join until the next change (seen twice between copies, 2026-12-29).
 * [lobby] AutoSend=1; 0 = only the button. */

enum { AS_WAITS_AT = 0x33ac /* 8 players' bytes, then the game's: something waits */, AS_COMBOS_AT = 0x20bc, AS_COMBOS = 78, AS_GAP_MS = 1000, AS_MANY = 20, AS_MINUTE = 60000,
       AS_LONG_MS = 3000, AS_REFUSED_MS = 10000, AS_TEAM_MS = 150, AS_TEAM_TRIES = 3, AS_ECHO_MS = 1000 };
/* the button's code: the players' changes, the number of places, the game's changes, the two lists of what is marked as changed */
static const char as_button[] = "8bcfe8d885feff8bcfe8c12300008bcfe89a85feff8bcfe8b35dffff8bcfe83c5dffff";
typedef void(THISCALL *as_fn)(void *);
static as_fn as_call[5];
static int as_on;
static DWORD as_sent[AS_MANY], as_quiet_until; /* a ring of the last sends; after a refusal nothing goes out by itself for a while */
static int as_n, as_logged;
static volatile DWORD as_told; /* the room's data last went to the service (any thread); 0 = not yet */
static void *as_kept; /* the window whose change was last kept back: one line in the log for it */
static const unsigned char *const *as_table_pp; /* exe 0x00C0622C: -> the room's record (tests point it at their own) */
static DWORD as_team_since; /* this guest's team has not been sent since then; 0 = it has */
static int as_team_tries;   /* sends that did not help: no endless repeating */

/* may something go out now? Pure: the times of the last sends decide. */
static int as_may(DWORD now)
{
	DWORD last = as_n ? now - as_sent[(as_n - 1) % AS_MANY] : AS_MINUTE;
	if (as_quiet_until && (int)(now - as_quiet_until) < 0)
		return 0;
	as_quiet_until = 0;
	if (last < AS_GAP_MS || (as_told && (int)(now - as_told) < AS_ECHO_MS))
		return 0;
	return as_n < AS_MANY || now - as_sent[as_n % AS_MANY] >= AS_MINUTE || last >= AS_LONG_MS;
}
static void as_posted(void) { as_told = GetTickCount() | 1; }
static void as_refused(void) { as_quiet_until = (GetTickCount() + AS_REFUSED_MS) | 1; } /* the service said no (any thread) */

/* Is this PC the host, or a guest whose place in the room is still theirs? What the button does writes the window's whole row over the room's
 * record, its kind too (0x005AE430). A change that waited while the host's Boot arrived therefore took the boot back: the window stayed, and the
 * host's place, open by then, became one taken by nobody until that guest left (between copies, 2026-12-25). So: only from a place that has this
 * PC's id and is not booted (7), open (4) or closed (5). 0 = no, 1 = the host, 2 + k = a guest in place k. */
static int as_seated(void)
{
	const char *me = 0;
	for (int k = 0; k < 8; k++) {
		DWORD f = 0;
		if (!seen[k].ptr || !safe_read(seen[k].ptr + PEER_FLAGS, &f, 4) || !(f & 4))
			continue;
		if (f & 1)
			return 1;
		me = seen[k].id;
	}
	for (int i = 0; me && me[0] && i < 8; i++)
		if (!lstrcmpA(slots[i].a, me))
			return slots[i].v[4] != 7 && slots[i].v[4] != 4 && slots[i].v[4] != 5 ? 2 + i : 0;
	return 0;
}

/* Is the team in place k's record (+0x37 of its 0x3b bytes) another than the one last sent or received (the same bytes from +0xa87 on, which is what
 * the game itself compares before it sends, 0x0094EC40), and that for a moment already? 0xff there = none was, and the host's own counts. */
static int as_team_unsent(int k, DWORD now)
{
	const unsigned char *table = 0;
	unsigned char is, was;
	if (!as_table_pp || !safe_read(as_table_pp, &table, 4) || !table || !safe_read(table + 0x3b * k + 0x37, &is, 1) || !safe_read(table + 0x3b * k + 0xa87 + 0x37, &was, 1) || is == was || was == 0xff) {
		as_team_since = 0, as_team_tries = 0;
		return 0;
	}
	if (!as_team_since)
		as_team_since = now | 1;
	return as_team_tries < AS_TEAM_TRIES && (int)(now - as_team_since) >= AS_TEAM_MS;
}

/* 1 = a change was sent */
static int as_tick(unsigned char *setup, DWORD now)
{
	unsigned char mode = 0, waits[9], *combo[AS_COMBOS];
	int any = 0, seat, team = 0;
	if (!as_on || !setup || !safe_read(setup + 0x1f24, &mode, 1) || (mode & 2) || !safe_read(setup + AS_WAITS_AT, waits, sizeof waits))
		return 0;
	for (int i = 0; i < 9; i++)
		any |= waits[i];
	seat = as_seated();
	if (!any && seat >= 2)
		any = team = as_team_unsent(seat - 2, now);
	if (!any || td_countdown() || !as_may(now) || !safe_read(setup + AS_COMBOS_AT, combo, sizeof combo))
		return 0;
	for (int i = 0; i < AS_COMBOS; i++)
		if (ml_open(combo[i]))
			return 0;
	if (!seat) {
		if (as_kept != setup && as_logged++ < 20)
			logline("LOBBY a change is not sent: this PC has no place in the room (any more)");
		as_kept = setup;
		return 0;
	}
	as_kept = 0;
	as_sent[as_n % AS_MANY] = now, as_n = as_n + 1 < 2 * AS_MANY ? as_n + 1 : AS_MANY;
	if (team)
		as_team_tries++, setup[AS_WAITS_AT + seat - 2] = 1; /* the button's code sends the rows that are marked, and of them what differs */
	for (int i = 0; i < 5; i++)
		RQ_GAME(as_call[i](setup));
	if (as_logged++ < 20)
		logline("LOBBY a change sent by itself (%s)", team ? "this player's team, after a new team rule" : waits[8] ? "the game's settings" : "a player's");
	return 1;
}

static void as_install(const char *ini)
{
	const unsigned char *at = LF_EX(0x005c6081);
	as_on = 0;
	if (!exe_ok || (int)GetPrivateProfileIntA("lobby", "AutoSend", 1, ini) != 1)
		return;
	if (!bytes_are(at, as_button)) {
		logline("LOBBY changes are NOT sent by themselves: the Apply Changes button is not as expected");
		return;
	}
	for (int i = 0; i < 5; i++) /* 8B CF, E8 <distance>: seven bytes each */
		as_call[i] = (as_fn)(at + 7 * i + 7 + *(const int *)(at + 7 * i + 3));
	as_table_pp = (const unsigned char *const *)(const void *)(exe_base + RVA_SLOT_TABLE_PTR);
	as_on = 1;
	logline("LOBBY changes are sent by themselves ([lobby] AutoSend=1): the first at once, then at most one a second");
}
