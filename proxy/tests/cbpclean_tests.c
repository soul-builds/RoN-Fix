/* Unit tests for cbp_clean.h through the updater (cbp_once in update.c): the Community Balance Patch taken off the
 * PC. Included by update_tests.c. Everything happens in a scratch copy of what CBP's launcher leaves (RONFIX_TEST_GAME
 * \cbp), with LOCALAPPDATA and APPDATA pointed at scratch folders for the test. */

static WCHAR cbpt_g[MAX_PATH], cbpt_local[MAX_PATH], cbpt_roam[MAX_PATH];

static void cbpt_put(const WCHAR *base, const WCHAR *rel, const void *data, DWORD n)
{
	WCHAR p[MAX_PATH];
	wjoin(p, MAX_PATH, base, rel, 0);
	for (WCHAR *s = p + lstrlenW(base); *s; s++)
		if (*s == L'\\') {
			*s = 0;
			CreateDirectoryW(p, NULL);
			*s = L'\\';
		}
	write_file(p, data, n);
}
static void cbpt_puts(const WCHAR *base, const WCHAR *rel, const char *text) { cbpt_put(base, rel, text, lstrlenA(text)); }
static int cbpt_has(const WCHAR *base, const WCHAR *rel)
{
	WCHAR p[MAX_PATH];
	wjoin(p, MAX_PATH, base, rel, 0);
	return there(p);
}

/* a program's first 512 bytes: a .NET one (CBP's setup) has the CLR header's directory entry set */
static void cbpt_pe(const WCHAR *rel, int dotnet, char tag)
{
	static unsigned char b[512];
	zero(b, sizeof b);
	b[0] = 'M', b[1] = 'Z', b[0x3C] = 0x80;
	b[0x80] = 'P', b[0x81] = 'E';
	unsigned opt = 0x80 + 24;
	b[opt] = 0x0b, b[opt + 1] = 0x01; /* PE32 */
	if (dotnet)
		b[opt + 96 + 14 * 8 + 1] = 0x20; /* CLR header at 0x2000 */
	b[500] = (unsigned char)tag;
	cbpt_put(cbpt_g, rel, b, sizeof b);
}
static char cbpt_pe_tag(const WCHAR *rel)
{
	static unsigned char b[512];
	WCHAR p[MAX_PATH];
	wjoin(p, MAX_PATH, cbpt_g, rel, 0);
	return read_file(p, b, sizeof b) == sizeof b ? (char)b[500] : 0;
}

/* the game's mod list, UTF-16 as the game writes it */
static void cbpt_modlist(void)
{
	static const WCHAR t[] = L"ID          MOD NAME                                   PRIORITY   ENABLED   LOCAL   TIMESTAMP   TIMESTAMP2   AUTHOR              WORKSHOP ID\r\n"
	                         L" 0          \"Community Balance/Bugfix Patch (CBP)\"     1          Yes       No      0           0            76561198000000007   2287791153          \r\n"
	                         L" 1          \"Some Other Mod\"                           2          Yes       No      0           0            76561198000000001   1111111111\r\n";
	cbpt_put(cbpt_g, L"mods\\mod-status.txt", t, sizeof t - sizeof(WCHAR));
}
static int cbpt_modlist_is(const WCHAR *row0_enabled, const WCHAR *row1_enabled)
{
	static WCHAR b[2048];
	WCHAR p[MAX_PATH];
	wjoin(p, MAX_PATH, cbpt_g, L"mods\\mod-status.txt", 0);
	DWORD n = read_file(p, b, sizeof b - 2);
	if (n == (DWORD)-1)
		return 0;
	b[n / 2] = 0;
	/* rows 1 and 2: their 4th token (the enabled column; the quoted name is one token) and the 3 characters there */
	int row = 0, line = 0, ok = 0;
	for (int i = 0; b[i] && line < 3; line++) {
		const WCHAR *want = line == 1 ? row0_enabled : line == 2 ? row1_enabled : 0;
		int tok = 0;
		while (b[i] && b[i] != L'\n') {
			while (b[i] == L' ')
				i++;
			if (!b[i] || b[i] == L'\n' || b[i] == L'\r')
				break;
			if (tok == 3 && want) {
				int k = 0;
				while (want[k] && b[i + k] == want[k])
					k++;
				ok += !want[k];
			}
			if (b[i] == L'"') {
				i++;
				while (b[i] && b[i] != L'"')
					i++;
				if (b[i])
					i++;
			} else
				while (b[i] && b[i] != L' ' && b[i] != L'\r' && b[i] != L'\n')
					i++;
			tok++;
		}
		while (b[i] && b[i] != L'\n')
			i++;
		if (b[i])
			i++;
		row += want != 0;
	}
	return row == 2 && ok == 2;
}

static void test_cbp_clean(void)
{
	static WCHAR p[MAX_PATH], local_was[MAX_PATH], roam_was[MAX_PATH], gdir_was[MAX_PATH], log_was[MAX_PATH];
	static const char marked[] = "<?xml version=\"1.0\"?>\r\n<ROOT>\r\n<!-- CBP Alpha 11 -->\r\n</ROOT>\r\n";
	static const char clean[] = "<?xml version=\"1.0\"?>\r\n<ROOT>\r\n<!-- the game's own -->\r\n</ROOT>\r\n";
	static const char clean2[] = "<?xml version=\"1.0\"?>\r\n<ROOT>\r\n<!-- the game's rules -->\r\n</ROOT>\r\n";
	struct cbp_result r;
	DWORD mark;
	if (!game[0] && !GetEnvironmentVariableW(L"RONFIX_TEST_GAME", game, MAX_PATH)) {
		check(0, "cbp: RONFIX_TEST_GAME not set (run via tools/run-thunk-tests.ps1)");
		return;
	}
	wjoin(cbpt_g, MAX_PATH, game, L"\\cbp\\", 0);
	wjoin(cbpt_local, MAX_PATH, game, L"\\cbp-local\\", 0);
	wjoin(cbpt_roam, MAX_PATH, game, L"\\cbp-roam\\", 0);
	CreateDirectoryW(cbpt_g, NULL), CreateDirectoryW(cbpt_local, NULL), CreateDirectoryW(cbpt_roam, NULL);
	if (!GetEnvironmentVariableW(L"LOCALAPPDATA", local_was, MAX_PATH))
		local_was[0] = 0;
	if (!GetEnvironmentVariableW(L"APPDATA", roam_was, MAX_PATH))
		roam_was[0] = 0;
	SetEnvironmentVariableW(L"LOCALAPPDATA", cbpt_local);
	SetEnvironmentVariableW(L"APPDATA", cbpt_roam);
	copy(gdir_was, gdir, sizeof gdir);
	copy(log_was, gfx_log, sizeof gfx_log);
	copy(gdir, cbpt_g, sizeof gdir);
	wjoin(gfx_log, MAX_PATH, game, L"\\cbp-update.log", 0);
	ulog = CreateFileW(gfx_log, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);

	/* 0. a game folder without CBP: nothing touched, nothing logged */
	cbpt_puts(cbpt_g, L"riseofnations.exe", "the game");
	cbpt_pe(L"patriots.exe", 0, 'G');
	cbpt_puts(cbpt_g, L"Data\\rules.xml", clean2);
	mark = GetFileSize(ulog, NULL);
	r = cbp_once();
	check(!r.files && !r.dirs && !r.restored && !r.modlist && !r.profile && !r.left && !r.busy && GetFileSize(ulog, NULL) == mark &&
	          cbpt_pe_tag(L"patriots.exe") == 'G' && file_is(cbpt_g, L"Data\\rules.xml", clean2),
	      "cbp: a game folder without CBP: nothing is touched and nothing is logged");

	/* 1. what CBP's launcher leaves behind */
	cbpt_pe(L"patriots.exe", 1, 'C');            /* CBP's setup in the launcher's place */
	cbpt_pe(L"patriots.exe (original)", 0, 'G'); /* the game's launcher, kept by CBP */
	cbpt_puts(cbpt_g, L"CBPLauncher.exe", "cbp"), cbpt_puts(cbpt_g, L"CBPLauncher.exeold", "cbp");
	cbpt_puts(cbpt_g, L"CBPSetupGUI.exe", "cbp"), cbpt_puts(cbpt_g, L"CBP.delta", "cbp"), cbpt_puts(cbpt_g, L"CBPPR4.delta", "cbp");
	cbpt_puts(cbpt_g, L"riseofnations_CBP.exe", "cbp"), cbpt_puts(cbpt_g, L"riseofnations_CBPa10.exe", "cbp");
	cbpt_puts(cbpt_g, L"CBP_merged_intro1.wmv", "cbp"), cbpt_puts(cbpt_g, L"version.txt", "2.11.00.00");
	cbpt_puts(cbpt_g, L"readme.txt", "the player's own");
	cbpt_puts(cbpt_g, L"Data\\CBPa11_help.xml", marked), cbpt_puts(cbpt_g, L"Data\\CBPa11_unitrules.xml", marked);
	cbpt_puts(cbpt_g, L"Data\\help.xml", marked), cbpt_puts(cbpt_g, L"CBP\\Original files\\help.xml", clean);
	cbpt_puts(cbpt_g, L"Data\\unitrules.xml", marked); /* CBP's, with no backup */
	cbpt_puts(cbpt_g, L"conquest\\CTW_World_Map_01.xml", marked);
	cbpt_puts(cbpt_g, L"CBP\\Original files\\conquest\\CTW_World_Map_01.xml", clean);
	cbpt_puts(cbpt_g, L"conquest\\Napoleon\\napoleon_post_turn.bhs", "// script\r\n// CBP v1\r\nrun();\r\n");
	cbpt_puts(cbpt_g, L"CBP\\Original files\\conquest\\Napoleon\\napoleon_post_turn.bhs", "// script\r\n// game\r\nrun();\r\n");
	cbpt_puts(cbpt_g, L"art\\CBP_icon.tga", "cbp"), cbpt_puts(cbpt_g, L"art\\keep.tga", "the game's");
	cbpt_puts(cbpt_g, L"mods\\Community Balance Patch\\version.txt", "1.0");
	cbpt_puts(cbpt_g, L"mods\\Unloaded Mods\\Community Balance Patch\\Data\\x.xml", "cbp");
	cbpt_puts(cbpt_g, L"mods\\Unloaded Mods\\CBP Archive\\Community Balance Patch (1.0)\\Data\\y.xml", "cbp");
	cbpt_puts(cbpt_g, L"mods\\OtherMod\\z.txt", "another mod");
	cbpt_modlist();
	cbpt_puts(cbpt_g, L"CBP\\logs\\cbplauncher.2026-08-19.log", "log"), cbpt_puts(cbpt_g, L"CBP\\version.txt", "2.11.00.00");
	cbpt_puts(cbpt_local, L"MHLoppy\\CBPLauncher.exe_Url_abc\\0.6.9.5\\user.config", "cbp");
	cbpt_puts(cbpt_local, L"MHLoppy\\patriots.exe_Url_def\\0.6.9.0\\user.config", "cbp");
	cbpt_puts(cbpt_local, L"MHLoppy\\OtherTool.exe_Url_ghi\\1.0\\user.config", "another program of the author");
	cbpt_puts(cbpt_roam, L"Microsoft Games\\Rise of Nations\\PlayerProfile\\Me.dat",
	          "<?xml version=\"1.0\"?>\r\n<ROOT><GAMESPY><LAST_GAME_NAME>#ICON169 #ICON170 my room #ICON1</LAST_GAME_NAME></GAMESPY>"
	          "<OTHER>#ICON169</OTHER></ROOT>\r\n");
	mark = GetFileSize(ulog, NULL);
	r = cbp_once();
	check(cbpt_pe_tag(L"patriots.exe") == 'G' && !cbpt_has(cbpt_g, L"patriots.exe (original)"),
	      "cbp: CBP's setup in the launcher's place goes, the game's own launcher comes back from CBP's copy");
	check(!cbpt_has(cbpt_g, L"CBPLauncher.exe") && !cbpt_has(cbpt_g, L"CBPLauncher.exeold") && !cbpt_has(cbpt_g, L"CBPSetupGUI.exe") &&
	          !cbpt_has(cbpt_g, L"CBP.delta") && !cbpt_has(cbpt_g, L"CBPPR4.delta") && !cbpt_has(cbpt_g, L"riseofnations_CBP.exe") &&
	          !cbpt_has(cbpt_g, L"riseofnations_CBPa10.exe") && !cbpt_has(cbpt_g, L"CBP_merged_intro1.wmv") && !cbpt_has(cbpt_g, L"version.txt"),
	      "cbp: its exes, patches, launcher, setup, film and version file go from the game folder");
	check(file_is(cbpt_g, L"riseofnations.exe", "the game") && file_is(cbpt_g, L"readme.txt", "the player's own") &&
	          file_is(cbpt_g, L"Data\\rules.xml", clean2) && file_is(cbpt_g, L"art\\keep.tga", "the game's") &&
	          file_is(cbpt_g, L"mods\\OtherMod\\z.txt", "another mod"),
	      "cbp: the game's files, the player's own and another mod are left alone");
	check(!cbpt_has(cbpt_g, L"Data\\CBPa11_help.xml") && !cbpt_has(cbpt_g, L"Data\\CBPa11_unitrules.xml") && !cbpt_has(cbpt_g, L"art\\CBP_icon.tga"),
	      "cbp: its rules in Data and its files in the game's other folders go");
	check(file_is(cbpt_g, L"Data\\help.xml", clean) && file_is(cbpt_g, L"conquest\\CTW_World_Map_01.xml", clean) &&
	          file_is(cbpt_g, L"conquest\\Napoleon\\napoleon_post_turn.bhs", "// script\r\n// game\r\nrun();\r\n"),
	      "cbp: the data and conquest files CBP wrote over come back from its backups (its mark on line 3, line 2 of a .bhs)");
	check(r.left == 1 && file_is(cbpt_g, L"Data\\unitrules.xml", marked) && cbpt_has(cbpt_g, L"CBP\\Original files\\help.xml") &&
	          logged(mark, "could not be put back"),
	      "cbp: a file CBP changed without a clean backup stays and is reported, and CBP's folder with its backups is kept");
	check(!cbpt_has(cbpt_g, L"mods\\Community Balance Patch") && !cbpt_has(cbpt_g, L"mods\\Unloaded Mods"),
	      "cbp: its mod folders go (mods\\Community Balance Patch, mods\\Unloaded Mods\\..., the empty Unloaded Mods)");
	check(cbpt_modlist_is(L"No ", L"Yes") && r.modlist == 1, "cbp: its row of the game's mod list is switched off, another mod's is not");
	check(!cbpt_has(cbpt_local, L"MHLoppy\\CBPLauncher.exe_Url_abc") && !cbpt_has(cbpt_local, L"MHLoppy\\patriots.exe_Url_def") &&
	          file_is(cbpt_local, L"MHLoppy\\OtherTool.exe_Url_ghi\\1.0\\user.config", "another program of the author"),
	      "cbp: its programs' settings in %LOCALAPPDATA%\\MHLoppy go, another program's stay (and so does MHLoppy)");
	check(r.profile == 2 &&
	          file_is(cbpt_roam, L"Microsoft Games\\Rise of Nations\\PlayerProfile\\Me.dat",
	                  "<?xml version=\"1.0\"?>\r\n<ROOT><GAMESPY><LAST_GAME_NAME>my room #ICON1</LAST_GAME_NAME></GAMESPY>"
	                  "<OTHER>#ICON169</OTHER></ROOT>\r\n"),
	      "cbp: its two icons leave the last game name, nothing else in the profile changes");
	check(logged(mark, "taken off this PC") && r.restored == 4 && !r.busy, "cbp: what was done is logged");

	/* 2. the clean backup turns up (or Steam put the file back): it comes back, and CBP's folder goes */
	cbpt_puts(cbpt_g, L"CBP\\Original files\\unitrules.xml", clean2);
	r = cbp_once();
	check(r.restored == 1 && !r.left && file_is(cbpt_g, L"Data\\unitrules.xml", clean2) && !cbpt_has(cbpt_g, L"CBP"),
	      "cbp: once no game file needs CBP's backups, its folder goes");
	mark = GetFileSize(ulog, NULL);
	r = cbp_once();
	check(!r.files && !r.dirs && !r.restored && !r.modlist && !r.profile && !r.left && GetFileSize(ulog, NULL) == mark,
	      "cbp: once removed, later starts do nothing and log nothing");

	/* 3. the launcher: the game's own in place with CBP's copy beside it; CBP's setup with no copy of the game's */
	cbpt_pe(L"patriots.exe (original)", 0, 'O');
	r = cbp_once();
	check(r.files == 1 && cbpt_pe_tag(L"patriots.exe") == 'G' && !cbpt_has(cbpt_g, L"patriots.exe (original)"),
	      "cbp: with the game's own launcher in place, CBP's copy of it goes");
	cbpt_pe(L"patriots.exe", 1, 'C');
	r = cbp_once();
	check(r.left == 1 && cbpt_pe_tag(L"patriots.exe") == 'C', "cbp: CBP's setup with no copy of the game's launcher: left, and reported");
	cbpt_pe(L"patriots.exe", 0, 'G');

	CloseHandle(ulog);
	ulog = INVALID_HANDLE_VALUE;
	copy(gdir, gdir_was, sizeof gdir);
	copy(gfx_log, log_was, sizeof gfx_log);
	SetEnvironmentVariableW(L"LOCALAPPDATA", local_was[0] ? local_was : NULL);
	SetEnvironmentVariableW(L"APPDATA", roam_was[0] ? roam_was : NULL);
	(void)p;
}
