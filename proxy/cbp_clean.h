/* The Community Balance Patch (CBP, by MHLoppy; Steam Workshop item 2287791153) taken off the player's PC. The user,
 * 2026-12-20: "every IRoN installation must systematically remove CBP related stuff from the installer's pc", chosen:
 * unsubscribe and clean up, for every player (no box, no switch). Shared by three callers, so the rules cannot drift:
 *   setup/setup.c     on every Install (the game is not running): all of it, and the Workshop folder
 *   proxy/update.c    at every game start, for players who only ever update: all but the Workshop folder
 *   proxy/cbpremove.c the core: the game's mod list at process start, and the Workshop subscription through Steam
 * The subscription is the part that makes it stick: Steam downloads a subscribed item again, so only the core (which
 * runs where Steam is set up) can end it; Steam then deletes the item's files itself.
 *
 * What CBP puts on a PC (its launcher's source, MHLoppy/CBP-Launcher, MainCode.cs, read 2026-12-20; reverse/cbp-removal.md):
 *   - the game's launcher patriots.exe replaced by CBP's own setup (a .NET program), the original kept as
 *     "patriots.exe (original)"
 *   - riseofnations_CBP*.exe (the game's exe with CBP's code patches, made from CBP*.delta), CBPLauncher.exe(old),
 *     CBPSetup*.exe, CBP_merged_intro*.wmv and its version.txt in the game folder (its whole mod folder is copied there)
 *   - Data\CBP*.xml (CBP's rules, read by its own exe), and older versions overwrote some Data files and three conquest
 *     files with CBP's (marked on line 3, or line 2 of a .bhs), keeping the game's in CBP\Original files
 *   - CBP\ (backups, logs, notes), mods\Community Balance Patch, mods\Unloaded Mods\Community Balance Patch and
 *     mods\Unloaded Mods\CBP Archive
 *   - "#ICON169" / "#ICON170" in the last game name of the player's profile, and .NET settings in %LOCALAPPDATA%\MHLoppy
 * Only those names are touched: nothing of the game's own, of IRoN's or of another mod. A game file CBP changed is put
 * back from CBP's own backup when that backup is clean; otherwise it stays as it is and the result says so (Steam's
 * check of the game's files puts it back), and CBP\ is kept for as long as such a file is left.
 * No CRT (the updater and the core are built -nostdlib). Everything here is cbp_. */
#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)

#define CBP_ITEM 2287791153ull    /* CBP on the Steam Workshop */
#define CBP_ITEM_PR 2528425253ull /* its pre-release item */
#define CBP_MODLIST_MAX (256 * 1024)

struct cbp_result {
	int files;    /* CBP's files deleted */
	int dirs;     /* CBP's folders deleted, each with all in it */
	int restored; /* game files put back from CBP's backups (the launcher, data, conquest) */
	int modlist;  /* rows of the game's mod list switched off */
	int profile;  /* CBP's icons taken out of the player's last game name */
	int left;     /* game files CBP changed that could not be put back: Steam's file check restores them */
	int busy;     /* things in use that could not go now: tried again next time */
};

static __attribute__((unused)) int cbp_len(const WCHAR *s)
{
	int n = 0;
	while (s[n])
		n++;
	return n;
}

/* dst = dir + '\' + rel (one backslash between them); 0 if it does not fit in MAX_PATH */
static __attribute__((unused)) int cbp_path(WCHAR *dst, const WCHAR *dir, const WCHAR *rel)
{
	int n = 0;
	for (const WCHAR *s = dir; *s; s++) {
		if (n + 2 >= MAX_PATH)
			return 0;
		dst[n++] = *s;
	}
	if (n && dst[n - 1] != L'\\' && dst[n - 1] != L'/' && rel[0])
		dst[n++] = L'\\';
	for (const WCHAR *s = rel; *s; s++) {
		if (n + 1 >= MAX_PATH)
			return 0;
		dst[n++] = *s;
	}
	dst[n] = 0;
	return 1;
}

static __attribute__((unused)) int cbp_exists(const WCHAR *p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }
static __attribute__((unused)) int cbp_is_dir(const WCHAR *p)
{
	DWORD a = GetFileAttributesW(p);
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static __attribute__((unused)) WCHAR cbp_low(WCHAR c) { return c >= L'A' && c <= L'Z' ? c + 32 : c; }

/* s starts with p, ASCII letters in any case */
static __attribute__((unused)) int cbp_starts(const WCHAR *s, const WCHAR *p)
{
	while (*p)
		if (cbp_low(*s++) != cbp_low(*p++))
			return 0;
	return 1;
}

static __attribute__((unused)) int cbp_ieq(const WCHAR *a, const WCHAR *b)
{
	while (*a && cbp_low(*a) == cbp_low(*b))
		a++, b++;
	return cbp_low(*a) == cbp_low(*b);
}

/* s contains p (ASCII letters in any case) */
static __attribute__((unused)) int cbp_has(const WCHAR *s, const WCHAR *p)
{
	for (; *s; s++)
		if (cbp_starts(s, p))
			return 1;
	return 0;
}

/* the first cap bytes of a file; -1 = cannot be read */
static __attribute__((unused)) int cbp_read(const WCHAR *p, void *buf, DWORD cap)
{
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	DWORD got = 0;
	if (f == INVALID_HANDLE_VALUE)
		return -1;
	int ok = ReadFile(f, buf, cap, &got, NULL);
	CloseHandle(f);
	return ok ? (int)got : -1;
}

static __attribute__((unused)) void cbp_del(const WCHAR *p, struct cbp_result *r)
{
	SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
	if (DeleteFileW(p))
		r->files++;
	else if (cbp_exists(p))
		r->busy++;
}

/* deletes a folder with everything in it; 1 = gone. Links are not followed (a junction is removed, not its target). */
static __attribute__((unused)) int cbp_rmtree_in(WCHAR *p, int depth, struct cbp_result *r)
{
	WIN32_FIND_DATAW fd;
	int n = cbp_len(p);
	DWORD a = GetFileAttributesW(p);
	if (a == INVALID_FILE_ATTRIBUTES)
		return 1;
	if (!(a & FILE_ATTRIBUTE_REPARSE_POINT) && depth < 24 && n + 3 < MAX_PATH) {
		p[n] = L'\\', p[n + 1] = L'*', p[n + 2] = 0;
		HANDLE h = FindFirstFileW(p, &fd);
		p[n] = 0;
		if (h != INVALID_HANDLE_VALUE) {
			do {
				const WCHAR *c = fd.cFileName;
				if (c[0] == L'.' && (!c[1] || (c[1] == L'.' && !c[2])))
					continue;
				int k = cbp_len(c);
				if (n + 1 + k + 1 >= MAX_PATH) {
					r->busy++;
					continue;
				}
				p[n] = L'\\';
				for (int i = 0; i <= k; i++)
					p[n + 1 + i] = c[i];
				if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
					cbp_rmtree_in(p, depth + 1, r);
				else {
					SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
					if (!DeleteFileW(p))
						r->busy++;
				}
				p[n] = 0;
			} while (FindNextFileW(h, &fd));
			FindClose(h);
		}
	}
	SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
	return RemoveDirectoryW(p) || !cbp_exists(p);
}

static __attribute__((unused)) void cbp_rmtree(const WCHAR *dir, const WCHAR *rel, struct cbp_result *r)
{
	WCHAR p[MAX_PATH];
	if (!cbp_path(p, dir, rel) || !cbp_is_dir(p))
		return;
	if (cbp_rmtree_in(p, 0, r))
		r->dirs++;
	else
		r->busy++;
}

/* 1 = a .NET program (CBP's setup in the launcher's place), 0 = a native one (the game's own), -1 = not a program */
static __attribute__((unused)) int cbp_dotnet(const WCHAR *p)
{
	static unsigned char h[4096];
	int n = cbp_read(p, h, sizeof h);
	if (n < 0x40 || h[0] != 'M' || h[1] != 'Z')
		return -1;
	DWORD pe = h[0x3C] | h[0x3D] << 8 | h[0x3E] << 16 | (DWORD)h[0x3F] << 24;
	if (pe > (DWORD)n - 24 - 2 || h[pe] != 'P' || h[pe + 1] != 'E' || h[pe + 2] || h[pe + 3])
		return -1;
	DWORD opt = pe + 24, magic = h[opt] | h[opt + 1] << 8;
	DWORD dirs = opt + (magic == 0x20b ? 112 : 96), clr = dirs + 14 * 8; /* the CLR header's directory entry */
	if ((magic != 0x10b && magic != 0x20b) || clr + 8 > (DWORD)n)
		return -1;
	DWORD rva = h[clr] | h[clr + 1] << 8 | h[clr + 2] << 16 | (DWORD)h[clr + 3] << 24;
	return rva != 0;
}

/* CBP's own mark on a file it wrote (its launcher's CheckIfCBPFile): "CBP" from character 5 of line 3 ("<!-- CBP"),
 * or from character 3 of line 2 in a .bhs script. 1 = CBP's, 0 = not, -1 = cannot be read. */
static __attribute__((unused)) int cbp_marked(const WCHAR *p, int bhs)
{
	static char b[2048];
	int n = cbp_read(p, b, sizeof b - 1), line = 0, at = 0;
	if (n < 0)
		return -1;
	int want = bhs ? 1 : 2, col = bhs ? 3 : 5;
	for (int i = 0; i < n; i++) {
		if (b[i] == '\n') {
			line++, at = i + 1;
			continue;
		}
		if (line == want)
			return i == at && i + col + 3 <= n && b[i + col] == 'C' && b[i + col + 1] == 'B' && b[i + col + 2] == 'P';
	}
	return 0;
}

/* a game file CBP changed: put back from CBP's backup when that one is not CBP's too */
static __attribute__((unused)) void cbp_restore(const WCHAR *cur, const WCHAR *backup, int bhs, struct cbp_result *r)
{
	if (cbp_marked(cur, bhs) != 1)
		return;
	if (cbp_exists(backup) && cbp_marked(backup, bhs) == 0) {
		SetFileAttributesW(cur, FILE_ATTRIBUTE_NORMAL);
		if (CopyFileW(backup, cur, FALSE)) {
			r->restored++;
			return;
		}
	}
	r->left++;
}

/* the files of one folder whose names start with CBP (or a given prefix), files only */
static __attribute__((unused)) void cbp_del_glob(const WCHAR *dir, const WCHAR *rel_glob, struct cbp_result *r)
{
	WCHAR p[MAX_PATH], f[MAX_PATH];
	WIN32_FIND_DATAW fd;
	if (!cbp_path(p, dir, rel_glob))
		return;
	HANDLE h = FindFirstFileW(p, &fd);
	if (h == INVALID_HANDLE_VALUE)
		return;
	int cut = cbp_len(p);
	while (cut > 0 && p[cut - 1] != L'\\')
		cut--;
	p[cut] = 0;
	do {
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			continue;
		if (cbp_path(f, p, fd.cFileName))
			cbp_del(f, r);
	} while (FindNextFileW(h, &fd));
	FindClose(h);
}

/* The game's mod list (mods\mod-status.txt, UTF-16 without a byte order mark, one row per mod: id, "name", priority,
 * enabled Yes/No, local Yes/No, two times, author, Workshop id; read by the game at start, C_load_mod_status_file
 * 0x00A244E0, as tokens between spaces). CBP's rows (its Workshop ids, or its name) get "No " for "Yes" in the enabled
 * column, the same width, so the game loads it no more. Returns the rows switched off; 0 = none (or no list). */
static __attribute__((unused)) int cbp_modlist_off(const WCHAR *g)
{
	static WCHAR buf[CBP_MODLIST_MAX / 2 + 1];
	WCHAR p[MAX_PATH], tmp[MAX_PATH];
	if (!cbp_path(p, g, L"mods\\mod-status.txt") || !cbp_path(tmp, g, L"mods\\mod-status.ronfix-tmp"))
		return 0;
	int n = cbp_read(p, buf, CBP_MODLIST_MAX);
	if (n <= 0 || n >= CBP_MODLIST_MAX)
		return 0;
	int len = n / 2, changed = 0;
	buf[len] = 0;
	for (int s = 0; s < len;) {
		int e = s;
		while (e < len && buf[e] != L'\n')
			e++;
		/* the tokens of this row: [s, e) */
		int tok = 0, en = -1, i = s, cbp = 0;
		WCHAR id[24];
		id[0] = 0;
		while (i < e) {
			while (i < e && (buf[i] == L' ' || buf[i] == L'\t' || buf[i] == L'\r'))
				i++;
			if (i >= e)
				break;
			int t0 = i;
			if (buf[i] == L'"') {
				i++;
				while (i < e && buf[i] != L'"')
					i++;
				i++;
			} else
				while (i < e && buf[i] != L' ' && buf[i] != L'\t' && buf[i] != L'\r')
					i++;
			if (i > e)
				i = e;
			if (tok == 1) { /* the name */
				WCHAR save = buf[i];
				buf[i] = 0;
				cbp = cbp_has(buf + t0, L"Community Balance") || cbp_has(buf + t0, L"(CBP)");
				buf[i] = save;
			} else if (tok == 3)
				en = t0;
			else if (tok == 8 && i - t0 < 23) {
				for (int k = 0; k < i - t0; k++)
					id[k] = buf[t0 + k];
				id[i - t0] = 0;
			}
			tok++;
		}
		if (cbp_ieq(id, L"2287791153") || cbp_ieq(id, L"2528425253"))
			cbp = 1;
		if (cbp && en >= 0 && en + 3 <= e && buf[en] == L'Y' && buf[en + 1] == L'e' && buf[en + 2] == L's' &&
		    (en + 3 == e || buf[en + 3] == L' ' || buf[en + 3] == L'\t' || buf[en + 3] == L'\r')) {
			buf[en] = L'N', buf[en + 1] = L'o', buf[en + 2] = L' ';
			changed++;
		}
		s = e + 1;
	}
	if (!changed)
		return 0;
	HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD put = 0;
	int ok = f != INVALID_HANDLE_VALUE && WriteFile(f, buf, (DWORD)len * 2, &put, NULL) && put == (DWORD)len * 2;
	if (f != INVALID_HANDLE_VALUE)
		CloseHandle(f);
	if (!ok || !MoveFileExW(tmp, p, MOVEFILE_REPLACE_EXISTING)) {
		DeleteFileW(tmp);
		return 0;
	}
	return changed;
}

/* the root's version.txt is CBP's when it holds nothing but a version number: the game has no such file and never
 * reads one (no "version.txt" in riseofnations.exe or patriots.exe); CBP's mod folder, copied into the game folder,
 * brings it */
static __attribute__((unused)) int cbp_version_file(const WCHAR *p)
{
	char b[40];
	int n = cbp_read(p, b, sizeof b), digits = 0;
	if (n < 3 || n >= (int)sizeof b)
		return 0;
	for (int i = 0; i < n; i++) {
		char c = b[i];
		if (c >= '0' && c <= '9')
			digits++;
		else if (c != '.' && c != '\r' && c != '\n' && c != ' ')
			return 0;
	}
	return digits >= 2;
}

/* The game's launcher: CBP's setup (a .NET program) in its place goes, the game's own comes back from CBP's
 * "patriots.exe (original)". When the game's own launcher is in place, CBP's copy of it goes. */
static __attribute__((unused)) void cbp_launcher(const WCHAR *g, struct cbp_result *r)
{
	WCHAR exe[MAX_PATH], orig[MAX_PATH];
	if (!cbp_path(exe, g, L"patriots.exe") || !cbp_path(orig, g, L"patriots.exe (original)"))
		return;
	int now = cbp_dotnet(exe), have = cbp_exists(orig);
	if (now == 1) {
		if (have && cbp_dotnet(orig) == 0) {
			SetFileAttributesW(exe, FILE_ATTRIBUTE_NORMAL);
			if (MoveFileExW(orig, exe, MOVEFILE_REPLACE_EXISTING))
				r->restored++;
			else
				r->busy++; /* CBP's setup is running: next time */
		} else
			r->left++; /* no clean original: Steam's file check puts it back */
	} else if (now == 0 && have && cbp_dotnet(orig) != 1)
		cbp_del(orig, r);
	else if (now == -1 && !cbp_exists(exe) && have && cbp_dotnet(orig) == 0 && MoveFileExW(orig, exe, 0))
		r->restored++; /* CBP took the launcher away and left only its copy */
}

/* Everything of CBP in the game folder g (see the top). The Workshop folder is not touched here. */
static __attribute__((unused)) void cbp_clean_game(const WCHAR *g, struct cbp_result *r)
{
	static WCHAR p[MAX_PATH], b[MAX_PATH], name[MAX_PATH];
	static const WCHAR *const conquest[][2] = {
		{ L"conquest\\CTW_Napoleon_Map_01.xml", L"CBP\\Original files\\conquest\\CTW_Napoleon_Map_01.xml" },
		{ L"conquest\\CTW_World_Map_01.xml", L"CBP\\Original files\\conquest\\CTW_World_Map_01.xml" },
		{ L"conquest\\Napoleon\\napoleon_post_turn.bhs", L"CBP\\Original files\\conquest\\Napoleon\\napoleon_post_turn.bhs" },
	};
	static const WCHAR *const trees[] = { L"mods\\Community Balance Patch", L"mods\\Unloaded Mods\\Community Balance Patch",
		                              L"mods\\Unloaded Mods\\CBP Archive" };
	WIN32_FIND_DATAW fd;
	cbp_launcher(g, r);
	/* the game's data and conquest files CBP wrote over (older versions), from CBP's backups */
	if (cbp_path(p, g, L"Data\\*.xml")) {
		HANDLE h = FindFirstFileW(p, &fd);
		if (h != INVALID_HANDLE_VALUE) {
			do {
				if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || cbp_starts(fd.cFileName, L"CBP"))
					continue;
				if (!cbp_path(name, L"Data", fd.cFileName) || !cbp_path(p, g, name) || !cbp_path(name, L"CBP\\Original files", fd.cFileName) ||
				    !cbp_path(b, g, name))
					continue;
				cbp_restore(p, b, 0, r);
			} while (FindNextFileW(h, &fd));
			FindClose(h);
		}
	}
	for (int k = 0; k < 3; k++)
		if (cbp_path(p, g, conquest[k][0]) && cbp_path(b, g, conquest[k][1]))
			cbp_restore(p, b, k == 2, r);
	/* CBP's own files: its exes, patches, launcher and setup, intro films, version file; its rules in Data and
	 * anything named CBP* in the game's other folders */
	cbp_del_glob(g, L"CBP*", r);
	cbp_del_glob(g, L"riseofnations_CBP*", r);
	if (cbp_path(p, g, L"version.txt") && cbp_version_file(p))
		cbp_del(p, r);
	cbp_del_glob(g, L"Data\\CBP*", r);
	cbp_del_glob(g, L"art\\CBP*", r);
	cbp_del_glob(g, L"conquest\\CBP*", r);
	cbp_del_glob(g, L"scenario\\CBP*", r);
	/* its folders; CBP\ (its backups) only once no game file is left that needs them */
	for (int k = 0; k < 3; k++)
		cbp_rmtree(g, trees[k], r);
	if (cbp_path(p, g, L"mods\\Unloaded Mods"))
		RemoveDirectoryW(p); /* only if empty */
	if (!r->left)
		cbp_rmtree(g, L"CBP", r);
	r->modlist += cbp_modlist_off(g);
}

/* CBP's icons in the player's last game name (its launcher adds #ICON169 / #ICON170 to <LAST_GAME_NAME> in
 * %APPDATA%\Microsoft Games\Rise of Nations\PlayerProfile\<name>.dat, XML): taken out, nothing else in the file changes */
static __attribute__((unused)) int cbp_profile_icons(const WCHAR *dat)
{
	static char buf[256 * 1024];
	WCHAR tmp[MAX_PATH];
	int n = cbp_read(dat, buf, sizeof buf);
	if (n <= 0 || n >= (int)sizeof buf || cbp_len(dat) + 12 >= MAX_PATH)
		return 0;
	static const char open[] = "<LAST_GAME_NAME>", close[] = "</LAST_GAME_NAME>";
	int a = -1, z = -1;
	for (int i = 0; i + 16 <= n && a < 0; i++) {
		int k = 0;
		while (k < 16 && buf[i + k] == open[k])
			k++;
		if (k == 16)
			a = i + 16;
	}
	for (int i = a; a >= 0 && i + 17 <= n && z < 0; i++) {
		int k = 0;
		while (k < 17 && buf[i + k] == close[k])
			k++;
		if (k == 17)
			z = i;
	}
	if (a < 0 || z < 0)
		return 0;
	int out = a, took = 0;
	for (int i = a; i < z;) {
		int icon = i + 8 <= z && buf[i] == '#' && buf[i + 1] == 'I' && buf[i + 2] == 'C' && buf[i + 3] == 'O' && buf[i + 4] == 'N' &&
		           buf[i + 5] == '1' && ((buf[i + 6] == '6' && buf[i + 7] == '9') || (buf[i + 6] == '7' && buf[i + 7] == '0'));
		if (icon) {
			i += 8;
			if (i < z && buf[i] == ' ')
				i++;
			took++;
			continue;
		}
		buf[out++] = buf[i++];
	}
	if (!took)
		return 0;
	int shift = z - out; /* the rest of the file moves up */
	for (int i = z; i < n; i++)
		buf[i - shift] = buf[i];
	n -= shift;
	int k = cbp_len(dat);
	for (int i = 0; i <= k; i++)
		tmp[i] = dat[i];
	const WCHAR *ext = L".ronfix-tmp";
	for (int i = 0; ext[i]; i++)
		tmp[k + i] = ext[i], tmp[k + i + 1] = 0;
	HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD put = 0;
	int ok = f != INVALID_HANDLE_VALUE && WriteFile(f, buf, (DWORD)n, &put, NULL) && put == (DWORD)n;
	if (f != INVALID_HANDLE_VALUE)
		CloseHandle(f);
	if (!ok || !MoveFileExW(tmp, dat, MOVEFILE_REPLACE_EXISTING)) {
		DeleteFileW(tmp);
		return 0;
	}
	return took;
}

/* What CBP keeps for this Windows user: its programs' .NET settings in %LOCALAPPDATA%\MHLoppy (CBPLauncher.exe_*,
 * CBPSetupGUI.exe_*, and patriots.exe_* from CBP's setup running in the launcher's place; MHLoppy itself only when
 * empty: another of the author's programs keeps its own), and its icons in the player profiles' last game name. */
static __attribute__((unused)) void cbp_clean_user(struct cbp_result *r)
{
	static WCHAR base[MAX_PATH], p[MAX_PATH];
	WIN32_FIND_DATAW fd;
	DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
	if (n && n < MAX_PATH - 40 && cbp_path(p, base, L"MHLoppy\\*")) {
		HANDLE h = FindFirstFileW(p, &fd);
		if (h != INVALID_HANDLE_VALUE) {
			do {
				if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
				    (cbp_starts(fd.cFileName, L"CBP") || cbp_starts(fd.cFileName, L"patriots.exe_")) && cbp_path(p, base, L"MHLoppy"))
					cbp_rmtree(p, fd.cFileName, r);
			} while (FindNextFileW(h, &fd));
			FindClose(h);
		}
		if (cbp_path(p, base, L"MHLoppy"))
			RemoveDirectoryW(p); /* only if empty */
	}
	n = GetEnvironmentVariableW(L"APPDATA", base, MAX_PATH);
	if (n && n < MAX_PATH - 80 && cbp_path(p, base, L"Microsoft Games\\Rise of Nations\\PlayerProfile\\*.dat")) {
		HANDLE h = FindFirstFileW(p, &fd);
		if (h != INVALID_HANDLE_VALUE) {
			do {
				if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && cbp_path(p, base, L"Microsoft Games\\Rise of Nations\\PlayerProfile") &&
				    cbp_path(p, p, fd.cFileName))
					r->profile += cbp_profile_icons(p);
			} while (FindNextFileW(h, &fd));
			FindClose(h);
		}
	}
}

/* The Workshop's copy of CBP next to the game (steamapps\workshop\content\287450\<item>), for the setup only: the game
 * is not running then. Steam downloads it again while the account is subscribed; the core ends the subscription at
 * the next game start. Only when the game folder is a Steam library's steamapps\common\<game>. */
static __attribute__((unused)) void cbp_clean_workshop(const WCHAR *g, struct cbp_result *r)
{
	static const WCHAR *const items[] = { L"..\\..\\workshop\\content\\287450\\2287791153",
		                              L"..\\..\\workshop\\content\\287450\\2528425253" };
	if (!cbp_has(g, L"\\steamapps\\common\\"))
		return;
	for (int k = 0; k < 2; k++)
		cbp_rmtree(g, items[k], r);
}

#pragma clang attribute pop
