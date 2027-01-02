/*
 * artpack.c: the art of the new look (ronfix\land.irl, build.irb, units.iru, and the folders of the menus and the battle screen), fetched for a player who
 * chose it. Included by update.c.
 *
 * Nobody else gets them: the core calls ronfix_art() when the player turned something of it on, never the check for updates.
 * The signed list releases/download/art-list/art.txt (+ .sig, the update keys) has one line per file and file version:
 *   art <land|build|units|menus|battle> <file version> <revision> <bytes> <sha256> <path under releases/download/>
 * The core says which file versions it can read; other lines are for other IRoNs. A pack (tools/gfx/land/pack-art.py) is the file in
 * pieces of 4 MB, each squeezed by itself with Windows' own LZMS, so the 32-bit game never needs more than two pieces of memory:
 *   "IRPK", 1, number of pieces, bytes of a piece, bytes of the file, its SHA-256, the pieces' lengths, the pieces.
 * A download that stops goes on where it was (ronfix\pending\art-<sha>.part), also after days, and waits while a match runs.
 * The pack's SHA-256 is checked before anything is unpacked, the file's before it gets its place.
 * menus and battle are many small files: they come as one ("IRFD", version, number, size of the whole; for each its name, 95 letters at most, place and
 * size; then the files), which is spread into their folders (art_spread). What stays of it is its first 16 bytes, ronfix\menus.irf and battle.irf: written last,
 * they say that the folder is whole, and of which version. Only pictures, letters and sounds, only into those folders: never a program.
 */
#define ART_LIST_MAX 8192
#define ART_PACK_MAX (256u * 1024 * 1024)
#define ART_FILE_MAX (256u * 1024 * 1024) /* gfxland.c takes no larger one */
#define ART_PIECE_MAX (4u * 1024 * 1024)
#define ART_PIECES 128
#define ART_TRIES 5
#ifdef RONFIX_TEST
#define ART_WAIT 10
#else
#define ART_WAIT 1000
#endif

#define ART_KINDS 5
enum { ART_LAND, ART_BUILD, ART_UNITS, ART_MENUS, ART_BATTLE };
struct ronfix_art { /* the core's side of it: gfxfetch.c */
	DWORD size;
	int want[ART_KINDS]; /* the file versions this core reads, in the order of art_name (0 = not asked for) */
	volatile LONG pause; /* a match runs: nothing is fetched */
	volatile LONG stop;  /* the player chose something else */
	volatile LONG done, all; /* KB of the downloads */
	volatile LONG got;   /* bit n: a new file of that kind is in */
};
struct art_head { char magic[4]; DWORD version, pieces, piece, bytes; unsigned char sha[32]; };
struct art_line { int which, version, rev; DWORD bytes; char hex[65], path[204]; unsigned char sha[32]; };
static const char *const art_name[ART_KINDS] = {"land", "build", "units", "menus", "battle"};
static const WCHAR *const art_target[ART_KINDS] = {L"ronfix\\land.irl", L"ronfix\\build.irb", L"ronfix\\units.iru", L"ronfix\\menus.irf", L"ronfix\\battle.irf"};

static int art_hex(const char *s, unsigned char out[32])
{
	if (lstrlenA(s) != 64)
		return 0;
	for (int i = 0; i < 32; i++) {
		int hi = hexval(s[2 * i]), lo = hexval(s[2 * i + 1]);
		if (hi < 0 || lo < 0)
			return 0;
		out[i] = (unsigned char)(hi << 4 | lo);
	}
	return 1;
}
/* a line's words; words() of the manifest stops at six */
static int art_words(char *p, char **w, int most)
{
	int n = 0;
	while (*p && n < most) {
		while (*p == ' ' || *p == '\t')
			*p++ = 0;
		if (!*p)
			break;
		w[n++] = p;
		while (*p && *p != ' ' && *p != '\t')
			p++;
	}
	if (*p)
		*p = 0;
	return n;
}
/* one line of the list; 0 = not ours or not in order */
static int art_parse(char *line, struct art_line *a)
{
	char *w[8];
	DWORD v, rev;
	if (art_words(line, w, 8) < 7 || !streq(w[0], "art") || !parse_dec(w[2], &v) || !parse_dec(w[3], &rev) || !parse_dec(w[4], &a->bytes) ||
	    !art_hex(w[5], a->sha) || lstrlenA(w[6]) > 200 || a->bytes > ART_PACK_MAX || a->bytes <= sizeof(struct art_head) || !v || v > 100000 || !rev || rev > 1000000)
		return 0;
	a->which = -1;
	for (int k = 0; k < ART_KINDS; k++)
		if (streq(w[1], art_name[k]))
			a->which = k;
	for (const char *c = w[6]; *c; c++)
		if ((!name_char(*c) && *c != '/') || (c[0] == '.' && c[1] == '.'))
			return 0;
	a->version = (int)v, a->rev = (int)rev;
	lstrcpynA(a->hex, w[5], sizeof a->hex), lstrcpynA(a->path, w[6], sizeof a->path);
	return a->which >= 0;
}

/* GET from byte `from` on, behind what is in the file. -> 1 ended well, 0 stopped (go on later), -1 no use going on (HTTP says no).
 * *from follows; it goes back to 0 when the server sends the whole again. */
static int art_get(const WCHAR *url, HANDLE out, DWORD *from, DWORD all, struct ronfix_art *t, LONG before, DWORD *status)
{
	unsigned char *chunk = 0;
	WCHAR host[256], range[48];
	URL_COMPONENTS uc;
	HINTERNET s = 0, c = 0, r = 0;
	int ok = 0;
	*status = 0;
	if (!wh_load())
		return -1;
	zero(&uc, sizeof uc);
	uc.dwStructSize = sizeof uc;
	uc.dwHostNameLength = uc.dwUrlPathLength = uc.dwSchemeLength = (DWORD)-1;
	if (!wh.CrackUrl(url, 0, 0, &uc) || uc.dwHostNameLength + 1 > 256 || !uc.lpszUrlPath)
		return -1;
	copy(host, uc.lpszHostName, uc.dwHostNameLength * sizeof(WCHAR));
	host[uc.dwHostNameLength] = 0;
	if (!(s = wh.Open(AGENT, 4, NULL, NULL, 0)) && !(s = wh.Open(AGENT, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0)))
		return 0;
	wh.SetTimeouts(s, 15000, 15000, 20000, 30000);
	wsprintfW(range, L"Range: bytes=%lu-\r\n", *from);
	if (!(c = wh.Connect(s, host, uc.nPort, 0)) ||
	    !(r = wh.OpenRequest(c, L"GET", uc.lpszUrlPath, NULL, NULL, NULL, uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)) ||
	    !wh.SendRequest(r, *from ? range : NULL, *from ? (DWORD)-1 : 0, NULL, 0, 0, 0) || !wh.ReceiveResponse(r, NULL))
		goto done;
	DWORD code = 0, len = sizeof code, got, w;
	if (!wh.QueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &code, &len, NULL))
		goto done;
	*status = code;
	if (code == 200)
		*from = 0; /* the whole, whatever was asked for */
	else if (code != 206) {
		ok = code >= 400 && code < 500 ? -1 : 0;
		goto done;
	}
	if (SetFilePointer(out, (LONG)*from, NULL, FILE_BEGIN) != *from || !SetEndOfFile(out) || !(chunk = HeapAlloc(GetProcessHeap(), 0, CHUNK)))
		goto done;
	while (!t->stop && !t->pause) {
		if (!wh.ReadData(r, chunk, CHUNK, &got))
			break;
		if (!got) {
			ok = *from == all;
			break;
		}
		if (got > all - *from) { /* more than the list says: not our file */
			ok = -1;
			break;
		}
		if (!WriteFile(out, chunk, got, &w, NULL) || w != got) {
			ok = -1;
			break;
		}
		*from += got;
		t->done = before + (LONG)(*from >> 10);
	}
done:
	if (chunk)
		HeapFree(GetProcessHeap(), 0, chunk);
	if (r)
		wh.CloseHandle(r);
	if (c)
		wh.CloseHandle(c);
	wh.CloseHandle(s);
	return ok;
}

static int art_read(HANDLE f, void *p, DWORD n)
{
	DWORD got;
	return ReadFile(f, p, n, &got, NULL) && got == n;
}
/* the pack -> the file. 0 = done, 6 = Windows has no LZMS (before 8), 4 = the pack is not in order, 5 = could not write */
static int art_unpack(const WCHAR *pack, const WCHAR *to, struct ronfix_art *t)
{
	typedef BOOL(WINAPI *create_fn)(DWORD, void *, void **);
	typedef BOOL(WINAPI *decompress_fn)(void *, const void *, SIZE_T, void *, SIZE_T, SIZE_T *);
	typedef BOOL(WINAPI *close_fn)(void *);
	static DWORD len[ART_PIECES];
	struct art_head h;
	unsigned char got[32], *in = 0, *out = 0;
	void *d = 0;
	BCRYPT_HASH_HANDLE sha = 0;
	int r = 4;
	HMODULE m = LoadLibraryExW(L"cabinet.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
	create_fn create = m ? (create_fn)(void *)GetProcAddress(m, "CreateDecompressor") : 0;
	decompress_fn decompress = m ? (decompress_fn)(void *)GetProcAddress(m, "Decompress") : 0;
	close_fn close = m ? (close_fn)(void *)GetProcAddress(m, "CloseDecompressor") : 0;
	if (!create || !decompress || !close || !create(5 /* COMPRESS_ALGORITHM_LZMS */, NULL, &d))
		return 6;
	HANDLE f = CreateFileW(pack, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL), o = INVALID_HANDLE_VALUE;
	if (f == INVALID_HANDLE_VALUE || !art_read(f, &h, sizeof h) || !tp_same((unsigned char *)h.magic, (const unsigned char *)"IRPK", 4) || h.version != 1 ||
	    !h.pieces || h.pieces > ART_PIECES || !h.piece || h.piece > ART_PIECE_MAX || h.bytes > ART_FILE_MAX || h.bytes <= (h.pieces - 1) * h.piece ||
	    h.bytes > h.pieces * h.piece || !art_read(f, len, h.pieces * 4))
		goto done;
	r = 5;
	in = VirtualAlloc(0, ART_PIECE_MAX + 65536, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE), out = VirtualAlloc(0, h.piece, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!in || !out || !sha_begin(&sha))
		goto done;
	o = CreateFileW(to, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (o == INVALID_HANDLE_VALUE)
		goto done;
	for (DWORD i = 0; i < h.pieces; i++) {
		DWORD n = i + 1 < h.pieces ? h.piece : h.bytes - i * h.piece, w;
		SIZE_T k = 0;
		while (t->pause && !t->stop) /* a match began: its processor and its disk are its own */
			Sleep(ART_WAIT);
		r = t->stop ? 7 : 4;
		if (t->stop || len[i] > ART_PIECE_MAX + 65536 || !art_read(f, in, len[i]) || !decompress(d, in, len[i], out, n, &k) || k != n)
			goto done;
		r = 5;
		if (!WriteFile(o, out, n, &w, NULL) || w != n)
			goto done;
		BCryptHashData(sha, out, n, 0);
	}
	r = 0;
done:
	if (sha && (!sha_end(sha, got) || (!r && !tp_same(got, h.sha, 32))) && !r)
		r = 4;
	close(d);
	if (f != INVALID_HANDLE_VALUE)
		CloseHandle(f);
	if (o != INVALID_HANDLE_VALUE) {
		CloseHandle(o);
		if (r)
			DeleteFileW(to);
	}
	if (in)
		VirtualFree(in, 0, MEM_RELEASE);
	if (out)
		VirtualFree(out, 0, MEM_RELEASE);
	return r;
}

/* ---- the folders of menus and battle screen, out of their one file */
#define ART_FOLDER 0x44465249u /* "IRFD" */
#define ART_SMALL 1024
struct art_small { char name[96]; DWORD at, size; };
static int art_small_ok(const char *s, int which)
{
	static const char *const kind[] = {".png", ".jpg", ".tga", ".dds", ".ttf", ".otf", ".wav", ".txt"};
	int n = 0, slash = 0;
	for (; n < 96 && s[n]; n++) {
		if (s[n] == '/')
			slash++;
		else if (s[n] == ' ' ? !n || s[n - 1] == '/' || s[n - 1] == ' ' || !name_char(s[n + 1]) || s[n + 1] == '.' : !name_char(s[n])) /* "sound 24.wav": a blank between two words */
			return 0;
		if (s[n] == '.' && (!n || s[n - 1] == '/' || s[n + 1] == '.'))
			return 0;
	}
	if (n < 8 || n > 95 || slash != 1 || !(which == ART_MENUS ? starts(s, "front/") || starts(s, "ui-sounds/") : starts(s, "match/")))
		return 0;
	for (int k = 0; k < (int)(sizeof kind / sizeof *kind); k++)
		if (streq(s + n - 4, kind[k]))
			return 1;
	return 0;
}
/* 0 = every file is in its place, 4 = not in order, 5 = could not be written, 7 = the player wants something else */
static int art_spread(const WCHAR *all, int which, struct ronfix_art *t)
{
	static WCHAR to[MAX_PATH], fresh[MAX_PATH], leaf[128];
	DWORD h[4], w;
	int r = 4;
	struct art_small *f = 0;
	unsigned char *b = 0;
	HANDLE i = CreateFileW(all, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (i == INVALID_HANDLE_VALUE || !art_read(i, h, 16) || h[0] != ART_FOLDER || !h[1] || !h[2] || h[2] > ART_SMALL || h[3] != GetFileSize(i, NULL) ||
	    !(f = HeapAlloc(GetProcessHeap(), 0, h[2] * sizeof *f)) || !art_read(i, f, h[2] * sizeof *f))
		goto done;
	for (DWORD k = 0; k < h[2]; k++)
		if (!art_small_ok(f[k].name, which) || f[k].at < 16 + h[2] * sizeof *f || f[k].at > h[3] || f[k].size > h[3] - f[k].at)
			goto done;
	r = 5;
	if (!(b = VirtualAlloc(0, ART_PIECE_MAX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)))
		goto done;
	for (DWORD k = 0; k < h[2]; k++) {
		while (t->pause && !t->stop)
			Sleep(ART_WAIT);
		if (t->stop) {
			r = 7;
			goto done;
		}
		widen(f[k].name, leaf, 128);
		int cut = 0;
		while (leaf[cut] != '/')
			cut++;
		leaf[cut] = 0;
		wjoin(to, MAX_PATH, gdir, L"ronfix\\", leaf), CreateDirectoryW(to, NULL);
		leaf[cut] = '\\';
		wjoin(to, MAX_PATH, gdir, L"ronfix\\", leaf), wjoin(fresh, MAX_PATH, to, L".part", 0);
		HANDLE o = CreateFileW(fresh, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		int ok = o != INVALID_HANDLE_VALUE && SetFilePointer(i, (LONG)f[k].at, NULL, FILE_BEGIN) == f[k].at;
		for (DWORD left = f[k].size, n; ok && left; left -= n)
			n = left < ART_PIECE_MAX ? left : ART_PIECE_MAX, ok = art_read(i, b, n) && WriteFile(o, b, n, &w, NULL) && w == n;
		if (o != INVALID_HANDLE_VALUE)
			CloseHandle(o);
		if (!ok || !move_retry(fresh, to)) {
			DeleteFileW(fresh);
			goto done;
		}
	}
	r = 0;
done:
	if (b)
		VirtualFree(b, 0, MEM_RELEASE);
	if (f)
		HeapFree(GetProcessHeap(), 0, f);
	if (i != INVALID_HANDLE_VALUE)
		CloseHandle(i);
	return r;
}
/* the big file has done its work: only its head stays */
static int art_stamp(const WCHAR *all)
{
	HANDLE f = CreateFileW(all, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	int ok = f != INVALID_HANDLE_VALUE && SetFilePointer(f, 16, NULL, FILE_BEGIN) == 16 && SetEndOfFile(f);
	if (f != INVALID_HANDLE_VALUE)
		CloseHandle(f);
	return ok;
}

/* started downloads that belong to none of the packs of today are of no use any more */
static void art_sweep(const WCHAR *dir, const struct art_line *today, int n)
{
	WCHAR p[MAX_PATH];
	WIN32_FIND_DATAW d;
	if (!wjoin(p, MAX_PATH, dir, L"art-*.part", 0))
		return;
	HANDLE h = FindFirstFileW(p, &d);
	if (h == INVALID_HANDLE_VALUE)
		return;
	do {
		int keep = 0;
		for (int k = 0; k < n; k++) {
			WCHAR hexw[20], leaf[40];
			if (!today[k].rev)
				continue;
			widen(today[k].hex, hexw, 17);
			wsprintfW(leaf, L"art-%s.part", hexw);
			keep |= !lstrcmpiW(d.cFileName, leaf);
		}
		if (!keep && wjoin(p, MAX_PATH, dir, d.cFileName, 0))
			DeleteFileW(p);
	} while (FindNextFileW(h, &d));
	FindClose(h);
}

static int art_one(const WCHAR *base, const struct art_line *a, struct ronfix_art *t, LONG before)
{
	static WCHAR dir[MAX_PATH], part[MAX_PATH]; /* static: one at a time (ronfix_art's mutex), and no __chkstk here for frames over 4 KB */
	static WCHAR leaf[80], hexw[72], to[MAX_PATH], fresh[MAX_PATH], wait[MAX_PATH], state[MAX_PATH], url[600], wpath[220], key[8], num[16];
	unsigned char got[32];
	DWORD status = 0, from = 0;
	int r = 0, tries = 0;
	wjoin(dir, MAX_PATH, gdir, L"ronfix\\pending\\", 0);
	CreateDirectoryW(dir, NULL);
	widen(a->hex, hexw, 17);
	wsprintfW(leaf, L"art-%s.part", hexw);
	wjoin(part, MAX_PATH, dir, leaf, 0), wjoin(to, MAX_PATH, gdir, art_target[a->which], 0), wjoin(fresh, MAX_PATH, to, L".part", 0), wjoin(wait, MAX_PATH, to, L".new", 0);
	widen(a->path, wpath, 220);
	wjoin(url, 600, base, wpath, 0);
	ULARGE_INTEGER room;
	if (GetDiskFreeSpaceExW(dir, &room, NULL, NULL) && room.QuadPart < (ULONGLONG)a->bytes + ART_FILE_MAX) {
		ulogf("graphics: not enough room on the disk for %s", art_name[a->which]);
		return 5;
	}
	HANDLE f = CreateFileW(part, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE) {
		ulogf("graphics: could not write ronfix\\pending (error %lu)", GetLastError());
		return 5;
	}
	from = GetFileSize(f, NULL);
	if (from > a->bytes)
		from = 0;
	ulogf("graphics: fetching %s, version %d revision %d (%lu KB)%s", art_name[a->which], a->version, a->rev, a->bytes >> 10, from ? ", going on where it stopped" : "");
	t->done = before + (LONG)(from >> 10);
	while (from < a->bytes && !r) {
		while (t->pause && !t->stop)
			Sleep(ART_WAIT);
		if (t->stop) {
			r = 7;
			break;
		}
		DWORD was = from;
		int g = art_get(url, f, &from, a->bytes, t, before, &status);
		if (g < 0)
			r = 4;
		else if (!g && !t->pause && !t->stop) {
			tries = from > was ? 0 : tries + 1;
			if (tries >= ART_TRIES)
				r = 4;
			for (int k = 0; k < 2 << tries && !t->stop && !r; k++)
				Sleep(ART_WAIT);
		}
	}
	CloseHandle(f);
	if (r) {
		if (r == 7)
			ulogf("graphics: the download stops at %lu of %lu KB: something else was chosen", from >> 10, a->bytes >> 10);
		else
			ulogf("graphics: the download stopped at %lu of %lu KB (HTTP %lu): goes on another time", from >> 10, a->bytes >> 10, status);
		return r;
	}
	if (!sha_file(part, got) || !tp_same(got, a->sha, 32)) {
		DeleteFileW(part);
		ulogf("graphics: what came is not what the list says: thrown away");
		return 4;
	}
	r = art_unpack(part, fresh, t);
	if (!r && a->which >= ART_MENUS) {
		DeleteFileW(to); /* from here on the folder is not whole */
		r = art_spread(fresh, a->which, t);
		if (!r && !art_stamp(fresh))
			r = 5;
		if (r)
			DeleteFileW(fresh);
	}
	/* the game still reads the old one: gfxfetch.c puts it in place at the next start. The figures' file is opened again and again while the game runs, and its list is in memory: never under it */
	int later = !r && ((a->which == ART_UNITS && there(to)) || !move_retry(fresh, to));
	if (later && !move_retry(fresh, wait))
		DeleteFileW(fresh), r = 5;
	if (r) {
		if (r == 4)
			DeleteFileW(part);
		ulogf(r == 6 ? "graphics: this Windows cannot unpack them (Windows 8 or newer is needed)" : r == 7 ? "graphics: unpacking stopped: something else was chosen" :
		      "graphics: could not be unpacked (reason %d, error %lu)", r, GetLastError());
		return r;
	}
	wjoin(state, MAX_PATH, gdir, L"ronfix\\art.ini", 0);
	widen(art_name[a->which], key, 8);
	wsprintfW(num, L"%d", a->version), WritePrivateProfileStringW(key, L"Version", num, state);
	wsprintfW(num, L"%d", a->rev), WritePrivateProfileStringW(key, L"Revision", num, state);
	DeleteFileW(part);
	if (!later)
		InterlockedOr(&t->got, 1 << a->which);
	ulogf("graphics: %s, version %d revision %d is in%s", art_name[a->which], a->version, a->rev, later ? ", used from the next start" : "");
	return 0;
}

/* is this line's file in already? A file without a note in art.ini was put there by hand (a test copy): it stays */
static int art_have(const struct art_line *a)
{
	WCHAR p[MAX_PATH], state[MAX_PATH], key[8];
	wjoin(p, MAX_PATH, gdir, art_target[a->which], 0);
	if (!there(p))
		return 0;
	wjoin(state, MAX_PATH, gdir, L"ronfix\\art.ini", 0);
	widen(art_name[a->which], key, 8);
	int v = (int)GetPrivateProfileIntW(key, L"Version", 0, state), rev = (int)GetPrivateProfileIntW(key, L"Revision", 0, state);
	if (!v) { /* by hand: its own first numbers say which version it is (both files: a mark, then the version) */
		DWORD n[2] = {0, 0};
		HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
		int ok = f != INVALID_HANDLE_VALUE && art_read(f, n, 8);
		if (f != INVALID_HANDLE_VALUE)
			CloseHandle(f);
		return ok && (int)n[1] == a->version;
	}
	return v == a->version && rev >= a->rev;
}

/* 0 everything asked for is in, 1 no list (offline, or none yet), 2 list refused, 4 download stopped, 5 disk, 6 Windows too old, 7 stopped,
 * 8 the list has nothing for this IRoN */
static int art_update(struct ronfix_art *t)
{
	static char list[ART_LIST_MAX + 4];
	static struct art_line pick[ART_KINDS], a;
	unsigned char sig[66];
	static WCHAR base[300], url[600], dir[MAX_PATH];
	DWORD status = 0;
	GetPrivateProfileStringW(L"update", L"PacksUrl", PACKS_DEFAULT, base, 280, ini);
	int bl = lstrlenW(base), r = 0;
	if (bl && base[bl - 1] != '/')
		base[bl++] = '/', base[bl] = 0;
	wjoin(url, 600, base, L"art-list/art.txt", 0);
	long n = http_get(url, list, ART_LIST_MAX, INVALID_HANDLE_VALUE, 0, &status);
	if (n < 0) {
		ulogf("graphics: no list at the packs' address (HTTP %lu)", status);
		return 1;
	}
	list[n] = 0;
	wjoin(url, 600, base, L"art-list/art.txt.sig", 0);
	if (http_get(url, (char *)sig, 65, INVALID_HANDLE_VALUE, 0, &status) != 64 || !sig_ok(list, (DWORD)n, sig)) {
		ulogf("graphics: the list's signature does not match IRoN's keys: nothing fetched");
		return 2;
	}
	for (int k = 0; k < ART_KINDS; k++)
		pick[k].rev = 0;
	for (char *line = list; *line;) {
		char *e = line, end;
		while (*e && *e != '\r' && *e != '\n')
			e++;
		end = *e, *e = 0;
		if (art_parse(line, &a) && t->want[a.which] && a.version == t->want[a.which] && a.rev > pick[a.which].rev)
			copy(&pick[a.which], &a, sizeof a);
		line = end ? e + 1 : e;
	}
	LONG all = 0, before = 0;
	for (int k = 0; k < ART_KINDS; k++) {
		if (t->want[k] && !pick[k].rev) {
			ulogf("graphics: the list has no %s of version %d", art_name[k], t->want[k]);
			r = 8;
		}
		if (pick[k].rev && art_have(&pick[k]))
			pick[k].rev = 0;
		all += pick[k].rev ? (LONG)(pick[k].bytes >> 10) : 0;
	}
	t->all = all;
	wjoin(dir, MAX_PATH, gdir, L"ronfix\\pending\\", 0);
	art_sweep(dir, pick, ART_KINDS);
	for (int k = 0; k < ART_KINDS; k++) {
		if (!pick[k].rev)
			continue;
		int one = art_one(base, &pick[k], t, before);
		if (one)
			return one;
		before += (LONG)(pick[k].bytes >> 10);
	}
	return r;
}
