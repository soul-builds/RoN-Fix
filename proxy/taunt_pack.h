/* The taunt pack's unpacking, shared by the updater (update.c: every IRoN player gets the pack once) and the setup
 * (setup/taunts.c: its box, and a .zip of the player's own on the command line). No CRT. Reads .zip files with our own
 * code (RFC 1951 for deflate, PKWARE's APPNOTE for the container): every offset and length is checked against the
 * file, and an entry is used only when it unpacks to exactly the size its directory names and its CRC matches. Not
 * read: encrypted entries, zip64, split archives.
 *
 * What is taken from a pack: for the numbers 101 to 999 (the game's own taunts are 1 to 100, and the chat takes three
 * digits at most) one .wav each:
 *   - the file the pack's own sound.xml names for the number, when there is one (in the .zip, or lying next to it);
 *   - else the .wav whose name starts with the number ("102 haha.wav"; of two with the same number the last one).
 * The text comes from that sound.xml too, else from the file's name. The pack's sound.xml itself is never used as the
 * game's: it would replace the Extended Edition's whole list of sounds.
 * Written: <game>\ronfix\taunts\<number>.wav, taunts.txt ("<number><TAB><text>", UTF-8) and, for the hosted pack,
 * pack.txt ("taunts <version>"); unpacked next to it (taunts.new) and put in place only when complete. The core
 * (taunts.c) adds them to the game's list at the next game start. tp_remove deletes exactly these names.
 * The including file provides nothing; everything here is tp_ / zip_ / inf_. */
#pragma clang attribute push(__attribute__((no_builtin)), apply_to = function)

#define TP_LO 101
#define TP_HI 999
#define TP_TEXT 100           /* characters of a text (TNT_TEXT in the core) */
#define TP_BASE 120           /* characters of a file's name that count */
#define TP_WAVS 5000          /* sound files looked at in one .zip */
#define TP_ONE (16u << 20)    /* bytes of one sound */
#define TP_ALL (512u << 20)   /* and of all together */
#define TP_ZIP_MAX (1u << 30) /* bytes of the .zip */
enum { TP_OK = 0, TP_OPEN = 60, TP_ZIP, TP_NONE, TP_WRITE, TP_CANCEL, TP_SIZE, TP_SWAP };

struct tp_progress { /* the setup's packs_progress has the same layout */
	volatile LONGLONG done, total;
	volatile LONG cancel;
};

static void tp_copy(void *d, const void *s, SIZE_T n)
{
	volatile unsigned char *o = (unsigned char *)d;
	const unsigned char *i = (const unsigned char *)s;
	while (n--)
		*o++ = *i++;
}
static int tp_same(const void *a, const void *b, SIZE_T n)
{
	const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
	while (n--)
		if (*x++ != *y++)
			return 0;
	return 1;
}
static WCHAR tp_low(WCHAR c) { return c >= L'A' && c <= L'Z' ? (WCHAR)(c + 32) : c; }
static int tp_wieq(const WCHAR *a, const WCHAR *b) /* equal, ASCII letters in any case */
{
	while (*a && tp_low(*a) == tp_low(*b))
		a++, b++;
	return tp_low(*a) == tp_low(*b);
}
static const WCHAR *tp_wfind(const WCHAR *s, const WCHAR *pat)
{
	for (; *s; s++) {
		int k = 0;
		while (pat[k] && s[k] == pat[k])
			k++;
		if (!pat[k])
			return s;
	}
	return 0;
}
static int tp_wstarts(const WCHAR *s, const WCHAR *p)
{
	while (*p)
		if (*s++ != *p++)
			return 0;
	return 1;
}
static void tp_wcpy(WCHAR *d, const WCHAR *s, int cap)
{
	int i = 0;
	for (; s[i] && i < cap - 1; i++)
		d[i] = s[i];
	d[i] = 0;
}
static void *tp_alloc(SIZE_T n, int zeroed) { return HeapAlloc(GetProcessHeap(), zeroed ? HEAP_ZERO_MEMORY : 0, n ? n : 1); }
static void tp_free(void *p)
{
	if (p)
		HeapFree(GetProcessHeap(), 0, p);
}
/* "<dir>\ronfix\<rest>" whether or not dir ends in a backslash; 0 = too long */
static int tp_path(WCHAR *out, const WCHAR *dir, const WCHAR *rest)
{
	int n = lstrlenW(dir), r = lstrlenW(rest), sep = n && dir[n - 1] != L'\\';
	if (n + sep + 7 + r >= MAX_PATH)
		return 0;
	wsprintfW(out, L"%ls%lsronfix\\%ls", dir, sep ? L"\\" : L"", rest);
	return 1;
}
/* a whole file into memory (with a 0 behind it), at most cap bytes */
static unsigned char *tp_slurp(const WCHAR *p, DWORD *n, DWORD cap)
{
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	*n = 0;
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	DWORD size = GetFileSize(f, NULL), got = 0;
	unsigned char *b = size != INVALID_FILE_SIZE && size <= cap ? (unsigned char *)tp_alloc((SIZE_T)size + 2, 0) : 0;
	if (b && (!ReadFile(f, b, size, &got, NULL) || got != size))
		tp_free(b), b = 0;
	CloseHandle(f);
	if (b)
		b[size] = 0, b[size + 1] = 0, *n = size;
	return b;
}
static int tp_write(const WCHAR *p, const void *d, DWORD n)
{
	WCHAR tmp[MAX_PATH + 8];
	DWORD w = 0;
	wsprintfW(tmp, L"%ls.tmp", p);
	HANDLE f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	int ok = WriteFile(f, d, n, &w, NULL) && w == n;
	CloseHandle(f);
	if (!ok || !MoveFileExW(tmp, p, MOVEFILE_REPLACE_EXISTING)) {
		DeleteFileW(tmp);
		return 0;
	}
	return 1;
}

/* ------------------------------------------------------------------ deflate: inflate.h */
#include "inflate.h"

static unsigned zip_crc(const unsigned char *d, SIZE_T n)
{
	static unsigned t[256];
	if (!t[1])
		for (unsigned i = 0; i < 256; i++) {
			unsigned c = i;
			for (int k = 0; k < 8; k++)
				c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
			t[i] = c;
		}
	unsigned c = 0xFFFFFFFFu;
	while (n--)
		c = t[(c ^ *d++) & 0xFF] ^ (c >> 8);
	return ~c;
}

/* ------------------------------------------------------------------ the container */
struct zip {
	const unsigned char *d;
	SIZE_T n, dir; /* dir = the central directory */
	unsigned entries;
};
struct zip_entry {
	const char *name; /* not ended */
	unsigned name_len, flags, method, crc, packed, size, local;
};
static unsigned zip_u16(const unsigned char *p) { return p[0] | (unsigned)p[1] << 8; }
static unsigned zip_u32(const unsigned char *p) { return zip_u16(p) | zip_u16(p + 2) << 16; }

static int zip_open(struct zip *z, const unsigned char *d, SIZE_T n)
{
	z->d = d, z->n = n;
	if (n < 22)
		return 0;
	SIZE_T low = n > 22 + 65535 ? n - 22 - 65535 : 0;
	for (SIZE_T i = n - 22;; i--) {
		if (zip_u32(d + i) == 0x06054b50 && zip_u16(d + i + 20) <= n - i - 22) {
			SIZE_T size = zip_u32(d + i + 12), at = zip_u32(d + i + 16);
			z->entries = zip_u16(d + i + 10);
			z->dir = at;
			return zip_u16(d + i + 4) == 0 && at <= i && size <= i - at;
		}
		if (i == low)
			return 0;
	}
}
/* the entry at *at in the directory, *at moved behind it; 0 = damaged */
static int zip_next(const struct zip *z, SIZE_T *at, struct zip_entry *e)
{
	if (*at > z->n || z->n - *at < 46 || zip_u32(z->d + *at) != 0x02014b50)
		return 0;
	const unsigned char *p = z->d + *at;
	SIZE_T all = 46 + (SIZE_T)zip_u16(p + 28) + zip_u16(p + 30) + zip_u16(p + 32);
	if (all > z->n - *at)
		return 0;
	e->flags = zip_u16(p + 8), e->method = zip_u16(p + 10), e->crc = zip_u32(p + 16), e->packed = zip_u32(p + 20);
	e->size = zip_u32(p + 24), e->local = zip_u32(p + 42), e->name = (const char *)p + 46, e->name_len = zip_u16(p + 28);
	*at += all;
	return 1;
}
/* an entry's contents (with two 0 bytes behind it); 0 = damaged, encrypted, bigger than cap */
static unsigned char *zip_read(const struct zip *z, const struct zip_entry *e, DWORD cap)
{
	if ((e->flags & 1) || (e->method != 0 && e->method != 8) || e->size > cap || e->local > z->n || z->n - e->local < 30)
		return 0;
	const unsigned char *p = z->d + e->local;
	if (zip_u32(p) != 0x04034b50)
		return 0;
	SIZE_T at = (SIZE_T)e->local + 30 + zip_u16(p + 26) + zip_u16(p + 28);
	if (at > z->n || e->packed > z->n - at || (e->method == 0 && e->packed != e->size))
		return 0;
	unsigned char *o = (unsigned char *)tp_alloc((SIZE_T)e->size + 2, 0);
	if (!o)
		return 0;
	int ok = 1;
	if (e->method == 0)
		tp_copy(o, z->d + at, e->size);
	else
		ok = inflate_all(z->d + at, e->packed, o, e->size);
	if (!ok || zip_crc(o, e->size) != e->crc) {
		tp_free(o);
		return 0;
	}
	o[e->size] = 0, o[e->size + 1] = 0;
	return o;
}

/* ------------------------------------------------------------------ the taunts in a pack */
struct tp_wav {
	struct zip_entry e;
	WCHAR base[TP_BASE];
};
struct tp_row {
	int wav; /* index + 1 into the .zip's sounds, 0 = none */
	WCHAR file[TP_BASE], text[TP_TEXT + 1]; /* what the pack's sound.xml says */
};

/* a name without its folders and the blanks around it */
static void tp_base(const WCHAR *p, WCHAR *out)
{
	const WCHAR *b = p;
	for (; *p; p++)
		if (*p == L'\\' || *p == L'/')
			b = p + 1;
	while (*b == L' ')
		b++;
	tp_wcpy(out, b, TP_BASE);
	for (int n = lstrlenW(out); n && out[n - 1] == L' ';)
		out[--n] = 0;
}
/* the number a name starts with; 0 = none (or not one a taunt can have) */
static int tp_number(const WCHAR *base)
{
	int n = 0, i = 0;
	for (; base[i] >= L'0' && base[i] <= L'9' && i < 4; i++)
		n = n * 10 + (base[i] - L'0');
	return i && i < 4 && n >= TP_LO && n <= TP_HI ? n : 0;
}
static int tp_is_wav(const WCHAR *base)
{
	int n = lstrlenW(base);
	return n > 4 && tp_wieq(base + n - 4, L".wav");
}
/* a text on one line: blanks and control characters to single spaces, none at the ends, cut to TP_TEXT characters */
static void tp_tidy(const WCHAR *in, int n, WCHAR *out)
{
	int k = 0, gap = 0;
	for (int i = 0; i < n && in[i]; i++) {
		if (in[i] <= L' ' || in[i] == 0xA0) {
			gap = k > 0;
			continue;
		}
		if (k + gap >= TP_TEXT) { /* too long: ends in "..." */
			while (k > TP_TEXT - 3)
				k--;
			if (k && out[k - 1] >= 0xD800 && out[k - 1] < 0xDC00)
				k--;
			out[k++] = L'.', out[k++] = L'.', out[k++] = L'.';
			break;
		}
		if (gap)
			out[k++] = L' ', gap = 0;
		out[k++] = in[i];
	}
	out[k] = 0;
}
/* "102 haha_you.wav" -> "haha you" */
static void tp_name_text(const WCHAR *base, WCHAR *out)
{
	WCHAR t[TP_BASE];
	int n;
	while (*base >= L'0' && *base <= L'9')
		base++;
	while (*base == L' ' || *base == L'-' || *base == L'_' || *base == L'.')
		base++;
	tp_wcpy(t, base, TP_BASE);
	n = lstrlenW(t);
	if (tp_is_wav(t) || tp_wieq(t, L".wav") || tp_wieq(t, L"wav"))
		n = n > 4 ? n - 4 : 0;
	for (int i = 0; i < n; i++)
		if (t[i] == L'_')
			t[i] = L' ';
	tp_tidy(t, n, out);
}
/* XML text: the five names and &#N; / &#xN; to their characters, in place */
static void tp_unescape(WCHAR *s)
{
	static const WCHAR *const name[5] = { L"amp;", L"lt;", L"gt;", L"quot;", L"apos;" };
	static const WCHAR chr[5] = { L'&', L'<', L'>', L'"', L'\'' };
	WCHAR *o = s;
	while (*s) {
		if (*s == L'&') {
			int done = 0;
			for (int k = 0; k < 5 && !done; k++)
				if (tp_wstarts(s + 1, name[k]))
					*o++ = chr[k], s += 1 + lstrlenW(name[k]), done = 1;
			if (!done && s[1] == L'#') {
				int hex = s[2] == L'x' || s[2] == L'X', i = hex ? 3 : 2, digits = 0;
				unsigned long v = 0;
				for (;; i++, digits++) {
					WCHAR c = s[i];
					int d = c >= L'0' && c <= L'9' ? c - L'0' : hex && c >= L'a' && c <= L'f' ? c - L'a' + 10 : hex && c >= L'A' && c <= L'F' ? c - L'A' + 10 : -1;
					if (d < 0 || v > 0x10FFFF)
						break;
					v = v * (hex ? 16 : 10) + (unsigned long)d;
				}
				if (digits && s[i] == L';' && v && v < 0xFFFE && (v < 0xD800 || v > 0xDFFF))
					*o++ = (WCHAR)v, s += i + 1, done = 1;
			}
			if (done)
				continue;
		}
		*o++ = *s++;
	}
	*o = 0;
}
/* what stands between a and b after p and before end, unescaped; 0 = not there */
static int tp_between(const WCHAR *p, const WCHAR *end, const WCHAR *a, const WCHAR *b, WCHAR *out, int cap)
{
	const WCHAR *s = tp_wfind(p, a);
	if (!s || s >= end)
		return 0;
	s += lstrlenW(a);
	const WCHAR *e = tp_wfind(s, b);
	if (!e || e > end)
		return 0;
	int n = (int)(e - s) < cap - 1 ? (int)(e - s) : cap - 1;
	tp_copy(out, s, (SIZE_T)n * sizeof(WCHAR));
	out[n] = 0;
	tp_unescape(out);
	return 1;
}
/* the pack's own sound.xml: for each number the file it names and its text. UTF-8 (or UTF-16 with its mark), else
 * Windows-1252 */
static void tp_list(const unsigned char *d, DWORD n, struct tp_row *rows)
{
	WCHAR *t = (WCHAR *)tp_alloc(((SIZE_T)n + 2) * sizeof(WCHAR), 1);
	if (!t)
		return;
	if (n >= 2 && d[0] == 0xFF && d[1] == 0xFE)
		tp_copy(t, d + 2, (n - 2) & ~1u);
	else if (n && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, (const char *)d, (int)n, t, (int)n))
		MultiByteToWideChar(1252, 0, (const char *)d, (int)n, t, (int)n);
	for (const WCHAR *p = t; (p = tp_wfind(p, L"<TAUNT ")) != 0;) {
		const WCHAR *end = tp_wfind(p, L"</TAUNT>");
		WCHAR v[400];
		if (!end)
			break;
		int num = 0;
		if (tp_between(p, end, L" index=\"", L"\"", v, 400))
			for (int i = 0; v[i] >= L'0' && v[i] <= L'9' && i < 4; i++)
				num = num * 10 + (v[i] - L'0');
		if (num >= TP_LO && num <= TP_HI) {
			if (tp_between(p, end, L" file=\"", L"\"", v, 400))
				tp_base(v, rows[num].file);
			if (tp_between(p, end, L"<STRING>", L"</STRING>", v, 400))
				tp_tidy(v, lstrlenW(v), rows[num].text);
		}
		p = end + 8;
	}
	tp_free(t);
}

/* everything the pack wrote in one of its folders, by name; the folder too when that leaves it empty */
static void tp_clear(const WCHAR *dir, const WCHAR *folder)
{
	static const WCHAR *const files[] = { L"taunts.txt", L"pack.txt", L"taunts.txt.tmp", L"pack.txt.tmp" };
	WCHAR p[MAX_PATH], rest[64];
	for (int k = TP_LO; k <= TP_HI; k++) {
		wsprintfW(rest, L"%ls\\%d.wav", folder, k);
		if (tp_path(p, dir, rest))
			DeleteFileW(p);
	}
	for (int k = 0; k < 4; k++) {
		wsprintfW(rest, L"%ls\\%ls", folder, files[k]);
		if (tp_path(p, dir, rest))
			DeleteFileW(p);
	}
	if (tp_path(p, dir, folder))
		RemoveDirectoryW(p); /* only if empty */
}
/* the pack, an unfinished one, and the core's copies of the game's list */
static __attribute__((unused)) void tp_remove(const WCHAR *dir)
{
	static const WCHAR *const copies[] = { L"", L".7", L".10", L".12", L".16" };
	WCHAR p[MAX_PATH], rest[40];
	tp_clear(dir, L"taunts");
	tp_clear(dir, L"taunts.new");
	for (int k = 0; k < 5; k++) {
		wsprintfW(rest, L"sound-ronfix.xml%ls", copies[k]);
		if (tp_path(p, dir, rest))
			DeleteFileW(p);
	}
}
/* how many taunts are in */
static int tp_count(const WCHAR *dir)
{
	WCHAR p[MAX_PATH];
	DWORD n = 0;
	int lines = 0;
	unsigned char *t = tp_path(p, dir, L"taunts\\taunts.txt") ? tp_slurp(p, &n, 1 << 20) : 0;
	for (DWORD i = 0; t && i < n; i++)
		lines += t[i] == '\n';
	tp_free(t);
	return lines;
}
/* the version of the hosted pack that is in: 0 = none, -1 = a pack of the player's own (left alone by the updater) */
static int tp_version(const WCHAR *dir)
{
	WCHAR p[MAX_PATH];
	DWORD n = 0;
	unsigned char *t = tp_path(p, dir, L"taunts\\pack.txt") ? tp_slurp(p, &n, 256) : 0;
	int v = 0;
	if (t && n > 7 && tp_same(t, "taunts ", 7))
		for (DWORD i = 7; i < n && t[i] >= '0' && t[i] <= '9'; i++)
			v = v * 10 + (t[i] - '0');
	tp_free(t);
	return v > 0 ? v : tp_count(dir) ? -1 : 0;
}

/* the sounds and the list of an opened .zip into ronfix\taunts.new; 0 = done */
static int tp_unpack(const WCHAR *dir, const WCHAR *zipfile, const struct zip *z, struct tp_wav *wavs, struct tp_row *rows,
                     int version, struct tp_progress *pr)
{
	struct zip_entry e;
	SIZE_T at = z->dir;
	int nwav = 0, usable = 0;
	unsigned char *list = 0;
	DWORD listn = 0;
	for (unsigned i = 0; i < z->entries && zip_next(z, &at, &e); i++) {
		WCHAR name[400], base[TP_BASE];
		int n = e.name_len ? MultiByteToWideChar(e.flags & 0x800 ? CP_UTF8 : 437, 0, e.name, (int)e.name_len, name, 399) : 0;
		if (n <= 0)
			continue;
		name[n] = 0;
		tp_base(name, base);
		if (!list && tp_wieq(base, L"sound.xml")) {
			list = zip_read(z, &e, 4u << 20);
			listn = e.size;
		} else if (tp_is_wav(base) && nwav < TP_WAVS) {
			tp_copy(&wavs[nwav].e, &e, sizeof e);
			tp_wcpy(wavs[nwav++].base, base, TP_BASE);
		}
	}
	if (!list && zipfile) { /* lying next to the .zip */
		WCHAR p[MAX_PATH];
		int k = lstrlenW(zipfile);
		while (k > 0 && zipfile[k - 1] != L'\\')
			k--;
		if (k > 0 && k < MAX_PATH - 12) {
			tp_copy(p, zipfile, (SIZE_T)k * sizeof(WCHAR));
			tp_wcpy(p + k, L"sound.xml", 12);
			list = tp_slurp(p, &listn, 4u << 20);
		}
	}
	if (list) {
		tp_list(list, listn, rows);
		tp_free(list);
	}
	for (int k = TP_LO; k <= TP_HI; k++) /* the file the list names */
		for (int i = 0; i < nwav && rows[k].file[0] && !rows[k].wav; i++)
			if (tp_wieq(wavs[i].base, rows[k].file))
				rows[k].wav = i + 1;
	for (int i = nwav - 1; i >= 0; i--) { /* else the number in the name */
		int k = tp_number(wavs[i].base);
		if (k && !rows[k].wav) {
			rows[k].wav = i + 1;
			if (tp_number(rows[k].file) != k) /* the list is about another file (the game's own list, say) */
				rows[k].text[0] = 0;
		}
	}
	unsigned long long all = 0;
	for (int k = TP_LO; k <= TP_HI; k++)
		if (rows[k].wav)
			usable++, all += wavs[rows[k].wav - 1].e.size;
	if (!usable)
		return TP_NONE;
	if (all > TP_ALL)
		return TP_SIZE;
	if (pr)
		pr->done = 0, pr->total = (LONGLONG)all;

	WCHAR p[MAX_PATH], rest[40];
	tp_clear(dir, L"taunts.new");
	if (!tp_path(p, dir, L"taunts.new") || (!CreateDirectoryW(p, NULL) && GetLastError() != ERROR_ALREADY_EXISTS))
		return TP_WRITE;
	char *txt = (char *)tp_alloc(1000 * (TP_TEXT * 3 + 8), 0);
	int tn = 0, wrote = 0, err = txt ? 0 : TP_WRITE;
	for (int k = TP_LO; k <= TP_HI && !err; k++) {
		if (!rows[k].wav)
			continue;
		const struct tp_wav *w = &wavs[rows[k].wav - 1];
		if (pr && pr->cancel) {
			err = TP_CANCEL;
			break;
		}
		unsigned char *d = zip_read(z, &w->e, TP_ONE);
		if (d && w->e.size >= 44 && tp_same(d, "RIFF", 4) && tp_same(d + 8, "WAVE", 4)) { /* a damaged one is left out */
			DWORD got = 0;
			wsprintfW(rest, L"taunts.new\\%d.wav", k);
			HANDLE f = tp_path(p, dir, rest) ? CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL) : INVALID_HANDLE_VALUE;
			if (f == INVALID_HANDLE_VALUE)
				err = TP_WRITE;
			else {
				if (!WriteFile(f, d, w->e.size, &got, NULL) || got != w->e.size)
					err = TP_WRITE;
				CloseHandle(f);
			}
			if (!rows[k].text[0])
				tp_name_text(w->base, rows[k].text);
			if (!rows[k].text[0])
				wsprintfW(rows[k].text, L"Taunt %d", k);
			tn += wsprintfA(txt + tn, "%d\t", k);
			tn += WideCharToMultiByte(CP_UTF8, 0, rows[k].text, lstrlenW(rows[k].text), txt + tn, TP_TEXT * 3, NULL, NULL);
			txt[tn++] = '\r', txt[tn++] = '\n';
			wrote++;
		}
		tp_free(d);
		if (pr)
			pr->done += w->e.size; /* only this thread writes it; the window reads it for its bar */
	}
	if (!err && !wrote)
		err = TP_NONE;
	if (!err && !(tp_path(p, dir, L"taunts.new\\taunts.txt") && tp_write(p, txt, (DWORD)tn)))
		err = TP_WRITE;
	if (!err && version > 0) {
		char v[32];
		int vn = wsprintfA(v, "taunts %d\r\n", version);
		if (!(tp_path(p, dir, L"taunts.new\\pack.txt") && tp_write(p, v, (DWORD)vn)))
			err = TP_WRITE;
	}
	tp_free(txt);
	return err;
}

/* a .zip into the game folder (version > 0: the hosted pack of that version); 0 = done, else a reason, with the pack
 * that was there before left as it is */
static int tp_install(const WCHAR *dir, const WCHAR *zipfile, int version, struct tp_progress *pr)
{
	int err = TP_OPEN;
	HANDLE f = CreateFileW(zipfile, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return err;
	DWORD high = 0, n = GetFileSize(f, &high);
	HANDLE m = !high && n && n <= TP_ZIP_MAX ? CreateFileMappingW(f, NULL, PAGE_READONLY, 0, 0, NULL) : NULL;
	const unsigned char *d = m ? (const unsigned char *)MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0) : 0;
	struct tp_wav *wavs = (struct tp_wav *)tp_alloc(TP_WAVS * sizeof *wavs, 0);
	struct tp_row *rows = (struct tp_row *)tp_alloc((TP_HI + 1) * sizeof *rows, 1);
	struct zip z;
	if (!m && n)
		err = high || n > TP_ZIP_MAX ? TP_SIZE : TP_OPEN;
	else if (!d || !wavs || !rows)
		err = n ? TP_OPEN : TP_ZIP;
	else
		err = zip_open(&z, d, n) ? tp_unpack(dir, zipfile, &z, wavs, rows, version, pr) : TP_ZIP;
	tp_free(wavs);
	tp_free(rows);
	if (d)
		UnmapViewOfFile(d);
	if (m)
		CloseHandle(m);
	CloseHandle(f);
	if (!err) { /* complete: in place of the one before */
		WCHAR from[MAX_PATH], to[MAX_PATH];
		int ok = tp_path(from, dir, L"taunts.new") && tp_path(to, dir, L"taunts"), moved = 0;
		tp_clear(dir, L"taunts");
		for (int k = 0; ok && k < 20 && !(moved = MoveFileExW(from, to, 0)); k++)
			Sleep(150); /* a virus scanner may still look at the new files */
		if (!moved)
			err = TP_SWAP;
	}
	if (err)
		tp_clear(dir, L"taunts.new");
	return err;
}

#pragma clang attribute pop
