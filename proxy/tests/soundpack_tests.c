/* Unit tests for soundpack.c (the IRoN sound pack read in place of the game's own sounds). Included by thunk_test.c
 * after uiscale_tests.c. A scratch game folder in %TEMP%; the CreateFileW hook itself is not put into this process
 * (uis_cf_on is set as if it were), its handler is called directly. */

static void sp_file(const char *base, const char *rel, int size)
{
	char p[MAX_PATH], d[MAX_PATH];
	wsprintfA(p, "%s%s", base, rel);
	lstrcpyA(d, p);
	for (int i = lstrlenA(d) - 1; i > 0; i--)
		if (d[i] == '\\') {
			d[i] = 0;
			break;
		}
	for (int i = (int)lstrlenA(base); d[i]; i++) /* the folders on the way */
		if (d[i] == '\\') {
			d[i] = 0;
			CreateDirectoryA(d, NULL);
			d[i] = '\\';
		}
	CreateDirectoryA(d, NULL);
	HANDLE h = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	char buf[64];
	for (int i = 0; i < 64; i++)
		buf[i] = (char)i;
	DWORD w;
	WriteFile(h, buf, (DWORD)size, &w, NULL);
	CloseHandle(h);
}

static void test_soundpack(void)
{
	char saved_dir[MAX_PATH], base[MAX_PATH], p[MAX_PATH], ini[MAX_PATH];
	lstrcpyA(saved_dir, dir);
	GetTempPathA(MAX_PATH, base);
	lstrcatA(base, "ronfix_spk_test\\");
	CreateDirectoryA(base, NULL);
	lstrcpyA(dir, base);
	wsprintfA(ini, "%sronfix.ini", base);

	/* 1. no pack: off, silent */
	cap_clear();
	int n0 = spk_init(ini) == 0 && count_of("SOUND pack") == 0 && !uis_cf_more;

	/* 2. a pack of four: one as the game has it, one in a sub folder, one whose game file differs (a mod), one missing */
	sp_file(base, "sounds\\cannon1.wav", 10);
	sp_file(base, "sounds\\tracks\\Waterloo.wav", 20);
	sp_file(base, "sounds\\explo6.wav", 30);
	sp_file(base, "sounds\\gone.wav", 5);
	sp_file(base, "ronfix\\sounds\\cannon1.wav", 40);
	sp_file(base, "ronfix\\sounds\\tracks\\Waterloo.wav", 50);
	sp_file(base, "ronfix\\sounds\\explo6.wav", 60);
	static const char idx[] = "cannon1.wav\t10\r\ntracks\\Waterloo.wav\t20\r\nexplo6.wav\t31\r\ngone.wav\t5\r\n";
	wsprintfA(p, "%sronfix\\sounds\\index.txt", base);
	uis_write_file(p, idx, sizeof idx - 1);
	uis_cf_on = 1; /* as if the hook were in */
	cap_clear();
	int on = spk_init(ini);
	int n1 = on == 1 && spk_n == 2 && uis_cf_more == spk_redirect &&
	         count_of("SOUND pack: 2 of 4 sounds from ronfix\\sounds (1 missing, 1 where the game's own file differs") == 1;

	/* 3. the handler: reads of the two the pack has, by full path or relative, any case, either slash */
	WCHAR g[MAX_PATH], a1[MAX_PATH], a2[] = L"sounds/TRACKS/waterloo.WAV", a3[] = L".\\sounds\\cannon1.wav", a4[MAX_PATH],
	      a5[] = L"sounds\\explo6.wav", a6[] = L"sounds\\cannon1.wav.bak", a7[] = L"C:\\elsewhere\\sounds\\cannon1.wav",
	      a8[] = L"Data\\help.xml";
	MultiByteToWideChar(CP_ACP, 0, base, -1, g, MAX_PATH);
	wsprintfW(a1, L"%lsSOUNDS\\Cannon1.wav", g);
	wsprintfW(a4, L"%lsronfix\\sounds\\cannon1.wav", g);
	struct uis_regs r;
	DWORD sp[8];
	zero(&r, sizeof r);
	const WCHAR *in[] = {a1, a2, a3, a5, a6, a7, a8};
	int want[] = {1, 1, 1, 0, 0, 0, 0};
	int ok = 1;
	cap_clear();
	for (int i = 0; i < 7; i++) {
		sp[1] = (DWORD)in[i], sp[2] = GENERIC_READ;
		uis_createfile_enter(&r, sp);
		int moved = sp[1] != (DWORD)in[i];
		if (moved != want[i])
			ok = 0;
		if (moved && i != 1 && lstrcmpiW((const WCHAR *)sp[1], a4))
			ok = 0;
	}
	sp[1] = (DWORD)a1, sp[2] = GENERIC_READ | GENERIC_WRITE; /* never for a write */
	uis_createfile_enter(&r, sp);
	int n2 = ok && sp[1] == (DWORD)a1 && count_of("SOUND pack: the game plays IRoN's sounds (first: sounds\\cannon1.wav)") == 1;

	/* 4. [sound] Pack=0: off */
	uis_cf_more = 0;
	WritePrivateProfileStringA("sound", "Pack", "0", ini);
	int n3 = spk_init(ini) == 0 && !uis_cf_more;

	check(n0 && n1 && n2 && n3, "sound pack: reads of game sounds the pack has go to ronfix\\sounds; modded or missing ones, "
	                            "writes, other files: as they are; no pack or Pack=0: off");

	uis_cf_more = 0, uis_cf_on = 0, spk_n = 0, spk_said = 0, spk_served = 0;
	static const char *rm[] = {"ronfix\\sounds\\tracks\\Waterloo.wav", "ronfix\\sounds\\cannon1.wav", "ronfix\\sounds\\explo6.wav",
	                           "ronfix\\sounds\\index.txt", "ronfix\\sounds\\tracks", "ronfix\\sounds", "ronfix",
	                           "sounds\\tracks\\Waterloo.wav", "sounds\\cannon1.wav", "sounds\\explo6.wav", "sounds\\gone.wav",
	                           "sounds\\tracks", "sounds", "ronfix.ini"};
	for (int i = 0; i < 14; i++) {
		wsprintfA(p, "%s%s", base, rm[i]);
		if (!DeleteFileA(p))
			RemoveDirectoryA(p);
	}
	RemoveDirectoryA(base);
	lstrcpyA(dir, saved_dir);
}
