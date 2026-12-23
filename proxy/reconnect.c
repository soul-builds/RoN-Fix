/* ------------------------------------------------------------------ a lost connection that came back (core v35)
 * Included by netproxy.c after steamlink.c and joinfix.c. The research behind it: reverse/rejoin.md (2026-12-21); in short:
 *
 * A player's connection breaks for some seconds and comes back by itself (CrossplayProxy rejoins the Party network, about 17 s
 * after the loss). Nobody has dropped him, yet the match stands still for ever and every player has to restart the game. Why:
 * at a turn's end each PC sends its turn package (message type 7: number, player, commands) and waits for everybody's package of
 * the turn before. A package is taken only when its number is the next one (0x93FCD0), and after a reconnect CrossplayProxy
 * sends each PC's last THREE packages again, where the returned player needs the fourth last. He waits for it for ever, the
 * others wait for his next one, and his pulses keep everybody from dropping him.
 *
 * What IRoN does ([match] Reconnect=1, 0 = off):
 *   1. Repair. It keeps the bytes of the last packages of every player (rc_take, as the game takes them), and while the game waits for
 *      a player who answers again, it sends out everything anybody can be missing, once a second (rc_repair). They are the same bytes with
 *      the same numbers: a PC that has them already throws them away, one that needs them takes them, and no PC can get anything
 *      else, so this cannot put a match out of sync. One PC with IRoN in the match is enough; the others need nothing.
 *      The packages go out as type 0x47: every game reads it as 7 (0x950FB5 masks bit 0x40), but CrossplayProxy's list of the last
 *      three takes only a plain 7, so that list stays this PC's own.
 *   2. A way out. If the match still stands still RC_OUT_MS after his return (RC_OUT_UNSEEN_MS when no silence was seen), he is taken out of
 *      it with the network DLL's own drop request, {0x81, his place in the lobby's member list} (process_drop_request, DLL
 *      0x1001AD80): every PC drops him at once as after 20 s of silence, the vote opens, the match goes on. The game never sends
 *      this message by itself. rc_may_remove says when: above all never from a PC that lost its own connection (CrossplayProxy
 *      notes that) or that the others may have dropped: a request from a player who is not in their list any more crashes the
 *      other games (0x1001AF11 reads the sender without a check; rc_request keeps such a request from this game).
 *   3. Sooner back. CrossplayProxy waits a fixed 10 s before each try to rejoin; IRoN makes that 1 s (one byte in memory), so this PC
 *      is back sooner and tries more than once before the others drop it after 20 s. While stage 4 (steamcarry.c) keeps the
 *      match going over Steam and holds the rejoin window open for minutes, it stays 10 s: nobody waits then.
 *
 * Fix A's report ("I lost this player") waits while a repair is running (rc_waiting's answer): the game never takes a
 * single report back. Everything here runs on the game's main thread, from the wait loop (slot 62) and the pump (slot 15). */

#define RVA_TURN_TAKEN 0xa8ff64 /* DAT_00E8FF64[8]: per player, the number of the last turn package the game took */
#define RVA_TURN_OWN 0xa8ff84   /* DAT_00E8FF84: the number of this PC's last own package */
#define NETSYS_MEMBERS 0x12c    /* std::vector of the lobby's members, 0x60 bytes each, the PlayFab id first */
#define RC_MEMBER 0x60
#define RC_KEEP 16              /* packages kept per player (a power of 2); nobody can be more than 4 behind */
#define RC_PACKET 526           /* the longest: 8 bytes of header, 518 of commands */
#define RC_LOOK_MS 50           /* the wait loop spins: look at most this often */
#define RC_GONE_MS 6000         /* silent for this long and heard again: his connection was gone (a pulse comes every 4 s) */
#define RC_HEARD_MS 5500        /* he answers: heard at most this long ago */
#define RC_FIRST_MS 300         /* the first repair, this long after his return (the game's own three packages come first) */
#define RC_UNSEEN_MS 8000       /* no silence seen, but he answers and the match has been waiting for him this long: repair too */
#define RC_EVERY_MS 1000
#define RC_SLOW_AFTER 12        /* after this many repairs: every RC_SLOW_MS */
#define RC_SLOW_MS 4000
#define RC_OUT_MS 30000         /* after his return: the way out */
#define RC_OUT_UNSEEN_MS 120000 /* ... when no silence was seen: this long without anything moving. Not sooner: an open Save window (F10) stops a
                                 * player's turns, not his pulses (a modal loop, 0x83D4F4) */
#define RC_WARN_MS 30000        /* ... and the line that says so */
#define RC_OUT_STEP_MS 1500     /* ... later by this much per player number, so that one PC does it, not all at once */
#define RC_STILL_MS 20000
#define RC_STEADY_MS 10000      /* his place in the member list has not changed for this long */
#define RC_MIN_TURN 20          /* the match is under way */
#define RC_NEAR 6               /* turns: what happened to a PC counts until its match has gone on by more than that */
#define RC_AHEAD 8              /* a package numbered this far past our own: the others play on without us (4 is the most in lockstep) */
#define CP_LOST_AT 0x280        /* CrossplayProxy's service object (netsys + 0xCC): when this PC lost the Party network (CP 0x100235F0) */
#define CP_REJOINING 0x288      /* ... and a byte: 1 from then until it is back (CP 0x1001FC70) or has given up */

/* not in 2.4: it needs a match on two PCs with one connection cut first (reverse/rejoin.md). 0 = whatever ronfix.ini says, nothing is
 * hooked and nothing sent; with 1 again: [match] Reconnect back in ronfix.ini. */
#define RC_SHIPPED 0
static int rc_enabled = 1; /* [match] Reconnect */

struct rc_packet {
	int seq;
	unsigned short len; /* 0 = empty */
	unsigned char d[RC_PACKET];
};
struct rc_state {
	struct rc_packet kept[8][RC_KEEP];
	/* the wait that is going on */
	int waiting;           /* 1 = there is one */
	DWORD looked_at;
	int hold;              /* rc_waiting's last answer */
	DWORD heard[8];        /* the network DLL's "last heard" of each player when we last looked */
	DWORD back_at[8];      /* he was silent and is back since then, 0 = no */
	DWORD gone_ms[8];      /* ... how long he was silent */
	unsigned progress;     /* all package numbers together: any change = something moved */
	DWORD moved_at;
	unsigned tries, sent;  /* repairs, and the packages in them */
	DWORD tried_at;
	DWORD theirs_at;       /* another PC's repair came in */
	int skipped;
	int said;              /* 1 = the line about his return is on the screen; 2 = why nobody is removed is in the log */
	int place;             /* the place in the member list of the player the game waits for, -1 = not found */
	DWORD place_at;
	int remove_now;        /* 1 + the player to be removed at the next pump */
	int removals;
	DWORD removed_at;
	/* the match */
	int told;              /* this player was told that the others went on without him */
	int lost, lost_own;    /* this PC lost its own connection, and its turn then */
	int left, left_own;    /* the others have dropped somebody this PC still has, maybe this PC itself */
	/* always */
	unsigned lost_at[2];   /* CP_LOST_AT when we last looked */
	int lost_known;
	DWORD ticked_at;
};
static struct rc_state rc_own, *rc = &rc_own; /* (the tests play several PCs) */

static void rc_forget_wait(void)
{
	volatile unsigned char *p = (volatile unsigned char *)&rc->waiting; /* volatile: no memset (no CRT in the core) */
	volatile unsigned char *end = (volatile unsigned char *)&rc->told;
	while (p < end)
		*p++ = 0;
}
/* the match has ended (match_end_reset) */
static void rc_reset(void)
{
	rc_forget_wait();
	for (int i = 0; i < 8; i++)
		for (int j = 0; j < RC_KEEP; j++)
			*(volatile unsigned short *)&rc->kept[i][j].len = 0;
	rc->told = rc->lost = rc->left = 0;
}

/* ---- the match's tables */
struct rc_view {
	int local, own, taken[8], live[8];
	unsigned char *peer[8];
	DWORD heard[8];
};
static int rc_look(struct rc_view *v)
{
	unsigned char *players = 0, *info = 0;
	if (!safe_read(exe_base + RVA_PLAYERS_PTR, &players, 4) || !players || !safe_read(exe_base + RVA_GAMEINFO_PTR, &info, 4) || !info ||
	    !safe_read(info + GAMEINFO_LOCAL_OFF, &v->local, 4) || v->local < 0 || v->local > 7 ||
	    !safe_read(exe_base + RVA_TURN_TAKEN, v->taken, sizeof v->taken) || !safe_read(exe_base + RVA_TURN_OWN, &v->own, 4))
		return 0;
	for (int i = 0; i < 8; i++) {
		unsigned short fl = 0;
		v->peer[i] = 0, v->heard[i] = 0, v->live[i] = 0;
		if (!safe_read(players + i * PLAYER_STRIDE + 0x74, &fl, 2) || !(fl & 1) || (fl & 0x1d8) ||
		    !safe_read(players + i * PLAYER_STRIDE + PLAYER_PEER_OFF, &v->peer[i], 4) || !v->peer[i] ||
		    !safe_read(v->peer[i] + PEER_PULSE, &v->heard[i], 4)) {
			v->peer[i] = 0;
			continue;
		}
		v->live[i] = 1;
	}
	return 1;
}
/* a std::wstring's text: its length, 0 = none (or too long) */
static int rc_wstr(const unsigned char *s, unsigned short *out, int max)
{
	unsigned char h[24];
	if (!safe_read(s, h, 24))
		return 0;
	unsigned size = *(unsigned *)(h + 16), cap = *(unsigned *)(h + 20);
	if (!size || size > (unsigned)max || (cap <= 7 && size > 7) || !safe_read(cap > 7 ? *(const void **)h : (const void *)s, out, (int)size * 2))
		return 0;
	return (int)size;
}
/* a player's place in the lobby's member list, as the network DLL finds it (find_player_index 0x100175B0); -1 = not there */
static int rc_place(void *ns, const unsigned char *peer)
{
	unsigned char *v[2];
	unsigned short id[64], m[64];
	int n = peer ? rc_wstr(peer + PEER_ID, id, 64) : 0;
	if (!n || !safe_read((unsigned char *)ns + NETSYS_MEMBERS, v, 8) || !v[0] || v[1] < v[0] || (v[1] - v[0]) % RC_MEMBER || (v[1] - v[0]) / RC_MEMBER > 16)
		return -1;
	for (int i = 0; v[0] + i * RC_MEMBER < v[1]; i++) {
		int k = 0;
		if (rc_wstr(v[0] + i * RC_MEMBER, m, 64) != n)
			continue;
		while (k < n && m[k] == id[k])
			k++;
		if (k == n)
			return i;
	}
	return -1;
}
static void rc_name(const unsigned char *peer, int player, char *out, int n)
{
	out[0] = 0;
	if (peer)
		read_refstr(peer + PEER_NAME, out, n);
	if (!out[0])
		wsprintfA(out, "player %d", player + 1);
}

/* ---- 1. the repair */
/* w_pop: a message the game is about to handle. A turn package it will take (the next number of that player) is kept. */
static void rc_take(void *ns, const unsigned char *b, unsigned len, const unsigned char *sender, DWORD now)
{
	unsigned char *local = 0;
	int own = 0, pending = 1;
	if (!rc_enabled || !exe_ok || !len)
		return;
	if (b[0] == 0x0d && safe_read((unsigned char *)ns + NETSYS_LOCAL, &local, 4) && sender != local && safe_read(exe_base + RVA_VOTE_PENDING, &pending, 4) &&
	    !pending && safe_read(exe_base + RVA_TURN_OWN, &own, 4))
		rc->left = 1, rc->left_own = own; /* a vote about a dropped player, and there is none here */
	if (len < 8 || (b[0] & 0xbf) != 7 || b[5] > 7)
		return;
	int n = *(const short *)(b + 6), seq = *(const int *)(b + 1), last;
	if (b[0] == 0x47 && safe_read((unsigned char *)ns + NETSYS_LOCAL, &local, 4) && sender != local)
		rc->theirs_at = now ? now : 1;
	if (safe_read(exe_base + RVA_TURN_OWN, &own, 4) && seq > own + RC_AHEAD)
		rc->left = 1, rc->left_own = own;
	if (n < 0 || n > RC_PACKET - 8 || (unsigned)n + 8 > len || !safe_read(exe_base + RVA_TURN_TAKEN + 4 * b[5], &last, 4) || seq != last + 1)
		return;
	struct rc_packet *k = &rc->kept[b[5]][seq & (RC_KEEP - 1)];
	k->seq = seq, k->len = (unsigned short)(n + 8);
	for (int i = 0; i < n + 8; i++)
		((volatile unsigned char *)k->d)[i] = b[i];
	*(volatile unsigned char *)k->d = 0x47;
}
/* everything anybody can be missing: a player whose last package has number L stands at turn L and waits for number L - 1 */
static int rc_repair(void *ns, const struct rc_view *v)
{
	int from = v->own, n = 0;
	for (int i = 0; i < 8; i++)
		if (v->live[i] && v->taken[i] < from)
			from = v->taken[i];
	from--;
	for (int i = 0; i < 8; i++) {
		if (!v->live[i])
			continue;
		int s = v->taken[i] - RC_KEEP + 1;
		for (s = s > from ? s : from; s <= v->taken[i]; s++) {
			struct rc_packet *k = &rc->kept[i][s & (RC_KEEP - 1)];
			if (k->len && k->seq == s) {
				w_broadcast(ns, (int)(UINT_PTR)k->d, k->len, 1);
				n++;
			}
		}
	}
	return n;
}

/* ---- 2. the way out */
static unsigned rc_progress(const struct rc_view *v)
{
	unsigned n = (unsigned)v->own;
	for (int i = 0; i < 8; i++)
		n += v->live[i] ? (unsigned)v->taken[i] : 0;
	return n;
}
static int rc_near(int happened, int own_then, int own)
{
	return happened && own >= own_then && own <= own_then + RC_NEAR;
}
/* 0 = yes, else why not */
static const char *rc_may_remove(void *ns, const struct rc_view *v, int player, DWORD now)
{
	int pending = 0, flags = 0, desync = -1;
	if (!rc->lost_known)
		return "CrossplayProxy does not say whether this PC lost its own connection";
	if (rc_near(rc->lost, rc->lost_own, v->own))
		return "this PC itself was the one that was gone";
	if (rc->told || rc_near(rc->left, rc->left_own, v->own))
		return "the others may have gone on without this PC";
	if (v->own < RC_MIN_TURN || v->taken[player] < RC_MIN_TURN)
		return "the match has hardly begun";
	if (!safe_read((unsigned char *)ns + NETSYS_FLAGS, &flags, 4) || !(flags & 0x40))
		return "the game does not drop players now";
	if (!safe_read(exe_base + RVA_VOTE_PENDING, &pending, 4) || pending)
		return "a vote is open";
	if (now - rc->moved_at < RC_STILL_MS)
		return "the match is moving";
	for (int i = 0; i < 8; i++) {
		if (!v->live[i])
			continue;
		if (!safe_read(v->peer[i] + PEER_DESYNC, &desync, 4) || desync >= 0)
			return "a player is out of sync";
		if (i != v->local && now - v->heard[i] >= RC_HEARD_MS) /* he could miss the request and come back with the removed player in his list */
			return "another player does not answer";
		/* each PC takes the turn of the drop from the packages it has (0x959AB0): only when all have the same ones is it the same turn */
		if (i != player && v->taken[i] != v->own)
			return "the PCs do not stand at the same turn";
	}
	if (rc->place < 0 || now - rc->place_at < RC_STEADY_MS)
		return "his place in the lobby's member list is not certain";
	return 0;
}
static void rc_remove(void *ns, int player, DWORD now)
{
	struct rc_view v;
	unsigned char msg[5] = {0x81, 0, 0, 0, 0};
	char name[48], line[160];
	if (!rc_look(&v) || !v.live[player] || player == v.local || rc_progress(&v) != rc->progress || rc_may_remove(ns, &v, player, now) ||
	    rc_place(ns, v.peer[player]) != rc->place)
		return; /* something changed since rc_waiting decided */
	rc_name(v.peer[player], player, name, sizeof name);
	*(int *)(msg + 1) = rc->place;
	logline("RECONNECT: player %d (%s) answers, but the match stands at turn %d since %u s, after %u repairs: removing him on every PC (member %d)", player, name,
	        v.own, (unsigned)((now - rc->moved_at) / 1000), rc->tries, rc->place);
	wsprintfA(line, "IRoN: %s is connected, but their game cannot catch up; removing them so that the match can go on", name);
	ms_show(line);
	logline("MATCH line: %s", line);
	w_broadcast(ns, (int)(UINT_PTR)msg, 5, 1);
	logline("RECONNECT: %s", netsys_has_peer(ns, v.peer[player]) == 0 ? "done, he is out of this PC's player list" : "sent; he is still in this PC's player list");
}
/* has this PC lost its own connection? CrossplayProxy keeps when (it stays) and whether it is still trying to rejoin */
static int rc_cp_known; /* rc_install: CrossplayProxy is the build these places are from */
static void rc_own_loss(void *ns)
{
	unsigned char *svc = 0, trying = 0;
	unsigned at[2];
	int own = 0;
	if (!rc_cp_known || !safe_read((unsigned char *)ns + NETSYS_SERVICE, &svc, 4) || !svc || !safe_read(svc + CP_LOST_AT, at, 8) ||
	    !safe_read(svc + CP_REJOINING, &trying, 1)) {
		rc->lost_known = 0;
		return;
	}
	/* (the byte alone says nothing: it stays 1 when a match was left while rejoining) */
	if (((trying == 1 && rc->lost) || (rc->lost_known && (at[0] != rc->lost_at[0] || at[1] != rc->lost_at[1]))) && safe_read(exe_base + RVA_TURN_OWN, &own, 4)) {
		if (!rc->lost)
			logline("RECONNECT: this PC lost its own connection (its turn: %d)", own);
		rc->lost = 1, rc->lost_own = own;
	}
	rc->lost_at[0] = at[0], rc->lost_at[1] = at[1], rc->lost_known = 1;
}
static void rc_pause_tick(void);
/* the pump (slot 15; every pass, also inside the wait loop), where the game's own time-outs drop players too */
static void rc_tick(void *ns, DWORD now)
{
	if (!rc_enabled || !exe_ok)
		return;
	if (rc->remove_now) {
		int player = rc->remove_now - 1;
		rc->remove_now = 0;
		rc_remove(ns, player, now);
	}
	if (now - rc->ticked_at < RC_LOOK_MS)
		return;
	rc->ticked_at = now;
	rc_own_loss(ns);
	struct rc_view v; /* no look for a while: is the wait over, or did this PC only stand still itself (Alt-Tab)? */
	if (rc->waiting && now - rc->looked_at > 1500 && (!rc_look(&v) || rc_progress(&v) != rc->progress)) {
		if (rc->tries)
			logline("RECONNECT: the match goes on after %u repairs (%u packages sent)", rc->tries, rc->sent);
		rc_forget_wait();
	}
	rc_pause_tick();
}
/* a drop request arrived (steamcarry.c, in front of the network DLL's dispatcher; not there with [steam] Transport=0): when it names
 * this PC's player, the game says nothing at all to him and stands still */
static void rc_removed(void *ns, const unsigned char *msg)
{
	unsigned char *local = 0;
	int place = *(const int *)(msg + 1);
	if (!rc_enabled || !safe_read((unsigned char *)ns + NETSYS_LOCAL, &local, 4) || !local)
		return;
	int me = place >= 0 && rc_place(ns, local) == place;
	logline("RECONNECT: a request to remove member %d of the lobby%s", place, me ? ": this PC's player" : "");
	if (!me || rc->told)
		return;
	rc->told = 1;
	static const char line[] = "IRoN: your game could not catch up after the lost connection, and the others went on without you; leave this match";
	ms_show(line);
	logline("MATCH line: %s", line);
}
/* a drop request that came over PlayFab; id = its sender's (a std::wstring). 0 = it must not reach the network DLL: its sender is not in
 * the player list (any more), and the DLL would crash on him */
static int rc_request(void *ns, const void *id, const unsigned char *msg)
{
	unsigned short from[64], m[64];
	unsigned char *peer = 0;
	int n = rc_wstr((const unsigned char *)id, from, 64), count = 0;
	if (!exe_ok || !n || !safe_read((unsigned char *)ns + 4, &count, 4))
		return 1;
	for (int i = 0; i < count && i < 8; i++) {
		int k = 0;
		if (!safe_read((unsigned char *)ns + 8 + 4 * i, &peer, 4) || !peer || rc_wstr(peer + PEER_ID, m, 64) != n)
			continue;
		while (k < n && m[k] == from[k])
			k++;
		if (k == n) {
			rc_removed(ns, msg);
			return 1;
		}
	}
	logline("RECONNECT: a request to remove member %d of the lobby came from somebody who is not in the match any more: left out (it would crash the game)",
	        *(const int *)(msg + 1));
	return 0;
}

/* ---- slot 62, every pass of the wait loop after 1 s. 1 = he answers again and IRoN repairs: fix A keeps its report back */
static int rc_waiting(void *ns, int player, int ms, DWORD now)
{
	struct rc_view v;
	if (!rc_enabled || !exe_ok || player < 0 || player > 7)
		return 0;
	if (rc->waiting && now - rc->looked_at < RC_LOOK_MS)
		return rc->hold;
	if (!rc_look(&v) || !v.live[player] || player == v.local)
		return rc->hold = 0;
	unsigned progress = rc_progress(&v);
	int first = !rc->waiting, slept = !first && now - rc->looked_at >= RC_GONE_MS / 2; /* this PC itself stood still: everybody seems silent */
	rc->waiting = 1, rc->looked_at = now;
	if (first || progress != rc->progress)
		rc->progress = progress, rc->moved_at = now;
	for (int i = 0; i < 8; i++) {
		if (!v.live[i] || i == v.local)
			continue;
		if (slept)
			rc->heard[i] = 0;
		if ((int)(v.heard[i] - now) > 0)
			continue; /* not a time he was heard: the network DLL armed its time-outs again (now + 20 s, 0x1001BC20) */
		if (rc->heard[i] && v.heard[i] != rc->heard[i] && v.heard[i] - rc->heard[i] >= RC_GONE_MS) {
			char name[48];
			rc->back_at[i] = now ? now : 1, rc->gone_ms[i] = v.heard[i] - rc->heard[i];
			rc_name(v.peer[i], i, name, sizeof name);
			logline("RECONNECT: player %d (%s) answers again after %u.%u s of silence; his last package %d, this PC's %d", i, name,
			        (unsigned)(rc->gone_ms[i] / 1000), (unsigned)(rc->gone_ms[i] % 1000 / 100), v.taken[i], v.own);
		}
		rc->heard[i] = v.heard[i] ? v.heard[i] : 1;
	}
	DWORD back = rc->back_at[player];
	int answers = now - v.heard[player] < RC_HEARD_MS;
	rc->hold = 0;
	if (!answers || v.taken[player] < 1)
		return 0;
	if (back ? now - back >= RC_FIRST_MS : ms >= RC_UNSEEN_MS) {
		if (!rc->tries || now - rc->tried_at >= (rc->tries < RC_SLOW_AFTER ? RC_EVERY_MS : RC_SLOW_MS)) {
			rc->tried_at = now;
			if (rc->theirs_at && now - rc->theirs_at < RC_EVERY_MS && rc->skipped < 2)
				rc->skipped++; /* another PC does it already; now and then ours all the same, for what that one may not have */
			else {
				int n = rc_repair(ns, &v);
				rc->skipped = 0, rc->tries++, rc->sent += (unsigned)n;
				if (rc->tries <= 5 || rc->tries % 10 == 0)
					logline("RECONNECT: waiting for player %d: sent the turn packages anybody can be missing again (%d of them, try %u)", player, n, rc->tries);
			}
			int place = rc_place(ns, v.peer[player]); /* for the way out */
			if (place != rc->place || !rc->place_at)
				rc->place = place, rc->place_at = now ? now : 1;
		}
		if (back && !(rc->said & 1)) {
			char name[48], line[160];
			rc->said |= 1;
			rc_name(v.peer[player], player, name, sizeof name);
			if (rc_near(rc->lost, rc->lost_own, v.own))
				lstrcpyA(line, "IRoN: your connection is back; catching up with the match");
			else
				wsprintfA(line, "IRoN: %s is connected again; sending them the turns they missed", name);
			ms_show(line);
			logline("MATCH line: %s", line);
		}
	}
	DWORD still = now - rc->moved_at, since = back && now - back < still ? now - back : still, out = (back ? RC_OUT_MS : RC_OUT_UNSEEN_MS) + RC_OUT_STEP_MS * (DWORD)v.local;
	if (!back && since >= RC_WARN_MS && !(rc->said & 4) && !rc_near(rc->lost, rc->lost_own, v.own)) {
		char name[48], line[200];
		rc->said |= 4;
		rc_name(v.peer[player], player, name, sizeof name);
		wsprintfA(line, "IRoN: %s is connected, but their game sends no turns (an open Save window does that); if it stays so, they are removed in %d s", name,
		          (int)((out - since) / 1000));
		ms_show(line);
		logline("MATCH line: %s", line);
	}
	if (since < out)
		return rc->hold = back != 0;
	if (rc->remove_now || rc->removals >= 2 || (rc->removals && now - rc->removed_at < 10000))
		return 0;
	const char *no = rc_may_remove(ns, &v, player, now);
	if (!no)
		rc->remove_now = player + 1, rc->removals++, rc->removed_at = now;
	else if (!(rc->said & 2)) {
		rc->said |= 2;
		logline("RECONNECT: player %d answers and the match has waited for him %u s since then; not removed: %s", player, (unsigned)(since / 1000), no);
	}
	return 0;
}

/* ---- 3. sooner back: CrossplayProxy's pause before each try to rejoin the Party network (PartyNetworkRejoin, CP 0x1001FA40) */
#define RC_PAUSE_RVA 0x1fb89
static const char rc_pause_code[] = "8d4598c745d00a00000050c745d400000000"; /* lea eax,[ebp-0x68]; [ebp-0x30] = 10 s; push eax; ... */
static unsigned char *rc_pause;
static int rc_pause_at(unsigned char *cp)
{
	unsigned char *p = cp + RC_PAUSE_RVA;
	if (!bytes_are(p, rc_pause_code))
		return 0;
	static const unsigned char one = 1;
	if (!write_code(p + 6, &one, 1))
		return -1;
	rc_pause = p + 6;
	return 1;
}
static void rc_pause_tick(void)
{
	if (!rc_pause)
		return;
	unsigned char want = s4_service ? 10 : 1; /* (stage 4 holds the rejoin window open) */
	if (*(volatile unsigned char *)rc_pause != want)
		write_code(rc_pause, &want, 1);
}
static void rc_install(void)
{
	if (!rc_enabled) {
		logline("lost connections: as in the original game%s", RC_SHIPPED ? " ([match] Reconnect=0)" : "");
		return;
	}
	unsigned char *cp = (unsigned char *)GetModuleHandleA("CrossplayProxy.dll");
	int r = !cp ? -2 : !build_is(cp, CP_TIMESTAMP, CP_IMAGESIZE) ? -4 : rc_pause_at(cp);
	rc_cp_known = r > -2; /* the right build, whatever became of the pause */
	logline("lost connections: the match is repaired when a player's connection comes back%s ([match] Reconnect=1)",
	        r > 0 ? "; this PC tries to rejoin every second (the game: after 10 s)" : r == -2 ? "; the rejoin pause stays 10 s: CrossplayProxy.dll not loaded"
	                                                                  : r == -4 ? "; the rejoin pause stays 10 s: CrossplayProxy.dll is an unknown build"
	                                                                  : r == -1 ? "; the rejoin pause stays 10 s: the code could not be written"
	                                                                            : "; the rejoin pause stays 10 s: unexpected code in CrossplayProxy.dll");
}
