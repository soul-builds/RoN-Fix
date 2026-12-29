/* ------------------------------------------------------------------ "Report a problem" in the game's menus (core v36)
 * Included at the end of netproxy.c, after versionmenu.c, whose button, box and waiting loop it shares. The user (2026-12-25): "Can we
 * also add some way for players to report issues? [...] Allows players to immediately report it?"
 *
 * The report itself is the IRoN app's (setup\report.c, format in report.h): nothing is written, collected or sent in here. The game only
 * 1. has a button for it in the main menu, under the update button. A click leaves ronfix\report.txt (one word) and has Windows' shell open the
 *    app, as for the restart after an update;
 * 2. has a line for it in the menu of a match, above the last one (MainMenu::go 0x599E20 fills that menu item by item,
 *    and the menu makes itself as high as its items need). It opens nothing: it writes one line "REPORT mark" with the state of this moment
 *    into the log, and one on this player's screen. No order, nothing sent, nothing the other players' games could notice;
 * 3. asks once after a crash or a freeze. Each start notes its process number (update-state.ini [report] Run); at the next one the updater is
 *    asked whether Windows has a crash or hang of that very run (ronfix_crashed). Before the box comes up the crash is noted as asked about, so
 *    it is never asked twice, whatever the answer. In a start with this question the update box does not come up by itself.
 *
 * [report] Enabled=0: none of the three. On any other code than expected the menus stay as they are. */
#include "report_on.h"

#define RM_BUTTON L"ronfix_report"
#define RM_TEXT L"Report a problem"
#define RM_TEXT_MARKED L"Finish your report"
#define RM_ITEM 77              /* its number in the match menu; the game's own go up to 10, and any higher one just closes the menu (0x59A227) */
#define RM_LOOK_MS 10000        /* so long the update box waits for Windows' answer about the last run */
#define RVA_MM_LAST_ITEM 0x19a135 /* MainMenu::go adds its last item ... */
#define RVA_MM_ADD_ITEM 0x19ad80  /* ... MainMenuBase::add_item(int, const String &text, const String &name) */
#define RVA_MM_END 0x19a1be       /* MainMenu::on_modal_end calls ... */
#define RVA_MM_BASE_END 0x19b130  /* ... MainMenuBase::on_modal_end(); the chosen number is at +0x4DC */
#define MM_CHOSEN 0x4dc

/* what ronfix_crashed tells (update.c) */
struct rm_crash { DWORD size; int hang; ULONGLONG when; char line[160]; };
typedef int(__cdecl *rm_crashed_fn)(const WCHAR *gamedir, DWORD pid, struct rm_crash *out);

enum rm_look { RM_NOT_YET, RM_LOOKING, RM_NOTHING, RM_CRASHED };

static int rm_enabled;             /* [report] Enabled */
static int rm_page_on;             /* the button is on the main menu's page */
static int rm_match_on;            /* the match menu has its line */
static int rm_marked;              /* a moment was marked and its report not begun yet */
static DWORD rm_last_run;          /* the process number of the game's start before this one */
static volatile LONG rm_look;      /* enum rm_look */
static DWORD rm_look_at;
static struct rm_crash rm_got;
static void *rm_add_orig, *rm_end_orig;

/* ---------------------------------------------------------------- what is remembered between two starts */
static void rm_state_path(WCHAR *p) { wsprintfW(p, L"%sronfix\\update-state.ini", vm_dir); }
/* the run before this one, and from now on this one */
static DWORD rm_run(DWORD now)
{
	WCHAR p[MAX_PATH + 40], v[16];
	rm_state_path(p);
	DWORD was = GetPrivateProfileIntW(L"report", L"Run", 0, p);
	wsprintfW(v, L"%lu", now);
	WritePrivateProfileStringW(L"report", L"Run", v, p);
	return was;
}
static ULONGLONG rm_asked(void)
{
	WCHAR p[MAX_PATH + 40], t[32];
	ULONGLONG r = 0;
	rm_state_path(p);
	GetPrivateProfileStringW(L"report", L"Asked", L"", t, 32, p);
	for (const WCHAR *s = t; *s; s++) {
		int c = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 : -1;
		if (c < 0)
			return 0;
		r = r << 4 | (ULONGLONG)c;
	}
	return r;
}
/* 1 = this crash has not been asked about, and that is now written down; where it cannot be, there is no question, or every start would ask */
static int rm_ask_once(ULONGLONG when)
{
	WCHAR p[MAX_PATH + 40], t[32];
	if (!when || when <= rm_asked())
		return 0;
	rm_state_path(p);
	wsprintfW(t, L"%08lx%08lx", (DWORD)(when >> 32), (DWORD)when);
	WritePrivateProfileStringW(L"report", L"Asked", t, p);
	return rm_asked() == when;
}

/* ---------------------------------------------------------------- the words */
static void rm_question(const struct rm_crash *c, const SYSTEMTIME *now, WCHAR *o)
{
	static const WCHAR *const month[] = { L"January", L"February", L"March", L"April", L"May", L"June", L"July", L"August", L"September", L"October", L"November", L"December" };
	FILETIME f = { (DWORD)c->when, (DWORD)(c->when >> 32) };
	SYSTEMTIME u, t;
	WCHAR when[60] = L"";
	if (FileTimeToSystemTime(&f, &u) && SystemTimeToTzSpecificLocalTime(NULL, &u, &t) && t.wMonth >= 1 && t.wMonth <= 12) {
		if (t.wYear == now->wYear && t.wMonth == now->wMonth && t.wDay == now->wDay)
			wsprintfW(when, L" today at %d:%02d", t.wHour, t.wMinute);
		else
			wsprintfW(when, L" on %d %s at %d:%02d", t.wDay, month[t.wMonth - 1], t.wHour, t.wMinute);
	}
	wsprintfW(o, c->hang ? L"The game froze%s.\nDo you want to report it?\nYou see everything before it is sent."
	                     : L"The game crashed%s.\nDo you want to report it?\nYou see everything before it is sent.",
	          when);
}

/* ---------------------------------------------------------------- the app */
/* word: "menu", "mark" or "crash" (report_order in setup\report.c). 1 = Windows' shell was asked to open it */
static int rm_open(const char *word)
{
	WCHAR app[MAX_PATH + 40], p[MAX_PATH + 40];
	char b[16];
	DWORD w = 0;
	wsprintfW(app, L"%sronfix\\RoN-Fix.exe", vm_dir);
	wsprintfW(p, L"%sronfix\\report.txt", vm_dir);
	if (GetFileAttributesW(app) == INVALID_FILE_ATTRIBUTES)
		return 0;
	HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	int n = wsprintfA(b, "%s\r\n", word), ok = WriteFile(f, b, (DWORD)n, &w, NULL) && w == (DWORD)n;
	CloseHandle(f);
	AllowSetForegroundWindow(ASFW_ANY); /* its window may come in front of the game */
	if (ok && vm_open(app))
		return 1;
	DeleteFileW(p);
	return 0;
}
static void rm_begin(const char *word)
{
	int ok = rm_open(word);
	logline("REPORT: the player begins one (%s): %s", word, ok ? "the IRoN app was asked for its window" : "the IRoN app could NOT be opened");
	if (ok)
		rm_marked = 0;
	else
		vm_box(L"The window for it could not be opened.\nOpen IRoN from Windows' Start menu: it has a button \"Report a problem\".", L"OK", L"Close");
}

/* ---------------------------------------------------------------- the main menu (called by versionmenu.c) */
static char *rm_xml_make(const char *src, DWORD n, DWORD *out_n)
{
	return uis_insert_after(src, n, "<MAINMENU |<BUTTON name=\"ronfix_version\"", "/>",
	                        "\r\n        <BUTTON name=\"ronfix_report\" title=\"Report a problem\" width=\"454\" height=\"35\"/>", "ronfix_report", out_n);
}
/* 1 = the click was for this button */
static int rm_click(const WCHAR *name)
{
	if (!rm_page_on || lstrcmpW(name, RM_BUTTON))
		return 0;
	((void(__stdcall *)(int))UIS_EX(0x0097f770))(0xaf); /* the menu's click */
	rm_begin(rm_marked ? "mark" : "menu");
	return 1;
}
/* the text this button should have now; 0 = another button, or it has it */
static const WCHAR *rm_label(const WCHAR *has)
{
	const WCHAR *want = rm_marked ? RM_TEXT_MARKED : RM_TEXT;
	if (!rm_page_on || (lstrcmpW(has, RM_TEXT) && lstrcmpW(has, RM_TEXT_MARKED)) || !lstrcmpW(has, want))
		return 0;
	return want;
}
static DWORD WINAPI rm_look_thread(void *unused)
{
	WCHAR p[MAX_PATH + 40];
	DWORD mode = 0;
	(void)unused;
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	wsprintfW(p, L"%sronfix-update.dll", vm_dir);
	SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &mode); /* as in vm_check_thread; it stays loaded for that one too */
	HMODULE m = LoadLibraryExW(p, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	SetThreadErrorMode(mode, NULL);
	rm_crashed_fn crashed = m ? (rm_crashed_fn)GetProcAddress(m, "ronfix_crashed") : 0;
	rm_got.size = sizeof rm_got; /* nobody else reads it before rm_look says so */
	int yes = crashed && crashed(vm_dir, rm_last_run, &rm_got) == 1;
	if (yes) {
		rm_got.line[sizeof rm_got.line - 1] = 0;
		logline("REPORT: the last run of the game (pid %lu) did not end by itself: %s", rm_last_run, rm_got.line);
	}
	InterlockedExchange(&rm_look, yes ? RM_CRASHED : RM_NOTHING);
	return 0;
}
/* 1 = the update box should not come up by itself yet */
static int rm_waits(DWORD now) { return rm_look == RM_CRASHED || (rm_look == RM_LOOKING && now - rm_look_at < RM_LOOK_MS); }
/* a round of the main menu's waiting loop. 1 = the question about the last run was there: enough boxes for this start */
static int rm_round(DWORD now)
{
	if (!rm_page_on)
		return 0;
	if (rm_look == RM_NOT_YET) {
		rm_look = rm_last_run ? RM_LOOKING : RM_NOTHING, rm_look_at = now;
		HANDLE t = rm_last_run ? CreateThread(NULL, 0, rm_look_thread, NULL, 0, NULL) : NULL;
		if (t)
			CloseHandle(t);
		else
			rm_look = RM_NOTHING;
	}
	if (rm_look != RM_CRASHED)
		return 0;
	rm_look = RM_NOTHING;
	if (vm_asked || !rm_ask_once(rm_got.when)) /* the update box was there already: one box per start is enough */
		return 0;
	WCHAR text[300];
	SYSTEMTIME day;
	GetLocalTime(&day);
	rm_question(&rm_got, &day, text);
	if (vm_box(text, L"Report it", L"No"))
		rm_begin("crash");
	else
		logline("REPORT: the player does not want to report it, and is not asked about it again");
	return 1;
}

/* ---------------------------------------------------------------- in a match */
static void rm_mark(void)
{
	char line[600];
	unsigned char *netsys = 0;
	int n, players = -1;
	MEMORYSTATUSEX m = { sizeof m };
	GlobalMemoryStatusEx(&m);
	if (safe_read(UIS_EX(0x00e335c8), &netsys, 4) && netsys && !safe_read(netsys + 4, &players, 4))
		players = -1;
	n = wsprintfA(line, "REPORT mark: frame %u, turn of %u frames of %u ms, speed %u, flags %x, %d in the network list, rules %d; this game's memory: %u MB free of %u; the PC's: %u%% used | ping/wait/lag/frame/diff/pkg:",
	              TC(TC_FRAME_COUNTER), TC(TC_TURN_LENGTH), TC(TC_FRAME_MS), TC(TC_SPEED), TC(TC_FLAGS), players, gs_loaded,
	              (unsigned)(m.ullAvailVirtual >> 20), (unsigned)(m.ullTotalVirtual >> 20), (unsigned)m.dwMemoryLoad);
	for (int p = 0; p < 8 && n < 480; p++)
		if (TC_ARR(TC_PING, p) || TC_ARR(TC_WAIT, p) || TC_ARR(TC_LAG, p) || TC_ARR(TC_AVGF, p))
			n += wsprintfA(line + n, " p%d %u/%u/%u/%u/%u/%u", p, TC_ARR(TC_PING, p), TC_ARR(TC_WAIT, p), TC_ARR(TC_LAG, p), TC_ARR(TC_AVGF, p), TC_ARR(TC_DIFF, p), TC_ARR(TC_PKG, p));
	logline("%s", line);
	rm_marked = 1;
	ls_thread = GetCurrentThreadId(); /* the menus' thread is the game's main one; alone, nothing else has said so yet */
	ms_show(rm_page_on ? "IRoN: this moment is marked. Finish your report after the match, in the main menu."
	                   : "IRoN: this moment is marked. Finish your report after the match, in the IRoN app (Windows' Start menu).");
}
/* the last item of the match's menu is added: ours goes above it */
static void THISCALL rm_add(unsigned char *menu, int code, const void *text, const void *name)
{
	typedef void(THISCALL *fn)(void *, int, const void *, const void *);
	unsigned char t[LS_REF_SIZE], w[LS_REF_SIZE];
	ls_ctor(t, RM_TEXT, 0);
	ls_ctor(w, RM_BUTTON, 0);
	((fn)rm_add_orig)(menu, RM_ITEM, t, w); /* the item takes its own copies */
	ls_free(w);
	ls_free(t);
	((fn)rm_add_orig)(menu, code, text, name);
}
static void THISCALL rm_end(unsigned char *menu)
{
	((void(THISCALL *)(void *))rm_end_orig)(menu);
	if (*(int *)(menu + MM_CHOSEN) == RM_ITEM)
		rm_mark();
}

/* ---------------------------------------------------------------- */
/* before vm_init, which writes the main menu's page */
static void rm_read(const char *inipath) { rm_enabled = GetPrivateProfileIntA("report", "Enabled", REPORT_SHIPPED, inipath) != 0; }
/* after it */
static void rm_init(void)
{
	if (!rm_enabled) {
		rm_page_on = 0;
		logline("REPORT: nothing in the game's menus (%s)", REPORT_SHIPPED ? "[report] Enabled=0; the IRoN app has the button" : "not in this version yet");
		return;
	}
	rm_page_on = rm_page_on && vm_on;
	if (vm_dir[0])
		rm_last_run = rm_run(GetCurrentProcessId());
	if (ls_ctor && ls_free && bytes_are(UIS_EX(0x0059ad80), "558bec6aff68") && bytes_are(UIS_EX(0x0059b130), "568bf1837e7400") && bytes_are(UIS_EX(0x0059a227), "83f90a0f87") &&
	    patch_call(RVA_MM_END, RVA_MM_BASE_END, (void *)rm_end, &rm_end_orig))
		rm_match_on = patch_call(RVA_MM_LAST_ITEM, RVA_MM_ADD_ITEM, (void *)rm_add, &rm_add_orig);
	logline("REPORT: \"Report a problem\" %s in the main menu, %s in the menu of a match", rm_page_on ? "is" : "is NOT", rm_match_on ? "marks the moment" : "is NOT");
}
