/* Unit tests for roomvalues.c: what a room of the online list says about itself is only used as a row of the game's tables when the table has that row.
 * Included by thunk_test.c. A stand-in image holds the two tables of functions, the code the hook looks at and the tables of names. In the game:
 * a room with an unknown map in the list (tests/catalogue-2.6.toml, unknown-map-room). */

static unsigned char *rvt_exe;
static int rvt_says;
static const char *rvt_asked;
static unsigned char *rvt_at(unsigned va) { return rvt_exe + (va - 0x400000u); }
static int THISCALL rvt_get(const void *lobby, const char *key) { (void)lobby, rvt_asked = key; return rvt_says; }

static void rvt_image(void)
{
	*(void **)rvt_at(0xb63948) = *(void **)rvt_at(0xb63ac4) = rvt_at(0xa471c0);
	jf_put(rvt_at(0xa471c0), "558bec83e4f881ec14020000a1");
	jf_put(rvt_at(0x96db62), "8b07ff504885c078156bc0588d4de8518bce0305"), *(void **)rvt_at(0x96db76) = rvt_at(0xe7fc18);
	jf_put(rvt_at(0x6abfab), "ffd26bc0588d4dd80305"), *(void **)rvt_at(0x6abfb5) = rvt_at(0xe7fc18);
	/* rows, as in the game's rules.xml */
	*(int *)rvt_at(0xe7fc0c) = 23, *(int *)rvt_at(0xe7fc9c) = 7, *(int *)rvt_at(0xe7fb1c) = 15;
	*(int *)rvt_at(0xe7fb64) = 12, *(int *)rvt_at(0xe8027c) = 5, *(int *)rvt_at(0xe800d4) = 5;
}

static void test_roomvalues(void)
{
	unsigned char *save = exe_base;
	rvt_exe = VirtualAlloc(NULL, 0xB00000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	check(rvt_exe != 0, "room list: test image allocated");
	if (!rvt_exe)
		return;
	exe_base = rvt_exe;

	/* where it goes in */
	static const unsigned flip[] = { 0xb63948, 0xb63ac4, 0xa471c6, 0x96db6b, 0x96db76, 0x6abfad, 0x6abfb5 };
	int refused = 1;
	for (unsigned i = 0; i < sizeof flip / sizeof *flip; i++) {
		rvt_image();
		*rvt_at(flip[i]) ^= 1;
		void *a = *(void **)rvt_at(0xb63948), *b = *(void **)rvt_at(0xb63ac4);
		refused &= rv_install() == 0 && *(void **)rvt_at(0xb63948) == a && *(void **)rvt_at(0xb63ac4) == b;
	}
	check(refused, "room list: other code or another table of functions at any place: nothing written");
	check(rv_row("map_style", 57, 0) == 57, "room list: without its tables it changes nothing");
	rvt_image();
	check(rv_install() == 1 && *(void **)rvt_at(0xb63948) == (void *)rv_get && *(void **)rvt_at(0xb63ac4) == (void *)rv_get && rv_get_orig == (rv_get_fn)rvt_at(0xa471c0),
	      "room list: both kinds of room ask ours first");
	rv_get_orig = rvt_get;
	rv_get_fn ask = *(rv_get_fn *)rvt_at(0xb63948);

	/* every number a table has goes through as it is */
	static const struct { const char *key; int rows; } t[] = { { "map_style", 23 }, { "map_size", 7 }, { "teamstyle", 15 }, { "gamerules", 12 }, { "gamespeed", 5 }, { "cannontime", 5 } };
	int same = 1, none = 1, invite = 1, invited = 1;
	cap_clear();
	for (unsigned i = 0; i < sizeof t / sizeof *t; i++)
		for (int v = -1; v < t[i].rows; v++) {
			rvt_says = v, rvt_asked = 0;
			same &= ask(0, t[i].key) == v && rvt_asked == t[i].key;
			invite &= v < 0 || rv_row(t[i].key, v, 1) == v;
		}
	check(same && invite && !count_of("ROOM LIST"), "room list: a number the game knows, or none said, stays as it is, and nothing is logged");

	/* the fault: a map style behind the end of the table */
	static const int far_off[] = { 0, 1, 34, 1000, 0x02e8ba2f, 0x7fffffff }; /* added to the rows; the fifth times 58 bytes goes over 32 bits */
	for (unsigned i = 0; i < sizeof t / sizeof *t; i++)
		for (unsigned k = 0; k < sizeof far_off / sizeof *far_off; k++) {
			rvt_says = far_off[k] == 0x7fffffff ? far_off[k] : t[i].rows + far_off[k];
			none &= ask(0, t[i].key) == -1;
			int in = rv_row(t[i].key, rvt_says, 1);
			invited &= i == 1 ? in == rvt_says : in == 0;
		}
	rvt_says = -7, none &= ask(0, "map_style") == -1;
	check(none, "room list: a number behind the table's end counts as not said, for every table");
	check(invited && rv_row("map_style", -1, 1) == 0 && rv_row("map_size", -1, 1) == -1, "room list: an invitation gets the first row, where the game would not look for -1");
	check(count_of("ROOM LIST: a room says") == 5 && count_of("map_style 23, this game knows 0 to 22") == 1, "room list: the log says which number, five times at most");

	/* what is no row of a table */
	static const char *const other[] = { "lobby_flags", "is_ranked", "xplay_lobby", "map_styles", "map", "" };
	int free_ones = 1;
	for (unsigned i = 0; i < sizeof other / sizeof *other; i++)
		rvt_says = 1000 + i, free_ones &= ask(0, other[i]) == 1000 + (int)i && rv_row(other[i], 77777, 1) == 77777;
	check(free_ones, "room list: every other number of a room goes through");

	/* a table with more maps (a mod of the player's own) counts as it is */
	*(int *)rvt_at(0xe7fc0c) = 40, rvt_says = 39;
	int more = ask(0, "map_style");
	rvt_says = 40;
	check(more == 39 && ask(0, "map_style") == -1, "room list: the game's table itself says how many maps there are");

	for (int i = 0; i < (int)(sizeof rv_tables / sizeof *rv_tables); i++)
		rv_tables[i].table = 0;
	rv_get_orig = 0, rv_logged = 0, exe_base = save;
	VirtualFree(rvt_exe, 0, MEM_RELEASE);
}
