/* [sound] Pack: the IRoN sound pack (2026-12-04, user: "make them sound modern and crisp"). The game's sounds and
 * music with their lost top end rebuilt (tools/build-sound-pack.py), as 48 kHz WAV files the setup unpacks into
 * <game>\ronfix\sounds\ (the same names as under sounds\), with ronfix\sounds\index.txt: one line per file,
 * "<path under sounds\><TAB><size of the game's own file in bytes>". The game's files are never changed: through the
 * CreateFileW hook (uiscale.c) a read of <game>\sounds\<path> opens IRoN's file instead, but only where the game's own
 * file still has the size the pack was made from (another game version or a sound mod keeps its own sound).
 * Sound only, nothing in the game itself changes: no lobby agreement needed. Included by netproxy.c after uiscale.c. */
#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)

#define SPK_MAX 4096
static WCHAR **spk_rel;    /* lower case, '\' separators, under sounds\; sorted */
static WCHAR **spk_target; /* the pack's file, full path */
static unsigned spk_n;
static WCHAR spk_game[MAX_PATH]; /* <game>\, lower case */
static int spk_game_len;
static volatile LONG spk_served;
static volatile LONG spk_said;

static WCHAR spk_low(WCHAR c)
{
	return c == L'/' ? L'\\' : c >= L'A' && c <= L'Z' ? (WCHAR)(c + 32) : c;
}
static int spk_cmp(const WCHAR *a, const WCHAR *b)
{
	while (*a && *a == *b)
		a++, b++;
	return (int)*a - (int)*b;
}
static int spk_find(const WCHAR *low)
{
	int lo = 0, hi = (int)spk_n - 1;
	while (lo <= hi) {
		int m = (lo + hi) / 2, c = spk_cmp(low, spk_rel[m]);
		if (!c)
			return m;
		if (c < 0)
			hi = m - 1;
		else
			lo = m + 1;
	}
	return -1;
}
/* the part of a path under the game's sounds\ folder, lower case, into out (MAX_PATH); 0 = not a game sound */
static int spk_rel_of(const WCHAR *p, WCHAR *out)
{
	int i = 0;
	while (p[0] == L'.' && (p[1] == L'\\' || p[1] == L'/'))
		p += 2;
	if (p[0] && p[1] == L':') { /* absolute: must be in the game's folder */
		for (; i < spk_game_len; i++)
			if (spk_low(p[i]) != spk_game[i])
				return 0;
		p += spk_game_len;
	}
	static const WCHAR s[] = L"sounds\\";
	for (i = 0; s[i]; i++)
		if (spk_low(p[i]) != s[i])
			return 0;
	p += 7;
	for (i = 0; p[i] && i < MAX_PATH - 1; i++)
		out[i] = spk_low(p[i]);
	out[i] = 0;
	return i > 0 && !p[i];
}
/* the hook's part (uis_cf_more): a read of a game sound the pack has opens the pack's file */
static int spk_redirect(DWORD *sp)
{
	WCHAR rel[MAX_PATH];
	if ((sp[2] & (GENERIC_WRITE | GENERIC_ALL)) || !spk_rel_of((const WCHAR *)sp[1], rel))
		return 0;
	int k = spk_find(rel);
	if (k < 0)
		return 0;
	sp[1] = (DWORD)spk_target[k];
	InterlockedIncrement(&spk_served);
	if (!InterlockedExchange(&spk_said, 1))
		logline("SOUND pack: the game plays IRoN's sounds (first: sounds\\%ls)", rel);
	return 1;
}

static WCHAR *spk_wdup(const WCHAR *a, const WCHAR *b)
{
	int n = lstrlenW(a), m = b ? lstrlenW(b) : 0;
	WCHAR *r = (WCHAR *)HeapAlloc(GetProcessHeap(), 0, (n + m + 1) * sizeof(WCHAR));
	if (!r)
		return 0;
	for (int i = 0; i < n; i++)
		r[i] = a[i];
	for (int i = 0; i < m; i++)
		r[n + i] = b[i];
	r[n + m] = 0;
	return r;
}
static unsigned long long spk_size(const WCHAR *p)
{
	WIN32_FILE_ATTRIBUTE_DATA fa;
	if (!GetFileAttributesExW(p, GetFileExInfoStandard, &fa) || (fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
		return ~0ull;
	return ((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
}

/* at the core's start-up, before the game reads its sounds: the pack's index; 1 = the pack is used */
static int spk_init(const char *ini)
{
	char ip[MAX_PATH + 64];
	if (!GetPrivateProfileIntA("sound", "Pack", 1, ini))
		return 0;
	wsprintfA(ip, "%sronfix\\sounds\\index.txt", dir);
	DWORD n = 0;
	char *t = (char *)uis_read_file(ip, &n);
	if (!t)
		return 0; /* no pack: nothing to say */
	WCHAR gw[MAX_PATH], base[MAX_PATH], orig[MAX_PATH];
	MultiByteToWideChar(CP_ACP, 0, dir, -1, gw, MAX_PATH);
	for (spk_game_len = 0; gw[spk_game_len] && spk_game_len < MAX_PATH - 1; spk_game_len++)
		spk_game[spk_game_len] = spk_low(gw[spk_game_len]);
	spk_game[spk_game_len] = 0;
	wsprintfW(base, L"%lsronfix\\sounds\\", gw);
	wsprintfW(orig, L"%lssounds\\", gw);
	spk_rel = (WCHAR **)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, SPK_MAX * sizeof(WCHAR *));
	spk_target = (WCHAR **)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, SPK_MAX * sizeof(WCHAR *));
	unsigned lines = 0, differ = 0, missing = 0;
	spk_n = 0;
	for (DWORD i = 0; spk_rel && spk_target && i < n;) {
		DWORD e = i;
		while (e < n && t[e] != '\n')
			e++;
		DWORD tab = i;
		while (tab < e && t[tab] != '\t')
			tab++;
		if (tab < e && tab > i && tab - i < MAX_PATH - 1 && spk_n < SPK_MAX) {
			WCHAR rel[MAX_PATH], full[2 * MAX_PATH];
			int k = MultiByteToWideChar(CP_UTF8, 0, t + i, (int)(tab - i), rel, MAX_PATH - 1);
			rel[k > 0 ? k : 0] = 0;
			for (int j = 0; rel[j]; j++)
				rel[j] = spk_low(rel[j]);
			unsigned long long want = 0;
			for (DWORD j = tab + 1; j < e && t[j] >= '0' && t[j] <= '9'; j++)
				want = want * 10 + (unsigned)(t[j] - '0');
			lines++;
			wsprintfW(full, L"%ls%ls", orig, rel);
			int same = spk_size(full) == want;
			wsprintfW(full, L"%ls%ls", base, rel);
			int have = spk_size(full) != ~0ull;
			if (!have)
				missing++;
			else if (!same)
				differ++;
			else if ((spk_rel[spk_n] = spk_wdup(rel, 0)) && (spk_target[spk_n] = spk_wdup(full, 0))) {
				/* insertion into the sorted list (the index is sorted already: one step each) */
				unsigned j = spk_n++;
				while (j > 0 && spk_cmp(spk_rel[j - 1], spk_rel[j]) > 0) {
					WCHAR *a = spk_rel[j - 1], *b = spk_target[j - 1];
					spk_rel[j - 1] = spk_rel[j], spk_target[j - 1] = spk_target[j];
					spk_rel[j] = a, spk_target[j] = b;
					j--;
				}
			}
		}
		i = e + 1;
	}
	HeapFree(GetProcessHeap(), 0, t);
	if (!spk_n) {
		logline("SOUND pack: not used (ronfix\\sounds: %u files listed, %u missing, %u where the game's own file differs)",
		        lines, missing, differ);
		return 0;
	}
	uis_cf_more = spk_redirect;
	if (!uis_cf_attach()) {
		uis_cf_more = 0;
		logline("SOUND pack: OFF (Windows' CreateFileW is not as expected)");
		return 0;
	}
	logline("SOUND pack: %u of %u sounds from ronfix\\sounds (%u missing, %u where the game's own file differs: it keeps its own)",
	        spk_n, lines, missing, differ);
	return 1;
}

#pragma clang attribute pop
