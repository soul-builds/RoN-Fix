/* Unit tests for dropturn.c: a dropped player leaves the match at the same turn on every PC. Included by thunk_test.c after oosfix_tests.c, whose
 * three pretended PCs are used here too (oft_room). Below is the plain game's turn (0x93EF10), its drops (0x9598B0) and its store of
 * packages (0x9528D0), written down again from their code. Every PC runs it by itself, waits where the game waits, and keeps a sum of everything
 * that happened in its order: PCs with the same sum are in sync. With the rule off the model must do what the 21 recorded drops show. */

#define DTT_LIST 0xaae41c    /* 0xEAE41C: the drops: count, ..., +0xC the entries {player, number, choice} */
#define DTT_PENDING 0xaae400 /* 0xEAE400: lost, not voted on yet */
#define DTT_START 90         /* the turn a pretended match begins at */
#define DTT_END 125          /* ... and the one everybody has to reach */
#define DTT_FRAMES 5         /* frames in a turn */
#define DTT_NEVER 0

static struct dtt_pc {
	int at, within, ended; /* the slot its turn loop stands at; 1 = within a turn; 1 = the game's error over a package with the wrong number */
	int left[8], without[8]; /* the turn the player was dropped at; turns run without him */
	unsigned sum;
	int list[2][24], which;
	int pend[8], inside, voted[8]; /* lost, not voted on yet; 1 = he was lost inside the slot's process_need_syncs; the turn the vote opened in */
} dtt[3];
static int dtt_slot[3], dtt_k, dtt_calls, dtt_moves, dtt_resign, dtt_seen[24];
static int dtt_who, dtt_beaten; /* only this slot resigns (-1 = whoever has a package of that number); the turn in which the nation of dtt_who is defeated */

static void dtt_note(int a, int b, int c)
{
	unsigned v[3] = {(unsigned)a, (unsigned)b, (unsigned)c};
	for (int i = 0; i < 3; i++)
		dtt[dtt_k].sum = (dtt[dtt_k].sum ^ v[i]) * 16777619u;
}
static int *dtt_at(int k, unsigned rva) { return (int *)(oft[k].img + rva); }
static unsigned short *dtt_flags(int k, int s) { return (unsigned short *)(oft[k].players + s * PLAYER_STRIDE + 0x74); }

/* process_drops: every player whose number is below the frame */
static void __cdecl dtt_process_drops(void)
{
	struct dtt_pc *p = &dtt[dtt_k];
	int *n = dtt_at(dtt_k, DTT_LIST), *e = *(int **)dtt_at(dtt_k, DTT_LIST + 12), turn = *dtt_at(dtt_k, OFT_TURN);
	dtt_calls++;
	for (int i = 0; i < 24; i++)
		dtt_seen[i] = e[i];
	for (int who = 0; who < 8; who++) {
		int i = 0;
		while (i < *n && e[3 * i] != who)
			i++;
		if (i == *n || turn * DTT_FRAMES <= e[3 * i + 1])
			continue;
		p->left[who] = turn;
		dtt_note(turn, who, 1000 + e[3 * i + 2]); /* also after a resignation: Leader::defeat is not without effect then */
		if (e[3 * i + 2] != 3)
			*dtt_flags(dtt_k, who) |= 0x10;
		else if (!(*dtt_flags(dtt_k, who) & 0x80))
			*dtt_flags(dtt_k, who) &= 0xffeb; /* the computer plays on */
		for (--*n; i < *n; i++)
			for (int c = 0; c < 3; c++)
				e[3 * i + c] = e[3 * i + 3 + c];
	}
	if (dtt_moves) {
		int *to = p->list[p->which ^= 1];
		for (int i = 0; i < 24; i++)
			to[i] = e[i], e[i] = -1;
		*(int **)dtt_at(dtt_k, DTT_LIST + 12) = to;
	}
}
/* the game takes a package when it is the next one, and none of a player who has resigned or was defeated (0x93FCD0) */
static void dtt_give(int k, int s, int number)
{
	int *h = dtt_at(k, OFT_FIFO + s * 0x29f0), *taken = dtt_at(k, OFT_TAKEN + 4 * s);
	if (number != *taken + 1 || (*dtt_flags(k, s) & 0x1d0))
		return;
	int *e = (int *)((unsigned char *)h + 0x10 + (h[0] + h[2]) % 20 * 0x218);
	e[0] = number, e[1] = s, e[2] = 1, *(short *)(e + 4) = 1;
	h[2]++, h[3]++, *taken = number;
}
static int dtt_lost(int k, int s)
{
	int in = 0;
	for (int i = 0; i < *dtt_at(k, DTT_PENDING); i++)
		in |= (*(int **)dtt_at(k, DTT_PENDING + 12))[i] == s; /* check_for_drop passes him before the vote too */
	for (int i = 0; i < *dtt_at(k, DTT_LIST); i++)
		in |= (*(int **)dtt_at(k, DTT_LIST + 12))[3 * i] == s;
	return in;
}
/* process_need_syncs at a slot: the vote on those who were lost before it, and their entries. (Their packages have been exchanged already: no number.) */
static void dtt_vote(int k, int turn)
{
	int *lost = dtt_at(k, DTT_PENDING), *n = dtt_at(k, DTT_LIST), *e = *(int **)dtt_at(k, DTT_LIST + 12);
	if (dtt[k].inside) {
		dtt[k].inside = 0;
		return;
	}
	for (int i = 0; i < *lost; i++, ++*n) {
		int who = (*(int **)dtt_at(k, DTT_PENDING + 12))[i];
		e[3 * *n] = who, e[3 * *n + 1] = 0xfffffff, e[3 * *n + 2] = 3, dtt[k].voted[who] = turn;
	}
	*lost = 0;
}
/* the turn loop at slot s, in turn `turn`: 1 = goes on, 0 = waits, -1 = the match ends over a wrong number */
static int dtt_take(int k, int s, int turn)
{
	unsigned flags = *dtt_flags(k, s);
	int *h = dtt_at(k, OFT_FIFO + s * 0x29f0);
	if (!(flags & 1) || (flags & 0x1d8) || (!*(void **)(oft[k].players + s * PLAYER_STRIDE + PLAYER_PEER_OFF) && !dtt_lost(k, s)))
		return 1;
	dtt_vote(k, turn);
	for (int j = 0; j < 3; j++)
		if (dtt_slot[j] == s) /* one of the three: his package of this turn went out when he began the turn before */
			return dtt[j].ended || *dtt_at(j, OFT_TURN) >= turn;
	if (h[3]) {
		int *e = (int *)((unsigned char *)h + 0x10 + h[1] * 0x218);
		if (e[0] != turn || !e[2])
			return -1;
		h[3]--, h[1] = (h[1] + 1) % 20;
		for (; h[2] > 3; h[2]--)
			h[0] = (h[0] + 1) % 20;
		dtt_note(turn, s, e[0]), e[2] = 0;
		if (e[0] == dtt_resign && (dtt_who < 0 || dtt_who == s))
			*dtt_flags(k, s) |= 0x50;
		return 1;
	}
	if (!dtt_lost(k, s))
		return 0;
	dtt[k].without[s]++;
	return 1;
}
/* PC k plays until it has to wait or stands at the head of turn DTT_END. 1 = it got somewhere */
static int dtt_go(int k)
{
	struct dtt_pc *p = &dtt[k];
	int moved = 0, *turn = dtt_at(k, OFT_TURN);
	exe_base = oft[k].img, dtt_k = k;
	while (!p->ended) {
		if (!p->within) {
			if (*turn >= DTT_END)
				break;
			dt_drops();
			++*turn, p->within = 1, p->at = 0, moved = 1; /* its own package goes out */
		}
		for (int r; p->at < 8; p->at++, moved = 1)
			if ((r = dtt_take(k, p->at, *turn - 1)) <= 0) {
				p->ended = r < 0;
				return moved || r < 0;
			}
		p->within = 0;
		if (dtt_who >= 0 && *turn - 1 == dtt_beaten)
			*dtt_flags(k, dtt_who) |= 0x80; /* in the frames of this turn, on every PC */
	}
	return moved;
}
/* everybody plays until nobody can go on: how many have come through */
static int dtt_run(void)
{
	int moved, there = 0;
	do {
		moved = 0;
		for (int k = 0; k < 3; k++)
			moved |= dtt_go(k);
	} while (moved);
	for (int k = 0; k < 3; k++)
		there += !dtt[k].ended && *dtt_at(k, OFT_TURN) >= DTT_END;
	return there;
}
/* the others have lost `who` and voted: PC k has his packages up to upto[k] by then */
static void dtt_drop(int who, const int *upto)
{
	for (int k = 0; k < 3; k++) {
		*(void **)(oft[k].players + who * PLAYER_STRIDE + PLAYER_PEER_OFF) = 0;
		for (int i = DTT_START; i <= upto[k]; i++)
			dtt_give(k, who, i);
		int *n = dtt_at(k, DTT_LIST), *e = *(int **)dtt_at(k, DTT_LIST + 12) + 3 * *n;
		e[0] = who, e[1] = *dtt_at(k, OFT_TAKEN + 4 * who), e[2] = 3, ++*n;
	}
}
/* a match of three PCs and one or two others (b < 0: one), who are lost later; have = the last package of theirs each PC has got */
static void dtt_match(int on, int a, const int *ha, int b, const int *hb)
{
	int all[5], n = 0;
	for (int s = 0; n < 3; s++)
		if (s != a && s != b)
			dtt_slot[n] = all[n] = s, n++;
	all[3] = a, all[4] = b;
	oft_room(all, b < 0 ? 4 : 5);
	zero(dtt, sizeof dtt), dtt_calls = 0, dtt_moves = 0, dtt_resign = dtt_beaten = DTT_NEVER, dtt_who = -1;
	dt_match = on, dt_said = dt_gone = 0, zero(dt_out, sizeof dt_out);
	for (int k = 0; k < 3; k++) {
		zero(oft[k].img + DTT_PENDING, 0x40);
		*(int **)dtt_at(k, DTT_LIST + 12) = dtt[k].list[0], *(int **)dtt_at(k, DTT_PENDING + 12) = dtt[k].pend;
		*dtt_at(k, OFT_TURN) = DTT_START;
		for (int s = 0; s < 8; s++)
			*dtt_at(k, OFT_TAKEN + 4 * s) = DTT_START - 1;
		for (int i = DTT_START; i <= ha[k]; i++)
			dtt_give(k, a, i);
		for (int i = DTT_START; b >= 0 && i <= hb[k]; i++)
			dtt_give(k, b, i);
	}
}
/* he is lost while the packages of another are being exchanged, inside the slot every PC stands at. The PCs in `mask` have still to vote on him; on the
 * others he was in the vote on the first one already */
static void dtt_during(int who, const int *upto, int mask)
{
	dtt_drop(who, upto);
	for (int k = 0; k < 3; k++)
		if (mask >> k & 1)
			--*dtt_at(k, DTT_LIST), dtt[k].pend[(*dtt_at(k, DTT_PENDING))++] = who, dtt[k].inside = 1;
}
static int dtt_max(const int *v) { int m = v[0] > v[1] ? v[0] : v[1]; return m > v[2] ? m : v[2]; }
static int dtt_same(void) { return dtt[0].sum == dtt[1].sum && dtt[1].sum == dtt[2].sum; }
static int dtt_all(int who, int turn) { return dtt[0].left[who] == turn && dtt[1].left[who] == turn && dtt[2].left[who] == turn; }

static void dtt_hex(unsigned rva, const char *hex)
{
	for (unsigned char *p = oft[0].img + rva; hex[0] && hex[1]; hex += 2)
		*p++ = (unsigned char)((hex[0] <= '9' ? hex[0] - '0' : hex[0] - 'a' + 10) << 4 | (hex[1] <= '9' ? hex[1] - '0' : hex[1] - 'a' + 10));
}
static void dtt_code(void)
{
	dtt_hex(0x53f369, "e8d2aa0100e83da50100b9"), *(void **)dtt_at(0, 0x53f374) = dtt_at(0, 0xa8ff60);
	dtt_hex(0x53f378, "e8a30d0000"), dtt_hex(0x53f520, "e81ba90100e886a5010083bf"), *(void **)dtt_at(0, 0x53f52c) = dtt_at(0, 0xa901ac);
	dtt_hex(0x53f530, "00741b6987"), *(void **)dtt_at(0, 0x53f535) = dtt_at(0, 0xa901a4);
	dtt_hex(0x53f539, "180200008d80"), *(void **)dtt_at(0, 0x53f53f) = dtt_at(0, 0xa901b0);
	dtt_hex(0x53f543, "03c78945e80f85a002000056e83cab010085c00f8504050000");
	dtt_hex(0x5598b0, "558bec64a1000000006aff68"), dtt_hex(0x5598ce, "8b15"), *(void **)dtt_at(0, 0x5598d0) = dtt_at(0, DTT_LIST);
	dtt_hex(0x5598df, "8b35"), *(void **)dtt_at(0, 0x5598e1) = dtt_at(0, DTT_LIST + 12);
	dtt_hex(0x55990b, "a1"), *(void **)dtt_at(0, 0x55990c) = dtt_at(0, 0x8061ec), dtt_hex(0x559910, "8b80500500003b47040f8e6e010000");
}

/* The runs: where the PCs stood when the player was lost, every way in which three PCs can differ by up to two turns */
static void dtt_ways(void)
{
	int plain = 1, rule = 1, in_sync = 0, split = 0, twice = 1, later = 1, both = 0, never = 1, during = 1, apart = 0, together = 0;
	for (int w = 0; w < 81; w++) {
		static const int lost[3] = {0, 3, 7}; /* the host; in the middle; the last */
		int s = lost[w / 27], have[3] = {98 + w % 3, 98 + w / 3 % 3, 98 + w / 9 % 3}, m = dtt_max(have), all[3] = {m, m, m};
		dtt_match(0, s, have, -1, 0);
		plain = plain && !dtt_run() && *dtt_at(0, OFT_TURN) <= have[0] + 2; /* everybody waits for the lost one */
		dtt_drop(s, all);
		plain = plain && dtt_run() == 3;
		for (int k = 0; k < 3; k++)
			plain = plain && dtt[k].left[s] == have[k] + 2; /* at once: two turns after the last package it had */
		plain = plain && dtt_same() == (have[0] == have[1] && have[1] == have[2]);
		in_sync += dtt_same(), split += !dtt_same();
		dtt_match(1, s, have, -1, 0);
		dtt_run(), dtt_drop(s, all);
		rule = rule && dtt_run() == 3 && dtt_all(s, m + 3) && dtt_same();
		for (int k = 0; k < 3; k++)
			rule = rule && dtt[k].without[s] == 2 && !*dtt_at(k, DTT_LIST);
	}
	char b[300];
	wsprintfA(b, "drop turn: the plain game drops him at its own next turn: in sync when the PCs stand level (%d), out of sync when not (%d), as in the 21 recorded drops",
	          in_sync, split);
	check(plain && in_sync == 9 && split == 72, b);
	check(rule, "drop turn: with it, three turns after his last package on every PC, wherever they stood; the host, one in the middle, the last slot");

	/* two players at once, and one shortly after the other (his drop is being waited for, or voted on, while the first is kept back) */
	for (int w = 0; w < 729; w++) {
		int ha[3] = {98 + w % 3, 98 + w / 3 % 3, 98 + w / 9 % 3}, hb[3] = {98 + w / 27 % 3, 98 + w / 81 % 3, 98 + w / 243};
		int ma = dtt_max(ha), mb = dtt_max(hb), ua[3] = {ma, ma, ma}, ub[3] = {mb, mb, mb};
		dtt_match(1, 2, ha, 5, hb);
		dtt_run(), dtt_drop(2, ua), dtt_drop(5, ub);
		twice = twice && dtt_run() == 3 && dtt_all(2, ma + 3) && dtt_all(5, mb + 3) && dtt_same();
		dtt_match(1, 2, ha, 5, hb);
		dtt_run(), dtt_drop(2, ua);
		later = later && !dtt_run(); /* now they wait for the second */
		for (int k = 0; k < 3; k++)
			both += *dtt_at(k, DTT_LIST) == 1;
		dtt_drop(5, ub);
		later = later && dtt_run() == 3 && dtt_all(2, ma + 3) && dtt_all(5, mb + 3) && dtt_same();
		if (ha[0] > 98 && ha[1] > 98 && ha[2] > 98)
			continue; /* as another one, a turn later */
		/* the second lost while the first one's packages are exchanged: every pair of slots x every mix of PCs that have voted on him already */
		for (int i = 0; i < 28; i++) {
			static const int pair[4][2] = {{2, 5}, {7, 2}, {0, 7}, {5, 6}};
			int s1 = pair[i % 4][0], s2 = pair[i % 4][1], mask = 1 + i / 4, first = 0, last = 0;
			dtt_match(1, s1, ha, s2, hb);
			dtt_run(), dtt_drop(s1, ua), dtt_during(s2, ub, mask);
			during = during && dtt_run() == 3 && dtt_all(s1, ma + 3) && dtt_all(s2, mb + 3) && dtt_same();
			for (int k = 0; k < 3; k++) {
				during = during && (mask >> k & 1 ? dtt[k].voted[s2] && dtt[k].voted[s2] <= mb + 2 : !dtt[k].voted[s2]);
				first |= dtt[k].voted[s2] < mb + 2, last |= dtt[k].voted[s2] == mb + 2; /* in his list before the head of "last + 2", and only after it */
			}
			apart += first && last;
			if (i >= 4 && !(first && last))
				continue;
			dtt_match(0, s1, ha, s2, hb);
			dtt_run(), dtt_drop(s1, ua), dtt_during(s2, ub, mask);
			never = never && dtt_run() == 3;
			for (int k = 0; k < 3; k++)
				never = never && (dtt[k].left[s2] == 0) == (mask >> k & 1);
			together += first && last && mask == 7 && dtt_same();
		}
	}
	wsprintfA(b, "drop turn: a second player lost while the first one's packages are exchanged: he leaves at one turn everywhere, also when the vote on him opens a turn "
	             "later on some PCs (%d times)", apart);
	check(during && apart > 100, b);
	wsprintfA(b, "drop turn: the plain game never drops him where his number was not noted, and can stay in sync so (%d of those times)", together);
	check(never && together > 0, b);
	check(twice, "drop turn: two players lost at once, every way the PCs can stand: each leaves at one turn everywhere");
	wsprintfA(b, "drop turn: a second player lost while the first drop is still kept back (%d times): the same", both);
	check(later && both > 500, b);
}

/* He resigns in turn R (or his nation is defeated there) and is lost while the match stands for another player. A PC that has run R takes nothing of his any
 * more, so the last package it has is another one than elsewhere, and nobody can pass it on. That R is the same turn on every PC is put in here, not shown: it was read
 * in the game (reverse/oos-recovery.md, section 7). */
static void dtt_resigned(void)
{
	int good = 1, never_worse = 1, ways = 0, uneven = 0, plain_fine = 0, saved = 0, alone = 0, exact = 0, neither = 0, mixed = 0;
	char b[400];
	for (int w = 0; w < 27 * 27 * 2 + 27 * 6 * 4; w++) {
		static const int pair[4][2] = {{2, 5}, {7, 2}, {0, 7}, {5, 6}}; /* for whom the match stands; who had resigned */
		int ha[3] = {99 + w % 3, 99 + w / 3 % 3, 99 + w / 9 % 3}, i = w / 27, hb[3] = {i % 3, i / 3 % 3, i / 9 % 3}, mask = w < 729 ? 0 : 7, q = w % 4;
		if (w >= 1458) { /* the vote on him opens later on one or two PCs, which then have no number for him: every such way with every pair, the ways to stand in turn */
			int t = w - 1458, j = (t + t / 27) % 9;
			mask = 1 + t / 27 % 6, q = t / 162 % 4;
			ha[0] = 99 + j % 3, ha[1] = 99 + j / 3, ha[2] = 99 + (j + j / 3) % 3;
		}
		int s1 = pair[q][0], s2 = pair[q][1], m = dtt_max(ha), ua[3] = {m, m, m};
		for (int r = 96; r <= m + 1; r++) /* from long before the stand to the turn it stands in */
			for (int beaten = 0; beaten < 2; beaten++) {
				int h[3], ub[3] = {r + 2, r + 2, r + 2}, plain = 0, differ = 0;
				for (int k = 0; k < 3; k++)
					h[k] = r + hb[k]; /* every PC has R, and none, one or two after it */
				for (int on = 0; on < 2; on++) {
					dtt_match(on, s1, ha, s2, h);
					dtt_who = s2, *(beaten ? &dtt_beaten : &dtt_resign) = r;
					dtt_run(), dtt_drop(s1, ua);
					if (mask)
						dtt_during(s2, ub, mask);
					else
						dtt_drop(s2, ub);
					int there = dtt_run() == 3, last[3];
					for (int k = 0; k < 3; k++)
						last[k] = *dtt_at(k, OFT_TAKEN + 4 * s2);
					if (!on) {
						plain = there && dtt_same(), plain_fine += plain;
						continue;
					}
					good = good && there && dtt_all(s1, m + 3);
					differ = last[0] != last[1] || last[1] != last[2], uneven += differ, ways++;
					never_worse = never_worse && (!plain || dtt_same());
					saved += !plain && dtt_same();
					if (mask && mask != 7)
						mixed++, neither += !plain && !dtt_same(); /* a limit of the plain game that is left: dropped where the number is there, not dropped elsewhere */
					if (!mask && r + 3 >= m + 2)
						good = good && dtt_all(s2, r + 3) && dtt_same(), exact++; /* all have him in the list by then */
					if (mask == 7)
						good = good && dtt_all(s2, 0) && dtt_same(), alone++; /* the game has noted no number anywhere: never dropped */
				}
			}
	}
	wsprintfA(b, "drop turn: he had resigned or was defeated at one turn (%d ways, in %d the PCs have a different last package of his): three turns after it on every PC in the %d where all have him in the list in time; "
	             "dropped on none in the %d where no PC has noted his number", ways, uneven, exact, alone);
	check(good && uneven > 1000 && exact > 1000 && alone > 1000, b);
	wsprintfA(b, "drop turn: ... and never out of sync where the plain game is not (%d ways); in sync in %d more; where only some PCs have noted his number, out of sync with it and without it (%d of %d)", plain_fine, saved, neither, mixed);
	check(never_worse && plain_fine > 1000 && saved > 1000, b);
}
/* ... and defeated after his last package, in one of the turns that run without him: his last package counts, as if nothing had happened */
static void dtt_beaten_later(void)
{
	int good = 1, never_worse = 1, ways = 0;
	for (int w = 0; w < 27 * 3; w++) {
		int ha[3] = {99 + w % 3, 99 + w / 3 % 3, 99 + w / 9 % 3}, s = w / 27 == 0 ? 0 : w / 27 == 1 ? 4 : 7, m = dtt_max(ha), ua[3] = {m, m, m};
		for (int r = m + 1; r <= m + 2; r++)
			for (int on = 0, plain = 0; on < 2; on++) {
				dtt_match(on, s, ha, -1, 0);
				dtt_who = s, dtt_beaten = r;
				dtt_run(), dtt_drop(s, ua);
				int there = dtt_run() == 3;
				if (!on) {
					plain = there && dtt_same();
					continue;
				}
				good = good && there && dtt_all(s, m + 3) && dtt_same() && dt_out[s] == r + 1, ways++;
				never_worse = never_worse && (!plain || dtt_same());
			}
	}
	check(good && never_worse && ways == 162, "drop turn: defeated in a turn that ran without him: still three turns after his last package, everywhere");
}

static void test_dropturn(void)
{
	unsigned char *save_base = exe_base;
	int save_ok = exe_ok, save_loaded = gs_loaded, save_of = of_enabled;
	void *save23 = orig_vt[23];
	exe_ok = 1, cap_clear();
	int slots[4] = {0, 1, 2, 3};
	if (!oft_room(slots, 4)) {
		check(0, "drop turn: no memory for the test");
		return;
	}

	/* 1. start-up: only over the code this was read from, only when switched on, only with the packages brought in line */
	static const unsigned at[] = {0x53f369, 0x53f36f, 0x53f374, 0x53f379, 0x53f521, 0x53f52c, 0x53f535, 0x53f53f, 0x53f550, 0x5598b1, 0x5598d0, 0x5598e1, 0x55990c, 0x559915, 0x559918};
	exe_base = oft[0].img, dtt_code();
	int c = 1;
	dt_enabled = 0, dt_init();
	c = c && !dt_ready && *dtt_at(0, 0x53f36f) == 0x1a53d;
	dt_enabled = 1, of_enabled = 0, dt_init();
	c = c && !dt_ready && *dtt_at(0, 0x53f36f) == 0x1a53d && gs_number() == 5;
	of_enabled = 1;
	for (unsigned i = 0; i < sizeof at / sizeof at[0]; i++) {
		exe_base[at[i]] ^= 0x10;
		int was = *dtt_at(0, 0x53f36f);
		dt_init();
		c = c && !dt_ready && *dtt_at(0, 0x53f36f) == was;
		exe_base[at[i]] ^= 0x10;
	}
	check(c && count_of("not possible") == 16, "drop turn: switched off, without the packages after a drop, or over other code: nothing is changed, and the PC says rules 5 as before");
	dt_init();
	check(dt_ready && gs_number() == 8 && exe_base + 0x53f373 + *dtt_at(0, 0x53f36f) == (unsigned char *)(void *)dt_drops && dt_orig == (void *)(exe_base + 0x5598b0),
	      "drop turn: the one call of the game's drops goes through here, and the PC says rules 8");
	dt_orig = (void *)dtt_process_drops;
	gs_loaded = GS_M_RULES;

	/* 2. the runs */
	dtt_ways();
	dtt_resigned();
	dtt_beaten_later();

	/* 3. a PC far behind: ten packages to catch up with (the game's store then counts fewer entries than have not run) */
	int far1[3] = {100, 91, 97}, hundred[3] = {100, 100, 100};
	dtt_match(1, 3, far1, -1, 0);
	dtt_run(), dtt_drop(3, hundred);
	check(dtt_run() == 3 && dtt_all(3, 103) && dtt_same(), "drop turn: a PC that has to catch up with many turns runs them all and drops him at the same one");

	/* 4. his last package never reaches one PC: nobody waits, nobody's match ends over a number; that PC differs, and the game's recovery follows */
	int have[3] = {100, 98, 100}, short1[3] = {100, 99, 100}, none[3] = {100, 98, 100};
	dtt_match(1, 3, have, -1, 0);
	dtt_run(), dtt_drop(3, short1);
	int r = dtt_run() == 3 && dtt[0].left[3] == 103 && dtt[1].left[3] == 102 && dtt[2].left[3] == 103 && !dtt_same() && dtt[0].sum == dtt[2].sum;
	dtt_match(1, 3, have, -1, 0);
	dtt_run(), dtt_drop(3, none);
	r = r && dtt_run() == 3 && dtt[1].left[3] == 101 && !dtt_same() && dtt[0].sum == dtt[2].sum;
	dtt_match(0, 3, have, -1, 0);
	dtt_run(), dtt_drop(3, none);
	check(r && dtt_run() == 3 && dtt[1].left[3] == 100 && !dtt_same(), "drop turn: his last package missing on one PC for good: nobody waits; that PC is out of sync, as in the plain game");

	/* 5. he resigned in one of his last packages, which one PC has not run yet */
	int res[3] = {102, 98, 102}, before_it[3] = {99, 99, 99}, every[3] = {102, 102, 102};
	int q = 1;
	cap_clear();
	for (int i = 0; i < 3; i++) {
		dtt_match(i < 2, 3, i == 1 ? before_it : res, -1, 0);
		dtt_resign = 100;
		dtt_run(), dtt_drop(3, every);
		int run = dtt_run();
		q = q && run == 3 && (i < 2 ? dtt_same() && dtt_all(3, 103) : !dtt_same());
	}
	check(q, "drop turn: a resignation in his last packages runs at the same turn everywhere (in the plain game the PC that is behind never runs it)");
	check(count_of("has left the match at turn 103; the last package anybody has of him is 102, but he had resigned or was defeated before it") > 0, "drop turn: the log says that he had resigned");

	/* 6. nobody dropped, or a normal resignation: the game's own function once a turn, nothing else */
	int all[3] = {105, 105, 105}; /* he resigns and nobody waits for him any more */
	static unsigned char before[0x60];
	dtt_match(1, 3, all, -1, 0);
	dtt_resign = 100, cap_clear();
	for (unsigned i = 0; i < sizeof before; i++)
		before[i] = oft[0].img[DTT_PENDING + i];
	int went = dtt_run(), kept = 1;
	for (unsigned i = 0; i < sizeof before; i++)
		kept &= before[i] == oft[0].img[DTT_PENDING + i];
	check(went == 3 && kept && dtt_calls == 3 * (DTT_END - DTT_START) && dtt_same() && !count_of("DROP"), "drop turn: a normal resignation: the game's own function at every turn, nothing kept back");

	/* 7. what the game's function sees, and what stays in the list after it */
	exe_base = oft[0].img, dtt_k = 0;
	int *n = dtt_at(0, DTT_LIST), *e = dtt[0].list[0], v = 1;
	dtt_match(1, 3, hundred, 5, hundred); /* player 4: 90 to 100 unread; player 6: lost, his packages not in line yet */
	*n = 2, e[0] = 3, e[1] = 100, e[2] = 1, e[3] = 5, e[4] = 0xfffffff, e[5] = 2;
	*dtt_at(0, OFT_NEED) = 1, oft_need_slot[0] = 5;
	cap_clear(), dt_drops(), dt_drops();
	v = v && dtt_seen[1] == 0xfffffff && dtt_seen[4] == 0xfffffff && *n == 2 && e[0] == 3 && e[1] == 100 && e[2] == 1 && e[4] == 0xfffffff;
	v = v && count_of("DROP: player 4 leaves the match at turn 103, as on every PC: this one is at turn 90") == 1 && count_of("DROP: player 6") == 0;
	check(v, "drop turn: a drop is hidden from the game's function only while that runs; told once; one whose packages are still to be exchanged is left alone");
	dtt_match(1, 1, hundred, 5, hundred); /* the one in front leaves now, and the game moves the list to another place */
	exe_base = oft[0].img, dtt_k = 0, dtt_moves = 1;
	*n = 2, e[0] = 1, e[1] = 80, e[2] = 1, e[3] = 5, e[4] = 100, e[5] = 2;
	zero(oft[0].img + OFT_FIFO + 0x29f0, 0x29f0);
	dt_drops();
	e = *(int **)dtt_at(0, DTT_LIST + 12);
	check(*n == 1 && e == dtt[0].list[1] && e[0] == 5 && e[1] == 100 && e[2] == 2, "drop turn: the number is put back also when the entries have moved");

	/* 8. a store that is not as it must be: the drop comes at once, before the turn loop meets the package */
	v = 1;
	for (int i = 0; i < 9; i++) {
		dtt_match(1, 3, hundred, -1, 0);
		exe_base = oft[0].img, dtt_k = 0, e = dtt[0].list[0];
		int *h = dtt_at(0, OFT_FIFO + 3 * 0x29f0);
		*n = 1, e[0] = 3, e[1] = 100, e[2] = 1;
		if (i == 1) h[4] = 91; /* the next one has another number: a gap */
		if (i == 2) h[4] = 89;
		if (i == 3) h[6] = 0;  /* ... or is not in use */
		if (i == 4) h[0] = 20;
		if (i == 5) h[1] = -1;
		if (i == 6) h[2] = 21;
		if (i == 7) h[3] = 21;
		if (i == 8) e[1] = 5000;
		dt_drops();
		v = v && dtt_seen[1] == (i ? i == 8 ? 5000 : 100 : 0xfffffff);
	}
	check(v, "drop turn: a gap or a damaged store: not kept back, so the game never reads a package with the wrong number");

	/* 9. rooms that do not play by it: the game's function with its own list */
	v = 1;
	for (int i = 0; i < 5; i++) {
		dtt_match(1, 3, hundred, -1, 0);
		exe_base = oft[0].img, dtt_k = 0, e = dtt[0].list[0];
		*n = 1, e[0] = 3, e[1] = 100, e[2] = 1, dtt_calls = 0;
		dt_match = i != 1, gs_loaded = i == 2 ? GS_M_ORIG : i == 3 ? GS_M_PACK : GS_M_RULES, dt_ready = i != 4;
		dt_drops();
		v = v && dtt_calls == 1 && dtt_seen[1] == (i ? 100 : 0xfffffff);
	}
	dt_ready = 1, gs_loaded = GS_M_RULES;
	check(v, "drop turn: a room without the agreement, the original game or the pack: the game's own function with its own list");
	dt_ready = 0, dt_session(1);
	v = !dt_match;
	dt_ready = 1, dt_said = dt_gone = dt_told = 9, dt_out[3] = 90, dt_session(1);
	v = v && dt_match && !dt_said && !dt_gone && !dt_told && !dt_out[3];
	dt_session(0);
	check(v && !dt_match, "drop turn: agreed for one match, and not for the next one");

	/* 10. what he still sends himself after the others have lost him */
	unsigned char m[600], buf[600];
	int len = oft_package(m, 101, 3, 0x1234, 20, 1);
	dtt_match(1, 3, hundred, -1, 0);
	exe_base = oft[0].img;
	v = !dt_late(m, len, oft_peer[3]); /* still in the match */
	*(void **)(oft[0].players + 3 * PLAYER_STRIDE + PLAYER_PEER_OFF) = 0;
	v = v && !dt_late(m, len, oft_peer[3]); /* gone in another way: not dropped */
	int gone[1] = {3};
	*dtt_at(0, DTT_PENDING) = 1, *(int **)dtt_at(0, DTT_PENDING + 12) = gone;
	int l1 = dt_late(m, len, oft_peer[3]), l2 = !dt_late(m, len, oft_peer[1]) && !dt_late(m, len, oft_peer[0]);
	*dtt_at(0, DTT_PENDING) = 0, *n = 1, dtt[0].list[0][0] = 3;
	l1 = l1 && dt_late(m, len, oft_peer[3]);
	m[0] = 0x47, l1 = l1 && dt_late(m, len, oft_peer[3]);
	m[0] = 5, l2 = l2 && !dt_late(m, len, oft_peer[3]);
	m[0] = 7, m[5] = 1, l2 = l2 && !dt_late(m, len, oft_peer[3]);
	m[5] = 9, l2 = l2 && !dt_late(m, len, oft_peer[3]);
	m[5] = 3, l2 = l2 && !dt_late(m, 7, oft_peer[3]);
	dt_match = 0, l2 = l2 && !dt_late(m, len, oft_peer[3]);
	dtt_match(1, 3, hundred, -1, 0), dt_session(1); /* ... and after he has left */
	dtt_run(), dtt_drop(3, hundred), dtt_run();
	exe_base = oft[0].img;
	l1 = l1 && dtt_all(3, 103) && !*n && dt_late(m, len, oft_peer[3]), l2 = l2 && !dt_late(m, len, oft_peer[1]);
	check(v && l1 && l2, "drop turn: a package from the dropped player himself is not taken any more; what others pass on of his, and everything else, is");
	orig_vt[23] = (void *)oft_pop, oft_unrun = 1000;
	for (int i = 0; i < len; i++)
		oft_in[i] = m[i];
	oft_in_len = len;
	void *sender = 0;
	unsigned got = 0;
	dt_match = 1, oft_from = oft_peer[3];
	w_pop(oft[0].ns, buf, &sender, &got);
	v = !sender;
	oft_from = oft_peer[1];
	w_pop(oft[0].ns, buf, &sender, &got);
	check(v && sender == oft_peer[1], "drop turn: such a package goes to the game without a sender, which the game throws away");

	orig_vt[23] = save23, exe_base = save_base, exe_ok = save_ok, gs_loaded = save_loaded, of_enabled = save_of;
	dt_ready = dt_match = dt_enabled = 0, dt_orig = 0, dt_said = dt_gone = dt_told = 0;
	for (int k = 0; k < 3; k++)
		if (oft[k].img)
			VirtualFree(oft[k].img, 0, MEM_RELEASE), oft[k].img = 0;
}
