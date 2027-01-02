/* ------------------------------------------------------------------ a room whose map this game does not know (core v36)
 * Included by netproxy.c after loginfix.c.
 *
 * A room says its team style, map style, map size, rules, cannon time and speed as numbers. Every PC that has the list of online rooms open takes such
 * a number as the row of its own table of names (class Categories, from rules.xml: how many rows at +4, the rows at +10, 58 bytes each) and looks only
 * whether it is negative, never whether the table is that long:
 *   drawing a row       GameSpyGroup::on_listbox_entry_redraw 0x96D4B0
 *   sorting the list    GameSpyGroup::on_listbox_custom_sort  0x96C470
 *   the filter          GameSpyGroup::is_filtered             0x969830
 *   an invitation       WndSteamInvite::on_redraw             0x6ABA20
 * So one room with a map style of 23 or more (a host whose rules.xml has more maps, or a made-up room) makes everybody who looks at the list read a
 * text from behind the table: a crash, in the game without IRoN as well. Found in the code after a made-up room had stopped a test copy (IRON-36).
 *
 * All four ask Lobby::GetKeyValueInt (0xA471C0, slot 18 of the tables of functions of Lobby and SteamLobby). Its answer is now -1, "not said", for a number
 * that the table does not have. The game knows that answer: the row stays empty there, and sorting and filter read the byte in front of the table, which is
 * always there. Only the invitation does not look for -1 either, so there it is row 0 ("Random" for the map); the map size has names for every number.
 * The room stays in the list. Nothing else changes: numbers that the table has go through as they are. [lobby] RoomValues=1; 0 = the game's own way. */

#define RV_GET 0x00a471c0
#define RV_SLOT 0x00b63948       /* const Lobby::`vftable' + 48 */
#define RV_SLOT_STEAM 0x00b63ac4 /* const SteamLobby::`vftable' + 48 */
#define RV_INVITE 0x006aba20     /* WndSteamInvite::on_redraw ... */
#define RV_INVITE_LAST 0x006ac0f7 /* ... behind its last question */

typedef int(THISCALL *rv_get_fn)(const void *lobby, const char *key);
static rv_get_fn rv_get_orig;
static struct { const char *key; unsigned va; const unsigned char *table; } rv_tables[] = {
	{ "map_style", 0x00e7fc08, 0 }, { "map_size", 0x00e7fc98, 0 }, { "teamstyle", 0x00e7fb18, 0 },
	{ "gamerules", 0x00e7fb60, 0 }, { "gamespeed", 0x00e80278, 0 }, { "cannontime", 0x00e800d0, 0 },
};
static int rv_logged, rv_told[5][2]; /* what the log has said: the list is drawn again and again */

static int rv_same(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}
/* the number the game may use as a row for what a room says; invite: the invitation asks */
static int rv_row(const char *key, int v, int invite)
{
	for (int i = 0; i < (int)(sizeof rv_tables / sizeof *rv_tables); i++) {
		if (!rv_tables[i].table || !rv_same(key, rv_tables[i].key))
			continue;
		int rows = *(const int *)(rv_tables[i].table + 4);
		if (v >= 0 && v < rows)
			return v;
		int told = v == -1 || rv_logged == 5;
		for (int k = 0; k < rv_logged; k++)
			told |= rv_told[k][0] == i && rv_told[k][1] == v;
		if (!told) {
			rv_told[rv_logged][0] = i, rv_told[rv_logged++][1] = v;
			logline("ROOM LIST: a room says %s %d, this game knows 0 to %d: shown without it (the game alone would crash or show nonsense)", rv_tables[i].key, v, rows - 1);
		}
		return !invite ? -1 : i == 1 ? v : 0;
	}
	return v;
}
static int THISCALL rv_get(const void *lobby, const char *key)
{
	const unsigned char *from = (const unsigned char *)__builtin_return_address(0);
	return rv_row(key, rv_get_orig(lobby, key), from >= LF_EX(RV_INVITE) && from < LF_EX(RV_INVITE_LAST));
}
/* 1 = in place, 0 = other code there (nothing written), -1 = could not write */
static int rv_install(void)
{
	unsigned char **slot = (unsigned char **)LF_EX(RV_SLOT), **steam = (unsigned char **)LF_EX(RV_SLOT_STEAM);
	/* how the four use the answer: "imul eax, eax, 58; push or lea; add eax, [the table's rows]" */
	if (*slot != LF_EX(RV_GET) || *steam != LF_EX(RV_GET) || !bytes_are(LF_EX(RV_GET), "558bec83e4f881ec14020000a1") ||
	    !bytes_are(LF_EX(0x0096db62), "8b07ff504885c078156bc0588d4de8518bce0305") || *(unsigned char **)LF_EX(0x0096db76) != LF_EX(0x00e7fc18) ||
	    !bytes_are(LF_EX(0x006abfab), "ffd26bc0588d4dd80305") || *(unsigned char **)LF_EX(0x006abfb5) != LF_EX(0x00e7fc18))
		return 0;
	for (int i = 0; i < (int)(sizeof rv_tables / sizeof *rv_tables); i++)
		rv_tables[i].table = LF_EX(rv_tables[i].va);
	rv_get_orig = (rv_get_fn)LF_EX(RV_GET);
	void *hook = (void *)rv_get;
	return write_code((unsigned char *)slot, (const unsigned char *)&hook, 4) && write_code((unsigned char *)steam, (const unsigned char *)&hook, 4) ? 1 : -1;
}
/* at start-up (exe build checked) */
static void rv_init(const char *inipath)
{
	if ((int)GetPrivateProfileIntA("lobby", "RoomValues", 1, inipath) != 1) {
		logline("ROOM LIST: rooms with an unknown map as in the game ([lobby] RoomValues=0)");
		return;
	}
	int r = rv_install();
	logline(r > 0 ? "ROOM LIST: a room with a map this game does not know no longer crashes it ([lobby] RoomValues=1)"
	              : "ROOM LIST: rooms with an unknown map as in the game: its code is not as expected (%d)", r);
}
