/* ------------------------------------------------------------------ lobby fixes (core v12), HOST ONLY
 * Included by netproxy.c after the lobby logging (it reuses its slot table and peer list scans and its PlayFab
 * wrappers). reverse/lobby-boot-ban.md has the analysis: the game's "Boot Player" only clears the slot, the
 * booted player stays in the PlayFab lobby and the P2P network (the ghost), and nothing can ban anyone. The fix is
 * PlayFab's own PFLobbyForceRemoveMember(game lobby, member, preventRejoin), which only the lobby owner (the host) may
 * call. The member-removed event then cleans the player out on every client through the game's normal "member left"
 * path, so only the host needs RoN-Fix for this. A booted or spamming player may join again (the user, 2026-12-06:
 * "people are allowed to join back once booted; the whole point of a ban is that they can't join back until they have
 * been unbanned"). preventRejoin: PlayFab never takes it back for that room, so a player unbanned while the room was
 * open stayed out of it (live 2026-12-22). So a banned player is removed without it, again at every return, and only
 * from the 4th removal in one room with it (LF_FREE_KICKS).
 *   - Boot (core v28): seen the moment the host chooses it (the slot's type byte +0x34 turns 7,
 *     C_setup_set_slot_value 0x5BA970). A booted player whose game is still connected 1.5 s later (the ghost) is
 *     removed, free to join again. Before v28 the boot was only noticed when the slot cleared and the ban waited for
 *     a ghost; a booted player's own game leaves within 0.1-0.5 s (every boot in the logs, 2026-12-05), so a Shift
 *     ban was never written.
 *   - Ban: Shift held while choosing Boot, or the slot menu's own "Ban (IRoN)" entry (core v28, [lobby]
 *     BanEntry=1): his entity id and Steam ID go to ronfix-bans.txt at once, and he is kept out of every room this PC
 *     hosts until he is unbanned: in the lobby's own ban list (presets.c, next to the presets' name box; the user,
 *     2026-12-22), in the IRoN app, or in the file.
 *   - Ban list ronfix-bans.txt (game folder): PlayFab entity ids (1-16 hex) or Steam ID64s, '#' starts a comment.
 *     A listed player is removed as soon as PlayFab reports him joining (before he gets a slot), or when he shows up
 *     in the network list.
 *   - Ready spam: SpamKick ready toggles (0 <-> 1) within 5 s from one slot removes that player (free to rejoin).
 * Acts only: as host, in the lobby (setup window open), never once the start countdown runs or the game started
 * (netsys flag 0x40), never on this PC's player, only through the game lobby's handle (the one we post lobby data
 * to as host / created), at most one removal per 500 ms. [lobby] Fixes=1 (0 = off), BootKick=1, SpamKick=12.
 * Calls happen on the main thread (check_pulse), where the game makes its own PlayFab calls. ctx = NULL: the
 * proxy's completion dispatch then finds no request of its own and skips it (CP 0x10031d.. case 5,
 * N_remove_list_node_locked returns 0). */

#define LF_BOOT_GRACE_MS 1500
#define LF_GAP_MS 500
#define LF_MAXBANS 4096       /* ids; the setup's Unban window takes a file of up to 64 KB (setup/bans.c BAN_FILE_MAX) */
#define LF_BAN_FILE_MAX 65536

static int lf_enabled = 1, lf_bootkick = 1, lf_spamkick = 12;
static void *lf_game_lobby;
static char lf_ban_path[MAX_PATH];
static char lf_bans[LF_MAXBANS][24];
static int lf_nbans;
static FILETIME lf_ban_time;
static unsigned lf_ban_gen; /* counts the changes of the list in memory (the lobby's dropdown is then filled anew) */
static DWORD lf_ban_check, lf_last_kick;

struct lf_kick {
	char id[24], name[48], why[64];
	int ban, done; /* ban: on the ban list (counted per room, lf_outs) */
	DWORD at;
};
static struct lf_kick lf_q[8];
/* the banned players removed from this room: how often, when last. out: removed, his game not gone yet (no second
 * removal until he joins again, or LF_STUCK_MS have passed); blocked: removed with preventRejoin, PlayFab keeps him
 * out of this room for good, unbanned or not */
struct lf_out {
	char id[24];
	int n, out, blocked;
	DWORD at;
};
static struct lf_out lf_outs[16];
static int lf_nouts;
#define LF_FREE_KICKS 3    /* removals of a banned player in one room that leave him free to return once unbanned */
#define LF_STUCK_MS 10000

/* core v28: boots seen in the slot table (slot_scan), handled in lf_tick; the boots of the last moments, while the
 * booted player's own game is still leaving (an entry is dropped once he has left, or was removed as a ghost) */
struct lf_boot {
	char id[24], steam[24], name[48];
	int ban, used;
	DWORD at;
};
static struct lf_boot lf_pend[8];     /* by slot */
static struct lf_boot lf_booted[16];  /* booted, his game not seen leaving yet */
static int lf_nbooted;
static DWORD lf_ban_click[8];         /* per slot: the host chose Ban (IRoN), or Boot with Shift held (GetTickCount) */
#define LF_BAN_CLICK_MS 3000
static int lf_banentry = 1, lf_menu_ok; /* [lobby] BanEntry; the slot menu's click is watched (lf_menu_install) */

static void lf_strcpy(char *d, const char *s, int cap)
{
	int i = 0;
	for (; s && s[i] && i < cap - 1; i++)
		d[i] = s[i];
	d[i] = 0;
}

/* a PlayFab entity id: 1 to 16 hex digits. PlayFab drops leading zeros (35 of 590 ids in the user's log have 15 or
 * 14, and the user says ids can be as short as one character, 2026-12-06); before core v28 only exactly 16 counted, so
 * those players could be neither kicked nor banned. Never a Steam ID cut short (digits only, starting 7656). */
static int lf_is_entity(const char *s)
{
	int n = 0, dec = 1;
	for (; s[n]; n++) {
		char c = s[n];
		if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f')))
			return 0;
		if (c < '0' || c > '9')
			dec = 0;
	}
	return n >= 1 && n <= 16 && !(dec && n >= 4 && s[0] == '7' && s[1] == '6' && s[2] == '5' && s[3] == '6');
}

static int lf_is_steamid(const char *s)
{
	int n = 0;
	for (; s[n]; n++)
		if (s[n] < '0' || s[n] > '9')
			return 0;
	return n == 17 && s[0] == '7' && s[1] == '6';
}

static char lf_ban_buf[LF_BAN_FILE_MAX + 1];
/* the ban file (its first 64 KB) into lf_ban_buf: its length, -1 = not there or not readable just now */
static int lf_ban_read(int *big)
{
	DWORD got = 0, high = 0, size;
	HANDLE f = CreateFileA(lf_ban_path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return -1;
	size = GetFileSize(f, &high);
	*big = high || size > LF_BAN_FILE_MAX;
	BOOL ok = ReadFile(f, lf_ban_buf, LF_BAN_FILE_MAX, &got, NULL);
	CloseHandle(f);
	if (!ok)
		return -1;
	lf_ban_buf[got] = 0;
	return (int)got;
}
/* the ids of a ban file's text into the list in memory: every id on a line counts (a line may hold the entity id AND
 * the Steam ID); '#' to the end of the line is a comment. Returns the ids that did not fit. */
static int lf_bans_parse(const char *buf)
{
	int skipped = 0, before = lf_nbans;
	lf_nbans = 0;
	for (const char *p = buf; *p;) {
		char w[32];
		int n = 0;
		while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
			p++;
		if (*p == '#') {
			while (*p && *p != '\n')
				p++;
			continue;
		}
		while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != '#') {
			if (n < 31)
				w[n++] = *p;
			p++;
		}
		w[n] = 0;
		if (n && (lf_is_entity(w) || lf_is_steamid(w))) {
			if (lf_nbans < LF_MAXBANS)
				lf_strcpy(lf_bans[lf_nbans++], w, 24);
			else
				skipped++;
		}
	}
	if (before || lf_nbans)
		lf_ban_gen++;
	return skipped;
}

static void lf_bans_load(DWORD now)
{
	WIN32_FILE_ATTRIBUTE_DATA a;
	int big = 0;
	if (!lf_ban_path[0] || (lf_ban_check && now - lf_ban_check < 5000))
		return;
	lf_ban_check = now;
	if (!GetFileAttributesExA(lf_ban_path, GetFileExInfoStandard, &a)) {
		if (lf_nbans)
			lf_ban_gen++;
		lf_nbans = 0;
		return;
	}
	if (lf_nbans && a.ftLastWriteTime.dwLowDateTime == lf_ban_time.dwLowDateTime && a.ftLastWriteTime.dwHighDateTime == lf_ban_time.dwHighDateTime)
		return;
	if (lf_ban_read(&big) < 0)
		return; /* the time stamp is kept only after a read: the next check tries again */
	lf_ban_time = a.ftLastWriteTime;
	if (big)
		logline("LOBBY ban list: ronfix-bans.txt is larger than %d KB: only its first %d KB are read, later bans are NOT enforced",
		        LF_BAN_FILE_MAX / 1024, LF_BAN_FILE_MAX / 1024);
	int skipped = lf_bans_parse(lf_ban_buf);
	logline("LOBBY ban list: %d entr%s from ronfix-bans.txt", lf_nbans, lf_nbans == 1 ? "y" : "ies");
	if (skipped)
		logline("LOBBY ban list FULL: %d more id(s) in ronfix-bans.txt are NOT enforced (at most %d)", skipped, LF_MAXBANS);
}
static int lf_banned(const char *id)
{
	for (int k = 0; id && id[0] && k < lf_nbans; k++)
		if (!lstrcmpiA(id, lf_bans[k]))
			return 1;
	return 0;
}

static void lf_ban_add(const char *entity, const char *steam, const char *name)
{
	char line[200];
	SYSTEMTIME t;
	DWORD w;
	GetLocalTime(&t);
	if (!lf_ban_path[0])
		return;
	int big = 0, len = lf_ban_read(&big); /* a last line without its end (edited by hand): the ban would be in its comment */
	int n = wsprintfA(line, "%s%s%s%s  # %s, banned %04u-%02u-%02u\r\n", len > 0 && !big && lf_ban_buf[len - 1] != '\n' ? "\r\n" : "", entity, steam[0] ? " " : "", steam, name, t.wYear, t.wMonth, t.wDay);
	HANDLE f = CreateFileA(lf_ban_path, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return;
	WriteFile(f, line, (DWORD)n, &w, NULL);
	CloseHandle(f);
	int room = LF_MAXBANS - lf_nbans;
	if (room > 0 && entity[0])
		lf_strcpy(lf_bans[lf_nbans++], entity, 24);
	if (lf_nbans < LF_MAXBANS && steam[0])
		lf_strcpy(lf_bans[lf_nbans++], steam, 24);
	lf_ban_gen++;
	if (room > 0)
		logline("LOBBY ban list: %s added", name);
	else
		logline("LOBBY ban list FULL: %s written to ronfix-bans.txt but NOT enforced (at most %d ids)", name, LF_MAXBANS);
}

static int lf_same(const char *a, const char *b) /* two ids, any case */
{
	int i = 0;
	for (; a[i] && b[i]; i++)
		if ((a[i] >= 'a' && a[i] <= 'z' ? a[i] - 32 : a[i]) != (b[i] >= 'a' && b[i] <= 'z' ? b[i] - 32 : b[i]))
			return 0;
	return !a[i] && !b[i];
}
/* the banned players removed from this room (0 = never) */
static struct lf_out *lf_out_of(const char *id)
{
	for (int k = 0; k < lf_nouts; k++)
		if (lf_same(lf_outs[k].id, id))
			return &lf_outs[k];
	return 0;
}
static struct lf_out *lf_out_new(const char *id)
{
	struct lf_out *o = lf_out_of(id);
	if (o)
		return o;
	if (lf_nouts < 16)
		o = &lf_outs[lf_nouts++];
	else /* more than 16 of them in one room: the one longest gone makes room */
		for (int k = 0; k < 16; k++)
			if (!o || (int)(lf_outs[k].at - o->at) < 0)
				o = &lf_outs[k];
	lf_strcpy(o->id, id, 24);
	o->n = o->out = o->blocked = 0, o->at = 0;
	return o;
}

/* the entry of a player booted from this room (by entity id or Steam ID), 0 = none */
static struct lf_boot *lf_booted_find(const char *id, const char *steam)
{
	for (int k = 0; k < lf_nbooted && k < 16; k++)
		if ((id && id[0] && !lstrcmpiA(id, lf_booted[k].id)) || (steam && steam[0] && lf_booted[k].steam[0] && !lstrcmpiA(steam, lf_booted[k].steam)))
			return &lf_booted[k];
	return 0;
}
static void lf_room_reset(void)
{
	lf_nouts = 0;
	lf_nbooted = 0;
	for (int i = 0; i < 8; i++)
		lf_ban_click[i] = 0;
}

/* queue a removal (entity id = PlayFab id, lf_is_entity) */
static void lf_kick(const char *id, const char *name, const char *why, int ban)
{
	if (!lf_enabled || !id || !lf_is_entity(id) || !lstrcmpiA(id, pf_user))
		return;
	struct lf_out *o = ban ? lf_out_of(id) : 0;
	if (o && (o->out || o->blocked))
		return; /* just removed: his game is still leaving */
	for (int k = 0; k < 8; k++)
		if (lf_q[k].id[0] && !lf_q[k].done && !lstrcmpiA(lf_q[k].id, id))
			return;
	for (int k = 0; k < 8; k++)
		if (!lf_q[k].id[0] || lf_q[k].done) {
			lf_strcpy(lf_q[k].id, id, 24);
			lf_strcpy(lf_q[k].name, name && name[0] ? name : id, 48);
			lf_strcpy(lf_q[k].why, why, 64);
			lf_q[k].ban = ban;
			lf_q[k].done = 0;
			return;
		}
}

/* the state the fixes may act in: host, lobby open, game not starting or running */
static int lf_may_act(void *self, const char **reason)
{
	unsigned flags = 0;
	void *setup = 0;
	if (!safe_read((char *)self + NETSYS_FLAGS, &flags, 4) || !(flags & 1)) {
		*reason = "not the host";
		return 0;
	}
	if (flags & 0x40) {
		*reason = "the game is running";
		return 0;
	}
	if (!safe_read(exe_base + RVA_SETUPWIN_PTR, &setup, 4) || !setup) {
		*reason = "no lobby open";
		return 0;
	}
	if (cd_running()) { /* the host's start countdown */
		*reason = "the game is starting";
		return 0;
	}
	if (!lf_game_lobby) {
		*reason = "game lobby handle not known yet";
		return 0;
	}
	return 1;
}

/* PlayFab events (from pf_log_change / pf_log_post, main thread) */
static void lf_on_lobby_created(void *lobby) { lf_game_lobby = lobby, lf_room_reset(); }
static void lf_on_lobby_data_post(void *lobby) /* only the owner writes lobby data */
{
	if (lobby != lf_game_lobby) {
		lf_game_lobby = lobby;
		lf_room_reset();
	}
}
static void lf_on_lobby_gone(void *lobby)
{
	if (lobby == lf_game_lobby) {
		lf_game_lobby = 0;
		lf_room_reset();
		for (int k = 0; k < 8; k++)
			lf_q[k].id[0] = 0;
	}
}
static void lf_on_member_added(void *lobby, const char *id)
{
	lf_bans_load(GetTickCount());
	struct lf_out *o = lobby == lf_game_lobby && id ? lf_out_of(id) : 0;
	if (o)
		o->out = 0; /* a banned player removed before is back */
	if (lobby == lf_game_lobby && lf_banned(id))
		lf_kick(id, id, "on the ban list", 1);
}

/* ---- the ban list in the lobby (presets.c shows it; the user, 2026-12-22: "I want the ban list to be there somewhere
 * within the game menu"). The file as setup/bans.c takes it: a line with one id or more is a ban, its comment "# <name>,
 * banned <date>" (else the whole comment) names the player. */
#define LF_ROWS 40
struct lf_banrow {
	WCHAR name[64], date[12];
	char id[12][24]; /* the player's ids, of every line about that player */
	int nid;
};
static struct lf_banrow lf_rows[LF_ROWS]; /* newest first: the core adds at the end of the file */
static int lf_nrows;

static int lf_ws(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
/* the next id of a line (b[*p] up to end), 0 = no more; *p is then at the '#' of its comment, or at end */
static int lf_next_id(const char *b, int *p, int end, char *id)
{
	while (*p < end) {
		char w[32];
		int n = 0;
		while (*p < end && lf_ws(b[*p]))
			++*p;
		if (*p >= end || b[*p] == '#')
			return 0;
		while (*p < end && !lf_ws(b[*p]) && b[*p] != '#') {
			if (n < 31)
				w[n++] = b[*p];
			++*p;
		}
		w[n] = 0;
		if (lf_is_entity(w) || lf_is_steamid(w)) {
			lf_strcpy(id, w, 24);
			return 1;
		}
	}
	return 0;
}
/* part of a comment as text for a row: UTF-8 (what the core writes), else the ANSI code page (edited by hand); without
 * '#', which starts the game's own codes in a row (#ICON87), and control characters */
static void lf_widen(const char *s, int n, WCHAR *out, int cap)
{
	WCHAR w[200];
	int k = 0, m;
	if (n > 199)
		for (n = 199; n > 0 && ((unsigned char)s[n] & 0xc0) == 0x80;) /* never in the middle of a letter */
			n--;
	m = n > 0 ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, n, w, 200) : 0;
	if (m <= 0 && n > 0)
		m = MultiByteToWideChar(CP_ACP, 0, s, n, w, 200);
	for (int i = 0; i < m && k < cap - 1; i++)
		if (w[i] >= 0x20 && w[i] != 0x7f && w[i] != L'#')
			out[k++] = w[i];
	if (k > 0 && out[k - 1] >= 0xd800 && out[k - 1] < 0xdc00)
		k--; /* half of a letter outside the BMP */
	out[k] = 0;
}
static void lf_row_name(struct lf_banrow *r, const char *b, int hash, int end)
{
	int a = hash + 1, z = end, cut = -1;
	r->name[0] = r->date[0] = 0;
	while (a < z && lf_ws(b[a]))
		a++;
	while (z > a && lf_ws(b[z - 1]))
		z--;
	for (int k = z - 9; k >= a && cut < 0; k--) {
		static const char mark[] = ", banned ";
		int i = 0;
		while (i < 9 && b[k + i] == mark[i])
			i++;
		if (i == 9)
			cut = k;
	}
	if (hash < end)
		lf_widen(b + a, (cut >= 0 ? cut : z) - a, r->name, 64);
	if (cut >= 0)
		lf_widen(b + cut + 9, z - cut - 9, r->date, 12);
	if (!r->name[0])
		lf_widen(r->id[0], lstrlenA(r->id[0]), r->name, 64);
}
/* the file's bans into lf_rows, one row per player (lines that share an id are one player); returns how many players
 * are banned (more than LF_ROWS: the rest has no row), -1 = the file cannot be read just now */
static int lf_ban_rows(void)
{
	int big = 0, n = lf_ban_path[0] ? lf_ban_read(&big) : 0, more = 0;
	const char *b = lf_ban_buf;
	if (n < 0) {
		if (GetFileAttributesA(lf_ban_path) != INVALID_FILE_ATTRIBUTES)
			return -1;
		n = 0;
	}
	lf_nrows = 0;
	for (int e = n; e > 0;) { /* line by line from the end */
		int s = e, end, p, k = 0, j = -1;
		char id[24];
		if (b[s - 1] == '\n')
			s--;
		end = s;
		while (s > 0 && b[s - 1] != '\n')
			s--;
		e = s;
		for (p = s; j < 0 && lf_next_id(b, &p, end, id); k++)
			for (int r = 0; r < lf_nrows && j < 0; r++)
				for (int i = 0; i < lf_rows[r].nid && j < 0; i++)
					if (lf_same(id, lf_rows[r].id[i]))
						j = r;
		if (!k)
			continue; /* a comment, an empty line: no ban */
		if (j < 0 && lf_nrows == LF_ROWS) {
			more++;
			continue;
		}
		int fresh = j < 0;
		struct lf_banrow *r = &lf_rows[fresh ? lf_nrows++ : j];
		if (fresh)
			r->nid = 0;
		for (p = s; lf_next_id(b, &p, end, id);) {
			int i = 0;
			while (i < r->nid && !lf_same(id, r->id[i]))
				i++;
			if (i == r->nid && r->nid < 12)
				lf_strcpy(r->id[r->nid++], id, 24);
		}
		if (fresh)
			lf_row_name(r, b, p, end);
	}
	return lf_nrows + more;
}
/* unbans a player: every line that holds one of the ids goes, every other byte of the file stays; with the last ban the
 * file goes too (as setup/bans.c). In memory at once. 1 = done, 0 = Windows refused it just now (try again), -1 = the
 * file is too big to be edited here */
static int lf_unban(const struct lf_banrow *r)
{
	static char out[LF_BAN_FILE_MAX + 1];
	char tmp[MAX_PATH + 8], id[24], who[200];
	int big = 0, n = lf_ban_read(&big), len = 0, gone = 0, left = 0, blocked = 0;
	const char *b = lf_ban_buf;
	if (n < 0) {
		if (GetFileAttributesA(lf_ban_path) != INVALID_FILE_ATTRIBUTES)
			return 0;
		n = 0; /* no file: nobody is banned any more */
	}
	if (big)
		return -1;
	for (int i = 0; i < n;) {
		int s = i, end, p, hit = 0, ids = 0;
		while (i < n && b[i] != '\n')
			i++;
		end = i;
		if (i < n)
			i++;
		for (p = s; lf_next_id(b, &p, end, id); ids++)
			for (int k = 0; k < r->nid; k++)
				hit |= lf_same(id, r->id[k]);
		if (hit) {
			gone++;
			continue;
		}
		left += ids > 0;
		for (; s < i; s++)
			((volatile char *)out)[len++] = b[s]; /* volatile: no memcpy (no CRT) */
	}
	out[len] = 0;
	if (gone && !left) {
		if (!DeleteFileA(lf_ban_path) && GetLastError() != ERROR_FILE_NOT_FOUND)
			return 0;
	} else if (gone) { /* a new file moved over the old one: nobody ever reads half of it */
		DWORD w = 0;
		wsprintfA(tmp, "%s.new", lf_ban_path);
		HANDLE f = CreateFileA(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		if (f == INVALID_HANDLE_VALUE)
			return 0;
		BOOL ok = WriteFile(f, out, (DWORD)len, &w, NULL) && w == (DWORD)len;
		CloseHandle(f);
		if (!ok || !MoveFileExA(tmp, lf_ban_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
			DeleteFileA(tmp);
			return 0;
		}
	}
	/* the list in memory from what was written, and the file's time stamp forgotten: the next tick reads it again */
	lf_bans_parse(left ? out : "");
	lf_ban_time.dwLowDateTime = lf_ban_time.dwHighDateTime = 0;
	lf_ban_check = 0;
	lf_ban_gen++;
	for (int k = 0; k < 8; k++) /* a removal still waiting */
		if (lf_q[k].id[0] && !lf_q[k].done && lf_q[k].ban && !lf_banned(lf_q[k].id))
			lf_q[k].done = 1;
	for (int k = 0; k < r->nid; k++) {
		struct lf_out *o = lf_out_of(r->id[k]);
		if (o)
			blocked |= o->blocked, o->n = o->out = 0;
	}
	if (WideCharToMultiByte(CP_UTF8, 0, r->name, -1, who, sizeof who, NULL, NULL) <= 0)
		lf_strcpy(who, r->id[0], sizeof who);
	logline("LOBBY ban list: %s unbanned in the lobby (%d line%s, %d ban%s left)%s", who, gone, gone == 1 ? "" : "s", left, left == 1 ? "" : "s",
	        blocked ? "; removed too often from the room now open: free to join from the next room on" : "");
	return 1;
}

/* slot_scan: the slot's type byte turned 7 = the host chose Boot for that player (C_setup_set_slot_value writes it
 * at the click). Seen on every PC; lf_tick acts on it only as host. shift: Shift held at the scan, up to 100 ms after
 * the click: counted only when the click itself could not be watched (lf_menu_ok = 0); otherwise a capital letter typed
 * in the chat right after a plain Boot would ban. With the hook, Shift is read at the click (lf_cmd_hook). */
static void lf_on_boot(int i, const char *entity, const char *platform, const char *name, int shift)
{
	if (i < 0 || i > 7 || !lf_enabled)
		return;
	struct lf_boot *p = &lf_pend[i];
	lf_strcpy(p->id, entity, 24);
	lf_strcpy(p->steam, lf_is_steamid(platform) ? platform : "", 24);
	lf_strcpy(p->name, name && name[0] ? name : entity, 48);
	/* the mark is the click's tick with bit 0 set (never 0): its age from that tick with bit 0 cleared, else a scan in
	 * the same clock tick as an even-numbered click came out at -1 = 4294967295 ms and the ban was lost */
	p->ban = (shift && !lf_menu_ok) || (lf_ban_click[i] && GetTickCount() - (lf_ban_click[i] & ~1u) < LF_BAN_CLICK_MS);
	p->used = 1;
	lf_ban_click[i] = 0;
}
/* slot_scan: slot i was cleared or another player took it: a Ban or Shift mark never outlives its player */
static void lf_on_slot_gone(int i)
{
	if (i >= 0 && i < 8)
		lf_ban_click[i] = 0;
}

/* slot table events (from slot_scan) */
static void lf_on_spam(const char *entity, const char *name, int flips)
{
	char why[64];
	if (lf_spamkick <= 0 || flips < lf_spamkick)
		return;
	wsprintfA(why, "ready toggled %d times in %d s", flips, FLOOD_WINDOW_MS / 1000);
	lf_kick(entity, name, why, 0);
}

/* ---- core v28: "Ban (IRoN)" in each slot's dropdown, host only ([lobby] BanEntry=1)
 * The slot dropdowns are filled in code (C_init_setup_slot_tables 0x5BF490: SetupWin +0x20BC + 4 * slot, the game's
 * add-entry call 0x526FA0; multiplayer rows 0 player, 4 open, 5 closed, 7 Boot, 1-3). The game greys Boot unless this
 * PC is host and the slot holds another human (C_sync_lobby_settings_to_players 0x5B44B0, entry +0x38 value 4).
 * The lobby tick adds one row with a value the game never uses and copies Boot's grey state onto it. A choice goes
 * N_commit_selection 0x527BB0 -> SetupWin vtable +0x398 (slot 0xB3AEDC) = C_handle_setup_command 0x5C3DB0(control,
 * value), which for a slot (control < 8) calls C_setup_set_slot_value: that slot is swapped for lf_cmd_hook, which
 * turns IRoN's value into Boot (7) after noting the ban; IRoN's value never reaches the game, which would send it to
 * every PC as the slot type. */
#define LF_BAN_VALUE 0x40
#define LF_EX(va) (exe_base + ((DWORD)(va) - 0x400000u))
typedef int(THISCALL *lf_add_fn)(void *, void *, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
typedef int(THISCALL *lf_cmd_fn)(void *, int, int);
static lf_add_fn lf_add;
static lf_cmd_fn lf_cmd_orig;
static const DWORD *lf_colors;   /* the game's row colours (0x00EBEA04, three dwords) */
static void **lf_netsys_global;  /* the exe's netsys pointer (0x00E335C8) */
static unsigned char lf_gs[0x14]; /* the row's text as a game string */
static const WCHAR lf_ban_text[] = L"Ban (IRoN)";

static unsigned char *lf_entry(unsigned char *combo, int value)
{
	int n = 0;
	unsigned char **arr = 0;
	if (!safe_read(combo + 0x274, &n, 4) || !safe_read(combo + 0x280, &arr, 4) || !arr || n <= 0 || n > 64)
		return 0;
	for (int k = 0; k < n; k++) {
		unsigned char *e = 0;
		int v = -1;
		if (safe_read(arr + k, &e, 4) && e && safe_read(e + 0x18, &v, 4) && v == value)
			return e;
	}
	return 0;
}
static int lf_is_host(void)
{
	unsigned char *ns = 0;
	unsigned flags = 0;
	return lf_netsys_global && safe_read(lf_netsys_global, &ns, 4) && ns && safe_read(ns + NETSYS_FLAGS, &flags, 4) && (flags & 1);
}
static int ml_cmd(int control, int *value); /* maplist.c: the map list's rows in the Map Style combo */
/* SetupWin vtable +0x398 (thiscall: control, value; the game's returns 0, so the dropdown keeps its value). Also
 * installed for the map list alone ([lobby] BanEntry=0 or Fixes=0): Ban (IRoN) is then left out here. */
static int THISCALL lf_cmd_hook(void *self, int control, int value)
{
	if (ml_cmd(control, &value))
		return 0; /* the map list's header, or its row while not the host: never for the game */
	int slot = control >= 0 && control < 8 && lf_banentry && lf_enabled;
	if (slot && value == LF_BAN_VALUE) {
		if (!lf_is_host()) {
			logline("LOBBY Ban (IRoN) chosen for slot %d while not the host: ignored", control);
			return 0;
		}
		lf_ban_click[control] = GetTickCount() | 1;
		logline("LOBBY slot %d: the host chose Ban (IRoN): boot and ban", control);
		value = 7;
	} else if (slot && value == 7 && LF_SHIFT_HELD())
		lf_ban_click[control] = GetTickCount() | 1; /* Boot with Shift, read at the click itself */
	/* the slot already reads 7 (booted a moment ago, his game not gone yet): no new change for slot_scan to see, so
	 * the ban asked for now is handed over here */
	struct slot_seen *s = slot ? &slots[control] : 0;
	int already = s && slots_valid && (s->a[0] || s->b[0]) && s->v[4] == 7;
	int r = lf_cmd_orig(self, control, value);
	if (already && value == 7 && lf_ban_click[control])
		lf_on_boot(control, s->a, s->b, slot_who(s->a, s->b), 0);
	return r;
}
/* every lobby tick: the row in each slot dropdown, greyed where Boot is */
static void lf_menu_tick(void *self)
{
	unsigned flags = 0;
	unsigned char *setup = 0, mode = 0;
	if (!lf_menu_ok || !lf_banentry || !lf_enabled)
		return;
	if (!safe_read((char *)self + NETSYS_FLAGS, &flags, 4) || !(flags & 1) || (flags & 0x40))
		return;
	if (!safe_read(exe_base + RVA_SETUPWIN_PTR, &setup, 4) || !setup || !safe_read(setup + 0x1f24, &mode, 1) || (mode & 2))
		return;
	for (int i = 0; i < 8; i++) {
		unsigned char *combo = 0;
		if (!safe_read(setup + 0x20bc + 4 * i, &combo, 4) || !combo)
			continue;
		unsigned char *boot = lf_entry(combo, 7), *ours = lf_entry(combo, LF_BAN_VALUE);
		if (!boot)
			continue;
		if (!ours) {
			unsigned short n = (unsigned short)lstrlenW(lf_ban_text);
			unsigned char sflag = 0;
			safe_read(LF_EX(0x00cc2311), &sflag, 1);
			*(const WCHAR **)lf_gs = lf_ban_text;
			*(unsigned short *)(lf_gs + 4) = n, *(unsigned short *)(lf_gs + 6) = 0, *(unsigned short *)(lf_gs + 8) = n;
			lf_gs[10] = 1, lf_gs[11] = sflag;
			*(DWORD *)(lf_gs + 12) = 0, *(DWORD *)(lf_gs + 16) = 0;
			RQ_GAME(lf_add(combo, lf_gs, LF_BAN_VALUE, lf_colors[0], lf_colors[1], lf_colors[2], lf_colors[0], lf_colors[1], lf_colors[2], 0, 0));
			if (!(ours = lf_entry(combo, LF_BAN_VALUE)))
				continue;
		}
		DWORD fb = *(DWORD *)(boot + 0x38), fo = *(DWORD *)(ours + 0x38), want = (fo & ~4u) | (fb & 4u);
		if (want != fo)
			*(DWORD *)(ours + 0x38) = want;
	}
}
/* SEH prologue: push ebp / mov ebp,esp / push -1 / push <handler> / mov eax,fs:[0] (the handler relocated) */
static int lf_seh_at(DWORD va, DWORD handler)
{
	unsigned char *p = LF_EX(va);
	return bytes_are(p, "558bec6aff68") && *(unsigned char **)(p + 6) == LF_EX(handler) && p[10] == 0x64 && p[11] == 0xa1;
}
/* the other order: push ebp / mov ebp,esp / mov eax,fs:[0] / push -1 / push <handler> / push eax / mov fs:[0],esp */
static int lf_seh2_at(DWORD va, DWORD handler)
{
	unsigned char *p = LF_EX(va);
	return bytes_are(p, "558bec64a1000000006aff68") && *(unsigned char **)(p + 12) == LF_EX(handler) && bytes_are(p + 16, "5064892500000000");
}
/* at start-up (exe build checked): 1 = the row is offered and its click caught */
static int lf_menu_install(void)
{
	unsigned char *cmd = LF_EX(0x005c3db0), *lea = LF_EX(0x005bf4dd), *ish = LF_EX(0x005c3e19);
	unsigned char **slot = (unsigned char **)LF_EX(0x00b3aedc);
	if (!lf_seh_at(0x00526fa0, 0x00a7d928) || !lf_seh_at(0x005c3db0, 0x00a86cf0) || !lf_seh_at(0x005bf490, 0x00a86a53) ||
	    !bytes_are(lea, "8d87bc200000") || !bytes_are(ish, "8b0d") || *(unsigned char **)(ish + 2) != LF_EX(0x00e335c8) || *slot != cmd)
		return 0;
	lf_add = (lf_add_fn)LF_EX(0x00526fa0);
	lf_cmd_orig = (lf_cmd_fn)cmd;
	lf_colors = (const DWORD *)LF_EX(0x00ebea04);
	lf_netsys_global = (void **)LF_EX(0x00e335c8);
	void *hook = (void *)lf_cmd_hook;
	return write_code((unsigned char *)slot, (const unsigned char *)&hook, 4);
}

/* "Teams of 2 / 3 / 4": the game's check at Start (0x005BAC20) asks for at least 3 / 5 / 7 players, or, while the byte +0x1F28 of the
 * setup window is not zero, for exactly 4 / 6 / 8 ("not enough players", also with eight in "Teams of 2"). Nothing in the game ever
 * sets that byte, not even the window's constructor (0x005C85E0): it is what the memory held before, so the same room starts or does
 * not, by luck (2026-12-23, proven in copies of the plain game: tools/rooms/teamflag.py). Cleared here: the host's own check only. */
#define LF_TEAMRULE_AT 0x1f28
static void lf_team_rule(void)
{
	unsigned char *setup = 0, b = 0;
	if (!safe_read(exe_base + RVA_SETUPWIN_PTR, &setup, 4) || !setup || !safe_read(setup + LF_TEAMRULE_AT, &b, 1) || !b)
		return;
	setup[LF_TEAMRULE_AT] = 0;
	logline("LOBBY teams: a leftover in the game's setup window cleared (%02x): it would have made \"Teams of 2\" and the like refuse to start", b);
}

/* every lobby tick (main thread) */
static void lf_tick(void *self, DWORD now)
{
	const char *reason = "";
	unsigned nsflags = 0;
	if (!lf_enabled)
		return;
	lf_team_rule();
	lf_menu_tick(self);
	lf_bans_load(now);
	for (int k = 0; k < lf_nouts; k++)
		if (lf_outs[k].out && now - lf_outs[k].at >= LF_STUCK_MS)
			lf_outs[k].out = 0; /* removed and still here: once more */
	int host = safe_read((char *)self + NETSYS_FLAGS, &nsflags, 4) && (nsflags & 1);
	int may = lf_may_act(self, &reason);
	/* boots chosen since the last tick, as host: a ban is written at once, also while nothing may be removed right
	 * now (the start countdown: the host can still boot then); only a removal waits */
	for (int i = 0; i < 8; i++) {
		struct lf_boot *p = &lf_pend[i];
		if (!p->used)
			continue;
		p->used = 0;
		if (!host) /* a boot on another PC's screen */
			continue;
		if (!lf_is_entity(p->id) || !lstrcmpiA(p->id, pf_user)) {
			logline("LOBBY boot of %s (slot %d) not handled: no usable PlayFab id", p->name, i);
			continue;
		}
		if (p->ban && !lf_banned(p->id))
			lf_ban_add(p->id, p->steam, p->name);
		struct lf_boot *b = lf_booted_find(p->id, p->steam);
		if (!b && lf_nbooted < 16)
			b = &lf_booted[lf_nbooted++];
		if (b) {
			*b = *p;
			b->at = now;
		}
		int held = lf_banned(p->id) || lf_banned(p->steam);
		logline("LOBBY %s booted from slot %d%s%s%s", p->name, i,
		        held ? ": banned (ronfix-bans.txt), kept out until unbanned" : p->ban ? ": the ban could NOT be enforced" : ": free to join again",
		        held && !may ? "; the removal waits: " : "", held && !may ? reason : "");
	}
	if (!may) {
		for (int k = 0; k < 8; k++)
			if (lf_q[k].id[0] && !lf_q[k].done) {
				logline("LOBBY not removing %s (%s): %s", lf_q[k].name, lf_q[k].why, reason);
				lf_q[k].done = 1;
			}
		return;
	}
	/* a player whose slot cleared while he stayed connected 1.5 s (the ghost): removed now, free to join again
	 * unless banned */
	for (int g = 0; lf_bootkick && g < 8; g++) {
		struct ghost_watch *w = &ghosts[g];
		if (!w->peer || w->kick_queued || now - w->since < LF_BOOT_GRACE_MS)
			continue;
		char id[40], steam[40];
		unsigned flags = 0;
		w->kick_queued = 1;
		if (!safe_read(w->peer + PEER_FLAGS, &flags, 4) || (flags & 4))
			continue;
		read_wstring(w->peer + PEER_ID, id, sizeof id);
		read_wstring(w->peer + 0x5c, steam, sizeof steam);
		int banned = lf_banned(id) || lf_banned(steam);
		lf_kick(id, w->name, banned ? "booted, on the ban list" : "booted by the host", banned);
	}
	/* recent boots: forgotten once the booted player's game has left the network list; one still connected 1.5 s
	 * after the boot (a ghost whose slot did not clear) is removed, free to join again unless banned */
	for (int j = 0; j < lf_nbooted;) {
		struct lf_boot *b = &lf_booted[j];
		int k = 0;
		char steam[40];
		for (; k < 8; k++) {
			steam[0] = 0;
			if (seen[k].ptr)
				read_wstring(seen[k].ptr + 0x5c, steam, sizeof steam);
			if (seen[k].ptr && ((b->id[0] && !lstrcmpiA(seen[k].id, b->id)) || (b->steam[0] && !lstrcmpiA(steam, b->steam))))
				break;
		}
		if (k < 8 && now - b->at < LF_BOOT_GRACE_MS) {
			j++;
			continue;
		}
		if (k < 8) {
			int banned = lf_banned(seen[k].id) || lf_banned(steam);
			if (lf_bootkick || banned)
				lf_kick(seen[k].id, seen[k].name, banned ? "booted, on the ban list" : "booted, still connected", banned);
		}
		*b = lf_booted[--lf_nbooted]; /* done with this boot */
	}
	/* banned players in the network list (not while a boot of theirs is still in its first 1.5 s: a removal then would
	 * reach him before the game's own boot) */
	for (int k = 0; lf_nbans && k < 8; k++) {
		char steam[40];
		unsigned flags = 0;
		if (!seen[k].ptr || !safe_read(seen[k].ptr + PEER_FLAGS, &flags, 4) || (flags & 4))
			continue;
		read_wstring(seen[k].ptr + 0x5c, steam, sizeof steam);
		if (lf_booted_find(seen[k].id, steam))
			continue;
		if (!lf_banned(seen[k].id) && !lf_banned(steam))
			continue;
		lf_kick(seen[k].id, seen[k].name, "on the ban list", 1);
		/* his game was quicker than the removal: he stands in the room, in a place, on the game's own network, although PlayFab
		 * has let him go (seen between copies, 2026-12-24). The game's own Boot gets him out of that too */
		struct lf_out *o = lf_out_of(seen[k].id);
		if (o && o->out && now - o->at >= LF_BOOT_GRACE_MS && ir_boot(seen[k].id))
			logline("LOBBY %s (on the ban list) still has a place in the room: booted", seen[k].name);
	}
	/* one removal per LF_GAP_MS */
	if (now - lf_last_kick < LF_GAP_MS)
		return;
	for (int k = 0; k < 8; k++) {
		struct lf_kick *q = &lf_q[k];
		if (!q->id[0] || q->done)
			continue;
		static char kid[24];
		struct {
			const char *id, *type;
		} key = { kid, "title_player_account" };
		lf_strcpy(kid, q->id, 24);
		struct lf_out *o = q->ban ? lf_out_new(q->id) : 0;
		int block = o && o->n >= LF_FREE_KICKS;
		long hr = -1;
		if (pf_remove_orig)
			RQ_GAME(hr = pf_remove_orig(lf_game_lobby, &key, block, NULL));
		if (!o)
			logline("LOBBY KICK %s (%s): removed from the PlayFab lobby, free to join again -> %08lx", q->name, q->why, hr);
		else
			logline("LOBBY KICK %s (%s): removed from the PlayFab lobby (removal %d in this room), %s -> %08lx", q->name, q->why, o->n + 1,
			        block ? "rejoin blocked: unbanned or not, only a new room lets this player in again" : "removed again at every return until unbanned", hr);
		q->done = 1;
		lf_last_kick = now;
		if (o) {
			o->at = now, o->out = 1; /* a refused call waits as long before the next one */
			if (hr >= 0)
				o->n++, o->blocked = block;
		}
		break;
	}
}
