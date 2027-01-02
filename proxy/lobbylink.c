/* The connection to each player in the lobby, for the new menus (tools/ui/front_match.h). Included by netproxy.c after
 * lobbyrow.c, whose rows know which player stands in which place. Exported, only reads what the Steam link (steamlink.c)
 * measures anyway: nothing is sent, nothing of the game is touched, and what is not known is said to be not known.
 * Returns 0 while that player is still joining (his game has not posted his slot yet), else 1 and
 *   ms     the way there and back over Steam, thousandths of a second; -1 = not measured (no IRoN there, or no answer yet)
 *   lost   how many of the last 31 pings got no answer; the newest one is still under way and not counted; -1 = none sent
 *   quiet  seconds since the last sign of life of a player whose IRoN has answered before, else 0. Counted up to this
 *          PC's own last look at the link: a pause of this PC (a load, a dialog) is not the other player's silence. */
int __cdecl ronfix_link(int place, int *ms, int *lost, int *quiet)
{
	unsigned char *setup = 0;
	if (!ms || !lost || !quiet)
		return 1;
	*ms = -1, *lost = -1, *quiet = 0;
	if (place < 0 || place > 7 || !ls_thread || GetCurrentThreadId() != ls_thread || !safe_read(exe_base + RVA_SETUPWIN_PTR, &setup, 4) || !setup)
		return 1;
	const struct lr_row *r = lr_row_at(setup + LR_COMBOS + 4 * place);
	if (!lr_combo(setup, r))
		return 1;
	const struct lt_member *m = lr_member(r->id);
	if (m && m->state == LT_UNKNOWN && !m->posted)
		return 0;
	const struct sl_peer *p = lt_sl_peer(r->id);
	if (!p || !p->ready)
		return 1;
	if (p->pong_at)
		*ms = p->srtt ? (int)p->srtt : 1;
	if (p->seq > 1) {
		int n = p->seq > 32 ? 31 : (int)p->seq - 1;
		*lost = 0;
		for (int i = 1; i <= n; i++)
			*lost += !(p->answered >> i & 1);
	}
	if (p->heard_at) {
		int t = (int)(sl_next - 100 - p->heard_at);
		*quiet = t > 0 ? t / 1000 : 0;
	}
	return 1;
}
