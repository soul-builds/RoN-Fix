/*
 * gfxfetch.c: the enhanced graphics for a player who chose them and has no files for them yet. Included by gfxfix.c.
 *
 * Options > Graphics offers "enhanced" also without ronfix\land.irl. Chosen, it is a wish ([display] Graphics=3 in ronfix.ini, the picture stays
 * as it is): the updater fetches the files (artpack.c, on a thread of its own, never while a match runs), the dropdown says how far it is, and
 * outside a match the graphics then come on by themselves. Another choice ends it; what was fetched so far stays for the next time.
 * The new buildings are a choice of their own ([display] Buildings=1): their file is fetched only for who took it.
 * "New look (beta)" in the main menu (newlook.c) wants everything at once: nl_want, then also the figures, the menus and the battle screen.
 * With the graphics on, the updater is asked once after the start whether there are newer files ([update] Enabled=1); they count from the next start.
 */
#define GA_AFTER_MS 20000        /* after the start, so that it does not meet the check for updates */
#define GA_AGAIN_MS (10 * 60 * 1000)
#define GA_LAND_MB 72            /* what the dropdown says: the packs of tools/gfx/land/pack-art.py */
#define GA_BUILD_MB 45
#define GA_UNIT_MB 110
#define GA_MATCH_MS 3000         /* the match's counter stands that long: no match, or a pause */
#define GA_KINDS 5               /* land, build, units, menus, battle (artpack.c, art_name) */
struct ga_art { DWORD size; int want[GA_KINDS]; volatile LONG pause, stop, done, all, got; }; /* artpack.c, struct ronfix_art */
static int nl_want;              /* the whole new look is wanted and on its way (newlook.c) */
static int nl_lack(int kind);    /* the version of that kind's file when it is wanted and not here, else 0 */
static void nl_ended(int result);
static void nl_frames(unsigned f);
typedef int(__cdecl *ga_fn)(const WCHAR *gamedir, struct ga_art *t);
static struct {
	struct ga_art t;
	int wish, asked, result, over; /* over: a result waits to be looked at */
	int card;                      /* ga_card */
	int need;                      /* the new buildings are chosen, the landscape is on, and only their file is missing */
	volatile LONG busy;
	DWORD next, seen, frame_at;
	unsigned frame;
	WCHAR dir[MAX_PATH], label[2][60];
} ga;

static void ga_path(char *o, const char *file) /* beside ronfix.ini; land_file is <game>\ronfix\land.irl */
{
	int n = lstrlenA(land_file) - (int)sizeof "ronfix\\land.irl" + 1;
	lstrcpynA(o, land_file, n + 1), lstrcatA(o, file);
}
/* a file that could not take its place while the game read the old one does it now, before anything is open */
static void ga_take(void)
{
	char p[MAX_PATH + 8];
	for (int k = 0; k < 3; k++) {
		const char *to = k == 2 ? unit_file : k ? build_file : land_file;
		if (!to[0])
			continue;
		lstrcpynA(p, to, MAX_PATH), lstrcatA(p, ".new");
		if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES)
			logline("GFX new files for the enhanced graphics (%s): %s", k == 2 ? "units.iru" : k ? "build.irb" : "land.irl",
			        MoveFileExA(p, to, MOVEFILE_REPLACE_EXISTING) ? "in place" : "could not be put in place");
	}
}
/* 1: the graphics card can draw the landscape, -1: it is too old (below Direct3D 11.0), 0: the game has no device yet */
static int ga_card(void)
{
	unsigned char *sys = NULL;
	ID3D11Device *dev = NULL;
	if (!ga.card && gfx_d3d && safe_read(GFX_D3(GFX_SYS), &sys, 4) && sys && safe_read(sys + 0x478, &dev, 4) && dev) /* asked once: the game keeps to one card */
		ga.card = ID3D11Device_GetFeatureLevel(dev) >= D3D_FEATURE_LEVEL_11_0 ? 1 : -1;
	return ga.card;
}
static int ga_possible(void) /* not here, but it could be fetched */
{
	char p[MAX_PATH + 24];
	if (!land_file[0] || !gfx_available() || land_hooks < 0 || ga_card() < 0)
		return 0;
	ga_path(p, "ronfix-update.dll");
	return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}
/* what the dropdown says: how far the files are; with them, what this PC gets of it (land_easier takes something away when it is too slow) */
static int ga_missing(void) /* the new buildings' file is not here */
{
	return build_file[0] && GetFileAttributesA(build_file) == INVALID_FILE_ATTRIBUTES;
}
/* b = 0: the line "enhanced", 1: "enhanced + buildings, units". Only the chosen one says how it goes; the other says what it would cost */
static const WCHAR *ga_label(int b)
{
	WCHAR t[24] = L"";
	int mine = (build_want || unit_want) == b;
	int more = b ? (PART_BUILD && ga_missing() ? GA_BUILD_MB : 0) + (PART_UNITS && !unit_there() ? GA_UNIT_MB : 0) : 0;
	if (!land_there() ? !(ga.wish && mine) : more && !(ga.need && mine))
		wsprintfW(t, L" (%d MB)", (land_there() ? 0 : GA_LAND_MB) + more);
	else if (!land_there() || (b && ga.need)) {
		if (ga.t.pause && ga.busy)
			lstrcpyW(t, L" (waits)");
		else
			wsprintfW(t, L" %d %%", ga.t.all > 0 ? MulDiv(ga.t.done, 100, ga.t.all) : 0);
	} else if (gfx_level == GFX_LAND && mine)
		lstrcpyW(t, L.failed ? L" (not possible)" : land_easy == LAND_OFF ? L" (too slow)" : land_easy ? L" (reduced)" : L"");
	/* the dropdown is 220 wide: the longer line leaves out the word "Graphics" */
	wsprintfW(ga.label[b], !b ? L"Graphics: enhanced%s" : !PART_BUILD ? L"Enhanced + units%s" : PART_UNITS ? t[0] ? L"+ buildings, units%s" : L"Enhanced + buildings, units%s" : L"Enhanced + buildings%s", t);
	return ga.label[b];
}
static DWORD WINAPI ga_thread(void *unused)
{
	WCHAR p[MAX_PATH + 40];
	DWORD mode = 0;
	(void)unused;
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
	wsprintfW(p, L"%sronfix-update.dll", ga.dir);
	SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &mode); /* as in versionmenu.c */
	HMODULE m = LoadLibraryExW(p, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	SetThreadErrorMode(mode, NULL);
	ga_fn fetch = m ? (ga_fn)(void *)GetProcAddress(m, "ronfix_art") : 0;
	ga.result = fetch ? fetch(ga.dir, &ga.t) : -1;
	ga.over = 1;
	InterlockedExchange(&ga.busy, 0);
	return 0;
}
static void ga_start(void)
{
	char d[MAX_PATH + 8];
	ga_path(d, "");
	if (InterlockedCompareExchange(&ga.busy, 1, 0))
		return;
	MultiByteToWideChar(CP_ACP, 0, d, -1, ga.dir, MAX_PATH);
	int gfx = ga_possible();
	ga.t.size = sizeof ga.t;
	ga.t.want[0] = gfx && (nl_want || ga.wish || gfx_level == GFX_LAND) ? (int)LAND_VERSION : 0;
	ga.t.want[1] = gfx && PART_BUILD && (nl_want || (build_want && ga.t.want[0])) ? (int)BUILD_VERSION : 0;
	ga.t.want[2] = gfx && PART_UNITS && (nl_want || (unit_want && ga.t.want[0] && !unit_loose())) ? (int)UNIT_VERSION : 0;
	ga.t.want[3] = nl_lack(3), ga.t.want[4] = nl_lack(4); /* these two never change while the game may read them: a new set has a new version */
	ga.t.stop = ga.t.done = ga.t.all = ga.t.got = 0, ga.asked = 1, ga.over = 0;
	HANDLE t = CreateThread(NULL, 0, ga_thread, NULL, 0, NULL);
	if (t)
		CloseHandle(t);
	else
		InterlockedExchange(&ga.busy, 0);
}
static void ga_wish(void)
{
	if (!ga.wish)
		logline("GFX the enhanced graphics are wanted, their files are not here: IRoN fetches them");
	ga.wish = 1, ga.next = 0, ga.t.stop = 0;
}
static void ga_drop(void)
{
	if (ga.wish)
		logline("GFX the enhanced graphics are not wanted any more: the download stops");
	ga.wish = 0, ga.t.stop = 1;
}
/* the new buildings (units = 0) or figures (1), on or off; at once, kept in ronfix.ini */
static void gfx_part(int units, int on)
{
	int *want = units ? &unit_want : &build_want;
	if (on == (*want != 0))
		return;
	*want = on;
	if (gfx_ini[0])
		WritePrivateProfileStringA("display", units ? "Units" : "Buildings", on ? "1" : "0", gfx_ini);
	logline("GFX Options: the new %s %s", units ? "figures" : "buildings", on ? "on" : "off: all as the game has them");
	if (units && gfx_level == GFX_LAND)
		unit_config(land_file);
}
/* after every choice and at the start: is the buildings' file to be fetched, or here and to be opened? */
static void ga_look(void)
{
	int was = ga.need;
	ga.need = gfx_level == GFX_LAND && ((build_want && ga_missing()) || (unit_want && !unit_there()));
	if (ga.need && !was)
		ga.next = 0, ga.asked = 0;
	else if (was && !ga.need && !ga.wish && ga.busy)
		ga.t.stop = 1;
	if (build_want && gfx_level == GFX_LAND && !ga_missing() && BU.hooked && BU.tried < 1)
		BU.tried = 0, build_open();
}
/* what a thread that ended brought. In a match nothing changes: the graphics come on once it is over */
static void ga_ended(DWORD now)
{
	ga.over = 0;
	ga.next = now + GA_AGAIN_MS;
	if (ga.result == 0 || ga.result == 8 || ga.result == 2 || ga.result == 5 || ga.result == 6 || ga.result < 0)
		ga.asked = 2; /* asking again in this run of the game would bring the same */
	if ((build_want && !ga.t.want[1]) || (nl_want && !ga.t.want[3] && nl_lack(3)))
		ga.asked = 0; /* the new buildings, or the whole new look, were chosen meanwhile */
	if (ga.t.got & 4 && unit_want && gfx_level == GFX_LAND)
		unit_config(land_file); /* the figures' file has come */
	if (ga.need)
		ga_look();
	nl_ended(ga.result);
	if (ga.wish) {
		land_there_k = 0;
		if (land_there()) {
			ga.wish = 0;
			logline("GFX the enhanced graphics' files are in");
			gfx_set_level(GFX_LAND);
			return;
		}
	}
	if (ga.result && ga.result != 7)
		logline("GFX the enhanced graphics' files: no luck (result %d, see ronfix-update.log)%s", ga.result, ga.asked == 2 ? "" : ", again in ten minutes");
}
/* between two frames, on the game's main thread */
static void ga_tick(DWORD now)
{
	unsigned f = 0;
	if (now - ga.seen < 250)
		return;
	if (!ga.seen)
		ga.next = now + GA_AFTER_MS;
	ga.seen = now;
	if (ga.wish && ga_card() < 0) {
		char v[2] = {(char)('0' + gfx_level), 0};
		logline("GFX the enhanced graphics need a graphics card with Direct3D 11.0: this one stays with %s", gfx_names[gfx_level]);
		ga_drop();
		if (gfx_ini[0])
			WritePrivateProfileStringA("display", "Graphics", v, gfx_ini);
	}
	if (exe_ok && exe_base && safe_read(exe_base + (0xE863E8u - 0x400000u), &f, 4) && f != ga.frame) /* the match's frame counter (netproxy.c, TC_FRAME_COUNTER) */
		ga.frame = f, ga.frame_at = now ? now : 1, nl_frames(f);
	int match = ga.frame_at && now - ga.frame_at < GA_MATCH_MS;
	ga.t.pause = match;
	if (match || ga.busy)
		return;
	if (ga.over)
		ga_ended(now);
	else if ((int)(now - ga.next) >= 0 && ga.asked < 2 && (nl_want || nl_lack(3) || nl_lack(4) || ga_possible()) &&
	         (nl_want || nl_lack(3) || nl_lack(4) || ga.wish || ga.need || (gfx_level == GFX_LAND && !ga.asked && gfx_ini[0] && GetPrivateProfileIntA("update", "Enabled", 1, gfx_ini))))
		ga_start();
}
