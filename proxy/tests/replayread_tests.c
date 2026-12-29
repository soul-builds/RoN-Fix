/* Unit tests for replayread.c (a recording is unpacked once). Included by thunk_test.c after replayseek_tests.c. A model of
 * the game's gzip file and of its package reader (0x952D90); the same recording is read twice, once the game's own way and
 * once through replayread.c, and everything the reader can see has to be the same. */

static unsigned char ry_data[4096];
static int ry_len, ry_tail, ry_unpacked, ry_calls;
/* the game's gzip read: up to n bytes from the position; "the packed file is at its end" shows when a read starts within
 * ry_tail bytes of the end (0 = only when bytes are missing), as in a recording cut off while its last bytes wait unpacked */
static int ry_gzread(int *gz, unsigned char *to, int n)
{
	int k = 0;
	if (gz[RR_ERR] == -1 || gz[RR_ERR] == -3)
		return -1;
	if (gz[RR_OUT] >= ry_len - ry_tail)
		gz[RR_EOF] = 1;
	while (k < n && gz[RR_OUT] < ry_len)
		((volatile unsigned char *)to)[k++] = ry_data[gz[RR_OUT]++], ry_unpacked++;
	if (k < n)
		gz[RR_EOF] = 1;
	return k;
}
static int THISCALL ry_read(int **file, void *buf, int n) { ry_calls++; return file[1] ? 1000 + n : ry_gzread(file[0], buf, n); }
static int THISCALL ry_seek(int **file, int pos, int unused)
{
	int *gz = file[0];
	unsigned char b[64];
	(void)unused, ry_calls++;
	if (file[1])
		return 0;
	if (pos < 0 || gz[RR_ERR] == -1 || gz[RR_ERR] == -3)
		return -1;
	if (pos < gz[RR_OUT])
		gz[RR_OUT] = gz[RR_ERR] = gz[RR_EOF] = 0; /* from the start again */
	while (gz[RR_OUT] < pos) {
		int k = pos - gz[RR_OUT];
		if (ry_gzread(gz, b, k > 64 ? 64 : k) < 1)
			return -1;
	}
	return gz[RR_OUT];
}
static int THISCALL ry_tell(int **file) { ry_calls++; return file[1] ? 5 : file[0][RR_OUT]; }
static void ry_open(int *gz)
{
	for (int i = 0; i < 26; i++)
		((volatile int *)gz)[i] = 0;
	*(char *)(gz + RR_MODE) = 'r';
}
/* the thunk as the game calls it: ecx, edx, one argument the caller takes off; 0 in *off = the stack is where it was */
static int ry_head(int *gz, void *buf, int n, int *off)
{
	int r, d;
	__asm__ volatile(
		"movl %%esp, %%esi\n\t"
		"pushl %[n]\n\t"
		"call *%[f]\n\t"
		"addl $4, %%esp\n\t"
		"subl %%esp, %%esi\n\t"
		: "=a"(r), "=&S"(d), "+c"(gz), "+d"(buf)
		: [n] "r"(n), [f] "r"(rr_head_thunk)
		: "memory", "cc");
	*off = d;
	return r;
}
/* the game's reader: -1 = the end, 0 = nothing (not due, or another player's), 1 = a package in out[] */
static int ry_package(int **file, unsigned char *out, int frame, int player, int ours, int *off)
{
	int at = 0, o = 0;
	short size = 0;
	if (file[0][RR_EOF])
		return -1;
	if (!(ours ? ry_head(file[0], &at, 4, &o) : ry_read(file, &at, 4)))
		return 0;
	*off |= o;
#define RY(b, n) (ours ? rr_read(file, b, n) : ry_read(file, b, n))
	if (at > frame) {
		ours ? rr_seek(file, rr_tell(file) - 4, 0) : ry_seek(file, ry_tell(file) - 4, 0);
		return 0;
	}
	if (!RY(out + 4, 4))
		return 0;
	if (player >= 0 && *(int *)(out + 4) != player) {
		ours ? rr_seek(file, rr_tell(file) - 8, 0) : ry_seek(file, ry_tell(file) - 8, 0);
		return 0;
	}
	if (!RY(out + 8, 4) || !RY(out, 4) || !RY(&size, 2) || (size && !RY(out + 14, size)))
		return 0;
	*(short *)(out + 12) = size;
	return 1;
#undef RY
}
/* one recording read to its end both ways; 1 = the same all the way. *a, *b = bytes unpacked for the packages, the game's way and ours */
static int ry_both(int packages, int step, int players, int cut, int tail, int *a, int *b)
{
	int ga[26], gb[26], *fa[2] = {ga, 0}, *fb[2] = {gb, 0}, same = 1, off = 0, got = 0;
	unsigned char oa[64], ob[64], head[200];
	unsigned seed = 7;
	ry_len = 300; /* what a recording starts with */
	for (int i = 0; i < packages; i++) {
		volatile unsigned char *p = ry_data + ry_len;
		int size = (int)((seed = seed * 1103515245u + 12345u) >> 16) % 23;
		*(volatile int *)p = 1 + i / players * step, *(volatile int *)(p + 4) = i % players, *(volatile int *)(p + 8) = 1, *(volatile int *)(p + 12) = i * 7;
		*(volatile short *)(p + 16) = (short)size;
		for (int j = 0; j < size; j++)
			p[18 + j] = (unsigned char)(i + j * 3);
		ry_len += 18 + size;
	}
	ry_len -= cut, ry_tail = tail;
	ry_open(ga), ry_open(gb);
	rr_read_orig = ry_read, rr_seek_orig = ry_seek, rr_tell_orig = ry_tell;
	ry_read(fa, head, 200), ry_read(fa, head, 100), ry_read(fb, head, 200), ry_read(fb, head, 100);
	*a = *b = 0;
	for (int frame = 0, ra = 0; frame < packages * step + 40 && ra >= 0; frame++)
		for (int turn = 0; turn < players + 2; turn++) { /* any player's, then a certain one's: as the game asks */
			int player = turn == players + 1 ? frame % players : -1, rb;
			for (int i = 0; i < 64; i++)
				((volatile unsigned char *)oa)[i] = ((volatile unsigned char *)ob)[i] = 0;
			ry_unpacked = 0, ra = ry_package(fa, oa, frame, player, 0, &off), *a += ry_unpacked;
			ry_unpacked = 0, rb = ry_package(fb, ob, frame, player, 1, &off), *b += ry_unpacked;
			same = same && ra == rb && !off && ry_tell(fa) == rr_tell(fb) && ga[RR_EOF] == gb[RR_EOF] && ga[RR_ERR] == gb[RR_ERR];
			for (int i = 0; i < 64; i++)
				same = same && oa[i] == ob[i];
			got += ra == 1;
			if (ra <= 0 && turn < players)
				turn = players; /* nothing more now: on to the last question */
		}
	return same && got >= packages - (cut || tail ? 2 : 0);
}
static __attribute__((noinline)) void test_replayread(void)
{
	void *r = (void *)rr_read_orig, *s = (void *)rr_seek_orig, *t = (void *)rr_tell_orig;
	int a, b, a2, b2, ok, off = 0;
	ok = ry_both(60, 9, 1, 0, 0, &a, &b); /* alone: a package only where the player did something */
	check(ok && b == ry_len - 300 && a > 20 * b, "replay reading: one player's recording: the same packages, positions and end, every byte unpacked once");
	ok = ry_both(90, 3, 5, 0, 0, &a2, &b2);
	check(ok && b2 == ry_len - 300 && a2 > b2, "replay reading: five players, any player's package or a certain one's: the same");
	ok = 1;
	for (int cut = 0; cut < 40; cut++)
		for (int tail = 0; tail < 9; tail++)
			ok = ok && ry_both(20, 4, 1 + cut % 3, cut, tail, &a, &b);
	check(ok, "replay reading: recordings cut off anywhere end where they did before");

	/* a step back that is too far, one forward, the bytes over the seam */
	int gz[26], *file[2] = {gz, 0};
	unsigned char c[32];
	ry_both(60, 9, 1, 0, 0, &a, &b);
	ry_open(gz), rr_read(file, c, 20);
	ok = rr_seek(file, 14, 0) == 14 && rr_tell(file) == 14 && gz[RR_OUT] == 20 && rr_read(file, c, 10) == 10 && rr_tell(file) == 24;
	for (int i = 0; i < 10; i++)
		ok = ok && c[i] == ry_data[14 + i];
	ok = ok && rr_seek(file, 3, 0) == 3 && gz[RR_OUT] == 3 && rr_read(file, c, 4) == 4 && c[0] == ry_data[3] && rr_seek(file, 5, 0) == 5 && gz[RR_OUT] == 7;
	ok = ok && rr_seek(file, 310, 0) == 310 && gz[RR_OUT] == 310 && rr_read(file, c, 1) == 1 && c[0] == ry_data[310] && rr_seek(file, -1, 0) == -1 && rr_tell(file) == 311;
	check(ok, "replay reading: too far back, forward, and across the last byte read: as the game's own");

	/* a new file in the old one's place in memory, and one the game went on in without us */
	rr_read(file, c, 8), rr_seek(file, rr_tell(file) - 4, 0);
	ry_open(gz);
	ok = rr_tell(file) == 0 && rr_read(file, c, 4) == 4 && c[0] == ry_data[0] && gz[RR_OUT] == 4;
	rr_seek(file, 0, 0), ry_read(file, c, 6);
	ok = ok && rr_tell(file) == 10 && rr_read(file, c, 1) == 1 && c[0] == ry_data[10];
	/* not packed, being written, broken, an ordinary file, none: the game's own way */
	ry_calls = 0;
	gz[RR_PLAIN] = 1, rr_seek(file, 8, 0), rr_read(file, c, 2), rr_tell(file), gz[RR_PLAIN] = 0;
	*(char *)(gz + RR_MODE) = 'w', rr_seek(file, 8, 0), *(char *)(gz + RR_MODE) = 'r';
	gz[RR_ERR] = -3, ok = ok && rr_read(file, c, 2) == -1 && rr_seek(file, 8, 0) == -1, gz[RR_ERR] = 0;
	file[1] = gz, ok = ok && rr_read(file, c, 2) == 1002 && rr_tell(file) == 5 && rr_seek(file, 1, 0) == 0;
	ok = ok && ry_calls == 9 && ry_head(gz, c, 0, &off) == 0 && !off;
	check(ok, "replay reading: another file, an unpacked, broken or ordinary one, and one being written: the game's own way");

	/* another exe: nothing is changed */
	unsigned char *save = exe_base;
	exe_base = VirtualAlloc(NULL, 0xB00000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	ok = exe_base && !rr_code();
	if (exe_base)
		VirtualFree(exe_base, 0, MEM_RELEASE);
	exe_base = save;
	check(ok, "replay reading: unknown code: off");
	rr_read_orig = r, rr_seek_orig = s, rr_tell_orig = t, rr.gz = 0;
}
