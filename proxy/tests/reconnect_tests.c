/* Unit tests for reconnect.c (a lost connection that came back). Included by thunk_test.c after oos_tests.c (mk_refstr, zero).
 * Four PCs play a small model of the game's lockstep (reverse/rejoin.md): a turn every 200 ms, a package per turn and player, taken
 * only when its number is the next one, a wait for the packages of the turn before, pulses every 4 s, a drop after 20 s of
 * silence, a remove request that names a place in a member list whose order is not the players' and crashes a game that does not know
 * its sender, CrossplayProxy's list of the last three own packages (plain type 7 only) sent again when a connection comes back. The
 * PCs with IRoN run the real rc_take / rc_waiting / rc_tick / rc_removed on their own fake game image. */

#define RCT_PCS 4
#define RCT_TURNS 700
struct rct_msg {
	DWORD at;
	short from, to;
	unsigned short len;
	unsigned char d[64];
};
static struct rct_pc {
	unsigned char *img, ns[0x340], players[8 * PLAYER_STRIDE + 0x100], gi[0x300], peer[8][0x100], members[RCT_PCS][RC_MEMBER];
	unsigned short ids[RCT_PCS][16];
	struct rc_state st;
	int iron, waiting, holds;
	unsigned char svc[0x290]; /* CrossplayProxy's service object */
	DWORD rearm_at, sleep_at, sleep_to; /* the time-outs are armed again at / this PC stands still from .. to */
	int crashed;
	DWORD wait_at, turn_at, pulse_at, dead_out, dead_in, back; /* his connection: nothing goes out / comes in from then on; both again from `back` */
	int back_done, last3_n;
	unsigned char last3[3][64];
	int store[8][RC_KEEP][2]; /* number, content of the packages taken */
	unsigned hash[RCT_TURNS];
	int done;                 /* turns run */
} *rct;
static struct rct_msg *rct_q;
static unsigned rct_head, rct_tail;
#define RCT_Q 8192u
static DWORD rct_now;
static struct { int who; DWORD out, in, back; } rct_also = {-1, 0, 0, 0}; /* a second player lost */
static DWORD rct_rearm[RCT_PCS], rct_sleep[RCT_PCS][2];
static struct { int pc, who; DWORD at; } rct_out; /* the game on that PC takes the player out by itself (fix A's reports): only his entry in the player table goes */
static int rct_removes, rct_repairs, rct_n = RCT_PCS; /* PCs in the match */

static int *rct_taken(struct rct_pc *p) { return (int *)(p->img + RVA_TURN_TAKEN); }
static int *rct_own(struct rct_pc *p) { return (int *)(p->img + RVA_TURN_OWN); }
static unsigned char **rct_peer(struct rct_pc *p, int i) { return (unsigned char **)(p->players + i * PLAYER_STRIDE + PLAYER_PEER_OFF); }
static void rct_be(struct rct_pc *p) { exe_base = p->img, rc = &p->st; }
static void rct_send(int from, int to, const unsigned char *d, int len)
{
	struct rct_pc *a = &rct[from], *b = &rct[to];
	if (from != to && ((a->dead_out && rct_now >= a->dead_out && rct_now < a->back) || (b->dead_in && rct_now >= b->dead_in && rct_now < b->back)))
		return; /* lost */
	struct rct_msg *m = &rct_q[rct_head++ % RCT_Q];
	m->at = rct_now + (from == to ? 0 : 80), m->from = (short)from, m->to = (short)to, m->len = (unsigned short)len;
	for (int i = 0; i < len; i++)
		m->d[i] = d[i];
}
/* CrossplayProxy's broadcast: everybody gets it, the sender too; a plain type 7 joins the last three */
static int THISCALL rct_broadcast(void *ns, int data, int len, int flag)
{
	const unsigned char *d = (const unsigned char *)(UINT_PTR)data;
	int me = 0;
	(void)flag;
	while (me < rct_n && (void *)rct[me].ns != ns)
		me++;
	if (me == rct_n || len > 64)
		return 0;
	struct rct_pc *p = &rct[me];
	rct_removes += d[0] == 0x81, rct_repairs += d[0] == 0x47;
	if (d[0] == 7) {
		if (p->last3_n == 3)
			for (int i = 0; i < 128; i++)
				p->last3[0][i] = p->last3[0][i + 64];
		p->last3_n -= p->last3_n == 3;
		for (int i = 0; i < len; i++)
			p->last3[p->last3_n][i] = d[i];
		p->last3_n++;
	}
	for (int to = 0; to < rct_n; to++)
		rct_send(me, to, d, len);
	return 1;
}
static void rct_again(int k) /* his last three once more, to the others; the list is empty then */
{
	for (int i = 0; i < rct[k].last3_n; i++)
		for (int to = 0; to < rct_n; to++)
			if (to != k)
				rct_send(k, to, rct[k].last3[i], 48);
	rct[k].last3_n = 0;
}
static void rct_drop(struct rct_pc *p, int who)
{
	unsigned char *obj = *rct_peer(p, who), **list = (unsigned char **)(p->ns + 8);
	int *n = (int *)(p->ns + 4);
	for (int i = 0; i < *n; i++)
		if (list[i] == obj) {
			for (; i + 1 < *n; i++)
				list[i] = list[i + 1];
			(*n)--;
		}
	*rct_peer(p, who) = 0;
}
static void rct_message(int k, const struct rct_msg *m)
{
	struct rct_pc *p = &rct[k];
	unsigned char *from = *rct_peer(p, m->from);
	int v;
	if (m->d[0] == 0x81) {
		v = rct_n - 1 - *(const int *)(m->d + 1); /* the member list: the players in reverse */
		if (p->iron && !rc_request(p->ns, p->members[rct_n - 1 - m->from], m->d))
			return;
		if (v >= 0 && v < rct_n && v != k && *rct_peer(p, v)) {
			p->crashed |= !from; /* 0x1001AF11 */
			rct_drop(p, v);
		}
		return;
	}
	if (!from)
		return; /* from a player who is out: the game does not know him any more */
	*(DWORD *)(from + PEER_PULSE) = rct_now;
	if ((m->d[0] & 0xbf) != 7)
		return;
	if (p->iron)
		rc_take(p->ns, m->d, m->len, from, rct_now);
	int who = m->d[5], seq = *(const int *)(m->d + 1);
	if (!*rct_peer(p, who) || seq != rct_taken(p)[who] + 1)
		return;
	rct_taken(p)[who] = seq;
	p->store[who][seq & (RC_KEEP - 1)][0] = seq, p->store[who][seq & (RC_KEEP - 1)][1] = *(const int *)(m->d + 8);
	for (int i = 8; i < m->len; i++) /* the game decodes a package where it lies and counts its length down to 0 (0x94C500): nothing may lean on it later */
		((struct rct_msg *)m)->d[i] ^= 0x5a;
	*(short *)(((struct rct_msg *)m)->d + 6) = 0;
}
static void rct_step(int k)
{
	struct rct_pc *p = &rct[k];
	rct_be(p);
	if (p->crashed || (p->sleep_at && rct_now >= p->sleep_at && rct_now < p->sleep_to))
		return;
	p->svc[CP_REJOINING] = 0;
	if (p->dead_out && rct_now >= p->dead_out && rct_now >= p->dead_in && rct_now < p->back)
		p->svc[CP_REJOINING] = 1, *(DWORD *)(p->svc + CP_LOST_AT) = p->dead_out;
	if (p->rearm_at && rct_now >= p->rearm_at) {
		p->rearm_at = 0;
		for (int i = 0; i < rct_n; i++)
			if (*rct_peer(p, i))
				*(DWORD *)(*rct_peer(p, i) + PEER_PULSE) = rct_now + 20000;
	}
	if (rct_out.at && k == rct_out.pc && rct_now >= 5000000 + rct_out.at)
		*rct_peer(p, rct_out.who) = 0;
	if (p->iron)
		rc_tick(p->ns, rct_now);
	for (int i = 0; i < rct_n; i++) /* the game's own time-out */
		if (i != k && *rct_peer(p, i) && (int)(rct_now - *(DWORD *)(*rct_peer(p, i) + PEER_PULSE)) > 20000)
			rct_drop(p, i);
	if (rct_now - p->pulse_at >= 4000) {
		unsigned char pulse[1] = {0x83};
		p->pulse_at = rct_now;
		rct_broadcast(p->ns, (int)(UINT_PTR)pulse, 1, 1);
	}
	for (unsigned i = rct_tail; i != rct_head; i++) {
		struct rct_msg *m = &rct_q[i % RCT_Q];
		if (m->to == k && m->len && m->at <= rct_now) {
			rct_message(k, m);
			m->len = 0;
		}
	}
	if (!p->waiting) {
		if (rct_now < p->turn_at)
			return;
		unsigned char d[48];
		int n = ++*rct_own(p);
		for (int i = 0; i < 48; i++)
			d[i] = 0;
		d[0] = 7, *(int *)(d + 1) = n, d[5] = (unsigned char)k, *(short *)(d + 6) = 40, *(int *)(d + 8) = n * 1000 + k * 7 + 1;
		rct_broadcast(p->ns, (int)(UINT_PTR)d, 48, 1);
		p->waiting = 1, p->wait_at = rct_now;
	}
	int need = *rct_own(p) - 1, miss = -1;
	for (int i = 0; i < rct_n && miss < 0; i++)
		if (*rct_peer(p, i) && need > 0 && rct_taken(p)[i] < need)
			miss = i;
	if (miss < 0) {
		unsigned h = 5381;
		for (int i = 0; i < rct_n && need > 0; i++)
			if (*rct_peer(p, i))
				h = h * 33 + (unsigned)(p->store[i][need & (RC_KEEP - 1)][0] == need ? p->store[i][need & (RC_KEEP - 1)][1] : -1);
		if (need > 0 && need < RCT_TURNS)
			p->hash[need] = h, p->done = need;
		p->waiting = 0, p->turn_at = rct_now + 200;
	} else if (rct_now - p->wait_at > 1000 && p->iron)
		p->holds += rc_waiting(p->ns, miss, (int)(rct_now - p->wait_at), rct_now);
}
/* a match of rct_n PCs; bit k of iron = PC k has IRoN; the connection of PC `lost` stops sending / receiving at these times and is back at
 * `back` (ms from the start; 0 = never lost). Returns the turns PC 0 (or 1) has run at the end. */
static int rct_match(int iron, int lost, DWORD out_dies, DWORD in_dies, DWORD back, DWORD end)
{
	DWORD t0 = 5000000;
	rct_head = rct_tail = 0, rct_removes = rct_repairs = 0, rct_now = t0;
	for (int k = 0; k < rct_n; k++) {
		struct rct_pc *p = &rct[k];
		unsigned char *img = p->img;
		zero((unsigned char *)p, sizeof *p);
		p->img = img, p->iron = iron >> k & 1;
		*(unsigned char **)(img + RVA_PLAYERS_PTR) = p->players, *(unsigned char **)(img + RVA_GAMEINFO_PTR) = p->gi;
		*(int *)(p->gi + GAMEINFO_LOCAL_OFF) = k;
		*(int *)(img + RVA_VOTE_PENDING) = 0, *rct_own(p) = 0;
		*(int *)(p->ns + 4) = rct_n, *(int *)(p->ns + NETSYS_FLAGS) = 0x40;
		*(unsigned char **)(p->ns + NETSYS_MEMBERS) = p->members[0], *(unsigned char **)(p->ns + NETSYS_MEMBERS + 4) = p->members[0] + rct_n * RC_MEMBER;
		for (int i = 0; i < 8; i++)
			rct_taken(p)[i] = 0;
		for (int i = 0; i < rct_n; i++) {
			unsigned char *o = p->peer[i], *s[2] = {o + PEER_ID, p->members[rct_n - 1 - i]};
			for (int c = 0; c < 12; c++)
				p->ids[i][c] = (unsigned short)(c == 11 ? 'A' + i : 'F');
			for (int j = 0; j < 2; j++) { /* the ids: std::wstring, 12 characters (on the heap), or 3 in place for Bob */
				int inside = i == 1;
				if (inside)
					for (int c = 0; c < 3; c++)
						((unsigned short *)s[j])[c] = (unsigned short)('B' + c);
				else
					*(unsigned short **)s[j] = p->ids[i];
				*(unsigned *)(s[j] + 16) = inside ? 3 : 12, *(unsigned *)(s[j] + 20) = inside ? 7 : 15;
			}
			*(DWORD *)(o + PEER_PULSE) = t0, *(int *)(o + PEER_DESYNC) = -1;
			if (i == 0)
				mk_refstr(o + PEER_NAME, L"Ada", 0);
			else if (i == 1)
				mk_refstr(o + PEER_NAME, L"Bob", 0);
			else if (i == 2)
				mk_refstr(o + PEER_NAME, L"Cleo", 0);
			else
				mk_refstr(o + PEER_NAME, L"Dan", 0);
			((unsigned char **)(p->ns + 8))[i] = o;
			*(unsigned short *)(p->players + i * PLAYER_STRIDE + 0x74) = 1;
			*rct_peer(p, i) = o;
		}
		*(unsigned char **)(p->ns + NETSYS_LOCAL) = p->peer[k], *(unsigned char **)(p->ns + NETSYS_SERVICE) = p->svc;
		if (rct_rearm[k])
			p->rearm_at = t0 + rct_rearm[k];
		if (rct_sleep[k][0])
			p->sleep_at = t0 + rct_sleep[k][0], p->sleep_to = t0 + rct_sleep[k][1];
		p->pulse_at = t0 - (DWORD)k * 900, p->turn_at = t0 + (DWORD)k * 30;
	}
	if (lost >= 0)
		rct[lost].dead_out = t0 + out_dies, rct[lost].dead_in = t0 + in_dies, rct[lost].back = t0 + back;
	if (rct_also.who >= 0)
		rct[rct_also.who].dead_out = t0 + rct_also.out, rct[rct_also.who].dead_in = t0 + rct_also.in, rct[rct_also.who].back = t0 + rct_also.back;
	for (; rct_now < t0 + end; rct_now += 10) {
		for (int l = 0; l < rct_n; l++)
			if (rct[l].back && !rct[l].back_done && rct_now >= rct[l].back) {
				rct[l].back_done = 1;
				for (int k = 0; k < rct_n; k++)
					rct_again(k);
			}
		for (int k = 0; k < rct_n; k++)
			rct_step(k);
		while (rct_tail != rct_head && !rct_q[rct_tail % RCT_Q].len)
			rct_tail++;
	}
	return rct[lost == 0 ? 1 : 0].done;
}
static int rct_same(int with_lost, int lost) /* every PC has run the same turns with the same commands */
{
	int least = RCT_TURNS;
	for (int k = 0; k < rct_n; k++)
		if ((k != lost || with_lost) && rct[k].done < least)
			least = rct[k].done;
	for (int k = 0; k < rct_n; k++)
		for (int n = 1; n <= least; n++)
			if ((k != lost || with_lost) && rct[k].hash[n] != rct[lost == 0 ? 1 : 0].hash[n])
				return 0;
	return least;
}
static int rct_players(int k) { return *(int *)(rct[k].ns + 4); }

static unsigned rct_kept(struct rct_pc *p) /* a sum over everything kept */
{
	unsigned h = 5381;
	for (int i = 0; i < 8; i++)
		for (int j = 0; j < RC_KEEP; j++)
			h = h * 33 + (unsigned)p->st.kept[i][j].seq * 7 + p->st.kept[i][j].len;
	return h;
}
/* a turn package as it comes in (PC 0): how much of it is kept at k */
static int rct_try(struct rc_packet *k, int type, int seq, int who, int plen, unsigned len)
{
	unsigned char d[600];
	for (int i = 0; i < 600; i++)
		d[i] = (unsigned char)i;
	d[0] = (unsigned char)type, *(int *)(d + 1) = seq, d[5] = (unsigned char)who, *(short *)(d + 6) = (short)plen;
	rc_take(rct[0].ns, d, len, rct[0].peer[1], rct_now);
	return k->len;
}
static const unsigned char *rct_got;
static unsigned rct_got_len, rct_got_n;
static void THISCALL rct_dispatch(void *ns, unsigned w0, unsigned w1, unsigned w2, unsigned w3, unsigned w4, unsigned w5, const unsigned char *data, unsigned len)
{
	(void)ns, (void)w0, (void)w1, (void)w2, (void)w3, (void)w4, (void)w5;
	rct_got = data, rct_got_len = len, rct_got_n++;
}
/* the match's clock on two PCs: turns of 4 frames of 50 ms, a report per turn (waited, behind) taken with the turn before's packages, and the
 * game's own setting back (0x955880). The line breaks for 10 s: from PC 1 to PC 0, or both ways. echo = which PCs run rc_echo (bits).
 * Returns how long PC 0 stood still after the match first went on, longest stop; *frames = its frames at the end (45 s) */
static int rct_paid(int both, int echo, int *frames)
{
	static struct { int base, frame, turn, in_wait, since, waited, prev, seen_at, first, worst, sent[260], got[260][2], rep[260][2]; } c[2];
	for (int k = 0; k < 2; k++)
		for (volatile int *q = (volatile int *)&c[k]; q < (volatile int *)&c[k + 1]; q++)
			*q = 0;
	for (int t = 10; t < 45000; t += 10)
		for (int k = 0; k < 2; k++) {
			int o = 1 - k, cut = k == 0 || both; /* what comes in on this PC is held up */
			unsigned char *m = rct[k].img;
			if (!c[k].in_wait) {
				*(int *)(m + RVA_WAITED) = c[k].waited, *(int *)(m + RVA_TURNS + 0x14) = c[k].base, *(int *)(m + RVA_TURNS + 0x18) = c[k].frame;
				*(int *)(m + RVA_TURNS + 0x38) = 50, *(int *)(m + RVA_CLOCK_ADD) = 7, *(int *)(m + RVA_CLOCK_SUB) = 1000;
				if (echo >> k & 1)
					rct_be(&rct[k]), rc_echo((DWORD)t + 993), c[k].waited = *(int *)(m + RVA_WAITED);
				if (t < c[k].base + 50 * c[k].frame)
					continue;
				if (c[k].seen_at && t - c[k].seen_at > c[k].worst && c[k].first)
					c[k].worst = t - c[k].seen_at;
				c[k].seen_at = t, c[k].frame++;
				if (c[k].frame % 4)
					continue;
				int n = ++c[k].turn, behind = t - c[k].base - 50 * c[k].frame;
				c[k].rep[n][0] = c[k].waited, c[k].rep[n][1] = behind > 0 ? behind : 0, c[k].waited = 0, c[k].sent[n] = t;
				c[k].in_wait = 1, c[k].since = t;
			}
			int n = c[k].turn - 1, at = n > 0 ? c[o].sent[n] : 1; /* the turn before's package of the other one */
			if (!at)
				continue;
			at += 60;
			if (cut && n > 0 && at > 5000 && at < 15000)
				at = 15000;
			if (t < at)
				continue;
			c[k].in_wait = 0, c[k].waited += t - c[k].since;
			if (t - c[k].since > 5000)
				c[k].first = 1, c[k].seen_at = t;
			int v = 0;
			for (int i = 0; i < 2 && n > 0; i++)
				for (int j = 0; j < 2; j++)
					v = c[i].rep[n][j] > v ? c[i].rep[n][j] : v;
			if (v < 100)
				v >>= 2;
			v = v > c[k].prev ? v - c[k].prev : 0;
			c[k].base += v, c[k].prev = v;
		}
	*frames = c[0].frame;
	return c[0].worst;
}
/* what a repair sends, as it went out */
static unsigned char rct_out_d[16][RC_PACKET];
static int rct_out_len[16], rct_out_n;
static int THISCALL rct_catch(void *ns, int data, int len, int flag)
{
	(void)ns, (void)flag;
	if (rct_out_n < 16) {
		for (int i = 0; i < len && i < RC_PACKET; i++)
			rct_out_d[rct_out_n][i] = ((const unsigned char *)(UINT_PTR)data)[i];
		rct_out_len[rct_out_n] = len;
	}
	rct_out_n++;
	return 1;
}
static DWORD WINAPI rct_clock0(void) { return 6000; }
/* what the DLL has (rc_all and rc_once are 0 there): the repair and its lines, nothing else */
static void rct_small(void)
{
	char b[200];
	int good = 1, n, m, holds = 0, sent = 0;
	rc_enabled = 1, rc_all = 0;
	for (int c = 0; c < 6; c++) {
		static const DWORD gap[6] = {0, 300, 700, 2000, 4000, 6000};
		n = rct_match(15, 1, 16000 - gap[c], 16000, 27000, 60000);
		good &= n > 150 && rct_same(1, 1) > 150 && !rct_removes && rct_players(0) == 4, holds += rct[2].holds;
		n = rct_match(15, 0, 16000, 16000 - gap[c], 27000, 60000);
		good &= n > 150 && rct_same(1, 0) > 150 && !rct_removes && rct_players(1) == 4, holds += rct[2].holds;
		sent = rct_repairs > sent ? rct_repairs : sent;
	}
	wsprintfA(b, "the repair alone: everybody has IRoN, 12 kinds of loss: the match goes on, in sync, nobody dropped, %d packages sent again at most", sent);
	check(good && sent > 0 && sent < 200, b);
	check(!holds, "the repair alone: fix A's report is never held back");
	n = rct_match(1 << 0, 2, 12000, 10000, 27000, 60000), good = n > 150 && rct_same(1, 2) > 150 && !rct_removes;
	n = rct_match(1 << 2, 2, 10000, 12000, 27000, 60000), good &= n > 150 && rct_same(1, 2) > 150 && !rct_removes;
	check(good, "the repair alone: one PC with IRoN that holds what is missing is enough");
	cap_clear();
	n = rct_match(1 << 1 | 1 << 3, 2, 10000, 12000, 27000, 170000);
	m = rct_match(1 << 1, 2, 10000, 11500, 12000, 170000);
	check(n < 80 && m < 80 && !rct_removes && rct_players(0) == 4 && !count_of("removing them") && !count_of("they are removed in") && !count_of("not removed:"),
	      "the repair alone: nobody is ever removed, and nothing says so");
	/* two players, and IRoN on the PC that missed something: it has nothing that helps, and leaves everything as it is */
	rct_n = 2;
	n = rct_match(1 << 1, 1, 12000, 10000, 27000, 90000);
	check(n < 80 && !rct_removes && !rct[1].holds && rct_same(1, -1) > 20, "the repair alone: where it cannot help the PCs stay as they are, in sync");
	rct_n = RCT_PCS;
	/* the bytes: what goes out is what came in, whatever the game has done with its own copy since */
	rct_match(1, -1, 0, 0, 0, 3000);
	struct rct_pc *p = &rct[0];
	struct rc_view v;
	rct_be(p);
	for (int i = 0; i < 8; i++)
		for (int j = 0; j < RC_KEEP; j++)
			p->st.kept[i][j].len = 0;
	unsigned char in[RC_PACKET], first[RC_PACKET];
	int seq = rct_taken(p)[2] + 1, len = 8 + 131;
	for (int i = 0; i < RC_PACKET; i++)
		in[i] = first[i] = (unsigned char)(i * 37 + 11);
	in[0] = first[0] = 7, in[5] = first[5] = 2;
	*(int *)(in + 1) = *(int *)(first + 1) = seq, *(short *)(in + 6) = *(short *)(first + 6) = 131;
	rc_take(p->ns, in, (unsigned)len, p->peer[2], rct_now);
	rct_taken(p)[2] = seq;
	for (int i = 8; i < len; i++)
		in[i] ^= 0xc3; /* decoded in place */
	*(short *)(in + 6) = 0;
	void *was = orig_vt[22];
	orig_vt[22] = (void *)rct_catch, rct_out_n = 0;
	rc_look(&v), n = rc_repair(p->ns, &v), m = rc_repair(p->ns, &v);
	orig_vt[22] = was;
	good = n == 1 && m == 1 && rct_out_n == 2 && rct_out_len[0] == len && rct_out_len[1] == len && rct_out_d[0][0] == 0x47;
	for (int i = 1; i < len; i++)
		good &= rct_out_d[0][i] == first[i] && rct_out_d[1][i] == first[i];
	check(good, "the repair alone: a package goes out again byte for byte as it came in (only its type is 0x47), also twice, after the game has decoded and emptied its own");
	/* whose bytes are kept: at a drop every game sends the lost player's last packages to all the others, encoded twice or emptied (0x952380). A PC that
	 * still has him in the match gets them from somebody else, with the number it waits for: they must not get into the store */
	seq = rct_taken(p)[2] + 1;
	struct rc_packet *k = &p->st.kept[2][seq & (RC_KEEP - 1)];
	in[0] = 7, *(int *)(in + 1) = seq, *(short *)(in + 6) = 131, k->len = 0;
	rc_take(p->ns, in, (unsigned)len, p->peer[1], rct_now), good = !k->len;
	rc_take(p->ns, in, 8, p->peer[3], rct_now), good &= !k->len;
	check(good, "the repair alone: a plain package of a player that somebody else sends is not kept (the game's own copies after a drop are broken)");
	rc_take(p->ns, in, (unsigned)len, p->peer[2], rct_now), good = k->len == len && k->seq == seq, k->len = 0;
	in[0] = 0x47, rc_take(p->ns, in, (unsigned)len, p->peer[1], rct_now), good &= k->len == len && k->seq == seq && k->d[0] == 0x47;
	check(good, "the repair alone: from himself, or as IRoN's copy from anybody, it is kept");
	/* nothing of the rest, also when it is asked for */
	unsigned char drop[5] = {0x81, 1, 0, 0, 0};
	p->st.remove_now = 3, orig_vt[22] = (void *)rct_catch, rct_out_n = 0, cap_clear();
	rc_tick(p->ns, rct_now + 500), rc_removed(p->ns, drop);
	orig_vt[22] = was, p->st.remove_now = 0;
	check(!rct_out_n && !count_of("RECONNECT") && rc_request(p->ns, 0, drop) == 1 && !rc_pause, "the repair alone: no removal goes out, a removal message is left to the game, the rejoin pause is the game's");
	/* a long wait is reported as always */
	rc_clock_fn clock = rc_clock;
	rc_clock = rct_clock0;
	unsigned char *img = p->img;
	int left[2];
	for (int i = 0; i < 2; i++) {
		rc_once = i, *(int *)(img + RVA_WAITED) = 6000, *(int *)(img + RVA_CLOCK_ADD) = *(int *)(img + RVA_CLOCK_SUB) = 0;
		*(int *)(img + RVA_TURNS + 0x14) = 1000, *(int *)(img + RVA_TURNS + 0x18) = 100, *(int *)(img + RVA_TURNS + 0x38) = 50;
		rc_tick(p->ns, rct_now + 1000 + 1000 * i), left[i] = *(int *)(img + RVA_WAITED);
	}
	rc_clock = clock, rc_once = 0;
	check(left[0] == 6000 && left[1] == 0, "the repair alone: a wait stays in the turn's report as in the original game; only rc_once takes it out");
}
static void test_reconnect(void)
{
	unsigned char *save_base = exe_base;
	void *save22 = orig_vt[22];
	int save_ok = exe_ok, save_transport = sl_transport, save_enabled = rc_enabled, save_all = rc_all, save_once = rc_once, all_img = 1;
	char b[240];
	rct = VirtualAlloc(NULL, sizeof *rct * RCT_PCS, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	rct_q = VirtualAlloc(NULL, sizeof *rct_q * RCT_Q, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	for (int k = 0; rct && k < RCT_PCS; k++)
		all_img &= (rct[k].img = VirtualAlloc(NULL, 0xac0000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) != 0;
	if (!rct || !rct_q || !all_img) {
		check(0, "lost connection: fake game images");
		return;
	}
	int save_cp = rc_cp_known;
	exe_ok = 1, sl_transport = 0, rc_enabled = rc_all = 1, rc_once = 0, rc_cp_known = 1;
	orig_vt[22] = (void *)rct_broadcast;

	/* the model: a match without a loss, and the game's own freeze */
	int n = rct_match(0, -1, 0, 0, 0, 40000);
	check(n > 150 && rct_same(1, -1) > 150, "lost connection: the model plays 40 s in sync");
	n = rct_match(0, 2, 12000, 12000, 27000, 90000);
	check(n > 200 && rct_same(1, 2) > 200, "lost connection: original game, both directions gone together: it goes on by itself");
	n = rct_match(0, 2, 12000, 10000, 27000, 120000);
	int m = rct_match(0, 2, 12000, 10000, 27000, 60000);
	wsprintfA(b, "lost connection: original game, receiving gone 2 s before sending: stands still for ever at turn %d, nobody dropped", n);
	check(n == m && n < 80 && rct_players(0) == 4, b);
	n = rct_match(0, 2, 10000, 12000, 27000, 120000);
	check(n < 80 && rct_players(0) == 4, "lost connection: original game, sending gone 2 s before receiving: stands still for ever as well");

	/* the repair */
	n = rct_match(1 << 0, 2, 12000, 10000, 27000, 60000);
	wsprintfA(b, "lost connection: one other PC has IRoN: the match goes on (turn %d), in sync, nobody dropped, %d packages sent again", n, rct_repairs);
	check(n > 150 && rct_same(1, 2) > 150 && rct_players(0) == 4 && rct_players(2) == 4 && !rct_removes && rct_repairs > 0 && rct_repairs < 100, b);
	check(rct[0].last3_n == 3 && rct[0].last3[2][0] == 7 && rct[0].last3[2][5] == 0, "lost connection: the packages sent again are not in CrossplayProxy's last three");
	n = rct_match(1 << 2, 2, 10000, 12000, 27000, 60000);
	check(n > 150 && rct_same(1, 2) > 150 && !rct_removes, "lost connection: sending gone first, only the lost PC has IRoN: the match goes on, in sync");
	int good = 1, holds = 0;
	for (int c = 0; c < 6; c++) { /* everybody has IRoN: how long the one direction was gone before the other, and who */
		static const DWORD gap[6] = {0, 300, 700, 2000, 4000, 6000};
		n = rct_match(15, 1, 16000 - gap[c], 16000, 27000, 60000);
		good &= n > 150 && rct_same(1, 1) > 150 && !rct_removes;
		n = rct_match(15, 0, 16000, 16000 - gap[c], 27000, 60000);
		good &= n > 150 && rct_same(1, 0) > 150 && !rct_removes;
		holds += rct[2].holds;
	}
	check(good, "lost connection: everybody has IRoN, 12 kinds of loss: the match goes on, in sync, nobody dropped");
	check(holds > 0, "lost connection: fix A's report waits while the repair runs");
	cap_clear();
	n = rct_match(1 << 0, 2, 12000, 10000, 19000, 60000);
	check(n > 200 && rct_same(1, 2) > 200 && count_of("IRoN: Cleo is connected again; sending them the turns they missed") == 1 && count_of("the match goes on after") == 1,
	      "lost connection: back after 7 s: repaired as well; one line on the screen");
	cap_clear();
	n = rct_match(1 << 2, 2, 10000, 12000, 27000, 60000);
	check(count_of("IRoN: your connection is back; catching up with the match") == 1, "lost connection: the lost PC's own line");

	cap_clear();
	n = rct_match(0, 2, 11500, 10000, 12000, 60000);
	m = rct_match(1 << 0, 2, 11500, 10000, 12000, 60000);
	check(n < 80 && m > 150 && rct_same(1, 2) > 150 && !rct_removes && !count_of("answers again"),
	      "lost connection: a loss of 2 s (no silence long enough to notice) freezes the original game too: repaired after 8 s of waiting");

	/* what one PC cannot repair: the way out */
	cap_clear();
	n = rct_match(1 << 1 | 1 << 3, 2, 10000, 12000, 27000, 58000);
	check(n < 80 && !rct_removes && rct_players(0) == 4, "way out: 31 s after the return nobody is removed yet");
	n = rct_match(1 << 1 | 1 << 3, 2, 10000, 12000, 27000, 90000);
	wsprintfA(b, "way out: a freeze the others cannot repair ends 32 s after the return: one removal, every PC drops the same player, the match goes on in sync (turn %d)", n);
	check(n > 100 && rct_removes == 1 && rct_players(0) == 3 && rct_players(1) == 3 && rct_players(3) == 3 && !*rct_peer(&rct[0], 2) && !*rct_peer(&rct[3], 2) &&
	          rct_same(0, 2) > 100 && count_of("removing them so that the match can go on") == 1, b);
	cap_clear();
	n = rct_match(1 << 2, 2, 12000, 10000, 27000, 120000);
	check(!rct_removes && n < 80 && count_of("not removed: this PC itself was the one that was gone") == 1, "way out: the PC that was gone removes nobody");
	rc_enabled = 0;
	n = rct_match(15, 2, 12000, 10000, 27000, 90000);
	check(n < 80 && !rct_repairs && !rct_removes && !rct[0].holds, "lost connection: Reconnect=0 does nothing");
	rct_small();
	rc_enabled = rc_all = 1;
	/* two players: there is nobody else to compare with */
	rct_n = 2;
	good = 1;
	for (int c = 0; c < 4; c++) {
		n = rct_match(3, c & 1, c & 2 ? 14000 : 16000, c & 2 ? 16000 : 14000, 27000, 60000);
		good &= n > 150 && rct_same(1, -1) > 150 && !rct_removes && rct_players(0) == 2 && rct_players(1) == 2;
	}
	check(good, "lost connection: two players, both with IRoN: the match goes on, in sync");
	n = rct_match(1 << 0, 1, 10000, 12000, 27000, 90000);
	check(n > 100 && rct_removes == 1 && rct_players(0) == 1, "way out: two players: the one whose connection held goes on alone");
	/* 22:19 on 2026-12-22: only the PC that missed something has the repair, and the players take each other out of the match */
	cap_clear();
	rct_match(1 << 1, 1, 12000, 10000, 27000, 38000);
	m = rct[1].done;
	rct_out.pc = 1, rct_out.who = 0, rct_out.at = 36000;
	rct_match(1 << 1, 1, 12000, 10000, 27000, 45000);
	rct_out.at = 0;
	check(m < 80 && rct[1].done > m + 10 && rct_repairs > 5 && !count_of("the match goes on after") && count_of("player 0 is out of the match after") == 1 && count_of("they did not help") == 1,
	      "lost connection: the player waited for was dropped: the log says that the repairs did not help, not that the match goes on");
	struct rct_pc *q = &rct[1];
	rct_be(q);
	int gone0 = wait_there(q->ns, 0, q->peer[0]), here = wait_there(q->ns, 1, q->peer[1]);
	*(unsigned short *)(q->players + PLAYER_STRIDE + 0x74) = 1 | 0x40;
	int flag = wait_there(q->ns, 1, q->peer[1]);
	rct_drop(q, 1);
	check(netsys_has_peer(q->ns, q->peer[0]) == 1 && !gone0 && here == 1 && !flag && wait_there(q->ns, 1, q->peer[1]) == 0 && wait_there(q->ns, 9, q->peer[0]) == 1,
	      "end of a wait: a player the game itself dropped has left, though the network DLL still lists him");
	/* how soon: the first repair is never left to the other PC, which may be the one that missed something */
	good = 1;
	for (int c = 0; c < 4; c++) {
		int was = rct_match(3, c & 1, c & 2 ? 14000 : 16000, c & 2 ? 16000 : 14000, 27000, 27000);
		good &= rct_match(3, c & 1, c & 2 ? 14000 : 16000, c & 2 ? 16000 : 14000, 27000, 28200) > was + 2;
	}
	check(good, "lost connection: two players, both with IRoN: turns are played again 1.2 s after the return");
	rct_match(3, 1, 16000, 14000, 27000, 27200);
	q = &rct[0], rct_be(q);
	rc_waiting(q->ns, 1, 13000, rct_now);
	good = !q->st.tries && q->st.back_at[1];
	for (int c = 0; c < 4; c++) { /* the other PC's packages come in all the time */
		q->st.theirs_at = rct_now + 400 + c * 1000;
		*(DWORD *)(q->peer[1] + PEER_PULSE) = rct_now + 400 + c * 1000;
		rc_waiting(q->ns, 1, 13400 + c * 1000, rct_now + 450 + c * 1000);
		good &= (int)q->st.tries == (c < 2 ? c + 1 : 2);
	}
	check(good && q->st.skipped == 2, "lost connection: the first two repairs go out even while another PC repairs, later ones stand back");
	rct_n = RCT_PCS;
	/* he was dropped by the others as usual when he stays away longer than 20 s */
	n = rct_match(1 << 0, 2, 12000, 12000, 40000, 60000);
	check(n > 100 && rct_players(0) == 3 && rct_players(1) == 3 && !rct_removes && !rct_repairs, "lost connection: gone for good: the game's own drop after 20 s, nothing sent");

	/* the network DLL arms its time-outs again (after a vote): every "last heard" jumps 20 s ahead, nobody was gone */
	cap_clear();
	for (int k = 0; k < RCT_PCS; k++)
		rct_rearm[k] = 20500;
	n = rct_match(1 << 0 | 1 << 1, 2, 10000, 12000, 27000, 90000);
	check(rct_removes == 1 && rct_players(0) == 3 && rct_players(3) == 3 && rct_same(0, 2) > 100 && !count_of("(Bob) answers again") && !count_of("(Dan) answers again") &&
	          !count_of("your connection is back"),
	      "lost connection: time-outs armed again in the wait: nobody else counts as gone, his return is still seen");
	for (int k = 0; k < RCT_PCS; k++)
		rct_rearm[k] = 0;
	/* the watching PC stands still for a moment (Alt-Tab) */
	rct_sleep[1][0] = 35000, rct_sleep[1][1] = 36700;
	n = rct_match(1 << 1, 2, 10000, 12000, 27000, 90000);
	good = rct_removes == 1 && rct_players(0) == 3 && rct_same(0, 2) > 100;
	cap_clear();
	rct_sleep[1][0] = 35000, rct_sleep[1][1] = 43000;
	n = rct_match(1 << 1, 2, 10000, 12000, 27000, 90000);
	good &= rct_removes == 1 && rct_players(0) == 3 && rct_same(0, 2) > 100;
	rct_rearm[1] = 38000;
	n = rct_match(1 << 1, 2, 10000, 12000, 27000, 90000);
	rct_rearm[1] = 0;
	check(good && rct_removes == 1 && rct_players(0) == 3 && rct_same(0, 2) > 100 && !count_of("(Ada) answers again"),
	      "way out: the watching PC itself stands still for 1.7 s or 8 s in between: the removal comes all the same, nobody else counts as gone");
	rct_sleep[1][0] = rct_sleep[1][1] = 0;
	/* no silence seen: later */
	cap_clear();
	n = rct_match(1 << 1, 2, 10000, 11500, 12000, 125000);
	good = !rct_removes && n < 80 && count_of("their game sends no turns (an open Save window does that); if it stays so, they are removed in 91 s") == 1;
	n = rct_match(1 << 1, 2, 10000, 11500, 12000, 170000);
	check(good && rct_removes == 1 && rct_players(0) == 3 && rct_same(0, 2) > 100, "way out: a loss of 2 s that cannot be repaired: a warning after 30 s, a removal after 2 minutes of standing still");
	/* a third player is silent just then */
	rct_also.who = 3, rct_also.out = rct_also.in = 50000, rct_also.back = 64000;
	n = rct_match(1 << 1, 2, 10000, 12000, 27000, 64000);
	good = !rct_removes;
	n = rct_match(1 << 1, 2, 10000, 12000, 27000, 90000);
	check(good && rct_removes == 1 && rct_players(0) == 3 && rct_players(3) == 3 && rct_same(0, 2) > 100, "way out: not while a third player is silent (he would miss it), but when he is back");
	rct_also.who = -1;
	/* two lost together */
	rct_also.who = 3, rct_also.out = 10000, rct_also.in = 12000, rct_also.back = 27300;
	cap_clear();
	n = rct_match(1 << 0, 2, 10000, 12000, 27000, 180000);
	m = rct_removes;
	good = n > 100 && rct_players(0) == 3 && rct_players(1) == 3 && rct_players(2) == 3 && rct_same(0, 3) > 100 && !count_of("your connection is back");
	rct_match(1 << 2 | 1 << 3, 2, 10000, 12000, 27000, 180000);
	wsprintfA(b, "way out: two players lost together: the PC that was not lost removes one (%d request), the other catches up, in sync; the lost ones remove nobody (%d)", m, rct_removes);
	check(good && m == 1 && !rct_removes, b);
	rct_also.who = -1;

	/* each thing that forbids a removal */
	rct_match(1 << 1, 2, 10000, 12000, 27000, 50000);
	struct rct_pc *p = &rct[1];
	struct rc_view v;
	rct_be(p);
	DWORD t = rct_now + 10000;
	const char *w[11];
	int own = *rct_own(p), *flags = (int *)(p->ns + NETSYS_FLAGS), *vote = (int *)(p->img + RVA_VOTE_PENDING), *oos = (int *)(p->peer[3] + PEER_DESYNC);
	for (int i = 0; i < 4; i++)
		*(DWORD *)(p->peer[i] + PEER_PULSE) = t - 1000;
	rc_look(&v);
#define RCT_ASK() rc_may_remove(p->ns, &v, 2, t)
	check(!RCT_ASK(), "way out: allowed after 33 s of standing still");
	*flags = 0, w[0] = RCT_ASK(), *flags = 0x40;
	*vote = 1, w[1] = RCT_ASK(), *vote = 0;
	*oos = 40, w[2] = RCT_ASK(), *oos = -1;
	DWORD keep = p->st.moved_at;
	p->st.moved_at = t - 5000, w[3] = RCT_ASK(), p->st.moved_at = keep, keep = p->st.place_at;
	p->st.place_at = t - 3000, w[4] = RCT_ASK(), p->st.place_at = keep;
	v.taken[3]--, w[5] = RCT_ASK(), v.taken[3]++;
	v.own = 10, w[6] = RCT_ASK(), v.own = own;
	p->st.lost_known = 0, w[7] = RCT_ASK(), p->st.lost_known = 1;
	p->st.lost = 1, p->st.lost_own = own - 6, w[8] = RCT_ASK(), p->st.lost_own = own - 7;
	good = !RCT_ASK();
	p->st.lost = 0, p->st.told = 1, w[9] = RCT_ASK(), p->st.told = 0;
	p->st.left = 1, p->st.left_own = own, w[10] = RCT_ASK(), p->st.left = 0;
	for (int i = 0; i < 11; i++)
		good &= w[i] != 0;
	check(good && !RCT_ASK(), "way out: not when the game drops nobody now, a vote is open, a player is out of sync, something moved, his place is uncertain, the PCs stand "
	                          "apart, the match has just begun, it is unknown or true that this PC was gone, or the others may be on without it");
	*(DWORD *)(p->peer[3] + PEER_PULSE) = t - 5500, rc_look(&v), keep = RCT_ASK() != 0, *(DWORD *)(p->peer[3] + PEER_PULSE) = t - 1000, rc_look(&v);
	check(keep && !RCT_ASK(), "way out: not while another player has not been heard for 5.5 s");
	/* 30 s from the later of his return and the last movement */
	for (int i = 0; i < 4; i++)
		p->st.heard[i] = t - 1000;
	p->st.looked_at = t - 100, p->st.moved_at = t - 25000, p->st.remove_now = p->st.removals = 0;
	int held = rc_waiting(p->ns, 2, 30000, t), soon = p->st.remove_now;
	p->st.looked_at = t - 100, p->st.moved_at = t - 32000;
	rc_waiting(p->ns, 2, 30000, t);
	check(held && !soon && p->st.remove_now == 3, "way out: 30 s are counted again when something moved after his return");
	p->st.remove_now = 0;
	/* what is looked up again when it is used */
	int before = rct_removes;
	p->st.moved_at = t - 33000;
#define RCT_DO() (p->st.remove_now = 3, rc_tick(p->ns, t), rct_removes - before)
	unsigned progress = p->st.progress;
	p->st.progress--;
	int d1 = RCT_DO();
	p->st.progress = progress, p->st.place = 2;
	int d2 = RCT_DO();
	p->st.place = 1, p->st.told = 1;
	int d3 = RCT_DO();
	p->st.told = 0;
	int d4 = RCT_DO();
	check(!d1 && !d2 && !d3 && d4 == 1, "way out: no message when something moved, his place is another one or the others went on, else one");
	/* the signs that the others are on without this PC */
	rct_match(1, -1, 0, 0, 0, 3000);
	p = &rct[0], rct_be(p);
	unsigned char far1[48] = {7}, vote1[3] = {0x0d, 1, 3};
	*(int *)(far1 + 1) = *rct_own(p) + 8, far1[5] = 1;
	rc_take(p->ns, far1, 48, p->peer[1], rct_now), rc_take(p->ns, vote1, 3, p->peer[0], rct_now);
	good = !p->st.left;
	*(int *)(far1 + 1) = *rct_own(p) + 9;
	rc_take(p->ns, far1, 48, p->peer[1], rct_now);
	good &= p->st.left, p->st.left = 0;
	*(int *)(p->img + RVA_VOTE_PENDING) = 1, rc_take(p->ns, vote1, 3, p->peer[1], rct_now);
	good &= !p->st.left, *(int *)(p->img + RVA_VOTE_PENDING) = 0, rc_take(p->ns, vote1, 3, p->peer[1], rct_now);
	check(good && p->st.left, "way out: a package far ahead, or a vote while there is none here: the others may be on without this PC");
	/* a request from a player who is out */
	unsigned char out0[5] = {0x81, 1, 0, 0, 0};
	int in = rc_request(p->ns, p->members[1], out0);
	rct_drop(p, 2);
	cap_clear();
	check(in == 1 && !rc_request(p->ns, p->members[1], out0) && rc_request(p->ns, p->members[0], out0) == 1 && count_of("left out (it would crash the game)") == 1,
	      "way out: a request from a player who is not in the list any more does not reach the game");
	p = &rct[1];
	rct_match(1 << 1, -1, 0, 0, 0, 3000), rct_be(p);
	check(rc_place(p->ns, p->peer[0]) == 3 && rc_place(p->ns, p->peer[1]) == 2 && rc_place(p->ns, p->peer[3]) == 0 && rc_place(p->ns, 0) == -1, "way out: places in the member list");
	*(unsigned char **)(p->ns + NETSYS_MEMBERS + 4) -= RC_MEMBER;
	int gone = rc_place(p->ns, p->peer[0]);
	*(unsigned char **)(p->ns + NETSYS_MEMBERS + 4) += 5;
	check(gone == -1 && rc_place(p->ns, p->peer[3]) == -1, "way out: a player who is not in the list, and a list that is none");
	*(unsigned char **)(p->ns + NETSYS_MEMBERS + 4) = p->members[0] + RCT_PCS * RC_MEMBER;

	/* he is told when the others remove him */
	rct_match(15, -1, 0, 0, 0, 1000);
	rct_be(&rct[2]);
	unsigned char out1[5] = {0x81, 2, 0, 0, 0}, out2[5] = {0x81, 1, 0, 0, 0};
	cap_clear();
	rc_removed(rct[2].ns, out1);
	int other = count_of("the others went on without you");
	int passed = rc_request(rct[2].ns, rct[2].members[3], out2);
	passed &= rc_request(rct[2].ns, rct[2].members[3], out2);
	check(!other && passed && count_of("the others went on without you") == 1, "way out: the removed player with IRoN is told, once");

	/* in front of the network DLL's dispatcher */
	void *save_dispatch = *(void **)&nl_dispatch_orig;
	*(void **)&nl_dispatch_orig = (void *)rct_dispatch;
	unsigned id[6], other_id[6];
	for (int i = 0; i < 6; i++)
		id[i] = ((unsigned *)rct[2].members[3])[i], other_id[i] = ((unsigned *)rct[2].members[2])[i];
	rct_drop(&rct[2], 1); /* place 2 */
	rct_got_n = 0;
	sc_dispatch_hook(rct[2].ns, id[0], id[1], id[2], id[3], id[4], id[5], out1, 5);
	good = rct_got == out1 && rct_got_len == 5;
	sc_dispatch_hook(rct[2].ns, other_id[0], other_id[1], other_id[2], other_id[3], other_id[4], other_id[5], out1, 5);
	good &= !rct_got && !rct_got_len;
	unsigned char pulse[1] = {0x83};
	sc_dispatch_hook(rct[2].ns, other_id[0], other_id[1], other_id[2], other_id[3], other_id[4], other_id[5], pulse, 1);
	check(good && rct_got == pulse && rct_got_len == 1 && rct_got_n == 3,
	      "way out: in the hook: a request goes on to the game, one from a player who is out arrives without data (only his name is freed), other messages as they are");
	*(void **)&nl_dispatch_orig = save_dispatch;

	/* this PC's own loss, as CrossplayProxy notes it */
	rct_match(1, -1, 0, 0, 0, 3000);
	p = &rct[0], rct_be(p);
	good = p->st.lost_known && !p->st.lost;
	p->svc[CP_REJOINING] = 1, rc_own_loss(p->ns);
	good &= !p->st.lost; /* left over from a match that was left while rejoining */
	p->svc[CP_LOST_AT + 4]++, rc_own_loss(p->ns);
	good &= p->st.lost && p->st.lost_own == *rct_own(p);
	*rct_own(p) += 2, rc_own_loss(p->ns);
	good &= p->st.lost_own == *rct_own(p);
	p->svc[CP_REJOINING] = 0, *rct_own(p) += 1, rc_own_loss(p->ns);
	good &= p->st.lost && p->st.lost_own == *rct_own(p) - 1;
	p->st.lost = 0, rc_own_loss(p->ns);
	good &= !p->st.lost, rc_cp_known = 0, rc_own_loss(p->ns);
	check(good && !p->st.lost_known, "lost connection: this PC's own loss is seen when it begins and while it lasts, not from a leftover; on an unknown CrossplayProxy it is not known");
	rc_cp_known = 1;

	/* what is kept */
	rct_match(1, -1, 0, 0, 0, 3000);
	p = &rct[0], rct_be(p);
	int last = rct_taken(p)[1];
	struct rc_packet *k = &p->st.kept[1][(last + 1) & (RC_KEEP - 1)];
	k->len = 0;
	unsigned was = rct_kept(p);
	int bad = rct_try(k, 7, last + 2, 1, 20, 28) | rct_try(k, 7, last, 1, 20, 28) | rct_try(k, 7, last + 1, 0x81, 20, 28) | rct_try(k, 7, last + 1, 1, -4, 28) |
	          rct_try(k, 7, last + 1, 1, 30, 28) | rct_try(k, 7, last + 1, 1, 519, 600) | rct_try(k, 6, last + 1, 1, 20, 28) | rct_try(k, 7, last + 1, 1, 0, 7);
	unsigned now_kept = rct_kept(p);
	int full = rct_try(k, 7, last + 1, 1, 518, 526);
	check(!bad && was == now_kept && full == 526 && k->seq == last + 1 && k->d[0] == 0x47 && k->d[5] == 1 && k->d[525] == (unsigned char)525,
	      "lost connection: only a package the game takes next is kept, whole, up to the longest");
	match_end_reset();
	int left = 0;
	for (int i = 0; i < 8; i++)
		for (int j = 0; j < RC_KEEP; j++)
			left += p->st.kept[i][j].len;
	check(!left, "lost connection: nothing is kept over the match's end");

	/* a wait is paid once */
	int ran[5], stop[5];
	stop[0] = rct_paid(0, 0, &ran[0]), stop[1] = rct_paid(1, 0, &ran[1]), stop[2] = rct_paid(0, 3, &ran[2]), stop[3] = rct_paid(1, 3, &ran[3]), stop[4] = rct_paid(0, 2, &ran[4]);
	check(stop[0] > 8000 && stop[1] < 500 && ran[1] - ran[0] > 150, "a wait is paid once: the model shows the game's fault, a second stop as long as the first after a one-way loss, none after a loss both ways");
	check(stop[2] < 500 && stop[3] < 500 && stop[4] < 500 && ran[2] >= ran[1] - 20 && ran[3] == ran[1] && ran[4] == ran[2],
	      "a wait is paid once: with IRoN on both PCs, or only on the one that waited for the lost packages, the match goes on at once and nobody rushes");
	int kept_wait = 0, taken_wait = 0;
	for (int i = 0; i < 4; i++) { /* behind by all of it, by nothing; a short wait; the clock stands */
		static const int in[4][3] = {{6000, 6000, 0}, {6000, 0, 0}, {900, 0, 0}, {6000, 0, -1}};
		unsigned char *m = rct[0].img;
		rct_be(&rct[0]), *(int *)(m + RVA_WAITED) = in[i][0], *(int *)(m + RVA_CLOCK_ADD) = in[i][2], *(int *)(m + RVA_CLOCK_SUB) = 0;
		*(int *)(m + RVA_TURNS + 0x14) = 1000, *(int *)(m + RVA_TURNS + 0x18) = 100, *(int *)(m + RVA_TURNS + 0x38) = 50;
		rc_echo((DWORD)(6000 + in[i][1]));
		kept_wait |= (*(int *)(m + RVA_WAITED) == in[i][0]) << i, taken_wait |= (*(int *)(m + RVA_WAITED) == 0) << i;
	}
	check(kept_wait == 13 && taken_wait == 2, "a wait is paid once: it stays in the report while the clock is behind, when it is short and while the clock stands");

	/* CrossplayProxy's pause */
	unsigned char *cp = VirtualAlloc(NULL, 0x20000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE), *save_service = s4_service;
	int refused = 1, codelen = (int)(sizeof rc_pause_code - 1) / 2;
	for (int i = 0; i < codelen; i++) {
		jf_put(cp + RC_PAUSE_RVA, rc_pause_code);
		cp[RC_PAUSE_RVA + i] ^= 0x41;
		refused &= rc_pause_at(cp) == 0 && !rc_pause;
	}
	jf_put(cp + RC_PAUSE_RVA, rc_pause_code);
	int set = rc_pause_at(cp), one = cp[RC_PAUSE_RVA + 6];
	s4_service = cp;
	rc_pause_tick();
	int ten = cp[RC_PAUSE_RVA + 6];
	s4_service = 0;
	rc_pause_tick();
	cp[RC_PAUSE_RVA + 6] = 10;
	int again = !rc_pause || (rc_pause_tick(), cp[RC_PAUSE_RVA + 6] == 1);
	check(refused && set == 1 && one == 1 && ten == 10 && again && bytes_are(cp + RC_PAUSE_RVA + 7, rc_pause_code + 14) && bytes_are(cp + RC_PAUSE_RVA, "8d4598c745d001"),
	      "rejoin pause: 1 s on the known code only (one byte), 10 s while stage 4 keeps the match going");
	rc_pause = 0, s4_service = save_service;
	VirtualFree(cp, 0, MEM_RELEASE);

	rc = &rc_own, exe_base = save_base, exe_ok = save_ok, rc_enabled = save_enabled, rc_all = save_all, rc_once = save_once, rc_cp_known = save_cp, sl_transport = save_transport, orig_vt[22] = save22;
	for (int i = 0; i < RCT_PCS; i++)
		VirtualFree(rct[i].img, 0, MEM_RELEASE);
	VirtualFree(rct, 0, MEM_RELEASE);
	VirtualFree(rct_q, 0, MEM_RELEASE);
}
