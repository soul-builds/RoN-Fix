/* ------------------------------------------------------------------ carry (stages 2 and 3, core v22)
 * Included at the end of steamlink.c. The game's traffic between IRoN players goes over Steam instead of PlayFab
 * Party (plan and reasons in reverse/steam-transport.md, "The port"). On by default since core v23 ([steam]
 * Transport=0 switches it off); each match decides by itself, per player, in sc_why_not (no setting for players).
 *
 * Send side (w_broadcast / w_send_to_peer in netproxy.c call sc_out first):
 *   - At the host's start countdown (sc_lobby), this PC switches each player whose hello announced SL_CAP_STREAM and
 *     whose link is healthy: a SWITCH marker ("my stream to you starts at frame N") goes by PlayFab and by Steam,
 *     and from then on every message to that player is a numbered frame over Steam. Stage 2: only when EVERY other
 *     player can take it. Stage 3 ([steam] Mixed=1): also when some cannot; they keep getting PlayFab exactly as
 *     today, because the PlayFab broadcast still goes out, and the carried players drop that copy (SWITCH flag).
 *   - When every other player is carried, a broadcast makes no PlayFab call at all, and this PC hands the message
 *     to itself through the network DLL's own receive entry, synchronously, as CrossplayProxy does after a
 *     successful PlayFab broadcast (the game needs its own turn data back; reverse/steam-transport.md, "Echo").
 *   - Every frame is kept (rfx_sq) until the other side confirms it. If Steam stalls (nothing confirmed for 1.5 s),
 *     refuses a message or loses the session, everything unconfirmed goes again by PlayFab, wrapped in an envelope
 *     (RFX_ENV + frame, sent to that one player), and every later frame goes both ways for the rest of the match.
 *     The receiver takes each number once, so nothing is lost and nothing doubles.
 * Receive side:
 *   - Steam frames: steamlink.c's sl_data_poll (every pass of the game's network pump) -> sc_frame_in.
 *   - PlayFab: CrossplayProxy hands every message to the network DLL's dispatcher (0x10019AE0) from five call
 *     sites; those five calls go through sc_dispatch_hook. An envelope from a carrying player is taken out there
 *     (never reaches the game), and so is a raw PlayFab copy from a player whose SWITCH said copies follow. To drop
 *     a message the hook calls the dispatcher with no data: it then only frees the sender string, as it always does.
 *   - Frames due for the game (rfx_iq: in order, exactly once, never skipping) go into that same dispatcher with the
 *     sender's PlayFab id, built with the DLL's own std::wstring::assign: from there the DLL handles its packets
 *     (0x80-0x88) and queues the rest for the game exactly as for a PlayFab message. Checked live 2026-11-29
 *     (tools/frida/dispatch_check.py: 20 of 20 came out of the game's queue with the right sender and bytes).
 * Everything runs on the game's main thread. Any unexpected code at the five call sites: carrying stays off. */

#define SC_SQ_BYTES (512u * 1024) /* per carried player: frames not yet confirmed (a power of 2) */
#define SC_IQ_BYTES (256u * 1024) /* per player: his early frames, waiting for a missing one */
#define SC_STALL_MS 1500          /* nothing confirmed over Steam for this long: fall back to PlayFab */
#define SC_RESEND_MS 3000         /* on PlayFab: unconfirmed frames are sent again this often */
#define SC_STATE_EVERY 1000       /* Steam's session state is asked this often while carrying */
#define SC_LINGER_MS 5000         /* a carried player who left: his session stays open this long (his goodbye) */
#define SC_ENV_ACK_EVERY 300
#define SC_HEARD_MS 10000         /* a player not heard on the link for this long is not switched */
#define SC_MIN_PINGS 4            /* the health check needs this many answered-or-not pings to judge */
#define SC_PONG_MS 6000           /* ... the last pong at most this old */
#define SC_MAX_RTT 400            /* ... and Steam's smoothed round trip at most this (ms) */

/* The network DLL, CrossplayNetLib_orig.dll of 2024-06-20: C_dispatch_network_message (thiscall: network object,
 * std::wstring sender by value = 6 dwords, data, len; ret 0x20), the five `call` instructions to it (the receive
 * lambda 0x100173DD and four forwarding thunks), and std::wstring::assign(this, const wstring *, pos, count). */
#define NL_RVA_DISPATCH 0x19ae0
#define NL_RVA_ASSIGN 0x1d610
static const unsigned nl_dispatch_calls[5] = { 0x173dd, 0x22997, 0x23db2, 0x24792, 0x254b2 };
typedef void(THISCALL *nl_dispatch_fn)(void *, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, const void *, unsigned);
typedef void *(THISCALL *nl_assign_fn)(void *, const void *, unsigned, unsigned);
static void *nl_dispatch_orig, *nl_assign;
static int sc_carry_now;   /* [steam] CarryNow=1 (with SelfTest, one-PC tests): switch in the lobby at once */
static int sc_decided;     /* this lobby window: the switch decision was taken */
static unsigned sc_echoes; /* our own broadcasts handed back to us (all players carried) */
static unsigned char sc_buf[1 + RFX_HDR + RFX_MAX_MSG]; /* envelopes, SWITCHes and resends (main thread) */
static struct {
	unsigned long long sid;
	DWORD until;
} sc_lingering[SL_PEERS];

/* stage 4 (below, core v24): set by the switch, used by the late-joiner notice */
static int s4_on = 1;   /* [steam] Survive */
static int s4_all_mine; /* this match: our SWITCH told every other player that we carry them all */
static DWORD s4_frame_at; /* the last carried frame from anyone */

/* ---- who */
static int sc_wants_lobby(void) { return sl_transport && sl_carry_ok; }
static int sc_reads(const struct sl_peer *p)
{
	return sl_transport && sl_carry_ok && p->ptr && p->ready && (p->caps & SL_CAP_STREAM) && p->their_epoch;
}
static unsigned sc_rx_acked(const struct sl_peer *p)
{
	return p->rx_started && p->iq ? rfx_iq_acked(p->iq) : p->rx.next - 1;
}
static struct sl_peer *sc_by_ptr(const unsigned char *q)
{
	for (int k = 0; k < SL_PEERS; k++)
		if (q && slp[k].ptr == q)
			return &slp[k];
	return 0;
}
static int sc_any_reads(void)
{
	for (int k = 0; k < SL_PEERS; k++)
		if (sc_reads(&slp[k]))
			return 1;
	return 0;
}
/* the network DLL's player list: count at +4, pointers from +8 */
static int sc_listed(void *ns, const unsigned char *q)
{
	int n = *(int *)((char *)ns + 4);
	unsigned char **list = (unsigned char **)((char *)ns + 8);
	for (int i = 0; i < n && i < 8; i++)
		if (list[i] == q)
			return 1;
	return 0;
}
/* his PlayFab entity id (std::wstring at peer+0x2C): how CrossplayProxy names the sender of a message */
static void sc_peer_id(struct sl_peer *p)
{
	unsigned char s[24];
	p->id_len = 0;
	if (!p->ptr || !safe_read(p->ptr + PEER_ID, s, 24))
		return;
	unsigned size = *(unsigned *)(s + 16), cap = *(unsigned *)(s + 20);
	if (!size || size > 63 || (cap <= 7 && size > 7))
		return;
	if (!safe_read(cap > 7 ? *(const void **)s : (const void *)(p->ptr + PEER_ID), p->id, (int)size * 2))
		return;
	p->id_len = (int)size;
}
/* the sender named by the 6 dwords of a std::wstring passed by value */
static struct sl_peer *sc_by_id(const unsigned *w)
{
	unsigned size = w[4], cap = w[5];
	if (!size || size > 63 || (cap <= 7 && size > 7))
		return 0;
	const unsigned short *s = cap > 7 ? (const unsigned short *)(UINT_PTR)w[0] : (const unsigned short *)w;
	if (!s)
		return 0;
	for (int k = 0; k < SL_PEERS; k++) {
		struct sl_peer *p = &slp[k];
		if (!p->ptr || p->id_len != (int)size)
			continue;
		int i = 0;
		while (i < (int)size && p->id[i] == s[i])
			i++;
		if (i == (int)size)
			return p;
	}
	return 0;
}
static int sc_session_state(const struct sl_peer *p)
{
	struct sl_ident id;
	unsigned char st[256];
	for (int i = 0; i < 256; i++)
		st[i] = 0;
	sl_ident_of(&id, p->sid);
	return ((sl_info_fn)(*(void ***)sl_msgs)[5])(sl_msgs, &id, NULL, st);
}
/* players Steam fell back to PlayFab with: not carried again until the game is restarted (one stall per game run is
 * enough to learn that this pair's Steam path does not hold) */
static unsigned long long sc_fell[SL_PEERS];
static void sc_remember_fall(unsigned long long sid)
{
	for (int i = 0; i < SL_PEERS; i++)
		if (sc_fell[i] == sid)
			return;
	for (int i = 0; i < SL_PEERS; i++)
		if (!sc_fell[i]) {
			sc_fell[i] = sid;
			return;
		}
	sc_fell[SL_PEERS - 1] = sid;
}
static int sc_fell_with(unsigned long long sid)
{
	for (int i = 0; i < SL_PEERS; i++)
		if (sid && sc_fell[i] == sid)
			return 1;
	return 0;
}
/* What Steam's path to this player looked like lately, from the Steam link's pings (one every 2 s): NULL = fine, or
 * too few pings to tell (a link that just came up: the 1.5 s fallback covers a bad one). The last 16 pings count,
 * not the newest (it may still be under way). */
static const char *sc_link_bad(const struct sl_peer *p, DWORD now, char why[96])
{
	unsigned n = p->seq > 1 ? p->seq - 1 : 0, got = 0;
	if (p->self || n < SC_MIN_PINGS)
		return NULL;
	if (n > 16)
		n = 16;
	for (unsigned i = 1; i <= n; i++)
		got += p->answered >> i & 1;
	if ((n - got) * 4 > n)
		wsprintfA(why, "%u of its last %u pings over Steam went unanswered", n - got, n);
	else if (!p->pong_at || now - p->pong_at > SC_PONG_MS)
		wsprintfA(why, "no answer over Steam for %u s", p->pong_at ? (unsigned)(now - p->pong_at) / 1000 : SC_PONG_MS / 1000);
	else if (p->srtt > SC_MAX_RTT)
		wsprintfA(why, "Steam's round trip to that player is %u ms (PlayFab is likely no worse)", p->srtt);
	else
		return NULL;
	return why;
}
/* healthy enough to switch to: hello with the capability, heard lately, Steam session connected, pings answered,
 * and no fallback with this player earlier in this game run. NULL = yes; otherwise why not. */
static const char *sc_why_not(const struct sl_peer *p, DWORD now, char why[96])
{
	if (!sc_reads(p))
		return "that player's IRoN does not take the Steam transport (an older release, or Transport=0 there)";
	if (!p->heard_at || now - p->heard_at >= SC_HEARD_MS)
		return "nothing heard from that player over Steam for 10 s";
	if (!p->self && sc_session_state(p) != 3)
		return "the Steam session to that player is not connected";
	if (sc_fell_with(p->sid))
		return "Steam fell back to PlayFab with that player earlier since the game started";
	return sc_link_bad(p, now, why);
}

/* ---- memory (heap, only while carrying) */
static struct rfx_sq *sc_sq(struct sl_peer *p)
{
	if (!p->sq) {
		unsigned char *m = HeapAlloc(GetProcessHeap(), 0, sizeof(struct rfx_sq) + SC_SQ_BYTES);
		if (!m)
			return 0;
		p->sq = (struct rfx_sq *)m;
		rfx_sq_init(p->sq, m + sizeof(struct rfx_sq), SC_SQ_BYTES);
	}
	return p->sq;
}
static struct rfx_iq *sc_iq(struct sl_peer *p)
{
	if (!p->iq) {
		unsigned char *m = HeapAlloc(GetProcessHeap(), 0, sizeof(struct rfx_iq) + SC_IQ_BYTES);
		if (!m)
			return 0;
		p->iq = (struct rfx_iq *)m;
		rfx_iq_init(p->iq, m + sizeof(struct rfx_iq), SC_IQ_BYTES);
	}
	return p->iq;
}
/* an entry goes back to plain PlayFab (it left, or the other side's entry changed) */
static void sc_reset(struct sl_peer *p)
{
	if (p->sq)
		HeapFree(GetProcessHeap(), 0, p->sq);
	if (p->iq)
		HeapFree(GetProcessHeap(), 0, p->iq);
	p->sq = 0, p->iq = 0;
	p->tx_stream = p->tx_mixed = p->tx_party = p->rx_started = p->rx_drop_raw = p->rx_all = p->s4_held = 0;
	p->tx_first = 0;
	p->state_at = p->resend_at = p->env_heard_at = p->env_ack_at = 0;
	p->env_ack_sent = 0;
	p->c_sent = p->c_env = p->c_resent = p->c_delivered = p->c_raw_dropped = p->c_failed = p->c_echo = 0;
}

/* ---- into the game */
static void sc_dispatch_as(void *ns, const unsigned char *peer, const void *d, unsigned n)
{
	unsigned s[6] = { 0, 0, 0, 0, 0, 7 }; /* an empty std::wstring, as the DLL builds one */
	((nl_assign_fn)nl_assign)(s, peer + PEER_ID, 0, 0xffffffffu);
	/* the dispatcher frees the string itself (heap buffer once the id is longer than 7 characters) */
	((nl_dispatch_fn)nl_dispatch_orig)(ns, s[0], s[1], s[2], s[3], s[4], s[5], d, n);
}
static void sc_deliver(struct sl_peer *p, const unsigned char *d, unsigned n)
{
	void *ns = sl_ns;
	if (!ns || !p->ptr || !sc_listed(ns, p->ptr))
		return; /* he has left: the game drops messages from players no longer listed, so do we */
	if (n >= 5 && d[0] == 0x81)
		rc_removed(ns, d); /* reconnect.c */
	sc_dispatch_as(ns, p->ptr, d, n);
	p->c_delivered++;
}
static void sc_deliver_due(struct sl_peer *p)
{
	const unsigned char *d;
	unsigned n;
	while (p->iq && rfx_iq_take(p->iq, &d, &n))
		sc_deliver(p, d, n);
}
static void sc_for_game(struct sl_peer *p, unsigned seq, const unsigned char *d, unsigned n)
{
	struct rfx_iq *q = sc_iq(p);
	if (q && rfx_iq_offer(q, seq, d, n) == 1) {
		sc_deliver(p, d, n);
		sc_deliver_due(p);
	}
}
/* his SWITCH, by PlayFab (via_party) or by Steam: his stream starts at `first` */
static void sc_rx_switch(struct sl_peer *p, unsigned first, int flags, int via_party)
{
	struct rfx_iq *q = sc_iq(p);
	if (!q)
		return;
	if (!p->rx_started) {
		rfx_iq_start(q, first);
		p->rx_started = 1;
		logline("CARRY from %s: his messages come over Steam from now on (from frame %u; the switch came by %s)", p->name, first,
		        via_party ? "PlayFab" : "Steam");
		sc_deliver_due(p);
	}
	if ((flags & RFX_SW_ALL) && !p->rx_all) {
		p->rx_all = 1;
		logline("CARRY from %s: he carries every other player and keeps players PlayFab loses (stage 4)", p->name);
	}
	/* Only PlayFab's copy of the SWITCH decides about PlayFab copies: PlayFab keeps the order of his messages, so
	 * every raw message he sent before it has arrived already. */
	if (via_party) {
		int drop = (flags & RFX_SW_MIXED) != 0;
		if (drop && !p->rx_drop_raw)
			logline("CARRY from %s: PlayFab copies of his broadcasts follow too (players without IRoN are in the lobby): left out here",
			        p->name);
		p->rx_drop_raw = drop;
	}
}
/* steamlink.c, sl_frame_in: a carried frame (or a SWITCH) over Steam, epochs already checked */
static void sc_frame_in(struct sl_peer *p, const struct rfx_frame *f, DWORD now)
{
	if (!p->self)
		s4_frame_at = now ? now : 1;
	if (f->type == RFX_SWITCH)
		sc_rx_switch(p, f->seq, f->flags, 0);
	else if (f->type == RFX_DATA)
		sc_for_game(p, f->seq, f->payload, f->len);
}
/* a frame that came by PlayFab, in an envelope */
static void sc_envelope_in(struct sl_peer *p, const struct rfx_frame *f, DWORD now)
{
	if (f->your_epoch != p->my_epoch || f->my_epoch != p->their_epoch) {
		p->stale++;
		return;
	}
	p->heard_at = now ? now : 1;
	p->env_heard_at = now ? now : 1;
	rfx_tx_ack(&p->tx, f->ack, now);
	if (p->sq)
		rfx_sq_ack(p->sq, p->tx.acked);
	if (f->type == RFX_SWITCH)
		sc_rx_switch(p, f->seq, f->flags, 1);
	else if (f->type == RFX_DATA && !(f->flags & RFX_F_MIRROR))
		sc_for_game(p, f->seq, f->payload, f->len);
}

/* The five calls by which CrossplayProxy's messages reach the network DLL's dispatcher come here first. */
static void THISCALL sc_dispatch_hook(void *self, unsigned w0, unsigned w1, unsigned w2, unsigned w3, unsigned w4, unsigned w5,
                                      const unsigned char *data, unsigned len)
{
	nl_dispatch_fn orig = (nl_dispatch_fn)nl_dispatch_orig;
	if (data && len >= 5 && data[0] == 0x81) { /* reconnect.c */
		unsigned id[6] = { w0, w1, w2, w3, w4, w5 };
		if (!rc_request(self, id, data)) {
			orig(self, w0, w1, w2, w3, w4, w5, NULL, 0); /* no data: the DLL only frees the sender string */
			return;
		}
	}
	if (data && len && sc_any_reads()) {
		unsigned w[6] = { w0, w1, w2, w3, w4, w5 };
		struct sl_peer *p = sc_by_id(w);
		if (p && sc_reads(p)) {
			struct rfx_frame f;
			if (data[0] == RFX_ENV && len <= 1 + RFX_HDR + RFX_MAX_MSG && rfx_env_parse(data, len, &f)) {
				orig(self, w0, w1, w2, w3, w4, w5, NULL, 0); /* no data: the DLL only frees the sender string */
				sc_envelope_in(p, &f, SL_NOW());
				return;
			}
			if (p->rx_drop_raw) {
				p->c_raw_dropped++;
				orig(self, w0, w1, w2, w3, w4, w5, NULL, 0);
				return;
			}
		}
	}
	orig(self, w0, w1, w2, w3, w4, w5, data, len);
}

/* ---- out */
/* one frame (already at buf) to one player by PlayFab, wrapped: 1 = PlayFab took it */
static int sc_env(struct sl_peer *p, const unsigned char *frame, unsigned n)
{
	if (frame != sc_buf + 1) {
		volatile unsigned char *o = sc_buf + 1;
		for (unsigned i = 0; i < n; i++)
			o[i] = frame[i];
	}
	sc_buf[0] = RFX_ENV;
	p->c_env++;
	/* The list as it is now, not as of steam_tick's last look (up to 100 ms ago): the DLL deletes a player's object the
	 * moment he or this PC leaves, and its send asks the object for its name (pure virtual call, abort(): the game was
	 * gone without a word when both left a match, until core v35; found 2026-12-23 with two copies in one room). */
	if (!sl_ns || !p->ptr || !sc_listed(sl_ns, p->ptr))
		return 0;
	int sent;
	RQ_GAME(sent = ((m4)orig_vt[21])(sl_ns, (int)(UINT_PTR)sc_buf, (int)n + 1, (int)(UINT_PTR)p->ptr, 0) & 0xff);
	return sent;
}
static void sc_resend_all(struct sl_peer *p, DWORD now)
{
	unsigned seq, ack = sc_rx_acked(p);
	int fl;
	for (unsigned i = 0; p->sq; i++) {
		unsigned len = rfx_sq_get(p->sq, i, &seq, &fl, sc_buf + 1 + RFX_HDR);
		if (!len)
			break;
		sc_env(p, sc_buf + 1, rfx_put_data_head(sc_buf + 1, p->my_epoch, p->their_epoch, seq, ack, fl, len));
		p->c_resent++;
	}
	p->resend_at = now;
}
static void sc_fall_back(struct sl_peer *p, const char *why, DWORD now)
{
	if (p->tx_party)
		return;
	p->tx_party = 1;
	if (!p->self)
		sc_remember_fall(p->sid);
	logline("CARRY to %s: %s: what is not confirmed yet (%u frames) goes again by PlayFab, and every later frame goes both ways%s",
	        p->name, why, p->sq ? p->sq->en : 0, p->self ? "" : " (PlayFab only with this player until the game is restarted)");
	sc_resend_all(p, now);
}
/* the message is at sl_frame + RFX_HDR */
static void sc_send(struct sl_peer *p, int flags, unsigned len, DWORD now)
{
	struct rfx_sq *q = sc_sq(p);
	unsigned ack = sc_rx_acked(p);
	unsigned seq = rfx_tx_send(&p->tx, now, len);
	if (q && !rfx_sq_add(q, seq, flags, sl_frame + RFX_HDR, len) && q->full == 1)
		logline("CARRY to %s: %u KB not confirmed: frames are no longer kept for sending again", p->name, SC_SQ_BYTES / 1024);
	unsigned n = rfx_put_data_head(sl_frame, p->my_epoch, p->their_epoch, seq, ack, flags, len);
	p->ack_sent = ack, p->ack_at = now;
	p->c_sent++;
	if (sl_send_frame(p->sid, sl_frame, n, SL_SEND_RELIABLE | SL_SEND_NONAGLE | SL_SEND_AUTORESTART) != 1) {
		p->c_failed++;
		if (!p->tx_party) {
			sc_fall_back(p, "Steam did not take a message", now); /* sends this one again too */
			return;
		}
	}
	if (p->tx_party)
		sc_env(p, sl_frame, n);
}
/* some other player in the list is not carried to: PlayFab's broadcast has to go out too */
static int sc_raw_needed(void *ns)
{
	int n = *(int *)((char *)ns + 4);
	unsigned char **list = (unsigned char **)((char *)ns + 8);
	for (int i = 0; i < n && i < 8; i++) {
		unsigned flags = 0;
		if (!list[i] || !safe_read(list[i] + PEER_FLAGS, &flags, 4))
			continue;
		if ((flags & 4) && !sl_selftest)
			continue; /* this PC */
		struct sl_peer *p = sc_by_ptr(list[i]);
		if (!p || !p->tx_stream)
			return 1;
	}
	return 0;
}
/* the SWITCH (again, with flags) to one player: by PlayFab (for the order) and by Steam; 1 = PlayFab took it */
static int sc_send_switch(struct sl_peer *p, int flags)
{
	unsigned n = rfx_put_switch(sc_buf + 1, p->my_epoch, p->their_epoch, p->tx_first, (unsigned)flags);
	int by_party = p->self ? 1 : sc_env(p, sc_buf + 1, n);
	sl_send_frame(p->sid, sc_buf + 1, n, SL_SEND_RELIABLE | SL_SEND_NONAGLE | SL_SEND_AUTORESTART);
	return by_party;
}
/* PlayFab copies of broadcasts are about to go out while some carried players were told there would be none */
static void sc_mixed_notice(void)
{
	for (int k = 0; k < SL_PEERS; k++) {
		struct sl_peer *p = &slp[k];
		if (!p->ptr || !p->tx_stream || p->tx_mixed)
			continue;
		p->tx_mixed = 1;
		s4_all_mine = 0; /* not every player is carried any more: stage 4 ends for this match */
		sc_send_switch(p, RFX_SW_MIXED);
		logline("CARRY to %s: a player who is not carried to joined: PlayFab copies of broadcasts go out again (he leaves them out)",
		        p->name);
	}
}
static int sc_self_carried(void)
{
	for (int k = 0; k < SL_PEERS; k++)
		if (slp[k].ptr && slp[k].self && slp[k].tx_stream)
			return 1;
	return 0;
}
/* netproxy.c, w_broadcast (peer NULL) and w_send_to_peer, before PlayFab. 1 = handled: the caller returns *ret
 * and makes no PlayFab call. 0 = PlayFab as before (a broadcast may also have gone to carried players here). */
static int sc_out(void *ns, const unsigned char *peer, const void *data, int len, int *ret)
{
	if (!sl_transport || !sl_carry_ok || !sl_msgs || sl_broken || !ns || !data || len < 1 || len > RFX_MAX_MSG)
		return 0;
	DWORD now = SL_NOW();
	sl_ns = ns;
	if (peer) {
		struct sl_peer *p = sc_by_ptr(peer);
		if (!p || !p->tx_stream || !safe_read(data, sl_frame + RFX_HDR, len))
			return 0;
		sc_send(p, RFX_F_DIRECT, (unsigned)len, now);
		*ret = 1; /* the file transfer sends again on 0 */
		return 1;
	}
	int any = 0;
	for (int k = 0; k < SL_PEERS; k++)
		any |= slp[k].ptr && slp[k].tx_stream;
	if (!any || !safe_read(data, sl_frame + RFX_HDR, len))
		return 0;
	int raw = sc_raw_needed(ns);
	if (raw)
		sc_mixed_notice(); /* before PlayFab's copy goes out */
	for (int k = 0; k < SL_PEERS; k++)
		if (slp[k].ptr && slp[k].tx_stream)
			sc_send(&slp[k], 0, (unsigned)len, now);
	if (raw)
		return 0; /* PlayFab's broadcast as before: it reaches the others, and CrossplayProxy hands it back to us */
	if (!sc_self_carried()) { /* (SelfTest: our own frames come back over Steam instead) */
		unsigned char *local = *(unsigned char **)((char *)ns + NETSYS_LOCAL);
		if (local) {
			sc_dispatch_as(ns, local, data, (unsigned)len);
			sc_echoes++;
		}
	}
	*ret = 1;
	return 1;
}

/* ---- the switch (netproxy.c, lobby_tick) */
static int sc_start(struct sl_peer *p, int mixed, int all, DWORD now)
{
	if (p->tx_stream)
		return 1;
	if (!sc_sq(p) || !sc_iq(p)) {
		logline("CARRY to %s: not used (no memory)", p->name);
		return 0;
	}
	p->tx_first = p->tx.next_seq;
	if (!sc_send_switch(p, (mixed ? RFX_SW_MIXED : 0) | (all ? RFX_SW_ALL : 0)) && mixed) {
		logline("CARRY to %s: not used (PlayFab did not take the switch marker)", p->name);
		return 0;
	}
	p->tx_stream = 1, p->tx_mixed = mixed;
	p->state_at = p->resend_at = now;
	logline("CARRY to %s: on, from frame %u%s", p->name, p->tx_first,
	        mixed ? " (PlayFab copies of broadcasts still go to everyone: some players are not carried)" : "");
	return 1;
}
/* 1 = decided (switched, or logged why not); 0 = a player's link is still being set up (hello sent, no answer yet,
 * not given up): ask again on the next tick. At match start (last) the decision is taken with what is there.
 * (Lobby self-test 2026-11-29: the decision fell 1 ms before the link to ourselves was ready and was never taken
 * again.) A player who can never take part (no Steam ID, no answer to 8 hellos) does not hold it up. */
static int sc_switch(void *ns, DWORD now, const char *why, int last)
{
	int n = *(int *)((char *)ns + 4), remote = 0, nc = 0, started = 0, pending = 0, nr = 0;
	unsigned char **list = (unsigned char **)((char *)ns + 8);
	struct sl_peer *cand[SL_PEERS], *refused[SL_PEERS];
	const char *reason[SL_PEERS];
	static char whys[SL_PEERS][96];
	for (int i = 0; i < n && i < 8; i++) {
		unsigned flags = 0;
		if (!list[i] || !safe_read(list[i] + PEER_FLAGS, &flags, 4))
			continue;
		if ((flags & 4) && !sl_selftest)
			continue;
		remote++;
		struct sl_peer *p = sc_by_ptr(list[i]);
		if (!p) {
			char sid[40];
			unsigned long long v;
			read_wstring(list[i] + 0x5c, sid, sizeof sid);
			pending += sl_parse_sid(sid, &v); /* a Steam ID but no link entry yet: the next sync makes it */
			continue;
		}
		if (!p->ready) {
			pending += !p->gave_up; /* hello out, no answer yet; one who never answered has no IRoN */
			continue;
		}
		const char *r = sc_why_not(p, now, whys[nr < SL_PEERS ? nr : SL_PEERS - 1]);
		if (!r) {
			if (nc < SL_PEERS)
				cand[nc++] = p;
		} else if (nr < SL_PEERS && (p->caps & SL_CAP_STREAM))
			refused[nr] = p, reason[nr++] = r; /* has it, but not now: said in the log */
	}
	if (!remote)
		return last;
	if (pending && !last)
		return 0;
	for (int i = 0; i < nr; i++)
		logline("CARRY with %s: not in this match (%s)", refused[i]->name, reason[i]);
	if (!nc) {
		logline("CARRY not used in this match (%s): no other player has IRoN with the Steam transport and a healthy Steam link", why);
		return 1;
	}
	int mixed = nc < remote;
	if (mixed && !sl_mixed) {
		logline("CARRY not used in this match (%s): %d of %d players can take it, and [steam] Mixed=0 (only when everyone can)", why, nc,
		        remote);
		return 1;
	}
	int all = !mixed && s4_on; /* stage 4: we tell every player that we carry them all */
	for (int i = 0; i < nc; i++)
		started += sc_start(cand[i], mixed, all, now);
	s4_all_mine = all && started == remote;
	logline("CARRY on for this match (%s): %d of %d players over Steam%s", why, started, remote,
	        started < remote ? "; the others stay on PlayFab" : "");
	return 1;
}
static void sc_lobby(void *ns, int setup_open, int opened_now, int closed_now, int countdown)
{
	if (!sl_transport || !sl_carry_ok)
		return;
	if (opened_now)
		sc_decided = 0;
	if (sc_decided || !sl_started || sl_broken || !sl_msgs || !ns)
		return;
	if (!(countdown || closed_now || (sc_carry_now && setup_open)))
		return;
	sl_ns = ns;
	sc_decided = sc_switch(ns, SL_NOW(), countdown ? "start countdown" : closed_now ? "match start" : "CarryNow test", closed_now);
}

/* ---- every pass of the network pump (steamlink.c, sl_data_poll), for a player who announced carrying */
static void sc_tick(struct sl_peer *p, DWORD now)
{
	if (p->tx_stream) {
		unsigned oldest = rfx_tx_oldest(&p->tx, now);
		if (!p->tx_party && oldest > SC_STALL_MS)
			sc_fall_back(p, "nothing confirmed over Steam for 1.5 s", now);
		else if (!p->tx_party && !p->self && now - p->state_at >= SC_STATE_EVERY) {
			p->state_at = now;
			int st = sc_session_state(p);
			if (st == 0 || st == 4 || st == 5)
				sc_fall_back(p, st == 4 ? "the Steam session was closed by the other side" : "the Steam session is lost", now);
		}
		if (p->tx_party && oldest > SC_RESEND_MS && now - p->resend_at >= SC_RESEND_MS)
			sc_resend_all(p, now);
	}
	/* his frames come by PlayFab: confirm by PlayFab too (Steam may be what failed between us) */
	if (p->env_heard_at && now - p->env_heard_at < 5000) {
		unsigned acked = sc_rx_acked(p);
		if ((acked != p->env_ack_sent && now - p->env_ack_at >= SC_ENV_ACK_EVERY) || now - p->env_ack_at >= 1000) {
			unsigned highest = p->iq ? p->iq->highest : 0;
			sc_env(p, sc_buf + 1, rfx_put_ack(sc_buf + 1, p->my_epoch, p->their_epoch, acked, highest));
			p->env_ack_sent = acked, p->env_ack_at = now;
		}
	}
}

/* ---- a carried player left the list: his session stays open a little (frames still on the way, his goodbye) */
static int sc_linger(struct sl_peer *p, DWORD now)
{
	if (!p->tx_stream && !p->rx_started)
		return 0;
	for (int i = 0; i < SL_PEERS; i++)
		if (!sc_lingering[i].sid) {
			sc_lingering[i].sid = p->sid;
			sc_lingering[i].until = now + SC_LINGER_MS;
			return 1;
		}
	return 0;
}
static void sc_linger_tick(DWORD now)
{
	for (int i = 0; i < SL_PEERS; i++) {
		if (!sc_lingering[i].sid || (int)(now - sc_lingering[i].until) < 0)
			continue;
		if (!sl_find(sc_lingering[i].sid)) { /* (back in the list already: his new entry keeps the session) */
			struct sl_ident id;
			sl_ident_of(&id, sc_lingering[i].sid);
			((sl_close_fn)(*(void ***)sl_msgs)[3])(sl_msgs, &id);
		}
		sc_lingering[i].sid = 0;
	}
}

/* ---- every 30 s with the STEAM line, and when a player leaves */
static void sc_log(struct sl_peer *p, const char *why)
{
	struct rfx_iq *q = p->iq;
	unsigned held = q ? q->held : 0, rep = q ? q->repeated : 0, room = q ? q->no_room : 0;
	if (!p->c_sent && !p->c_delivered && !p->c_raw_dropped && !p->c_env && !held && !rep)
		return;
	logline("CARRY %s: sent %u over Steam (%u failed), %u by PlayFab (%u sent again); handed to the game %u (%u early, held; %u repeats; "
	        "%u without room); %u PlayFab copies left out; to him %s, from him %s (%s)",
	        p->name, p->c_sent, p->c_failed, p->c_env, p->c_resent, p->c_delivered, held, rep, room, p->c_raw_dropped,
	        !p->tx_stream ? "PlayFab" : p->tx_party ? "Steam + PlayFab (fell back)" : "Steam", p->rx_started ? "Steam" : "PlayFab", why);
	p->c_sent = p->c_failed = p->c_env = p->c_resent = p->c_delivered = p->c_raw_dropped = p->c_echo = 0;
	if (q)
		rfx_iq_report_done(q);
}

/* ---- drop watch (stage 4's evidence, core v22; on with the Steam link, Shadow=1)
 * Stage 4 would keep a player whom PlayFab removed while Steam still reaches him. Whether that ever happens in
 * this group is unknown: in the logs so far every player who left a match did so himself (he leaves the network
 * list first, PlayFab's lobby follows), and keeping someone in one game but not in another desyncs the match, so
 * nothing is overruled on a guess (reverse/steam-transport.md, "Stage 4"). This measures it instead: when a player
 * with the Steam link leaves the list while a match runs, we keep pinging him for 15 s. His IRoN answers only
 * players still in HIS list, so an answer means his game still plays with us: he was cut off while reachable, the
 * case stage 4 is for. No answer: he really left, or his game stopped. Only log lines; nothing changes. */
#define DW_MS 15000
static struct {
	unsigned long long sid;
	char name[48];
	DWORD since, ping_at;
	unsigned sent, got;
} dw[SL_PEERS];
static unsigned dw_frame;
static DWORD dw_frame_at; /* when the game's frame counter last moved: a match runs */
#ifdef RONFIX_TEST
static int dw_test_match = -1; /* tests: 1/0 instead of reading the game */
#endif
static int dw_in_match(DWORD now)
{
#ifdef RONFIX_TEST
	if (dw_test_match >= 0)
		return dw_test_match;
#endif
	return dw_frame_at && now - dw_frame_at < 3000;
}
static void dw_track(DWORD now)
{
	unsigned f = 0;
	if (exe_ok && exe_base && safe_read(exe_base + (TC_FRAME_COUNTER - 0x400000u), &f, 4) && f != dw_frame) {
		dw_frame = f;
		dw_frame_at = now ? now : 1;
	}
}
/* steamlink.c, sl_sync_peers: a player left the list */
static void dw_start(const struct sl_peer *p, DWORD now)
{
	if (!p->ready || p->self || !dw_in_match(now))
		return;
	for (int i = 0; i < SL_PEERS; i++)
		if (!dw[i].sid) {
			dw[i].sid = p->sid;
			lstrcpynA(dw[i].name, p->name, sizeof dw[i].name);
			dw[i].since = now, dw[i].ping_at = now - 1000, dw[i].sent = dw[i].got = 0;
			logline("LEFT %s during a match: watching 15 s whether his game still answers over Steam (stage 4's question)", p->name);
			return;
		}
}
/* steamlink.c, sl_receive: a message from a Steam ID that is not in the list; 1 = it was one we watch */
static int dw_heard(unsigned long long sid)
{
	for (int i = 0; i < SL_PEERS; i++)
		if (dw[i].sid && dw[i].sid == sid) {
			dw[i].got++;
			return 1;
		}
	return 0;
}
static void dw_tick(DWORD now)
{
	dw_track(now);
	for (int i = 0; i < SL_PEERS; i++) {
		if (!dw[i].sid)
			continue;
		if (sl_find(dw[i].sid)) { /* back in the list (rejoined): nothing to watch */
			dw[i].sid = 0;
			continue;
		}
		if (now - dw[i].since >= DW_MS) {
			if (dw[i].got)
				logline("DROP WATCH %s: removed from this match, but his game still answered over Steam %u s later (%u messages): he was "
				        "cut off while reachable; stage 4 would have kept him", dw[i].name, DW_MS / 1000, dw[i].got);
			else
				logline("DROP WATCH %s: no answer over Steam after he left (%u pings): he left himself, or his game or connection stopped",
				        dw[i].name, dw[i].sent);
			struct sl_ident id;
			sl_ident_of(&id, dw[i].sid);
			((sl_close_fn)(*(void ***)sl_msgs)[3])(sl_msgs, &id);
			dw[i].sid = 0;
			continue;
		}
		if (now - dw[i].ping_at >= 1000) {
			unsigned pl[2] = { 0x80000000u | dw[i].sent, now };
			sl_send(dw[i].sid, SL_PING, pl, 8, SL_SEND_UNRELIABLE_NONAGLE | SL_SEND_AUTORESTART);
			dw[i].sent++, dw[i].ping_at = now;
		}
	}
}

/* ---- stage 4 (core v24): keeping a player PlayFab lost while his game still reaches us over Steam
 * (reverse/stage4-map.md: read in the code, not yet run in the game). Only in a match where EVERY pair of players is
 * carried, and every player said so in his SWITCH (RFX_SW_ALL): one player of an older release keeps the whole match
 * on the game's own rules, so no two PCs ever judge a loss by different rules.
 *   - A remote player PlayFab lost: in a match CrossplayProxy ignores a Party endpoint that went for any reason but
 *     "requested", and the network DLL drops a player only when his pulses stop for 20 s. Carried pulses feed that
 *     timer through the dispatcher, so he simply stays; if his game is really gone, his Steam frames stop too and the
 *     game's own 20 s timeout drops him, with its report and vote, as for any silent player. Guard for the case that
 *     the proxy does pass the loss on in a match: its call of the game's leave handler (exe 0x00455F20, the functor's
 *     `jmp C_handle_lobby_member_leave` 0x0044A8A0) goes through s4_leave_stub, which holds that removal back while
 *     his Steam frames are fresh (under 3 s). His 0x85 goodbye removes him through the dispatcher as always.
 *   - This PC lost its own Party network: the proxy retries every 10 s for 20 s (service+0x278, int64 ns, set through
 *     the service's slot 47 = CrossplayProxy 0x1001DC30 with the exe's 20), then tears the match down. While stage 4
 *     is on and carried frames arrive, that window is held open (one hour); it is put back to 20 s as soon as no
 *     carried frame has come for 10 s or the match ends, and the next retry then runs the game's own teardown. */
#define S4_FRESH_MS 3000
#define S4_STEAM_GONE_MS 10000
#define S4_WINDOW_GAME 20000000000LL   /* the exe's 20 s, in ns */
#define S4_WINDOW_HELD 3600000000000LL /* one hour */
#define S4_VA_LEAVE_FN 0x455F10u       /* the leave functor's do_call */
#define S4_VA_LEAVE_JMP 0x455F20u      /* ... its jmp 0x0044A8A0 */
#define S4_VA_LEAVE 0x44A8A0u          /* C_handle_lobby_member_leave */
#define S4_CP_WINDOW_SET 0x1DC30u      /* CrossplayProxy: the setter of service+0x278 (service vtable slot 47) */
static unsigned char *s4_service;      /* CrossplayProxy's service object whose rejoin window is held open; 0 = none */
static int s4_was, s4_window_odd;
static unsigned s4_holds;
static unsigned char *rf_s4_cp_base;   /* CrossplayProxy.dll (tests set their own) */
void *s4_leave_orig __asm__("s4_leave_orig");
int s4_hit __asm__("s4_hit");
static int bytes_are(const unsigned char *p, const char *hex); /* netproxy.c */
static int write_code(unsigned char *p, const unsigned char *src, int n);

/* on for this match: every other player is carried both ways and said that he carries everyone too */
static int s4_active(void)
{
	int n = 0;
	if (!s4_on || !s4_all_mine || !sl_transport || !sl_carry_ok || sl_broken)
		return 0;
	for (int k = 0; k < SL_PEERS; k++) {
		const struct sl_peer *p = &slp[k];
		if (!p->ptr || p->self)
			continue;
		if (!p->tx_stream || p->tx_mixed || !p->rx_started || !p->rx_all)
			return 0;
		n++;
	}
	return n > 0;
}

/* his PlayFab id (wide, from his player object) is this narrow one */
static int s4_id_is(const struct sl_peer *p, const char *id)
{
	int i = 0;
	if (p->id_len <= 0)
		return 0;
	for (; i < p->id_len && id[i] && p->id[i] == (unsigned char)id[i]; i++)
		;
	return i == p->id_len && !id[i];
}

/* the room is still open. Stage 4 is on from the start countdown on, but nobody plays yet: the game takes a lost player out of the room.
 * Held back, his place stayed taken, the match was started with a player whose game was gone, and the host waited 30 s for him (seen in the
 * offline rooms, 27 December). Also in the moment between the host's go and its way to the others: the proxy closes his channel in any case,
 * so holding him helps nobody, and the others, whom the go has not reached, take him out. */
static int s4_in_room(void)
{
	void *setup = 0;
	return exe_base && safe_read(exe_base + RVA_SETUPWIN_PTR, &setup, 4) && setup;
}

/* the proxy hands the game a player's removal: 1 = hold it back (stage 4 keeps him), 0 = the game's own handler */
int s4_hold_leave(void *const *pns, const unsigned char *dto) __asm__("s4_hold_leave");
int s4_hold_leave(void *const *pns, const unsigned char *dto)
{
	char id[40];
	DWORD now = SL_NOW();
	(void)pns;
	if (!dto || !s4_active())
		return 0;
	read_wstring(dto, id, sizeof id); /* the member record starts with his entity id (std::wstring) */
	if (!id[0])
		return 0;
	for (int k = 0; k < SL_PEERS; k++) {
		struct sl_peer *p = &slp[k];
		if (!p->ptr || p->self || !s4_id_is(p, id))
			continue;
		if (!p->heard_at || now - p->heard_at >= S4_FRESH_MS) {
			logline("STAGE4 PlayFab lost %s: passed on to the game (nothing from his game over Steam for %lu ms either)", p->name,
			        (unsigned long)(p->heard_at ? now - p->heard_at : 0));
			return 0;
		}
		if (s4_in_room()) {
			logline("STAGE4 PlayFab lost %s before the match began: passed on to the game, he leaves the room", p->name);
			return 0;
		}
		p->s4_held = 1, s4_holds++;
		logline("STAGE4 PlayFab lost %s: kept: his game still reaches us over Steam (if that stops too, the game's own 20 s timeout drops him)",
		        p->name);
		return 1;
	}
	return 0; /* our own record, or nobody we carry: the game's own handling */
}

/* entered by the leave functor's jmp, with its ECX and stack (return address, member record, flag); ret 8 when held */
__attribute__((naked)) static void s4_leave_stub(void)
{
	__asm__ volatile(
		"pushal\n\t"
		"pushfl\n\t"
		"cld\n\t"
		"pushl 40(%esp)\n\t" /* the member record: [esp+4] when the functor jumped here */
		"pushl %ecx\n\t"     /* the functor's netsys pointer, as the handler gets it */
		"call s4_hold_leave\n\t"
		"addl $8, %esp\n\t"
		"movl %eax, s4_hit\n\t"
		"popfl\n\t"
		"popal\n\t"
		"cmpl $0, s4_hit\n\t"
		"jne 1f\n\t"
		"jmp *s4_leave_orig\n"
		"1:\n\t"
		"ret $8\n");
}

/* CrossplayProxy's rejoin window: only in its own service object (slot 47 is the setter of this field) and only from
 * the value we expect there; 1 = written */
static int s4_window(unsigned char *svc, long long want, long long expect)
{
	unsigned char *vt = 0, *slot = 0;
	long long cur = 0;
	if (!svc || !rf_s4_cp_base || !safe_read(svc, &vt, 4) || !vt || !safe_read(vt + 0xBC, &slot, 4) || slot != rf_s4_cp_base + S4_CP_WINDOW_SET)
		return 0;
	if (!safe_read(svc + 0x278, &cur, 8) || cur != expect)
		return 0;
	*(volatile long long *)(void *)(svc + 0x278) = want;
	return 1;
}
static void s4_release_window(const char *why)
{
	if (!s4_service)
		return;
	if (s4_window(s4_service, S4_WINDOW_GAME, S4_WINDOW_HELD))
		logline("STAGE4 this PC's PlayFab rejoin window back to the game's 20 s (%s)", why);
	s4_service = 0;
}

/* every Steam tick: the log when stage 4 comes and goes, and the rejoin window */
static void s4_tick(DWORD now)
{
	int on = s4_active();
	if (on != s4_was) {
		if (on)
			logline("STAGE4 on for this match: every player carries every other over Steam; a player PlayFab loses stays while his game "
			        "still reaches us, and this PC keeps trying to rejoin PlayFab while Steam carries the match");
		else
			logline("STAGE4 off for the rest of this match%s", s4_all_mine ? " (a player stopped carrying or left the carried set)" : "");
		s4_was = on;
	}
	int hold = on && s4_frame_at && now - s4_frame_at < S4_STEAM_GONE_MS;
	if (hold && !s4_service && sl_ns && !s4_window_odd) {
		unsigned char *svc = 0;
		if (safe_read((unsigned char *)sl_ns + 0xCC, &svc, 4) && s4_window(svc, S4_WINDOW_HELD, S4_WINDOW_GAME)) {
			s4_service = svc;
			logline("STAGE4 this PC's PlayFab rejoin window held open while Steam carries the match (the game's own: 20 s)");
		} else {
			s4_window_odd = 1; /* once per game start: another proxy build, or the field holds something else */
			logline("STAGE4 the PlayFab rejoin window is left as it is: the proxy's service object is not the one this was written against");
		}
	} else if (!hold && s4_service)
		s4_release_window(on ? "no carried frame for 10 s" : "stage 4 is off");
}

/* netproxy.c, w_disconnect: the match ends (every player is freed by the game) */
static void s4_match_end(void)
{
	s4_release_window("the match ended");
	s4_all_mine = 0, s4_was = 0, s4_frame_at = 0;
}

/* at start-up, with the carry hook in: the leave functor's jump is redirected only when it is exactly the expected code */
static int s4_init(unsigned char *exe)
{
	unsigned char *f = exe + (S4_VA_LEAVE_FN - 0x400000u), *j = exe + (S4_VA_LEAVE_JMP - 0x400000u);
	rf_s4_cp_base = (unsigned char *)GetModuleHandleA("CrossplayProxy.dll");
	if (!s4_on || !readable(f, 21) || !bytes_are(f, "558bec8b450c0fb60089450c83c1045d") || j[0] != 0xE9 ||
	    j + 5 + *(int *)(j + 1) != exe + (S4_VA_LEAVE - 0x400000u))
		return 0;
	s4_leave_orig = j + 5 + *(int *)(j + 1);
	unsigned char b[5] = { 0xE9, 0, 0, 0, 0 };
	*(int *)(b + 1) = (int)((unsigned char *)(void *)s4_leave_stub - (j + 5));
	return write_code(j, b, 5);
}

/* ---- set-up (netproxy.c, when the network object is hooked): the five calls into the dispatcher, all or none */
static int sc_init(unsigned char *dll)
{
	unsigned char *target = dll + NL_RVA_DISPATCH, *assign = dll + NL_RVA_ASSIGN;
	if (sl_carry_ok)
		return 1;
	if (target[0] != 0x55 || target[1] != 0x8b || target[2] != 0xec || assign[0] != 0x55 || assign[1] != 0x8b || assign[2] != 0xec) {
		logline("STEAM carry off: the network DLL's dispatcher is not the expected code");
		return 0;
	}
	for (int i = 0; i < 5; i++) {
		unsigned char *c = dll + nl_dispatch_calls[i];
		if (c[0] != 0xE8 || c + 5 + *(int *)(c + 1) != target) {
			logline("STEAM carry off: call %d into the dispatcher (0x%08x) is not the expected code", i + 1, 0x10000000u + nl_dispatch_calls[i]);
			return 0;
		}
	}
	nl_dispatch_orig = target, nl_assign = assign; /* before any call can reach the hook */
	for (int i = 0; i < 5; i++) {
		unsigned char *c = dll + nl_dispatch_calls[i];
		DWORD old;
		if (!VirtualProtect(c, 5, PAGE_EXECUTE_READWRITE, &old))
			continue; /* (the call then simply stays the original; the hook only adds to it) */
		*(int *)(c + 1) = (int)((unsigned char *)sc_dispatch_hook - (c + 5));
		VirtualProtect(c, 5, old, &old);
		FlushInstructionCache(GetCurrentProcess(), c, 5);
	}
	sl_carry_ok = 1;
	return 1;
}
