/* ------------------------------------------------------------------ out of sync: the recovery, and the packages after a drop
 * Included by netproxy.c after reconnect.c. The research, the instructions and the runs between copies: reverse/oos-recovery.md.
 *
 * A. Who sends the saved match (of_donor; was "fix B", no switch).
 *    After an out of sync the game can go on: one player saves the match, everybody else loads his file. With more than two players
 *    0x93E9E0 votes on that player, but it asks for places 0..n-1 of the network list and takes the checksums and names of the
 *    room's SLOTS with those numbers. A slot without a person has checksum 0, empty ones agree with each other, and in a room with a gap
 *    the empty slot can win: nobody has its name, and the game reads through a null pointer (crash 0x460CC9). Up to 2.5.3 IRoN then
 *    took the first player of the network list, which is the PC itself on every PC: all sent, nobody received, the match was over.
 *    Now: - the game's vote is taken again with the checksums a PC lacks when it stopped waiting for the turn's last packages early (they
 *           have arrived by then and lie unread in its store: of_fill). A PC that lacks none keeps the game's own answer.
 *         - when the vote names nobody: the lowest slot of the biggest group of players whose checksums agree. Checksums and slots are the
 *           same on every PC, so every PC with IRoN chooses the same player.
 *         - a player the others have dropped is nobody either. The network DLL keeps him in its list until he says goodbye or has been silent for
 *           20 s, so the vote can still find him, on one PC and not on the next (code review, 2026-12-25). Left as it is: a sender whose list
 *           still has him waits for his answer too (0xCBEE70 = the list's length), and without one gives up after 20 s, as before. It must not
 *           simply go on without it: a dropped player whose game still hears the others can be in the recovery as well, and his answer
 *           would be counted for that of a player who has not given his yet and would then get no file.
 *    Players without IRoN: where the vote names somebody, IRoN chooses as they do. Where it names nobody their game crashes, whatever
 *    IRoN does; so there is no room in which the two could choose differently, but for a PC without IRoN that was cut short (it votes on
 *    half the checksums; nothing here can change that).
 *
 * B. A dropped player's last packages ([match] DropPackages=1).
 *    When a player is dropped, some PCs can have one or two of his packages more than others. The game brings them in line: a sync
 *    point, every PC sends all it has of him, another sync point. But it sends them from its store, where a package it has run is emptied
 *    (his orders are missing) and one it has not is still coded as it came (it is coded again, so it arrives as plain text and is
 *    "decoded" into garbage). The PC that lacked it takes the first copy that comes, and the match goes out of sync a second later.
 *    Now this PC keeps the last packages of every player as they came (of_take) and sends the dropped player's again just before its
 *    own message for the first sync point (of_before_sync). Nobody sends a broken one before he has everybody's message for that point, so
 *    the right ones are normally there first, on PCs without IRoN too. Not for certain: only the messages of ONE player stay in order, and a broken copy of
 *    a PC without IRoN can overtake the right one of a PC with it on the way to a third; then it is as without IRoN. A second copy of a package is
 *    ignored by its number (0x93FF6A). They are the same bytes with the same numbers: nothing else can come out of it.
 *    This PC's own game sends no broken one any more: its own way of sending them again is given the kept bytes (of_resend). That also covers a package
 *    that came after of_before_sync, and it keeps the list of a returning player right: CrossplayProxy keeps the last three packages
 *    of type 7 this PC has sent, whoever's they are, and sends them again to everybody who comes back after a lost connection. After a
 *    drop those were the dropped player's broken ones, in place of the three of this PC the returned player needs.
 *    A kept package goes out only when the game's own store holds the same one (of_stored); else the game's own way is left as it is.
 *    A PC with IRoN among players without can still be the one that lacks a package: a copy that was coded twice is recognised (the
 *    checksum order is readable as it is, and its last number is the sum of the other fifteen) and coded once. */

#define RVA_PACKAGES 0xa901a0 /* 0xE901A0: PackageFifo[8], 0x29F0 each: four numbers, then 20 packages of 0x218 */
#define PKG_FIFO 0x29f0
#define PKG_SIZE 0x218     /* +0 number, +4 slot, +8 in use, +0x10 short length, +0x12 the orders */
#define PKG_IN_FIFO 20
#define RVA_NEED_SYNCS 0xaae3e4 /* 0xEAE3E4: DropControl's list of dropped players: count; +0xC the slots */
#define GAME_SEED 0x10     /* Game +0x10: the match's seed; the packages are coded with its bits 8-23 (0x94C31D, 0x94C5E0) */
#define OF_KEEP 32         /* packages kept per player (a power of 2) */
#define OF_AGAIN 12        /* ... and sent again after his drop: nobody can be that far behind */
#define OF_CHECKSUMS 0x41  /* the checksum order (0x39): 15 numbers and their sum */

static int of_enabled = 1; /* [match] DropPackages */

struct of_table {
	unsigned cs[8];         /* the turn's checksums by slot, 0 = none */
	unsigned char *peer[8]; /* the players by slot, 0 = nobody there or not in the network list */
	unsigned char *list[8]; /* the network list */
	unsigned seed;
	int turn;
};
static int of_look(void *ns, struct of_table *t)
{
	unsigned char *game = 0;
	int n = 0;
	if (!exe_ok || !safe_read(exe_base + RVA_PLAYERS_PTR, &game, 4) || !game || !safe_read(exe_base + RVA_TURN_CHECKSUMS, t->cs, sizeof t->cs) ||
	    !safe_read((unsigned char *)ns + 4, &n, 4) || n < 1 || n > 8 || !safe_read((unsigned char *)ns + 8, t->list, sizeof t->list) ||
	    !safe_read(game + GAME_SEED, &t->seed, 4) || !safe_read(exe_base + RVA_CUR_FRAME, &t->turn, 4))
		return 0;
	for (int i = 0; i < 8; i++) {
		unsigned char *p = 0;
		t->peer[i] = 0;
		if (!safe_read(game + i * PLAYER_STRIDE + PLAYER_PEER_OFF, &p, 4) || !p)
			continue;
		for (int j = 0; j < n; j++)
			if (t->list[j] == p)
				t->peer[i] = p;
	}
	return 1;
}
/* The checksum in a package's n bytes d, which are coded with key (0 = plain); 0 = there is none. The order can stand anywhere
 * (random bytes lie between the orders): it is the place where the last number is the sum of the fifteen before it. In 20,558
 * packages of a real match this found the one checksum in all but the first four, which have none, and nothing else. */
static unsigned char of_byte(const unsigned char *d, int n, int i, unsigned key)
{
	return i < (n & ~1) ? (unsigned char)(d[i] ^ (i & 1 ? key >> 8 : key)) : d[i]; /* an odd last byte is not coded */
}
static unsigned of_checksum(const unsigned char *d, int n, unsigned key)
{
	for (int at = 0; at + OF_CHECKSUMS <= n; at++) {
		if (of_byte(d, n, at, key) != 0x39)
			continue;
		unsigned sum = 0, v = 0;
		for (int k = 0; k < 16; k++) {
			sum += v; /* the ones before this */
			v = 0;
			for (int b = 0; b < 4; b++)
				v |= (unsigned)of_byte(d, n, at + 1 + 4 * k + b, key) << (8 * b);
		}
		if (v && v == sum)
			return v;
	}
	return 0;
}
static unsigned of_key(unsigned seed) { return (seed >> 8) & 0xffff; }

/* the checksums of this turn that this PC has not read: from the packages still unread. Returns how many. */
static int of_fill(struct of_table *t)
{
	int filled = 0;
	for (int i = 0; i < 8; i++) {
		if (!t->peer[i] || t->cs[i])
			continue;
		const unsigned char *e = exe_base + RVA_PACKAGES + i * PKG_FIFO + 0x10;
		for (int k = 0; k < PKG_IN_FIFO && !t->cs[i]; k++, e += PKG_SIZE) {
			unsigned char p[PKG_SIZE];
			if (!safe_read(e, p, sizeof p))
				break;
			int n = *(const short *)(p + 0x10);
			if (*(const int *)p != t->turn - 1 || *(const int *)(p + 4) != i || !*(const int *)(p + 8) || n < 1 || n > PKG_SIZE - 0x12)
				continue; /* a turn takes the packages numbered one less (0x93F60F) */
			t->cs[i] = of_checksum(p + 0x12, n, of_key(t->seed));
			filled += t->cs[i] != 0;
		}
	}
	return filled;
}
/* the game's vote as it is, mistake and all (0x93EA65 to 0x93EB51): the slot it takes */
static int of_vote(const struct of_table *t)
{
	int votes[8], best = 0;
	for (int i = 0; i < 8; i++) {
		votes[i] = 0;
		for (int j = 0; t->list[i] && j < 8; j++)
			votes[i] += t->cs[j] == t->cs[i];
	}
	for (int i = 1; i < 8; i++)
		if (votes[i] > votes[best])
			best = i;
	return best;
}
/* the vote as it was meant: the lowest slot of the biggest group of players who agree; without any checksum the lowest slot; -1 = nobody */
static int of_choose(const struct of_table *t)
{
	int best = -1, most = -1;
	for (int i = 0; i < 8; i++) {
		int n = 0;
		if (!t->peer[i])
			continue;
		for (int j = 0; t->cs[i] && j < 8; j++)
			n += t->peer[j] && t->cs[j] == t->cs[i];
		if (n > most)
			best = i, most = n;
	}
	return best;
}
/* slot 36, called by the vote: named = the player the game found by the name it voted for, 0 = nobody has it */
static void *of_donor(void *ns, void *named)
{
	struct of_table t;
	if (!of_look(ns, &t)) {
		void *first = 0;
		if (!named && safe_read((unsigned char *)ns + 8, &first, 4))
			logline("OOS recovery: the vote names nobody and the match's tables cannot be read: the first player of the list, instead of a crash");
		return named ? named : first;
	}
	int filled = of_fill(&t), here = 0;
	for (int i = 0; i < 8; i++)
		here |= named && t.peer[i] == named; /* else he has been dropped and only the network DLL still has him */
	if (here && !filled)
		return named;
	int k = of_vote(&t), vote = k + 1;
	if (!t.peer[k])
		k = of_choose(&t);
	if (k < 0)
		return named;
	char name[48];
	name[0] = 0;
	read_peer_name(t.peer[k], name, sizeof name);
	logline("OOS recovery: the match is taken from %s in slot %d (%s slot %d%s; %d checksums read from packages that had not been run)",
	        name[0] ? name : "?", k + 1, here ? "the game's vote was cut short, complete it says" : "the game's vote names", vote,
	        vote == k + 1 ? "" : named && !here ? ", whose player has been dropped" : ", where nobody is", filled);
	return t.peer[k];
}

/* ---- B. a dropped player's last packages */
struct of_packet {
	int seq;
	unsigned short len; /* 0 = empty */
	unsigned char d[RC_PACKET];
};
static struct of_packet of_kept[8][OF_KEEP];
static unsigned of_sent; /* bit = slot: sent again for the drop that is going on */

static void of_reset(void) /* the match has ended */
{
	for (int i = 0; i < 8; i++)
		for (int j = 0; j < OF_KEEP; j++)
			*(volatile unsigned short *)&of_kept[i][j].len = 0;
	of_sent = 0;
}
/* w_pop: a message the game is about to handle; a package it will take (the next number of that player) is kept */
static void of_take(unsigned char *b, unsigned len, const unsigned char *sender)
{
	unsigned char *game = 0, *owner = 0;
	int last;
	if (!of_enabled || !exe_ok || len < 8 || (b[0] & 0xbf) != 7 || b[5] > 7)
		return;
	int n = *(const short *)(b + 6), seq = *(const int *)(b + 1), i = b[5];
	if (n < 0 || n > RC_PACKET - 8 || (unsigned)n + 8 > len || !safe_read(exe_base + RVA_TURN_TAKEN + 4 * i, &last, 4) || seq != last + 1 ||
	    !safe_read(exe_base + RVA_PLAYERS_PTR, &game, 4) || !game || !safe_read(game + i * PLAYER_STRIDE + PLAYER_PEER_OFF, &owner, 4))
		return;
	if (sender != owner && b[0] == 7) { /* the game's own way of bringing a dropped player's packages in line */
		unsigned seed = 0;
		if (!safe_read(game + GAME_SEED, &seed, 4))
			return;
		unsigned key = of_key(seed);
		if (key && of_checksum(b + 8, n, 0) && !of_checksum(b + 8, n, key)) {
			for (int k = 0; k < (n & ~1); k++)
				b[8 + k] ^= (unsigned char)(k & 1 ? key >> 8 : key);
			logline("DROP: package %d of player %d came from another player, coded twice: put right", seq, i + 1);
		} else if (!of_checksum(b + 8, n, key)) {
			logline("DROP: package %d of player %d came from another player %s", seq, i + 1, n ? "and cannot be checked" : "without its orders");
			return; /* not one to be passed on */
		}
	}
	struct of_packet *k = &of_kept[i][seq & (OF_KEEP - 1)];
	k->seq = seq, k->len = (unsigned short)(n + 8);
	for (int j = 0; j < n + 8; j++)
		((volatile unsigned char *)k->d)[j] = b[j];
	*(volatile unsigned char *)k->d = 0x47; /* every game reads it as 7 (0x950FB5); CrossplayProxy's list of the last three own packages takes only 7 */
}
/* Is the kept package the one this match's game has? Its store still holds a player's last 20 packages where they lay: one that has not
 * run as it came, one that has run decoded in place (0x94C5E0). A package of an earlier match, or of another player in that slot, differs. */
static int of_stored(int i, const struct of_packet *k, unsigned key)
{
	int n = k->len - 8;
	const unsigned char *e = exe_base + RVA_PACKAGES + i * PKG_FIFO + 0x10;
	if (n < 1 || n > PKG_SIZE - 0x12)
		return 0;
	for (int c = 0; c < PKG_IN_FIFO; c++, e += PKG_SIZE) {
		unsigned char p[PKG_SIZE];
		if (!safe_read(e, p, sizeof p))
			return 0;
		if (*(const int *)p != k->seq || *(const int *)(p + 4) != i)
			continue;
		int raw = *(const short *)(p + 0x10) == n, run = 1;
		for (int j = 0; j < n; j++) {
			raw &= p[0x12 + j] == k->d[8 + j];
			run &= p[0x12 + j] == of_byte(k->d + 8, n, j, key);
		}
		return raw || run;
	}
	return 0;
}
/* w_broadcast: this PC's message for a sync point is about to go out */
static void of_before_sync(void *ns)
{
	int count = 0, *slots = 0;
	unsigned char *game = 0;
	unsigned seed = 0;
	if (!of_enabled || !exe_ok || !safe_read(exe_base + RVA_NEED_SYNCS, &count, 4) || !safe_read(exe_base + RVA_NEED_SYNCS + 12, &slots, 4))
		return;
	if (count < 1 || count > 8 || !slots) {
		of_sent = 0; /* no drop going on */
		return;
	}
	if (!safe_read(exe_base + RVA_PLAYERS_PTR, &game, 4) || !game || !safe_read(game + GAME_SEED, &seed, 4))
		return;
	for (int c = 0; c < count; c++) {
		int i = -1, last = 0, n = 0, other = 0;
		if (!safe_read(slots + c, &i, 4) || i < 0 || i > 7 || (of_sent >> i & 1) || !safe_read(exe_base + RVA_TURN_TAKEN + 4 * i, &last, 4))
			continue;
		of_sent |= 1u << i;
		for (int s = last - OF_AGAIN + 1; s <= last; s++) {
			struct of_packet *k = &of_kept[i][s & (OF_KEEP - 1)];
			if (!k->len || k->seq != s)
				continue;
			if (of_stored(i, k, of_key(seed))) {
				w_broadcast(ns, (int)(UINT_PTR)k->d, k->len, 1);
				n++;
			} else
				other++;
		}
		char more[80];
		more[0] = 0;
		if (other)
			wsprintfA(more, "; %d kept ones are not the game's and stay here", other);
		logline("DROP: player %d's last %d packages (up to number %d) sent to everybody as he sent them%s", i + 1, n, last, more);
	}
}
/* w_broadcast: a package of another player's, of type 7: only the game's own way of bringing a dropped player's packages in line sends those
 * (0x952380 -> 0x94C1E0, no other caller). 1 = his own bytes have gone out in its place; they are of type 0x47, which CrossplayProxy does not keep. */
static int of_resend(void *ns, const unsigned char *d, int len, int *ret)
{
	unsigned char *info = 0, *game = 0;
	unsigned seed = 0;
	int local = -1;
	if (!of_enabled || !exe_ok || !d || len < 8 || d[0] != 7 || d[5] > 7 || !safe_read(exe_base + RVA_GAMEINFO_PTR, &info, 4) || !info ||
	    !safe_read(info + GAMEINFO_LOCAL_OFF, &local, 4) || local < 0 || local > 7 || local == d[5] ||
	    !safe_read(exe_base + RVA_PLAYERS_PTR, &game, 4) || !game || !safe_read(game + GAME_SEED, &seed, 4))
		return 0;
	int seq = *(const int *)(d + 1), i = d[5];
	struct of_packet *k = &of_kept[i][seq & (OF_KEEP - 1)];
	int kept = k->len && k->seq == seq && of_stored(i, k, of_key(seed));
	logline("DROP: the game sends player %d's package %d again (%d bytes of orders): %s", i + 1, seq, *(const short *)(d + 6),
	        kept ? "his own bytes go out instead" : "not kept here, it goes out as the game has it");
	if (!kept)
		return 0;
	*ret = w_broadcast(ns, (int)(UINT_PTR)k->d, k->len, 1);
	return 1;
}

/* ---- the log: how a file transfer went (the saved match after an out of sync, a map in the lobby). The game gives up when no message of
 * the file has come for 20 s (every one of them starts the 20 s anew: 0x93946C to 0x939664), when the file is not whole, when the game is
 * being left, or when the player presses the button; its own log does not say which. */
#define RVA_FILE_STATE 0x8bee64 /* 0xCBEE64: 2 = the pieces are coming, 3 = the last message is here, 4 = whole or not */
#define RVA_FILE_BYTES 0xab0458 /* 0xEB0458: how many there will be; +4 how many are here */
#define RVA_QUIT 0xa335c4
static DWORD of_file_at, of_file_since;
static void of_file_in(const unsigned char *b, unsigned len) /* w_pop: 0x11 begin, 0x13 a piece, 0x15 the end; to the sender: 0x12 ready, 0x14 all here */
{
	int bytes[2] = {0, 0};
	if (!len || b[0] < 0x11 || b[0] > 0x15)
		return;
	of_file_at = GetTickCount();
	if (b[0] == 0x11)
		of_file_since = of_file_at;
	else if (b[0] == 0x15 && exe_ok && safe_read(exe_base + RVA_FILE_BYTES, bytes, 8))
		logline("FILE transfer: its last message is here %lu ms after the first: %d of %d bytes", of_file_at - of_file_since, bytes[1], bytes[0]);
}
static void of_file_ends(const unsigned char *b, int len) /* w_broadcast, w_send_to_peer */
{
	static DWORD said;
	int bytes[2] = {0, 0}, state = 0, quit = 0;
	DWORD now = GetTickCount();
	if (len != 1 || !b || b[0] != 0x16 || !exe_ok || now - said < 1000 || !safe_read(exe_base + RVA_FILE_BYTES, bytes, 8) ||
	    !safe_read(exe_base + RVA_FILE_STATE, &state, 4) || !safe_read(exe_base + RVA_QUIT, &quit, 4))
		return;
	said = now;
	logline("FILE transfer: this PC ends it: %d of %d bytes here, state %d, %lu ms after the last message of the file%s", bytes[1], bytes[0], state,
	        now - of_file_at, quit ? ", the game is being left" : "");
}
