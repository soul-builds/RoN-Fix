/* Builds the setup's install / restore actions (setup.c) into a DLL so tools/test-setup.ps1 can run them on a
 * scratch game folder from PowerShell. The resources (setup.res) are linked into this DLL. */
#define SETUP_TEST
#include "../setup.c"

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
	(void)reserved;
	if (reason == DLL_PROCESS_ATTACH)
		resmod = inst;
	return TRUE;
}

/* action 0 install, 1 install without updates, 2 restore, 3 install with logs yes, 4 install with logs no.
 * self = the file to copy as ronfix\RoN-Fix.exe. Returns the action's code (0 ok, 1 refused, 2 access denied);
 * the message goes to out. */
__declspec(dllexport) int __stdcall setup_test_run(int action, const WCHAR *dir, const WCHAR *self, WCHAR *out, int cap)
{
	no_shortcut = 1;
	lstrcpynW(selfpath, self, MAX_PATH);
	msg[0] = 0;
	int r = action == 2 ? do_restore(dir) : do_install(dir, action != 1, action == 3 ? 1 : action == 4 ? 0 : -1);
	lstrcpynW(out, msg, cap);
	return r;
}


/* problem reports: 0 = the game's order next to self (the word goes to out), 1 = may the question at Restore come (dir), 2 = the sentence for a
 * result (r; kept) */
__declspec(dllexport) int __stdcall setup_test_report(int action, const WCHAR *where, int r, int kept, WCHAR *out, int cap)
{
	char word[16] = "";
	out[0] = 0;
	if (action == 0) {
		int ok = report_order(where, word, sizeof word);
		MultiByteToWideChar(CP_ACP, 0, word, -1, out, cap);
		return ok;
	}
	if (action == 1)
		return report_asked(where);
	report_words((enum rp_sent)r, kept, out, cap);
	return lstrlenW(out);
}

/* the game-running check: action 0 = game_running() (G_NONE 0, G_OPEN 1, G_STUCK 2), 1 = game_end() (1 = none left) */
__declspec(dllexport) int __stdcall setup_test_game(int action)
{
	return action ? game_end() : game_running();
}
__declspec(dllexport) int __stdcall setup_test_classify(int procs, int shown, int hung)
{
	return game_classify(procs, shown, hung);
}

/* the ban list as the "Banned players" window reads it: one line per ban, "name<TAB>date<TAB>ids<LF>"; returns the
 * count (-1 = too big) */
__declspec(dllexport) int __stdcall setup_test_bans_list(const WCHAR *dir, WCHAR *out, int cap)
{
	int n = bans_read(dir), len = 0;
	out[0] = 0;
	for (int k = 0; k < nbans && len < cap - 1; k++) {
		WCHAR line[200];
		_snwprintf(line, 200, L"%ls\t%ls\t%hs%hs%hs\n", bans[k].name, bans[k].date, bans[k].id[0], bans[k].nid > 1 ? " " : "",
		           bans[k].nid > 1 ? bans[k].id[1] : "");
		line[199] = 0;
		lstrcpynW(out + len, line, cap - len);
		len += lstrlenW(out + len);
	}
	return n;
}

/* unban the player in row `row` of that list, as the window's Unban button does (all of that row's ids) */
__declspec(dllexport) int __stdcall setup_test_bans_unban(const WCHAR *dir, int row)
{
	static char ids[4][24];
	int n = 0;
	if (bans_read(dir) < 0)
		return bans_unban(dir, ids, 0);
	if (row < 0 || row >= nbans)
		return -1;
	for (int i = 0; i < bans[row].nid; i++)
		lstrcpynA(ids[n++], bans[row].id[i], 24);
	return bans_unban(dir, ids, n);
}

/* the Start menu entry, in a scratch folder in place of the Start menu's Programs folder. app_start 0: what an
 * install does with `target` (the installed app); 1: what the window does when `target` is the file that was started */
__declspec(dllexport) void __stdcall setup_test_shortcut(const WCHAR *progs, const WCHAR *target, int app_start)
{
	HRESULT co = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
	if (app_start)
		shortcut_rename_in(progs, target);
	else
		shortcut_in(progs, target);
	if (SUCCEEDED(co))
		CoUninitialize();
}

/* 1: the next installs behave as if Windows (Smart App Control) refused the loader */
__declspec(dllexport) void __stdcall setup_test_refuse_loader(int on) { test_refuse_loader = on; }

/* used by the window code only, which this test build leaves out */
__attribute__((used)) static void *const window_only[] = { (void *)find_game, (void *)installed_release, (void *)consent_known, (void *)consent_now, (void *)sac_state, (void *)sac_text };

/* the art and sound packs (packs.c): key = the test script's own public key (a 72-byte BCRYPT_ECCPUBLIC_BLOB) in place
 * of IRoN's; remove 1 = take every pack out. Returns how many packs were installed, or minus the reason. */
__declspec(dllexport) int __stdcall setup_test_packs(const WCHAR *dir, const WCHAR *dldir, const unsigned char *key, int remove)
{
	packs_test_key = key;
	if (remove) {
		packs_remove_all(dir);
		return 0;
	}
	int n = 0, r = packs_install_from(dir, dldir, &n);
	return r ? -r : n;
}

/* a taunt pack (taunts.c): zip = the player's file, 0 = remove the pack. Returns how many taunts are in, or minus the
 * reason; out gets what the player is told. cancel 1 = as if the player had pressed Cancel right away */
__declspec(dllexport) int __stdcall setup_test_taunts(const WCHAR *dir, const WCHAR *zip, int cancel, WCHAR *out, int cap)
{
	out[0] = 0;
	if (!zip) {
		tp_remove(dir);
		return tp_count(dir);
	}
	struct packs_progress pr = { 0, 0, cancel };
	int r = taunts_install(dir, zip, &pr);
	taunts_say(r, tp_count(dir));
	lstrcpynW(out, msg, cap);
	return r ? -r : tp_count(dir);
}

/* the hosted pack as the setup installs it once downloaded: the signed list (taunts.txt + .sig, the test script's key)
 * and the .zip it names in dldir. Returns how many taunts are in, or minus the reason; *version = the pack's version in */
__declspec(dllexport) int __stdcall setup_test_taunt_pack(const WCHAR *dir, const WCHAR *dldir, const unsigned char *key, int *version)
{
	packs_test_key = key;
	int r = taunts_from_download(dir, dldir, NULL);
	*version = tp_version(dir);
	return r ? -r : tp_count(dir);
}
