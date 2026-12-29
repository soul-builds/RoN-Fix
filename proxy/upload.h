/* What the updater (update.c) and the Start menu app's problem report (report.h, setup/report.c) both need to send something: HTTP, and a part
 * of a log in which the server can replace every name (moved here unchanged from update.c for IRoN 2.5.5). No CRT. The including file has ronfix_util.h
 * and defines gdir (the game folder, ends in '\\'). */
#define AGENT L"RoN-Fix-updater/1"
#define CHUNK 16384
static int hexval(char c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* ------------------------------------------------------------------ HTTP (winhttp, loaded on first use) */
static struct {
	HINTERNET(WINAPI *Open)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
	HINTERNET(WINAPI *Connect)(HINTERNET, LPCWSTR, INTERNET_PORT, DWORD);
	HINTERNET(WINAPI *OpenRequest)(HINTERNET, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR *, DWORD);
	BOOL(WINAPI *SendRequest)(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR);
	BOOL(WINAPI *ReceiveResponse)(HINTERNET, LPVOID);
	BOOL(WINAPI *QueryHeaders)(HINTERNET, DWORD, LPCWSTR, LPVOID, LPDWORD, LPDWORD);
	BOOL(WINAPI *ReadData)(HINTERNET, LPVOID, DWORD, LPDWORD);
	BOOL(WINAPI *CloseHandle)(HINTERNET);
	BOOL(WINAPI *CrackUrl)(LPCWSTR, DWORD, DWORD, LPURL_COMPONENTS);
	BOOL(WINAPI *SetTimeouts)(HINTERNET, int, int, int, int);
} wh;

static int wh_load(void)
{
	if (wh.Open)
		return 1;
	HMODULE m = LoadLibraryExW(L"winhttp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (!m)
		return 0;
	void *slot[10]; /* wh is filled at once, its first entry last: another thread may ask at this moment (ronfix_check) */
	static const char *const names[] = { "WinHttpOpen", "WinHttpConnect", "WinHttpOpenRequest", "WinHttpSendRequest",
		                                 "WinHttpReceiveResponse", "WinHttpQueryHeaders", "WinHttpReadData",
		                                 "WinHttpCloseHandle", "WinHttpCrackUrl", "WinHttpSetTimeouts" };
	for (int k = 0; k < 10; k++)
		if (!(slot[k] = (void *)GetProcAddress(m, names[k])))
			return 0;
	for (int k = 9; k >= 0; k--)
		((void *volatile *)&wh)[k] = slot[k];
	return 1;
}

/* GET url (or POST body when body != 0). With out != INVALID_HANDLE_VALUE the response goes to that file and
 * into *hash; else into buf. Returns the response length, or -1 (network error, status != 200, or longer
 * than max). */
static long http_req(const WCHAR *url, const void *body, DWORD blen, char *buf, DWORD max, HANDLE out,
                     BCRYPT_HASH_HANDLE hash, DWORD *status)
{
	unsigned char *chunk = 0;
	WCHAR host[256];
	URL_COMPONENTS uc;
	long total = -1;
	HINTERNET s = 0, c = 0, r = 0;
	*status = 0;
	if (!wh_load())
		return -1;
	zero(&uc, sizeof uc);
	uc.dwStructSize = sizeof uc;
	uc.dwHostNameLength = (DWORD)-1;
	uc.dwUrlPathLength = (DWORD)-1;
	uc.dwSchemeLength = (DWORD)-1;
	if (!wh.CrackUrl(url, 0, 0, &uc) || uc.dwHostNameLength + 1 > 256 || !uc.lpszUrlPath)
		return -1;
	copy(host, uc.lpszHostName, uc.dwHostNameLength * sizeof(WCHAR));
	host[uc.dwHostNameLength] = 0;
	s = wh.Open(AGENT, 4 /* WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, Windows 8.1+ */, NULL, NULL, 0);
	if (!s)
		s = wh.Open(AGENT, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, NULL, NULL, 0);
	if (!s)
		return -1;
	wh.SetTimeouts(s, 15000, 15000, 20000, 30000);
	if (!(c = wh.Connect(s, host, uc.nPort, 0)))
		goto done;
	/* lpszUrlPath points into url and runs to its end, query string included */
	if (!(r = wh.OpenRequest(c, body ? L"POST" : L"GET", uc.lpszUrlPath, NULL, NULL, NULL,
	                         uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)))
		goto done;
	if (body ? !wh.SendRequest(r, L"Content-Type: text/plain; charset=utf-8\r\n", (DWORD)-1, (LPVOID)body, blen, blen, 0)
	         : !wh.SendRequest(r, NULL, 0, NULL, 0, 0, 0))
		goto done;
	if (!wh.ReceiveResponse(r, NULL))
		goto done;
	DWORD code = 0, len = sizeof code;
	if (!wh.QueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &code, &len, NULL))
		goto done;
	*status = code;
	if (code != 200)
		goto done;
	DWORD got, n = 0;
	if (!(chunk = HeapAlloc(GetProcessHeap(), 0, CHUNK)))
		goto done;
	for (;;) {
		if (!wh.ReadData(r, chunk, CHUNK, &got))
			goto done;
		if (!got)
			break;
		if (got > max - n) /* longer than allowed */
			goto done;
		if (out != INVALID_HANDLE_VALUE) {
			DWORD w;
			if (!WriteFile(out, chunk, got, &w, NULL) || w != got)
				goto done;
			BCryptHashData(hash, chunk, got, 0);
		} else
			copy(buf + n, chunk, got);
		n += got;
	}
	total = (long)n;
done:
	if (chunk)
		HeapFree(GetProcessHeap(), 0, chunk);
	if (r)
		wh.CloseHandle(r);
	if (c)
		wh.CloseHandle(c);
	wh.CloseHandle(s);
	return total;
}
#define http_get(url, buf, max, out, hash, status) http_req(url, 0, 0, buf, max, out, hash, status)

/* ------------------------------------------------------------------ parts of a log */
#define UP_FILE_MAX (1024u * 1024)
#define UP_MAX (3u * UP_FILE_MAX + 128 * 1024)
static const WCHAR *const up_logs[3] = { L"ronfix-net.log", L"ronfix-update.log", L"ronfix-sound.log" };

static char *up_buf;
static DWORD up_len;

static int up_put(const void *p, DWORD n)
{
	if (n > UP_MAX - up_len)
		return 0;
	copy(up_buf + up_len, p, n);
	up_len += n;
	return 1;
}

static int up_str(const char *s) { return up_put(s, (DWORD)lstrlenA(s)); }

static char lower_a(char c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* copies in[0..n) to out, replacing (case-insensitively) each pattern with its stand-in */
static DWORD scrub_paths(const char *in, DWORD n, char *out, DWORD cap, const char *const *pat, const char *const *rep, int np)
{
	DWORD o = 0;
	for (DWORD i = 0; i < n;) {
		int hit = -1;
		for (int k = 0; k < np && hit < 0; k++) {
			const char *p = pat[k];
			DWORD j = 0;
			if (!p[0])
				continue;
			while (p[j] && i + j < n && lower_a(in[i + j]) == lower_a(p[j]))
				j++;
			if (!p[j])
				hit = k;
		}
		if (hit >= 0) {
			for (const char *r = rep[hit]; *r && o < cap; r++)
				out[o++] = *r;
			i += (DWORD)lstrlenA(pat[hit]);
		} else if (o < cap)
			out[o++] = in[i++];
		else
			break;
	}
	return o;
}

static void install_code(char out[33])
{
	static const char hx[] = "0123456789abcdef";
	WCHAR p[MAX_PATH];
	DWORD got = 0;
	out[0] = 0;
	wjoin(p, MAX_PATH, gdir, L"ronfix\\install-id.txt", 0);
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f != INVALID_HANDLE_VALUE) {
		ReadFile(f, out, 32, &got, NULL);
		CloseHandle(f);
	}
	int ok = got == 32;
	for (DWORD k = 0; ok && k < 32; k++)
		ok = hexval(out[k]) >= 0;
	if (ok) {
		out[32] = 0;
		return;
	}
	unsigned char r[16];
	if (BCryptGenRandom(NULL, r, 16, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
		return;
	for (int k = 0; k < 16; k++)
		out[2 * k] = hx[r[k] >> 4], out[2 * k + 1] = hx[r[k] & 15];
	out[32] = 0;
	WCHAR d[MAX_PATH];
	wjoin(d, MAX_PATH, gdir, L"ronfix", 0);
	CreateDirectoryW(d, NULL);
	f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f != INVALID_HANDLE_VALUE) {
		DWORD w;
		WriteFile(f, out, 32, &w, NULL);
		CloseHandle(f);
	}
}

/* The names and ids the core wrote down (ronfix-ids.txt: one per line, the newest last, with many repeats), so that the server can
 * replace them: each once, the newest first. Where the list is longer than UP_IDS_MAX the oldest stay out: the core writes a player down
 * again in every run of the game he is met in, so whoever is in a new part of the log is among the newest. (Up to updater v6: the first
 * 64 KB of the list, so in a long one the newest names were missing and stayed readable.)
 * Returns 0 when there is a list that cannot be read: then no log may be sent. raw: UP_FILE_MAX bytes, seen: UP_SEEN entries. */
#define UP_IDS_MAX (96u * 1024) /* at least 7 bytes each: 14,043 at most; the server takes 20,000 */
#define UP_SEEN 32768u
static int up_ids(char *raw, DWORD *seen)
{
	WCHAR p[MAX_PATH];
	DWORD got = 0, size, cut, left = UP_IDS_MAX;
	wjoin(p, MAX_PATH, gdir, L"ronfix-ids.txt", 0);
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return GetLastError() == ERROR_FILE_NOT_FOUND; /* nobody met yet */
	size = GetFileSize(f, NULL);
	cut = size > UP_FILE_MAX ? size - UP_FILE_MAX : 0;
	int ok = size != INVALID_FILE_SIZE && SetFilePointer(f, (LONG)cut, NULL, FILE_BEGIN) == cut && ReadFile(f, raw, UP_FILE_MAX, &got, NULL);
	CloseHandle(f);
	if (!ok)
		return 0;
	zero(seen, UP_SEEN * sizeof *seen);
	for (DWORD e = got, i; e > 0; e = i ? i - 1 : 0) { /* raw[i..e) is a line */
		DWORD h = 2166136261u, n, s;
		for (i = e; i > 0 && raw[i - 1] != '\n' && raw[i - 1] != '\r'; i--)
			h = (h ^ (unsigned char)raw[i - 1]) * 16777619u;
		n = e - i;
		if (n < 3 || n > 80 || (!i && cut)) /* the last: a line cut in two */
			continue;
		for (s = h % UP_SEEN; seen[s]; s = (s + 1) % UP_SEEN) {
			DWORD at = seen[s] - 1, k = 0;
			while (k < n && at + k < got && raw[at + k] == raw[i + k])
				k++;
			if (k == n && (at + n == got || raw[at + n] == '\n' || raw[at + n] == '\r'))
				break;
		}
		if (seen[s])
			continue;
		if (n + 4 > left)
			break;
		seen[s] = i + 1, left -= n + 4;
		up_str("id "), up_put(raw + i, n), up_str("\n");
	}
	return 1;
}
