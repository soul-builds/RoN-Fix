/* The Rise of Babel taunts (2026-12-14, user's request: "available for all IRoN users", not optional: "don't make Rise
 * of Babel optional"; hosted in soul-builds/IRoN-packs as Rise-of-Babel-taunts.zip, user's choice). The community's taunt
 * pack: clips 101 to 999 for the chat. Most players get it from the updater (update.c), once; this is the setup's part:
 * every Install downloads the pack when it is newer than the one in (no box: every IRoN player has it). Restore takes it
 * out with the rest of IRoN.
 *   1. the list, releases/download/taunt-list/taunts.txt with taunts.txt.sig (ECDSA P-256 with the update keys); one
 *      line in the packs' format (packs.c): taunts <version> <bytes> <sha256> <path> <title>. Its own list, not a line
 *      in packs.txt: the setups of 2.0 and 2.1 download every pack packs.txt names and could not install this one;
 *   2. the .zip into %LOCALAPPDATA%\IRoN\packs, checked against the list's size and SHA-256;
 *   3. unpacked by proxy/taunt_pack.h (an elevated copy if the folder needs it, which checks list and file again).
 * The command line also takes a .zip of the player's own (--taunts): the updater leaves such a pack alone. */
#include "../proxy/taunt_pack.h"

#define TAUNT_LIST PACKS_PATH L"taunt-list/"

/* the hosted pack's line, from the list saved in dldir (checked again: the elevated copy trusts nothing) */
static int taunts_load_list(const WCHAR *dldir, struct pack_info *out)
{
	WCHAR p[MAX_PATH];
	DWORD tn, sn;
	_snwprintf(p, MAX_PATH, L"%ls\\taunts.txt", dldir);
	char *t = packs_slurp(p, &tn, 1 << 16);
	_snwprintf(p, MAX_PATH, L"%ls\\taunts.txt.sig", dldir);
	char *sig = packs_slurp(p, &sn, 256);
	int ok = t && sig && packs_parse(t, tn, (unsigned char *)sig, sn) && !strcmp(packs_list[0].id, "taunts");
	if (ok)
		*out = packs_list[0];
	packs_n = 0;
	if (t)
		HeapFree(GetProcessHeap(), 0, t);
	if (sig)
		HeapFree(GetProcessHeap(), 0, sig);
	return ok;
}
/* the downloaded pack into the game folder; 0 = done (or nothing newer), else a reason */
static int taunts_from_download(const WCHAR *dir, const WCHAR *dldir, struct packs_progress *pr)
{
	struct pack_info pi;
	WCHAR file[MAX_PATH];
	if (!taunts_load_list(dldir, &pi))
		return 30;
	if (pi.version <= tp_version(dir))
		return 0;
	packs_local(dldir, &pi, file);
	if (!packs_file_ok(file, &pi))
		return 31;
	return tp_install(dir, file, pi.version, (struct tp_progress *)pr);
}
/* a .zip of the player's own (the command line); 0 = done */
static int taunts_install(const WCHAR *dir, const WCHAR *zipfile, struct packs_progress *pr)
{
	return tp_install(dir, zipfile, 0, (struct tp_progress *)pr);
}

static void taunts_say(int err, int n)
{
	switch (err) {
	case 0:
		say(L"The Rise of Babel taunts are in: %d taunts. From the next start of the game, type a number from %d to %d in "
		    L"the chat to play one. ronfix\\taunts\\taunts.txt in the game folder lists them.\n\nOther players hear them when they "
		    L"have the same taunts: every IRoN player gets them.", n, TP_LO, TP_HI);
		break;
	case TP_OPEN:
		say(L"That file could not be read. No taunts were added.");
		break;
	case TP_ZIP:
		say(L"That file is not a .zip, or it is damaged. No taunts were added.");
		break;
	case TP_NONE:
		say(L"There are no taunts in that .zip: IRoN looks for .wav files whose names start with a number from %d to %d. No "
		    L"taunts were added.", TP_LO, TP_HI);
		break;
	case TP_CANCEL:
	case 5:
		say(L"Stopped. IRoN is installed, and it adds the taunts by itself at a later game start.");
		break;
	case TP_SIZE:
		say(L"The sounds in that .zip are too big together (more than 512 MB). No taunts were added.");
		break;
	case 40:
		say(L"Windows needs your permission to put the taunts into the game folder, and it was not given.");
		break;
	case 50:
		say(L"The taunts could not be found right now (no internet, or their download page is down). IRoN itself is "
		    L"installed, and it adds them by itself at a later game start.");
		break;
	case 30:
	case 31:
	case 52:
		say(L"The taunts' download was incomplete or did not match. IRoN itself is installed, and it adds them by itself at a "
		    L"later game start.");
		break;
	default:
		say(L"The taunts could not be written into the game folder (is there room on the disk?). IRoN itself is installed.");
		break;
	}
}

#ifndef SETUP_TEST
/* ------------------------------------------------------------------ the window's part */
static DWORD WINAPI taunts_work(void *arg)
{
	struct packs_job *j = (struct packs_job *)arg;
	WCHAR args[3 * MAX_PATH];
	CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	lstrcpyW(j->text, L"Looking for the taunts...");
	char *t = 0, *sig = 0;
	DWORD tn = 0, sn = 0;
	struct pack_info pi;
	int listed = !packs_get(TAUNT_LIST L"taunts.txt", 0, &t, &tn, 1 << 16, 0) && !packs_get(TAUNT_LIST L"taunts.txt.sig", 0, &sig, &sn, 256, 0);
	if (listed) { /* saved next to the download: the install reads it from there, checked again */
		WCHAR p[MAX_PATH];
		DWORD w;
		HANDLE f;
		_snwprintf(p, MAX_PATH, L"%ls\\taunts.txt", j->dldir);
		if ((f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL)) != INVALID_HANDLE_VALUE)
			WriteFile(f, t, tn, &w, NULL), CloseHandle(f);
		_snwprintf(p, MAX_PATH, L"%ls\\taunts.txt.sig", j->dldir);
		if ((f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL)) != INVALID_HANDLE_VALUE)
			WriteFile(f, sig, sn, &w, NULL), CloseHandle(f);
	}
	if (t)
		HeapFree(GetProcessHeap(), 0, t);
	if (sig)
		HeapFree(GetProcessHeap(), 0, sig);
	if (!listed || !taunts_load_list(j->dldir, &pi)) {
		j->result = 50;
		CoUninitialize();
		return 0;
	}
	if (pi.version <= tp_version(j->dir)) { /* the newest is in (or the player's own pack: left alone) */
		j->installed = -1;
		CoUninitialize();
		return 0;
	}
	WCHAR file[MAX_PATH], part[MAX_PATH], url[300];
	packs_local(j->dldir, &pi, file);
	if (!packs_file_ok(file, &pi)) {
		_snwprintf(j->text, 200, L"Downloading: %ls", pi.title);
		_snwprintf(part, MAX_PATH, L"%ls.part", file);
		_snwprintf(url, 300, PACKS_PATH L"%hs", pi.path);
		j->pr.total = (LONGLONG)pi.size;
		HANDLE f = CreateFileW(part, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
		int e = f == INVALID_HANDLE_VALUE ? 51 : packs_get(url, f, 0, 0, 0, &j->pr);
		if (f != INVALID_HANDLE_VALUE)
			CloseHandle(f);
		if (!e && (!MoveFileExW(part, file, MOVEFILE_REPLACE_EXISTING) || !packs_file_ok(file, &pi)))
			e = 52, DeleteFileW(file);
		if (e) {
			DeleteFileW(part);
			j->result = e;
			CoUninitialize();
			return 0;
		}
	}
	lstrcpyW(j->text, L"Unpacking the taunts into the game folder...");
	j->pr.done = 0, j->pr.total = 0;
	if (packs_writable(j->dir))
		j->result = taunts_from_download(j->dir, j->dldir, &j->pr);
	else {
		_snwprintf(args, 3 * MAX_PATH, L"--taunt-pack \"%ls\" \"%ls\"", j->dir, j->dldir);
		args[3 * MAX_PATH - 1] = 0;
		j->result = packs_run_elevated(args);
	}
	if (!j->result)
		DeleteFileW(file); /* in: the download is not needed any more */
	CoUninitialize();
	return 0;
}

/* after Install: the newest taunts, if they are not in yet */
static void taunts_apply(HWND w, const WCHAR *dir)
{
	static struct packs_job j;
	ZeroMemory(&j, sizeof j);
	j.dir = dir, j.work = taunts_work;
	DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", j.dldir, MAX_PATH - 20);
	if (!n || n >= MAX_PATH - 20)
		GetTempPathW(MAX_PATH - 20, j.dldir);
	lstrcatW(j.dldir, L"\\IRoN");
	CreateDirectoryW(j.dldir, NULL);
	lstrcatW(j.dldir, L"\\packs");
	CreateDirectoryW(j.dldir, NULL);
	packs_dialog(w, &j, L"Rise of Babel taunts");
	if (j.installed < 0 && !j.result)
		return; /* nothing new: nothing to say */
	if (j.pr.cancel)
		j.result = TP_CANCEL;
	taunts_say(j.result, tp_count(dir));
	MessageBoxW(w, msg, L"IRoN", MB_OK | (j.result ? MB_ICONWARNING : MB_ICONINFORMATION));
}
#endif
