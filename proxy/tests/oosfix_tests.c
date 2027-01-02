/* Unit tests for the recovery from an out of sync (who sends the saved match) and for the packages after a drop: oosfix.c,
 * reverse/oos-recovery.md. Included by thunk_test.c after oos_tests.c (zero). Three PCs with a fake game image each; every
 * network list begins with the PC itself, as seen in the copies. Everything goes in where the game goes in: slot 36 called from the
 * vote's own address, slot 23 (pop), slot 22 (broadcast). So the same tests ran against the core of 2.5.3, where they fail
 * (commit 0e2b34f; oft_patterns came later and looks into oosfix.c). */

#define OFT_CHECKSUMS 0x8bee90 /* 0xCBEE90 */
#define OFT_FIFO 0xa901a0      /* 0xE901A0 + slot * 0x29F0; the entries from +0x10, 0x218 bytes each */
#define OFT_TURN 0xa8ff84      /* 0xE8FF84 */
#define OFT_TAKEN 0xa8ff64     /* 0xE8FF64 */
#define OFT_NEED 0xaae3e4      /* 0xEAE3E4: how many dropped players' packages are to be brought in line; the slots: *0xEAE3F0 */
#define OFT_SEED 0x5eb1a7c3u
#define OFT_CODE 0x53eb8b      /* so that the call returns to 0x53EB99, as the vote's */

static struct oft_pc {
	unsigned char *img, ns[0x340], players[0x900], gi[0x300];
} oft[3];
static unsigned char oft_peer[8][0x100]; /* the players' objects, by slot */
static void *oft_named;                  /* what the game's search by name finds */
static int oft_need_slot[8];

static __attribute__((thiscall)) void *oft_find(void *self, wstr24 name) { (void)self, (void)name; return oft_named; }
typedef void *(__cdecl *oft_vote_fn)(void *ns, void *slot36);

/* the room: slots[] = the players' slots; PC k sits in slots[k] */
static int oft_room(const int *slots, int n)
{
	for (int k = 0; k < 3; k++) {
		struct oft_pc *p = &oft[k];
		if (!p->img && !(p->img = VirtualAlloc(NULL, 0xac0000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)))
			return 0;
		zero(p->ns, sizeof p->ns), zero(p->players, sizeof p->players), zero(p->gi, sizeof p->gi);
		zero(p->img + OFT_CHECKSUMS, 32), zero(p->img + OFT_FIFO, 8 * 0x29f0), zero(p->img + OFT_TAKEN, 64);
		zero(p->img + OFT_NEED, 32);
		*(unsigned char **)(p->img + RVA_PLAYERS_PTR) = p->players;
		*(unsigned char **)(p->img + RVA_GAMEINFO_PTR) = p->gi;
		*(int *)(p->gi + GAMEINFO_LOCAL_OFF) = slots[k];
		*(unsigned *)(p->players + 0x10) = OFT_SEED;
		p->players[0x820] = 4;
		*(int *)(p->img + OFT_TURN) = 101;
		*(int **)(p->img + OFT_NEED + 12) = oft_need_slot;
		*(int *)(p->ns + 4) = n;
		void **list = (void **)(p->ns + 8);
		int at = 0;
		list[at++] = oft_peer[slots[k]];
		for (int i = 0; i < n; i++) {
			*(unsigned short *)(p->players + slots[i] * PLAYER_STRIDE + 0x74) = 1;
			*(unsigned char **)(p->players + slots[i] * PLAYER_STRIDE + PLAYER_PEER_OFF) = oft_peer[slots[i]];
			if (i != k)
				list[at++] = oft_peer[slots[i]];
		}
		*(void **)(p->ns + NETSYS_LOCAL) = list[0];
		static const unsigned char code[] = {0x55, 0x89, 0xe5, 0x83, 0xec, 0x18, 0x8b, 0x4d, 0x08, 0x8b, 0x45, 0x0c, 0xff, 0xd0, 0x89, 0xec, 0x5d, 0xc3};
		for (unsigned i = 0; i < sizeof code; i++) /* push ebp; mov ebp,esp; sub esp,18h (the name by value); mov ecx,[ebp+8]; mov eax,[ebp+0Ch]; call eax; leave; ret */
			p->img[OFT_CODE + i] = code[i];
	}
	return 1;
}
static void oft_sums(int k, unsigned a, unsigned b, unsigned c, unsigned d)
{
	unsigned *cs = (unsigned *)(oft[k].img + OFT_CHECKSUMS);
	cs[0] = a, cs[1] = b, cs[2] = c, cs[3] = d;
}
static int oft_slot(void *peer)
{
	for (int i = 0; i < 8; i++)
		if (peer == oft_peer[i])
			return i;
	return -1;
}
/* the slot PC k takes the saved match from; named = the slot whose player the game's own vote found, -1 = nobody */
static int oft_vote(int k, int named)
{
	exe_base = oft[k].img;
	oft_named = named < 0 ? 0 : oft_peer[named];
	return oft_slot(((oft_vote_fn)(void *)(oft[k].img + OFT_CODE))(oft[k].ns, (void *)w_find_player_by_name));
}

/* a turn package as it goes over the line: some orders, the checksums (0x39, 15 numbers, their sum), turn data. Returns its length. */
static int oft_package(unsigned char *m, int seq, int who, unsigned sum, int orders, int coded)
{
	int n = 0;
	unsigned char *d = m + 8;
	unsigned left = sum;
	for (; n < orders; n++)
		d[n] = (unsigned char)(n * 7 + seq + 0x39);
	d[n++] = 0x39;
	for (int i = 0; i < 15; i++, n += 4)
		*(unsigned *)(d + n) = i < 14 ? (unsigned)(i * 77777 + seq) : left, left -= i * 77777 + seq;
	*(unsigned *)(d + n) = sum, n += 4;
	for (int i = 0; i < 21; i++)
		d[n++] = (unsigned char)(i == 0 ? 0x4a : i);
	m[0] = 7, *(int *)(m + 1) = seq, m[5] = (unsigned char)who, *(short *)(m + 6) = (short)n;
	for (int i = 0; coded && i + 1 < n; i += 2)
		*(unsigned short *)(d + i) ^= (unsigned short)(OFT_SEED >> 8);
	return n + 8;
}
/* ... as it lies unread in PC k's store */
static void oft_unread(int k, int slot, int stamp, unsigned sum, int orders)
{
	unsigned char m[600], *e = oft[k].img + OFT_FIFO + slot * 0x29f0 + 0x10 + 7 * 0x218;
	int n = oft_package(m, stamp, slot, sum, orders, 1);
	*(int *)e = stamp, *(int *)(e + 4) = slot, *(int *)(e + 8) = 1, *(short *)(e + 0x10) = (short)(n - 8);
	for (int i = 8; i < n; i++)
		e[0x12 + i - 8] = m[i];
}

/* ---- the network, for the packages after a drop */
static unsigned char oft_in[600];
static int oft_in_len;
static void *oft_from;
static int THISCALL oft_pop(void *self, void *buf, void **sender, unsigned *len)
{
	(void)self;
	for (int i = 0; i < oft_in_len; i++)
		((unsigned char *)buf)[i] = oft_in[i];
	*sender = oft_from, *len = (unsigned)oft_in_len;
	return 1;
}
static struct { int len; unsigned char d[600]; } oft_out[64];
static int oft_nout;
static int THISCALL oft_broadcast(void *self, int data, int len, int flag)
{
	(void)self, (void)flag;
	if (oft_nout < 64 && len <= 600) {
		oft_out[oft_nout].len = len;
		for (int i = 0; i < len; i++)
			oft_out[oft_nout].d[i] = ((const unsigned char *)(UINT_PTR)data)[i];
		oft_nout++;
	}
	return 1;
}
static int oft_unrun = 1000; /* packages from this number on have not run yet */
/* the game's own store: a package as it came, or, once it has run, decoded in place, its size and its mark 0 */
static unsigned char *oft_store(int k, const unsigned char *m)
{
	unsigned char *e = oft[k].img + OFT_FIFO + m[5] * 0x29f0 + 0x10 + *(int *)(m + 1) % 20 * 0x218;
	int n = *(short *)(m + 6), unrun = *(int *)(m + 1) >= oft_unrun;
	*(int *)e = *(int *)(m + 1), *(int *)(e + 4) = m[5], *(int *)(e + 8) = unrun, *(short *)(e + 0x10) = (short)(unrun ? n : 0);
	for (int i = 0; i < n; i++)
		e[0x12 + i] = m[8 + i];
	for (int i = 0; !unrun && i + 1 < n; i += 2)
		*(unsigned short *)(e + 0x12 + i) ^= (unsigned short)(OFT_SEED >> 8);
	return e;
}
/* PC k gets the message in oft_in from `from`; the game takes a package when its number is the next one. buf = what the game reads */
static void oft_get(int k, int from, unsigned char *buf)
{
	void *sender = 0;
	unsigned len = 0;
	exe_base = oft[k].img, oft_from = oft_peer[from];
	w_pop(oft[k].ns, buf, &sender, &len);
	int *taken = (int *)(oft[k].img + OFT_TAKEN) + buf[5];
	if (sender && (buf[0] & 0xbf) == 7 && *(int *)(buf + 1) == *taken + 1)
		++*taken, oft_store(k, buf);
}
/* How PC 0 votes in a room with the players in `slots` and these checksums (by slot): the plain game, written down again from its
 * code (0x93EA65 to 0x93EB51) without looking at oosfix.c. It asks for places 0..n-1 of the list and means slots. -1 = nobody is there: it crashes. */
static int oft_plain(const unsigned *cs, int slots, int n)
{
	int best = 0, most = -1;
	for (int i = 0; i < n; i++) {
		int v = 0;
		for (int j = 0; j < 8; j++)
			v += cs[i] == cs[j];
		if (v > most)
			best = i, most = v;
	}
	return slots >> best & 1 ? best : -1;
}
/* every room of 3 to 8 players in 8 slots, with every way in which their games can agree and differ. Two answers: where the plain game
 * survives IRoN takes the same player; where it does not, every PC takes the same one: there, in the biggest group, the lowest slot. */
static void oft_patterns(void)
{
	unsigned *cs = (unsigned *)(oft[0].img + OFT_CHECKSUMS);
	static int rooms[9], dead[9], g[8], size[8]; /* g: the group of each player; every one is at most one more than the highest before it */
	int wrong = 0, unlike = 0;
	char b[300];
	for (int slots = 0; slots < 256; slots++) {
		int at[8], n = 0;
		for (int i = 0; i < 8; i++)
			if (slots >> i & 1)
				at[n++] = i;
		if (n < 3)
			continue;
		zero(oft[0].players, sizeof oft[0].players);
		*(unsigned *)(oft[0].players + 0x10) = OFT_SEED;
		*(int *)(oft[0].ns + 4) = n;
		for (int i = 0; i < n; i++) {
			*(unsigned char **)(oft[0].players + at[i] * PLAYER_STRIDE + PLAYER_PEER_OFF) = oft_peer[at[i]];
			((void **)(oft[0].ns + 8))[i] = oft_peer[at[i]];
		}
		zero(g, sizeof g);
		for (;;) {
			zero(cs, 32), zero(size, sizeof size);
			for (int i = 0; i < n; i++)
				cs[at[i]] = 0x1000u + g[i];
			int plain = oft_plain(cs, slots, n), big = 0, want = -1;
			rooms[n]++;
			if (plain >= 0) {
				wrong += oft_vote(0, plain) != plain;
			} else {
				dead[n]++;
				for (int i = 0; i < n; i++)
					if (++size[g[i]] > big)
						big = size[g[i]];
				for (int i = n - 1; i >= 0; i--)
					if (size[g[i]] == big)
						want = at[i];
				struct of_table t;
				for (int turn = 0; turn < n; turn++) { /* each PC has itself first in its list */
					void **list = (void **)(oft[0].ns + 8), *first = list[turn];
					list[turn] = list[0], list[0] = first;
					exe_base = oft[0].img;
					unlike += !of_look(oft[0].ns, &t) || t.peer[of_vote(&t)] || of_choose(&t) != want;
				}
			}
			int i = n - 1; /* the next way */
			for (; i > 0; i--) {
				int high = 0;
				for (int j = 0; j < i; j++)
					high = g[j] > high ? g[j] : high;
				if (g[i] <= high)
					break;
			}
			if (!i)
				break;
			g[i]++;
			zero(g + i + 1, (unsigned)(n - 1 - i) * sizeof *g);
		}
	}
	wsprintfA(b, "recovery, all rooms of 3 to 8 players (%d %d %d %d %d %d): IRoN takes the player the plain game takes", rooms[3], rooms[4],
	          rooms[5], rooms[6], rooms[7], rooms[8]);
	check(!wrong && rooms[3] == 280 && rooms[8] == 4140, b);
	wsprintfA(b, "recovery, the rooms among them in which the plain game crashes (%d %d %d %d %d %d): the first of the biggest group, on every PC",
	          dead[3], dead[4], dead[5], dead[6], dead[7], dead[8]);
	check(!unlike && dead[3] > 0 && !dead[8], b);
}
static int oft_same(const unsigned char *a, const unsigned char *b, int n)
{
	for (int i = 0; i < n; i++)
		if (a[i] != b[i])
			return 0;
	return 1;
}

static void test_oosfix(void)
{
	unsigned char *save_base = exe_base;
	int save_ok = exe_ok;
	void *save22 = orig_vt[22], *save23 = orig_vt[23], *save36 = orig_vt[36];
	char b[200];
	exe_ok = 1;
	orig_vt[22] = (void *)oft_broadcast, orig_vt[23] = (void *)oft_pop, orig_vt[36] = (void *)oft_find;
	for (int i = 0; i < 8; i++) {
		zero(oft_peer[i], sizeof oft_peer[i]);
		*(int *)(oft_peer[i] + PEER_DESYNC) = -1;
	}
	static const int gap[3] = {0, 2, 3}, full[3] = {0, 1, 2};
	int v[3];

	/* 1. a room with a gap (slots 1, 3, 4): the game's vote names the empty slot 2, that is nobody. All PCs take the same player. */
	if (!oft_room(gap, 3)) {
		check(0, "recovery: fake game images");
		exe_base = save_base, exe_ok = save_ok, orig_vt[22] = save22, orig_vt[23] = save23, orig_vt[36] = save36;
		return;
	}
	for (int k = 0; k < 3; k++)
		oft_sums(k, 0x1111, 0, 0x1111, 0x2222);
	for (int k = 0; k < 3; k++)
		v[k] = oft_vote(k, -1);
	wsprintfA(b, "recovery, a gap in the slots: every PC takes the match from the same player (slots %d %d %d)", v[0], v[1], v[2]);
	check(v[0] == 0 && v[1] == 0 && v[2] == 0, b);

	/* 2. the first player is the one that differs: the majority's */
	for (int k = 0; k < 3; k++)
		oft_sums(k, 0x2222, 0, 0x1111, 0x1111);
	for (int k = 0; k < 3; k++)
		v[k] = oft_vote(k, -1);
	wsprintfA(b, "recovery, a gap, slot 1 out of step: from the first of the majority (slots %d %d %d)", v[0], v[1], v[2]);
	check(v[0] == 2 && v[1] == 2 && v[2] == 2, b);

	/* 3. three different matches: the lowest slot, everywhere */
	for (int k = 0; k < 3; k++)
		oft_sums(k, 0x2222, 0, 0x1111, 0x3333);
	for (int k = 0; k < 3; k++)
		v[k] = oft_vote(k, -1);
	wsprintfA(b, "recovery, a gap, no majority: the lowest slot, everywhere (slots %d %d %d)", v[0], v[1], v[2]);
	check(v[0] == 0 && v[1] == 0 && v[2] == 0, b);

	/* 4. a PC that stopped waiting early has not read the last packages of the turn: they lie in its store by now */
	for (int k = 0; k < 3; k++)
		oft_sums(k, 0x2222, 0, 0x1111, 0x1111);
	oft_sums(1, 0x2222, 0, 0, 0);
	oft_unread(1, 2, 100, 0x1111, 13), oft_unread(1, 3, 100, 0x1111, 0);
	for (int k = 0; k < 3; k++)
		v[k] = oft_vote(k, -1);
	wsprintfA(b, "recovery, a gap, one PC cut short: it reads the checksums it lacks and takes the same player (slots %d %d %d)", v[0], v[1], v[2]);
	check(v[0] == 2 && v[1] == 2 && v[2] == 2, b);

	/* 5. ... a package of another turn does not count */
	oft_room(gap, 3);
	oft_sums(1, 0x2222, 0, 0, 0);
	oft_unread(1, 2, 101, 0x1111, 13), oft_unread(1, 3, 99, 0x1111, 0);
	v[1] = oft_vote(1, -1);
	check(v[1] == 0, "recovery: only the packages of the turn that went out of sync are read");

	/* 6. no gap, the vote names somebody who is there: as the game says (PCs without IRoN do that too) */
	oft_room(full, 3);
	for (int k = 0; k < 3; k++)
		oft_sums(k, 0x2222, 0x1111, 0x1111, 0);
	for (int k = 0; k < 3; k++)
		v[k] = oft_vote(k, 1);
	check(v[0] == 1 && v[1] == 1 && v[2] == 1, "recovery, no gap: the game's own choice stands");

	/* 7. no gap, this PC cut short: its own vote names slot 3 (two empty checksums there agree with the empty places); the others' vote: slot 2 */
	oft_sums(0, 0x2222, 0x1111, 0, 0);
	oft_unread(0, 2, 100, 0x1111, 40);
	v[0] = oft_vote(0, 2);
	wsprintfA(b, "recovery, no gap, this PC cut short: it votes as the others do (slot %d)", v[0]);
	check(v[0] == 1, b);

	/* 8. tables that cannot be read: the game's choice, or at least no crash */
	*(unsigned char **)(oft[0].img + RVA_PLAYERS_PTR) = 0;
	v[0] = oft_vote(0, 2), v[1] = oft_vote(0, -1);
	check(v[0] == 2 && v[1] == 0, "recovery: without the game's tables its own choice stands, and nobody is not passed on");

	/* 9. slot 4 has been dropped: his place in the game's table is empty, but the network DLL of two PCs still has him in its list. Slot 1 is out
	 * of step. Four empty places and his agree on checksum 0, so the vote of those two finds him; the third PC's finds slot 2. */
	static const int four[4] = {0, 1, 2, 3};
	oft_room(four, 4);
	for (int k = 0; k < 3; k++) {
		*(void **)(oft[k].players + 3 * PLAYER_STRIDE + PLAYER_PEER_OFF) = 0;
		oft_sums(k, 0x2222, 0x1111, 0x1111, 0);
	}
	*(int *)(oft[2].ns + 4) = 3, ((void **)(oft[2].ns + 8))[3] = 0;
	v[0] = oft_vote(0, 3), v[1] = oft_vote(1, 3), v[2] = oft_vote(2, 1);
	wsprintfA(b, "recovery after a drop: nobody takes the match from the player who was dropped (slots %d %d %d)", v[0], v[1], v[2]);
	check(v[0] == 1 && v[1] == 1 && v[2] == 1, b);

	/* 10. every room there is */
	oft_room(full, 3);
	oft_patterns();

	/* ---- packages after a drop: slots 0, 1, 2 play, the player of slot 3 is dropped; PC 0 has his packages 1 to 9 */
	static unsigned char m[600], buf[2100], sync[5] = {0x0a, 5, 0, 0, 0};
	int n, ok = 1;
	oft_room(four, 4);
	oft_unrun = 8; /* 8 and 9 lie unread */
	for (int s = 1; s <= 9; s++) {
		oft_in_len = oft_package(oft_in, s, 3, 0x7000 + s, s % 3 ? 0 : 30, 1);
		oft_get(0, 3, buf);
		ok &= oft_same(buf, oft_in, oft_in_len);
	}
	check(ok, "drop: a package from the player himself is passed on to the game untouched");
	oft_need_slot[0] = 3, *(int *)(oft[0].img + OFT_NEED) = 1;
	oft_nout = 0;
	w_broadcast(oft[0].ns, (int)(UINT_PTR)sync, 5, 1);
	int last = 0, right = 1;
	for (int i = 0; i + 1 < oft_nout; i++) {
		int s = *(int *)(oft_out[i].d + 1);
		n = oft_package(m, s, 3, 0x7000 + s, s % 3 ? 0 : 30, 1);
		right &= (oft_out[i].d[0] & 0xbf) == 7 && oft_out[i].len == n && oft_same(oft_out[i].d + 1, m + 1, n - 1) && (!i || s == last + 1);
		last = s;
	}
	wsprintfA(b, "drop: his packages go out as he sent them, in order, before this PC's sync message (%d messages, the last package %d)", oft_nout, last);
	check(oft_nout >= 6 && right && last == 9 && oft_out[oft_nout - 1].len == 5 && oft_out[oft_nout - 1].d[0] == 0x0a, b);
	oft_nout = 0;
	w_broadcast(oft[0].ns, (int)(UINT_PTR)sync, 5, 1);
	check(oft_nout == 1, "drop: once, not again at the second sync message");
	*(int *)(oft[0].img + OFT_NEED) = 0, oft_nout = 0;
	w_broadcast(oft[0].ns, (int)(UINT_PTR)sync, 5, 1);
	check(oft_nout == 1, "drop: any other sync message goes out alone");

	/* the game sends his last packages again itself: 7 has run (its size is 0 by now), 9 has not (it is coded a second time: plain) */
	oft_nout = 0;
	oft_package(m, 7, 3, 0x7007, 0, 1), *(short *)(m + 6) = 0;
	w_broadcast(oft[0].ns, (int)(UINT_PTR)m, 8, 1);
	n = oft_package(m, 9, 3, 0x7009, 30, 0);
	w_broadcast(oft[0].ns, (int)(UINT_PTR)m, n, 1);
	right = oft_nout == 2;
	for (int i = 0; i < 2; i++) {
		int s = i ? 9 : 7;
		n = oft_package(m, s, 3, 0x7000 + s, s % 3 ? 0 : 30, 1);
		right &= oft_out[i].len == n && oft_same(oft_out[i].d + 1, m + 1, n - 1) && oft_out[i].d[0] == 0x47; /* (a plain 7 would push one of this PC's own out of CrossplayProxy's last three) */
	}
	check(right, "drop: the game's own way of sending them again sends his bytes, too, and leaves CrossplayProxy's last three alone");
	/* ... but this PC's own packages, and one that was not kept, go out as they are */
	oft_nout = 0;
	n = oft_package(m, 9, 0, 0x5009, 30, 1);
	w_broadcast(oft[0].ns, (int)(UINT_PTR)m, n, 1);
	right = oft_nout == 1 && oft_out[0].len == n && oft_same(oft_out[0].d, m, n);
	n = oft_package(m, 60, 3, 0x7060, 30, 1);
	w_broadcast(oft[0].ns, (int)(UINT_PTR)m, n, 1);
	right &= oft_nout == 2 && oft_out[1].len == n && oft_same(oft_out[1].d, m, n);
	check(right, "drop: this PC's own packages, and those it has not kept, go out as they are");

	/* what was kept is not what this match's game has: number 9 has other orders (an earlier match), 8 belongs to another slot, 7 is gone */
	oft_package(m, 9, 3, 0x9999, 30, 1);
	oft_store(0, m);
	oft_package(m, 8, 3, 0x7008, 0, 1);
	*(int *)(oft_store(0, m) + 4) = 2;
	oft_package(m, 7, 3, 0x7007, 0, 1);
	*(int *)oft_store(0, m) = 0;
	*(int *)(oft[0].img + OFT_NEED) = 1, oft_nout = 0;
	w_broadcast(oft[0].ns, (int)(UINT_PTR)sync, 5, 1);
	int low = 99, high = 0;
	for (int i = 0; i + 1 < oft_nout; i++) {
		int s = *(int *)(oft_out[i].d + 1);
		low = s < low ? s : low, high = s > high ? s : high;
	}
	wsprintfA(b, "drop: a kept package that is not the one in the game's store stays here (%d messages, packages %d to %d)", oft_nout, low, high);
	check(oft_nout == 7 && low == 1 && high == 6, b);
	*(int *)(oft[0].img + OFT_NEED) = 0;
	w_broadcast(oft[0].ns, (int)(UINT_PTR)sync, 5, 1);

	/* PC 2 lacks package 9; the only copy comes from a PC without IRoN, coded twice, which is the same as not at all */
	*((int *)(oft[2].img + OFT_TAKEN) + 3) = 8;
	oft_in_len = oft_package(oft_in, 9, 3, 0x7009, 30, 0);
	oft_get(2, 1, buf);
	n = oft_package(m, 9, 3, 0x7009, 30, 1);
	check(oft_same(buf, m, n), "drop: a copy that was coded twice is put right before the game reads it");
	/* ... and one that is right stays as it is; so does one this PC has already */
	*((int *)(oft[2].img + OFT_TAKEN) + 3) = 8;
	oft_in_len = oft_package(oft_in, 9, 3, 0x7009, 30, 1);
	oft_get(2, 1, buf);
	check(oft_same(buf, oft_in, oft_in_len), "drop: a right copy from another player stays as it is");
	/* the player's own package is never touched, whatever it holds */
	*((int *)(oft[2].img + OFT_TAKEN) + 3) = 8;
	oft_in_len = oft_package(oft_in, 9, 3, 0x7009, 30, 0);
	oft_get(2, 3, buf);
	check(oft_same(buf, oft_in, oft_in_len), "drop: what the player himself sends is never changed");

	exe_base = save_base, exe_ok = save_ok;
	orig_vt[22] = save22, orig_vt[23] = save23, orig_vt[36] = save36;
	for (int k = 0; k < 3; k++)
		if (oft[k].img)
			VirtualFree(oft[k].img, 0, MEM_RELEASE), oft[k].img = 0;
}
