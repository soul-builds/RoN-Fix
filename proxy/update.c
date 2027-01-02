/* RoN-Fix updater: ronfix-update.dll (updater v1, 2026-11-26).
 *
 * Loaded by the loader (CrossplayNetLib.dll) on a background thread, some seconds after the game started, and
 * only when ronfix.ini [update] Enabled is not 0; the core loads it for the main menu's button (versionmenu.c). Kept out of the loader because the loader is a static import
 * of the game: if Windows (Smart App Control) refuses a file, it must be this optional one, never the one the
 * game cannot start without (2026-11-26: an unsigned loader with this code in it was blocked, error 4551).
 *
 * ronfix_update(game folder, log handle): fetches manifest.txt + manifest.txt.sig from the release feed (GitHub
 * Releases of soul-builds/RoN-Fix (named RoN-Fix-Releases until 2026-11-27; GitHub redirects the old name),
 * or ronfix.ini [update] Url), checks the ECDSA P-256 signature
 * against the public keys in update_keys.h, downloads the files that changed, checks every SHA-256 and swaps
 * them in for the next start. Files in use are renamed into ronfix\previous\ first; Windows allows that for
 * loaded DLLs. Only RoN-Fix's own files can be targets (target_ok). No CRT.
 *
 * After the update check it also removes the ReShade that RoN-Fix 0.12's "better graphics" option installed
 * (graphics_cleanup): the setup has done that since 0.13, but players who only ever update never run the setup.
 * Since v5 it also fetches the Rise of Babel taunts once (taunts_update), for the same players. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#include "update_keys.h"
#include "graphics012.h"
#include "shortcuts.h"
#include "taunt_pack.h"
#include "cbp_clean.h"

/* v2 (RoN-Fix 0.15): a release Windows refused is tried again only after a week
 * v3: removes 0.12's better graphics (ReShade) for players who only ever update */
#define UPDATER_VERSION 8 /* 4 (IRoN 1.1): Steam's shortcuts to the game get IRoN's icon, once
                            * 5 (IRoN 2.2): the Rise of Babel taunts, fetched once
                            * 6: the Community Balance Patch's files taken off the PC, at every start (cbp_clean.h)
                            * 7 (IRoN 2.5.5): ronfix_check, for the main menu's update button and the Start menu app; ronfix_look, the
                            *    same without fetching or changing anything, for players who switched automatic updates off;
                            *    the game's crashes from Windows' own list (crashlist.c); a log goes out with every name to hide (up_ids)
                            * 8: ronfix_art, the enhanced graphics' files for a player who chose them (artpack.c) */
#define REFUSED_RETRY_DAYS 7
#define FEED_DEFAULT L"https://github.com/soul-builds/RoN-Fix/releases/latest/download/"
/* RoN-Fix's log server (logserver/, Cloudflare account of soul_builds, deployed 2026-11-27). Only used with
 * ronfix.ini [upload] Consent=1. */
#define LOGS_DEFAULT L"https://ronfix-logs.ronfix-logs.workers.dev/v1/upload"
#define MAX_MANIFEST (64 * 1024)
#define MAX_FILE (48u * 1024 * 1024)
#define MAX_FILES 16
#define NAME_MAX_ 60

static WCHAR gdir[MAX_PATH]; /* game folder, ends in '\' */
static WCHAR ini[MAX_PATH];
static HANDLE ulog = INVALID_HANDLE_VALUE;

#include "ronfix_util.h"
#include "upload.h"

/* ------------------------------------------------------------------ hashes and signatures */
static BCRYPT_ALG_HANDLE sha_alg, ec_alg;

static int sha_begin(BCRYPT_HASH_HANDLE *h)
{
	if (!sha_alg && BCryptOpenAlgorithmProvider(&sha_alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) != 0) {
		sha_alg = 0;
		return 0;
	}
	return BCryptCreateHash(sha_alg, h, NULL, 0, NULL, 0, 0) == 0;
}

static int sha_end(BCRYPT_HASH_HANDLE h, unsigned char out[32])
{
	int ok = BCryptFinishHash(h, out, 32, 0) == 0;
	BCryptDestroyHash(h);
	return ok;
}

static int sha_buf(const void *p, DWORD n, unsigned char out[32])
{
	BCRYPT_HASH_HANDLE h;
	if (!sha_begin(&h))
		return 0;
	BCryptHashData(h, (PUCHAR)p, n, 0);
	return sha_end(h, out);
}

/* A buffer of its own for every call: a check from the menu (ronfix_check) can run beside the loader's thread, which fetches the taunts or
 * sends the logs. On the heap, as so much on the stack needs the CRT's probe. */


/* SHA-256 of a file; 0 if it cannot be read (missing) */
static int sha_file(const WCHAR *path, unsigned char out[32])
{
	unsigned char *chunk;
	BCRYPT_HASH_HANDLE h;
	DWORD got;
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	if (!(chunk = HeapAlloc(GetProcessHeap(), 0, CHUNK)) || !sha_begin(&h)) {
		if (chunk)
			HeapFree(GetProcessHeap(), 0, chunk);
		CloseHandle(f);
		return 0;
	}
	while (ReadFile(f, chunk, CHUNK, &got, NULL) && got)
		BCryptHashData(h, chunk, got, 0);
	CloseHandle(f);
	HeapFree(GetProcessHeap(), 0, chunk);
	return sha_end(h, out);
}

#ifdef RONFIX_TEST
static const unsigned char *test_keys[2];
#endif

/* which key signed it: 1 primary, 2 backup, 0 none */
static int sig_ok(const void *data, DWORD n, const unsigned char sig[64])
{
	const unsigned char *keys[2] = { update_key_primary, update_key_backup };
	unsigned char digest[32];
#ifdef RONFIX_TEST
	if (test_keys[0])
		keys[0] = test_keys[0], keys[1] = test_keys[1] ? test_keys[1] : test_keys[0];
#endif
	if (!ec_alg && BCryptOpenAlgorithmProvider(&ec_alg, BCRYPT_ECDSA_P256_ALGORITHM, NULL, 0) != 0) {
		ec_alg = 0;
		return 0;
	}
	if (!sha_buf(data, n, digest))
		return 0;
	for (int k = 0; k < 2; k++) {
		BCRYPT_KEY_HANDLE key;
		if (BCryptImportKeyPair(ec_alg, NULL, BCRYPT_ECCPUBLIC_BLOB, &key, (PUCHAR)keys[k], 72, 0) != 0)
			continue;
		long st = BCryptVerifySignature(key, NULL, digest, 32, (PUCHAR)sig, 64, 0);
		BCryptDestroyKey(key);
		if (st == 0)
			return k + 1;
	}
	return 0;
}

/* ------------------------------------------------------------------ manifest
 *   ronfix-manifest 1
 *   version <release number, integer>
 *   name <shown name, e.g. 0.7>
 *   game <riseofnations.exe TimeDateStamp hex> <SizeOfImage hex>     (optional, repeatable: builds it is for)
 *   file <target path in the game folder> <asset name in the feed> <sha256 hex> <size>
 * Unknown lines are ignored (newer manifests stay readable). */
struct mfile {
	char target[NAME_MAX_ + 4];
	char asset[NAME_MAX_ + 4];
	unsigned char sha[32];
	DWORD size;
	int changed;
};
static struct manifest {
	int version;
	char name[32];
	int ngame;
	DWORD game_stamp[4], game_size[4];
	int nfiles;
	struct mfile f[MAX_FILES];
} man;

static int name_char(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
}

static int name_ok(const char *s)
{
	int n = 0;
	for (; s[n]; n++)
		if (!name_char(s[n]) || n >= NAME_MAX_)
			return 0;
	return n > 0 && s[0] != '.';
}

/* Where an update may write: the loader, the sound stand-in, and RoN-Fix's own files (ronfix-*, ronfix\*).
 * Never the originals (*_orig.dll) or game data: a stolen key still cannot replace arbitrary game files. */
static int target_ok(const char *t)
{
	if (streq(t, "CrossplayNetLib.dll") || streq(t, "dssl.dll"))
		return 1;
	if (starts(t, "ronfix\\"))
		return name_ok(t + 7);
	return starts(t, "ronfix-") && name_ok(t);
}

static int parse_hex32(const char *s, DWORD *v)
{
	DWORD x = 0;
	int n = 0;
	for (; s[n]; n++) {
		int d = hexval(s[n]);
		if (d < 0 || n >= 8)
			return 0;
		x = x << 4 | (DWORD)d;
	}
	*v = x;
	return n > 0;
}

static int parse_dec(const char *s, DWORD *v)
{
	DWORD x = 0;
	int n = 0;
	for (; s[n]; n++) {
		if (s[n] < '0' || s[n] > '9' || n >= 9)
			return 0;
		x = x * 10 + (DWORD)(s[n] - '0');
	}
	*v = x;
	return n > 0;
}

/* splits one line in place into up to 6 words */
static int words(char *line, char **w)
{
	int n = 0;
	char *p = line;
	while (*p && n < 6) {
		while (*p == ' ' || *p == '\t')
			*p++ = 0;
		if (!*p)
			break;
		w[n++] = p;
		while (*p && *p != ' ' && *p != '\t')
			p++;
	}
	return n;
}

/* text is modified. 1 = ok */
static int parse_manifest(char *text, long len, struct manifest *m)
{
	char *w[6];
	int first = 1;
	zero(m, sizeof *m);
	m->version = -1;
	text[len] = 0;
	for (char *line = text; line && *line;) {
		char *next = line;
		while (*next && *next != '\n')
			next++;
		if (*next)
			*next++ = 0;
		else
			next = 0;
		for (char *e = line; *e; e++)
			if (*e == '\r')
				*e = 0;
		int n = words(line, w);
		if (first) {
			if (n != 2 || !streq(w[0], "ronfix-manifest") || !streq(w[1], "1"))
				return 0;
			first = 0;
		} else if (n == 2 && streq(w[0], "version")) {
			DWORD v;
			if (!parse_dec(w[1], &v))
				return 0;
			m->version = (int)v;
		} else if (n == 2 && streq(w[0], "name")) {
			int k = 0;
			for (; w[1][k] && k < 31; k++)
				m->name[k] = name_char(w[1][k]) ? w[1][k] : '?';
			m->name[k] = 0;
		} else if (n == 3 && streq(w[0], "game")) {
			if (m->ngame >= 4 || !parse_hex32(w[1], &m->game_stamp[m->ngame]) || !parse_hex32(w[2], &m->game_size[m->ngame]))
				return 0;
			m->ngame++;
		} else if (n >= 1 && streq(w[0], "file")) {
			struct mfile *f = &m->f[m->nfiles];
			if (n != 5 || m->nfiles >= MAX_FILES || !target_ok(w[1]) || !name_ok(w[2]) || lstrlenA(w[3]) != 64 ||
			    !parse_dec(w[4], &f->size) || f->size > MAX_FILE)
				return 0;
			for (int k = 0; k < 32; k++) {
				int hi = hexval(w[3][2 * k]), lo = hexval(w[3][2 * k + 1]);
				if (hi < 0 || lo < 0)
					return 0;
				f->sha[k] = (unsigned char)(hi << 4 | lo);
			}
			lstrcpynA(f->target, w[1], sizeof f->target);
			lstrcpynA(f->asset, w[2], sizeof f->asset);
			m->nfiles++;
		}
		line = next;
	}
	return !first && m->version >= 0 && m->nfiles > 0;
}

/* ------------------------------------------------------------------ install state */
static int installed_version(void)
{
	WCHAR p[MAX_PATH];
	char b[32];
	DWORD got = 0, v = 0;
	if (!wjoin(p, MAX_PATH, gdir, L"ronfix\\version.txt", 0))
		return 0;
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	ReadFile(f, b, sizeof b - 1, &got, NULL);
	CloseHandle(f);
	b[got] = 0;
	for (DWORD k = 0; k < got && b[k] >= '0' && b[k] <= '9'; k++)
		v = v * 10 + (DWORD)(b[k] - '0');
	return (int)v;
}

static void write_version(const struct manifest *m)
{
	WCHAR p[MAX_PATH], t[MAX_PATH];
	char b[64];
	DWORD w;
	int n = wsprintfA(b, "%d %s\r\n", m->version, m->name);
	if (!wjoin(p, MAX_PATH, gdir, L"ronfix\\version.txt", 0) || !wjoin(t, MAX_PATH, gdir, L"ronfix\\version.tmp", 0))
		return;
	HANDLE f = CreateFileW(t, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return;
	WriteFile(f, b, (DWORD)n, &w, NULL);
	CloseHandle(f);
	MoveFileExW(t, p, MOVEFILE_REPLACE_EXISTING);
}

static int pe_build(const WCHAR *path, DWORD *stamp, DWORD *size)
{
	unsigned char h[1024];
	DWORD got = 0;
	HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
	                       OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	ReadFile(f, h, sizeof h, &got, NULL);
	CloseHandle(f);
	if (got < 0x40)
		return 0;
	DWORD e = *(DWORD *)(h + 0x3c);
	if (e + 24 + 60 > got)
		return 0;
	*stamp = *(DWORD *)(h + e + 8);
	*size = *(DWORD *)(h + e + 24 + 56);
	return 1;
}

#ifndef ERROR_SYSTEM_INTEGRITY_POLICY_VIOLATION
#define ERROR_SYSTEM_INTEGRITY_POLICY_VIOLATION 4551L
#endif
/* Would Windows load this DLL? Maps it as an image without running any of it (no DllMain): Smart App Control
 * and code integrity decide at that moment (error 4551 / 577). An update Windows would refuse is NOT installed,
 * because a refused loader would stop the game from starting at all. 0 = refused. */
#ifdef RONFIX_TEST
static int test_refuse_image, test_image_checks, test_day;
#endif
static int image_allowed(const WCHAR *p, DWORD *err)
{
#ifdef RONFIX_TEST
	test_image_checks++;
	if (test_refuse_image) {
		*err = ERROR_SYSTEM_INTEGRITY_POLICY_VIOLATION;
		return 0;
	}
#endif
	/* no "Bad Image" message box over the game when Windows refuses it (see loader.c quiet_load) */
	DWORD old = 0;
	BOOL set = SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &old);
	HMODULE m = LoadLibraryExW(p, NULL, DONT_RESOLVE_DLL_REFERENCES);
	DWORD e = GetLastError();
	if (set)
		SetThreadErrorMode(old, NULL);
	SetLastError(e);
	*err = 0;
	if (m) {
		FreeLibrary(m);
		return 1;
	}
	*err = GetLastError();
	return *err != ERROR_SYSTEM_INTEGRITY_POLICY_VIOLATION && *err != ERROR_INVALID_IMAGE_HASH;
}

/* MoveFileEx with a few retries: a virus scanner may hold a freshly written file for a moment */
static int move_retry(const WCHAR *from, const WCHAR *to)
{
	for (int k = 0; k < 6; k++) {
		if (MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING))
			return 1;
		DWORD e = GetLastError();
		if (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED && e != ERROR_LOCK_VIOLATION)
			return 0;
		Sleep(500);
	}
	return 0;
}

/* days since 1 March of year 0 (only differences are used): 32-bit integer arithmetic, no CRT */
static int day_number(void)
{
#ifdef RONFIX_TEST
	if (test_day)
		return test_day;
#endif
	SYSTEMTIME t;
	GetSystemTime(&t);
	int y = t.wYear - (t.wMonth <= 2), m = t.wMonth, d = t.wDay;
	int era = y / 400, yoe = y - era * 400;
	int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy;
}

/* ------------------------------------------------------------------ the update */
#ifdef RONFIX_TEST
static int test_update_result;
#endif

#define UPDATE_THERE 7 /* what a look says about a newer release that could be installed */
/* look: only the signed list is fetched, into memory; no file is downloaded, nothing on the disk is touched but the log */
static int update_check(int look)
{
	/* static: runs once, on one thread, and -nostdlib has no __chkstk for frames over 4 KB */
	static char mbuf[MAX_MANIFEST + 1], nb[600];
	static unsigned char sig[96];
	static WCHAR feed[400], url[512], p[MAX_PATH], q[MAX_PATH], wa[NAME_MAX_ + 4], wt[NAME_MAX_ + 4];
	static WCHAR target[MAX_PATH], prev[MAX_PATH], pend[MAX_PATH], state[MAX_PATH], num[16];
	DWORD status;
	int installed = installed_version();

	man.version = 0, man.name[0] = 0; /* a check may run again (ronfix_check) */
	GetPrivateProfileStringW(L"update", L"Url", FEED_DEFAULT, feed, 380, ini);
	int fl = lstrlenW(feed);
	if (fl == 0 || (feed[fl - 1] != '/' && fl + 1 < 380))
		feed[fl++] = '/', feed[fl] = 0;

	wjoin(url, 512, feed, L"manifest.txt", 0);
	long n = http_get(url, mbuf, MAX_MANIFEST, INVALID_HANDLE_VALUE, 0, &status);
	if (n < 0) {
		ulogf("update check: no manifest from %s (HTTP %lu, error %lu): offline, or no release yet", narrow(feed, nb, sizeof nb),
		      status, GetLastError());
		return 1;
	}
	wjoin(url, 512, feed, L"manifest.txt.sig", 0);
	long s = http_get(url, (char *)sig, sizeof sig, INVALID_HANDLE_VALUE, 0, &status);
	if (s != 64) {
		ulogf("update REJECTED: signature file missing or wrong size (%ld bytes, HTTP %lu)", s, status);
		return 2;
	}
	int key = sig_ok(mbuf, (DWORD)n, sig);
	if (!key) {
		ulogf("update REJECTED: the manifest's signature does not match RoN-Fix's keys");
		return 2;
	}
	if (!parse_manifest(mbuf, n, &man)) {
		ulogf("update REJECTED: signed manifest is not readable by updater v%d", UPDATER_VERSION);
		return 2;
	}
	if (man.version <= installed) {
		ulogf("up to date: installed release %d, feed has release %d (%s)", installed, man.version, man.name);
		return 0;
	}
	/* A release Windows refused on this PC (Smart App Control) is tried again only after REFUSED_RETRY_DAYS: each try
	 * test-loads its DLLs, and a refusal can show a Windows notice. A newer release is tried at once. */
	wjoin(state, MAX_PATH, gdir, L"ronfix\\update-state.ini", 0);
	int refused = (int)GetPrivateProfileIntW(L"refused", L"Release", 0, state);
	int since = day_number() - (int)GetPrivateProfileIntW(L"refused", L"Day", 0, state);
	if (refused == man.version && since >= 0 && since < REFUSED_RETRY_DAYS) {
		ulogf("RoN-Fix %s (release %d) was refused by Windows on this PC %d day(s) ago: next try in %d day(s)", man.name,
		      man.version, since, REFUSED_RETRY_DAYS - since);
		return 6;
	}
	if (man.ngame) {
		DWORD st = 0, sz = 0;
		int match = 0;
		wjoin(p, MAX_PATH, gdir, L"riseofnations.exe", 0);
		if (pe_build(p, &st, &sz))
			for (int k = 0; k < man.ngame; k++)
				match |= man.game_stamp[k] == st && man.game_size[k] == sz;
		if (!match) {
			ulogf("RoN-Fix %s is for another game build (this exe: %08lx/%lx): not installed", man.name, st, sz);
			return 3;
		}
	}
	ulogf("RoN-Fix %s (release %d) is available, installed release %d; signed with the %s key", man.name, man.version,
	      installed, key == 1 ? "primary" : "backup");
	if (look) {
		ulogf("only looked: nothing fetched, nothing changed (automatic updates are off; the main menu tells the player)");
		return UPDATE_THERE;
	}

	/* 1. which files differ */
	int changed = 0;
	for (int k = 0; k < man.nfiles; k++) {
		unsigned char cur[32];
		struct mfile *f = &man.f[k];
		widen(f->target, wt, NAME_MAX_ + 4);
		wjoin(p, MAX_PATH, gdir, wt, 0);
		f->changed = 1;
		if (sha_file(p, cur)) {
			int same = 1;
			for (int b = 0; b < 32; b++)
				same &= cur[b] == f->sha[b];
			f->changed = !same;
		}
		changed += f->changed;
	}
	/* 2. download them into ronfix\pending */
	wjoin(p, MAX_PATH, gdir, L"ronfix", 0);
	CreateDirectoryW(p, NULL);
	wjoin(p, MAX_PATH, gdir, L"ronfix\\pending", 0);
	CreateDirectoryW(p, NULL);
	wjoin(p, MAX_PATH, gdir, L"ronfix\\previous", 0);
	CreateDirectoryW(p, NULL);
	for (int k = 0; k < man.nfiles; k++) {
		struct mfile *f = &man.f[k];
		BCRYPT_HASH_HANDLE h;
		unsigned char got[32];
		int same = 1;
		if (!f->changed)
			continue;
		widen(f->asset, wa, NAME_MAX_ + 4);
		wjoin(url, 512, feed, wa, 0);
		wjoin(p, MAX_PATH, gdir, L"ronfix\\pending\\", wa);
		wjoin(q, MAX_PATH, p, L".part", 0);
		HANDLE out = CreateFileW(q, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (out == INVALID_HANDLE_VALUE || !sha_begin(&h)) {
			if (out != INVALID_HANDLE_VALUE)
				CloseHandle(out);
			ulogf("update stopped: cannot write %s (error %lu)", narrow(q, nb, sizeof nb), GetLastError());
			return 4;
		}
		long len = http_get(url, 0, f->size, out, h, &status);
		CloseHandle(out);
		sha_end(h, got);
		for (int b = 0; b < 32; b++)
			same &= got[b] == f->sha[b];
		if (len != (long)f->size || !same) {
			DeleteFileW(q);
			ulogf("update stopped: %s %s (got %ld of %lu bytes, HTTP %lu)", f->asset,
			      len < 0 ? "did not download" : "does not match the manifest", len, f->size, status);
			return 4;
		}
		if (!move_retry(q, p)) {
			DeleteFileW(q);
			ulogf("update stopped: cannot move %s into place (error %lu)", f->asset, GetLastError());
			return 4;
		}
		int tl = lstrlenA(f->target);
		DWORD ce;
		if (tl > 4 && lower_w((WCHAR)f->target[tl - 3]) == 'd' && lower_w((WCHAR)f->target[tl - 2]) == 'l' &&
		    lower_w((WCHAR)f->target[tl - 1]) == 'l' && !image_allowed(p, &ce)) {
			DeleteFileW(p);
			ulogf("update NOT installed: Windows would refuse to load the new %s (error %lu, Smart App Control or code "
			      "integrity); keeping RoN-Fix %d as it is, next try in %d days", f->target, ce, installed, REFUSED_RETRY_DAYS);
			wsprintfW(num, L"%d", man.version);
			WritePrivateProfileStringW(L"refused", L"Release", num, state);
			wsprintfW(num, L"%d", day_number());
			WritePrivateProfileStringW(L"refused", L"Day", num, state);
			return 6;
		}
	}
	/* 3. swap: the loader itself last, so a half-done swap never leaves a new loader with old files */
	int moved_old[MAX_FILES], moved_new[MAX_FILES], order[MAX_FILES], no = 0;
	for (int k = 0; k < man.nfiles; k++)
		if (man.f[k].changed && !streq(man.f[k].target, "CrossplayNetLib.dll"))
			order[no++] = k;
	for (int k = 0; k < man.nfiles; k++)
		if (man.f[k].changed && streq(man.f[k].target, "CrossplayNetLib.dll"))
			order[no++] = k;
	int fail = -1;
	for (int i = 0; i < no; i++) {
		struct mfile *f = &man.f[order[i]];
		moved_old[i] = moved_new[i] = 0;
		widen(f->target, wt, NAME_MAX_ + 4);
		widen(f->asset, wa, NAME_MAX_ + 4);
		wjoin(target, MAX_PATH, gdir, wt, 0);
		wjoin(prev, MAX_PATH, gdir, L"ronfix\\previous\\", wa);
		wjoin(pend, MAX_PATH, gdir, L"ronfix\\pending\\", wa);
		if (GetFileAttributesW(target) != INVALID_FILE_ATTRIBUTES) {
			if (!move_retry(target, prev)) {
				fail = i;
				break;
			}
			moved_old[i] = 1;
		}
		if (!move_retry(pend, target)) {
			fail = i;
			break;
		}
		moved_new[i] = 1;
	}
	if (fail >= 0) {
		DWORD e = GetLastError();
		for (int i = fail; i >= 0; i--) { /* undo in reverse */
			struct mfile *f = &man.f[order[i]];
			widen(f->target, wt, NAME_MAX_ + 4);
			widen(f->asset, wa, NAME_MAX_ + 4);
			wjoin(target, MAX_PATH, gdir, wt, 0);
			wjoin(prev, MAX_PATH, gdir, L"ronfix\\previous\\", wa);
			wjoin(pend, MAX_PATH, gdir, L"ronfix\\pending\\", wa);
			if (moved_new[i])
				move_retry(target, pend);
			if (moved_old[i])
				move_retry(prev, target);
		}
		ulogf("update stopped while swapping %s (error %lu): every file put back as it was", man.f[order[fail]].target, e);
		return 5;
	}
	write_version(&man);
	ulogf("updated to RoN-Fix %s (release %d): %d of %d files replaced (old ones in ronfix\\previous); active from the next start",
	      man.name, man.version, changed, man.nfiles);
	return 0;
}

/* ------------------------------------------------------------------ 0.12's better graphics (ReShade): removal
 * RoN-Fix 0.12's setup could install ReShade 6.8.0 as dxgi.dll. With the Steam overlay on, ReShade can stop the
 * game at start-up, so 0.13 took the option out and its setup removes the files (setup/graphics.c). A player who
 * only ever updates never runs that setup, so the updater removes them too, once per game start. The files and the
 * rules are in graphics012.h: only with the marker file 0.12 wrote, dxgi.dll only when it is byte for byte ReShade
 * 6.8.0's file, the shader folders only when empty.
 *
 * The updater runs inside the game, and the game has that dxgi.dll loaded: Windows refuses to delete a loaded DLL
 * but lets it be renamed. So for most players it takes two game starts:
 *   1. dxgi.dll is moved to ronfix\previous (GFX_ASIDE), which switches ReShade off from the next start. Nothing
 *      else is touched: ReShade is still at work in this process (it reads its shaders again when the display is
 *      set up anew, keeps ReShade.log open and writes ReShade.ini back when the game closes).
 *   2. ReShade is no longer loaded: the moved DLL, the listed files, the empty folders and the marker go.
 * When dxgi.dll is not loaded, deleting it works and everything goes in one start.
 *
 * One difference from the setup, where the player pressed Install: if a dxgi.dll is there that is NOT ours, the
 * player may run their own ReShade on the ini and shaders 0.12 left, so here nothing at all is removed (the setup
 * removes the listed files in that case, and only leaves the dxgi.dll alone). The marker stays, so the check comes
 * again at every start, and the setup can still remove the files.
 *
 * Returns 0 nothing of 0.12's graphics here (no marker), 1 all removed, 2 not finished (dxgi.dll moved aside, or a
 * file still in use): goes on at the next start, 3 another dxgi.dll: left alone, 4 dxgi.dll could not be read or
 * moved: tried again at the next start. */
#ifdef RONFIX_TEST
static const char *test_reshade_sha; /* SHA-256 (hex) of the file the tests use in ReShade's place */
#endif

static int sha_is(const unsigned char d[32], const char *hex)
{
	for (int k = 0; k < 32; k++)
		if (hexval(hex[2 * k]) != d[k] >> 4 || hexval(hex[2 * k + 1]) != (d[k] & 15))
			return 0; /* also at the end of a hex string that is too short */
	return 1;
}

static int there(const WCHAR *p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }

static int graphics_cleanup(void)
{
	static WCHAR marker[MAX_PATH], dll[MAX_PATH], aside[MAX_PATH], p[MAX_PATH];
	static char nb[200];
	const char *want = RESHADE32_SHA;
	unsigned char sha[32];
	int moved = 0, gone = 0;
#ifdef RONFIX_TEST
	if (test_reshade_sha)
		want = test_reshade_sha;
#endif
	if (!wjoin(marker, MAX_PATH, gdir, GFX_MARKER, 0) || !there(marker))
		return 0;
	if (!wjoin(dll, MAX_PATH, gdir, GFX_DLL, 0) || !wjoin(aside, MAX_PATH, gdir, GFX_ASIDE, 0))
		return 0;
	int have = there(dll);
	if (have && !sha_file(dll, sha)) {
		ulogf("better graphics from RoN-Fix 0.12: dxgi.dll could not be read (error %lu), nothing removed; trying again at "
		      "the next start", GetLastError());
		return 4;
	}
	int ours = have && sha_is(sha, want);
	/* 1. dxgi.dll first: it is the file that switches ReShade on */
	if (ours) {
		if (DeleteFileW(dll))
			gone++;
		else {
			DWORD e = GetLastError();
			if (wjoin(p, MAX_PATH, gdir, GFX_ASIDE_DIR, 0))
				CreateDirectoryW(p, NULL);
			if (!move_retry(dll, aside)) {
				ulogf("better graphics from RoN-Fix 0.12: ReShade's dxgi.dll could not be deleted (error %lu) or moved out of "
				      "the game folder (error %lu), nothing removed; trying again at the next start", e, GetLastError());
				return 4;
			}
			moved = 1;
		}
	}
	/* 2. a dxgi.dll moved aside (now or at an earlier start) can go once no game has it loaded any more */
	if (there(aside)) {
		if (DeleteFileW(aside))
			gone++;
		else if (moved) {
			ulogf("better graphics (ReShade) from RoN-Fix 0.12 is being removed: with Steam's overlay on it can stop the game "
			      "at start-up. The game has its dxgi.dll loaded, so that was moved to ronfix\\previous: no ReShade from the "
			      "next start, when the rest of its files go too");
			return 2;
		} else {
			ulogf("better graphics from RoN-Fix 0.12: ReShade's dxgi.dll in ronfix\\previous cannot be deleted yet (error "
			      "%lu); the rest of its files go at a later start", GetLastError());
			return 2;
		}
	}
	if (have && !ours) {
		ulogf("better graphics from RoN-Fix 0.12: the dxgi.dll in the game folder is not the ReShade 6.8.0 that RoN-Fix "
		      "installed, so it and the ReShade files are left alone");
		return 3;
	}
	/* 3. ReShade is not loaded: the files 0.12 listed as its own, then the folders if nothing of the player's is in them */
	int left = 0;
	DWORD err = 0;
	const WCHAR *first = L"";
	for (int k = 0; k < GFX_N; k++) {
		if (!wjoin(p, MAX_PATH, gdir, gfx_files[k], 0) || !there(p))
			continue;
		if (DeleteFileW(p))
			gone++;
		else {
			if (!left)
				err = GetLastError(), first = gfx_files[k];
			left++;
		}
	}
	for (int k = GFX_NDIRS - 1; k >= 0; k--)
		if (wjoin(p, MAX_PATH, gdir, gfx_dirs[k], 0))
			RemoveDirectoryW(p);
	if (left) {
		ulogf("better graphics from RoN-Fix 0.12: ReShade is switched off and %d of its files are deleted, but %d could not "
		      "be (first: %s, error %lu); trying again at the next start", gone, left, narrow(first, nb, sizeof nb), err);
		return 2;
	}
	if (!DeleteFileW(marker)) {
		ulogf("better graphics from RoN-Fix 0.12: its files are deleted (%d), but not ronfix\\graphics.txt (error %lu); "
		      "trying again at the next start", gone, GetLastError());
		return 2;
	}
	ulogf("better graphics (ReShade) from RoN-Fix 0.12 is removed: with Steam's overlay on it could stop the game at "
	      "start-up. %d file(s) deleted; anything of your own in reshade-shaders is kept", gone);
	return 1;
}

/* ------------------------------------------------------------------ log upload (only with the player's yes)
 * ronfix.ini [upload] Consent=1 is set by the setup after it showed what is sent (PRIVACY.md). Once per game
 * start this sends what RoN-Fix's own logs (ronfix-net/-update/-sound.log) gained since the last upload, at
 * most UP_FILE_MAX per file (the newest part), with the game folder and the Windows profile folder replaced
 * HERE, so the player's Windows user name never leaves the PC. Player names and ids in the logs are listed
 * from ronfix-ids.txt (written by the core): the server replaces each of them, and anything shaped like a
 * Steam or PlayFab id, with a code before storing anything. A random install code (ronfix\install-id.txt)
 * groups one PC's uploads. Offsets advance only after the server said 200, so nothing is lost offline.
 *
 *   ronfix-upload 1
 *   install <32 hex>
 *   release <n>
 *   id <a player name or id>            (repeated)
 *   file <log name> <offset> <length>   then exactly <length> bytes, then "\n"   (repeated) */
/* 0 sent (or nothing new), 1 no consent / no server, 2 failed (tried again next start) */
static int upload_logs(void)
{
	static WCHAR url[400], state[MAX_PATH], p[MAX_PATH], prof[MAX_PATH];
	static char gdir8[MAX_PATH * 3], prof8[MAX_PATH * 3], line[200];
	DWORD start[3], end[3], status;
	int any = 0, sent[3] = { 0, 0, 0 };
	if (!GetPrivateProfileIntW(L"upload", L"Consent", 0, ini))
		return 1;
	GetPrivateProfileStringW(L"upload", L"Url", LOGS_DEFAULT, url, 400, ini);
	if (!url[0]) {
		ulogf("logs not sent: no log server set (ronfix.ini [upload] Url)");
		return 1;
	}
	wjoin(state, MAX_PATH, gdir, L"ronfix\\upload.ini", 0);
	for (int k = 0; k < 3; k++) {
		WIN32_FILE_ATTRIBUTE_DATA a;
		wjoin(p, MAX_PATH, gdir, up_logs[k], 0);
		end[k] = GetFileAttributesExW(p, GetFileExInfoStandard, &a) ? a.nFileSizeLow : 0;
		start[k] = (DWORD)GetPrivateProfileIntW(L"offsets", up_logs[k], 0, state);
		if (start[k] > end[k]) /* the log was deleted or started over */
			start[k] = 0;
		if (end[k] - start[k] > UP_FILE_MAX)
			start[k] = end[k] - UP_FILE_MAX;
		any |= end[k] > start[k];
	}
	if (!any)
		return 0;
	if (!up_buf && !(up_buf = HeapAlloc(GetProcessHeap(), 0, UP_MAX)))
		return 2;
	char *raw = HeapAlloc(GetProcessHeap(), 0, UP_FILE_MAX), *clean = HeapAlloc(GetProcessHeap(), 0, UP_FILE_MAX + 4096);
	if (!raw || !clean) {
		if (raw)
			HeapFree(GetProcessHeap(), 0, raw);
		if (clean)
			HeapFree(GetProcessHeap(), 0, clean);
		return 2;
	}
	/* the folders whose names can hold the Windows user name */
	narrow(gdir, gdir8, sizeof gdir8);
	prof[0] = 0;
	GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH);
	narrow(prof, prof8, sizeof prof8);
	const char *pat[2] = { gdir8, prof8 }, *rep[2] = { "<game>\\", "<profile>" };

	char code[33];
	install_code(code);
	up_len = 0;
	wsprintfA(line, "ronfix-upload 1\ninstall %s\nrelease %d\n", code, installed_version());
	up_str(line);
	if (!up_ids(raw, (DWORD *)(void *)clean)) { /* clean is free until the first log */
		HeapFree(GetProcessHeap(), 0, raw);
		HeapFree(GetProcessHeap(), 0, clean);
		ulogf("logs not sent: the list of player names cannot be read (error %lu): trying again next start", GetLastError());
		return 2;
	}
	for (int k = 0; k < 3; k++) {
		DWORD got = 0;
		if (end[k] <= start[k])
			continue;
		wjoin(p, MAX_PATH, gdir, up_logs[k], 0);
		HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
		if (f == INVALID_HANDLE_VALUE)
			continue;
		SetFilePointer(f, (LONG)start[k], NULL, FILE_BEGIN);
		ReadFile(f, raw, end[k] - start[k], &got, NULL);
		CloseHandle(f);
		DWORD n = scrub_paths(raw, got, clean, UP_FILE_MAX + 4096, pat, rep, 2);
		char nb[64];
		wsprintfA(line, "file %s %lu %lu\n", narrow(up_logs[k], nb, sizeof nb), start[k], n);
		if (!up_str(line) || !up_put(clean, n) || !up_str("\n"))
			break;
		end[k] = start[k] + got;
		sent[k] = 1;
	}
	HeapFree(GetProcessHeap(), 0, raw);
	HeapFree(GetProcessHeap(), 0, clean);
	static char reply[512];
	long r = http_req(url, up_buf, up_len, reply, sizeof reply - 1, INVALID_HANDLE_VALUE, 0, &status);
	if (r < 0) {
		ulogf("logs not sent (HTTP %lu, error %lu): trying again next start", status, GetLastError());
		return 2;
	}
	for (int k = 0; k < 3; k++) {
		WCHAR v[16];
		char a[16];
		if (!sent[k])
			continue;
		wsprintfA(a, "%lu", end[k]);
		widen(a, v, 16);
		WritePrivateProfileStringW(L"offsets", up_logs[k], v, state);
	}
	ulogf("logs sent: %lu bytes (thank you)", up_len);
	return 0;
}

/* ------------------------------------------------------------------ Steam's shortcuts get IRoN's icon (shortcuts.h)
 * Once, for players who only ever update and so never run the setup again; the setup does it on Install and writes
 * the same mark ([shortcuts] Icon, SC_APPICON), so a player who changes the icon back later keeps it. After an update that
 * brings a new icon, the shell only gets told to draw it (sc_new_icon). */
static int shortcuts_once(void)
{
	WCHAR app[MAX_PATH];
	int seen = (int)GetPrivateProfileIntW(L"shortcuts", L"Icon", 0, ini);
	if (seen >= SC_APPICON || !wjoin(app, MAX_PATH, gdir, SC_APP, 0) ||
	    GetFileAttributesW(app) == INVALID_FILE_ATTRIBUTES)
		return -1;
	int n = seen ? 0 : sc_all(app, 1);
	WritePrivateProfileStringW(L"shortcuts", L"Icon", SC_APPICON_TEXT, ini);
	sc_new_icon();
	if (n)
		ulogf("%d of Steam's shortcuts to the game now show IRoN's icon (the old icon is kept in each shortcut for Restore)", n);
	return n;
}

/* ------------------------------------------------------------------ the Community Balance Patch off this PC
 * (2026-12-20, the user: every IRoN installation removes CBP from the player's PC; no switch). At every start, for
 * players who only ever update: CBP's files in the game folder and what it keeps for this Windows user (rules and
 * names in cbp_clean.h, the same as the setup's). The Workshop folder is not touched here: Steam would download a
 * subscribed item again, so the core ends the subscription (cbpremove.c) and Steam deletes those files. Logged only
 * when something was there. Returns what was done (for the tests). */
static struct cbp_result cbp_once(void)
{
	struct cbp_result r;
	zero(&r, sizeof r);
	cbp_clean_game(gdir, &r);
	cbp_clean_user(&r);
	if (r.files || r.dirs || r.restored || r.modlist || r.profile)
		ulogf("the Community Balance Patch (CBP) was taken off this PC: %d of its files and %d of its folders deleted, %d game "
		      "file%s put back from its backups, %d row%s of the game's mod list switched off, its icon taken out of %d player "
		      "profile%s", r.files, r.dirs, r.restored, r.restored == 1 ? "" : "s", r.modlist, r.modlist == 1 ? "" : "s",
		      r.profile, r.profile == 1 ? "" : "s");
	if (r.left)
		ulogf("CBP: %d game file%s CBP changed could not be put back (no clean backup): Steam's check of the game's files "
		      "restores %s", r.left, r.left == 1 ? "" : "s", r.left == 1 ? "it" : "them");
	if (r.busy)
		ulogf("CBP: %d of its files are in use: tried again at the next start", r.busy);
	return r;
}

/* ------------------------------------------------------------------ the Rise of Babel taunts, once
 * (2026-12-14, user: "available for all IRoN users"; hosted in soul-builds/IRoN-packs, the user's choice). The signed
 * list releases/download/taunt-list/taunts.txt (+ .sig, the update keys) has one line:
 *   taunts <version> <bytes> <sha256> <path under releases/download/> <title>
 * When it names a newer version than ronfix\taunts\pack.txt, the .zip is fetched into ronfix\pending, checked against
 * the list's size and SHA-256 and unpacked by taunt_pack.h; the core adds the taunts to the game's list from the next
 * start (every IRoN player has them: the user's choice, not an option). Not with [sound] Taunts=0 (troubleshooting), never over a
 * pack of the player's own, at most one try a day after a failure. ronfix.ini [update] PacksUrl = another place. */
#define PACKS_DEFAULT L"https://github.com/soul-builds/IRoN-packs/releases/download/"
#define TAUNTS_MAX (128u * 1024 * 1024)
static int taunts_update(void)
{
	static char list[4100];
	unsigned char sig[66], want[32], got[32];
	WCHAR base[300], url[600], file[MAX_PATH], wpath[220];
	DWORD status = 0, version = 0, size = 0;
	char *w[6];
	if (!GetPrivateProfileIntW(L"sound", L"Taunts", 1, ini))
		return -1;
	int have = tp_version(gdir), today = day_number();
	if (have < 0 || GetPrivateProfileIntW(L"sound", L"TauntTry", 0, ini) == today)
		return -1;
	GetPrivateProfileStringW(L"update", L"PacksUrl", PACKS_DEFAULT, base, 280, ini);
	int bl = lstrlenW(base);
	if (bl && base[bl - 1] != '/')
		base[bl++] = '/', base[bl] = 0;
	wjoin(url, 600, base, L"taunt-list/taunts.txt", 0);
	long n = http_get(url, list, sizeof list - 1, INVALID_HANDLE_VALUE, 0, &status);
	if (n < 0) {
		if (status) /* there is no list (yet): nothing to say */
			ulogf("taunts: no list at the packs' address (HTTP %lu)", status);
		return 1;
	}
	list[n] = 0;
	wjoin(url, 600, base, L"taunt-list/taunts.txt.sig", 0);
	if (http_get(url, (char *)sig, 65, INVALID_HANDLE_VALUE, 0, &status) != 64 || !sig_ok(list, (DWORD)n, sig)) {
		ulogf("taunts: the list's signature does not match IRoN's keys: nothing fetched");
		return 2;
	}
	/* the one line: taunts <version> <bytes> <sha256> <path> <title> */
	char *line = list, *e;
	while (*line == '#' || *line == '\r' || *line == '\n')
		while (*line && *line++ != '\n')
			;
	for (e = line; *e && *e != '\r' && *e != '\n'; e++)
		;
	*e = 0;
	int k = words(line, w);
	if (k < 5 || !streq(w[0], "taunts") || !parse_dec(w[1], &version) || !parse_dec(w[2], &size) || size > TAUNTS_MAX ||
	    lstrlenA(w[3]) != 64 || lstrlenA(w[4]) > 200) {
		ulogf("taunts: the list is not as expected: nothing fetched");
		return 2;
	}
	for (int i = 0; i < 32; i++) {
		int hi = hexval(w[3][2 * i]), lo = hexval(w[3][2 * i + 1]);
		if (hi < 0 || lo < 0)
			return 2;
		want[i] = (unsigned char)(hi << 4 | lo);
	}
	for (const char *c = w[4]; *c; c++)
		if (!name_char(*c) && *c != '/')
			return 2;
	for (const char *c = w[4]; *c; c++)
		if (c[0] == '.' && c[1] == '.')
			return 2;
	if ((int)version <= have)
		return 0;
	widen(w[4], wpath, 220);
	wjoin(url, 600, base, wpath, 0);
	WCHAR dir[MAX_PATH], day[16];
	wjoin(dir, MAX_PATH, gdir, L"ronfix\\pending", 0);
	CreateDirectoryW(dir, NULL);
	wjoin(file, MAX_PATH, gdir, L"ronfix\\pending\\taunts.zip", 0);
	wsprintfW(day, L"%d", today);
	WritePrivateProfileStringW(L"sound", L"TauntTry", day, ini); /* until it is in: one try a day */
	ulogf("taunts: fetching the Rise of Babel taunts %lu (%lu bytes)", version, size);
	BCRYPT_HASH_HANDLE h;
	HANDLE f = CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE || !sha_begin(&h)) {
		if (f != INVALID_HANDLE_VALUE)
			CloseHandle(f), DeleteFileW(file);
		ulogf("taunts: could not write ronfix\\pending (error %lu)", GetLastError());
		return 4;
	}
	n = http_get(url, 0, TAUNTS_MAX, f, h, &status);
	CloseHandle(f);
	int hashed = sha_end(h, got), r = 0;
	if (n != (long)size || !hashed || !tp_same(got, want, 32)) {
		ulogf("taunts: the download stopped or does not match the list (got %ld of %lu bytes, HTTP %lu): next try tomorrow", n, size, status);
		r = 4;
	} else if ((r = tp_install(gdir, file, (int)version, 0)) != 0)
		ulogf("taunts: could not unpack them (reason %d): next try tomorrow", r);
	else {
		ulogf("taunts: the Rise of Babel taunts %lu are in (%d taunts), used from the next game start", version, tp_count(gdir));
		WritePrivateProfileStringW(L"sound", L"TauntTry", NULL, ini);
	}
	DeleteFileW(file);
	return r;
}

#include "artpack.c"
#include "crashlist.c"

/* ------------------------------------------------------------------ one check at a time
 * Three may ask: the loader's thread some seconds after the start, the core as soon as the main menu stands (versionmenu.c), and
 * a player's click. The core keeps this DLL loaded, so all of them are here in one copy. The loader's turn takes over an answer
 * the core has just got. */
#define CHECK_FRESH_MS (10 * 60 * 1000)
static int check_got; /* the last check got an answer (up to date, or updated), at check_at */
static DWORD check_at;
static int check_once(int fresh_is_enough, int look)
{
	HANDLE one = CreateMutexW(NULL, FALSE, L"Local\\ronfix-update-check"); /* the Start menu app may look while the game does */
	if (one && WaitForSingleObject(one, 10 * 60 * 1000) == WAIT_TIMEOUT) {
		CloseHandle(one);
		return 4;
	}
	int r = 0;
	if (fresh_is_enough && check_got && GetTickCount() - check_at < CHECK_FRESH_MS)
		ulogf("the check a moment ago is enough");
	else {
		r = update_check(look);
		check_got = r == 0, check_at = GetTickCount();
	}
	if (one) {
		ReleaseMutex(one);
		CloseHandle(one);
	}
	return r;
}

/* ------------------------------------------------------------------ exports */
/* A check now, and what came of it: for the core (the main menu's button) and the Start menu app. The feed's release is only told when its
 * signature is right. Returns what ronfix_update does; everything else that one does is left out. */
struct ronfix_checked { DWORD size; int before, now, feed; char name[32]; }; /* installed before and after; the feed's (0 = no answer) and its name */
static int check_told(const WCHAR *gamedir, struct ronfix_checked *out, int look)
{
	if (!out || out->size != sizeof *out || !wjoin(gdir, MAX_PATH, gamedir, 0, 0) || !wjoin(ini, MAX_PATH, gdir, L"ronfix.ini", 0))
		return 1;
	ulog_open();
	ulogf("updater v%d: a %s from the menu", UPDATER_VERSION, look ? "look" : "check");
	out->before = installed_version();
	int r = check_once(0, look);
	out->now = installed_version();
	out->feed = r == 1 || r == 2 ? 0 : man.version;
	lstrcpynA(out->name, out->feed ? man.name : "", sizeof out->name);
	return r;
}
__declspec(dllexport) int __cdecl ronfix_check(const WCHAR *gamedir, struct ronfix_checked *out)
{
	return check_told(gamedir, out, 0);
}
/* With [update] Enabled=0: is there a newer release? 7 = yes, and ronfix_check would try to install it; the rest as there. Changes nothing. */
__declspec(dllexport) int __cdecl ronfix_look(const WCHAR *gamedir, struct ronfix_checked *out)
{
	return check_told(gamedir, out, 1);
}
/* Did the run of the game with this process number crash or hang? For the core, which asks the player once whether to report it (reportmenu.c).
 * 1 = yes, and what Windows says; only the last two weeks count. */
struct ronfix_crash { DWORD size; int hang; ULONGLONG when; char line[160]; };
__declspec(dllexport) int __cdecl ronfix_crashed(const WCHAR *gamedir, DWORD pid, struct ronfix_crash *out)
{
	static struct cl_list list;
	if (!out || out->size != sizeof *out || !pid || !wjoin(gdir, MAX_PATH, gamedir, 0, 0) || !wjoin(ini, MAX_PATH, gdir, L"ronfix.ini", 0))
		return 0;
	ULONGLONG now = cl_now();
	if (!cl_query(now - CL_DAYS * 86400ull * CL_SECOND, now, pid, &list) || !list.all)
		return 0;
	const struct cl_crash *c = &list.c[(list.all < CL_LINES ? list.all : CL_LINES) - 1];
	out->hang = c->hang, out->when = c->when;
	cl_line(c, out->line);
	return 1;
}
/* The enhanced graphics' files, for the core and only when the player chose them (artpack.c says what comes back). It returns when all is in,
 * after hours if a match goes on, so the core gives it a thread of its own. One at a time on this PC. */
__declspec(dllexport) int __cdecl ronfix_art(const WCHAR *gamedir, struct ronfix_art *t)
{
	if (!t || t->size != sizeof *t || !wjoin(gdir, MAX_PATH, gamedir, 0, 0) || !wjoin(ini, MAX_PATH, gdir, L"ronfix.ini", 0))
		return 1;
	ulog_open();
	HANDLE one = CreateMutexW(NULL, FALSE, L"Local\\ronfix-art");
	DWORD w = one ? WaitForSingleObject(one, 0) : WAIT_OBJECT_0;
	int r = w == WAIT_TIMEOUT ? 7 : art_update(t);
	if (one) {
		if (w != WAIT_TIMEOUT)
			ReleaseMutex(one);
		CloseHandle(one);
	}
	return r;
}
/* Returns 0 up to date or updated, 1 no feed, 2 manifest refused, 3 other game build, 4 download failed, 6 Windows
 * would refuse a new DLL (not installed),
 * 5 swap failed (rolled back). log may be INVALID_HANDLE_VALUE. */
__declspec(dllexport) int __cdecl ronfix_update(const WCHAR *gamedir, HANDLE log)
{
	if (!wjoin(gdir, MAX_PATH, gamedir, 0, 0) || !wjoin(ini, MAX_PATH, gdir, L"ronfix.ini", 0))
		return 1;
	ulog = log;
	ulogf("updater v%d: checking for a new RoN-Fix", UPDATER_VERSION);
	int r = check_once(1, 0);
	graphics_cleanup(); /* after the check: a new release is fetched whatever happens here; before the upload: its lines go along */
	cbp_once();
	shortcuts_once();
	taunts_update(); /* before the upload: its lines go along */
	crash_lines();   /* this too */
	upload_logs();
	return r;
}

#ifndef RONFIX_TEST
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	(void)reserved;
	if (reason == DLL_PROCESS_ATTACH)
		DisableThreadLibraryCalls(inst);
	return TRUE;
}
#endif
