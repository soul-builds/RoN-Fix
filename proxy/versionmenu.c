/* ------------------------------------------------------------------ the main menu says which IRoN this is, and has the update button (core v36)
 * Included at the end of netproxy.c, after lobbyrow.c. The user (2026-12-24): "We need to add an update button, notification etc. players
 * are often confused what version they are on. How to update etc."
 *
 * Until 2.5 the updater did its work 20 s after the start without a word, and the new version came with the next start: nothing in the game
 * said which version ran, whether a newer one was there or that a restart was all it needed.
 *
 * 1. The game writes its own version at the top right of its menus (TopMenu::on_redraw 0x59C100, printf with "%.2f"): the format gets
 *    our name behind it. One pointer.
 * 2. A button of the main menu, between Tools & Extras and Exit: Data\topmenu.xml is read again whenever a menu opens; the game is handed a
 *    copy with one <BUTTON> more (the CreateFileW hook, as for the Options and the lobby). Its text is the state: up to date, looking,
 *    "Update to IRoN x" (then it blinks), could not check. The text is set as the game draws the button (TopMenuSelection's slot +0x178).
 * 3. A click (slot +0x2AC) looks for a newer version and says what came of it, in the game's own yes/no box, used exactly as its question
 *    before quitting does (0x59DAD0). Never while the menu is left: the box is opened from the click or from the menu's own waiting loop.
 * 4. The check itself is the updater's (ronfix-update.dll, ronfix_check), on a thread of its own, as soon as the main menu stands; the
 *    loader's later turn then has nothing left to do. The files are swapped at once as ever, so "ready" means: ronfix\version.txt names a
 *    newer release than the one that runs. Then the box asks once whether to start the game again.
 * 5. "Restart now": Steam does not start a game that still runs and counts what the game starts as part of it, so Windows' own shell is asked to
 *    open the Start menu app, which finds ronfix\restart.txt, waits for this game to end and has Steam start it again (setup.c). The
 *    game quits by its own Exit button's way, without asking a second time.
 *
 * 6. Enabled=0 (no automatic updates; the user, 2026-12-29: "Yes, tell them too"): the same look at the start, but only a look (ronfix_look: the
 *    signed list, no download, nothing changed). A newer version makes the button blink, and the box offers it once per version: install now or
 *    later. Only the player's click installs, the way the button always did. No connection or nothing newer: no box.
 *
 * On any other code than expected the menus stay as they are. [update] Menu=1; Menu=0 with Enabled=0: nothing is asked at all. */

#define VM_BUTTON L"ronfix_version"
#define VM_PAGE L"https://soul-builds.github.io/RoN-Fix/"
#define VM_NEWS L"https://soul-builds.github.io/RoN-Fix/#new"
#define VM_WAIT_MS 1500    /* the menu stands that long before the check, and before the box comes up by itself */
#define VM_FRESH_MS 60000  /* an answer that old is told as it is; after that a click looks again */
#define VM_POLL_MS 3000    /* how often version.txt is looked at while the main menu stands */
#define VM_BLINK_MS 700
#define VM_LINE 54         /* letters in a line of the box */

/* what ronfix_check tells (update.c) */
struct vm_checked { DWORD size; int before, now, feed; char name[32]; };
typedef int(__cdecl *vm_check_fn)(const WCHAR *gamedir, struct vm_checked *out);

enum vm_state { VM_PLAIN, VM_BUSY, VM_NEW, VM_LATEST, VM_AHEAD, VM_READY, VM_OFFER, VM_OFFLINE, VM_FAILED };
#define VM_THERE 7 /* a look's answer: a newer release that is not installed (update.c UPDATE_THERE) */

/* reportmenu.c, which has its button on the same page and its question in the same loop */
static int rm_enabled, rm_page_on;
static char *rm_xml_make(const char *src, DWORD n, DWORD *out_n);
static int rm_click(const WCHAR *name);
static const WCHAR *rm_label(const WCHAR *has);
static int rm_waits(DWORD now);
static int rm_round(DWORD now);
/* newlook.c, likewise */
static int nl_enabled, nl_page_on;
static char *nl_xml_make(const char *src, DWORD n, DWORD *out_n);
static int nl_click(const WCHAR *name);
static int nl_label(const WCHAR *has, WCHAR *want);
static int nl_round(void);
static void nl_match_over(void);

static int vm_on, vm_auto;            /* the button is in the menu; [update] Enabled */
static int vm_look;                   /* updates are off, and IRoN looks by itself whether there is a newer version */
static int vm_told;                   /* the newest release whose box a player with updates off has seen */
static int vm_run;                    /* the release that runs ... */
static WCHAR vm_name[32];             /* ... and its name */
static int vm_inst;                   /* the release version.txt names now ... */
static WCHAR vm_inst_name[32];        /* ... and its name */
static int vm_unseen;                 /* this release has not been seen in the menu before: "see what is new" */
static volatile LONG vm_busy;         /* a check runs */
static int vm_known, vm_result;       /* a check has ended, and how (update.c; -1 = the updater could not be started) */
static struct vm_checked vm_got;
static DWORD vm_got_at;
static int vm_tell;                   /* a player's click waits for the answer */
static int vm_asked;                  /* the box about the new version came up by itself */
static int vm_quitting;               /* our box has asked already */
static unsigned char *vm_win;         /* the menu's window and when its button was drawn last and first */
static DWORD vm_drawn_at, vm_since;
static WCHAR vm_shown[80];            /* the text on the button */
static WCHAR vm_dir[MAX_PATH];
static WCHAR vm_xml[MAX_PATH], vm_format[80];
static int (*vm_cf_next)(DWORD *sp);
static void *vm_click_orig, *vm_draw_orig, *vm_go_on_orig, *vm_quit_orig;

/* ---------------------------------------------------------------- what to say */
static enum vm_state vm_state_now(void)
{
	if (vm_inst > vm_run)
		return VM_READY;
	if (vm_busy)
		return VM_BUSY;
	if (vm_known && vm_result == VM_THERE)
		return vm_got.feed > vm_run ? VM_OFFER : VM_AHEAD;
	if (vm_known && vm_result == 0)
		return vm_unseen ? VM_NEW : vm_got.feed && vm_got.feed < vm_run ? VM_AHEAD : VM_LATEST;
	if (vm_known && vm_result != 1)
		return vm_got.feed && vm_got.feed <= vm_run ? VM_LATEST : VM_FAILED;
	if (vm_unseen)
		return VM_NEW;
	return vm_known ? VM_OFFLINE : VM_PLAIN;
}
/* the button; at most about 40 letters fit it */
static void vm_label(enum vm_state s, WCHAR *o)
{
	WCHAR feed[32];
	MultiByteToWideChar(CP_ACP, 0, vm_got.name, -1, feed, 32);
	switch (s) {
	case VM_READY:   wsprintfW(o, L"Update to IRoN %s", vm_inst_name); break;
	case VM_OFFER:   wsprintfW(o, L"Update to IRoN %s", feed); break;
	case VM_BUSY:    wsprintfW(o, L"IRoN %s: looking for an update...", vm_name); break;
	case VM_NEW:     wsprintfW(o, L"IRoN %s: see what is new", vm_name); break;
	case VM_LATEST:  wsprintfW(o, L"IRoN %s: up to date", vm_name); break;
	case VM_AHEAD:   wsprintfW(o, L"IRoN %s: test version", vm_name); break;
	case VM_OFFLINE: wsprintfW(o, L"IRoN %s: check for updates", vm_name); break;
	case VM_FAILED:
		if (vm_got.feed)
			wsprintfW(o, L"IRoN %s is out: click here", feed);
		else
			wsprintfW(o, L"IRoN %s: update problem, click here", vm_name);
		break;
	default:         wsprintfW(o, L"IRoN %s: check for updates", vm_name);
	}
}
/* what a click on "yes" does */
enum vm_deed { VM_NOTHING, VM_RESTART, VM_OPEN_NEWS, VM_OPEN_PAGE, VM_CHECK };
struct vm_talk { WCHAR text[500]; const WCHAR *yes, *no; enum vm_deed deed; };
static void vm_words(enum vm_state s, struct vm_talk *t)
{
	static const WCHAR by_hand[] = L"get IRoN-Setup.exe from IRoN's page, close the game and run it.";
	WCHAR feed[32], *o = t->text;
	MultiByteToWideChar(CP_ACP, 0, vm_got.name, -1, feed, 32);
	t->no = L"Close", t->yes = L"What is new", t->deed = VM_OPEN_NEWS;
	switch (s) {
	case VM_READY:
		wsprintfW(o, L"IRoN %s is ready.\nThis game still runs IRoN %s until it starts again.\nRestart the game now?", vm_inst_name, vm_name);
		t->yes = L"Restart now", t->no = L"Later", t->deed = VM_RESTART;
		break;
	case VM_OFFER:
		wsprintfW(o, L"IRoN %s is out.\nYou have IRoN %s. Automatic updates are off.\nInstall the new version now?", feed, vm_name);
		t->yes = L"Install now", t->no = L"Later", t->deed = VM_CHECK;
		break;
	case VM_NEW:
	case VM_LATEST:
		wsprintfW(o, vm_known && !vm_result ? L"You have IRoN %s, the newest version.\n%s" : L"You have IRoN %s.\n%s", vm_name,
		          vm_auto ? L"IRoN looks for a new version whenever the game starts and installs it by itself."
		          : vm_look ? L"Automatic updates are switched off: this button tells you when a new version is out, and installs it when you say so."
		                  : L"Automatic updates are switched off: click this button to look for a new version.");
		break;
	case VM_AHEAD:
		wsprintfW(o, L"You have IRoN %s, a test version.\nIt is newer than the newest release, IRoN %s.", vm_name, feed);
		t->yes = L"IRoN's page", t->deed = VM_OPEN_PAGE;
		break;
	case VM_OFFLINE:
		wsprintfW(o, L"You have IRoN %s.\nIRoN could not reach its download page to see whether there is a newer version.", vm_name);
		t->yes = L"Try again", t->deed = VM_CHECK;
		break;
	case VM_FAILED:
		if (vm_result == 6)
			wsprintfW(o, vm_auto ? L"IRoN %s is out, but Windows does not let its files run on this PC.\nYou keep IRoN %s, and IRoN tries again in a few days."
			                     : L"IRoN %s is out, but Windows does not let its files run on this PC.\nYou keep IRoN %s. You can try again in a few days.", feed, vm_name);
		else if (vm_result == 3)
			wsprintfW(o, L"IRoN %s is out, but it is made for another version of the game than yours.\nYou keep IRoN %s.", feed, vm_name);
		else if (vm_got.feed)
			wsprintfW(o, L"IRoN %s is out, but it could not be installed.\nYou keep IRoN %s.\nStart the game again to retry, or %s", feed, vm_name, by_hand);
		else
			wsprintfW(o, vm_result < 0 ? L"You have IRoN %s, but its updater could not be started.\nTo be sure you have the newest version, %s"
			                           : L"You have IRoN %s.\nThe update that was offered did not come from IRoN, so nothing was changed.\nTo be sure you have the newest version, %s",
			          vm_name, by_hand);
		t->yes = L"IRoN's page", t->deed = VM_OPEN_PAGE;
		break;
	default:
		wsprintfW(o, L"You have IRoN %s.\nAutomatic updates are switched off, so IRoN does not know whether there is a newer version.", vm_name);
		t->yes = L"Look now", t->deed = VM_CHECK;
	}
}

/* ---------------------------------------------------------------- the files */
/* ronfix\version.txt: "<release> <name>" */
static int vm_read_version(WCHAR *name)
{
	WCHAR p[MAX_PATH + 40];
	char b[64];
	DWORD got = 0, k = 0;
	int v = 0, n = 0;
	name[0] = 0;
	wsprintfW(p, L"%sronfix\\version.txt", vm_dir);
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	if (!ReadFile(f, b, sizeof b, &got, NULL))
		got = 0;
	CloseHandle(f);
	for (; k < got && b[k] >= '0' && b[k] <= '9' && v < 100000; k++)
		v = v * 10 + (b[k] - '0');
	while (k < got && b[k] == ' ')
		k++;
	for (; k < got && n < 31; k++) { /* it goes into the layout and a printf format: nothing but what release names are made of */
		char c = b[k];
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '-' || c == '_'))
			break;
		name[n++] = (WCHAR)c;
	}
	name[n] = 0;
	if (v && !n)
		wsprintfW(name, L"%d", v);
	return v;
}
/* a release number the menu keeps from start to start; put 0 = only read it */
static int vm_kept(const WCHAR *key, int put)
{
	WCHAR p[MAX_PATH + 40], v[16];
	wsprintfW(p, L"%sronfix\\update-state.ini", vm_dir);
	if (put) {
		wsprintfW(v, L"%d", put);
		WritePrivateProfileStringW(L"menu", key, v, p);
		return put;
	}
	return (int)GetPrivateProfileIntW(L"menu", key, 0, p);
}
static int vm_seen_release(int put) { return vm_kept(L"Seen", put); }
/* the main menu's page with one button more; 0 = it does not look as expected */
static char *vm_xml_make(const char *src, DWORD n, const WCHAR *name, DWORD *out_n)
{
	char ins[160], a[32];
	WideCharToMultiByte(CP_ACP, 0, name, -1, a, 32, NULL, NULL);
	wsprintfA(ins, "\r\n        <BUTTON name=\"ronfix_version\" title=\"IRoN %s\" width=\"454\" height=\"35\"/>", a);
	return uis_insert_after(src, n, "<MAINMENU |<BUTTON name=\"options_menu\"", "/>", ins, "ronfix_version", out_n);
}
static int vm_files(void)
{
	char p[MAX_PATH + 64], q[MAX_PATH + 64];
	DWORD n = 0, on = 0;
	wsprintfA(p, "%sData\\topmenu.xml", dir);
	char *src = (char *)uis_read_file(p, &n), *o = src ? vm_xml_make(src, n, vm_name, &on) : 0;
	DWORD rn = 0;
	char *with = o && rm_enabled ? rm_xml_make(o, on, &rn) : 0; /* "Report a problem" under it */
	if (with) {
		HeapFree(GetProcessHeap(), 0, o);
		o = with, on = rn, rm_page_on = 1;
	}
	with = o && nl_enabled ? nl_xml_make(o, on, &rn) : 0; /* "New look (beta)" above it */
	if (with) {
		HeapFree(GetProcessHeap(), 0, o);
		o = with, on = rn, nl_page_on = 1;
	}
	wsprintfA(q, "%sronfix", dir);
	CreateDirectoryA(q, NULL);
	wsprintfA(q, "%sronfix\\topmenu-ronfix.xml", dir);
	int ok = o && uis_write_file(q, o, on);
	if (ok)
		MultiByteToWideChar(CP_ACP, 0, q, -1, vm_xml, MAX_PATH);
	if (src)
		HeapFree(GetProcessHeap(), 0, src);
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	return ok;
}
static int vm_cf(DWORD *sp)
{
	if (vm_xml[0] && !(sp[2] & GENERIC_WRITE) && uis_is_data_file((const WCHAR *)sp[1], L"topmenu.xml")) {
		sp[1] = (DWORD)vm_xml;
		return 1;
	}
	return vm_cf_next ? vm_cf_next(sp) : 0;
}

/* ---------------------------------------------------------------- the check */
static DWORD WINAPI vm_check_thread(void *look) /* look: only look (ronfix_look), else what is newer is installed too */
{
	WCHAR p[MAX_PATH + 40];
	DWORD mode = 0;
	int r = -1;
	struct vm_checked got = { sizeof got, 0, 0, 0, "" };
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	wsprintfW(p, L"%sronfix-update.dll", vm_dir);
	/* no message box of Windows' when it refuses the file (loader.c quiet_load). It stays loaded: the loader's own turn then meets this copy. */
	SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &mode);
	HMODULE m = LoadLibraryExW(p, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	SetThreadErrorMode(mode, NULL);
	vm_check_fn check = m ? (vm_check_fn)GetProcAddress(m, look ? "ronfix_look" : "ronfix_check") : 0;
	if (check)
		r = check(vm_dir, &got);
	if (look && r < 0) { /* the player asked for nothing: no "problem" on the button, a click still says what is wrong */
		logline("VERSION: could not look for a newer version: the updater could not be started");
		InterlockedExchange(&vm_busy, 0);
		return 0;
	}
	vm_got = got, vm_result = r, vm_got_at = GetTickCount(), vm_known = 1;
	logline("VERSION: looked for a newer version: %s (result %d, this is release %d, the newest is %d%s%s)",
	        r < 0 ? "the updater could not be started" : r == VM_THERE ? "there is one, not fetched (automatic updates are off)" : r == 0 && got.now > got.before ? "installed, used from the next start" : r == 0 ? "none" : "no luck, see ronfix-update.log", r,
	        vm_run, got.feed, got.name[0] ? " " : "", got.name);
	InterlockedExchange(&vm_busy, 0);
	return 0;
}
static void vm_check(int look)
{
	if (InterlockedCompareExchange(&vm_busy, 1, 0))
		return;
	HANDLE t = CreateThread(NULL, 0, vm_check_thread, look ? &vm_look : NULL, 0, NULL);
	if (t)
		CloseHandle(t);
	else
		InterlockedExchange(&vm_busy, 0);
}

/* ---------------------------------------------------------------- the box, and what its button does */
/* Windows' shell opens it, not this game: Steam would count it as part of the game, which then "runs" as long as the browser does */
static int vm_open(const WCHAR *what)
{
	WCHAR exe[MAX_PATH], cmd[2 * MAX_PATH + 80];
	STARTUPINFOW si = { sizeof si };
	PROCESS_INFORMATION pi;
	UINT n = GetWindowsDirectoryW(exe, MAX_PATH - 20);
	if (!n || n >= MAX_PATH - 20)
		return 0;
	lstrcatW(exe, L"\\explorer.exe");
	wsprintfW(cmd, L"\"%s\" \"%s\"", exe, what);
	si.lpDesktop = (WCHAR *)L"winsta0\\default"; /* the player's, where that shell runs */
	if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
		return 0;
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return 1;
}
/* the Start menu app is asked to wait for this game's end and to have Steam start it again */
static int vm_order_restart(void)
{
	WCHAR app[MAX_PATH + 40], p[MAX_PATH + 40];
	char b[32];
	DWORD w = 0;
	wsprintfW(app, L"%sronfix\\RoN-Fix.exe", vm_dir);
	wsprintfW(p, L"%sronfix\\restart.txt", vm_dir);
	if (GetFileAttributesW(app) == INVALID_FILE_ATTRIBUTES)
		return 0;
	HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	int n = wsprintfA(b, "%lu\r\n", GetCurrentProcessId()), ok = WriteFile(f, b, (DWORD)n, &w, NULL) && w == (DWORD)n;
	CloseHandle(f);
	if (ok && vm_open(app))
		for (int k = 0; k < 100; k++) { /* it takes the order away: then it runs, and the game may go */
			if (GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES)
				return 1;
			Sleep(100);
		}
	DeleteFileW(p);
	return 0;
}
/* the next line of a text: up to a line break, or as many words as VM_LINE letters hold; with the box's sign for a line of its own in the
 * middle ("^^") in front. The rest of the text, 0 = that was all. */
static const WCHAR *vm_line_of(const WCHAR *t, volatile WCHAR *o) /* volatile: no memcpy here, the compiler would call it */
{
	int n = 0, cut = 0, k = 0;
	for (; t[n] && t[n] != '\n' && n < VM_LINE; n++)
		if (t[n] == ' ')
			cut = n;
	if (!cut || !t[n] || t[n] == '\n' || t[n] == ' ')
		cut = n;
	o[k++] = '^', o[k++] = '^';
	for (int i = 0; i < cut; i++)
		o[k++] = t[i];
	o[k] = 0;
	t += cut;
	while (*t == ' ' || *t == '\n')
		t++;
	return *t ? t : 0;
}
/* the game's yes/no box, as its question before quitting uses it (0x59DAD0); 1 = yes */
static int vm_box(const WCHAR *text, const WCHAR *yes, const WCHAR *no)
{
	unsigned char ref[LS_REF_SIZE], *con = 0, *pop, **vt = 0;
	if (!safe_read(UIS_EX(0x00c06210), &con, 4) || !con)
		return 0;
	pop = con + 0x338;
	if (!safe_read(pop, &vt, 4) || !vt)
		return 0;
	((int(THISCALL *)(void *, int))vt[0x420 / 4])(pop, 0x4000040); /* empties it; with a second button */
	lr_put(pop + 0x290, L"IRoN");
	((int(THISCALL *)(void *, int))UIS_EX(0x0052cc80))(pop, 380);
	while (text) { /* it does not break long lines well by itself */
		WCHAR line[VM_LINE + 4];
		text = vm_line_of(text, line);
		ls_ctor(ref, line, 0);
		((int(THISCALL *)(void *, void *))UIS_EX(0x0052ca60))(pop, ref);
		ls_free(ref);
	}
	lr_put(pop + 0x18c8, yes);
	lr_put(pop + 0x18dc, no);
	/* it puts the whole text where its first line would be in the middle; without that the text gets the box's width, and "^^" centres each line */
	unsigned char by_first = pop[0x164c];
	pop[0x164c] = 0;
	int r = ((int(THISCALL *)(void *, int, void *))UIS_EX(0x0052d970))(pop, 0, 0);
	pop[0x164c] = by_first;
	/* empty = the game's own words: its other questions name only the buttons that differ */
	lr_assign(pop + 0x18c8, UIS_EX(0x00eb437c)); /* its empty string */
	lr_assign(pop + 0x18dc, UIS_EX(0x00eb437c));
	return r >= 0;
}
static void vm_do(unsigned char *win, enum vm_deed d)
{
	unsigned char *names = 0;
	WCHAR w[16];
	switch (d) {
	case VM_OPEN_NEWS:
		vm_open(VM_NEWS);
		return;
	case VM_OPEN_PAGE:
		vm_open(VM_PAGE);
		return;
	case VM_CHECK:
		vm_check(0), vm_tell = 1;
		return;
	case VM_RESTART:
		break;
	default:
		return;
	}
	if (!safe_read(UIS_EX(0x00c06378), &names, 4) || !names || !safe_read(names + 0x10, &names, 4) || !names || !lr_read(names + 0x57e4, w, 16) ||
	    lstrcmpW(w, L"quit") || !vm_order_restart()) {
		logline("VERSION: the restart could not be set up: the player is asked to do it");
		vm_box(L"The new version is in place.\nQuit the game and start it again to use it.", L"OK", L"Close");
		return;
	}
	logline("VERSION: the game quits and starts again for release %d", vm_inst);
	vm_quitting = 1;
	((void(THISCALL *)(void *, void *))vm_click_orig)(win, names + 0x57e4); /* the Exit button's way */
}
static void vm_talk_now(unsigned char *win)
{
	static struct vm_talk t;
	enum vm_state s = vm_state_now();
	if (s == VM_OFFER && vm_told < vm_got.feed)
		vm_told = vm_kept(L"Told", vm_got.feed);
	vm_words(s, &t);
	int yes = vm_box(t.text, t.yes, t.no);
	if (s == VM_NEW)
		vm_unseen = 0;
	vm_do(win, yes ? t.deed : VM_NOTHING);
}

/* ---------------------------------------------------------------- in the menu */
static int __cdecl vm_quit_asked(void)
{
	int yes = vm_quitting ? 1 : ((unsigned char(__cdecl *)(void))vm_quit_orig)();
	if (yes)
		ss_lived(), nl_match_over(); /* whatever happens on the way out was no crash at the start */
	return yes;
}
static void THISCALL vm_click(unsigned char *win, void *name)
{
	WCHAR w[32];
	int known = lr_read(name, w, 32);
	if (known && (rm_click(w) || nl_click(w)))
		return;
	if (!known || lstrcmpW(w, VM_BUTTON)) {
		((void(THISCALL *)(void *, void *))vm_click_orig)(win, name);
		return;
	}
	((void(__stdcall *)(int))UIS_EX(0x0097f770))(0xaf); /* the menu's click */
	enum vm_state s = vm_state_now();
	if (s == VM_BUSY)
		vm_tell = 1;
	else if (s == VM_READY || s == VM_OFFER || s == VM_PLAIN || s == VM_NEW || (vm_known && GetTickCount() - vm_got_at < VM_FRESH_MS))
		vm_talk_now(win);
	else
		vm_check(0), vm_tell = 1;
}
/* the button is drawn: its text, and while an update waits every other moment the look it has under the mouse */
static int THISCALL vm_draw(unsigned char *win, unsigned char *button, int state)
{
	WCHAR w[80];
	typedef int(THISCALL *fn)(void *, void *, int);
	if (!lr_read(button + 0x2c4, w, 80))
		return ((fn)vm_draw_orig)(win, button, state);
	WCHAR look[80];
	int ours = nl_label(w, look);
	if (ours) {
		int *lit = (int *)(button + 0x2b0), was = *lit;
		if (lstrcmpW(w, look))
			lr_put(button + 0x2c4, look);
		*lit |= ours == 2;
		int r = ((fn)vm_draw_orig)(win, button, state);
		*lit = was;
		return r;
	}
	const WCHAR *report = rm_label(w);
	if (report)
		lr_put(button + 0x2c4, report);
	if (!(lstrcmpW(w, vm_shown) == 0 || (w[0] == 'I' && w[1] == 'R' && w[2] == 'o' && w[3] == 'N' && w[4] == ' ')))
		return ((fn)vm_draw_orig)(win, button, state);
	DWORD now = GetTickCount();
	enum vm_state s = vm_state_now();
	WCHAR label[80];
	vm_label(s, label);
	if (lstrcmpW(w, label))
		lr_put(button + 0x2c4, label);
	lstrcpyW(vm_shown, label);
	if (win != vm_win || now - vm_drawn_at > 1000)
		vm_since = now;
	vm_win = win, vm_drawn_at = now;
	nl_match_over(); /* the main menu: a match before it is over */
	int *lit = (int *)(button + 0x2b0), was = *lit;
	if ((s == VM_READY || s == VM_OFFER) && now / VM_BLINK_MS % 2)
		*lit = 1;
	int r = ((fn)vm_draw_orig)(win, button, state);
	*lit = was;
	return r;
}
/* does the box come up now? By itself once in a start: for a version that waits for the restart, and, with updates off, for one that is out and
 * was never offered before; not while the question about a crash is still to come (waits) */
static int vm_due(enum vm_state s, int waits)
{
	return vm_tell || ((s == VM_READY || (s == VM_OFFER && vm_told < vm_got.feed)) && !vm_asked && !waits);
}
static void vm_round(void)
{
	static DWORD polled;
	DWORD now = GetTickCount();
	if (!vm_win || now - vm_drawn_at > 500 || now - vm_since < VM_WAIT_MS || vm_quitting)
		return; /* another page, or it has just come up */
	static int begun, noted;
	if (!begun) {
		begun = 1;
		if (vm_auto || vm_look)
			vm_check(!vm_auto);
	}
	if (!noted && vm_unseen)
		vm_seen_release(vm_run); /* it stands in the menu: from the next start on it is not new any more */
	noted = 1;
	if (now - polled > VM_POLL_MS && !vm_busy) {
		WCHAR n[32];
		int v = vm_read_version(n);
		polled = now;
		if (v > 0 && v != vm_inst)
			vm_inst = v, lstrcpyW(vm_inst_name, n);
	}
	if (rm_round(now)) { /* the question about the last run's crash was there: no second box by itself in this start */
		vm_asked = 1, vm_since = GetTickCount();
		return;
	}
	if (nl_round()) { /* the new look comes up: no box over it */
		vm_since = GetTickCount();
		return;
	}
	if (vm_busy)
		return;
	if (vm_known && vm_got.now > vm_inst)
		vm_inst = vm_read_version(vm_inst_name);
	enum vm_state s = vm_state_now();
	if (vm_due(s, rm_waits(now))) {
		vm_tell = 0;
		if (s == VM_READY || s == VM_OFFER)
			vm_asked = 1;
		vm_talk_now(vm_win);
		vm_since = GetTickCount();
	}
}
/* The loop in which a window waits (0xA55460) asks it at the start of each round whether to go on (slot +0x3D0): outside of everything the
 * game does there. The window that waits is the whole menu screen (TopMenu); the page with the buttons is one of its children. */
static int THISCALL vm_go_on(unsigned char *win)
{
	vm_round();
	return vm_quitting ? 0 : ((int(THISCALL *)(void *))vm_go_on_orig)(win);
}

static int vm_vtable(DWORD at, DWORD fn, const char *hex, void *ours, void **orig, int put)
{
	void **p = (void **)UIS_EX(at);
	if (!put)
		return *p == (void *)UIS_EX(fn) && bytes_are(UIS_EX(fn), hex);
	*orig = *p;
	return write_code((unsigned char *)p, (const unsigned char *)&ours, 4);
}
static int vm_code_ok(void)
{
	return vm_vtable(0x00b3f6a0, 0x0059e930, "558bec568b7508578bf9", 0, 0, 0) && vm_vtable(0x00b3f56c, 0x0059eac0, "558bec83ec305356578b7d08", 0, 0, 0) &&
	       vm_vtable(0x00b3f224, 0x0059cd10, "b801000000c3", 0, 0, 0) &&
	       bytes_are(UIS_EX(0x0059dad0), "8b0d") && bytes_are(UIS_EX(0x0052ca60), "558bec6aff68") && bytes_are(UIS_EX(0x0052d970), "558bec6aff68") && bytes_are(UIS_EX(0x0052cc80), "558bec") &&
	       bytes_are(UIS_EX(0x0097f770), "55") && *UIS_EX(0x0059e982) == 0xe8;
}
/* the game's version line: its format, with our name behind it */
static int vm_line(void)
{
	unsigned char *p = UIS_EX(0x0059cbd5);
	const WCHAR *old = (const WCHAR *)UIS_EX(0x00ad2628);
	if (p[0] != 0x68 || *(const WCHAR **)(p + 1) != old || lstrcmpW(old, L"%.2f"))
		return 0;
	wsprintfW(vm_format, L"%s   IRoN %s", old, vm_name);
	return uis_put32(p + 1, (DWORD)vm_format);
}
/* With updates off IRoN looks by itself only in Steam's folder of the game: the test copies lie elsewhere, have updates off and must stay offline. A
 * feed of its own ([update] Url) is as good: so a copy can try this without the internet. */
static int vm_may_look(const WCHAR *gamedir, const char *inipath)
{
	static const WCHAR steams[] = L"\\steamapps\\common\\";
	const int n = sizeof steams / sizeof *steams - 1;
	char url[16];
	for (const WCHAR *p = gamedir; lstrlenW(p) >= n; p++)
		if (CompareStringOrdinal(p, n, steams, n, TRUE) == CSTR_EQUAL)
			return 1;
	return GetPrivateProfileStringA("update", "Url", "", url, sizeof url, inipath) > 0;
}
static void vm_init(const char *inipath)
{
	HMODULE me = 0;
	if (GetPrivateProfileIntA("update", "Menu", 1, inipath) != 1) {
		logline("VERSION: nothing in the main menu ([update] Menu=0)");
		return;
	}
	vm_auto = GetPrivateProfileIntA("update", "Enabled", 1, inipath) != 0;
	GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (const WCHAR *)vm_init, &me);
	DWORD n = GetModuleFileNameW(me, vm_dir, MAX_PATH);
	while (n > 0 && vm_dir[n - 1] != '\\')
		n--;
	vm_dir[n < MAX_PATH - 40 ? n : 0] = 0;
	vm_run = vm_inst = vm_dir[0] ? vm_read_version(vm_name) : 0;
	lstrcpyW(vm_inst_name, vm_name);
	if (!vm_run) {
		logline("VERSION: nothing in the main menu (ronfix\\version.txt is missing)");
		return;
	}
	vm_unseen = vm_seen_release(0) != vm_run;
	vm_look = !vm_auto && vm_may_look(vm_dir, inipath);
	vm_told = vm_kept(L"Told", 0);
	int line = vm_line();
	if (ls_ctor && ls_free && vm_code_ok() && vm_files() && uis_cf_attach() && patch_call(0x19e982, 0x19dad0, (void *)vm_quit_asked, &vm_quit_orig)) {
		vm_cf_next = uis_cf_more;
		uis_cf_more = vm_cf;
		vm_on = vm_vtable(0x00b3f6a0, 0, 0, (void *)vm_click, &vm_click_orig, 1) && vm_vtable(0x00b3f56c, 0, 0, (void *)vm_draw, &vm_draw_orig, 1) &&
		        vm_vtable(0x00b3f224, 0, 0, (void *)vm_go_on, &vm_go_on_orig, 1);
	}
	logline("VERSION: release %d%s: %s%s%s", vm_run, vm_unseen ? ", new on this PC" : "", vm_on ? "an update button in the main menu" : "NO button in the main menu (its code or its layout is not as expected)",
	        line ? ", the name next to the game's version" : "", vm_auto ? "" : vm_look ? "; automatic updates are off ([update] Enabled=0): only a look for a newer version"
	                                                                              : "; automatic updates are off ([update] Enabled=0), and this is not Steam's folder of the game: no look by itself");
}
