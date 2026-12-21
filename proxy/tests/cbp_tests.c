/* Unit tests for cbpremove.c (the core's part of taking the Community Balance Patch off the PC): the game's mod list
 * switched off at process start (cbp_modlist_off, on a scratch folder) and the Workshop subscription ended at the main
 * menu (cbp_tick, with Steam's two flat calls faked). Included by thunk_test.c after lobby_tests.c (the log capture). */

static unsigned long long cbp_f_unsub[4];
static int cbp_f_n;
static unsigned cbp_f_main, cbp_f_pr;
static unsigned __cdecl cbp_fake_state(void *u, unsigned long long id)
{
	(void)u;
	return id == CBP_ITEM ? cbp_f_main : id == CBP_ITEM_PR ? cbp_f_pr : 0;
}
static unsigned long long __cdecl cbp_fake_unsub(void *u, unsigned long long id)
{
	(void)u;
	if (cbp_f_n < 4)
		cbp_f_unsub[cbp_f_n++] = id;
	return 0x77;
}
static void cbp_t_reset(int reachable, unsigned main_state, unsigned pr_state, int list_off)
{
	cbp_done = 0, cbp_first = 0, cbp_list_off = list_off, cbp_f_n = 0;
	cbp_f_main = main_state, cbp_f_pr = pr_state;
	cbp_ugc = reachable ? (void *)&cbp_f_n : 0;
	cbp_state = cbp_fake_state, cbp_unsub = cbp_fake_unsub;
	cap_clear();
}

static int cbp_t_write(const WCHAR *p, const void *d, DWORD n)
{
	DWORD w = 0;
	HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	int ok = WriteFile(f, d, n, &w, NULL) && w == n;
	CloseHandle(f);
	return ok;
}

static void test_cbp(void)
{
	static WCHAR dir[MAX_PATH], mods[MAX_PATH], list[MAX_PATH];
	static WCHAR got[1024];
	/* the mod list as the game writes it (UTF-16, no byte order mark): CBP from the Workshop, another mod, a local copy
	 * of CBP (named, no Workshop id), CBP's pre-release item, and CBP already switched off */
	static const WCHAR before[] =
		L"ID   MOD NAME   PRIORITY   ENABLED   LOCAL   TIMESTAMP   TIMESTAMP2   AUTHOR   WORKSHOP ID\r\n"
		L" 0   \"Community Balance/Bugfix Patch (CBP)\"   1   Yes   No   0   0   76561198000000007   2287791153   \r\n"
		L" 1   \"Some Other Mod\"   2   Yes   No   0   0   76561198000000001   1111111111\r\n"
		L" 2   \"My copy (CBP)\"   3   Yes   Yes   0   0   0   0\r\n"
		L" 3   \"Pre release\"   4   Yes   No   0   0   1   2528425253\r\n"
		L" 4   \"Already off\"   5   No    No   0   0   1   2287791153\r\n";
	static const WCHAR after[] =
		L"ID   MOD NAME   PRIORITY   ENABLED   LOCAL   TIMESTAMP   TIMESTAMP2   AUTHOR   WORKSHOP ID\r\n"
		L" 0   \"Community Balance/Bugfix Patch (CBP)\"   1   No    No   0   0   76561198000000007   2287791153   \r\n"
		L" 1   \"Some Other Mod\"   2   Yes   No   0   0   76561198000000001   1111111111\r\n"
		L" 2   \"My copy (CBP)\"   3   No    Yes   0   0   0   0\r\n"
		L" 3   \"Pre release\"   4   No    No   0   0   1   2528425253\r\n"
		L" 4   \"Already off\"   5   No    No   0   0   1   2287791153\r\n";
	DWORD n = GetTempPathW(MAX_PATH - 60, dir);
	if (!n) {
		check(0, "cbp: no temp folder");
		return;
	}
	wsprintfW(dir + n, L"ronfix-cbp-test-%lu\\", GetTickCount());
	CreateDirectoryW(dir, NULL);
	cbp_path(mods, dir, L"mods");
	CreateDirectoryW(mods, NULL);
	cbp_path(list, dir, L"mods\\mod-status.txt");
	check(cbp_modlist_off(dir) == 0, "cbp: no mod list, nothing to do");
	cbp_t_write(list, before, sizeof before - sizeof(WCHAR));
	int off = cbp_modlist_off(dir);
	int len = cbp_read(list, got, sizeof got - 2);
	int same = len == (int)(sizeof after - sizeof(WCHAR));
	for (int i = 0; same && i < len / 2; i++)
		same = got[i] == after[i];
	check(off == 3 && same, "cbp: CBP's rows of the game's mod list (by Workshop id or by name) get No for Yes, at the same width; "
	                        "another mod's row and the rest of the file stay as they were");
	check(cbp_modlist_off(dir) == 0, "cbp: a mod list with CBP already off is not written again");
	DeleteFileW(list);
	RemoveDirectoryW(mods);
	RemoveDirectoryW(dir);

	/* the subscription, 3 s after the first lobby tick */
	cbp_t_reset(1, 1 | 4, 0, 2); /* subscribed and installed */
	cbp_tick(1000);
	cbp_tick(3999);
	check(cbp_f_n == 0 && cap_n == 0, "cbp: nothing in the first 3 s after the first lobby tick (Steam is still being set up)");
	cbp_tick(4000);
	check(cbp_f_n == 1 && cbp_f_unsub[0] == CBP_ITEM && count_of("subscribed to Workshop item 2287791153") == 1 &&
	          count_of("unsubscribed; Steam deletes its files") == 1,
	      "cbp: this account's subscription to CBP's Workshop item ends, and the log says so");
	check(count_of("switched off in the game's mod list at the start (2 rows)") == 1,
	      "cbp: the rows switched off at the start are logged with it");
	cbp_tick(9000);
	cbp_tick(90000);
	check(cbp_f_n == 1 && count_of("CBP:") == 2, "cbp: once per game start");

	cbp_t_reset(1, 1, 1, 0); /* both items */
	cbp_tick(10), cbp_tick(3010);
	check(cbp_f_n == 2 && cbp_f_unsub[0] == CBP_ITEM && cbp_f_unsub[1] == CBP_ITEM_PR && count_of("its pre-release item") == 1,
	      "cbp: its pre-release item's subscription ends too");

	cbp_t_reset(1, 4, 0, 0); /* installed (left over), not subscribed */
	cbp_tick(10), cbp_tick(3010);
	check(cbp_f_n == 0 && count_of("is not subscribed to the Community Balance Patch") == 1 && count_of("mod list") == 0,
	      "cbp: not subscribed: nothing is sent to Steam, one line says so");

	cbp_t_reset(0, 1, 0, 0); /* Steam's Workshop interface not there */
	cbp_tick(10), cbp_tick(3010);
	check(cbp_f_n == 0 && count_of("Workshop interface is not reachable") == 1, "cbp: without Steam's Workshop interface, nothing happens and the log says so");

	cbp_t_reset(1, 0, 0, 0);
	cbp_tick(0xFFFFF000u), cbp_tick(0x00000400u); /* the tick count wraps */
	check(count_of("is not subscribed") == 1, "cbp: the 3 s are counted across the tick count's wrap");
	cbp_t_reset(0, 0, 0, 0);
	cbp_done = 1;
}
