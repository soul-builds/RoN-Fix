/* ------------------------------------------------------------------ CBP taken off this PC (core v33), at every start
 * Included by netproxy.c. The user, 2026-12-20: every IRoN installation removes the Community Balance Patch (CBP,
 * Steam Workshop item 2287791153) from the player's PC; chosen: unsubscribe and clean up, for every player, no switch.
 * The rules and the file part are in cbp_clean.h, shared with the setup (every Install) and the updater (every start,
 * the game folder and the user's settings). The core does the two parts only the game's own process can do in time:
 *   - at process start (DllMain, before the game reads it at C_load_mod_status_file 0x00A244E0): CBP's rows of the
 *     game's mod list (mods\mod-status.txt) are switched off, so the game does not load CBP in this run either;
 *   - at the main menu (the lobby tick, the game's main thread, 3 s after the first tick: Steam is set up): when this
 *     Steam account is subscribed to CBP's Workshop items (ISteamUGC::GetItemState, bit 1 = subscribed), the
 *     subscription ends (ISteamUGC::UnsubscribeItem). Through the game's own steam_api.dll (flat exports, cdecl, the
 *     item id as 64 bits) and STEAMUGC_INTERFACE_VERSION009, the version the game itself uses (its ModSteamWorkshop
 *     class). Steam then deletes the item's files; without the subscription it never downloads them again.
 * Steam's other settings, the game's other mods and everything in a match are left alone. */
#include "cbp_clean.h"

typedef void *(__cdecl *cbp_client_fn)(void);
typedef int(__cdecl *cbp_handle_fn)(void);
typedef void *(__cdecl *cbp_generic_fn)(void *, int, int, const char *);
typedef unsigned(__cdecl *cbp_state_fn)(void *, unsigned long long);
typedef unsigned long long(__cdecl *cbp_unsub_fn)(void *, unsigned long long);

static int cbp_list_off;   /* CBP's rows of the mod list switched off at process start */
static int cbp_done;       /* the Steam part ran (once per game start) */
static DWORD cbp_first;    /* the first lobby tick */
static void *cbp_ugc;      /* Steam's ISteamUGC */
static cbp_state_fn cbp_state;
static cbp_unsub_fn cbp_unsub;

/* DllMain, process start: the game folder is the core's own folder */
static void cbp_at_start(HINSTANCE inst)
{
	WCHAR w[MAX_PATH];
	DWORD n = GetModuleFileNameW(inst, w, MAX_PATH);
	while (n > 0 && w[n - 1] != L'\\')
		n--;
	if (n == 0 || n >= MAX_PATH - 40)
		return;
	w[n] = 0;
	cbp_list_off = cbp_modlist_off(w);
}

/* Steam's Workshop interface and the two flat calls; 0 = not reachable */
static int cbp_init(void)
{
#ifndef RONFIX_TEST
	HMODULE sa = GetModuleHandleA("steam_api.dll");
	cbp_client_fn client_fn = sa ? (cbp_client_fn)GetProcAddress(sa, "SteamClient") : 0;
	cbp_handle_fn user_fn = sa ? (cbp_handle_fn)GetProcAddress(sa, "SteamAPI_GetHSteamUser") : 0;
	cbp_handle_fn pipe_fn = sa ? (cbp_handle_fn)GetProcAddress(sa, "SteamAPI_GetHSteamPipe") : 0;
	cbp_generic_fn generic = sa ? (cbp_generic_fn)GetProcAddress(sa, "SteamAPI_ISteamClient_GetISteamGenericInterface") : 0;
	if (sa) {
		cbp_state = (cbp_state_fn)GetProcAddress(sa, "SteamAPI_ISteamUGC_GetItemState");
		cbp_unsub = (cbp_unsub_fn)GetProcAddress(sa, "SteamAPI_ISteamUGC_UnsubscribeItem");
	}
	void *client = client_fn ? client_fn() : 0;
	int user = user_fn ? user_fn() : 0, pipe = pipe_fn ? pipe_fn() : 0;
	if (client && user && pipe && generic)
		cbp_ugc = generic(client, user, pipe, "STEAMUGC_INTERFACE_VERSION009");
#endif
	return cbp_ugc && cbp_state && cbp_unsub;
}

/* every lobby tick (main thread, also at the main menu); does its work once, 3 s after the first tick */
static void cbp_tick(DWORD now)
{
	static const unsigned long long items[2] = { CBP_ITEM, CBP_ITEM_PR };
	static const char *const what[2] = { "the Community Balance Patch", "its pre-release item" };
	if (cbp_done)
		return;
	if (!cbp_first) {
		cbp_first = now ? now : 1;
		return;
	}
	if (now - cbp_first < 3000)
		return;
	cbp_done = 1;
	if (cbp_list_off)
		logline("CBP: the Community Balance Patch was switched off in the game's mod list at the start (%d row%s), so the "
		        "game did not load it", cbp_list_off, cbp_list_off == 1 ? "" : "s");
	if (!cbp_init()) {
		logline("CBP: Steam's Workshop interface is not reachable: whether this account is subscribed to CBP is checked "
		        "again at the next start");
		return;
	}
	int subscribed = 0;
	for (int k = 0; k < 2; k++) {
		if (!(cbp_state(cbp_ugc, items[k]) & 1))
			continue;
		subscribed++;
		unsigned long long call = cbp_unsub(cbp_ugc, items[k]);
		logline("CBP: this Steam account was subscribed to Workshop item %lu (%s): %s; Steam deletes its files",
		        (unsigned long)items[k], what[k], call ? "unsubscribed" : "Steam refused the unsubscribe (tried again at the next start)");
	}
	if (!subscribed)
		logline("CBP: this Steam account is not subscribed to the Community Balance Patch");
}
