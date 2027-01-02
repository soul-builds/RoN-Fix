/* ------------------------------------------------------------------ fix A waits for the dead one ([netfix] HoldReport=1, core v36)
 * Included by netproxy.c after reconnect.c (rc_look). The runs behind it: reverse/oos-recovery.md, "b1 again" and the variants of fix A's rule.
 *
 * Fix A reports a player who can still be heard but has sent no turn for 20 s. Seen between copies on 2026-12-26, five times of five: a
 * player dies, his last packages miss ONE of the others, who therefore stands still and sends no turns either, and fix A reported that
 * innocent one 0.1 to 0.2 s before the game itself took the dead one out (after 20 s of silence). With only two left one report is
 * enough: each side saw the other dropped and won alone.
 *
 * The rule: while another player Y is silent and still in the match, the report on X waits; when Y is out, or is heard again, X has his whole
 * time once more. It only ever holds this PC's own report back, so it needs nobody else, and it cannot take longer than
 * RH_MOST_MS of waiting for X in all. The time of a drop vote does not count: the game asks nobody for turns meanwhile, and the vote has
 * its own end. A player who is really gone is taken out by the game after 20 s of silence, whatever this does.
 * With two players in the match there is no Y: everything is as without it.
 *
 * What it cannot do: a report that is out stays out. When Y falls silent only after X was reported (or less than RH_SILENT_MS before), it is as
 * without this. */

#define RH_SILENT_MS RC_GONE_MS /* 6 s: a pulse comes every 4 s */
#define RH_MOST_MS 40000        /* never longer than this for one player in one wait */
#define RH_GAP_MS 2000          /* no question for this long: a vote was open, or this PC stood still */
#define RH_SETTLE_MS 1000       /* after such a gap the messages have to come in first, before anybody is called silent */

static int rh_enabled;
static struct {
	int player, ms;           /* who is waited for (+1, 0 = nobody) and the game's own count, both at the last question */
	DWORD asked, looked, gap; /* the last question; the last look at the table; when the last gap ended, 0 = none */
	unsigned waited, again;   /* ms waited for him without the gaps; at which of them his time began once more */
	int live, silent, hold, said;
} rh;

static void rh_reset(void)
{
	rh.player = 0;
}

/* asked at every pass of the wait loop: 1 = the report on this player has to wait */
static int rh_hold(int player, int ms, DWORD now)
{
	struct rc_view v;
	if (!rh_enabled || !exe_ok || player < 0 || player > 7)
		return 0;
	DWORD since = now - rh.asked;
	int more = ms - rh.ms - (int)since; /* the same wait: the game's count has gone on with the clock */
	int first = rh.player != player + 1 || ms < rh.ms || more > 500 || more < -500;
	rh.asked = now, rh.ms = ms;
	if (first)
		rh.player = player + 1, rh.waited = ms > 0 ? (unsigned)ms : 0, rh.again = 0, rh.gap = 0, rh.live = rh.silent = rh.hold = rh.said = 0;
	else if (since < RH_GAP_MS)
		rh.waited += since;
	else
		rh.gap = now ? now : 1;
	if (!first && now - rh.looked < RC_LOOK_MS)
		return rh.hold;
	rh.looked = now;
	if (!rc_look(&v) || !v.live[player] || player == v.local)
		return rh.hold = 0;
	if (rh.gap && now - rh.gap >= RH_SETTLE_MS)
		rh.gap = 0;
	int live = 0, silent = 0;
	for (int i = 0; i < 8; i++) {
		if (!v.live[i] || i == player || i == v.local)
			continue;
		int age = (int)(now - v.heard[i]);
		live |= 1 << i;
		if (rh.gap || age < 0) /* cannot be said now (< 0: the network DLL has armed its time-outs again, now + 20 s) */
			silent |= rh.silent & 1 << i;
		else if (age >= RH_SILENT_MS)
			silent |= 1 << i;
	}
	if ((rh.live & ~live) || (rh.silent & ~silent)) /* one of them is out, or heard again */
		rh.again = rh.waited ? rh.waited : 1;
	rh.live = live, rh.silent = silent;
	rh.hold = rh.waited < RH_MOST_MS && (silent || (rh.again && rh.waited - rh.again < (unsigned)report_ms));
	return rh.hold;
}

/* does fix A report this player now? */
static int rh_due(int player, int ms, DWORD now, int repairing)
{
	int held = rh_hold(player, ms, now);
	if (report_ms <= 0 || ms < report_ms)
		return 0;
	if (held && !rh.said) {
		rh.said = 1;
		logline("fix A: no turn data from player %d for %d ms, but the report waits: silent players %02x, his time began again at %u ms", player, ms,
		        (unsigned)rh.silent, rh.again);
	}
	return !repairing && !held;
}
