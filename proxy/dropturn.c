/* ------------------------------------------------------------------ a dropped player leaves the match at the same turn on every PC
 * Included by netproxy.c after oosfix.c. How it was found and proven: reverse/oos-recovery.md, section 7.
 *
 * The mistake: when a player is dropped, the PCs bring his last packages in line and note the number of the last one anybody has. The
 * drop is then due when that number is below ... Game::frame, a number of FRAMES, while packages are numbered by TURNS (process_drops,
 * 0x959910). So it is due at once, and every PC carries it out at its own next turn. When the PCs do not stand at the same turn, the
 * player leaves at different moments and the PC that is behind never runs his last packages: out of sync. In 21 recorded drops the 10
 * with the PCs two turns apart went out of sync, the 11 with the PCs level did not, and those dropped him two turns after his last package.
 *
 * Now, in a match whose players all have IRoN with this rule ([match] DropTurn=1, said in the lobby as rules 8, gameswitch.c): the drop is
 * carried out at the turn "his last package + 3" everywhere. A PC that is behind first runs the packages it has, as the others did, passes
 * him over for two turns, as the others did, and then drops him, as the others do.
 *   - Why 3, and not the 2 of the plain game's level PCs: every PC must have him in its list of drops by then. None gets through the turn
 *     "last + 1" before he is lost for it too: it waits at his slot. But he may be lost inside process_need_syncs 0x959AB0, while another's
 *     packages are exchanged: the vote window has been dealt with by then, check_for_drop 0x95A090 passes a slot that is only waiting for
 *     its vote, and when no slot comes after his the vote opens in the turn "last + 2", where its head has gone by: at the first slot of
 *     that turn at the latest (his own still counts, 0x6EDB90), and the window holds the turn until it is decided (0x959C29).
 *     So before the head of "last + 3" he is in the list on every PC, and before the head of "last + 2" perhaps only on some.
 *   - Until then the entry is only hidden from process_drops (dt_drops): its number is the game's own "not known yet" (0xFFFFFFF) while
 *     process_drops runs, and is put back after. The player stays in the list, so the turn loop goes on taking his packages (Player::
 *     is_connection 0x6EDB90) and never waits for one that is missing (check_for_drop 0x95A090).
 *   - A drop is kept back only while there is something of his to do at this turn (dt_due): his package of this very turn lies unread, or this is
 *     one of the two turns after the last. In every other case it is carried out at once, as in the original game. So it ends after at most the
 *     packages in his store (20) and two turns, whatever is missing; a package whose turn has passed is never met by the loop,
 *     which would end the match over it (0x93F8B6).
 *   - What he still sends himself after the others have lost him is not taken any more (dt_late), also after the drop: one PC could hear him longer
 *     than the rest, and run a package the others do not know of; and after the drop nobody runs them, until 20 fill his store and
 *     the game ends the match (0x952880). What the others pass on of his is taken as ever.
 *   - A player who resigned or was defeated in turn R, at or before his last package: counted from R, so the drop comes at "R + 3". From the
 *     moment a PC has run R it takes no more packages of his (0x93FCD0), so the last one it has is not the same on every PC, and nobody can
 *     bring it in line. R is the same everywhere: the marks come from his own order in his package (Player::resign 0x6EDCB0) or from the
 *     defeat of his nation in the simulation (Player::lose 0x6EE250), and every PC looks once a turn, at its head (dt_look). A PC that is behind
 *     runs R first, at the turn the others did, and then counts from it too. Nobody waits for his packages any more, so the others may notice
 *     at different turns that he is lost; but where the original game drops him at one turn X everywhere, this does so at X or R + 3, whichever is later.
 *     R long ago: at once, as in the original game. (The drop is not without effect then: Leader::defeat 0x6ECB00 notes a
 *     frame before it looks whether the nation has ended.)
 *   - A second player lost while the packages of the first are being exchanged (process_need_syncs 0x959AB0): the game brings his in line too,
 *     but he is not in the list of drops yet, so his number is never noted and the game never drops him: his nation stands idle. Here the
 *     number is taken from his store as the game does it, when he is in the list and no exchange is due any more. The plain game keeps such
 *     a match together, so this must never come at two different turns: that is what the 3 is for. Not when he had resigned or was defeated: no PC
 *     waits for him then, so nothing says that all have him in the list by "R + 3". He stays as the game leaves him, never dropped.
 *   - A PC that lacks his last package for good notes a smaller number and drops him earlier: out of sync, as in the original game, and the game's
 *     recovery takes over. Nobody waits.
 * In every other match (dt_match = 0) the game's own function is called and nothing else is done. A recording holds the drop as an order at
 * the turn it was carried out (0x50), so it plays back right with any IRoN and with none; process_drops does not run in a playback. */

#define RVA_DROPS 0xaae41c      /* 0xEAE41C: DropControl's list of decided drops: count; +0xC the entries: player, number of his last package, choice */
#define RVA_DROP_PENDING 0xaae400 /* 0xEAE400: players lost, not voted on yet: count; +0xC the slots */
#define DT_FLAGS 0x74           /* Player::flags in the game's player table; the turn loop takes his packages when 1 is set and none of 8, 0xD0, 0x100 (0x93F4B9) */
#define DT_UNKNOWN 0xfffffff    /* the number before the packages have been brought in line */
#define DT_CALL 0x53f36e        /* 0x93F36E in CommandManager::process_turn: the only call of process_drops */
#define DT_PROCESS_DROPS 0x5598b0
#define GS_RULES_DROP 8         /* what a PC with this rule says in the lobby in place of GS_RULES (gameswitch.c): the same fixes and this rule. Compared
                                 * exactly, so it is never mixed with a PC that has it switched off or an older IRoN. (5 = GS_RULES, no way starts off the map; 6 was this
                                 * rule without that, 7 this rule without the turn in which a player resigned, both in test versions only.) */

#define DT_AFTER 3              /* the drop comes so many turns after his last package (above). Another number needs another GS_RULES_DROP once this is released */

static int dt_enabled;          /* [match] DropTurn */
static int dt_ready;            /* the call is ours: this PC can play by the rule, and says so in the lobby (gs_number) */
static int dt_match;            /* this match was agreed on with the rule (gs_needed) */
static void *dt_orig;
static unsigned dt_said;        /* bit = slot: the log has told that his drop is kept back */
static unsigned dt_gone;        /* ... he has been dropped in this match */
static unsigned dt_told;        /* ... the log has told that his own packages are not taken */
static int dt_out[8];           /* the turn at whose head he was first seen to have resigned or to be defeated, one after it happened; 0 = he is in the match */
static int gs_in_rules(void);   /* gameswitch.c: IRoN's rules are the ones in memory */

static int dt_on(void) { return dt_match && dt_ready && exe_ok && gs_in_rules(); }

/* May this drop be carried out at the head of turn `turn`? fifo = the player's packages (PackageFifo: the first entry, the next one to run, how many
 * entries, how many of them have not run; the entries). *last = the number of his last package; one that came later than the game counted
 * them raises it. (Taking a package out cuts "how many entries" down to 3, 0x9528D0, also when more than 3 have not run: they are all still there,
 * and the last entry stays the last.) runs = the turn loop takes his packages: not once he has resigned in one of them. */
static int dt_due(const unsigned char *fifo, int *last, int turn, int runs)
{
	int f[4], e[3];
	if (!safe_read(fifo, f, sizeof f) || f[0] < 0 || f[0] >= PKG_IN_FIFO || f[1] < 0 || f[1] >= PKG_IN_FIFO || f[2] < 0 || f[2] > PKG_IN_FIFO || f[3] < 0 || f[3] > PKG_IN_FIFO)
		return 1;
	for (int k = 0; k < f[2]; k++) {
		if (!safe_read(fifo + 0x10 + (f[0] + k) % PKG_IN_FIFO * PKG_SIZE, e, 4))
			return 1;
		if (e[0] > *last)
			*last = e[0];
	}
	if (*last - turn > PKG_IN_FIFO)
		return 1; /* no such number can be right */
	if (!runs || !f[3])
		return turn >= *last + DT_AFTER; /* all have run: the turns without him */
	return !safe_read(fifo + 0x10 + f[1] * PKG_SIZE, e, sizeof e) || !e[2] || e[0] != turn; /* the loop would take this one now, or never */
}
/* the list of drops: how many, and the entries; 0 = none, or not as it must be */
static int dt_list(int **entries)
{
	int n = 0;
	if (!safe_read(exe_base + RVA_DROPS, &n, 4) || n < 1 || n > 8 || !safe_read(exe_base + RVA_DROPS + 12, entries, 4) || !*entries || !readable(*entries, 12 * n))
		return 0;
	return n;
}
/* is player p in this list of slots (RVA_DROP_PENDING, RVA_NEED_SYNCS)? */
static int dt_in(unsigned rva, int p)
{
	int n = 0, *slots = 0;
	if (!safe_read(exe_base + rva, &n, 4) || n < 1 || n > 8 || !safe_read(exe_base + rva + 12, &slots, 4) || !slots || !readable(slots, 4 * n))
		return 0;
	for (int k = 0; k < n; k++)
		if (slots[k] == p)
			return 1;
	return 0;
}
/* once a turn: who has resigned (0x40), left (0x10) or been defeated (0x80) since the last one */
static void dt_look(int turn)
{
	unsigned char *game = 0;
	unsigned flags;
	if (!safe_read(exe_base + RVA_PLAYERS_PTR, &game, 4) || !game)
		return;
	for (int p = 0; p < 8; p++)
		if (!dt_out[p] && safe_read(game + p * PLAYER_STRIDE + DT_FLAGS, &flags, 4) && (flags & 0xd0))
			dt_out[p] = turn;
}
/* in place of process_drops, at the head of every turn */
static void __cdecl dt_drops(void)
{
	int number[8], last[8], at[8], *e = 0, turn = 0, n = 0;
	unsigned held = 0, due = 0, flags;
	unsigned char *game = 0;
	if (dt_on() && safe_read(exe_base + RVA_CUR_FRAME, &turn, 4))
		dt_look(turn), n = dt_list(&e);
	for (int k = 0; k < n; k++) {
		int p = e[3 * k];
		if (p < 0 || p > 7 || ((held | due) >> p & 1) || !safe_read(exe_base + RVA_PLAYERS_PTR, &game, 4) || !game ||
		    !safe_read(game + p * PLAYER_STRIDE + DT_FLAGS, &flags, 4))
			continue;
		int missed = e[3 * k + 1] == DT_UNKNOWN;
		if (missed && dt_in(RVA_NEED_SYNCS, p))
			continue; /* his packages are still to be brought in line */
		last[p] = missed ? 0 : e[3 * k + 1]; /* they are, and the game has missed to note the number: the highest there is */
		int now = dt_due(exe_base + RVA_PACKAGES + p * PKG_FIFO, &last[p], turn, (flags & 0x1d9) == 1);
		at[p] = last[p] + DT_AFTER;
		if (dt_out[p] && dt_out[p] - 1 <= last[p]) { /* he was out of it before his packages ended: they do not count, the turn he went out does */
			if (missed)
				continue;
			at[p] = dt_out[p] - 1 + DT_AFTER, now = turn >= at[p];
		}
		number[p] = e[3 * k + 1];
		e[3 * k + 1] = !now ? DT_UNKNOWN : missed ? last[p] : number[p];
		if (now) {
			due |= 1u << p;
			continue;
		}
		if (!(dt_said >> p & 1))
			logline("DROP: player %d leaves the match at turn %d, as on every PC: this one is at turn %d and runs what it has of him first", p + 1, at[p], turn);
		dt_said |= 1u << p, held |= 1u << p;
	}
	((void(__cdecl *)(void))dt_orig)();
	if (!(held | due))
		return;
	n = dt_list(&e); /* the others have gone: the entries have moved */
	for (int k = 0; k < n; k++) {
		int p = e[3 * k];
		if (p < 0 || p > 7)
			continue;
		if (held >> p & 1)
			e[3 * k + 1] = number[p];
		due &= ~(1u << p);
	}
	for (int p = 0; p < 8; p++)
		if (due >> p & 1)
			logline("DROP: player %d has left the match at turn %d; the last package anybody has of him is %d%s%s", p + 1, turn, last[p],
			        at[p] == last[p] + DT_AFTER ? "" : ", but he had resigned or was defeated before it", turn == at[p] ? "" : ": at once, as in the original game");
	dt_said &= ~due, dt_gone |= due;
}
/* w_pop: 1 = a package that a player sends himself although the others have lost him already */
static int dt_late(const unsigned char *b, unsigned len, const unsigned char *sender)
{
	unsigned char *game = 0, *peer = 0;
	int *e = 0;
	if (!dt_on() || len < 8 || (b[0] & 0xbf) != 7 || b[5] > 7 || !safe_read(exe_base + RVA_PLAYERS_PTR, &game, 4) || !game)
		return 0;
	int p = b[5], gone = dt_gone >> p & 1;
	for (int i = 0; i < 8; i++)
		if (!safe_read(game + i * PLAYER_STRIDE + PLAYER_PEER_OFF, &peer, 4) || peer == sender)
			return 0; /* somebody who still plays: his own, or one he passes on */
	for (int k = 0, n = gone ? 0 : dt_list(&e); k < n; k++)
		gone |= e[3 * k] == p;
	if (!gone && !dt_in(RVA_DROP_PENDING, p))
		return 0;
	if (!(dt_told >> p & 1))
		logline("DROP: package %d of player %d comes from himself after the others have lost him: not taken, nor any later one", *(const int *)(b + 1), p + 1);
	dt_told |= 1u << p;
	return 1;
}
/* a new session is being set up: agreed = every player said in the lobby that he plays by the rule */
static void dt_session(int agreed)
{
	dt_match = agreed && dt_ready, dt_said = dt_gone = dt_told = 0;
	for (int p = 0; p < 8; p++)
		dt_out[p] = 0;
	if (dt_match)
		logline("DROP: a player who is dropped leaves this match at the same turn on every PC (every player has IRoN's rules %d)", GS_RULES_DROP);
}

static int dt_abs(unsigned rva, unsigned target) { return *(unsigned char **)(exe_base + rva) == exe_base + target; }
/* the code this was read from, with the addresses of the lists and stores that are used here */
static int dt_code(void)
{
	return readable(exe_base + 0x53f360, 0x200) && bytes_are(exe_base + 0x53f369, "e8d2aa0100e83da50100b9") && dt_abs(0x53f374, RVA_CUR_FRAME - 0x24) &&
	       bytes_are(exe_base + 0x53f378, "e8a30d0000") &&
	       bytes_are(exe_base + 0x53f520, "e81ba90100e886a5010083bf") && dt_abs(0x53f52c, RVA_PACKAGES + 12) && bytes_are(exe_base + 0x53f530, "00741b6987") &&
	       dt_abs(0x53f535, RVA_PACKAGES + 4) && bytes_are(exe_base + 0x53f539, "180200008d80") && dt_abs(0x53f53f, RVA_PACKAGES + 0x10) &&
	       bytes_are(exe_base + 0x53f543, "03c78945e80f85a0020000") && bytes_are(exe_base + 0x53f54e, "56e83cab010085c00f8504050000") &&
	       readable(exe_base + DT_PROCESS_DROPS, 0x80) && bytes_are(exe_base + 0x5598b0, "558bec64a1000000006aff68") && bytes_are(exe_base + 0x5598ce, "8b15") &&
	       dt_abs(0x5598d0, RVA_DROPS) && bytes_are(exe_base + 0x5598df, "8b35") && dt_abs(0x5598e1, RVA_DROPS + 12) && bytes_are(exe_base + 0x55990b, "a1") &&
	       dt_abs(0x55990c, RVA_PLAYERS_PTR) && bytes_are(exe_base + 0x559910, "8b80500500003b47040f8e6e010000");
}
/* at start-up, on the game's main thread, before gs_init (which tells the lobby) */
static void dt_init(void)
{
	dt_ready = dt_match = 0;
	if (!dt_enabled || !exe_ok)
		return;
	if (!of_enabled)
		logline("DROP: the same turn on every PC: not possible with [match] DropPackages=0, which brings his packages in line");
	else if (!dt_code() || !patch_call(DT_CALL, DT_PROCESS_DROPS, (void *)dt_drops, &dt_orig))
		logline("DROP: the same turn on every PC: not possible, unexpected code in the turn loop or the drop; nothing was changed");
	else
		dt_ready = 1;
}
