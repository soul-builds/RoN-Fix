/* ------------------------------------------------------------------ a recording is unpacked once: [replay] FastRead
 * Included by netproxy.c after replayseek.c. User, 2026-12-24: something that calculates the replay itself much faster.
 * How it was found and measured: reverse/replay-seek.md, sections 13 and 14.
 *
 * A recording is a gzip file. For every frame the game reads the time of the next command package (4 bytes, or 8 with its
 * player) and, when that one is not due yet, puts the file's position back by as much (0x952D90). Its gzip code cannot step
 * back: it starts again at the beginning of the file and unpacks everything up to that place, a megabyte and more. In a
 * match against computer players that happens in every frame, 15 ms each time: a jump of 8 minutes took 112 s, and 1.6 s
 * without it.
 *
 * Here the last 8 bytes read are kept. A step back within them only notes how far; the next reads get those bytes again,
 * then the file goes on. The game gets the same bytes, positions and end of file as before; every other step goes the
 * game's own way, and so does every other file (only the calls inside 0x952D90 come here). Nothing is written. */

#define RR_KEEP 8
/* the game's gzip stream (zlib 1.1's gz_stream), as ints */
#define RR_OUT 5    /* the position in the unpacked file */
#define RR_ERR 14   /* 1 = the end was unpacked, -1 / -3 = broken: every step fails then */
#define RR_EOF 15   /* the packed file is read to its end: the game stops the playback when it sees this */
#define RR_PLAIN 22 /* not packed at all: the game steps back in it by itself */
#define RR_MODE 23  /* a byte: 'r' */

static int rr_ready;
static struct {
	int *gz;  /* the stream the rest is about */
	int real; /* its own position when we last left it; the game's is `back` bytes before it */
	int back;
	int kept; /* how many of last[] are known: always its end */
	int eof;  /* the stream's RR_EOF, taken away while the game stands before bytes that were read already */
	unsigned char last[RR_KEEP];
} rr;
/* the game's file object: [0] the gzip stream, [1] an ordinary file in place of it */
static int(THISCALL *rr_read_orig)(int **file, void *buf, int n);    /* 0xA3A650 */
static int(THISCALL *rr_seek_orig)(int **file, int pos, int unused); /* 0xA3A560 */
static int(THISCALL *rr_tell_orig)(int **file);                      /* 0xA3A5A0 */
static void *rr_head_orig;                                           /* 0x509140 */

/* the stream, when it is ours to handle; what was kept belongs to it and to its position */
static int *rr_stream(int **file)
{
	int *gz = file[1] ? 0 : file[0];
	if (!gz || *(char *)(gz + RR_MODE) != 'r' || gz[RR_PLAIN] || gz[RR_ERR] == -1 || gz[RR_ERR] == -3)
		return 0;
	if (rr.gz != gz || rr.real != gz[RR_OUT])
		rr.gz = gz, rr.real = gz[RR_OUT], rr.back = rr.kept = rr.eof = 0;
	return gz;
}
static void rr_eof_again(int *gz)
{
	if (rr.eof)
		gz[RR_EOF] = 1, rr.eof = 0;
}
static int THISCALL rr_read(int **file, void *buf, int n)
{
	int *gz = rr_stream(file), k = 0, r;
	volatile unsigned char *to = buf, *last = rr.last;
	if (!gz || n <= 0)
		return rr_read_orig(file, buf, n);
	for (; k < n && rr.back; k++)
		to[k] = last[RR_KEEP - rr.back--];
	if (!rr.back)
		rr_eof_again(gz);
	if (k == n)
		return n;
	r = rr_read_orig(file, (unsigned char *)buf + k, n - k);
	rr.real = gz[RR_OUT];
	if (r <= 0)
		return k ? k : r;
	for (int i = r > RR_KEEP ? r - RR_KEEP : 0; i < r; i++) {
		for (int j = 1; j < RR_KEEP; j++)
			last[j - 1] = last[j];
		last[RR_KEEP - 1] = to[k + i];
	}
	rr.kept = rr.kept + r > RR_KEEP ? RR_KEEP : rr.kept + r;
	return k + r;
}
static int THISCALL rr_seek(int **file, int pos, int unused)
{
	int *gz = rr_stream(file), r;
	if (!gz)
		return rr_seek_orig(file, pos, unused);
	int back = gz[RR_OUT] - pos;
	if (pos >= 0 && back >= 0 && back <= rr.kept) {
		rr.back = back;
		if (!back)
			rr_eof_again(gz);
		else if (gz[RR_EOF])
			gz[RR_EOF] = 0, rr.eof = 1;
		return pos;
	}
	rr_eof_again(gz);
	rr.back = rr.kept = 0;
	r = rr_seek_orig(file, pos, unused);
	rr.real = gz[RR_OUT];
	return r;
}
static int THISCALL rr_tell(int **file)
{
	int *gz = rr_stream(file);
	return gz ? gz[RR_OUT] - rr.back : rr_tell_orig(file);
}
/* The first 4 bytes are read by the gzip function itself (call at 0x952E08): the stream in ecx, the buffer in edx, the
 * length on the stack, taken off by the caller. */
int __cdecl rr_head(int *gz, void *buf, int n) __asm__("rr_head");
int __cdecl rr_head(int *gz, void *buf, int n)
{
	int *file[2] = {gz, 0};
	return rr_read(file, buf, n);
}
__attribute__((naked)) static void rr_head_thunk(void)
{
	__asm__ volatile(
		"pushl 4(%esp)\n\t"
		"pushl %edx\n\t"
		"pushl %ecx\n\t"
		"call rr_head\n\t"
		"addl $12, %esp\n\t"
		"ret\n\t");
}

/* every call of 0x952D90 that touches the file, in the order they are changed: the steps back last, so that a step back is
 * never noted while a read does not know of it */
static const struct { unsigned call, fn; } rr_calls[] = {
	{ 0x552E08, 0x109140 }, { 0x552E4C, 0x63A650 }, { 0x552E92, 0x63A650 }, { 0x552EA7, 0x63A650 }, { 0x552EBF, 0x63A650 },
	{ 0x552EE3, 0x63A650 }, { 0x552E25, 0x63A5A0 }, { 0x552E6C, 0x63A5A0 }, { 0x552E33, 0x63A560 }, { 0x552E7A, 0x63A560 },
};
#define RR_CALLS ((int)(sizeof rr_calls / sizeof *rr_calls))
static int rr_code(void)
{
	static const struct { unsigned va; const char *hex; } b[] = {
		{ 0x952D90, "558bec515356578b7d0cc745fc00000000" }, /* the reader: its file object at +0x40, ... */
		{ 0x952DB1, "8b41448d7140" },
		{ 0x952DC7, "8b0685c00f843601000080785c72750b8b403c85c00f8525010000" }, /* ... mode +0x5C, end +0x3C */
		{ 0x952DFD, "8b0e85c974356a048d55fce8" }, { 0x952E0D, "83c40485c074" },
		{ 0x952E22, "83ec08e8" }, { 0x952E2A, "83c40483e8048bce50e8" }, { 0x952E67, "83ec088bcee8" }, { 0x952E71, "83c40483e8088bce50e8" },
		{ 0xA3A5A0, "518b410485c0740c50ff15" }, { 0xA3A560, "558bec8b410485c074136a00" }, { 0xA3A650, "558bec8b410485c0741650ff" },
		{ 0x509140, "558bec83ec085356578bf18955f88bfa897dfc85f60f84da010000807e5c720f" }, /* the gzip read: +0x5C, +0x38 */
		{ 0x509165, "8b463883f8fd" }, { 0x5091A0, "837e5800" }, { 0x5091B0, "837e3c00" },
		{ 0x509554, "037714" }, { 0x50955F, "837f5800" }, /* the gzip seek: the position +0x14, not packed +0x58 */
	};
	for (unsigned i = 0; i < sizeof b / sizeof *b; i++)
		if (!readable(rs_at(b[i].va), 40) || !bytes_are(rs_at(b[i].va), b[i].hex))
			return 0;
	for (int i = 0; i < RR_CALLS; i++) {
		unsigned char *p = exe_base + rr_calls[i].call;
		if (p[0] != 0xE8 || p + 5 + *(int *)(p + 1) != exe_base + rr_calls[i].fn)
			return 0;
	}
	return 1;
}
static void rr_init(const char *ini)
{
	if (GetPrivateProfileIntA("replay", "FastRead", 1, ini) != 1) {
		logline("REPLAY reading: the game's own ([replay] FastRead=0)");
		return;
	}
	if (!rr_code()) {
		logline("REPLAY reading: the game's own (its code is not what was expected)");
		return;
	}
	for (int i = 0; i < RR_CALLS; i++) {
		unsigned fn = rr_calls[i].fn;
		void *ours = fn == 0x109140 ? (void *)rr_head_thunk : fn == 0x63A650 ? (void *)rr_read : fn == 0x63A5A0 ? (void *)rr_tell : (void *)rr_seek;
		void **orig = fn == 0x109140 ? &rr_head_orig : fn == 0x63A650 ? (void **)&rr_read_orig : fn == 0x63A5A0 ? (void **)&rr_tell_orig : (void **)&rr_seek_orig;
		if (!patch_call(rr_calls[i].call, fn, ours, orig)) {
			logline("REPLAY reading: call %d could not be changed", i);
			return;
		}
	}
	rr_ready = 1;
	logline("REPLAY reading: a recording is unpacked once, not again for every frame ([replay] FastRead)");
}
