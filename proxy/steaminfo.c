/* ------------------------------------------------------------------ player info in the lobby (core v29), THIS PC ONLY
 * Included at the end of netproxy.c, after lobbyline.c. The user (2026-12-04): "RoN lobbies suffer from a lot of
 * smurfing ... if there was a way to display someone's steam account name or something it would be of help."
 * For every other Steam player in the lobby, in the game's help box for his row (lobbyrow.c, core v32; a line in the
 * lobby's chat before) and in ronfix-net.log, on THIS PC only: his Steam level and, when
 * his Steam lets other players see them, the game's own counts of MULTIPLAYER games played and won
 * (STAT_MULTI_GAMES_PLAYED / _WON; C_steam_get_user_stat 0x5970D0 reads such counts through ISteamUserStats +0x48, the
 * same call as the flat export used here). Up to core v34 these were the totals, STAT_GAMES_PLAYED / _WON, which count
 * matches against the computer too (user, 2026-12-22: "multiplayer should only show multiplayer record"). The game's own
 * player panel in the Game Browser shows the same totals: si_panel() below has it ask for the multiplayer counts, on
 * this PC. A PC without IRoN still shows the totals: its own game asks Steam for them.
 * Facts only, never a verdict: a new real player
 * looks like a smurf on paper. Each player is also marked "played with" in Steam, so he is one click away in this
 * user's Steam "recent players" list (his profile: account age, other games, as far as he shows them).
 * Measured live 2026-12-06 (tools/frida/steaminfo_probe.py, the game at its main menu, read only): the levels of 4 of
 * 6 players (3 of 5 in a first, cold run) arrived within 4 s of RequestUserInformation, the other two stayed 0; the
 * game counts of 1 of 6 (the others' are not shown to other players). So the line waits up to SI_WAIT_MS for the
 * counts, then says they are hidden. In real lobbies (2026-12-09, core v30, 14 players): level 0 or hidden 8 of 14
 * (always with the counts hidden: a private profile), counts hidden 10 of 14. A new account shows the same as a
 * private one, so the line cannot tell a smurf; the sources a player cannot hide are in
 * reverse/feature-requests-2026-12-05.md section 2.
 * Steam is asked through the game's own steam_api.dll (flat exports, cdecl, CSteamID passed as 64 bits), on the
 * game's main thread (the lobby tick, every second), only while a lobby window is open. Nothing is sent to other
 * players and nothing in the game changes. [lobby] PlayerInfo=1 (0 = off). */

#define SI_WAIT_MS 8000
#define SI_EVERY_MS 1000
#define SI_PLAYERS 8

typedef void *(__cdecl *si_client_fn)(void);
typedef int(__cdecl *si_handle_fn)(void);
typedef void *(__cdecl *si_generic_fn)(void *, int, int, const char *);
typedef unsigned char(__cdecl *si_reqinfo_fn)(void *, unsigned long long, unsigned char);
typedef int(__cdecl *si_level_fn)(void *, unsigned long long);
typedef void(__cdecl *si_played_fn)(void *, unsigned long long);
typedef unsigned long long(__cdecl *si_reqstats_fn)(void *, unsigned long long);
typedef unsigned char(__cdecl *si_getstat_fn)(void *, unsigned long long, const char *, int *);

static int si_enabled = 1;  /* [lobby] PlayerInfo */
static int si_state;        /* 0 not tried, 1 ready, -1 not possible */
static void *si_friends, *si_stats;
static si_reqinfo_fn si_req_info;
static si_level_fn si_level;
static si_played_fn si_played_with;
static si_reqstats_fn si_req_stats;
static si_getstat_fn si_get_stat;
static DWORD si_last;

struct si_player {
	unsigned long long sid;
	DWORD asked;
	int told, here;
	int level, have, played, won; /* what his Steam shows now; have = the game counts are visible */
};
static struct si_player si_p[SI_PLAYERS];

/* the game's player panel (Game Browser: wins, losses, ratio of the player clicked on) names its two counts in
 * C_register_stat_callbacks 0x4C0AE0, "push offset name" at 0x4C0B89 (won) and 0x4C0C3A (played); the losses are the
 * difference, so both change or none does. Read only by this panel: the counting of finished games uses other copies of
 * the names. 1 = done, 0 = not the expected code (nothing changed). */
static const char SI_PLAYED[] = "STAT_MULTI_GAMES_PLAYED", SI_WON[] = "STAT_MULTI_GAMES_WON";
static int si_panel_at(unsigned char *won, unsigned char *played)
{
	static const char *const was[2] = { "STAT_GAMES_WON", "STAT_GAMES_PLAYED" };
	const char *to[2] = { SI_WON, SI_PLAYED };
	unsigned char *at[2] = { won, played };
	for (int i = 0; i < 2; i++) {
		unsigned char code[8];
		const char *name;
		char text[20];
		if (!safe_read(at[i], code, 8) || code[0] != 0x68 || code[5] != 0x83 || code[6] != 0xec || code[7] != 0x60)
			return 0;
		name = *(const char **)(code + 1);
		int n = lstrlenA(was[i]) + 1;
		if (!safe_read(name, text, n))
			return 0;
		while (n-- > 0)
			if (text[n] != was[i][n])
				return 0;
	}
	for (int i = 0; i < 2; i++)
		if (!write_code(at[i] + 1, (const unsigned char *)&to[i], 4)) {
			if (i)
				write_code(at[0] + 1, (const unsigned char *)&was[0], 4); /* the name it had, as text: both or none */
			return 0;
		}
	return 1;
}
static void si_panel(void)
{
	logline(si_panel_at(LF_EX(0x004C0B89), LF_EX(0x004C0C3A)) ? "LOBBY player panel: shows multiplayer games only, on this PC"
	                                                         : "LOBBY player panel: as the game has it (unexpected code)");
}

/* the 17-digit Steam ID64 as text -> its number; 0 = not one */
static unsigned long long si_parse(const char *s)
{
	unsigned long long v = 0;
	int n = 0;
	for (; s[n]; n++) {
		if (s[n] < '0' || s[n] > '9')
			return 0;
		v = v * 10 + (unsigned)(s[n] - '0');
	}
	return n == 17 && s[0] == '7' && s[1] == '6' ? v : 0;
}

/* Steam's interfaces and the flat calls, once; 0 = not possible (logged once) */
static int si_init(void)
{
	if (si_state)
		return si_state > 0;
#ifndef RONFIX_TEST
	HMODULE sa = GetModuleHandleA("steam_api.dll");
	si_client_fn client_fn = sa ? (si_client_fn)GetProcAddress(sa, "SteamClient") : 0;
	si_handle_fn user_fn = sa ? (si_handle_fn)GetProcAddress(sa, "SteamAPI_GetHSteamUser") : 0;
	si_handle_fn pipe_fn = sa ? (si_handle_fn)GetProcAddress(sa, "SteamAPI_GetHSteamPipe") : 0;
	si_generic_fn generic = sa ? (si_generic_fn)GetProcAddress(sa, "SteamAPI_ISteamClient_GetISteamGenericInterface") : 0;
	if (sa) {
		si_req_info = (si_reqinfo_fn)GetProcAddress(sa, "SteamAPI_ISteamFriends_RequestUserInformation");
		si_level = (si_level_fn)GetProcAddress(sa, "SteamAPI_ISteamFriends_GetFriendSteamLevel");
		si_played_with = (si_played_fn)GetProcAddress(sa, "SteamAPI_ISteamFriends_SetPlayedWith");
		si_req_stats = (si_reqstats_fn)GetProcAddress(sa, "SteamAPI_ISteamUserStats_RequestUserStats");
		si_get_stat = (si_getstat_fn)GetProcAddress(sa, "SteamAPI_ISteamUserStats_GetUserStat");
	}
	void *client = client_fn ? client_fn() : 0;
	int user = user_fn ? user_fn() : 0, pipe = pipe_fn ? pipe_fn() : 0;
	if (client && user && pipe && generic) {
		si_friends = generic(client, user, pipe, "SteamFriends015");
		si_stats = generic(client, user, pipe, "STEAMUSERSTATS_INTERFACE_VERSION011");
	}
#endif
	if (!si_friends || !si_req_info || !si_level) {
		logline("LOBBY player info off: Steam's friends interface is not reachable");
		si_state = -1;
		return 0;
	}
	si_state = 1;
	logline("LOBBY player info on ([lobby] PlayerInfo=1): Steam level%s of each player, in the lobby on this PC only",
	        si_stats && si_req_stats && si_get_stat ? " and multiplayer games played / won where his Steam shows them" : "");
	return 1;
}

/* the game's counts of multiplayer games; 1 = his Steam shows them */
static int si_counts(unsigned long long sid, int *played, int *won)
{
	*played = *won = -1;
	if (!si_stats || !si_get_stat)
		return 0;
	if (!(si_get_stat(si_stats, sid, SI_PLAYED, played) & 0xff))
		return 0;
	if (!(si_get_stat(si_stats, sid, SI_WON, won) & 0xff))
		*won = -1;
	return *played >= 0;
}

/* what his Steam shows, as text (out: 120 bytes) */
static void si_text(int level, int have, int played, int won, char *out)
{
	int n = wsprintfA(out, "Steam level %d%s", level, level ? "" : " (or hidden)");
	if (have && won >= 0)
		wsprintfA(out + n, ", %d multiplayer games, %d won", played, won);
	else if (have)
		wsprintfA(out + n, ", %d multiplayer games", played);
	else
		wsprintfA(out + n, ", game counts hidden");
}

/* the player behind a network player object; 0 = nothing known about him (yet) */
static const struct si_player *si_of_peer(const unsigned char *peer)
{
	char steam[40];
	if (!si_enabled || si_state <= 0 || !peer)
		return 0;
	read_wstring(peer + 0x5c, steam, sizeof steam);
	unsigned long long sid = si_parse(steam);
	for (int i = 0; sid && i < SI_PLAYERS; i++)
		if (si_p[i].sid == sid && si_p[i].told)
			return &si_p[i];
	return 0;
}

/* the lobby tick (main thread) */
static void si_tick(int setup_open, int setup_opened_now, DWORD now)
{
	if (setup_opened_now)
		for (int i = 0; i < SI_PLAYERS; i++)
			si_p[i].sid = 0;
	if (!si_enabled || !setup_open || now - si_last < SI_EVERY_MS)
		return;
	si_last = now;
	if (!si_init())
		return;
	for (int i = 0; i < SI_PLAYERS; i++)
		si_p[i].here = 0;
	for (int k = 0; k < 8; k++) {
		char steam[40];
		unsigned flags = 0;
		if (!seen[k].ptr || !safe_read(seen[k].ptr + PEER_FLAGS, &flags, 4) || (flags & 4) || !seen[k].name[0])
			continue;
		read_wstring(seen[k].ptr + 0x5c, steam, sizeof steam);
		unsigned long long sid = si_parse(steam);
		if (!sid)
			continue; /* no Steam account (Xbox / Microsoft Store): nothing to ask */
		struct si_player *p = 0, *free_p = 0;
		for (int i = 0; i < SI_PLAYERS; i++) {
			if (si_p[i].sid == sid)
				p = &si_p[i];
			else if (!si_p[i].sid && !free_p)
				free_p = &si_p[i];
		}
		if (!p) {
			if (!(p = free_p))
				continue;
			p->sid = sid, p->asked = now, p->told = 0;
			si_req_info(si_friends, sid, 0);
			if (si_stats && si_req_stats)
				si_req_stats(si_stats, sid);
			if (si_played_with)
				si_played_with(si_friends, sid);
		}
		p->here = 1;
		p->have = si_counts(sid, &p->played, &p->won), p->level = si_level(si_friends, sid); /* Steam's own cache */
		if (p->told || (!(p->level > 0 && p->have) && now - p->asked < SI_WAIT_MS))
			continue; /* in the log already, or give Steam a few seconds */
		char line[120];
		si_text(p->level, p->have, p->played, p->won, line);
		logline("LOBBY info: %s: %s", seen[k].name, line);
		p->told = 1;
	}
	for (int i = 0; i < SI_PLAYERS; i++) /* gone: forget, so a player who comes back is shown again */
		if (si_p[i].sid && !si_p[i].here)
			si_p[i].sid = 0;
}
