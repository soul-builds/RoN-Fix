/* Tests for proxy/update.c (ronfix-update.dll: finds, checks and installs new RoN-Fix releases).
 * Build + run: tools/run-thunk-tests.ps1, which also starts a local HTTP server for the end-to-end update test
 * (env RONFIX_TEST_FEED = its URL, RONFIX_TEST_SERVE = the folder it serves, RONFIX_TEST_GAME = a scratch
 * "game folder"). Without those, the update test is skipped and counted as a failure. */
#define RONFIX_TEST
#include "../update.c"

static char *out;
static int out_left, fails, passes;
static void say(const char *s)
{
	while (*s && out_left > 1) {
		*out++ = *s++;
		out_left--;
	}
	*out = 0;
}
static void check(int ok, const char *what)
{
	char b[700];
	wsprintfA(b, "%s %s\r\n", ok ? "PASS" : "FAIL", what);
	say(b);
	ok ? passes++ : fails++;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	(void)inst, (void)reason, (void)reserved;
	return TRUE;
}

/* ------------------------------------------------------------------ files */
static int write_file(const WCHAR *path, const void *data, DWORD n)
{
	DWORD w;
	HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	int ok = WriteFile(f, data, n, &w, NULL) && w == n;
	CloseHandle(f);
	return ok;
}

/* A file in the folder the test web server serves: python's http.server closes a file only after the client has
 * its last byte, so for a moment after a fetch the file is still open there, and write_file (no sharing) gets a
 * sharing violation (about 3 of 100 fetches on a desktop PC, more on CI). That silently left the old manifest.txt.sig
 * in place and made the next check fail as "signature does not match". Wait for the server to let go instead. */
static int served_waits; /* how often that happened: reported after the update tests */
static int write_served(const WCHAR *path, const void *data, DWORD n)
{
	for (int i = 0; i < 100; i++) {
		if (write_file(path, data, n))
			return 1;
		if (GetLastError() != ERROR_SHARING_VIOLATION)
			return 0;
		served_waits++;
		Sleep(20);
	}
	return 0;
}

static DWORD read_file(const WCHAR *path, void *buf, DWORD cap)
{
	DWORD got = 0;
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return (DWORD)-1;
	ReadFile(f, buf, cap, &got, NULL);
	CloseHandle(f);
	return got;
}

static int file_is(const WCHAR *dir, const WCHAR *name, const char *want)
{
	static char b[256];
	WCHAR p[MAX_PATH];
	wjoin(p, MAX_PATH, dir, name, 0);
	DWORD n = read_file(p, b, sizeof b - 1);
	if (n == (DWORD)-1)
		return 0;
	b[n] = 0;
	return streq(b, want);
}

static void hex(const unsigned char *d, int n, char *o)
{
	static const char x[] = "0123456789abcdef";
	for (int k = 0; k < n; k++)
		o[2 * k] = x[d[k] >> 4], o[2 * k + 1] = x[d[k] & 15];
	o[2 * n] = 0;
}

/* ------------------------------------------------------------------ a signing key made for the test */
static BCRYPT_KEY_HANDLE tkey;
static unsigned char tpub[72];

static int make_key(void)
{
	DWORD got;
	if (!ec_alg && BCryptOpenAlgorithmProvider(&ec_alg, BCRYPT_ECDSA_P256_ALGORITHM, NULL, 0) != 0)
		return 0;
	if (BCryptGenerateKeyPair(ec_alg, &tkey, 256, 0) || BCryptFinalizeKeyPair(tkey, 0))
		return 0;
	if (BCryptExportKey(tkey, NULL, BCRYPT_ECCPUBLIC_BLOB, tpub, sizeof tpub, &got, 0) || got != 72)
		return 0;
	test_keys[0] = tpub;
	test_keys[1] = 0;
	return 1;
}

static int sign(const void *data, DWORD n, unsigned char sig[64])
{
	unsigned char d[32];
	DWORD got;
	return sha_buf(data, n, d) && BCryptSignHash(tkey, NULL, d, 32, sig, 64, &got, 0) == 0 && got == 64;
}

/* ------------------------------------------------------------------ unit tests */
static void test_names(void)
{
	check(target_ok("CrossplayNetLib.dll") && target_ok("dssl.dll") && target_ok("ronfix-core.dll") &&
	          target_ok("ronfix\\RoN-Fix.exe"),
	      "allowed update targets: loader, sound stand-in, ronfix-*, ronfix\\*");
	check(!target_ok("CrossplayNetLib_orig.dll") && !target_ok("dssl_orig.dll") && !target_ok("riseofnations.exe") &&
	          !target_ok("Data\\balance.xml") && !target_ok("ronfix\\..\\riseofnations.exe") &&
	          !target_ok("ronfix\\a\\b.dll") && !target_ok("ronfix-..dll\\x") && !target_ok("C:\\x.dll") &&
	          !target_ok("ronfix\\") && !target_ok("ronfix\\.hidden"),
	      "refused update targets: originals, game files, paths that climb out, nested or absolute paths");
	check(has_switch(L"\"C:\\G\\riseofnations.exe\" -original", L"-original") &&
	          has_switch(L"riseofnations.exe -ORIGINAL -x", L"-original") &&
	          !has_switch(L"riseofnations.exe -originals", L"-original") &&
	          !has_switch(L"C:\\x-original\\riseofnations.exe", L"-original"),
	      "-original is matched as a separate word, any case");
}

static void test_manifest(void)
{
	static char t[2048];
	static struct manifest m;
	lstrcpyA(t, "ronfix-manifest 1\r\nversion 7\r\nname 0.7\r\ngame 6674863f bb4000\r\nsomething new 1 2 3\r\n"
	            "file ronfix-core.dll ronfix-core.dll 00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff 50176\r\n"
	            "file ronfix\\RoN-Fix.exe IRoN-Setup.exe ffeeddccbbaa99887766554433221100ffeeddccbbaa99887766554433221100 9\n");
	int ok = parse_manifest(t, lstrlenA(t), &m);
	check(ok && m.version == 7 && streq(m.name, "0.7") && m.ngame == 1 && m.game_stamp[0] == 0x6674863f &&
	          m.game_size[0] == 0xbb4000 && m.nfiles == 2 && streq(m.f[1].target, "ronfix\\RoN-Fix.exe") &&
	          streq(m.f[1].asset, "IRoN-Setup.exe") && m.f[0].size == 50176 && m.f[0].sha[1] == 0x11 &&
	          m.f[1].sha[0] == 0xff,
	      "manifest: version, name, game build, two files, unknown line ignored");
	lstrcpyA(t, "ronfix-manifest 1\nversion 7\nfile riseofnations.exe x.exe 00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff 5\n");
	check(!parse_manifest(t, lstrlenA(t), &m), "manifest refused: a file outside the allowed targets");
	lstrcpyA(t, "ronfix-manifest 1\nversion 7\nfile ronfix-core.dll ronfix-core.dll 0011 5\n");
	check(!parse_manifest(t, lstrlenA(t), &m), "manifest refused: a short hash");
	lstrcpyA(t, "ronfix-manifest 1\nversion 7\nfile ronfix-core.dll ronfix-core.dll 00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff 5 extra\n");
	check(!parse_manifest(t, lstrlenA(t), &m), "manifest refused: a file line with an extra word");
	lstrcpyA(t, "ronfix-manifest 2\nversion 7\n");
	check(!parse_manifest(t, lstrlenA(t), &m), "manifest refused: unknown format version");
	lstrcpyA(t, "ronfix-manifest 1\nversion 7\n");
	check(!parse_manifest(t, lstrlenA(t), &m), "manifest refused: no files");
}

static void test_signature(void)
{
	static const char msg[] = "ronfix-manifest 1\nversion 7\n";
	unsigned char sig[64];
	if (!make_key() || !sign(msg, sizeof msg - 1, sig)) {
		check(0, "signature: could not make a test key");
		return;
	}
	check(sig_ok(msg, sizeof msg - 1, sig) == 1, "signature: a manifest signed with the key verifies");
	static char bad[sizeof msg];
	copy(bad, msg, sizeof msg);
	bad[26] = '8';
	check(!sig_ok(bad, sizeof msg - 1, sig), "signature: one changed byte fails");
	sig[5] ^= 1;
	check(!sig_ok(msg, sizeof msg - 1, sig), "signature: a changed signature fails");
	/* the real keys are well-formed P-256 public blobs */
	BCRYPT_KEY_HANDLE k;
	int both = BCryptImportKeyPair(ec_alg, NULL, BCRYPT_ECCPUBLIC_BLOB, &k, (PUCHAR)update_key_primary, 72, 0) == 0;
	if (both)
		BCryptDestroyKey(k);
	both = both && BCryptImportKeyPair(ec_alg, NULL, BCRYPT_ECCPUBLIC_BLOB, &k, (PUCHAR)update_key_backup, 72, 0) == 0;
	if (both)
		BCryptDestroyKey(k);
	check(both, "the embedded primary and backup public keys import");
}

/* ------------------------------------------------------------------ end to end, over HTTP */
static WCHAR serve[MAX_PATH], game[MAX_PATH];

/* puts a file in the test feed; if that fails, a FAIL line says so (the checks after it would mislead) */
static int serve_file(const WCHAR *name, const void *data, DWORD n)
{
	WCHAR p[MAX_PATH];
	char b[200];
	wjoin(p, MAX_PATH, serve, name, 0);
	if (write_served(p, data, n))
		return 1;
	wsprintfA(b, "update test: %ls could not be written to the test feed (error %lu), so the next check means nothing", name,
	          GetLastError());
	check(0, b);
	return 0;
}

static int publish(const char *manifest_text, int good_sig)
{
	unsigned char sig[64];
	DWORD n = (DWORD)lstrlenA(manifest_text);
	if (!sign(manifest_text, n, sig)) {
		check(0, "update test: the test key could not sign the manifest");
		return 0;
	}
	if (!good_sig)
		sig[10] ^= 0x40;
	return serve_file(L"manifest.txt", manifest_text, n) && serve_file(L"manifest.txt.sig", sig, 64);
}

static void file_line(char *o, const char *target, const char *asset, const char *content)
{
	unsigned char d[32];
	char h[65];
	sha_buf(content, (DWORD)lstrlenA(content), d);
	hex(d, 32, h);
	wsprintfA(o, "file %s %s %s %d\n", target, asset, h, lstrlenA(content));
}

/* a check from the menu may run beside the loader's thread, which fetches the taunts: both hash files at the same time */
struct sbs { WCHAR p[MAX_PATH]; unsigned char want[32]; int wrong; };
static DWORD WINAPI sbs_run(void *q)
{
	struct sbs *s = q;
	unsigned char got[32];
	for (int i = 0; i < 150; i++)
		if (!sha_file(s->p, got) || !tp_same(got, s->want, 32))
			s->wrong++;
	return 0;
}
static void test_side_by_side(void)
{
	static struct sbs s[2];
	static unsigned char b[100000];
	HANDLE t[2];
	for (int k = 0; k < 2; k++) {
		for (unsigned i = 0; i < sizeof b; i++)
			b[i] = (unsigned char)(i * 7 + (unsigned)k * 91 + i / 251);
		wjoin(s[k].p, MAX_PATH, gdir, k ? L"side1.bin" : L"side0.bin", 0);
		write_file(s[k].p, (const char *)b, sizeof b);
		sha_buf(b, sizeof b, s[k].want);
		s[k].wrong = 0;
	}
	for (int k = 0; k < 2; k++)
		t[k] = CreateThread(NULL, 0, sbs_run, &s[k], 0, NULL);
	for (int k = 0; k < 2; k++) {
		WaitForSingleObject(t[k], 60000);
		CloseHandle(t[k]);
		DeleteFileW(s[k].p);
	}
	check(!s[0].wrong && !s[1].wrong, "two files hashed at the same time: both right (a check from the menu beside the taunts' download)");
}

/* every file and folder under the game folder but the updater's log: names, sizes, times and contents in one number */
static DWORD folder_print(const WCHAR *d, DWORD h)
{
	WCHAR p[MAX_PATH];
	WIN32_FIND_DATAW f;
	unsigned char sha[32];
	wsprintfW(p, L"%s*", d);
	HANDLE s = FindFirstFileW(p, &f);
	if (s == INVALID_HANDLE_VALUE)
		return h;
	do {
		if (!lstrcmpW(f.cFileName, L".") || !lstrcmpW(f.cFileName, L"..") || !lstrcmpiW(f.cFileName, L"ronfix-update.log"))
			continue;
		for (const WCHAR *c = f.cFileName; *c; c++)
			h = (h ^ *c) * 16777619u;
		wsprintfW(p, L"%s%s", d, f.cFileName);
		if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			lstrcatW(p, L"\\");
			h = folder_print(p, h * 31 + 1);
			continue;
		}
		h = (h ^ f.nFileSizeLow) * 16777619u, h = (h ^ f.ftLastWriteTime.dwLowDateTime) * 16777619u, h = (h ^ f.ftLastWriteTime.dwHighDateTime) * 16777619u;
		if (sha_file(p, sha))
			for (int k = 0; k < 32; k++)
				h = (h ^ sha[k]) * 16777619u;
	} while (FindNextFileW(s, &f));
	FindClose(s);
	return h;
}
static void unserve(const WCHAR *name)
{
	WCHAR p[MAX_PATH];
	wsprintfW(p, L"%s%s", serve, name);
	DeleteFileW(p);
}

static void test_update(void)
{
	static char m[4096], l1[200], l2[200], l3[200], l4[200];
	static WCHAR feedw[300], p[MAX_PATH], q[MAX_PATH], sysdll[MAX_PATH];
	if (!GetEnvironmentVariableW(L"RONFIX_TEST_FEED", feedw, 300) || !GetEnvironmentVariableW(L"RONFIX_TEST_SERVE", serve, MAX_PATH) ||
	    !GetEnvironmentVariableW(L"RONFIX_TEST_GAME", game, MAX_PATH)) {
		check(0, "update over HTTP: RONFIX_TEST_FEED/SERVE/GAME not set (run via tools/run-thunk-tests.ps1)");
		return;
	}
	if (!tkey && !make_key()) {
		check(0, "update over HTTP: no test key");
		return;
	}
	wjoin(gdir, MAX_PATH, game, L"\\", 0);
	wjoin(serve, MAX_PATH, serve, L"\\", 0);
	wjoin(ini, MAX_PATH, gdir, L"ronfix.ini", 0);
	WritePrivateProfileStringW(L"update", L"Url", feedw, ini);
	wjoin(p, MAX_PATH, gdir, L"ronfix-update.log", 0);
	ulog = CreateFileW(p, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

	/* the "installed" release 3: an old loader, a core that is LOADED right now (a copy of a system DLL),
	 * and a sound stand-in the new release does not change */
	wjoin(p, MAX_PATH, gdir, L"CrossplayNetLib.dll", 0);
	write_file(p, "old loader", 10);
	wjoin(p, MAX_PATH, gdir, L"ronfix-core.dll", 0);
	GetSystemDirectoryW(sysdll, MAX_PATH); /* SysWOW64 in a 32-bit process */
	wjoin(sysdll, MAX_PATH, sysdll, L"\\version.dll", 0);
	CopyFileW(sysdll, p, FALSE);
	HMODULE held_img = LoadLibraryW(p); /* mapped as an image, the way the game holds the real core */
	wjoin(p, MAX_PATH, gdir, L"dssl.dll", 0);
	write_file(p, "sound v1", 8);
	wjoin(p, MAX_PATH, gdir, L"ronfix", 0);
	CreateDirectoryW(p, NULL);
	wjoin(p, MAX_PATH, gdir, L"ronfix\\version.txt", 0);
	write_file(p, "3 0.6\r\n", 7);
	wjoin(p, MAX_PATH, gdir, L"ronfix\\RoN-Fix.exe", 0);
	write_file(p, "old app", 7);

	/* the feed: release 4 changes the loader, the core and the app. The app's download is called IRoN-Setup.exe
	 * since the product is called IRoN (0.16); installed, it keeps the name ronfix\RoN-Fix.exe. The updater takes
	 * both names from the manifest, and this code is unchanged since updater v2 (0.15), which has to install it. */
	serve_file(L"IRoN-Setup.exe", "new app 4", 9);
	file_line(l4, "ronfix\\RoN-Fix.exe", "IRoN-Setup.exe", "new app 4");
	serve_file(L"CrossplayNetLib.dll", "new loader 4", 12);
	serve_file(L"ronfix-core.dll", "new core 4", 10);
	serve_file(L"dssl.dll", "sound v1", 8);
	file_line(l1, "CrossplayNetLib.dll", "CrossplayNetLib.dll", "new loader 4");
	file_line(l2, "ronfix-core.dll", "ronfix-core.dll", "new core 4");
	file_line(l3, "dssl.dll", "dssl.dll", "sound v1");
	wsprintfA(m, "ronfix-manifest 1\nversion 4\nname 0.7-test\n%s%s%s%s", l1, l2, l3, l4);

	/* bad signature first: nothing may change */
	publish(m, 0);
	int r = update_check(0);
	check(r == 2 && file_is(gdir, L"CrossplayNetLib.dll", "old loader") && file_is(gdir, L"ronfix\\version.txt", "3 0.6\r\n"),
	      "update: a manifest with a bad signature is refused, nothing changes");

	publish(m, 1);
	r = update_check(0);
	check(r == 0, "update: signed release 4 installs");
	check(file_is(gdir, L"CrossplayNetLib.dll", "new loader 4") && file_is(gdir, L"ronfix-core.dll", "new core 4"),
	      "update: the loader and the core are the new files");
	wjoin(q, MAX_PATH, gdir, L"ronfix\\previous\\ronfix-core.dll", 0);
	check(held_img != 0 && GetFileAttributesW(q) != INVALID_FILE_ATTRIBUTES &&
	          file_is(gdir, L"ronfix\\previous\\CrossplayNetLib.dll", "old loader"),
	      "update: the old files moved to ronfix\\previous, including a core that was loaded at the time");
	check(file_is(gdir, L"dssl.dll", "sound v1") && !file_is(gdir, L"ronfix\\previous\\dssl.dll", "sound v1"),
	      "update: an unchanged file is not downloaded or moved");
	check(file_is(gdir, L"ronfix\\RoN-Fix.exe", "new app 4") && file_is(gdir, L"ronfix\\previous\\IRoN-Setup.exe", "old app"),
	      "update: a download called IRoN-Setup.exe becomes the app under its old file name, ronfix\\RoN-Fix.exe");
	check(file_is(gdir, L"ronfix\\version.txt", "4 0.7-test\r\n"), "update: version.txt says release 4");

	r = update_check(0);
	check(r == 0 && file_is(gdir, L"ronfix\\version.txt", "4 0.7-test\r\n"), "update: the same release again is 'up to date'");

	/* release 5 whose core does not match its hash */
	serve_file(L"ronfix-core.dll", "new core 5 TAMPERED", 19);
	file_line(l2, "ronfix-core.dll", "ronfix-core.dll", "new core 5");
	wsprintfA(m, "ronfix-manifest 1\nversion 5\nname 0.8\n%s%s%s", l1, l2, l3);
	publish(m, 1);
	r = update_check(0);
	wjoin(q, MAX_PATH, gdir, L"ronfix\\pending\\ronfix-core.dll.part", 0);
	check(r == 4 && file_is(gdir, L"ronfix-core.dll", "new core 4") && file_is(gdir, L"ronfix\\version.txt", "4 0.7-test\r\n") &&
	          GetFileAttributesW(q) == INVALID_FILE_ATTRIBUTES,
	      "update: a file that does not match its hash stops the update, nothing changes, no leftovers");

	/* release 5 for another game build */
	wsprintfA(m, "ronfix-manifest 1\nversion 5\nname 0.8\ngame 12345678 1000\n%s", l1);
	publish(m, 1);
	r = update_check(0);
	check(r == 3 && file_is(gdir, L"ronfix\\version.txt", "4 0.7-test\r\n"), "update: a release for another game build is not installed");

	/* the game has restarted since release 4: the core moved to ronfix\previous is no longer loaded */
	if (held_img)
		FreeLibrary(held_img);
	held_img = 0;

	/* release 6, which Windows refuses on this PC: tried once, then not again for a week (no notice at every start) */
	serve_file(L"ronfix-core.dll", "new core 6", 10);
	file_line(l2, "ronfix-core.dll", "ronfix-core.dll", "new core 6");
	wsprintfA(m, "ronfix-manifest 1\nversion 6\nname 0.9\n%s%s%s", l1, l2, l3);
	publish(m, 1);
	test_day = 1000, test_refuse_image = 1, test_image_checks = 0;
	r = update_check(0);
	int refused_checks = test_image_checks;
	check(r == 6 && refused_checks == 1 && file_is(gdir, L"ronfix-core.dll", "new core 4") && file_is(gdir, L"ronfix\\version.txt", "4 0.7-test\r\n"),
	      "update: a release Windows refuses is not installed, nothing changes");
	test_day = 1006;
	r = update_check(0);
	check(r == 6 && test_image_checks == refused_checks, "update: 6 days later the refused release is not tried again (no download, no test load)");
	test_day = 1007, test_refuse_image = 0;
	r = update_check(0);
	check(r == 0 && file_is(gdir, L"ronfix-core.dll", "new core 6") && file_is(gdir, L"ronfix\\version.txt", "6 0.9\r\n"),
	      "update: a week later it is tried again, and installs once Windows allows it");
	test_day = 0;

	/* the menu's button and the Start menu app: a check of their own (ronfix_check) */
	static WCHAR gd[MAX_PATH];
	struct ronfix_checked rc = { sizeof rc, 9, 9, 9, "x" };
	copy(gd, gdir, sizeof gd);
	r = ronfix_check(gd, &rc);
	check(r == 0 && rc.before == 6 && rc.now == 6 && rc.feed == 6 && !lstrcmpA(rc.name, "0.9"), "check from the menu: up to date");
	serve_file(L"ronfix-core.dll", "new core 7", 10);
	file_line(l2, "ronfix-core.dll", "ronfix-core.dll", "new core 7");
	wsprintfA(m, "ronfix-manifest 1\nversion 7\nname 1.0\n%s%s%s", l1, l2, l3);
	publish(m, 0);
	r = ronfix_check(gd, &rc);
	check(r == 2 && rc.now == 6 && rc.feed == 0 && !rc.name[0], "check from the menu: nothing of a manifest with a bad signature is told");
	publish(m, 1);
	r = ronfix_check(gd, &rc);
	check(r == 0 && rc.before == 6 && rc.now == 7 && rc.feed == 7 && !lstrcmpA(rc.name, "1.0") && file_is(gdir, L"ronfix-core.dll", "new core 7"),
	      "check from the menu: the new release is installed, and both numbers are told");
	serve_file(L"ronfix-core.dll", "new core 8", 10);
	file_line(l2, "ronfix-core.dll", "ronfix-core.dll", "new core 8");
	wsprintfA(m, "ronfix-manifest 1\nversion 8\nname 1.1\n%s%s%s", l1, l2, l3);
	publish(m, 1);
	r = check_once(1, 0);
	check(r == 0 && installed_version() == 7, "check: the loader's turn right after it does not look again");
	rc.size = 4;
	check(ronfix_check(gd, &rc) == 1 && ronfix_check(gd, 0) == 1 && installed_version() == 7, "check from the menu: a core of another version asks in vain, nothing happens");
	rc.size = sizeof rc;
	r = ronfix_check(gd, &rc);
	check(r == 0 && rc.before == 7 && rc.now == 8, "check from the menu: a click always looks");

	/* updates switched off ([update] Enabled=0): only a look (ronfix_look). The new files are not even on the server: asking for one would be an error 4 */
	WritePrivateProfileStringW(L"update", L"Enabled", L"0", ini);
	serve_file(L"ronfix-core.dll", "new core 9", 10);
	file_line(l2, "ronfix-core.dll", "ronfix-core.dll", "new core 9");
	wsprintfA(m, "ronfix-manifest 1\nversion 9\nname 1.2\n%s%s%s", l1, l2, l3);
	publish(m, 1);
	unserve(L"ronfix-core.dll"), unserve(L"CrossplayNetLib.dll");
	DWORD was = folder_print(gdir, 2166136261u);
	check(was == folder_print(gdir, 2166136261u) && was != 2166136261u, "look: the folder's print stays the same by itself");
	r = ronfix_look(gd, &rc);
	check(r == UPDATE_THERE && rc.before == 8 && rc.now == 8 && rc.feed == 9 && !lstrcmpA(rc.name, "1.2"), "look: a newer release is told, with its name");
	check(folder_print(gdir, 2166136261u) == was, "look: no file downloaded, none changed, none new (updates switched off, before the player's click)");
	r = ronfix_look(gd, &rc);
	check(r == UPDATE_THERE && folder_print(gdir, 2166136261u) == was, "look: the same at the next start");
	r = ronfix_check(gd, &rc);
	check(r == 4 && rc.now == 8 && rc.feed == 9, "look: the click does fetch (here the file is missing on the server, and nothing is installed)");
	publish(m, 0);
	was = folder_print(gdir, 2166136261u);
	r = ronfix_look(gd, &rc);
	check(r == 2 && rc.feed == 0 && !rc.name[0] && folder_print(gdir, 2166136261u) == was, "look: nothing of a list with a bad signature is told");
	wsprintfA(m, "ronfix-manifest 1\nversion 9\nname 1.2\ngame 12345678 1000\n%s", l1);
	publish(m, 1);
	r = ronfix_look(gd, &rc);
	check(r == 3 && folder_print(gdir, 2166136261u) == was, "look: a release for another game build is not offered");
	wsprintfA(m, "ronfix-manifest 1\nversion 5\nname 0.8\n%s%s%s", l1, l2, l3);
	publish(m, 1);
	r = ronfix_look(gd, &rc);
	check(r == 0 && rc.now == 8 && rc.feed == 5 && folder_print(gdir, 2166136261u) == was, "look: a private build with a higher number than the newest release is never offered that one");
	rc.size = 4;
	check(ronfix_look(gd, &rc) == 1 && ronfix_look(gd, 0) == 1, "look: a core of another version asks in vain");
	rc.size = sizeof rc;
	serve_file(L"ronfix-core.dll", "new core 9", 10), serve_file(L"CrossplayNetLib.dll", "new loader 4", 12);
	wsprintfA(m, "ronfix-manifest 1\nversion 9\nname 1.2\n%s%s%s", l1, l2, l3);
	publish(m, 1);
	check(ronfix_look(gd, &rc) == UPDATE_THERE && ronfix_check(gd, &rc) == 0 && rc.before == 8 && rc.now == 9 && file_is(gdir, L"ronfix-core.dll", "new core 9"),
	      "look, then the player's click: installed the signed way, with updates still switched off");
	check(ronfix_look(gd, &rc) == 0 && rc.feed == 9, "look: up to date after it");
	WritePrivateProfileStringW(L"update", L"Enabled", NULL, ini);
	test_side_by_side();

	/* feed offline */
	WritePrivateProfileStringW(L"update", L"Url", L"http://127.0.0.1:9/", ini);
	r = update_check(0);
	check(r == 1, "update: no feed (offline) is reported, nothing changes");
	r = ronfix_check(gd, &rc);
	check(r == 1 && rc.before == 9 && rc.now == 9 && rc.feed == 0 && !rc.name[0], "check from the menu: offline: no newest release is claimed");
	was = folder_print(gdir, 2166136261u);
	r = ronfix_look(gd, &rc);
	check(r == 1 && rc.feed == 0 && !rc.name[0] && folder_print(gdir, 2166136261u) == was, "look: offline: nothing told, nothing changed");
	check_got = 0; /* the tests after this one look for themselves */

	if (held_img)
		FreeLibrary(held_img);
	CloseHandle(ulog);
	ulog = INVALID_HANDLE_VALUE;
}

/* ------------------------------------------------------------------ log upload, against the real server code
 * (logserver/test/serve.mjs: src/index.js with an in-memory database that it dumps to RONFIX_TEST_LOGDUMP) */
static int contains(const char *h, const char *n)
{
	for (; *h; h++) {
		const char *a = h, *b = n;
		while (*a && *b && *a == *b)
			a++, b++;
		if (!*b)
			return 1;
	}
	return 0;
}

static int count_of(const char *h, const char *n)
{
	int c = 0;
	for (; *h; h++)
		if (starts(h, n))
			c++;
	return c;
}

static void test_upload(void)
{
	static WCHAR logs[300], dumpw[MAX_PATH], p[MAX_PATH], prof[MAX_PATH];
	static char dump[400000], t[2000], gd8[MAX_PATH * 3], user[200];
	if (!GetEnvironmentVariableW(L"RONFIX_TEST_LOGS", logs, 300) || !GetEnvironmentVariableW(L"RONFIX_TEST_LOGDUMP", dumpw, MAX_PATH) ||
	    !gdir[0]) {
		check(0, "log upload: RONFIX_TEST_LOGS/LOGDUMP not set (the runner needs node)");
		return;
	}
	wjoin(p, MAX_PATH, gdir, L"ronfix-update.log", 0);
	ulog = CreateFileW(p, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	/* the Windows user name: the last part of the profile folder */
	GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH);
	narrow(prof, user, sizeof user);
	const char *u = user;
	for (const char *c = user; *c; c++)
		if (*c == '\\')
			u = c + 1;
	narrow(gdir, gd8, sizeof gd8);
	WritePrivateProfileStringW(L"upload", L"Url", logs, ini);
	WritePrivateProfileStringW(L"upload", L"Consent", L"0", ini);
	wsprintfA(t, "12:00:00.000 [1] NET + player joined the network list (#1): PlayerOne | id 1A2B3C4D5E6F7081 | Steam | "
	             "76561198000000001 | flags 0\r\n12:00:01.000 [1] read %sronfix.ini\r\n12:00:02.000 [1] PF post: member "
	             "{name=PlayerTwo,versionId=2.0}\r\n", gd8);
	wjoin(p, MAX_PATH, gdir, L"ronfix-net.log", 0);
	write_file(p, t, (DWORD)lstrlenA(t));
	DWORD first_len = (DWORD)lstrlenA(t);
	wjoin(p, MAX_PATH, gdir, L"ronfix-ids.txt", 0);
	write_file(p, "PlayerOne\r\n1A2B3C4D5E6F7081\r\n76561198000000001\r\nPlayerTwo\r\n", 59);

	int r = upload_logs();
	DWORD n = read_file(dumpw, dump, sizeof dump - 1);
	dump[n == (DWORD)-1 ? 0 : n] = 0;
	check(r == 1 && streq(dump, "[]"), "log upload: without the player's yes nothing is sent");

	WritePrivateProfileStringW(L"upload", L"Consent", L"1", ini);
	r = upload_logs();
	n = read_file(dumpw, dump, sizeof dump - 1);
	dump[n == (DWORD)-1 ? 0 : n] = 0;
	check(r == 0 && contains(dump, "NET + player joined the network list") && contains(dump, "P-") && contains(dump, "versionId=2.0"),
	      "log upload: with the player's yes the new log text arrives");
	check(!contains(dump, "PlayerOne") && !contains(dump, "PlayerTwo") && !contains(dump, "7656119") && !contains(dump, "1A2B3C4D5E6F7081"),
	      "log upload: no player name or id is stored on the server");
	check(contains(dump, "<game>") && u[0] && !contains(dump, u), "log upload: the game folder and the Windows user name never left the PC");
	/* (the upload itself adds a "logs sent" line to ronfix-update.log, so that one is new each time) */
	int rows = count_of(dump, "\"file\":\"ronfix-net.log\"");

	r = upload_logs();
	n = read_file(dumpw, dump, sizeof dump - 1);
	dump[n == (DWORD)-1 ? 0 : n] = 0;
	check(r == 0 && count_of(dump, "\"file\":\"ronfix-net.log\"") == rows, "log upload: a log with nothing new is not sent again");

	static const char more[] = "12:05:00.000 [1] LOAD sync point 7 reached by this PC\r\n";
	wjoin(p, MAX_PATH, gdir, L"ronfix-net.log", 0);
	HANDLE f = CreateFileW(p, FILE_APPEND_DATA, 0, NULL, OPEN_EXISTING, 0, NULL);
	DWORD w;
	WriteFile(f, more, sizeof more - 1, &w, NULL);
	CloseHandle(f);
	r = upload_logs();
	n = read_file(dumpw, dump, sizeof dump - 1);
	dump[n == (DWORD)-1 ? 0 : n] = 0;
	char off[40];
	wsprintfA(off, "\"offset\":%lu", first_len);
	check(r == 0 && contains(dump, "LOAD sync point 7") && contains(dump, off), "log upload: next time only the new part is sent");

	/* a long list: 9,000 different names (more than fit), each written twice, and somebody new at its very end */
	static char big[260000], one[60];
	int bl = 0, last = 0;
	for (int k = 0; k < 9000; k++)
		wsprintfA(big + bl, "Filler%05d\r\nFiller%05d\r\n", k, k), bl += 26;
	lstrcpyA(big + bl, "New Comer\r\nFiller08999\r\n"), bl += lstrlenA(big + bl);
	wjoin(p, MAX_PATH, gdir, L"ronfix-ids.txt", 0);
	write_file(p, big, (DWORD)bl);
	static const char late[] = "12:06:00.000 [1] LOBBY slot 3: New Comer, slot 4: Filler08999, slot 5: Filler05000\r\n";
	wjoin(p, MAX_PATH, gdir, L"ronfix-net.log", 0);
	f = CreateFileW(p, FILE_APPEND_DATA, 0, NULL, OPEN_EXISTING, 0, NULL);
	WriteFile(f, late, sizeof late - 1, &w, NULL);
	CloseHandle(f);
	r = upload_logs();
	int ids = 0, again = 0, first = 1;
	for (DWORD i = 0; i + 14 < up_len; i++)
		if (up_buf[i] == '\n' && up_buf[i + 1] == 'i' && up_buf[i + 2] == 'd' && up_buf[i + 3] == ' ') {
			copy(one, up_buf + i + 4, 11), one[11] = 0;
			if (!ids)
				first = streq(one, "Filler08999");
			ids++, again += streq(one, "Filler08999"), last = i;
		}
	n = read_file(dumpw, dump, sizeof dump - 1);
	dump[n == (DWORD)-1 ? 0 : n] = 0;
	check(r == 0 && contains(dump, "LOBBY slot 3: P-") && !contains(dump, "New Comer") && !contains(dump, "Filler0"),
	      "log upload: a long list of names: the newest one is replaced too");
	check(first && again == 1 && ids > 6000 && ids < 9000 && last < (int)UP_IDS_MAX + 100, "log upload: each name goes along once, the newest first, up to 96 KB");
	first_len += sizeof late - 1;

	/* a list that is there but cannot be read: no log leaves the PC */
	wjoin(p, MAX_PATH, gdir, L"ronfix-net.log", 0);
	f = CreateFileW(p, FILE_APPEND_DATA, 0, NULL, OPEN_EXISTING, 0, NULL);
	WriteFile(f, more, sizeof more - 1, &w, NULL);
	CloseHandle(f);
	first_len += sizeof more - 1;
	rows = count_of(dump, "\"file\":\"ronfix-net.log\"");
	wjoin(p, MAX_PATH, gdir, L"ronfix-ids.txt", 0);
	f = CreateFileW(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
	r = upload_logs();
	CloseHandle(f);
	n = read_file(dumpw, dump, sizeof dump - 1);
	dump[n == (DWORD)-1 ? 0 : n] = 0;
	int held = r == 2 && count_of(dump, "\"file\":\"ronfix-net.log\"") == rows;
	r = upload_logs();
	check(held && r == 0, "log upload: a list of names that cannot be read: nothing is sent, the next start sends it");

	WritePrivateProfileStringW(L"upload", L"Url", L"http://127.0.0.1:9/v1/upload", ini);
	wjoin(p, MAX_PATH, gdir, L"ronfix-net.log", 0);
	f = CreateFileW(p, FILE_APPEND_DATA, 0, NULL, OPEN_EXISTING, 0, NULL);
	WriteFile(f, more, sizeof more - 1, &w, NULL);
	CloseHandle(f);
	r = upload_logs();
	DWORD kept = (DWORD)GetPrivateProfileIntW(L"offsets", L"ronfix-net.log", 0, (wjoin(p, MAX_PATH, gdir, L"ronfix\\upload.ini", 0), p));
	check(r == 2 && kept == first_len + sizeof more - 1, "log upload: server unreachable, the logs wait for the next start");
	CloseHandle(ulog);
	ulog = INVALID_HANDLE_VALUE;
}

/* ------------------------------------------------------------------ 0.12's better graphics (ReShade): removal
 * In a folder of its own (gfx\) inside the scratch game folder. A copy of a system DLL plays ReShade 6.8.0's
 * dxgi.dll (test_reshade_sha = its hash); loading it holds the file the way the game holds the real one. */
static WCHAR gfx_dir[MAX_PATH], gfx_log[MAX_PATH];

static void gfx_path(WCHAR *p, const WCHAR *name) { wjoin(p, MAX_PATH, gfx_dir, name, 0); }

static int gfx_has(const WCHAR *name)
{
	WCHAR p[MAX_PATH];
	gfx_path(p, name);
	return there(p);
}

/* how many of the files 0.12 listed as its own are there */
static int gfx_count(void)
{
	int n = 0;
	for (int k = 0; k < GFX_N; k++)
		n += gfx_has(gfx_files[k]);
	return n;
}

/* what 0.12 put into the game folder, except dxgi.dll */
static void gfx_put(int marker)
{
	WCHAR p[MAX_PATH];
	gfx_path(p, L"ronfix");
	CreateDirectoryW(p, NULL);
	for (int k = 0; k < GFX_NDIRS; k++) {
		gfx_path(p, gfx_dirs[k]);
		CreateDirectoryW(p, NULL);
	}
	for (int k = 0; k < GFX_N; k++) {
		gfx_path(p, gfx_files[k]);
		write_file(p, "from 0.12", 9);
	}
	gfx_path(p, GFX_MARKER);
	if (marker)
		write_file(p, "RoN-Fix better graphics\r\n", 25);
	else
		DeleteFileW(p);
}

/* did the updater's log gain this text since it was `from` bytes long? */
static int logged(DWORD from, const char *text)
{
	static char b[4096];
	DWORD got = 0;
	HANDLE f = CreateFileW(gfx_log, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	SetFilePointer(f, (LONG)from, NULL, FILE_BEGIN);
	ReadFile(f, b, sizeof b - 1, &got, NULL);
	CloseHandle(f);
	b[got] = 0;
	return contains(b, text);
}

static void test_graphics(void)
{
	static WCHAR sysdll[MAX_PATH], dll[MAX_PATH], aside[MAX_PATH], p[MAX_PATH], gdir_was[MAX_PATH];
	static char fake_sha[65];
	unsigned char d[32];
	DWORD mark;
	int r;

	sha_buf("abc", 3, d);
	check(sha_is(d, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") &&
	          sha_is(d, "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD") &&
	          !sha_is(d, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ae") && !sha_is(d, "ba7816bf") &&
	          !sha_is(d, RESHADE32_SHA) && lstrlenA(RESHADE32_SHA) == 64,
	      "graphics: a file's SHA-256 must match the whole hex value; ReShade 6.8.0's is 64 characters");
	if (!game[0]) {
		check(0, "graphics: RONFIX_TEST_GAME not set (run via tools/run-thunk-tests.ps1)");
		return;
	}
	copy(gdir_was, gdir, sizeof gdir);
	wjoin(gfx_dir, MAX_PATH, game, L"\\gfx\\", 0);
	CreateDirectoryW(gfx_dir, NULL);
	copy(gdir, gfx_dir, sizeof gdir);
	wjoin(gfx_log, MAX_PATH, game, L"\\ronfix-update.log", 0);
	ulog = CreateFileW(gfx_log, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	gfx_path(dll, GFX_DLL);
	gfx_path(aside, GFX_ASIDE);
	GetSystemDirectoryW(sysdll, MAX_PATH); /* SysWOW64 in a 32-bit process */
	wjoin(sysdll, MAX_PATH, sysdll, L"\\version.dll", 0);

	/* 1. no marker: RoN-Fix did not install graphics here, whatever the files look like */
	gfx_put(0);
	CopyFileW(sysdll, dll, FALSE);
	if (!sha_file(dll, d)) {
		check(0, "graphics: could not make the stand-in dxgi.dll");
		goto done;
	}
	hex(d, 32, fake_sha);
	test_reshade_sha = fake_sha;
	mark = GetFileSize(ulog, NULL);
	r = graphics_cleanup();
	check(r == 0 && there(dll) && gfx_count() == GFX_N && GetFileSize(ulog, NULL) == mark,
	      "graphics: without ronfix\\graphics.txt nothing is touched or logged, even with ReShade's own dxgi.dll there");

	/* 2. the marker, but a dxgi.dll that is not ReShade 6.8.0's */
	gfx_put(1);
	write_file(dll, "somebody else's add-on", 22);
	mark = GetFileSize(ulog, NULL);
	r = graphics_cleanup();
	check(r == 3 && file_is(gfx_dir, GFX_DLL, "somebody else's add-on") && gfx_count() == GFX_N && gfx_has(GFX_MARKER) &&
	          logged(mark, "left alone"),
	      "graphics: a dxgi.dll that is not ReShade 6.8.0's stays, and so do the ReShade files and the marker");

	/* 3. 0.12's ReShade, not loaded: everything in one go, the player's own shader kept */
	CopyFileW(sysdll, dll, FALSE);
	gfx_path(p, L"reshade-shaders\\Shaders\\Mine.fx");
	write_file(p, "the player's own shader", 23);
	mark = GetFileSize(ulog, NULL);
	r = graphics_cleanup();
	check(r == 1 && !there(dll) && !there(aside) && gfx_count() == 0 && !gfx_has(GFX_MARKER) && logged(mark, "is removed"),
	      "graphics: 0.12's ReShade is removed (dxgi.dll, shaders, presets, ini, log, marker) when the game has not loaded it");
	check(file_is(gfx_dir, L"reshade-shaders\\Shaders\\Mine.fx", "the player's own shader") && !gfx_has(L"reshade-shaders\\Shaders\\SweetFX"),
	      "graphics: the player's own shader and its folders are kept, the empty folder is gone");
	mark = GetFileSize(ulog, NULL);
	r = graphics_cleanup();
	check(r == 0 && GetFileSize(ulog, NULL) == mark, "graphics: once removed, later starts do nothing");
	DeleteFileW(p);
	gfx_path(p, gfx_dirs[1]);
	RemoveDirectoryW(p);
	gfx_path(p, gfx_dirs[0]);
	RemoveDirectoryW(p);

	/* 4. the game has ReShade loaded, as at every start that gets this far */
	gfx_put(1);
	CopyFileW(sysdll, dll, FALSE);
	HMODULE held = LoadLibraryW(dll);
	mark = GetFileSize(ulog, NULL);
	r = graphics_cleanup();
	int same = sha_file(aside, d) && sha_is(d, fake_sha);
	check(held != 0 && r == 2 && !there(dll) && same && logged(mark, "moved to ronfix\\previous"),
	      "graphics: a dxgi.dll the game has loaded is moved to ronfix\\previous, so ReShade is off from the next start");
	check(gfx_count() == GFX_N && gfx_has(GFX_MARKER), "graphics: while ReShade is still loaded, its other files and the marker are not touched");
	mark = GetFileSize(ulog, NULL);
	r = graphics_cleanup();
	check(r == 2 && there(aside) && gfx_count() == GFX_N && gfx_has(GFX_MARKER) && logged(mark, "cannot be deleted yet"),
	      "graphics: as long as the moved DLL is in use, the rest waits");
	if (held)
		FreeLibrary(held); /* the game was closed */
	mark = GetFileSize(ulog, NULL);
	r = graphics_cleanup();
	check(r == 1 && !there(aside) && !there(dll) && gfx_count() == 0 && !gfx_has(GFX_MARKER) && !gfx_has(gfx_dirs[0]) &&
	          logged(mark, "is removed"),
	      "graphics: at the next start the moved DLL, the files, the folders and the marker go");

	/* 5. a dxgi.dll that something holds so that it can be neither deleted nor moved (takes 3 s of retries) */
	gfx_put(1);
	CopyFileW(sysdll, dll, FALSE);
	HANDLE hold = CreateFileW(dll, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	mark = GetFileSize(ulog, NULL);
	r = graphics_cleanup();
	check(hold != INVALID_HANDLE_VALUE && r == 4 && there(dll) && !there(aside) && gfx_count() == GFX_N && gfx_has(GFX_MARKER) &&
	          logged(mark, "could not be deleted"),
	      "graphics: a dxgi.dll that can be neither deleted nor moved: nothing is removed, tried again at the next start");
	CloseHandle(hold);

	/* 6. one of the listed files is in use: it and the marker stay until it can go */
	gfx_path(p, L"ReShade.log");
	hold = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	mark = GetFileSize(ulog, NULL);
	r = graphics_cleanup();
	check(hold != INVALID_HANDLE_VALUE && r == 2 && !there(dll) && gfx_count() == 1 && gfx_has(L"ReShade.log") && gfx_has(GFX_MARKER) &&
	          logged(mark, "first: ReShade.log"),
	      "graphics: a listed file that is in use stays, with the marker; the DLL and the other files are gone");
	CloseHandle(hold);
	r = graphics_cleanup();
	check(r == 1 && gfx_count() == 0 && !gfx_has(GFX_MARKER) && !gfx_has(gfx_dirs[0]), "graphics: that file and the marker go at the next start");

done:
	test_reshade_sha = 0;
	CloseHandle(ulog);
	ulog = INVALID_HANDLE_VALUE;
	copy(gdir, gdir_was, sizeof gdir);
}

#include "crashlist_tests.c"
#include "cbpclean_tests.c" /* the Community Balance Patch off the PC (cbp_clean.h, cbp_once) */

/* ------------------------------------------------------------------ Steam's shortcuts get IRoN's icon (shortcuts.h)
 * On .url files in a scratch folder only: sc_folder is what sc_all runs on the real desktops and Start menu. */
static int sc_text_has(const WCHAR *file, const char *part)
{
	static char b[2048];
	DWORD n = read_file(file, b, sizeof b - 1);
	if (n == (DWORD)-1)
		return 0;
	b[n] = 0;
	for (DWORD i = 0; b[i]; i++) {
		int k = 0;
		while (part[k] && b[i + k] == part[k])
			k++;
		if (!part[k])
			return 1;
	}
	return 0;
}
static int sc_val_is(const WCHAR *file, const WCHAR *sec, const WCHAR *key, const WCHAR *want)
{
	WCHAR v[MAX_PATH];
	GetPrivateProfileStringW(sec, key, L"\x01", v, MAX_PATH, file);
	return CompareStringOrdinal(v, -1, want, -1, FALSE) == CSTR_EQUAL;
}
static void test_shortcuts(void)
{
	static const char steam_url[] = "[{000214A0-0000-0000-C000-000000000046}]\r\nProp3=19,0\r\n[InternetShortcut]\r\nIDList=\r\nIconIndex=0\r\n"
	                                "URL=steam://rungameid/287450\r\nIconFile=C:\\Program Files (x86)\\Steam\\steam\\games\\0f7640b482c4.ico\r\n";
	static const char other_game[] = "[InternetShortcut]\r\nURL=steam://rungameid/12345\r\nIconFile=C:\\Steam\\steam\\games\\aa.ico\r\nIconIndex=0\r\n";
	static const char own_icon[] = "[InternetShortcut]\r\nURL=steam://rungameid/287450\r\nIconFile=D:\\My icons\\castle.ico\r\nIconIndex=3\r\n";
	WCHAR dir[MAX_PATH], base[MAX_PATH], a[MAX_PATH], b[MAX_PATH], c[MAX_PATH];
	if (!GetEnvironmentVariableW(L"RONFIX_TEST_GAME", base, MAX_PATH)) {
		check(0, "shortcuts: RONFIX_TEST_GAME not set (run via tools/run-thunk-tests.ps1)");
		return;
	}
	wjoin(dir, MAX_PATH, base, L"\\shortcut-test", 0);
	CreateDirectoryW(dir, NULL);
	wjoin(a, MAX_PATH, dir, L"\\Rise of Nations Extended Edition.url", 0);
	wjoin(b, MAX_PATH, dir, L"\\Another game.url", 0);
	wjoin(c, MAX_PATH, dir, L"\\Rise of Nations (mine).url", 0);
	write_file(a, steam_url, sizeof steam_url - 1);
	write_file(b, other_game, sizeof other_game - 1);
	write_file(c, own_icon, sizeof own_icon - 1);
	const WCHAR *app = L"C:\\Games\\Rise of Nations\\ronfix\\RoN-Fix.exe";

	int n1 = sc_folder(dir, 1, app);
	check(n1 == 1 && sc_val_is(a, L"InternetShortcut", L"IconFile", app) && sc_val_is(a, L"InternetShortcut", L"IconIndex", L"0") &&
	          sc_val_is(a, L"InternetShortcut", L"URL", L"steam://rungameid/287450") &&
	          sc_val_is(a, L"ronfix", L"IconFile", L"C:\\Program Files (x86)\\Steam\\steam\\games\\0f7640b482c4.ico"),
	      "shortcuts: Steam's shortcut to the game gets IRoN's icon, keeps its target, and remembers Steam's icon");
	check(sc_val_is(b, L"InternetShortcut", L"IconFile", L"C:\\Steam\\steam\\games\\aa.ico") && !sc_text_has(b, "[ronfix]") &&
	          sc_val_is(c, L"InternetShortcut", L"IconFile", L"D:\\My icons\\castle.ico") && !sc_text_has(c, "[ronfix]"),
	      "shortcuts: another game's shortcut and a player's own icon are left alone");
	int n2 = sc_folder(dir, 1, app);
	check(n2 == 0 && sc_val_is(a, L"ronfix", L"IconFile", L"C:\\Program Files (x86)\\Steam\\steam\\games\\0f7640b482c4.ico"),
	      "shortcuts: a second pass changes nothing (Steam's icon stays remembered, not IRoN's)");
	/* a second install (a test copy) runs its updater: the shortcut shows an app that still exists -> left alone */
	WCHAR second[MAX_PATH];
	wjoin(second, MAX_PATH, dir, L"\\second-install-app.exe", 0);
	WritePrivateProfileStringW(L"InternetShortcut", L"IconFile", b /* any existing file */, a);
	int n_second = sc_folder(dir, 1, second);
	check(n_second == 0 && sc_val_is(a, L"InternetShortcut", L"IconFile", b),
	      "shortcuts: a second install does not take the shortcut over while the app it shows still exists");
	WritePrivateProfileStringW(L"InternetShortcut", L"IconFile", app, a);
	const WCHAR *moved = L"E:\\Steam\\steamapps\\common\\Rise of Nations\\ronfix\\RoN-Fix.exe";
	int n3 = sc_folder(dir, 1, moved);
	check(n3 == 1 && sc_val_is(a, L"InternetShortcut", L"IconFile", moved) &&
	          sc_val_is(a, L"ronfix", L"IconFile", L"C:\\Program Files (x86)\\Steam\\steam\\games\\0f7640b482c4.ico"),
	      "shortcuts: the game folder moved: the icon follows the app, Steam's icon still remembered");
	int n4 = sc_folder(dir, 0, moved);
	check(n4 == 1 && sc_val_is(a, L"InternetShortcut", L"IconFile", L"C:\\Program Files (x86)\\Steam\\steam\\games\\0f7640b482c4.ico") &&
	          sc_val_is(a, L"InternetShortcut", L"IconIndex", L"0") && !sc_text_has(a, "[ronfix]") &&
	          sc_val_is(a, L"InternetShortcut", L"URL", L"steam://rungameid/287450") && sc_text_has(a, "Prop3=19,0"),
	      "shortcuts: Restore puts Steam's icon back exactly and removes IRoN's note; the rest of the file is untouched");
	check(sc_folder(dir, 0, moved) == 0 && sc_val_is(c, L"InternetShortcut", L"IconFile", L"D:\\My icons\\castle.ico"),
	      "shortcuts: Restore leaves shortcuts IRoN never changed alone");

	/* an update that brings a new icon: noted once, no shortcut touched (seen = 1 never reaches sc_all) */
	static WCHAR old_gdir[MAX_PATH], old_ini[MAX_PATH], f[MAX_PATH];
	lstrcpyW(old_gdir, gdir), lstrcpyW(old_ini, ini);
	wjoin(gdir, MAX_PATH, dir, L"\\", 0);
	wjoin(ini, MAX_PATH, gdir, L"ronfix.ini", 0);
	wjoin(f, MAX_PATH, gdir, L"ronfix", 0);
	CreateDirectoryW(f, NULL);
	wjoin(f, MAX_PATH, gdir, SC_APP, 0);
	write_file(f, "app", 3);
	WritePrivateProfileStringW(L"shortcuts", L"Icon", L"2", ini); /* as 2.5.2 leaves it */
	int once = shortcuts_once(), again = shortcuts_once();
	check(once == 0 && again == -1 && sc_val_is(ini, L"shortcuts", L"Icon", L"3"),
	      "shortcuts: after an update with a new icon Windows is told once to draw it, no shortcut is changed");
	DeleteFileW(f), DeleteFileW(ini);
	wjoin(f, MAX_PATH, gdir, L"ronfix", 0);
	RemoveDirectoryW(f);
	lstrcpyW(gdir, old_gdir), lstrcpyW(ini, old_ini);
	DeleteFileW(a), DeleteFileW(b), DeleteFileW(c);
	RemoveDirectoryW(dir);
}

/* ------------------------------------------------------------------ the Rise of Babel taunts, once */
static void le16(unsigned char *p, unsigned v) { p[0] = (unsigned char)v, p[1] = (unsigned char)(v >> 8); }
static void le32(unsigned char *p, unsigned v) { le16(p, v & 0xFFFF), le16(p + 2, v >> 16); }
/* a .zip of stored entries; its size */
static DWORD tz_make(unsigned char *o, const char *const *names, const unsigned char *const *data, const DWORD *sizes, int n)
{
	static unsigned char cd[2048];
	DWORD at = 0, cn = 0, local[8];
	for (int i = 0; i < n; i++) {
		DWORD nl = (DWORD)lstrlenA(names[i]), crc = zip_crc(data[i], sizes[i]);
		local[i] = at;
		zero(o + at, 30);
		le32(o + at, 0x04034b50), le16(o + at + 4, 20), le32(o + at + 14, crc), le32(o + at + 18, sizes[i]), le32(o + at + 22, sizes[i]);
		le16(o + at + 26, nl);
		copy(o + at + 30, names[i], nl), copy(o + at + 30 + nl, data[i], sizes[i]);
		at += 30 + nl + sizes[i];
		zero(cd + cn, 46);
		le32(cd + cn, 0x02014b50), le16(cd + cn + 4, 20), le16(cd + cn + 6, 20), le32(cd + cn + 16, crc), le32(cd + cn + 20, sizes[i]);
		le32(cd + cn + 24, sizes[i]), le16(cd + cn + 28, nl), le32(cd + cn + 42, local[i]);
		copy(cd + cn + 46, names[i], nl);
		cn += 46 + nl;
	}
	copy(o + at, cd, cn);
	zero(o + at + cn, 22);
	le32(o + at + cn, 0x06054b50), le16(o + at + cn + 8, (unsigned)n), le16(o + at + cn + 10, (unsigned)n), le32(o + at + cn + 12, cn);
	le32(o + at + cn + 16, at);
	return at + cn + 22;
}
static void tz_hex(const unsigned char *d, char *hex)
{
	static const char x[] = "0123456789abcdef";
	for (int i = 0; i < 32; i++)
		hex[2 * i] = x[d[i] >> 4], hex[2 * i + 1] = x[d[i] & 15];
	hex[64] = 0;
}
/* the list for a version and a SHA-256 (hex), signed (good = 1) or not */
static void tz_list(const WCHAR *dir, int version, DWORD size, const char *sha, int good)
{
	static char t[400];
	unsigned char sig[64];
	WCHAR p[MAX_PATH];
	int n = wsprintfA(t, "# IRoN's taunts\ntaunts %d %lu %s taunts-1/Rise-of-Babel-taunts.zip Rise of Babel taunts\n", version, size, sha);
	sign(t, (DWORD)n, sig);
	if (!good)
		sig[5] ^= 1;
	wjoin(p, MAX_PATH, dir, L"taunt-list\\taunts.txt", 0);
	write_served(p, t, (DWORD)n);
	wjoin(p, MAX_PATH, dir, L"taunt-list\\taunts.txt.sig", 0);
	write_served(p, sig, 64);
}
static int tz_is(const char *rel, const char *tag)
{
	static char b[200];
	WCHAR p[MAX_PATH], w[80];
	widen(rel, w, 80);
	wjoin(p, MAX_PATH, gdir, w, 0);
	DWORD n = read_file(p, b, sizeof b - 1);
	if (n == (DWORD)-1)
		return 0;
	b[n] = 0;
	return tag ? n >= 44 + (DWORD)lstrlenA(tag) && starts(b + 44, tag) : 1;
}
static void test_taunts_update(void)
{
	static unsigned char z[8192], wavs[3][64];
	static char logb[16384], sha[65];
	static WCHAR feedw[300], p[MAX_PATH], gdir_was[MAX_PATH], tlog[MAX_PATH], tdir[MAX_PATH];
	unsigned char d[32];
	if (!game[0] || !serve[0] || !GetEnvironmentVariableW(L"RONFIX_TEST_FEED", feedw, 300)) {
		check(0, "taunts: RONFIX_TEST_FEED/SERVE/GAME not set (run via tools/run-thunk-tests.ps1)");
		return;
	}
	if (!tkey && !make_key()) {
		check(0, "taunts: no test key");
		return;
	}
	copy(gdir_was, gdir, sizeof gdir);
	wjoin(tdir, MAX_PATH, game, L"\\taunts-game\\", 0);
	CreateDirectoryW(tdir, NULL);
	copy(gdir, tdir, sizeof gdir);
	wjoin(p, MAX_PATH, gdir, L"ronfix", 0);
	CreateDirectoryW(p, NULL);
	wjoin(ini, MAX_PATH, gdir, L"ronfix.ini", 0);
	WritePrivateProfileStringW(L"update", L"PacksUrl", feedw, ini);
	wjoin(tlog, MAX_PATH, gdir, L"ronfix-update.log", 0);
	DeleteFileW(tlog);
	ulog = CreateFileW(tlog, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	wjoin(p, MAX_PATH, serve, L"taunt-list", 0);
	CreateDirectoryW(p, NULL);
	wjoin(p, MAX_PATH, serve, L"taunts-1", 0);
	CreateDirectoryW(p, NULL);

	/* a pack of three with its own list, as hosted */
	static const char *const tags[3] = { "T101", "T102", "T999" };
	for (int i = 0; i < 3; i++) {
		zero(wavs[i], 64);
		copy(wavs[i], "RIFF", 4), copy(wavs[i] + 8, "WAVE", 4), copy(wavs[i] + 44, tags[i], 4);
	}
	static const char xml[] = "<ROOT><TAUNTS><TAUNT index=\"102\" file=\".\\sounds\\taunts\\rob\\102 x.wav\"><STRING>From the list</STRING></TAUNT></TAUNTS></ROOT>";
	const char *names[4] = { "Rise of Babel/101 haha.wav", "Rise of Babel/102 x.wav", "Rise of Babel/999 bye.wav", "Rise of Babel/sound.xml" };
	const unsigned char *data[4] = { wavs[0], wavs[1], wavs[2], (const unsigned char *)xml };
	DWORD sizes[4] = { 64, 64, 64, sizeof xml - 1 };
	DWORD zn = tz_make(z, names, data, sizes, 4);
	wjoin(p, MAX_PATH, serve, L"taunts-1\\Rise-of-Babel-taunts.zip", 0);
	write_served(p, z, zn);
	sha_buf(z, zn, d);
	tz_hex(d, sha);
	test_day = 1000;

	/* 1. a signed list with version 1: fetched, checked, unpacked; the next start fetches nothing */
	tz_list(serve, 1, zn, sha, 1);
	int r1 = taunts_update(), r1b = taunts_update();
	static char txt[200];
	wjoin(p, MAX_PATH, gdir, L"ronfix\\taunts\\taunts.txt", 0);
	DWORD tn = read_file(p, txt, sizeof txt - 1);
	txt[tn == (DWORD)-1 ? 0 : tn] = 0;
	CloseHandle(ulog); /* read_file shares for reading only */
	DWORD ln = read_file(tlog, logb, sizeof logb - 1);
	logb[ln == (DWORD)-1 ? 0 : ln] = 0;
	ulog = CreateFileW(tlog, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	check(r1 == 0 && r1b == 0 && tp_version(gdir) == 1 && tp_count(gdir) == 3 && tz_is("ronfix\\taunts\\101.wav", "T101") &&
	          tz_is("ronfix\\taunts\\999.wav", "T999") && streq(txt, "101\thaha\r\n102\tFrom the list\r\n999\tbye\r\n") &&
	          count_of(logb, "taunts: fetching the Rise of Babel taunts 1") == 1 && contains(logb, "taunts 1 are in (3 taunts)") &&
	          !tz_is("ronfix\\pending\\taunts.zip", 0) && GetPrivateProfileIntW(L"sound", L"TauntTry", 0, ini) == 0,
	      "taunts: the updater fetches the pack its signed list names once, checks it, unpacks it; the next start fetches nothing");

	/* 2. a version 2 whose file does not match: refused, the pack in stays, one try a day */
	unsigned char bad[32];
	char badsha[65];
	copy(bad, d, 32), bad[0] ^= 1;
	tz_hex(bad, badsha);
	tz_list(serve, 2, zn, badsha, 1);
	int r2 = taunts_update(), r2b = taunts_update();
	check(r2 == 4 && r2b == -1 && tp_version(gdir) == 1 && tz_is("ronfix\\taunts\\102.wav", "T102") &&
	          GetPrivateProfileIntW(L"sound", L"TauntTry", 0, ini) == 1000,
	      "taunts: a download that does not match the list is refused, the pack in stays; no second try that day");

	/* 3. the next day, a good version 2: in */
	test_day = 1001;
	tz_list(serve, 2, zn, sha, 1);
	int r3 = taunts_update();
	check(r3 == 0 && tp_version(gdir) == 2 && tp_count(gdir) == 3, "taunts: the next day the newer pack is fetched");

	/* 4. a list without IRoN's signature, the player's no, a pack of the player's own: nothing fetched */
	tz_list(serve, 3, zn, sha, 0);
	int r4 = taunts_update();
	tz_list(serve, 3, zn, sha, 1);
	WritePrivateProfileStringW(L"sound", L"Taunts", L"0", ini);
	int r5 = taunts_update();
	WritePrivateProfileStringW(L"sound", L"Taunts", NULL, ini);
	wjoin(p, MAX_PATH, gdir, L"ronfix\\taunts\\pack.txt", 0);
	DeleteFileW(p);
	int r6 = taunts_update();
	check(r4 == 2 && r5 == -1 && r6 == -1 && tp_version(gdir) == -1 && tp_count(gdir) == 3,
	      "taunts: a list without IRoN's signature, [sound] Taunts=0, a pack of the player's own: nothing fetched");

	CloseHandle(ulog);
	ulog = INVALID_HANDLE_VALUE;
	test_day = 0;
	tp_remove(gdir);
	static const WCHAR *const rm[] = { L"ronfix\\pending", L"ronfix", L"ronfix.ini", L"ronfix-update.log" };
	for (int i = 0; i < 4; i++) {
		wjoin(p, MAX_PATH, gdir, rm[i], 0);
		if (!DeleteFileW(p))
			RemoveDirectoryW(p);
	}
	RemoveDirectoryW(tdir);
	copy(gdir, gdir_was, sizeof gdir);
	wjoin(ini, MAX_PATH, gdir, L"ronfix.ini", 0);
}

#include "../report.h"
#include "../reportfacts.h"
#include "report_tests.c"
#include "art_tests.c"

__declspec(dllexport) int __stdcall run_update_tests(char *buf, int len)
{
	out = buf;
	out_left = len;
	fails = passes = 0;
	buf[0] = 0;
	test_names();
	test_manifest();
	test_signature();
	test_crashlist();
	test_update();
	{
		char w[120];
		wsprintfA(w, "(info) feed files still open in the test web server, waited 20 ms: %d time(s)\r\n", served_waits);
		say(w);
	}
	test_upload();
	test_graphics();
	test_cbp_clean();
	test_shortcuts();
	test_taunts_update();
	test_report();
	test_art_update();
	char b[80];
	wsprintfA(b, "updater: %d passed, %d failed\r\n", passes, fails);
	say(b);
	return fails;
}
