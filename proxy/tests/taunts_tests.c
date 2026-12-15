/* Unit tests for taunts.c (a taunt pack the player has himself, added to the game's list of taunts). Included by
 * thunk_test.c after soundpack_tests.c (sp_file). A scratch game folder in %TEMP%; the CreateFileW hook itself is not
 * put into this process (uis_cf_on is set as if it were), its handler is called directly. */

static int tt_next_calls;
static int tt_next(DWORD *sp)
{
	(void)sp;
	tt_next_calls++;
	return 0;
}
static int tt_count(const char *s, const char *pat)
{
	int n = 0, at;
	DWORD len = (DWORD)lstrlenA(s);
	while ((at = uis_find(s, len, pat)) >= 0)
		n++, s += at + 1, len -= (DWORD)at + 1;
	return n;
}
/* the path a read (or a write) of p ends up at; 1 = moved */
static int tt_open(const WCHAR *p, DWORD access, const WCHAR **to)
{
	struct uis_regs r;
	DWORD sp[8];
	zero(&r, sizeof r);
	sp[1] = (DWORD)p, sp[2] = access;
	uis_createfile_enter(&r, sp);
	*to = (const WCHAR *)sp[1];
	return sp[1] != (DWORD)p;
}

static void test_taunts(void)
{
	char saved_dir[MAX_PATH], base[MAX_PATH], p[MAX_PATH], ini[MAX_PATH];
	lstrcpyA(saved_dir, dir);
	GetTempPathA(MAX_PATH, base);
	lstrcatA(base, "ronfix_tnt_test\\");
	CreateDirectoryA(base, NULL);
	lstrcpyA(dir, base);
	wsprintfA(ini, "%sronfix.ini", base);
	uis_cf_more = 0, uis_cf_on = 1;

	/* 1. no pack: off, silent, no copy */
	cap_clear();
	int n0 = tnt_init(ini) == 0 && count_of("TAUNTS") == 0 && !uis_cf_more;

	/* 2. a pack: one that replaces a game entry (102), two new ones, one listed without its file, one number out of range,
	 * one listed twice; texts with XML's own characters, a letter outside ASCII and one too long */
	static const char head[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n<ROOT>\r\n  <TRACKS>\r\n    <SOUND file=\".\\a.wav\"/>--\r\n  </TRACKS>\r\n  <TAUNTS>";
	static const char one[] = "\r\n    <TAUNT index=\"1\" file=\".\\sounds\\taunts\\yes-3.wav\" id=\"\" volume=\"255\">\r\n      <STRING>Yes.</STRING>\r\n    </TAUNT>";
	static const char own[] = "\r\n    <TAUNT index=\"102\" file=\".\\sounds\\taunts\\no-2.wav\" id=\"NEED_FOOD\" volume=\"255\">\r\n      <STRING>No.</STRING>\r\n    </TAUNT>";
	static const char two[] = "\r\n    <TAUNT index=\"200\" file=\".\\sounds\\taunts\\keep.wav\" id=\"\" volume=\"255\">\r\n      <STRING>Keep.</STRING>\r\n    </TAUNT>";
	static const char tail[] = "\r\n  </TAUNTS>\r\n</ROOT>\r\n";
	static char game[2048], got[8192], want[8192], list[1024];
	lstrcpyA(game, head), lstrcatA(game, one), lstrcatA(game, own), lstrcatA(game, two), lstrcatA(game, tail);
	sp_file(base, "Data\\sound.xml", 1);
	wsprintfA(p, "%sData\\sound.xml", base);
	uis_write_file(p, game, (DWORD)lstrlenA(game));
	wsprintfA(p, "%sData\\sound.xml.7", base); /* German, the same entries */
	uis_write_file(p, game, (DWORD)lstrlenA(game));
	sp_file(base, "ronfix\\taunts\\102.wav", 8);
	sp_file(base, "ronfix\\taunts\\465.wav", 8);
	sp_file(base, "ronfix\\taunts\\999.wav", 8);
	sp_file(base, "ronfix\\taunts\\50.wav", 8);
	lstrcpyA(list, "102\tHaha & <so> on\r\n465\tYou\xE2\x80\x99re right\r\n465\tnot this one\r\n50\tthe game's own\r\n620\tno file\r\n999\t");
	for (int i = 0; i < 150; i++)
		lstrcatA(list, "x");
	wsprintfA(p, "%sronfix\\taunts\\taunts.txt", base);
	uis_write_file(p, list, (DWORD)lstrlenA(list));
	uis_cf_more = tt_next; /* the hook's user before us stays in the chain */
	cap_clear();
	int on = tnt_init(ini);
	int n1 = on == 1 && tnt_n == 3 && uis_cf_more == tnt_redirect &&
	         count_of("TAUNTS: 3 taunts from ronfix\\taunts added to the game's own 1 to 100, on this PC only (1 listed without their sound file") == 1;

	/* 3. the copy: the game's entries of other numbers and everything around them byte for byte, the pack's at the end */
	lstrcpyA(want, head), lstrcatA(want, one), lstrcatA(want, two);
	lstrcatA(want, "\r\n    <TAUNT index=\"102\" file=\".\\ronfix\\taunts\\102.wav\" id=\"\" volume=\"255\">\r\n      <STRING>Haha &amp; &lt;so&gt; on</STRING>\r\n    </TAUNT>");
	lstrcatA(want, "\r\n    <TAUNT index=\"465\" file=\".\\ronfix\\taunts\\465.wav\" id=\"\" volume=\"255\">\r\n      <STRING>You&#8217;re right</STRING>\r\n    </TAUNT>");
	lstrcatA(want, "\r\n    <TAUNT index=\"999\" file=\".\\ronfix\\taunts\\999.wav\" id=\"\" volume=\"255\">\r\n      <STRING>");
	for (int i = 0; i < TNT_TEXT; i++)
		lstrcatA(want, "x");
	lstrcatA(want, "</STRING>\r\n    </TAUNT>");
	lstrcatA(want, tail);
	int same = 1;
	for (int k = 0; k < 2; k++) {
		DWORD n = 0;
		wsprintfA(p, "%sronfix\\sound-ronfix.xml%s", base, k ? ".7" : "");
		char *c = (char *)uis_read_file(p, &n);
		got[0] = 0;
		if (c && n < sizeof got)
			lstrcpyA(got, c);
		if (c)
			HeapFree(GetProcessHeap(), 0, c);
		if (lstrcmpA(got, want))
			same = 0;
	}
	DWORD gn = 0;
	wsprintfA(p, "%sData\\sound.xml", base);
	char *g0 = (char *)uis_read_file(p, &gn);
	int n2 = same && tt_count(want, "<TAUNT ") == 5 && g0 && !lstrcmpA(g0, game); /* the game's own file as it was */
	if (g0)
		HeapFree(GetProcessHeap(), 0, g0);

	/* 4. the hook: reads of the game's list, by full path or relative, get the copy of that language; writes, a mod's
	 * list and other files do not */
	WCHAR gw[MAX_PATH], full[MAX_PATH], copy[MAX_PATH], copy7[MAX_PATH];
	const WCHAR *to;
	MultiByteToWideChar(CP_ACP, 0, base, -1, gw, MAX_PATH);
	wsprintfW(full, L"%lsDATA\\Sound.XML", gw);
	wsprintfW(copy, L"%lsronfix\\sound-ronfix.xml", gw);
	wsprintfW(copy7, L"%lsronfix\\sound-ronfix.xml.7", gw);
	cap_clear();
	tt_next_calls = 0;
	int n3 = tt_open(L"data\\sound.xml", GENERIC_READ, &to) && !lstrcmpW(to, copy);
	n3 = n3 && tt_open(full, GENERIC_READ, &to) && !lstrcmpW(to, copy);
	n3 = n3 && tt_open(L".\\Data/sound.xml.7", GENERIC_READ, &to) && !lstrcmpW(to, copy7);
	n3 = n3 && count_of("TAUNTS: the game read its sound list") == 1 && !tt_next_calls;
	n3 = n3 && !tt_open(L"data\\sound.xml.10", GENERIC_READ, &to);                  /* no such file in this game */
	n3 = n3 && !tt_open(L"data\\sound.xml", GENERIC_READ | GENERIC_WRITE, &to);     /* never for a write */
	n3 = n3 && !tt_open(L"data\\sound.xml.bak", GENERIC_READ, &to) && !tt_open(L"data\\soundtypes.xml", GENERIC_READ, &to);
	n3 = n3 && !tt_open(L"x", GENERIC_READ, &to) && !tt_open(L"", GENERIC_READ, &to) && count_of("another sound list") == 0;
	n3 = n3 && !tt_open(L"mods\\xdata\\sound.xml", GENERIC_READ, &to) && count_of("another sound list") == 0;
	n3 = n3 && !tt_open(L"D:\\mods\\some mod\\data\\sound.xml", GENERIC_READ, &to) &&
	     !tt_open(L"mods\\other\\data\\sound.xml", GENERIC_READ, &to) && count_of("another sound list (a mod's)") == 1;
	n3 = n3 && tt_next_calls == 9;

	/* 5. a list that is not built as expected (an entry without its end): off, nothing redirected */
	uis_cf_more = 0;
	lstrcpyA(got, head), lstrcatA(got, "\r\n    <TAUNT index=\"102\" file=\"a\">"), lstrcatA(got, tail);
	wsprintfA(p, "%sData\\sound.xml", base);
	uis_write_file(p, got, (DWORD)lstrlenA(got));
	wsprintfA(p, "%sData\\sound.xml.7", base);
	uis_write_file(p, "<ROOT></ROOT>", 13);
	cap_clear();
	int n4 = tnt_init(ini) == 0 && !uis_cf_more && count_of("TAUNTS: the pack is not used (4 listed, 1 without") == 1;
	uis_write_file(p, game, (DWORD)lstrlenA(game));

	/* 6. [sound] Taunts=0: off */
	WritePrivateProfileStringA("sound", "Taunts", "0", ini);
	cap_clear();
	int n5 = tnt_init(ini) == 0 && !uis_cf_more && count_of("TAUNTS") == 0;

	check(n0 && n1, "taunt pack: its clips 101 to 999 are taken, each number once, one without its file left out; no pack: silent");
	check(n2, "taunt pack: the copy of the game's list has the pack's entries in place of the same numbers, the rest byte for byte; "
	          "texts safe for XML and cut to length; the game's file untouched");
	check(n3, "taunt pack: reads of the game's list (each language) get the copy; writes, a mod's list and other files do not");
	check(n4 && n5, "taunt pack: an unexpected list or [sound] Taunts=0: off, the game reads its own");

	uis_cf_more = 0, uis_cf_on = 0, tnt_next = 0, tnt_n = 0, tnt_said = 0, tnt_other = 0;
	for (int k = 0; k < TNT_FILES; k++)
		tnt_xml[k][0] = 0;
	static const char *rm[] = {"ronfix\\taunts\\102.wav", "ronfix\\taunts\\465.wav", "ronfix\\taunts\\999.wav", "ronfix\\taunts\\50.wav",
	                           "ronfix\\taunts\\taunts.txt", "ronfix\\taunts", "ronfix\\sound-ronfix.xml", "ronfix\\sound-ronfix.xml.7",
	                           "ronfix", "Data\\sound.xml", "Data\\sound.xml.7", "Data", "ronfix.ini"};
	for (int i = 0; i < 13; i++) {
		wsprintfA(p, "%s%s", base, rm[i]);
		if (!DeleteFileA(p))
			RemoveDirectoryA(p);
	}
	RemoveDirectoryA(base);
	lstrcpyA(dir, saved_dir);
}
