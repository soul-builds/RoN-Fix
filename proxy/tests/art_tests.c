/* The enhanced graphics' files (artpack.c): fetched only as the signed list says, in as many goes as it takes. Included by update_tests.c. */
#define AT_BYTES 200000u
#define AT_PIECE 65536u
static unsigned char at_file[AT_BYTES], at_pack[AT_BYTES + 70000];
static DWORD at_squeeze(void);
static DWORD at_make(int version, unsigned salt) /* a file and its pack; -> the pack's length, 0 = no LZMS here */
{
	unsigned x = salt * 7919u + 1;
	for (DWORD i = 0; i < AT_BYTES; i++)
		x = x * 1103515245u + 12345u, at_file[i] = (unsigned char)(i & 64 ? x >> 16 : i >> 8);
	((DWORD *)at_file)[1] = (DWORD)version;
	return at_squeeze();
}
static DWORD at_folder(int version, const char *a, const char *b) /* a folder's one file: a has 100 bytes, b the rest */
{
	DWORD *h = (DWORD *)at_file;
	struct art_small *f = (struct art_small *)(at_file + 16);
	at_make(version, 9);
	h[0] = ART_FOLDER, h[2] = 2, h[3] = AT_BYTES;
	zero(f, 2 * sizeof *f);
	lstrcpynA(f[0].name, a, 96), f[0].at = 16 + 2 * sizeof *f, f[0].size = 100;
	lstrcpynA(f[1].name, b, 96), f[1].at = f[0].at + 100, f[1].size = AT_BYTES - f[1].at;
	return at_squeeze();
}
static DWORD at_squeeze(void)
{
	typedef BOOL(WINAPI * create_fn)(DWORD, void *, void **);
	typedef BOOL(WINAPI * compress_fn)(void *, const void *, SIZE_T, void *, SIZE_T, SIZE_T *);
	HMODULE m = LoadLibraryW(L"cabinet.dll");
	create_fn create = m ? (create_fn)(void *)GetProcAddress(m, "CreateCompressor") : 0;
	compress_fn compress = m ? (compress_fn)(void *)GetProcAddress(m, "Compress") : 0;
	void *c = 0;
	struct art_head *h = (struct art_head *)at_pack;
	DWORD *len = (DWORD *)(h + 1), at;
	if (!create || !compress || !create(5, NULL, &c))
		return 0;
	copy(h->magic, "IRPK", 4);
	h->version = 1, h->piece = AT_PIECE, h->bytes = AT_BYTES, h->pieces = (AT_BYTES + AT_PIECE - 1) / AT_PIECE;
	sha_buf(at_file, AT_BYTES, h->sha);
	at = sizeof *h + 4 * h->pieces;
	for (DWORD i = 0; i < h->pieces; i++) {
		SIZE_T n = 0;
		if (!compress(c, at_file + i * AT_PIECE, i + 1 < h->pieces ? AT_PIECE : AT_BYTES - i * AT_PIECE, at_pack + at, sizeof at_pack - at, &n))
			return 0;
		len[i] = (DWORD)n, at += (DWORD)n;
	}
	return at;
}
#define AT_CHECK(ok, ...) (wsprintfA(at_say, __VA_ARGS__), check(ok, at_say))
static char at_say[400];
static void at_list(const char *lines, int good)
{
	unsigned char sig[64];
	WCHAR p[MAX_PATH];
	sign((char *)lines, (DWORD)lstrlenA(lines), sig);
	if (!good)
		sig[9] ^= 1;
	wjoin(p, MAX_PATH, serve, L"\\art-list\\art.txt", 0), write_served(p, lines, (DWORD)lstrlenA(lines));
	wjoin(p, MAX_PATH, serve, L"\\art-list\\art.txt.sig", 0), write_served(p, sig, 64);
}
static int at_same(const WCHAR *rel) /* that file is byte for byte the one packed last */
{
	static unsigned char b[AT_BYTES + 16];
	WCHAR p[MAX_PATH];
	wjoin(p, MAX_PATH, gdir, rel, 0);
	return read_file(p, (char *)b, sizeof b) == AT_BYTES && tp_same(b, at_file, AT_BYTES);
}
static int at_there(const WCHAR *rel)
{
	WCHAR p[MAX_PATH];
	wjoin(p, MAX_PATH, gdir, rel, 0);
	return there(p);
}
static int at_go(struct ronfix_art *t, int land, int build)
{
	zero(t, sizeof *t);
	t->size = sizeof *t, t->want[0] = land, t->want[1] = build;
	return art_update(t);
}
static int at_part(const WCHAR *rel, DWORD from, DWORD size) /* that file is this piece of the one packed last */
{
	static unsigned char b[AT_BYTES + 16];
	WCHAR p[MAX_PATH];
	wjoin(p, MAX_PATH, gdir, rel, 0);
	return read_file(p, (char *)b, sizeof b) == size && tp_same(b, at_file + from, size);
}
static int at_go_one(struct ronfix_art *t, int which, int version, DWORD n) /* the pack made last, in a list of its own */
{
	static char list[300], sha[65];
	WCHAR p[MAX_PATH];
	unsigned char d[32];
	sha_buf(at_pack, n, d), tz_hex(d, sha);
	wjoin(p, MAX_PATH, serve, L"\\art-1\\land.irp", 0), write_served(p, at_pack, n);
	wsprintfA(list, "art %s %d 1 %lu %s art-1/land.irp\r\n", art_name[which], version, n, sha);
	at_list(list, 1);
	zero(t, sizeof *t);
	t->size = sizeof *t, t->want[which] = version;
	return art_update(t);
}
static void test_art_update(void)
{
	static WCHAR feedw[300], p[MAX_PATH], q[MAX_PATH], part[MAX_PATH], was[MAX_PATH], dir[MAX_PATH];
	static char list[900], sha[65], bad[65], asked[600];
	unsigned char d[32];
	struct ronfix_art t;
	DWORD n;
	if (!game[0] || !serve[0] || !GetEnvironmentVariableW(L"RONFIX_TEST_FEED", feedw, 300) || (!tkey && !make_key())) {
		check(0, "graphics files: no test server or key (run via tools/run-thunk-tests.ps1)");
		return;
	}
	copy(was, gdir, sizeof gdir);
	wjoin(dir, MAX_PATH, game, L"\\art-game\\", 0), CreateDirectoryW(dir, NULL);
	copy(gdir, dir, sizeof gdir);
	wjoin(p, MAX_PATH, gdir, L"ronfix", 0), CreateDirectoryW(p, NULL);
	wjoin(ini, MAX_PATH, gdir, L"ronfix.ini", 0), WritePrivateProfileStringW(L"update", L"PacksUrl", feedw, ini);
	wjoin(p, MAX_PATH, serve, L"\\art-list", 0), CreateDirectoryW(p, NULL);
	wjoin(p, MAX_PATH, serve, L"\\art-1", 0), CreateDirectoryW(p, NULL);
	wjoin(p, MAX_PATH, serve, L"\\art-1\\land.irp", 0);

	n = at_make(7, 1);
	sha_buf(at_pack, n, d), tz_hex(d, sha), d[3] ^= 1, tz_hex(d, bad);
	write_served(p, at_pack, n);
	AT_CHECK(n > 60000, "graphics files: a pack can be made with Windows' own LZMS");

	/* 1. no list; a list for another IRoN; a list with a wrong signature: nothing fetched */
	int a1 = at_go(&t, 7, 0);
	wsprintfA(list, "# graphics\r\nart land 6 9 %lu %s art-1/land.irp\r\nsound land 7 1 %lu %s art-1/land.irp\r\nart land 7 1 %lu %s art-1/../land.irp\r\n", n, sha, n, sha, n, sha);
	at_list(list, 1);
	int a2 = at_go(&t, 7, 0);
	wsprintfA(list, "art land 7 1 %lu %s art-1/land.irp\r\nart land 8 1 %lu %s art-1/other.irp", n, sha, n, bad);
	at_list(list, 0);
	int a3 = at_go(&t, 7, 0);
	AT_CHECK(a1 == 1 && a2 == 8 && a3 == 2 && !t.got && !at_there(L"ronfix\\land.irl"), "graphics files: no list, nothing for this IRoN, a wrong signature: nothing fetched (%d %d %d)", a1, a2, a3);

	/* 2. every answer of the server breaks off after 40,000 bytes: it goes on from there each time */
	at_list(list, 1);
	wjoin(q, MAX_PATH, p, L".cut", 0), write_served(q, "40000", 5);
	int b = at_go(&t, 7, 0);
	wjoin(q, MAX_PATH, p, L".asked", 0);
	DWORD k = read_file(q, asked, sizeof asked - 1);
	asked[k == (DWORD)-1 ? 0 : k] = 0;
	AT_CHECK(b == 0 && t.got == 1 && at_same(L"ronfix\\land.irl") && starts(asked, "all") && contains(asked, "bytes=40000-") && contains(asked, "bytes=80000-") &&
	          t.done == t.all && t.all == (LONG)(n >> 10) && !at_there(L"ronfix\\land.irl.part"),
	      "graphics files: a download that breaks off again and again goes on where it stopped and is unpacked right (%d)", b);
	DeleteFileW(q);
	wjoin(q, MAX_PATH, p, L".cut", 0), DeleteFileW(q);

	/* 3. it is in: the next time nothing is fetched; one put there by hand stays as well */
	int c1 = at_go(&t, 7, 0), all = (int)t.all;
	wjoin(q, MAX_PATH, gdir, L"ronfix\\art.ini", 0), WritePrivateProfileStringW(NULL, NULL, NULL, q), DeleteFileW(q);
	int c2 = at_go(&t, 7, 0);
	AT_CHECK(c1 == 0 && c2 == 0 && !all && !t.all && !t.got, "graphics files: what is in is not fetched again, also when it was put there by hand");

	/* 4. a newer revision whose bytes are not the list's: thrown away, the old file stays. Then the right one, begun in an earlier run */
	n = at_make(7, 2);
	sha_buf(at_pack, n, d), tz_hex(d, sha), d[3] ^= 1, tz_hex(d, bad);
	write_served(p, at_pack, n);
	wjoin(q, MAX_PATH, gdir, L"ronfix\\art.ini", 0), WritePrivateProfileStringW(L"land", L"Version", L"7", q), WritePrivateProfileStringW(L"land", L"Revision", L"1", q);
	wsprintfA(list, "art land 7 1 %lu %s art-1/land.irp\r\nart land 7 2 %lu %s art-1/land.irp\r\n", n, bad, n, bad);
	at_list(list, 1);
	int d1 = at_go(&t, 7, 0), old = at_there(L"ronfix\\land.irl") && !at_same(L"ronfix\\land.irl");
	wsprintfA(list, "art land 7 2 %lu %s art-1/land.irp\r\n", n, sha);
	at_list(list, 1);
	WCHAR hexw[20], leaf[60];
	widen(sha, hexw, 17), wsprintfW(leaf, L"ronfix\\pending\\art-%s.part", hexw), wjoin(part, MAX_PATH, gdir, leaf, 0);
	write_served(part, at_pack, 30000);
	wjoin(q, MAX_PATH, gdir, L"ronfix\\pending\\art-0123456789abcdef.part", 0), write_served(q, "old", 3);
	wjoin(q, MAX_PATH, p, L".asked", 0), write_served(q, "", 0);
	int d2 = at_go(&t, 7, 0);
	k = read_file(q, asked, sizeof asked - 1), asked[k == (DWORD)-1 ? 0 : k] = 0;
	AT_CHECK(d1 == 4 && old && d2 == 0 && t.got == 1 && at_same(L"ronfix\\land.irl") && starts(asked, "bytes=30000-") && !there(part) && !at_there(L"ronfix\\pending\\art-0123456789abcdef.part"),
	      "graphics files: wrong bytes are thrown away and the old file stays; a download begun days ago goes on, older leftovers go (%d %d)", d1, d2);

	/* 5. a server that sends the whole again; and a match, or another choice */
	wjoin(q, MAX_PATH, gdir, L"ronfix\\land.irl", 0), DeleteFileW(q);
	write_served(part, "not the beginning", 17);
	wjoin(q, MAX_PATH, p, L".whole", 0), write_served(q, "", 0);
	int e1 = at_go(&t, 7, 0), whole = at_same(L"ronfix\\land.irl");
	DeleteFileW(q);
	wjoin(q, MAX_PATH, gdir, L"ronfix\\land.irl", 0), DeleteFileW(q);
	wjoin(q, MAX_PATH, p, L".asked", 0), write_served(q, "", 0);
	zero(&t, sizeof t), t.size = sizeof t, t.want[0] = 7, t.pause = t.stop = 1;
	int e2 = art_update(&t);
	k = read_file(q, asked, sizeof asked - 1);
	AT_CHECK(e1 == 0 && whole && e2 == 7 && k == 0 && !at_there(L"ronfix\\land.irl"), "graphics files: a server that begins anew is no problem; stopped in a match, nothing is asked for (%d %d)", e1, e2);

	/* 6. the game still reads the old file: the new one waits beside it for the next start */
	wjoin(q, MAX_PATH, gdir, L"ronfix\\land.irl", 0), write_served(q, "IRLN\1\0\0\0", 8);
	WCHAR state[MAX_PATH];
	wjoin(state, MAX_PATH, gdir, L"ronfix\\art.ini", 0), WritePrivateProfileStringW(L"land", L"Version", L"7", state), WritePrivateProfileStringW(L"land", L"Revision", L"1", state);
	HANDLE held = CreateFileW(q, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	int f1 = at_go(&t, 7, 0), waits = at_same(L"ronfix\\land.irl.new") && !at_same(L"ronfix\\land.irl");
	CloseHandle(held);
	AT_CHECK(f1 == 0 && !t.got && waits, "graphics files: while the game reads the old file the new one waits beside it (%d)", f1);

	/* 7. a pack that is signed but damaged inside never becomes a file */
	at_pack[sizeof(struct art_head) + 4 * 4 + 5000] ^= 0x55;
	sha_buf(at_pack, n, d), tz_hex(d, sha);
	write_served(p, at_pack, n);
	wsprintfA(list, "art land 7 3 %lu %s art-1/land.irp\r\n", n, sha);
	at_list(list, 1);
	wjoin(q, MAX_PATH, gdir, L"ronfix\\land.irl.new", 0), DeleteFileW(q);
	int g1 = at_go(&t, 7, 0);
	AT_CHECK(g1 == 4 && !t.got && !at_there(L"ronfix\\land.irl.new") && !at_there(L"ronfix\\land.irl.part"), "graphics files: a damaged pack never becomes a file (%d)", g1);

	/* 8. the menus: many small files in one, spread into their folders; the mark with the version is written last */
	DWORD a0 = 16 + 2 * sizeof(struct art_small);
	int i1 = at_go_one(&t, ART_MENUS, 3, at_folder(3, "front/back.jpg", "ui-sounds/u.i. sound 24.wav"));
	int i2 = at_part(L"ronfix\\front\\back.jpg", a0, 100) && at_part(L"ronfix\\ui-sounds\\u.i. sound 24.wav", a0 + 100, AT_BYTES - a0 - 100) && at_part(L"ronfix\\menus.irf", 0, 16) && t.got == 1 << ART_MENUS;
	int i3 = at_go_one(&t, ART_MENUS, 3, at_folder(3, "front/back.jpg", "ui-sounds/u.i. sound 24.wav"));
	AT_CHECK(i1 == 0 && i2 && i3 == 0 && !t.all, "graphics files: the menus' one file is spread into its folders, and what is in is not fetched again (%d %d)", i1, i3);
	/* 9. a name that is not a picture, a letter or a sound in its own folder: nothing of it is written, and nothing says that the art is here */
	static const char *const evil[] = {"front/x.dll", "front/x.exe", "match/x.png", "front/../x.png", "../front/x.png", "x.png", "front/a/x.png", "front/.png", "front/x.ini", "front/x.png.", "front/ x.png", "front/x .png", "front\\x.png", "c:/front.png"};
	int j1 = 0, j2 = 0;
	wjoin(q, MAX_PATH, gdir, L"ronfix\\front\\back.jpg", 0);
	for (int i = 0; i < (int)(sizeof evil / sizeof *evil); i++) {
		DeleteFileW(q);
		j1 += at_go_one(&t, ART_MENUS, 4 + i, at_folder(4 + i, "front/back.jpg", evil[i])) == 4 && !t.got;
		j2 += !there(q) && !at_there(L"ronfix\\menus.irf") && !at_there(L"ronfix\\menus.irf.part");
	}
	int j3 = at_go_one(&t, ART_BATTLE, 1, at_folder(1, "match/x.png", "match/y.tga")) == 0 && at_part(L"ronfix\\match\\x.png", a0, 100) && at_there(L"ronfix\\battle.irf");
	AT_CHECK(j1 == (int)(sizeof evil / sizeof *evil) && j2 == j1 && j3, "graphics files: a folder's file with a program or another place in it is thrown away whole (%d, %d)", j1, j2);
	/* 10. the figures' file is read again and again while the game runs: a new one always waits for the next start */
	wjoin(q, MAX_PATH, gdir, L"ronfix\\units.iru", 0), write_served(q, "IRUN\1\0\0\0", 8);
	int k1 = at_go_one(&t, ART_UNITS, 2, at_make(2, 5)), k2 = at_same(L"ronfix\\units.iru.new") && !at_same(L"ronfix\\units.iru") && !t.got;
	DeleteFileW(q), wjoin(p, MAX_PATH, gdir, L"ronfix\\units.iru.new", 0), DeleteFileW(p);
	wjoin(p, MAX_PATH, gdir, L"ronfix\\art.ini", 0), WritePrivateProfileStringW(L"units", L"Version", NULL, p);
	int k3 = at_go_one(&t, ART_UNITS, 2, at_make(2, 5)), k4 = at_same(L"ronfix\\units.iru") && t.got == 1 << ART_UNITS;
	AT_CHECK(k1 == 0 && k2 && k3 == 0 && k4, "graphics files: a newer file of the figures waits for the next start, the first one is there at once (%d %d %d %d)", k1, k2, k3, k4);

	static const WCHAR *const rm[] = {L"ronfix\\front\\back.jpg", L"ronfix\\front", L"ronfix\\ui-sounds\\u.i. sound 24.wav", L"ronfix\\ui-sounds", L"ronfix\\match\\x.png", L"ronfix\\match\\y.tga", L"ronfix\\match", L"ronfix\\menus.irf",
	                                  L"ronfix\\battle.irf", L"ronfix\\units.iru", L"ronfix\\land.irl", L"ronfix\\art.ini", L"ronfix\\pending", L"ronfix", L"ronfix.ini", 0};
	for (int i = 0; rm[i]; i++)
		if (wjoin(p, MAX_PATH, gdir, rm[i], 0) && !DeleteFileW(p))
			RemoveDirectoryW(p);
	RemoveDirectoryW(gdir);
	copy(gdir, was, sizeof gdir);
	wjoin(ini, MAX_PATH, gdir, L"ronfix.ini", 0);
}
