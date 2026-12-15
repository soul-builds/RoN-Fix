/* IRoN's packs (2026-12-04, user: "package it with the IRoN installer"): the interface art for the interface size
 * option. A sound pack was made too and dropped (2026-12-05, user: "too subtle"); the format and the FLAC decoder
 * still allow one. The packs are made from the game's own art and sound, so they are hosted apart from
 * RoN-Fix's releases, in the repo soul-builds/IRoN-packs: a takedown there cannot stop IRoN's updates. The setup
 * downloads them when its "Sharper interface art" box is ticked:
 *   1. the list, releases/download/list/packs.txt with packs.txt.sig (ECDSA P-256 with the update keys,
 *      tools/sign-manifest.ps1); each line: <id> <version> <bytes> <sha256> <path under releases/download/> <title>;
 *   2. each pack newer than the one installed, into %LOCALAPPDATA%\IRoN\packs, checked against the list's size and
 *      SHA-256 (tools/irpk.py has the pack format);
 *   3. installed into the game folder (an elevated copy if the folder needs it): each file's name must lie under
 *      ronfix\hires\ or ronfix\sounds\, and each file's SHA-256 must match before it is written. The files a pack
 *      wrote are listed in ronfix\packs\<id>.txt ("version N" first), so unticking the box, or Restore, removes
 *      exactly those. */
#include <winhttp.h>
#include "flac.c"
#include "../proxy/update_keys.h"

#define PACKS_HOST L"github.com"
#define PACKS_PATH L"/soul-builds/IRoN-packs/releases/download/"
#define PACKS_MAX 8

struct pack_info {
	char id[16], sha[65], path[200];
	int version;
	unsigned long long size;
	WCHAR title[100];
};
static struct pack_info packs_list[PACKS_MAX];
static int packs_n;
#ifdef SETUP_TEST
static const unsigned char *packs_test_key; /* the test script's own key */
#endif

static int packs_sha(const void *d, DWORD n, unsigned char out[32])
{
	BCRYPT_ALG_HANDLE a = 0;
	BCRYPT_HASH_HANDLE h = 0;
	int ok = BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, NULL, 0) == 0 && BCryptCreateHash(a, &h, NULL, 0, NULL, 0, 0) == 0 &&
	         BCryptHashData(h, (PUCHAR)d, n, 0) == 0 && BCryptFinishHash(h, out, 32, 0) == 0;
	if (h)
		BCryptDestroyHash(h);
	if (a)
		BCryptCloseAlgorithmProvider(a, 0);
	return ok;
}
/* the list's signature: either update key (or the test key) */
static int packs_sig_ok(const void *d, DWORD n, const unsigned char sig[64])
{
	const unsigned char *keys[2] = { update_key_primary, update_key_backup };
#ifdef SETUP_TEST
	if (packs_test_key)
		keys[0] = keys[1] = packs_test_key;
#endif
	unsigned char digest[32];
	BCRYPT_ALG_HANDLE a = 0;
	int ok = 0;
	if (!packs_sha(d, n, digest) || BCryptOpenAlgorithmProvider(&a, BCRYPT_ECDSA_P256_ALGORITHM, NULL, 0) != 0)
		return 0;
	for (int k = 0; k < 2 && !ok; k++) {
		BCRYPT_KEY_HANDLE key;
		if (BCryptImportKeyPair(a, NULL, BCRYPT_ECCPUBLIC_BLOB, &key, (PUCHAR)keys[k], 72, 0) != 0)
			continue;
		ok = BCryptVerifySignature(key, NULL, digest, 32, (PUCHAR)sig, 64, 0) == 0;
		BCryptDestroyKey(key);
	}
	BCryptCloseAlgorithmProvider(a, 0);
	return ok;
}

/* a signed list into packs_list; 1 = good */
static int packs_parse(const char *t, DWORD n, const unsigned char *sig, DWORD sign)
{
	packs_n = 0;
	if (sign != 64 || !packs_sig_ok(t, n, sig))
		return 0;
	for (DWORD i = 0; i < n && packs_n < PACKS_MAX;) {
		char line[512];
		DWORD k = 0;
		while (i < n && t[i] != '\n' && k < sizeof line - 1)
			line[k++] = t[i++];
		while (i < n && t[i] != '\n')
			i++;
		i++;
		while (k && (line[k - 1] == '\r' || line[k - 1] == ' '))
			k--;
		line[k] = 0;
		if (!line[0] || line[0] == '#')
			continue;
		struct pack_info *p = &packs_list[packs_n];
		int used = 0;
		if (sscanf(line, "%15s %d %llu %64s %199s %n", p->id, &p->version, &p->size, p->sha, p->path, &used) != 5 || used <= 0 ||
		    strlen(p->sha) != 64 || p->version < 1 || strstr(p->path, "..") || strchr(p->path, '\\') || strchr(p->path, ':'))
			continue;
		MultiByteToWideChar(CP_UTF8, 0, line + used, -1, p->title, 100);
		p->title[99] = 0;
		packs_n++;
	}
	return packs_n > 0;
}

/* ------------------------------------------------------------------ HTTPS from github.com (redirects followed) */
struct packs_progress {
	volatile LONGLONG done, total;
	volatile LONG cancel;
};
/* GET PACKS_PATH<path> into a file (f) or memory (*mem, at most cap bytes); 0 = done, else a reason */
static int packs_get(const WCHAR *path, HANDLE f, char **mem, DWORD *memn, DWORD cap, struct packs_progress *pr)
{
	int err = 1;
	HINTERNET s = WinHttpOpen(L"IRoN-Setup", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	HINTERNET c = s ? WinHttpConnect(s, PACKS_HOST, INTERNET_DEFAULT_HTTPS_PORT, 0) : 0;
	HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : 0;
	if (mem)
		*mem = 0, *memn = 0;
	if (r && WinHttpSetTimeouts(r, 15000, 15000, 30000, 60000) && WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
	    WinHttpReceiveResponse(r, NULL)) {
		DWORD code = 0, cs = sizeof code;
		WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &cs, WINHTTP_NO_HEADER_INDEX);
		err = code == 200 ? 0 : code == 404 ? 4 : 2;
		static char buf[1 << 16];
		while (!err) {
			DWORD got = 0;
			if (pr && pr->cancel) {
				err = 5;
				break;
			}
			if (!WinHttpReadData(r, buf, sizeof buf, &got)) {
				err = 3;
				break;
			}
			if (!got)
				break;
			if (f) {
				DWORD w;
				if (!WriteFile(f, buf, got, &w, NULL) || w != got)
					err = 6;
			} else {
				if (*memn + got > cap) {
					err = 7;
					break;
				}
				char *m = *mem ? (char *)HeapReAlloc(GetProcessHeap(), 0, *mem, *memn + got + 1) : (char *)HeapAlloc(GetProcessHeap(), 0, got + 1);
				if (!m) {
					err = 7;
					break;
				}
				memcpy(m + *memn, buf, got);
				*mem = m, *memn += got, m[*memn] = 0;
			}
			if (pr)
				InterlockedExchangeAdd64(&pr->done, got);
		}
	}
	if (r)
		WinHttpCloseHandle(r);
	if (c)
		WinHttpCloseHandle(c);
	if (s)
		WinHttpCloseHandle(s);
	if (err && mem && *mem) {
		HeapFree(GetProcessHeap(), 0, *mem);
		*mem = 0, *memn = 0;
	}
	return err;
}

/* the list and its signature from the packs repo, saved next to the downloads (the elevated install checks them again) */
__attribute__((unused)) static int packs_fetch_list(const WCHAR *dldir)
{
	char *t = 0, *sig = 0;
	DWORD tn = 0, sn = 0;
	int ok = !packs_get(PACKS_PATH L"list/packs.txt", 0, &t, &tn, 1 << 16, 0) &&
	         !packs_get(PACKS_PATH L"list/packs.txt.sig", 0, &sig, &sn, 256, 0) && packs_parse(t, tn, (unsigned char *)sig, sn);
	if (ok) {
		WCHAR p[MAX_PATH];
		DWORD w;
		HANDLE f;
		_snwprintf(p, MAX_PATH, L"%ls\\packs.txt", dldir);
		if ((f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL)) != INVALID_HANDLE_VALUE)
			WriteFile(f, t, tn, &w, NULL), CloseHandle(f);
		_snwprintf(p, MAX_PATH, L"%ls\\packs.txt.sig", dldir);
		if ((f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL)) != INVALID_HANDLE_VALUE)
			WriteFile(f, sig, sn, &w, NULL), CloseHandle(f);
	}
	if (t)
		HeapFree(GetProcessHeap(), 0, t);
	if (sig)
		HeapFree(GetProcessHeap(), 0, sig);
	return ok;
}

/* a file into memory (HeapAlloc), at most cap bytes */
static char *packs_slurp(const WCHAR *p, DWORD *n, DWORD cap)
{
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	*n = 0;
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	DWORD size = GetFileSize(f, NULL), got = 0;
	char *b = size != INVALID_FILE_SIZE && size <= cap ? (char *)HeapAlloc(GetProcessHeap(), 0, size + 1) : 0;
	if (b && (!ReadFile(f, b, size, &got, NULL) || got != size)) {
		HeapFree(GetProcessHeap(), 0, b);
		b = 0;
	}
	CloseHandle(f);
	if (b)
		b[size] = 0, *n = size;
	return b;
}
/* the list saved in dldir, checked again (the elevated install trusts nothing the other process wrote) */
static int packs_load_list(const WCHAR *dldir)
{
	WCHAR p[MAX_PATH];
	DWORD tn, sn;
	_snwprintf(p, MAX_PATH, L"%ls\\packs.txt", dldir);
	char *t = packs_slurp(p, &tn, 1 << 16);
	_snwprintf(p, MAX_PATH, L"%ls\\packs.txt.sig", dldir);
	char *sig = packs_slurp(p, &sn, 256);
	int ok = t && sig && packs_parse(t, tn, (unsigned char *)sig, sn);
	if (t)
		HeapFree(GetProcessHeap(), 0, t);
	if (sig)
		HeapFree(GetProcessHeap(), 0, sig);
	return ok;
}

/* the file a pack is downloaded to: <dldir>\<last part of its path> */
static void packs_local(const WCHAR *dldir, const struct pack_info *p, WCHAR *out)
{
	const char *n = strrchr(p->path, '/');
	_snwprintf(out, MAX_PATH, L"%ls\\%hs", dldir, n ? n + 1 : p->path);
	out[MAX_PATH - 1] = 0;
}
/* the downloaded pack is complete and the one the list names */
static int packs_file_ok(const WCHAR *file, const struct pack_info *p)
{
	char h[65];
	WIN32_FILE_ATTRIBUTE_DATA fa;
	return GetFileAttributesExW(file, GetFileExInfoStandard, &fa) &&
	       (((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow) == p->size && sha256_hex(file, h) && !strcmp(h, p->sha);
}

/* ------------------------------------------------------------------ installed packs: ronfix\packs\<id>.txt */
static int packs_installed(const WCHAR *dir, const char *id)
{
	WCHAR p[MAX_PATH];
	DWORD n;
	_snwprintf(p, MAX_PATH, L"%ls\\ronfix\\packs\\%hs.txt", dir, id);
	char *t = packs_slurp(p, &n, 1 << 20);
	int v = 0;
	if (t) {
		if (!strncmp(t, "version ", 8))
			v = atoi(t + 8);
		HeapFree(GetProcessHeap(), 0, t);
	}
	return v;
}
__attribute__((unused)) static int packs_any(const WCHAR *dir)
{
	WCHAR p[MAX_PATH];
	WIN32_FIND_DATAW fd;
	_snwprintf(p, MAX_PATH, L"%ls\\ronfix\\packs\\*.txt", dir);
	HANDLE h = FindFirstFileW(p, &fd);
	if (h == INVALID_HANDLE_VALUE)
		return 0;
	FindClose(h);
	return 1;
}
/* the folders of a file's path, from the game folder down */
static void packs_mkdirs(WCHAR *full, int from)
{
	for (int i = from; full[i]; i++)
		if (full[i] == L'\\') {
			full[i] = 0;
			CreateDirectoryW(full, NULL);
			full[i] = L'\\';
		}
}
/* removes what a pack wrote (its list), then the list; empty folders go too */
static void packs_remove(const WCHAR *dir, const char *id)
{
	WCHAR p[MAX_PATH], f[MAX_PATH];
	DWORD n;
	_snwprintf(p, MAX_PATH, L"%ls\\ronfix\\packs\\%hs.txt", dir, id);
	char *t = packs_slurp(p, &n, 1 << 20);
	for (DWORD i = 0; t && i < n;) {
		char line[400];
		DWORD k = 0;
		while (i < n && t[i] != '\n' && k < sizeof line - 1)
			line[k++] = t[i++];
		while (i < n && t[i] != '\n')
			i++;
		i++;
		while (k && line[k - 1] == '\r')
			k--;
		line[k] = 0;
		if ((!strncmp(line, "ronfix/hires/", 13) || !strncmp(line, "ronfix/sounds/", 14)) && !strstr(line, "..")) {
			WCHAR w[300];
			MultiByteToWideChar(CP_UTF8, 0, line, -1, w, 300);
			for (int j = 0; w[j]; j++)
				if (w[j] == L'/')
					w[j] = L'\\';
			_snwprintf(f, MAX_PATH, L"%ls\\%ls", dir, w);
			f[MAX_PATH - 1] = 0;
			DeleteFileW(f);
			for (int j = lstrlenW(f) - 1; j > lstrlenW(dir) + 8; j--) /* empty folders on the way up, never ronfix itself */
				if (f[j] == L'\\') {
					f[j] = 0;
					if (!RemoveDirectoryW(f))
						break;
				}
		}
	}
	if (t)
		HeapFree(GetProcessHeap(), 0, t);
	DeleteFileW(p);
	_snwprintf(p, MAX_PATH, L"%ls\\ronfix\\packs", dir);
	RemoveDirectoryW(p);
}
static void packs_remove_all(const WCHAR *dir)
{
	static const char *const ids[] = { "art", "sound" };
	for (int k = 0; k < 2; k++)
		packs_remove(dir, ids[k]);
}

/* one pack file into the game folder. 0 = done; else a reason, with nothing of this pack left behind */
static int packs_install_file(const WCHAR *dir, const WCHAR *irpk, const char *id, int version)
{
	HANDLE f = CreateFileW(irpk, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 10;
	packs_remove(dir, id); /* the version before, if any */
	WCHAR rec[MAX_PATH], recdir[MAX_PATH];
	_snwprintf(recdir, MAX_PATH, L"%ls\\ronfix\\packs", dir);
	CreateDirectoryW(recdir, NULL);
	_snwprintf(rec, MAX_PATH, L"%ls\\%hs.txt.new", recdir, id);
	HANDLE lst = CreateFileW(rec, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	char magic[8], head[64];
	DWORD got, w;
	int err = lst == INVALID_HANDLE_VALUE ? 11 : !ReadFile(f, magic, 8, &got, NULL) || got != 8 || memcmp(magic, "IRONPAK1", 8) ? 12 : 0;
	if (!err) {
		int hn = sprintf(head, "version %d\r\n", version);
		WriteFile(lst, head, (DWORD)hn, &w, NULL);
	}
	while (!err) {
		unsigned short nl = 0;
		if (!ReadFile(f, &nl, 2, &got, NULL) || got != 2) {
			err = 13;
			break;
		}
		if (!nl)
			break;
		char name[400];
		unsigned char meta[17], want[32], have[32];
		if (nl >= sizeof name || !ReadFile(f, name, nl, &got, NULL) || got != nl || !ReadFile(f, meta, 17, &got, NULL) || got != 17 ||
		    !ReadFile(f, want, 32, &got, NULL) || got != 32) {
			err = 13;
			break;
		}
		name[nl] = 0;
		unsigned long long dn = 0, on = 0;
		for (int i = 7; i >= 0; i--)
			dn = (dn << 8) | meta[1 + i], on = (on << 8) | meta[9 + i];
		if ((strncmp(name, "ronfix/hires/", 13) && strncmp(name, "ronfix/sounds/", 14)) || strstr(name, "..") || strchr(name, '\\') ||
		    strchr(name, ':') || meta[0] > 1 || dn > (256u << 20) || on > (512u << 20)) {
			err = 14;
			break;
		}
		unsigned char *data = (unsigned char *)HeapAlloc(GetProcessHeap(), 0, dn ? (SIZE_T)dn : 1), *out = data;
		size_t outn = (size_t)dn;
		if (!data || !ReadFile(f, data, (DWORD)dn, &got, NULL) || got != dn)
			err = 15;
		else if (meta[0] == 1 && flac_to_wav(data, (size_t)dn, &out, &outn))
			err = 16, out = 0;
		if (!err && (outn != on || outn > 0xFFFFFFFFu || !packs_sha(out, (DWORD)outn, have) || memcmp(have, want, 32)))
			err = 17;
		if (!err) {
			WCHAR wn[400], full[MAX_PATH], tmp[MAX_PATH];
			MultiByteToWideChar(CP_UTF8, 0, name, -1, wn, 400);
			for (int j = 0; wn[j]; j++)
				if (wn[j] == L'/')
					wn[j] = L'\\';
			if (_snwprintf(full, MAX_PATH, L"%ls\\%ls", dir, wn) < 0 || _snwprintf(tmp, MAX_PATH, L"%ls.new", full) < 0)
				err = 18;
			else {
				packs_mkdirs(full, lstrlenW(dir) + 1);
				HANDLE o = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
				int wrote = o != INVALID_HANDLE_VALUE && WriteFile(o, out, (DWORD)outn, &w, NULL) && w == outn;
				if (o != INVALID_HANDLE_VALUE)
					CloseHandle(o);
				if (!wrote || !MoveFileExW(tmp, full, MOVEFILE_REPLACE_EXISTING)) {
					DeleteFileW(tmp);
					err = 19;
				} else {
					WriteFile(lst, name, nl, &w, NULL);
					WriteFile(lst, "\r\n", 2, &w, NULL);
				}
			}
		}
		if (out && out != data)
			HeapFree(GetProcessHeap(), 0, out);
		if (data)
			HeapFree(GetProcessHeap(), 0, data);
	}
	CloseHandle(f);
	if (lst != INVALID_HANDLE_VALUE)
		CloseHandle(lst);
	WCHAR fin[MAX_PATH];
	_snwprintf(fin, MAX_PATH, L"%ls\\%hs.txt", recdir, id);
	if (!err && !MoveFileExW(rec, fin, MOVEFILE_REPLACE_EXISTING))
		err = 20;
	if (err) { /* what it wrote so far goes again */
		MoveFileExW(rec, fin, MOVEFILE_REPLACE_EXISTING);
		packs_remove(dir, id);
	}
	return err;
}

/* every pack in the list whose download in dldir is there and newer than the installed one; the list read from
 * dldir and checked again. 0 = all done (or nothing to do), else the first reason */
static int packs_install_from(const WCHAR *dir, const WCHAR *dldir, int *installed)
{
	*installed = 0;
	if (!packs_load_list(dldir))
		return 30;
	for (int k = 0; k < packs_n; k++) {
		WCHAR file[MAX_PATH];
		packs_local(dldir, &packs_list[k], file);
		if (packs_list[k].version <= packs_installed(dir, packs_list[k].id) || GetFileAttributesW(file) == INVALID_FILE_ATTRIBUTES)
			continue;
		if (!packs_file_ok(file, &packs_list[k]))
			return 31;
		int e = packs_install_file(dir, file, packs_list[k].id, packs_list[k].version);
		if (e)
			return e;
		(*installed)++;
	}
	return 0;
}

#ifndef SETUP_TEST
/* ------------------------------------------------------------------ the window's part: download with progress, install */
struct packs_job {
	const WCHAR *dir;
	WCHAR dldir[MAX_PATH];
	int remove, result, installed;
	HANDLE thread;
	LPTHREAD_START_ROUTINE work;
	struct packs_progress pr;
	WCHAR text[200];
};

static int packs_writable(const WCHAR *dir)
{
	WCHAR p[MAX_PATH];
	_snwprintf(p, MAX_PATH, L"%ls\\ronfix\\packs-write-test.tmp", dir);
	HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	CloseHandle(f);
	return 1;
}

/* an elevated copy of this exe with these arguments; its exit code, 40 = not allowed */
static int packs_run_elevated(const WCHAR *args)
{
	WCHAR self[MAX_PATH];
	GetModuleFileNameW(NULL, self, MAX_PATH);
	SHELLEXECUTEINFOW se = { sizeof se };
	se.fMask = SEE_MASK_NOCLOSEPROCESS;
	se.lpVerb = L"runas";
	se.lpFile = self;
	se.lpParameters = args;
	se.nShow = SW_HIDE;
	if (!ShellExecuteExW(&se) || !se.hProcess)
		return 40;
	WaitForSingleObject(se.hProcess, INFINITE);
	DWORD code = 41;
	GetExitCodeProcess(se.hProcess, &code);
	CloseHandle(se.hProcess);
	return (int)code;
}
/* install (or remove) in an elevated copy of this exe; its exit code */
static int packs_elevated(const WCHAR *dir, const WCHAR *dldir)
{
	WCHAR args[3 * MAX_PATH];
	if (dldir)
		_snwprintf(args, 3 * MAX_PATH, L"--packs \"%ls\" \"%ls\" --quiet", dir, dldir);
	else
		_snwprintf(args, 3 * MAX_PATH, L"--packs-off \"%ls\" --quiet", dir);
	args[3 * MAX_PATH - 1] = 0;
	return packs_run_elevated(args);
}

static DWORD WINAPI packs_work(void *arg)
{
	struct packs_job *j = (struct packs_job *)arg;
	CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	if (j->remove) {
		lstrcpyW(j->text, L"Removing the interface art pack...");
		if (packs_writable(j->dir))
			packs_remove_all(j->dir), j->result = 0;
		else
			j->result = packs_elevated(j->dir, NULL);
		CoUninitialize();
		return 0;
	}
	lstrcpyW(j->text, L"Looking for the packs...");
	if (!packs_fetch_list(j->dldir)) {
		j->result = 50;
		CoUninitialize();
		return 0;
	}
	unsigned long long need = 0;
	for (int k = 0; k < packs_n; k++) {
		WCHAR file[MAX_PATH];
		packs_local(j->dldir, &packs_list[k], file);
		if (packs_list[k].version > packs_installed(j->dir, packs_list[k].id) && !packs_file_ok(file, &packs_list[k]))
			need += packs_list[k].size;
	}
	j->pr.total = (LONGLONG)need;
	for (int k = 0; k < packs_n && !j->result; k++) {
		const struct pack_info *p = &packs_list[k];
		WCHAR file[MAX_PATH], part[MAX_PATH], url[300];
		packs_local(j->dldir, p, file);
		if (p->version <= packs_installed(j->dir, p->id) || packs_file_ok(file, p))
			continue;
		_snwprintf(j->text, 200, L"Downloading: %ls", p->title);
		_snwprintf(part, MAX_PATH, L"%ls.part", file);
		_snwprintf(url, 300, PACKS_PATH L"%hs", p->path);
		HANDLE f = CreateFileW(part, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
		LONGLONG before = j->pr.done;
		int e = f == INVALID_HANDLE_VALUE ? 51 : packs_get(url, f, 0, 0, 0, &j->pr);
		if (f != INVALID_HANDLE_VALUE)
			CloseHandle(f);
		if (!e && (!MoveFileExW(part, file, MOVEFILE_REPLACE_EXISTING) || !packs_file_ok(file, p)))
			e = 52, DeleteFileW(file);
		if (e) {
			DeleteFileW(part);
			j->pr.done = before;
			j->result = e;
		}
	}
	if (!j->result && !j->pr.cancel) {
		lstrcpyW(j->text, L"Installing the packs into the game folder...");
		j->pr.total = 0; /* the bar runs without a measure from here */
		j->result = packs_writable(j->dir) ? packs_install_from(j->dir, j->dldir, &j->installed) : packs_elevated(j->dir, j->dldir);
		for (int k = 0; !j->result && k < packs_n; k++) { /* installed: the downloads are not needed any more */
			WCHAR file[MAX_PATH];
			packs_local(j->dldir, &packs_list[k], file);
			DeleteFileW(file);
		}
	}
	CoUninitialize();
	return 0;
}

static HRESULT CALLBACK packs_cb(HWND h, UINT n, WPARAM wp, LPARAM lp, LONG_PTR ref)
{
	struct packs_job *j = (struct packs_job *)ref;
	(void)lp;
	switch (n) {
	case TDN_CREATED:
		SendMessageW(h, TDM_SET_PROGRESS_BAR_RANGE, 0, MAKELPARAM(0, 1000));
		j->thread = CreateThread(NULL, 0, j->work, j, 0, NULL);
		break;
	case TDN_TIMER: {
		static WCHAR shown[300];
		WCHAR t[300];
		LONGLONG done = j->pr.done, total = j->pr.total;
		if (total > 0) {
			SendMessageW(h, TDM_SET_PROGRESS_BAR_MARQUEE, FALSE, 0);
			SendMessageW(h, TDM_SET_PROGRESS_BAR_POS, (WPARAM)(done * 1000 / total), 0);
			_snwprintf(t, 300, L"%ls\n%lld of %lld MB", j->text, done >> 20, total >> 20);
		} else {
			SendMessageW(h, TDM_SET_MARQUEE_PROGRESS_BAR, TRUE, 0);
			SendMessageW(h, TDM_SET_PROGRESS_BAR_MARQUEE, TRUE, 30);
			_snwprintf(t, 300, L"%ls", j->text);
		}
		t[299] = 0;
		if (wcscmp(t, shown)) {
			lstrcpyW(shown, t);
			SendMessageW(h, TDM_SET_ELEMENT_TEXT, TDE_CONTENT, (LPARAM)shown);
		}
		if (j->thread && WaitForSingleObject(j->thread, 0) == WAIT_OBJECT_0)
			SendMessageW(h, TDM_CLICK_BUTTON, IDCANCEL, 0); /* its only button; the work is done, so it just closes */
		break;
	}
	case TDN_BUTTON_CLICKED:
		if (wp == IDCANCEL && j->thread && WaitForSingleObject(j->thread, 0) != WAIT_OBJECT_0) {
			j->pr.cancel = 1; /* the download stops within a moment; an install already running finishes */
			return S_FALSE;
		}
		break;
	}
	return S_OK;
}

/* runs j->work behind a window with a progress bar and a Cancel button, until it is done */
static void packs_dialog(HWND w, struct packs_job *j, const WCHAR *title)
{
	TASKDIALOGCONFIG c = { sizeof c };
	if (!j->text[0])
		lstrcpyW(j->text, L"Starting...");
	c.hwndParent = w;
	c.dwFlags = TDF_SHOW_PROGRESS_BAR | TDF_CALLBACK_TIMER | TDF_ALLOW_DIALOG_CANCELLATION;
	c.dwCommonButtons = TDCBF_CANCEL_BUTTON;
	c.pszWindowTitle = L"IRoN";
	c.pszMainInstruction = title;
	c.pszContent = L"Starting...";
	c.pfCallback = packs_cb;
	c.lpCallbackData = (LONG_PTR)j;
	TaskDialogIndirect(&c, NULL, NULL, NULL);
	if (j->thread) {
		WaitForSingleObject(j->thread, INFINITE);
		CloseHandle(j->thread);
	}
}

/* after Install: the packs as the box says (want 1: download and install what is new; 0: remove them) */
static void packs_apply(HWND w, const WCHAR *dir, int want)
{
	if (!want && !packs_any(dir))
		return;
	static struct packs_job j;
	ZeroMemory(&j, sizeof j);
	j.dir = dir, j.remove = !want, j.work = packs_work;
	DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", j.dldir, MAX_PATH - 20);
	if (!n || n >= MAX_PATH - 20)
		GetTempPathW(MAX_PATH - 20, j.dldir);
	lstrcatW(j.dldir, L"\\IRoN");
	CreateDirectoryW(j.dldir, NULL);
	lstrcatW(j.dldir, L"\\packs");
	CreateDirectoryW(j.dldir, NULL);
	packs_dialog(w, &j, want ? L"Sharper interface art" : L"Removing the interface art pack");
	const WCHAR *t;
	if (j.pr.cancel)
		t = L"The download was stopped. IRoN is installed; tick the box and press Install again to finish it later.";
	else if (!j.result)
		t = want ? L"The sharper interface art is installed. It shows when the interface is drawn larger (the interface "
		           L"size in the game's graphics options)."
		         : L"The interface art pack is removed: the game's own art again.";
	else if (j.result == 50)
		t = L"The interface art pack could not be found right now (no internet, or its download page is down). IRoN itself "
		    L"is installed; try the box again later.";
	else if (j.result == 40)
		t = L"Windows needs your permission to put the art pack into the game folder, and it was not given.";
	else
		t = L"The interface art pack could not be installed (a download was incomplete or did not match). IRoN itself is "
		    L"installed; try again later.";
	MessageBoxW(w, t, L"IRoN", MB_OK | (!j.result && !j.pr.cancel ? MB_ICONINFORMATION : MB_ICONWARNING));
}
#endif
