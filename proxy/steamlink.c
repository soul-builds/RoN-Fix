/* ------------------------------------------------------------------ Steam link, phase A (core v11): shadow mode
 * Included by netproxy.c. RoN-Fix players find each other over Steam's own networking
 * (ISteamNetworkingMessages002, through Steam Datagram Relay: Valve's relay network, NAT handled by the Steam
 * client) and measure ping and loss on it, next to the game's PlayFab Party traffic. NOTHING of the game's
 * traffic changes. This only says hello, pings and logs, so real games show whether Steam's path would be better
 * than PlayFab's before phase B moves game data onto it (reverse/steam-transport.md):
 *   STEAM link to <name> ready (RoN-Fix release N)  /  STEAM link to <name>: no answer
 *   STEAM <name>: rtt avg A min B max C ms over N pings, L lost; Steam: ping P ms, quality local/remote Q%/R%
 * Peers come from the network DLL's player list (peer+0x5c = Steam ID64 as text). Messages from Steam IDs that are
 * not in that list are thrown away unread. Wire format on channel SL_CHANNEL: "RFX", version 1, type, payload.
 * Runs on the main thread from check_pulse, only while the list has another player (no Steam networking in single
 * player). check_pulse also runs during a freeze: the game's turn-wait loop pumps the network on every pass
 * (wait_for_turn_commands 0x93EF10 -> C_network_message_pump 0x951300 -> 0x950F30, which calls netsys slot 15 first).
 * Never logs Steam's ping location or relay names: they reveal where a PC is. [steam] Shadow=1 (default).
 *
 * Freeze watch (core v14): the question phase B depends on is whether Steam's path stays up while the game's
 * PlayFab traffic stalls. So while the game waits for a player's turn data (netsys slot 62, w_waiting), every
 * WAIT line says what the Steam link to that player does: when it was last heard, how many of the pings sent during
 * this wait were answered (one every 0.5 s to that player instead of every 2 s), and whether that player is itself
 * waiting, and for whom. Our PONG carries that last part (4 + 4 bytes after seq and time; older RoN-Fix reads only
 * the first 8 and ignores the rest): a lockstep freeze chains (A waits for B because B waits for C), and the root
 * is the last one in the chain. The game's player table entry (+0xC0) is the same CrossplayNetLibPlayer object as in
 * the network DLL's list (process_desync_msg 0x10019F70 writes +0xA8 of it, the wait loop reads it via +0xC0).
 *
 * Mirror (core v17, [steam] Mirror=1, off by default): stage 1 of moving the game's traffic to Steam
 * (reverse/steam-transport.md). Every message this PC sends through the network DLL (netsys slots 21 and 22: the
 * game's own and the DLL's pulses and flags) ALSO goes, numbered, over Steam to each player whose hello says he
 * reads it (capability bit in HELLO/ACK, channel SL_DATA_CHANNEL, reliable). The receiver hands NOTHING of it to the
 * game: it checks the numbering and pairs each message with the one PlayFab delivered (netsys slot 23), by content,
 * and logs which path had it first and by how much:
 *   MIRROR <name>: sent .. acked ..; got ..; paired N: Steam first .., PlayFab first .., same pass ..; no twin ..
 * and on WAIT lines what was already there on one path and not on the other. PlayFab's traffic is not touched.
 * Old releases (0.8-0.15) read only the release number from a hello, never set the bit and so never get a frame.
 * [steam] SelfTest=1 (testing on one PC only): this PC is its own peer, its broadcasts loop through Steam and are
 * paired with the echo CrossplayProxy makes of them. */

#ifdef RONFIX_TEST
static DWORD sl_test_now;
#define SL_NOW() sl_test_now
#else
#define SL_NOW() GetTickCount()
#endif
#define SL_CHANNEL 7
#define SL_PEERS 8
#define SL_HELLO_EVERY 3000
#define SL_HELLO_TRIES 8
#define SL_PING_EVERY 2000
#define SL_LOG_EVERY 30000
#define SL_WAIT_PING_EVERY 500 /* to the player the game waits for */
#define SL_DATA_CHANNEL 8      /* numbered frames (rfxstream.c); only ever sent to a player who announced he reads them */
#define SL_CAP_MIRROR 1        /* capability bits in HELLO/ACK */
#define SL_CAP_STREAM 2        /* stage 2 (core v22): I hand carried frames to my game ([steam] Transport=1) */
#define SL_ACK_EVERY 50
#define SL_MIRROR_QUIET 30000  /* nothing confirmed for this long: stop sending frames to that player */
enum { SL_HELLO = 1, SL_ACK = 2, SL_PING = 3, SL_PONG = 4 };
/* AUTORESTART on every send (core v22): with a session in state 4 (closed) Steam drops messages that may not restart
 * it (measured 2026-11-29 in the test copy: pings and acks lost, frames with the flag delivered). */
enum { SL_SEND_UNRELIABLE_NONAGLE = 1, SL_SEND_NONAGLE = 1, SL_SEND_RELIABLE = 8, SL_SEND_AUTORESTART = 32 };

#include "rfxstream.c"

/* steamnetworkingtypes.h, Windows = VALVE_CALLBACK_PACK_LARGE (pack 8) */
struct sl_ident {
	int type; /* k_ESteamNetworkingIdentityType_SteamID = 16 */
	int size; /* 8 */
	union {
		unsigned long long sid;
		char raw[128];
	} u;
};
_Static_assert(sizeof(struct sl_ident) == 136, "SteamNetworkingIdentity is 136 bytes");
/* SteamNetworkingMessage_t, MEASURED in the game against the real Steam client 2026-11-27
 * (tools/frida/steammsg_check.py, a message sent to our own Steam ID and received back): m_pData +0, m_cbSize +4,
 * m_conn +8, m_identityPeer +12 (SteamNetworkingIdentity is declared pack 1, so not 8-aligned: steam id at +20),
 * m_nConnUserData +152, m_usecTimeReceived +160, m_nMessageNumber +168, m_pfnFreeData +176, m_pfnRelease +180,
 * m_nChannel +184. Slots 0, 1 and 5 below were called there too. */
#define SLM_DATA 0
#define SLM_SIZE 4
#define SLM_IDENT 12
#define SLM_RELEASE 180
#define SLM_CHANNEL 184

/* ISteamNetworkingMessages002 vtable: 0 SendMessageToUser(identity&, data, len, flags, channel) -> EResult,
 * 1 ReceiveMessagesOnChannel(channel, msg**, max) -> int, 2 AcceptSessionWithUser, 3 CloseSessionWithUser,
 * 4 CloseChannelWithUser, 5 GetSessionConnectionInfo(identity&, info*, status*) -> state */
typedef int(THISCALL *sl_send_fn)(void *, const struct sl_ident *, const void *, unsigned, int, int);
typedef int(THISCALL *sl_recv_fn)(void *, int, void **, int);
typedef int(THISCALL *sl_close_fn)(void *, const struct sl_ident *);
typedef int(THISCALL *sl_info_fn)(void *, const struct sl_ident *, void *, void *);
typedef void(__cdecl *sl_release_fn)(void *);

struct sl_peer {
	unsigned char *ptr; /* CrossplayNetLibPlayer */
	unsigned long long sid;
	char name[48];
	int ready, hellos, gave_up, release;
	DWORD hello_at, ping_at, log_at;
	unsigned seq, sent, got, rtt_sum, rtt_min, rtt_max;
	unsigned answered;              /* bit i: ping number seq - i got its pong (the carry decision's health check) */
	unsigned srtt;                  /* smoothed round trip, ms (valid once pong_at is set) */
	DWORD pong_at;                  /* the last pong, 0 = none yet */
	DWORD heard_at;                 /* any message from this player, 0 = never */
	unsigned w_sent, w_got, w_rtt_max; /* pings during the current wait for this player */
	int their_wait;                 /* from their last pong: the player THEY wait for, -1 none */
	unsigned their_wait_ms;
	DWORD their_wait_at;            /* when that pong came, 0 = never */
	/* mirror (core v17) */
	int self;                       /* SelfTest: this entry is this PC */
	unsigned caps;                  /* from that player's hello: SL_CAP_* (0 = an older release) */
	unsigned my_epoch, their_epoch; /* name this pair of list entries; a frame for another pair is stale */
	int quiet;                      /* frames to that player stopped: nothing confirmed for SL_MIRROR_QUIET */
	unsigned ack_sent, stale, bad;
	DWORD ack_at;
	struct rfx_tx tx;
	struct rfx_rx rx;
	struct rfx_mirror mir;
	/* carry (stage 2, core v22, steamcarry.c) */
	int tx_stream;        /* our messages to this player go over Steam (after our SWITCH) */
	int tx_mixed;         /* ... and PlayFab copies of our broadcasts still go out (players without IRoN) */
	int tx_party;         /* fell back: frames also go by PlayFab envelope, for the rest of this match */
	int rx_started;       /* his SWITCH arrived: his stream goes to the game */
	int rx_drop_raw;      /* his SWITCH by PlayFab said PlayFab copies follow: raw messages from him are dropped */
	int rx_all;           /* his SWITCH said he carries every other player and keeps players PlayFab lost (stage 4) */
	int s4_held;          /* stage 4: a PlayFab removal of him was held back (his game still reached us over Steam) */
	unsigned tx_first;    /* the number our stream to him started at (said again in a later SWITCH) */
	struct rfx_sq *sq;    /* our frames he has not confirmed (heap, while carrying) */
	struct rfx_iq *iq;    /* his frames for the game (heap) */
	unsigned short id[64]; /* his PlayFab entity id (peer+0x2C): how PlayFab names the sender of a message */
	int id_len;
	DWORD state_at, resend_at, env_heard_at, env_ack_at;
	unsigned env_ack_sent;
	unsigned c_sent, c_env, c_resent, c_delivered, c_raw_dropped, c_failed, c_echo; /* since the last report */
};
static struct sl_peer slp[SL_PEERS];
static void *sl_msgs, *sl_utils;
static int sl_enabled = 1, sl_started, sl_broken;
static int sl_mirror, sl_selftest; /* [steam] Mirror, SelfTest */
static int sl_transport, sl_mixed;  /* [steam] Transport (stage 2), Mixed (stage 3) */
static int sl_carry_ok;             /* the network DLL's receive entry is hooked (steamcarry.c): carrying is possible */
static void *sl_ns;                 /* the network object (CrossplayNetLibSys), from check_pulse */
#ifdef RONFIX_TEST
static DWORD sl_data_last;
#endif
static unsigned char sl_frame[RFX_HDR + RFX_MAX_MSG]; /* main thread only, like everything here */
/* carry (stage 2), steamcarry.c, included at the end of this file */
static void sc_reset(struct sl_peer *p);
static int sc_linger(struct sl_peer *p, DWORD now);
static void sc_linger_tick(DWORD now);
static void sc_peer_id(struct sl_peer *p);
static int sc_reads(const struct sl_peer *p);
static unsigned sc_rx_acked(const struct sl_peer *p);
static void sc_frame_in(struct sl_peer *p, const struct rfx_frame *f, DWORD now);
static void sc_tick(struct sl_peer *p, DWORD now);
static void sc_log(struct sl_peer *p, const char *why);
static void dw_start(const struct sl_peer *p, DWORD now); /* drop watch (stage 4's evidence) */
static int dw_heard(unsigned long long sid);
static void dw_tick(DWORD now);
static void s4_tick(DWORD now); /* stage 4 (steamcarry.c) */
static unsigned sl_release_no; /* our RoN-Fix release, sent in HELLO */
static DWORD sl_next;
static struct sl_peer *sl_wpeer;    /* the player the game waits for right now, if we have a link entry */
static int sl_my_wait = -1;         /* the player WE wait for (game player number), sent in our pongs */
static unsigned sl_my_wait_ms;
static DWORD sl_my_wait_at;

static int sl_parse_sid(const char *s, unsigned long long *out)
{
	unsigned long long v = 0;
	int n = 0;
	for (; s[n]; n++) {
		if (s[n] < '0' || s[n] > '9' || n >= 20)
			return 0;
		v = v * 10 + (unsigned)(s[n] - '0');
	}
	*out = v;
	return n == 17 && (v >> 52) == 0x011; /* individual account, public universe: 7656119xxxxxxxxxx */
}

static void sl_ident_of(struct sl_ident *id, unsigned long long sid)
{
	volatile unsigned char *b = (volatile unsigned char *)id;
	for (unsigned i = 0; i < sizeof *id; i++)
		b[i] = 0;
	id->type = 16;
	id->size = 8;
	id->u.sid = sid;
}

static int sl_send(unsigned long long sid, int type, const void *payload, int plen, int flags)
{
	unsigned char m[32];
	struct sl_ident id;
	m[0] = 'R', m[1] = 'F', m[2] = 'X', m[3] = 1, m[4] = (unsigned char)type;
	for (int i = 0; i < plen && i < 24; i++)
		m[5 + i] = ((const unsigned char *)payload)[i];
	sl_ident_of(&id, sid);
	return ((sl_send_fn)(*(void ***)sl_msgs)[0])(sl_msgs, &id, m, (unsigned)(5 + plen), flags, SL_CHANNEL);
}
/* a whole frame built by rfxstream.c, on the data channel */
static int sl_send_frame(unsigned long long sid, const void *m, unsigned len, int flags)
{
	struct sl_ident id;
	sl_ident_of(&id, sid);
	return ((sl_send_fn)(*(void ***)sl_msgs)[0])(sl_msgs, &id, m, len, flags, SL_DATA_CHANNEL);
}
/* hello / ack: our release, what this PC can do, and the name of our list entry for that player.
 * Releases before 0.16 read the first number only. */
static void sl_hello(struct sl_peer *p, int type)
{
	unsigned pl[3] = { sl_release_no, (sl_mirror ? SL_CAP_MIRROR : 0) | (sl_transport && sl_carry_ok ? SL_CAP_STREAM : 0), p->my_epoch };
	sl_send(p->sid, type, pl, 12, SL_SEND_RELIABLE | SL_SEND_AUTORESTART);
}
/* never 0, and different for every entry: frames that belong to an earlier entry must not look current */
static unsigned sl_new_epoch(void)
{
	static unsigned n;
	unsigned v = (SL_NOW() + 0x9E3779B9u * ++n) * 2654435761u;
#ifndef RONFIX_TEST
	LARGE_INTEGER q;
	QueryPerformanceCounter(&q);
	v ^= q.LowPart * 2246822519u ^ GetCurrentProcessId();
#endif
	v ^= v >> 15;
	return v ? v : 1;
}
static void sl_streams_reset(struct sl_peer *p)
{
	rfx_tx_reset(&p->tx);
	rfx_rx_reset(&p->rx);
	rfx_mirror_reset(&p->mir);
	p->ack_sent = 0;
	p->quiet = 0;
}
/* from that player's hello or ack. A new name means a new entry over there: both numberings start again. */
static void sl_their_epoch(struct sl_peer *p, unsigned e)
{
	if (e == p->their_epoch)
		return;
	p->their_epoch = e;
	sl_streams_reset(p);
	sc_reset(p); /* a new entry over there knows nothing of our stream: back to PlayFab for this pair */
}
static int sl_mirrors(const struct sl_peer *p)
{
	return p->ptr && p->ready && (p->caps & SL_CAP_MIRROR) && p->their_epoch;
}

static int sl_start(void)
{
#ifndef RONFIX_TEST
	HMODULE sa = GetModuleHandleA("steam_api.dll");
	typedef void *(__cdecl *get_client_fn)(void);
	typedef int(__cdecl *get_handle_fn)(void);
	typedef void *(__cdecl *generic_fn)(void *, int, int, const char *);
	get_client_fn steam_client = sa ? (get_client_fn)GetProcAddress(sa, "SteamClient") : 0;
	get_handle_fn get_user = sa ? (get_handle_fn)GetProcAddress(sa, "SteamAPI_GetHSteamUser") : 0;
	get_handle_fn get_pipe = sa ? (get_handle_fn)GetProcAddress(sa, "SteamAPI_GetHSteamPipe") : 0;
	generic_fn generic = sa ? (generic_fn)GetProcAddress(sa, "SteamAPI_ISteamClient_GetISteamGenericInterface") : 0;
	void *client = steam_client ? steam_client() : 0;
	int user = get_user ? get_user() : 0, pipe = get_pipe ? get_pipe() : 0;
	if (!client || !user || !pipe || !generic) {
		logline("STEAM link off: Steam's interfaces are not reachable (client %p user %d pipe %d)", client, user, pipe);
		return 0;
	}
	sl_msgs = generic(client, user, pipe, "SteamNetworkingMessages002");
	sl_utils = generic(client, user, pipe, "SteamNetworkingUtils004");
	if (!sl_msgs || !sl_utils) {
		logline("STEAM link off: this Steam client has no SteamNetworkingMessages002/Utils004");
		return 0;
	}
	/* InitRelayNetworkAccess() is an inline for CheckPingDataUpToDate(1e10f), Utils004 slot 7 */
	typedef int(THISCALL *check_fn)(void *, float);
	((check_fn)(*(void ***)sl_utils)[7])(sl_utils, 1e10f);
	logline("STEAM link on (shadow mode: measures only, the game's traffic stays on PlayFab)");
	if (sl_mirror)
		logline("STEAM mirror on ([steam] Mirror=1): this PC's game messages also travel over Steam to players who have it on, "
		        "and theirs are compared with PlayFab's on arrival; the game itself still uses PlayFab's only%s",
		        sl_selftest ? " (SelfTest: this PC is its own peer)" : "");
#endif
	return sl_msgs != 0;
}

static struct sl_peer *sl_find(unsigned long long sid)
{
	for (int k = 0; k < SL_PEERS; k++)
		if (slp[k].ptr && slp[k].sid == sid)
			return &slp[k];
	return 0;
}

/* what the mirror saw since its last line; nothing if nothing happened */
static void sl_log_mirror(struct sl_peer *p, const char *why)
{
	struct rfx_tx *t = &p->tx;
	struct rfx_rx *r = &p->rx;
	struct rfx_mirror *m = &p->mir;
	if (!t->sent && !r->got && !m->matched && !m->steam_only && !m->party_only && !p->stale && !p->bad)
		return;
	logline("MIRROR %s: sent %u (%u bytes, %u refused), confirmed after avg %u max %u ms, %u over 1.5 s; "
	        "got %u (%u early, %u late or repeated, %u lost, %u stale, %u bad); "
	        "paired %u: Steam first %u (avg %u max %u ms), PlayFab first %u (avg %u max %u ms), same pass %u; "
	        "no twin: %u on Steam only, %u on PlayFab only; %u DLL packets (%s)",
	        p->name, t->sent, t->bytes, t->refused, t->ack_n ? t->ack_sum / t->ack_n : 0, t->ack_max, t->stalls, r->got, r->early,
	        r->repeated, r->lost, p->stale, p->bad, m->matched, m->steam_first, m->steam_first ? m->sf_sum / m->steam_first : 0,
	        m->sf_max, m->party_first, m->party_first ? m->pf_sum / m->party_first : 0, m->pf_max, m->same, m->steam_only,
	        m->party_only, m->dll, why);
	rfx_tx_report_done(t);
	rfx_rx_report_done(r);
	rfx_mirror_report_done(m);
	p->stale = p->bad = 0;
}

static void sl_log_stats(struct sl_peer *p, const char *why)
{
	char steam[120];
	unsigned char st[256];
	struct sl_ident id;
	steam[0] = 0;
	sl_ident_of(&id, p->sid);
	for (int i = 0; i < 256; i++)
		st[i] = 0;
	/* SteamNetConnectionRealTimeStatus_t: m_eState +0, m_nPing +4, m_flConnectionQualityLocal +8, Remote +12 */
	int state = ((sl_info_fn)(*(void ***)sl_msgs)[5])(sl_msgs, &id, NULL, st);
	if (state == 3) {
		float ql = *(float *)(st + 8), qr = *(float *)(st + 12);
		wsprintfA(steam, "; Steam: ping %d ms, quality %d%%/%d%%", *(int *)(st + 4), (int)(ql * 100 + 0.5f), (int)(qr * 100 + 0.5f));
	} else
		wsprintfA(steam, "; Steam session state %d", state);
	if (p->got)
		logline("STEAM %s: rtt avg %u min %u max %u ms over %u pings, %u lost%s (%s)", p->name, p->rtt_sum / p->got, p->rtt_min,
		        p->rtt_max, p->got, p->sent > p->got ? p->sent - p->got : 0, steam, why);
	else
		logline("STEAM %s: %u pings sent, none answered%s (%s)", p->name, p->sent, steam, why);
	p->sent = p->got = p->rtt_sum = p->rtt_max = 0;
	p->rtt_min = ~0u;
	sl_log_mirror(p, why);
	sc_log(p, why);
}

/* the network DLL's player list -> slp[] (new players get a hello, gone ones a last stats line) */
static void sl_sync_peers(void *self, DWORD now)
{
	unsigned char *cur[8];
	int count = 0;
	for (int i = 0; i < 8; i++)
		cur[i] = 0;
	if (!safe_read((char *)self + 4, &count, 4) || count < 0 || count > 8)
		count = 0;
	if (count && !safe_read((char *)self + 8, cur, 4 * count))
		count = 0;
	for (int k = 0; k < SL_PEERS; k++) {
		int i;
		if (!slp[k].ptr)
			continue;
		for (i = 0; i < count && cur[i] != slp[k].ptr; i++)
			;
		if (i < count) {
			/* still listed. A freed player object's address can be reused for the next player: same address
			 * with another Steam ID is a new player. */
			char sid[40];
			unsigned long long v;
			read_wstring(cur[i] + 0x5c, sid, sizeof sid);
			if (sl_parse_sid(sid, &v) && v == slp[k].sid)
				continue;
		}
		if (slp[k].ready)
			sl_log_stats(&slp[k], "left");
		dw_start(&slp[k], now); /* during a match: does his game still answer? */
		if (!sc_linger(&slp[k], now)) { /* carried frames still under way (his goodbye): the session stays open a while */
			struct sl_ident id;
			sl_ident_of(&id, slp[k].sid);
			((sl_close_fn)(*(void ***)sl_msgs)[3])(sl_msgs, &id);
		}
		sc_reset(&slp[k]);
		slp[k].ptr = 0;
	}
	for (int i = 0; i < count; i++) {
		unsigned flags = 0;
		char sid[40];
		unsigned long long v;
		int k;
		if (!cur[i] || !safe_read(cur[i] + PEER_FLAGS, &flags, 4) || ((flags & 4) && !sl_selftest))
			continue;
		for (k = 0; k < SL_PEERS && slp[k].ptr != cur[i]; k++)
			;
		if (k < SL_PEERS)
			continue;
		read_wstring(cur[i] + 0x5c, sid, sizeof sid);
		if (!sl_parse_sid(sid, &v) || sl_find(v))
			continue;
		for (k = 0; k < SL_PEERS && slp[k].ptr; k++)
			;
		if (k == SL_PEERS)
			break;
		struct sl_peer *p = &slp[k];
		volatile unsigned char *z = (volatile unsigned char *)p;
		for (unsigned b = 0; b < sizeof *p; b++)
			z[b] = 0;
		p->ptr = cur[i];
		p->sid = v;
		p->rtt_min = ~0u;
		read_refstr(cur[i] + PEER_NAME, p->name, sizeof p->name);
		if (!p->name[0])
			lstrcpyA(p->name, "?");
		p->hello_at = now - SL_HELLO_EVERY; /* say hello now */
		p->log_at = now;
		p->self = (flags & 4) != 0;
		p->my_epoch = sl_new_epoch();
		sl_streams_reset(p);
		sc_peer_id(p);
	}
}

static void sl_receive(DWORD now)
{
	void *msgs[16];
	int n = ((sl_recv_fn)(*(void ***)sl_msgs)[1])(sl_msgs, SL_CHANNEL, msgs, 16);
	for (int i = 0; i < n && i < 16; i++) {
		unsigned char *m = msgs[i], hdr[SLM_CHANNEL + 4];
		if (!m || !safe_read(m, hdr, sizeof hdr))
			continue;
		sl_release_fn release = *(sl_release_fn *)(hdr + SLM_RELEASE);
		const struct sl_ident *id = (const struct sl_ident *)(hdr + SLM_IDENT);
		/* layout check before trusting anything (a wrong guess must never become a crash): leak instead */
		if (id->type != 16 || id->size != 8 || *(int *)(hdr + SLM_CHANNEL) != SL_CHANNEL || !release) {
			if (!sl_broken)
				logline("STEAM link off: unexpected message layout (identity type %d size %d channel %d)", id->type, id->size,
				        *(int *)(hdr + SLM_CHANNEL));
			sl_broken = 1;
			return;
		}
		unsigned char d[32];
		int len = *(int *)(hdr + SLM_SIZE);
		const unsigned char *data = *(const unsigned char **)(hdr + SLM_DATA);
		struct sl_peer *p = sl_find(id->u.sid);
		int rfx = len >= 5 && len <= 29 && data && safe_read(data, d, len) && d[0] == 'R' && d[1] == 'F' && d[2] == 'X' && d[3] == 1;
		int ok = p && rfx;
		unsigned long long from = id->u.sid;
		release(m);
		if (!p && rfx)
			dw_heard(from); /* a player who left during a match and whom we watch: his game still talks to us */
		if (!ok)
			continue; /* not one of our players, or not ours: ignored */
		unsigned a = len >= 9 ? *(unsigned *)(d + 5) : 0, b = len >= 13 ? *(unsigned *)(d + 9) : 0;
		p->heard_at = now ? now : 1;
		switch (d[4]) {
		case SL_HELLO:
			sl_hello(p, SL_ACK);
			/* fall through: a hello is as good as an answer */
		case SL_ACK:
			/* release, then (0.16 on) what that player's RoN-Fix can do and the name of its entry for us */
			p->caps = len >= 13 ? b : 0;
			sl_their_epoch(p, len >= 17 ? *(unsigned *)(d + 13) : 0);
			if (!p->ready) {
				p->ready = 1;
				p->release = (int)a;
				p->ping_at = now;
				logline("STEAM link to %s ready (RoN-Fix release %u)%s%s", p->name, a, p->gave_up ? ", after giving up on it" : "",
				        !sl_mirror ? "" : sl_mirrors(p) ? "; mirror on with this player" : "; no mirror with this player (off or an older release there)");
			}
			break;
		case SL_PING: {
			/* seq, time, then whether we are waiting and for whom (older RoN-Fix reads only the first 8 bytes) */
			int waiting = sl_my_wait >= 0 && now - sl_my_wait_at < 2000;
			unsigned pl[4] = { a, b, waiting ? (unsigned)sl_my_wait : ~0u, waiting ? sl_my_wait_ms : 0 };
			sl_send(p->sid, SL_PONG, pl, 16, SL_SEND_UNRELIABLE_NONAGLE | SL_SEND_AUTORESTART);
			break;
		}
		case SL_PONG:
			if (len >= 13 && a <= p->seq && now - b < 10000) {
				unsigned rtt = now - b;
				if (p->seq - a < 32)
					p->answered |= 1u << (p->seq - a);
				p->srtt = p->pong_at ? (p->srtt * 7 + rtt) / 8 : rtt;
				p->pong_at = now ? now : 1;
				p->got++;
				p->rtt_sum += rtt;
				if (rtt < p->rtt_min)
					p->rtt_min = rtt;
				if (rtt > p->rtt_max)
					p->rtt_max = rtt;
				if (p == sl_wpeer) {
					p->w_got++;
					if (rtt > p->w_rtt_max)
						p->w_rtt_max = rtt;
				}
			}
			if (len >= 21) {
				int w = *(int *)(d + 13);
				p->their_wait = w >= 0 && w < 8 ? w : -1;
				p->their_wait_ms = *(unsigned *)(d + 17);
				p->their_wait_at = now ? now : 1;
			}
			break;
		}
	}
}

static void steam_tick(void *self)
{
	DWORD now = SL_NOW();
	int count = 0;
	sl_ns = self;
	if (!sl_enabled || sl_broken || (int)(now - sl_next) < 0)
		return;
	sl_next = now + 100;
	if (sl_msgs)
		sc_linger_tick(now);
	if (!sl_started) {
		/* only once there is someone else in the list: no Steam networking in single player */
		if (!safe_read((char *)self + 4, &count, 4) || count < (sl_selftest ? 1 : 2))
			return;
		sl_started = 1;
		if (!sl_start()) {
			sl_enabled = 0;
			return;
		}
	}
	if (!sl_msgs)
		return;
	sl_sync_peers(self, now);
	sl_receive(now);
	if (sl_broken)
		return;
	dw_tick(now);
	s4_tick(now);
	for (int k = 0; k < SL_PEERS; k++) {
		struct sl_peer *p = &slp[k];
		if (!p->ptr)
			continue;
		if (!p->ready) {
			if (p->hellos < SL_HELLO_TRIES && now - p->hello_at >= SL_HELLO_EVERY) {
				sl_hello(p, SL_HELLO);
				p->hellos++;
				p->hello_at = now;
			} else if (p->hellos >= SL_HELLO_TRIES && !p->gave_up && now - p->hello_at >= SL_HELLO_EVERY) {
				p->gave_up = 1;
				logline("STEAM link to %s: no answer (no RoN-Fix with the Steam link there, or Steam networking blocked)", p->name);
			}
			continue;
		}
		if (now - p->ping_at >= (p == sl_wpeer ? SL_WAIT_PING_EVERY : SL_PING_EVERY)) {
			unsigned pl[2] = { ++p->seq, now };
			p->answered <<= 1; /* bit 0 = this new ping, not answered yet */
			sl_send(p->sid, SL_PING, pl, 8, SL_SEND_UNRELIABLE_NONAGLE | SL_SEND_AUTORESTART);
			p->sent++;
			if (p == sl_wpeer)
				p->w_sent++;
			p->ping_at = now;
		}
		if (now - p->log_at >= SL_LOG_EVERY) {
			sl_log_stats(p, "every 30 s");
			p->log_at = now;
		}
	}
}

/* ------------------------------------------------------------------ mirror (core v17) */
/* w_broadcast / w_send_to_peer, after the game's own send: the same message, numbered, over Steam.
 * peer NULL = a broadcast (everybody who reads frames), else that one player. */
static void sl_mirror_out(const unsigned char *peer, const void *data, int len, int direct)
{
	if (!sl_mirror || !sl_enabled || sl_broken || !sl_msgs || len < 1)
		return;
	DWORD now = SL_NOW();
	int copied = 0;
	for (int k = 0; k < SL_PEERS; k++) {
		struct sl_peer *p = &slp[k];
		if (!sl_mirrors(p) || p->quiet || p->tx_stream || (peer && p->ptr != peer))
			continue; /* (a player we carry to gets every message over Steam already) */
		if (len > RFX_MAX_MSG) { /* longer than the game's own receive buffer: not a message we know */
			p->tx.refused++;
			continue;
		}
		if (!copied && !safe_read(data, sl_frame + RFX_HDR, len))
			return;
		copied = 1;
		unsigned ack = p->rx.next - 1;
		unsigned seq = rfx_tx_send(&p->tx, now, (unsigned)len);
		unsigned n = rfx_put_data_head(sl_frame, p->my_epoch, p->their_epoch, seq, ack, RFX_F_MIRROR | (direct ? RFX_F_DIRECT : 0),
		                               (unsigned)len);
		if (sl_send_frame(p->sid, sl_frame, n, SL_SEND_RELIABLE | SL_SEND_NONAGLE | SL_SEND_AUTORESTART) != 1)
			p->tx.refused++; /* Steam did not take it (EResult other than OK); the receiver will count it as lost */
		p->ack_sent = ack;
		p->ack_at = now;
	}
}

/* w_pop: the game has just taken this message from PlayFab's queue */
static void sl_mirror_party(const unsigned char *sender, const unsigned char *buf, unsigned len)
{
	if (!sl_mirror || sl_broken || !sl_msgs || !sender || !buf || !len)
		return;
	if (len > RFX_MAX_MSG)
		len = RFX_MAX_MSG;
	for (int k = 0; k < SL_PEERS; k++)
		if (slp[k].ptr == sender && sl_mirrors(&slp[k]))
			rfx_mirror_party(&slp[k].mir, rfx_hash(buf, len), len, buf[0], SL_NOW());
}

static void sl_mirror_due(struct sl_peer *p, const struct rfx_item *due, int n)
{
	for (int i = 0; i < n; i++)
		rfx_mirror_steam(&p->mir, &due[i]);
}

/* one frame from the data channel, already parsed */
static void sl_frame_in(struct sl_peer *p, const struct rfx_frame *f, DWORD now)
{
	struct rfx_item it, due[RFX_HOLD + 1];
	/* A frame names the two list entries it belongs to. Hellos travel first and are read first (sl_data_poll),
	 * so a frame for any other pair is left over from a player's earlier visit. */
	if (f->your_epoch != p->my_epoch || f->my_epoch != p->their_epoch) {
		p->stale++;
		return;
	}
	p->heard_at = now ? now : 1;
	rfx_tx_ack(&p->tx, f->ack, now);
	if (p->sq)
		rfx_sq_ack(p->sq, p->tx.acked);
	if (f->type == RFX_SWITCH || (f->type == RFX_DATA && !(f->flags & RFX_F_MIRROR))) {
		if (sc_reads(p))
			sc_frame_in(p, f, now); /* stage 2: carried, for the game */
		else
			p->bad++; /* we never said we take those */
		return;
	}
	if (f->type != RFX_DATA)
		return;
	it.seq = f->seq, it.hash = rfx_hash(f->payload, f->len), it.t = now;
	it.len = (unsigned short)f->len, it.kind = f->payload[0], it.used = 0;
	sl_mirror_due(p, due, rfx_rx_push(&p->rx, &it, now, due, RFX_HOLD + 1));
}

/* The game's wait loop spins through the pump, so Steam is asked at most once per millisecond. Not once per
 * GetTickCount step (about 16 ms): PlayFab's messages are taken at every pass, and a coarser rhythm for Steam's
 * would make Steam look later than it is. */
static int sl_data_due(DWORD now)
{
#ifdef RONFIX_TEST
	if (now == sl_data_last)
		return 0;
	sl_data_last = now;
#else
	static LARGE_INTEGER freq;
	static DWORD last;
	LARGE_INTEGER q;
	(void)now;
	if (!freq.LowPart)
		QueryPerformanceFrequency(&freq);
	QueryPerformanceCounter(&q);
	if (q.LowPart - last < freq.LowPart / 1000)
		return 0;
	last = q.LowPart;
#endif
	return 1;
}

/* w_check_pulse, every pass of the game's network pump, BEFORE the game takes PlayFab's messages of that pass:
 * a message that is there on both paths in the same pass gets the same time on both. */
static void sl_data_poll(void)
{
	DWORD now = SL_NOW();
	if ((!sl_mirror && !(sl_transport && sl_carry_ok)) || !sl_enabled || sl_broken || !sl_started || !sl_msgs || !sl_data_due(now))
		return;
	sl_receive(now); /* hellos first: they name the pair a frame must belong to */
	for (int round = 0; round < 8 && !sl_broken; round++) {
		void *msgs[32];
		int n = ((sl_recv_fn)(*(void ***)sl_msgs)[1])(sl_msgs, SL_DATA_CHANNEL, msgs, 32);
		for (int i = 0; i < n && i < 32; i++) {
			unsigned char *m = msgs[i], hdr[SLM_CHANNEL + 4];
			if (!m || !safe_read(m, hdr, sizeof hdr))
				continue;
			sl_release_fn release = *(sl_release_fn *)(hdr + SLM_RELEASE);
			const struct sl_ident *id = (const struct sl_ident *)(hdr + SLM_IDENT);
			if (id->type != 16 || id->size != 8 || *(int *)(hdr + SLM_CHANNEL) != SL_DATA_CHANNEL || !release) {
				logline("STEAM link off: unexpected message layout on the data channel (identity type %d size %d channel %d)", id->type,
				        id->size, *(int *)(hdr + SLM_CHANNEL));
				sl_broken = 1;
				return;
			}
			int len = *(int *)(hdr + SLM_SIZE);
			const unsigned char *data = *(const unsigned char **)(hdr + SLM_DATA);
			struct sl_peer *p = sl_find(id->u.sid);
			struct rfx_frame f;
			if (p && (sl_mirrors(p) || sc_reads(p))) { /* not one of our players, or one whose hello never announced frames: unread */
				if (len >= RFX_ACK_LEN && len <= RFX_HDR + RFX_MAX_MSG && data && readable(data, len) && rfx_parse(data, (unsigned)len, &f))
					sl_frame_in(p, &f, now);
				else
					p->bad++;
			}
			release(m);
		}
		if (n < 32)
			break;
	}
	for (int k = 0; k < SL_PEERS; k++) {
		struct sl_peer *p = &slp[k];
		struct rfx_item due[RFX_HOLD + 1];
		int mirrors = sl_mirrors(p), carries = sc_reads(p);
		if (!mirrors && !carries)
			continue;
		if (mirrors) {
			sl_mirror_due(p, due, rfx_rx_tick(&p->rx, now, due, RFX_HOLD + 1));
			rfx_mirror_tick(&p->mir, now);
		}
		rfx_tx_tick(&p->tx, now);
		unsigned acked = sc_rx_acked(p), seen = p->iq && p->iq->highest > p->rx.highest ? p->iq->highest : p->rx.highest;
		if (acked != p->ack_sent && now - p->ack_at >= SL_ACK_EVERY) {
			unsigned char a[RFX_ACK_LEN];
			p->ack_sent = acked;
			p->ack_at = now;
			/* While carrying: reliable AND allowed to restart a broken session (core v22). A carrying sender falls back
			 * to PlayFab after 1.5 s without a confirmation, and in a quiet lobby (a pulse every 4 s) no data frame
			 * carries one back in time. Measured 2026-11-29 in the test copy: with the session to our own Steam ID in
			 * state 4 (closed), Steam delivered only messages sent with AutoRestartBrokenSession (the data frames, the
			 * SWITCH); pings and acks without it were dropped, reliable or not. A session between two PCs can end up in
			 * that state too. */
			sl_send_frame(p->sid, a, rfx_put_ack(a, p->my_epoch, p->their_epoch, acked, seen),
			              p->tx_stream || p->rx_started ? SL_SEND_RELIABLE | SL_SEND_NONAGLE | SL_SEND_AUTORESTART : SL_SEND_UNRELIABLE_NONAGLE | SL_SEND_AUTORESTART);
		}
		if (carries)
			sc_tick(p, now); /* fallback to PlayFab, resends, acks by PlayFab */
		if (p->tx_stream)
			continue; /* a carried stream never pauses: every frame must arrive */
		/* a player who stopped reading (a hung game, or the link broke over there): frames would pile up for
		 * that player. Stop until everything sent so far is confirmed. */
		unsigned oldest = rfx_tx_oldest(&p->tx, now);
		if (!p->quiet && oldest > SL_MIRROR_QUIET) {
			p->quiet = 1;
			logline("STEAM mirror to %s paused: nothing confirmed for %u s", p->name, SL_MIRROR_QUIET / 1000);
		} else if (p->quiet && !oldest) {
			p->quiet = 0;
			logline("STEAM mirror to %s resumed", p->name);
		}
	}
}

/* ------------------------------------------------------------------ freeze watch (core v14) */
/* the game's player number -> its CrossplayNetLibPlayer (player table +0xC0), and a label for log lines */
static unsigned char *sl_peer_of_player(int player)
{
	unsigned char *players = 0, *peer = 0;
	if (!exe_base || player < 0 || player > 7 || !safe_read(exe_base + RVA_PLAYERS_PTR, &players, 4) || !players ||
	    !safe_read(players + player * PLAYER_STRIDE + PLAYER_PEER_OFF, &peer, 4))
		return 0;
	return peer;
}
static void sl_player_label(int player, char *out)
{
	char name[48];
	unsigned char *peer = sl_peer_of_player(player);
	name[0] = 0;
	if (peer)
		read_refstr(peer + PEER_NAME, name, sizeof name);
	if (name[0])
		wsprintfA(out, "player %d (%s)", player, name);
	else
		wsprintfA(out, "player %d", player);
}

/* the lines for the match's message area (core v24): who the game waits for, and whether that player's game still
 * answers over Steam (then it is alive and only its PlayFab path is stuck) */
static char sl_wait_name[48];
static void sl_wait_line(int player, unsigned ms, char *out)
{
	unsigned char *peer = sl_peer_of_player(player);
	const struct sl_peer *p = sl_wpeer;
	sl_wait_name[0] = 0;
	if (peer)
		read_refstr(peer + PEER_NAME, sl_wait_name, sizeof sl_wait_name);
	if (!sl_wait_name[0])
		wsprintfA(sl_wait_name, "player %d", player + 1);
	const char *hint = "";
	if (p && p->ptr && p->ptr == peer && p->ready)
		hint = p->w_got ? ": their game still answers over Steam" : p->w_sent >= 3 ? ": no answer from their game over Steam either" : "";
	wsprintfA(out, "IRoN: waiting for %s (%u s)%s", sl_wait_name, ms / 1000, hint);
}
/* core v29: repeated short stalls caused by one player (netproxy.c stall_note) */
static void sl_stall_line(int player, int n, char *out)
{
	char name[48];
	unsigned char *peer = sl_peer_of_player(player);
	name[0] = 0;
	if (peer)
		read_refstr(peer + PEER_NAME, name, sizeof name);
	if (!name[0])
		wsprintfA(name, "player %d", player + 1);
	wsprintfA(out, "IRoN: the game keeps waiting for %s (%d short stalls in the last minute)", name, n);
}
/* the end of a wait. gone: 0 = that player is still in the game's player list (his turn data came), 1 = he is not
 * (dropped or quit; before core v25 this said "is back" then too), -1 = not known */
static void sl_wait_back_line(char *out, int gone)
{
	const char *n = sl_wait_name[0] ? sl_wait_name : "the player";
	if (gone > 0)
		wsprintfA(out, "IRoN: %s has left the game", n);
	else if (gone < 0)
		wsprintfA(out, "IRoN: no longer waiting for %s", n);
	else
		wsprintfA(out, "IRoN: %s is back", n);
}

/* w_waiting, every pass of the game's wait loop (after 1 s): the game waits for `player` */
static void sl_wait_pass(int player, unsigned ms)
{
	DWORD now = SL_NOW();
	if (player == sl_my_wait && now - sl_my_wait_at < 50) {
		sl_my_wait_ms = ms; /* the wait loop spins: look the player up at most every 50 ms */
		return;
	}
	unsigned char *peer = sl_peer_of_player(player);
	struct sl_peer *p = 0;
	/* core v26: when the game drops the awaited player it clears his entry, and its wait loop may pass once more before
	 * it ends (ROBOCOP, 2026-12-01 15:03): keep his network object for the end of this wait, which then finds it gone
	 * from the player list ("has left the game", not "no longer waiting") and keeps his Steam link's verdict. Only
	 * compared and looked up, never read through. */
	if (!peer && player == sl_my_wait)
		peer = sl_wait_peer;
	sl_wait_peer = peer; /* for the end of the wait: still in the player list, or gone */
	sl_my_wait = player, sl_my_wait_ms = ms, sl_my_wait_at = now;
	for (int k = 0; peer && k < SL_PEERS; k++)
		if (slp[k].ptr == peer)
			p = &slp[k];
	if (p == sl_wpeer)
		return;
	sl_wpeer = p;
	if (p) {
		p->w_sent = p->w_got = p->w_rtt_max = 0;
		p->mir.w_matched = p->mir.w_party_late = p->mir.w_steam_late = 0;
		p->ping_at = now - SL_WAIT_PING_EVERY; /* ping at once */
	}
}

/* "; Steam: ..." for a WAIT line about the player the game waits for. out: 512 bytes. */
static void sl_wait_text(char *out, int final)
{
	DWORD now = SL_NOW();
	struct sl_peer *p = sl_wpeer;
	out[0] = 0;
	if (!sl_enabled || sl_broken || !sl_msgs) {
		lstrcpyA(out, !sl_enabled || sl_broken ? "; Steam link off" : "; Steam link not running yet");
		return;
	}
	if (!p || !p->ptr) {
		lstrcpyA(out, "; Steam: no link to this player (no RoN-Fix 0.8+ there, or no Steam ID)");
		return;
	}
	if (!p->ready) {
		lstrcpyA(out, "; Steam: no link to this player (never answered)");
		return;
	}
	int n = wsprintfA(out, "; Steam: last heard %u ms ago, %u of %u pings answered during this wait", p->heard_at ? now - p->heard_at : 0,
	                  p->w_got, p->w_sent);
	if (p->w_got)
		n += wsprintfA(out + n, " (worst %u ms)", p->w_rtt_max);
	if (p->their_wait_at && now - p->their_wait_at < 3000) {
		char who[80];
		if (p->their_wait >= 0) {
			sl_player_label(p->their_wait, who);
			n += wsprintfA(out + n, "; that player is waiting for %s too (%u ms)", who, p->their_wait_ms);
		} else
			n += wsprintfA(out + n, "; that player is not waiting");
	}
	if (sl_mirror && sl_mirrors(p)) {
		/* the mirror's view: is what the game waits for already here on the other path? */
		struct rfx_mirror *m = &p->mir;
		if (m->steam.n)
			n += wsprintfA(out + n, "; mirror: %u messages from that player are here over Steam, not yet over PlayFab (oldest %u ms)",
			               m->steam.n, now - rfx_mq_at(&m->steam, 0)->t);
		else if (m->party.n)
			n += wsprintfA(out + n, "; mirror: %u messages from that player are here over PlayFab, not yet over Steam (oldest %u ms)",
			               m->party.n, now - rfx_mq_at(&m->party, 0)->t);
		else
			n += wsprintfA(out + n, "; mirror: nothing from that player waits on one path only");
		if (final && m->w_matched) {
			if (m->w_party_late && m->w_party_late >= m->w_steam_late)
				n += wsprintfA(out + n, "; in this wait PlayFab delivered up to %u ms after Steam", m->w_party_late);
			else if (m->w_steam_late)
				n += wsprintfA(out + n, "; in this wait Steam delivered up to %u ms after PlayFab", m->w_steam_late);
			else
				n += wsprintfA(out + n, "; in this wait both paths delivered in the same pass");
		}
	}
	if (final)
		wsprintfA(out + n, " -> %s", p->w_got ? "Steam link UP during the freeze" : p->w_sent ? "Steam link SILENT too" : "too short to tell");
}

/* the wait is over (w_check_pulse, no wait call for 1.5 s) */
static void sl_wait_over(void)
{
	sl_wpeer = 0;
	sl_my_wait = -1;
	sl_wait_peer = 0;
}

#include "steamcarry.c" /* stages 2 and 3 (core v22): the game's traffic between IRoN players over Steam */
