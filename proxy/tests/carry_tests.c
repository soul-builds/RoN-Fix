/* Unit tests for stages 2 and 3 (carry, core v22): rfxstream.c's sender store and receiver queue, a simulation of
 * both ends over a Steam that loses its session and a PlayFab that is slow but reliable, and steamcarry.c's glue with
 * fakes for Steam (steam_tests.c), PlayFab's send-to-one and broadcast (the network DLL's slots 21 and 22), its
 * dispatcher and std::wstring::assign. Included by thunk_test.c after steam_tests.c. */

/* ---------------------------------------------------------------- the pure parts */
static unsigned ct_rand_state = 12345;
static unsigned ct_rand(void)
{
	ct_rand_state = ct_rand_state * 1103515245u + 12345u;
	return ct_rand_state >> 8;
}

static void test_carry_core(void)
{
	static unsigned char sqbuf[64], iqbuf[16], msg[40], out[RFX_MAX_MSG];
	static struct rfx_sq sq;
	static struct rfx_iq iq;
	unsigned seq;
	int fl;
	for (int i = 0; i < 40; i++)
		msg[i] = (unsigned char)(i + 1);

	/* sender's store: FIFO, confirmed frames go, wraps around, refuses when full */
	rfx_sq_init(&sq, sqbuf, sizeof sqbuf);
	int a1 = rfx_sq_add(&sq, 1, 0, msg, 20), a2 = rfx_sq_add(&sq, 2, RFX_F_DIRECT, msg + 5, 20), a3 = rfx_sq_add(&sq, 3, 0, msg, 30);
	unsigned l0 = rfx_sq_get(&sq, 0, &seq, &fl, out);
	int first_ok = l0 == 20 && seq == 1 && out[0] == 1 && out[19] == 20;
	unsigned l1 = rfx_sq_get(&sq, 1, &seq, &fl, out);
	check(a1 && a2 && !a3 && sq.full == 1 && first_ok && l1 == 20 && seq == 2 && fl == RFX_F_DIRECT && out[0] == 6,
	      "carry store: frames kept in order with their flags; one that does not fit is counted, not stored");
	rfx_sq_ack(&sq, 1);
	int a4 = rfx_sq_add(&sq, 3, 0, msg, 30); /* fits now, wrapping around the end of the ring */
	unsigned l2 = rfx_sq_get(&sq, 1, &seq, &fl, out);
	check(sq.en == 2 && a4 && l2 == 30 && seq == 3 && out[0] == 1 && out[29] == 30 && rfx_sq_get(&sq, 2, &seq, &fl, out) == 0,
	      "carry store: a confirmed frame frees its room; a frame across the ring's end comes back whole");
	rfx_sq_ack(&sq, 3);
	check(sq.en == 0 && sq.used == 0, "carry store: everything confirmed -> empty");

	/* receiver's queue: holds until the SWITCH, then in order, each number once, never skipping */
	static unsigned char big_iq[4096];
	rfx_iq_init(&iq, big_iq, sizeof big_iq);
	const unsigned char *p;
	unsigned n;
	int h2 = rfx_iq_offer(&iq, 2, msg + 2, 5), h1 = rfx_iq_offer(&iq, 1, msg + 1, 5), t0 = rfx_iq_take(&iq, &p, &n);
	rfx_iq_start(&iq, 1);
	int t1 = rfx_iq_take(&iq, &p, &n);
	int got1 = t1 && n == 5 && p[0] == 2;
	int t2 = rfx_iq_take(&iq, &p, &n);
	int got2 = t2 && p[0] == 3;
	check(h2 == 0 && h1 == 0 && !t0 && got1 && got2 && !rfx_iq_take(&iq, &p, &n) && rfx_iq_acked(&iq) == 2,
	      "carry queue: frames before the SWITCH wait; after it they come out in number order");
	int d3 = rfx_iq_offer(&iq, 3, msg, 5), r3 = rfx_iq_offer(&iq, 3, msg, 5), r1 = rfx_iq_offer(&iq, 1, msg, 5);
	int e5 = rfx_iq_offer(&iq, 5, msg + 5, 5), e5b = rfx_iq_offer(&iq, 5, msg + 5, 5), d4 = rfx_iq_offer(&iq, 4, msg + 4, 5);
	int t5 = rfx_iq_take(&iq, &p, &n);
	check(d3 == 1 && r3 == -1 && r1 == -1 && e5 == 0 && e5b == -1 && d4 == 1 && t5 && p[0] == 6 && iq.next == 6 && rfx_iq_acked(&iq) == 5,
	      "carry queue: the next one is due at once, repeats are refused, an early one waits for the gap");
	rfx_iq_init(&iq, iqbuf, sizeof iqbuf);
	rfx_iq_start(&iq, 1);
	int k1 = rfx_iq_offer(&iq, 3, msg, 10), k2 = rfx_iq_offer(&iq, 4, msg, 10);
	check(k1 == 0 && k2 == -2 && iq.no_room == 1, "carry queue: an early frame without room is dropped (the sender still has it)");
	rfx_iq_init(&iq, big_iq, sizeof big_iq);
	rfx_iq_offer(&iq, 1, msg, 5), rfx_iq_offer(&iq, 7, msg, 5), rfx_iq_offer(&iq, 8, msg, 5);
	rfx_iq_start(&iq, 7);
	int s7 = rfx_iq_take(&iq, &p, &n), s8 = rfx_iq_take(&iq, &p, &n);
	check(s7 && s8 && iq.n == 0 && iq.next == 9, "carry queue: held frames from before the stream's start are not part of it");

	/* SWITCH and envelope */
	unsigned char sw[1 + RFX_ACK_LEN];
	struct rfx_frame f;
	sw[0] = RFX_ENV;
	rfx_put_switch(sw + 1, 0x11, 0x22, 42, RFX_SW_MIXED);
	check(rfx_env_parse(sw, sizeof sw, &f) && f.type == RFX_SWITCH && f.seq == 42 && f.flags == RFX_SW_MIXED && f.my_epoch == 0x11 &&
	          !rfx_env_parse(sw + 1, RFX_ACK_LEN, &f),
	      "carry: a SWITCH in a PlayFab envelope reads back; without the envelope byte it is not an envelope");

	/* Simulation: 3000 messages; Steam keeps order within a session but loses everything in flight when its session
	 * restarts (at random), PlayFab is reliable and in order but slower. The sender falls back after 1.5 s without
	 * a confirmation and sends again by PlayFab; the receiver takes every number once. */
	enum { N = 3000, Q = 8192 };
	static struct rfx_tx tx;
	static struct rfx_sq ssq;
	static unsigned char ssq_buf[1 << 16], riq_buf[1 << 16];
	static struct rfx_iq riq;
	static unsigned st_seq[Q], st_t[Q], pf_seq[Q], pf_t[Q], ack_t[Q], ack_v[Q], got[N + 2];
	unsigned st_h = 0, st_n = 0, pf_h = 0, pf_n = 0, ak_h = 0, ak_n = 0, delivered = 0, in_order = 1, dup = 0, fallbacks = 0;
	int runs_ok = 1;
	for (int run = 0; run < 4; run++) {
		rfx_tx_reset(&tx);
		rfx_sq_init(&ssq, ssq_buf, sizeof ssq_buf);
		rfx_iq_init(&riq, riq_buf, sizeof riq_buf);
		rfx_iq_start(&riq, 1);
		st_h = st_n = pf_h = pf_n = ak_h = ak_n = delivered = dup = 0, in_order = 1;
		zero(got, sizeof got); /* (no CRT: a plain loop becomes memset) */
		int party = 0;
		unsigned sent = 0, now = 0, resend_at = 0;
		unsigned kill_at = 300 + ct_rand() % 2000; /* Steam's session dies here (frames in flight lost), then works again */
		while ((delivered < N || ssq.en) && now < 600000) {
			now += 10;
			for (int k = 0; k < 3 && sent < N; k++) { /* three messages every 10 ms */
				unsigned char m[4];
				unsigned s = rfx_tx_send(&tx, now, 4);
				rfx_put32(m, s);
				rfx_sq_add(&ssq, s, 0, m, 4);
				if (st_n < Q)
					st_seq[(st_h + st_n) % Q] = s, st_t[(st_h + st_n++) % Q] = now + 30 + ct_rand() % 20;
				if (party && pf_n < Q)
					pf_seq[(pf_h + pf_n) % Q] = s, pf_t[(pf_h + pf_n++) % Q] = now + 120;
				sent++;
			}
			if (now >= kill_at && now < kill_at + 10)
				st_n = 0, ak_n = 0; /* session restart: everything in flight on Steam is gone */
			/* deliveries at the receiver, Steam and PlayFab, each in its own order */
			for (int c = 0; c < 2; c++) {
				unsigned *qs = c ? pf_seq : st_seq, *qt = c ? pf_t : st_t, *h = c ? &pf_h : &st_h, *qn = c ? &pf_n : &st_n;
				while (*qn && qt[*h] <= now) {
					unsigned s = qs[*h];
					*h = (*h + 1) % Q, (*qn)--;
					unsigned char m[4];
					rfx_put32(m, s);
					int r = rfx_iq_offer(&riq, s, m, 4);
					const unsigned char *dp = m;
					unsigned dn = 4;
					for (int more = r == 1; more; more = rfx_iq_take(&riq, &dp, &dn)) {
						unsigned v = rfx_get32(dp);
						if (v != delivered + 1)
							in_order = 0;
						if (v <= N && got[v]++)
							dup++;
						delivered++;
					}
				}
			}
			/* the receiver confirms every 50 ms over Steam (lost in the restart too) */
			if (now % 50 == 0 && ak_n < Q)
				ack_v[(ak_h + ak_n) % Q] = rfx_iq_acked(&riq), ack_t[(ak_h + ak_n++) % Q] = now + 40;
			while (ak_n && ack_t[ak_h] <= now) {
				rfx_tx_ack(&tx, ack_v[ak_h], now);
				rfx_sq_ack(&ssq, tx.acked);
				ak_h = (ak_h + 1) % Q, ak_n--;
			}
			/* the sender: 1.5 s without a confirmation -> PlayFab gets everything unconfirmed, and from then on all */
			unsigned oldest = rfx_tx_oldest(&tx, now);
			if ((!party && oldest > RFX_STALL_MS) || (party && oldest > 3000 && now - resend_at >= 3000)) {
				if (!party)
					fallbacks++;
				party = 1, resend_at = now;
				for (unsigned i = 0; i < ssq.en && pf_n < Q; i++)
					pf_seq[(pf_h + pf_n) % Q] = ssq.e[(ssq.eh + i) % RFX_SQ_ENT].seq, pf_t[(pf_h + pf_n++) % Q] = now + 120;
			}
		}
		runs_ok &= delivered == N && in_order && !dup;
	}
	check(runs_ok && fallbacks >= 1,
	      "carry simulation: 4 x 3000 messages, Steam's session dies mid-way: every message reaches the game once, in order (PlayFab "
	      "fills the gap)");
}

/* ---------------------------------------------------------------- the glue, with fakes */
#define CT_MAX 64
static int ct_env_n, ct_env_len[CT_MAX], ct_bc_n, ct_disp_n, ct_disp_null, ct_party_ok = 1;
static unsigned char ct_env[CT_MAX][128], ct_env_to_b[CT_MAX];
static unsigned char *ct_env_peer[CT_MAX];
static unsigned char ct_disp_data[CT_MAX][64];
static unsigned ct_disp_len[CT_MAX];
static unsigned short ct_disp_from[CT_MAX][20];
static char ct_order[CT_MAX]; /* 'e' envelope, 'b' PlayFab broadcast, in call order */
static int ct_order_n;
static int THISCALL ct_send_to_peer(void *self, int data, int len, int peer, int flag)
{
	(void)self, (void)flag;
	if (ct_env_n < CT_MAX) {
		volatile unsigned char *o = ct_env[ct_env_n];
		for (int i = 0; i < len && i < 128; i++)
			o[i] = ((const unsigned char *)(UINT_PTR)data)[i];
		ct_env_len[ct_env_n] = len;
		ct_env_peer[ct_env_n++] = (unsigned char *)(UINT_PTR)peer;
	}
	if (ct_order_n < CT_MAX)
		ct_order[ct_order_n++] = 'e';
	return ct_party_ok;
}
static int THISCALL ct_broadcast(void *self, int data, int len, int flag)
{
	(void)self, (void)data, (void)len, (void)flag;
	ct_bc_n++;
	if (ct_order_n < CT_MAX)
		ct_order[ct_order_n++] = 'b';
	return 7; /* whatever PlayFab returns is handed back */
}
static void THISCALL ct_dispatch(void *self, unsigned w0, unsigned w1, unsigned w2, unsigned w3, unsigned w4, unsigned w5, const void *d,
                                 unsigned n)
{
	unsigned w[6] = { w0, w1, w2, w3, w4, w5 };
	(void)self;
	if (!d) {
		ct_disp_null++;
		return;
	}
	if (ct_disp_n < CT_MAX) {
		const unsigned short *s = w[5] > 7 ? (const unsigned short *)(UINT_PTR)w[0] : (const unsigned short *)w;
		volatile unsigned short *o = ct_disp_from[ct_disp_n];
		for (unsigned i = 0; i < w[4] && i < 19; i++)
			o[i] = s[i];
		o[w[4] < 19 ? w[4] : 19] = 0;
		volatile unsigned char *dd = ct_disp_data[ct_disp_n];
		for (unsigned i = 0; i < n && i < 64; i++)
			dd[i] = ((const unsigned char *)d)[i];
		ct_disp_len[ct_disp_n++] = n;
	}
}
static void *THISCALL ct_assign(void *dst, const void *src, unsigned pos, unsigned count)
{
	(void)pos, (void)count;
	volatile unsigned char *o = dst;
	for (int i = 0; i < 24; i++)
		o[i] = ((const unsigned char *)src)[i];
	return dst;
}
static int ct_weq(const unsigned short *a, const wchar_t *b)
{
	int i = 0;
	while (b[i] && a[i] == (unsigned short)b[i])
		i++;
	return !b[i] && !a[i];
}
static int ct_from_is(int i, const wchar_t *who, const unsigned char *d, unsigned n)
{
	if (i < 0 || i >= ct_disp_n || ct_disp_len[i] != n || !ct_weq(ct_disp_from[i], who))
		return 0;
	for (unsigned k = 0; k < n; k++)
		if (ct_disp_data[i][k] != d[k])
			return 0;
	return 1;
}
/* what PlayFab got for one player: an envelope with a frame of this type */
static int ct_env_is(int i, int type, unsigned char *peer, struct rfx_frame *f)
{
	return i >= 0 && i < ct_env_n && ct_env_peer[i] == peer && rfx_env_parse(ct_env[i], (unsigned)ct_env_len[i], f) && f->type == type;
}
/* CrossplayProxy hands PlayFab's message from `peer` to the DLL (through one of the five hooked calls) */
static void ct_from_party(unsigned char *peer, const unsigned char *d, unsigned n)
{
	unsigned *w = (unsigned *)(peer + PEER_ID);
	sc_dispatch_hook(ns, w[0], w[1], w[2], w[3], w[4], w[5], d, n);
}
static unsigned char peerC[0xb0];
static unsigned short ct_idA[20], ct_idB[20], ct_idC[20], ct_sidC[24];
static void ct_list3(unsigned char *a, unsigned char *b, unsigned char *c)
{
	set_list(c ? 3 : b ? 2 : 1, a, b);
	*(unsigned char **)(ns + 16) = c;
}

static void test_carry(void)
{
	static unsigned char x[30], y[12], z[20];
	const unsigned EB = 0xB0B0B0B0u;
	struct rfx_frame f;
	for (int i = 0; i < 30; i++)
		x[i] = (unsigned char)(i + 7);
	for (int i = 0; i < 12; i++)
		y[i] = (unsigned char)(0x40 + i);
	for (int i = 0; i < 20; i++)
		z[i] = (unsigned char)(0x0A + i);

	void *save21 = orig_vt[21], *save22 = orig_vt[22];
	zero(ns, sizeof ns);
	zero(peerA, sizeof peerA);
	zero(peerB, sizeof peerB);
	zero(peerC, sizeof peerC);
	*(unsigned *)(peerA + PEER_FLAGS) = 4;
	mk_wstr(peerA + 0x5c, L"76561198000000001", sidA);
	mk_wstr(peerA + PEER_ID, L"AAAA1111AAAA1111", ct_idA);
	mk_refstr(peerB + PEER_NAME, L"Bravo", 0);
	mk_wstr(peerB + 0x5c, L"76561198000000002", sidB);
	mk_wstr(peerB + PEER_ID, L"BBBB2222BBBB2222", ct_idB);
	mk_refstr(peerC + PEER_NAME, L"Charlie", 0);
	mk_wstr(peerC + 0x5c, L"76561198000000003", ct_sidC);
	mk_wstr(peerC + PEER_ID, L"CCCC3333CCCC3333", ct_idC);
	*(unsigned char **)(ns + NETSYS_LOCAL) = peerA;
	ct_list3(peerA, peerB, 0);
	sl_msgs = fk_obj;
	sl_enabled = 1, sl_broken = 0, sl_release_no = 17, sl_started = 1, sl_mirror = 0, sl_selftest = 0;
	sl_transport = 1, sl_mixed = 0, sl_carry_ok = 1, sc_carry_now = 0, sc_decided = 0;
	nl_dispatch_orig = (void *)ct_dispatch, nl_assign = (void *)ct_assign;
	orig_vt[21] = (void *)ct_send_to_peer, orig_vt[22] = (void *)ct_broadcast;
	fk_n = fk_qn = fd_n = fd_qn = fk_closed = fk_released = 0;
	ct_env_n = ct_bc_n = ct_disp_n = ct_disp_null = ct_order_n = 0, ct_party_ok = 1;
	for (int k = 0; k < SL_PEERS; k++)
		slp[k].ptr = 0;
	cap_clear();

	tick_at(1000);
	struct sl_peer *p = &slp[0];
	unsigned me = p->my_epoch;
	check(fk_last_type() == SL_HELLO && (*(unsigned *)(fk_buf[0] + 9) & SL_CAP_STREAM) && p->id_len == 16 && p->id[0] == 'B',
	      "carry: our hello announces carrying ([steam] Transport=1); his PlayFab id is read from his player object");
	sl_test_now = 1050;
	sc_lobby(ns, 1, 0, 0, 1); /* the countdown starts before his hello came back */
	check(!sc_decided && !p->tx_stream && count_of("CARRY") == 0,
	      "carry: at the countdown his link is still being set up -> no decision yet, asked again next tick (lobby self-test bug)");
	fk_push_hello(SID_B, SL_HELLO, 17, SL_CAP_STREAM, EB);
	tick_at(1100);
	check(p->ready && sc_reads(p) && !p->tx_stream, "carry: his hello says he carries too; nothing switches before the start countdown");

	/* the host's start countdown: B is switched */
	sl_test_now = 1200;
	sc_lobby(ns, 1, 0, 0, 1);
	check(ct_env_is(0, RFX_SWITCH, peerB, &f) && f.seq == 1 && f.flags == RFX_SW_ALL && f.my_epoch == me && f.your_epoch == EB && fd_n == 1 &&
	          rfx_parse(fd_buf[0], (unsigned)fd_len[0], &f) && f.type == RFX_SWITCH && p->tx_stream &&
	          count_of("CARRY to Bravo: on, from frame 1") == 1 && count_of("CARRY on for this match (start countdown): 1 of 1 players over Steam") == 1,
	      "carry: at the start countdown the SWITCH goes to him by PlayFab and by Steam, and our stream to him is on");

	/* a broadcast: over Steam to him, our own copy back to us, no PlayFab */
	int r = w_broadcast(ns, (int)(UINT_PTR)x, 30, 0x11);
	check(r == 1 && ct_bc_n == 0 && fd_n == 2 && rfx_parse(fd_buf[1], (unsigned)fd_len[1], &f) && f.type == RFX_DATA && f.seq == 1 && f.flags == 0 &&
	          f.len == 30 && f.payload[0] == 7 && ct_disp_n == 1 && ct_from_is(0, L"AAAA1111AAAA1111", x, 30),
	      "carry: a broadcast goes to him as frame 1 over Steam, PlayFab is not called, and we get our own copy as from ourselves");
	r = w_send_to_peer(ns, (int)(UINT_PTR)y, 12, (int)(UINT_PTR)peerB, 4);
	check(r == 1 && ct_env_n == 1 && fd_n == 3 && rfx_parse(fd_buf[2], (unsigned)fd_len[2], &f) && f.seq == 2 && f.flags == RFX_F_DIRECT,
	      "carry: a message to him alone goes over Steam only, as frame 2");

	/* his SWITCH by PlayFab, then his frames over Steam, the second one first */
	unsigned char sw[1 + RFX_ACK_LEN];
	sw[0] = RFX_ENV;
	rfx_put_switch(sw + 1, EB, me, 1, 0);
	ct_from_party(peerB, sw, sizeof sw);
	check(p->rx_started && ct_disp_null == 1 && ct_disp_n == 1 && count_of("CARRY from Bravo: his messages come over Steam from now on") == 1,
	      "carry: his SWITCH by PlayFab is taken out (the DLL only frees the sender string) and starts his stream");
	fd_push_data(SID_B, EB, me, 2, 2, 0, y, 12);
	fd_push_data(SID_B, EB, me, 1, 2, 0, z, 20);
	fd_push_data(SID_B, EB, me, 1, 2, 0, z, 20); /* the same again */
	poll_at(1300);
	check(ct_disp_n == 3 && ct_from_is(1, L"BBBB2222BBBB2222", z, 20) && ct_from_is(2, L"BBBB2222BBBB2222", y, 12) && p->tx.acked == 2 &&
	          p->sq->en == 0,
	      "carry: his frames go to the game in number order, as from him, each once; his acks free our store");
	check(rfx_parse(fd_buf[fd_n - 1], (unsigned)fd_len[fd_n - 1], &f) && f.type == RFX_ACK && f.ack == 2 && (fd_flags[fd_n - 1] & SL_SEND_RELIABLE),
	      "carry: our confirmation goes back reliable (a lost one would make him fall back to PlayFab in a quiet lobby)");
	unsigned char raw[5] = { 0x0A, 1, 0, 0, 0 };
	ct_from_party(peerB, raw, 5);
	check(ct_disp_n == 4 && ct_from_is(3, L"BBBB2222BBBB2222", raw, 5), "carry: a raw PlayFab message from him still reaches the game (none should come, a late one is real)");
	sw[0] = RFX_ENV;
	rfx_put_switch(sw + 1, EB, me, 1, RFX_SW_MIXED);
	ct_from_party(peerB, sw, sizeof sw);
	ct_from_party(peerB, raw, 5);
	check(p->rx_drop_raw && ct_disp_n == 4 && p->c_raw_dropped == 1,
	      "carry: once his SWITCH says PlayFab copies follow, his raw PlayFab messages are left out (his stream has them)");

	/* Steam stalls: nothing confirmed for 1.5 s -> what is not confirmed goes again by PlayFab, later frames both ways */
	sl_test_now = 2000;
	w_broadcast(ns, (int)(UINT_PTR)x, 30, 0x11);
	w_broadcast(ns, (int)(UINT_PTR)z, 20, 0x11);
	int env_before = ct_env_n;
	poll_at(3600);
	int ok3 = ct_env_is(env_before, RFX_DATA, peerB, &f) && f.seq == 3, ok4 = ct_env_is(env_before + 1, RFX_DATA, peerB, &f) && f.seq == 4;
	check(p->tx_party && p->c_resent == 2 && ok3 && ok4 && count_of("CARRY to Bravo: nothing confirmed over Steam for 1.5 s") == 1,
	      "carry: Steam stalls 1.5 s -> both unconfirmed frames go again by PlayFab, in order");
	int fd_before = fd_n;
	env_before = ct_env_n;
	w_broadcast(ns, (int)(UINT_PTR)y, 12, 0x11);
	check(fd_n == fd_before + 1 && ct_env_n == env_before + 1 && ct_env_is(env_before, RFX_DATA, peerB, &f) && f.seq == 5,
	      "carry: after falling back every new frame goes over Steam and by PlayFab");
	/* his frame 3 by PlayFab: to the game, and we confirm by PlayFab too */
	unsigned char env[1 + RFX_HDR + 20];
	env[0] = RFX_ENV;
	rfx_put_data(env + 1, EB, me, 3, 5, 0, z, 20);
	ct_from_party(peerB, env, 1 + RFX_HDR + 20);
	env_before = ct_env_n;
	poll_at(3950); /* (acks by PlayFab: at most one per 300 ms) */
	/* deliveries so far: 1 echo, B's 1 and 2, his raw one, 3 more echoes, then his frame 3 by PlayFab */
	check(ct_disp_n == 8 && ct_from_is(7, L"BBBB2222BBBB2222", z, 20) && p->tx.acked == 5 && ct_env_n > env_before &&
	          ct_env_is(ct_env_n - 1, RFX_ACK, peerB, &f) && f.ack == 3,
	      "carry: his frame by PlayFab reaches the game; we confirm by PlayFab too (Steam may be what failed)");

	/* he leaves: his Steam session stays open 5 s (his goodbye may still be under way), then closes */
	ct_list3(peerA, 0, 0);
	int closed_before = fk_closed;
	tick_at(4000);
	int still_open = fk_closed == closed_before && !p->ptr && !p->sq;
	tick_at(9100);
	check(still_open && fk_closed == closed_before + 1, "carry: a carried player who left keeps his Steam session 5 s, then it closes");

	/* he comes back for another match in the same game run: Steam fell back with him (above), so PlayFab only */
	ct_list3(peerA, peerB, 0);
	tick_at(12000);
	p = sc_by_ptr(peerB);
	fk_push_hello(SID_B, SL_HELLO, 17, SL_CAP_STREAM, EB);
	tick_at(12100);
	cap_clear();
	sl_test_now = 12200;
	sc_lobby(ns, 1, 1, 0, 1);
	check(p && p->ready && !p->tx_stream && sc_decided &&
	          count_of("CARRY with Bravo: not in this match (Steam fell back to PlayFab with that player earlier since the game started)") == 1 &&
	          count_of("CARRY not used in this match (start countdown): no other player has IRoN with the Steam transport and a healthy Steam link") == 1,
	      "carry: a player Steam fell back with is not carried again in this game run, and the log says why");

	/* the health check, from what the pings recorded (bit i = ping seq - i answered; the newest does not count) */
	p->heard_at = 12150;
	p->seq = 9, p->answered = 0x1F0, p->pong_at = 12150, p->srtt = 60; /* of pings 1..8, the three newest unanswered */
	char why[96];
	const char *r1 = sc_link_bad(p, 12200, why);
	int lossy = r1 && lstrcmpA(r1, "3 of its last 8 pings over Steam went unanswered") == 0;
	p->answered = 0x1FE, p->srtt = 450;
	const char *r2 = sc_link_bad(p, 12200, why);
	int slow = r2 && lstrcmpA(r2, "Steam's round trip to that player is 450 ms (PlayFab is likely no worse)") == 0;
	p->srtt = 60, p->pong_at = 4000;
	const char *r3 = sc_link_bad(p, 12200, why);
	int silent = r3 && lstrcmpA(r3, "no answer over Steam for 8 s") == 0;
	p->pong_at = 12150;
	int fine = !sc_link_bad(p, 12200, why);
	p->seq = 3, p->answered = 0, p->pong_at = 0;
	int young = !sc_link_bad(p, 12200, why);
	p->seq = 5, p->answered = 0x1C, p->pong_at = 12150; /* of pings 1..4, the newest unanswered: a quarter is still fine */
	int quarter = !sc_link_bad(p, 12200, why);
	check(lossy && slow && silent && fine && young && quarter,
	      "carry: health check: 3 of 8 pings lost, a 450 ms round trip or no pong for 8 s -> PlayFab; a quarter lost, or under 4 pings so far -> Steam");

	/* the same through the decision: a new game run (the memory is cleared), pings lost -> PlayFab, with the reason */
	for (int i = 0; i < SL_PEERS; i++)
		sc_fell[i] = 0;
	p->seq = 9, p->answered = 0x1F0, p->pong_at = 12150, p->srtt = 60;
	cap_clear();
	sc_lobby(ns, 1, 1, 0, 1);
	check(!p->tx_stream && count_of("CARRY with Bravo: not in this match (3 of its last 8 pings over Steam went unanswered)") == 1,
	      "carry: at the countdown a player whose Steam pings go unanswered is not carried; the log says why");
	p->answered = 0x1FE;
	cap_clear();
	sc_lobby(ns, 1, 1, 0, 1);
	check(p->tx_stream && count_of("CARRY on for this match (start countdown): 1 of 1 players over Steam") == 1,
	      "carry: with his pings answered he is carried in the next lobby");
	sc_reset(p);
	for (int i = 0; i < SL_PEERS; i++)
		sc_fell[i] = 0;

	/* stage 3: B can, C cannot (no IRoN: never answers) */
	for (int k = 0; k < SL_PEERS; k++)
		slp[k].ptr = 0;
	ct_list3(peerA, peerB, peerC);
	fk_n = fk_qn = fd_n = fd_qn = 0;
	ct_env_n = ct_bc_n = ct_disp_n = ct_disp_null = ct_order_n = 0;
	cap_clear();
	tick_at(20000);
	p = sc_by_ptr(peerB);
	me = p ? p->my_epoch : 0;
	fk_push_hello(SID_B, SL_HELLO, 17, SL_CAP_STREAM, EB);
	tick_at(20100);
	sc_by_ptr(peerC)->gave_up = 1; /* C never answered his 8 hellos (no IRoN) */
	sl_test_now = 20200;
	sc_lobby(ns, 1, 1, 0, 1); /* a new lobby window, countdown already running */
	check(p && !p->tx_stream && count_of("CARRY not used in this match (start countdown): 1 of 2 players can take it, and [steam] Mixed=0") == 1,
	      "carry: Mixed=0 and one player without it -> nobody is switched (stage 2 needs everyone)");
	sl_mixed = 1;
	sc_lobby(ns, 1, 1, 0, 1);
	check(p && p->tx_stream && p->tx_mixed && ct_env_is(0, RFX_SWITCH, peerB, &f) && f.flags == RFX_SW_MIXED && !sc_by_ptr(peerC)->tx_stream,
	      "carry (stage 3): Mixed=1 -> B is switched and told PlayFab copies follow; C stays on PlayFab");
	ct_disp_n = 0;
	r = w_broadcast(ns, (int)(UINT_PTR)x, 30, 0x11);
	check(r == 7 && ct_bc_n == 1 && fd_n >= 2 && rfx_parse(fd_buf[fd_n - 1], (unsigned)fd_len[fd_n - 1], &f) && f.type == RFX_DATA && ct_disp_n == 0,
	      "carry (stage 3): a broadcast goes to B over Steam AND by PlayFab to everyone; CrossplayProxy, not us, hands it back to us");

	/* stage 2 with everyone carried, then a player without IRoN joins: B is told first, then PlayFab's copy goes */
	for (int k = 0; k < SL_PEERS; k++)
		slp[k].ptr = 0;
	sl_mixed = 0;
	ct_list3(peerA, peerB, 0);
	tick_at(30000);
	p = sc_by_ptr(peerB);
	me = p->my_epoch;
	fk_push_hello(SID_B, SL_HELLO, 17, SL_CAP_STREAM, EB);
	tick_at(30100);
	sl_test_now = 30200;
	sc_lobby(ns, 1, 1, 0, 1);
	ct_list3(peerA, peerB, peerC);
	ct_env_n = ct_bc_n = ct_order_n = 0;
	w_broadcast(ns, (int)(UINT_PTR)x, 30, 0x11);
	check(p->tx_stream && p->tx_mixed && ct_order_n == 2 && ct_order[0] == 'e' && ct_order[1] == 'b' && ct_env_is(0, RFX_SWITCH, peerB, &f) &&
	          f.flags == RFX_SW_MIXED && f.seq == p->tx_first && count_of("CARRY to Bravo: a player who is not carried to joined") == 1,
	      "carry: a player without it joins after the switch -> B gets the notice by PlayFab first, then PlayFab's broadcast goes out");

	/* the five calls into the dispatcher are patched only all together, and only when each is exactly as expected */
	unsigned char *mem = VirtualAlloc(0, 0x30000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (mem) {
		unsigned char *t = mem + NL_RVA_DISPATCH, *as = mem + NL_RVA_ASSIGN;
		t[0] = as[0] = 0x55, t[1] = as[1] = 0x8b, t[2] = as[2] = 0xec;
		for (int i = 0; i < 5; i++) {
			unsigned char *c = mem + nl_dispatch_calls[i];
			c[0] = 0xE8, *(int *)(c + 1) = (int)(t - (c + 5));
		}
		*(int *)(mem + nl_dispatch_calls[3] + 1) += 4; /* one call goes somewhere else */
		sl_carry_ok = 0;
		int refused = !sc_init(mem) && !sl_carry_ok;
		int untouched = mem[nl_dispatch_calls[0]] == 0xE8 && mem + nl_dispatch_calls[0] + 5 + *(int *)(mem + nl_dispatch_calls[0] + 1) == t;
		*(int *)(mem + nl_dispatch_calls[3] + 1) -= 4;
		int ok = sc_init(mem) && sl_carry_ok && nl_dispatch_orig == t && nl_assign == as;
		for (int i = 0; i < 5; i++) {
			unsigned char *c = mem + nl_dispatch_calls[i];
			ok &= c + 5 + *(int *)(c + 1) == (unsigned char *)sc_dispatch_hook;
		}
		check(refused && untouched && ok, "carry: the five calls into the dispatcher are redirected only all together, only when each is the expected call");
		VirtualFree(mem, 0, MEM_RELEASE);
	} else
		check(0, "carry: scratch buffer for the call sites");

	/* SelfTest as in the test copy: this PC is its own peer, everything it sends to its own Steam ID comes back */
	for (int k = 0; k < SL_PEERS; k++) {
		sc_reset(&slp[k]);
		slp[k].ptr = 0;
	}
	sl_selftest = 1, sc_carry_now = 1, sl_mixed = 0, sl_transport = 1, sl_carry_ok = 1;
	nl_dispatch_orig = (void *)ct_dispatch, nl_assign = (void *)ct_assign; /* (the patching test above pointed them at freed memory) */
	ct_list3(peerA, 0, 0);
	fk_n = fk_qn = fd_n = fd_qn = 0;
	ct_disp_n = 0;
	cap_clear();
	tick_at(35000);
	struct sl_peer *me_p = sc_by_ptr(peerA);
	unsigned mine = me_p ? me_p->my_epoch : 0;
	fk_push_hello(76561198000000001ull, SL_HELLO, 17, SL_CAP_STREAM, mine); /* our own hello comes back */
	tick_at(35100);
	sl_test_now = 35150;
	sc_lobby(ns, 1, 1, 0, 0);
	int sw_at = fd_n - 1;
	if (sw_at >= 0)
		fd_push_raw(76561198000000001ull, fd_buf[sw_at], (unsigned)fd_len[sw_at], SL_DATA_CHANNEL);
	poll_at(35160);
	sl_test_now = 36000;
	unsigned char pulse83[1] = { 0x83 };
	w_broadcast(ns, (int)(UINT_PTR)pulse83, 1, 12);
	int fr = fd_n - 1;
	if (fr >= 0)
		fd_push_raw(76561198000000001ull, fd_buf[fr], (unsigned)fd_len[fr], SL_DATA_CHANNEL);
	poll_at(36010);
	int delivered_self = ct_disp_n == 1 && ct_from_is(0, L"AAAA1111AAAA1111", pulse83, 1);
	int before_ack = fd_n;
	poll_at(36070); /* 50 ms later: our confirmation should go out */
	int ack_sent = fd_n > before_ack && rfx_parse(fd_buf[fd_n - 1], (unsigned)fd_len[fd_n - 1], &f) && f.type == RFX_ACK && f.ack == 1;
	if (fd_n > before_ack)
		fd_push_raw(76561198000000001ull, fd_buf[fd_n - 1], (unsigned)fd_len[fd_n - 1], SL_DATA_CHANNEL);
	poll_at(36080);
	check(me_p && me_p->tx_stream && me_p->rx_started && delivered_self && ack_sent && me_p->tx.acked == 1 && !me_p->tx_party,
	      "carry self test: our own frame comes back to the game as from us, our confirmation goes out and comes back, no fallback");
	sl_selftest = 0, sc_carry_now = 0;

	/* drop watch (stage 4's evidence): B leaves during a match; his game keeps answering over Steam */
	sl_transport = 0;
	for (int k = 0; k < SL_PEERS; k++) {
		sc_reset(&slp[k]);
		slp[k].ptr = 0;
	}
	ct_list3(peerA, peerB, 0);
	fk_n = fk_qn = 0;
	cap_clear();
	tick_at(40000);
	fk_push_hello(SID_B, SL_HELLO, 17, 0, EB);
	tick_at(40100);
	dw_test_match = 0;
	ct_list3(peerA, 0, 0);
	tick_at(40200);
	int not_in_match = count_of("LEFT Bravo during a match") == 0;
	ct_list3(peerA, peerB, 0);
	tick_at(40300);
	fk_push_hello(SID_B, SL_HELLO, 17, 0, EB);
	tick_at(40400);
	dw_test_match = 1;
	ct_list3(peerA, 0, 0);
	tick_at(41000);
	int watching = count_of("LEFT Bravo during a match: watching 15 s") == 1 && fk_last_type() == SL_PING && fk_to[fk_n - 1] == SID_B;
	fk_push(SID_B, SL_PING, 5, 6, 16); /* he still has us in his list: his game pings us */
	tick_at(42000);
	tick_at(56100);
	check(not_in_match && watching && count_of("DROP WATCH Bravo: removed from this match, but his game still answered over Steam") == 1,
	      "drop watch: a player removed during a match whose game still talks to us over Steam is reported (stage 4's case); none outside a match");
	ct_list3(peerA, peerB, 0);
	tick_at(57000);
	fk_push_hello(SID_B, SL_HELLO, 17, 0, EB);
	tick_at(57100);
	ct_list3(peerA, 0, 0);
	tick_at(57200);
	for (DWORD t = 58000; t <= 73000; t += 1000)
		tick_at(t);
	check(count_of("DROP WATCH Bravo: no answer over Steam after he left") == 1, "drop watch: no answer for 15 s -> he left himself or his game stopped");
	dw_test_match = -1;

	/* clean up for the tests after this one */
	for (int k = 0; k < SL_PEERS; k++) {
		sc_reset(&slp[k]);
		slp[k].ptr = 0;
	}
	for (int i = 0; i < SL_PEERS; i++)
		dw[i].sid = 0;
	for (int i = 0; i < SL_PEERS; i++)
		sc_lingering[i].sid = 0;
	orig_vt[21] = save21, orig_vt[22] = save22;
	sl_transport = sl_mixed = sl_carry_ok = 0;
	nl_dispatch_orig = nl_assign = 0;
	sl_msgs = 0, sl_started = 0, sl_broken = 0, sl_ns = 0;
	zero(ns, sizeof ns);
	set_list(2, peerA, peerB);
}

/* ---------------------------------------------------------------- stage 4 (core v24) */
int s4_t_orig __asm__("s4_t_orig");
int s4_t_ecx __asm__("s4_t_ecx");
void *s4_stub_t __asm__("s4_stub_t");
/* CrossplayProxy's call through the leave functor: ECX = the functor's netsys pointer, stack (record, flag); the
 * game's handler returns with ret 8 */
__attribute__((naked, used)) static void s4_t_call(void *ecx, const void *dto, unsigned flag)
{
	__asm__ volatile(
		"pushl %ebx\n\t"
		"movl 8(%esp), %ecx\n\t"
		"pushl 16(%esp)\n\t"
		"pushl 16(%esp)\n\t"
		"call *s4_stub_t\n\t"
		"popl %ebx\n\t"
		"ret\n");
}
__attribute__((naked, used)) static void s4_t_handler(void)
{
	__asm__ volatile("movl $1, s4_t_orig\n\tmovl %ecx, s4_t_ecx\n\tret $8\n");
}
static void test_stage4(void)
{
	static unsigned short bid[17];
	static unsigned char dto[0xd0], svc[0x300], fake_cp[16], fakens[0x100];
	static unsigned char *vt[64];
	static const char B[] = "BBBB2222BBBB2222";
	unsigned char *save_exe = exe_base;
	exe_base = 0; /* no room is open, whatever the tests before left behind */
	zero(slp, sizeof slp);
	for (int i = 0; i < 16; i++)
		bid[i] = (unsigned char)B[i];
	struct sl_peer *p = &slp[0];
	p->ptr = (unsigned char *)0x7000, p->id_len = 16;
	for (int i = 0; i < 16; i++)
		p->id[i] = bid[i];
	lstrcpyA(p->name, "Bravo");
	sl_transport = 1, sl_carry_ok = 1, sl_broken = 0, s4_on = 1, s4_all_mine = 1;
	p->tx_stream = 1, p->rx_started = 1;

	/* his SWITCH says he carries everyone: then (and only then) stage 4 is on */
	int a0 = !s4_active();
	sc_rx_switch(p, 1, RFX_SW_ALL, 0);
	p->rx_all = 1, p->rx_started = 1;
	int a1 = s4_active();
	p->tx_mixed = 1;
	int a2 = !s4_active();
	p->tx_mixed = 0, s4_all_mine = 0;
	int a3 = !s4_active();
	s4_all_mine = 1, slp[1].ptr = (unsigned char *)0x7100; /* a second player who is not carried */
	int a4 = !s4_active();
	slp[1].ptr = 0;
	check(a0 && a1 && a2 && a3 && a4,
	      "stage 4: on only when every other player is carried both ways, said he carries everyone, and our own SWITCH said so too");

	/* the proxy hands the game his removal: kept while his game still reaches us over Steam */
	*(unsigned short **)dto = bid, *(unsigned *)(dto + 0x10) = 16, *(unsigned *)(dto + 0x14) = 31;
	sl_test_now = 100000;
	p->heard_at = 99500;
	cap_clear();
	int h1 = s4_hold_leave(0, dto) == 1 && p->s4_held && count_of("STAGE4 PlayFab lost Bravo: kept") == 1;
	p->heard_at = 95000;
	int h2 = s4_hold_leave(0, dto) == 0 && count_of("STAGE4 PlayFab lost Bravo: passed on to the game") == 1;
	p->heard_at = 99500, p->rx_all = 0;
	int h3 = s4_hold_leave(0, dto) == 0;
	p->rx_all = 1;
	*(unsigned short **)dto = (unsigned short *)L"CCCC3333CCCC3333";
	int h4 = s4_hold_leave(0, dto) == 0;
	*(unsigned short **)dto = bid;
	check(h1 && h2 && h3 && h4,
	      "stage 4: PlayFab's removal is held back while his Steam frames are fresh; passed on when they are not, when stage 4 is off, or for anyone else");

	/* in the room: the game's own handling */
	unsigned char *room = VirtualAlloc(NULL, 0x8ac000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	check(room != 0, "stage 4: test image allocated");
	if (room) {
		exe_base = room, *(void **)(room + RVA_SETUPWIN_PTR) = room;
		cap_clear(), p->s4_held = 0;
		int r1 = s4_hold_leave(0, dto) == 0 && !p->s4_held && count_of("before the match began: passed on to the game") == 1;
		*(void **)(room + RVA_SETUPWIN_PTR) = 0; /* the room is closed: a match */
		int r2 = s4_hold_leave(0, dto) == 1 && p->s4_held;
		check(r1 && r2, "stage 4: a player lost while the room is open leaves it as without IRoN; in a match he is kept");
		exe_base = 0;
		VirtualFree(room, 0, MEM_RELEASE);
	}

	/* the leave functor's jump, as the proxy's call arrives */
	s4_stub_t = (void *)s4_leave_stub, s4_leave_orig = (void *)s4_t_handler;
	s4_t_orig = 0;
	s4_t_call((void *)0x4242, dto, 1);
	int j1 = s4_t_orig == 0;
	p->heard_at = 1000;
	s4_t_call((void *)0x4242, dto, 1);
	check(j1 && s4_t_orig == 1 && s4_t_ecx == 0x4242,
	      "stage 4: held -> the handler is not entered and the call returns as the handler would; otherwise on into it with its ECX");
	p->heard_at = 99500;

	/* this PC lost Party: the proxy's rejoin window, only in its own service object and only from the expected value */
	rf_s4_cp_base = fake_cp;
	vt[0xBC / 4] = fake_cp + S4_CP_WINDOW_SET;
	*(unsigned char ***)svc = vt;
	*(long long *)(svc + 0x278) = S4_WINDOW_GAME;
	int w1 = s4_window(svc, S4_WINDOW_HELD, S4_WINDOW_GAME) && *(long long *)(svc + 0x278) == S4_WINDOW_HELD;
	int w2 = !s4_window(svc, S4_WINDOW_HELD, S4_WINDOW_GAME); /* not the value expected there */
	vt[0xBC / 4] = fake_cp + S4_CP_WINDOW_SET + 1;
	int w3 = !s4_window(svc, S4_WINDOW_GAME, S4_WINDOW_HELD);
	vt[0xBC / 4] = fake_cp + S4_CP_WINDOW_SET;
	int w4 = s4_window(svc, S4_WINDOW_GAME, S4_WINDOW_HELD) && *(long long *)(svc + 0x278) == S4_WINDOW_GAME;
	check(w1 && w2 && w3 && w4, "stage 4: the rejoin window is written only in the proxy's own service object, and only over the value expected there");

	/* each tick: held open while carried frames arrive, back to 20 s 10 s after the last one, and at the match's end */
	*(unsigned char **)(fakens + 0xCC) = svc;
	sl_ns = fakens, s4_service = 0, s4_was = 0, s4_window_odd = 0;
	s4_frame_at = 100000;
	cap_clear();
	s4_tick(101000);
	int t1 = s4_service == svc && *(long long *)(svc + 0x278) == S4_WINDOW_HELD && count_of("STAGE4 on for this match") == 1 &&
	         count_of("rejoin window held open") == 1;
	s4_tick(111000);
	int t2 = !s4_service && *(long long *)(svc + 0x278) == S4_WINDOW_GAME && count_of("back to the game's 20 s (no carried frame for 10 s)") == 1;
	s4_frame_at = 111500;
	s4_tick(112000);
	int t3 = s4_service == svc;
	s4_match_end();
	check(t1 && t2 && t3 && !s4_service && !s4_all_mine && *(long long *)(svc + 0x278) == S4_WINDOW_GAME && count_of("(the match ended)") == 1,
	      "stage 4: the window is held open while carried frames arrive, given back 10 s after the last one and when the match ends");

	/* a player who is not carried joins after the switch: stage 4 ends for the match (self: no PlayFab call here) */
	s4_all_mine = 1, p->tx_mixed = 0, p->self = 1;
	sc_mixed_notice();
	check(!s4_all_mine && !s4_active(), "stage 4: a late player who is not carried ends it for the rest of the match");

	/* the player's object is deleted when he leaves; the entry still holds it until the list is looked at again (100 ms).
	 * The network DLL's send must not see it then: it ended the game (a pure virtual call, 2026-12-23) */
	static const unsigned char frame24[24] = {1};
	unsigned char *s_ptr = p->ptr;
	int s_self = p->self, envs = ct_env_n;
	void *s_ns = sl_ns, *s_send = orig_vt[21];
	orig_vt[21] = (void *)ct_send_to_peer, sl_ns = ns;
	p->self = 0, p->ptr = peerB;
	ct_list3(peerA, 0, 0);
	int g1 = sc_env(p, frame24, 24) == 0 && ct_env_n == envs;
	ct_list3(peerA, peerB, 0);
	int g2 = sc_env(p, frame24, 24) != 0 && ct_env_n == envs + 1;
	p->ptr = s_ptr, p->self = s_self, sl_ns = s_ns, orig_vt[21] = s_send;
	check(g1 && g2, "carry: nothing is sent to a player object that has left the game's list, and everything to one still in it");

	sc_reset(p);
	zero(slp, sizeof slp);
	sl_transport = sl_carry_ok = 0, s4_all_mine = 0, s4_service = 0, s4_was = 0, s4_frame_at = 0, sl_ns = 0;
	rf_s4_cp_base = 0, s4_leave_orig = 0, exe_base = save_exe;
}
