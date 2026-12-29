/* Unit tests for versionmenu.c (the main menu's update button): what it says in every state, the box's lines, version.txt, the menu's page.
 * Included by thunk_test.c. How it looks and what a click does is tested in a private copy of the game: tools/menu/menutest.py. */

static void vt_state(int run, const WCHAR *name, int inst, const WCHAR *inst_name, int known, int result, int feed, const char *feed_name, int unseen, int busy)
{
	vm_run = run, vm_inst = inst, vm_known = known, vm_result = result, vm_unseen = unseen, vm_busy = busy;
	lstrcpyW(vm_name, name), lstrcpyW(vm_inst_name, inst_name);
	zero(&vm_got, sizeof vm_got);
	vm_got.feed = feed;
	lstrcpyA(vm_got.name, feed_name);
}
static int vt_label(enum vm_state s, const WCHAR *want)
{
	WCHAR l[80];
	vm_label(s, l);
	return vm_state_now() == s && !lstrcmpW(l, want);
}
/* all lines fit the box and nothing of the text gets lost */
static int vt_lines(const WCHAR *text)
{
	WCHAR line[VM_LINE + 4];
	int n = 0, letters = 0, in_lines = 0;
	for (const WCHAR *t = text; *t; t++)
		letters += *t != ' ' && *t != '\n';
	for (const WCHAR *t = text; t && n < 20; n++) {
		line[VM_LINE + 3] = 0x7777;
		t = vm_line_of(t, line);
		if (line[0] != '^' || line[1] != '^' || !line[2] || line[2] == ' ' || lstrlenW(line) > VM_LINE + 2 || line[VM_LINE + 3] != 0x7777)
			return 0;
		for (int i = 2; line[i]; i++)
			in_lines += line[i] != ' ';
	}
	return letters == in_lines ? n : 0;
}
static int vt_version(const char *text, int want, const WCHAR *want_name)
{
	WCHAR p[MAX_PATH + 40], name[32];
	DWORD w;
	wsprintfW(p, L"%sronfix\\version.txt", vm_dir);
	HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	WriteFile(f, text, (DWORD)lstrlenA(text), &w, NULL);
	CloseHandle(f);
	return vm_read_version(name) == want && !lstrcmpW(name, want_name);
}

static void test_versionmenu(void)
{
	static struct vm_talk t;
	WCHAR line[VM_LINE + 4], p[MAX_PATH + 40];

	/* the button in every state */
	vm_auto = 1;
	vt_state(30, L"2.6", 30, L"2.6", 0, 0, 0, "", 0, 0);
	check(vt_label(VM_PLAIN, L"IRoN 2.6: check for updates"), "update button: nothing known yet");
	vt_state(30, L"2.6", 30, L"2.6", 0, 0, 0, "", 1, 1);
	check(vt_label(VM_BUSY, L"IRoN 2.6: looking for an update..."), "update button: a check runs");
	vt_state(30, L"2.6", 30, L"2.6", 1, 0, 30, "2.6", 0, 0);
	check(vt_label(VM_LATEST, L"IRoN 2.6: up to date"), "update button: up to date");
	vt_state(30, L"2.6", 30, L"2.6", 1, 0, 30, "2.6", 1, 0);
	check(vt_label(VM_NEW, L"IRoN 2.6: see what is new"), "update button: the first start of a new version");
	vt_state(30, L"2.6", 32, L"2.7", 1, 0, 32, "2.7", 1, 1);
	check(vt_label(VM_READY, L"Update to IRoN 2.7"), "update button: an update that waits for the restart comes before everything else");
	vt_state(31, L"2.7-test1", 31, L"2.7-test1", 1, 0, 30, "2.6", 0, 0);
	check(vt_label(VM_AHEAD, L"IRoN 2.7-test1: test version"), "update button: newer than the newest release");
	vt_state(30, L"2.6", 30, L"2.6", 1, 1, 0, "", 0, 0);
	check(vt_label(VM_OFFLINE, L"IRoN 2.6: check for updates"), "update button: no connection: the click looks again, nothing claims to be up to date");
	vt_state(30, L"2.6", 30, L"2.6", 1, 4, 32, "2.7", 0, 0);
	check(vt_label(VM_FAILED, L"IRoN 2.7 is out: click here"), "update button: a newer version that could not be installed is named");
	vt_state(30, L"2.6", 30, L"2.6", 1, 3, 30, "2.6", 0, 0);
	check(vm_state_now() == VM_LATEST, "update button: a problem with the version this PC has already is none");
	vt_state(30, L"2.6", 30, L"2.6", 1, 2, 0, "", 0, 0);
	check(vt_label(VM_FAILED, L"IRoN 2.6: update problem, click here"), "update button: an answer without IRoN's signature");

	/* automatic updates switched off: a look at the start, the box once per version, nothing without the player's click */
	vm_auto = 0, vm_look = 1, vm_told = 0, vm_asked = 0, vm_tell = 0;
	vt_state(38, L"2.6", 38, L"2.6", 1, VM_THERE, 40, "2.7", 1, 0);
	check(vt_label(VM_OFFER, L"Update to IRoN 2.7"), "updates off: the button names a newer version, also at the first start of this one");
	vm_words(VM_OFFER, &t);
	check(t.deed == VM_CHECK && !lstrcmpW(t.yes, L"Install now") && !lstrcmpW(t.no, L"Later") && vt_lines(t.text) == 3, "updates off: the box offers to install it, now or later");
	check(vm_due(VM_OFFER, 0) && !vm_due(VM_OFFER, 1), "updates off: the box comes up by itself, after the question about a crash");
	vm_asked = 1;
	check(!vm_due(VM_OFFER, 0), "updates off: once in a start");
	vm_asked = 0, vm_told = 40;
	check(!vm_due(VM_OFFER, 0), "updates off: not again at the next start");
	vm_tell = 1;
	check(vm_due(VM_OFFER, 0), "updates off: a click brings it back");
	vm_tell = 0;
	vt_state(38, L"2.6", 38, L"2.6", 1, VM_THERE, 41, "2.8", 0, 0);
	check(vm_due(vm_state_now(), 0), "updates off: the next version is told again");
	vt_state(90, L"2.7-test", 85, L"2.6-test", 1, VM_THERE, 88, "2.7", 0, 0);
	check(vm_state_now() == VM_AHEAD && !vm_due(vm_state_now(), 0), "updates off: a private build that runs is never offered an older release");
	vt_state(90, L"2.7-test", 90, L"2.7-test", 1, 0, 40, "2.7", 0, 0);
	check(vt_label(VM_AHEAD, L"IRoN 2.7-test: test version") && !vm_due(VM_AHEAD, 0), "updates off: release 90 counts as ahead of 40, no box");
	vt_state(38, L"2.6", 38, L"2.6", 1, 0, 38, "2.6", 0, 0);
	check(vt_label(VM_LATEST, L"IRoN 2.6: up to date") && !vm_due(VM_LATEST, 0), "updates off: nothing newer: no box");
	vt_state(38, L"2.6", 38, L"2.6", 1, 1, 0, "", 0, 0);
	check(vt_label(VM_OFFLINE, L"IRoN 2.6: check for updates") && !vm_due(VM_OFFLINE, 0), "updates off: no connection: no box");
	vt_state(38, L"2.6", 40, L"2.7", 1, 0, 40, "2.7", 0, 0);
	check(vm_state_now() == VM_READY && vm_due(VM_READY, 0), "updates off: installed by the click: the restart is offered");
	WCHAR dir_was[MAX_PATH];
	lstrcpyW(dir_was, vm_dir), lstrcpyW(vm_dir, L"C:\\nowhere of ronfix\\");
	vt_state(38, L"2.6", 38, L"2.6", 0, 0, 0, "", 0, 1);
	vm_check_thread(&vm_look);
	check(!vm_known && !vm_busy && vt_label(VM_PLAIN, L"IRoN 2.6: check for updates"), "updates off: a look without an updater file says nothing on its own");
	vm_busy = 1;
	vm_check_thread(NULL);
	check(vm_known && !vm_busy && vm_state_now() == VM_FAILED, "a click without an updater file says so");
	lstrcpyW(vm_dir, dir_was);
	vm_look = vm_told = vm_asked = vm_tell = 0;
	vm_auto = 1;

	/* the box: every text with the longest names there can be */
	int ok = 1, deeds = 1, most = 0;
	for (int s = VM_PLAIN; s <= VM_FAILED; s++)
		for (int r = -1; r <= VM_THERE; r++)
			for (int feed = 0; feed < 6; feed++) { /* with and without the feed's release; updates on, off, off with a look */
				vm_auto = feed < 2, vm_look = feed > 3;
				vt_state(30, L"2.6-a-name-of-thirty-one-letters", 32, L"2.7-a-name-of-thirty-one-letters", 1, r, feed & 1 ? 32 : 0, feed & 1 ? "2.7-a-name-of-thirty-one-letter" : "", 0, 0);
				vm_name[31] = vm_inst_name[31] = 0;
				zero(&t, sizeof t);
				vm_words(s, &t);
				int n = vt_lines(t.text);
				if (!n || lstrlenW(t.text) > 480)
					ok = 0;
				if (n > most)
					most = n;
				if (!t.yes || !t.no || t.deed == VM_NOTHING || (t.deed == VM_RESTART) != (s == VM_READY))
					deeds = 0;
			}
	vm_auto = 1, vm_look = 0;
	check(ok && most <= 9, "update box: every text is broken into lines that fit, no word lost, also with the longest names");
	check(deeds, "update box: every text has two buttons, and only a new version that is in place offers the restart");
	vt_state(30, L"2.6", 30, L"2.6", 1, 6, 32, "2.7", 0, 0);
	vm_words(VM_FAILED, &t);
	check(vt_lines(t.text) == 3 && t.deed == VM_OPEN_PAGE, "update box: Windows refused the files");
	const WCHAR *rest = vm_line_of(L"one\ntwo", line);
	check(!lstrcmpW(line, L"^^one") && rest && !lstrcmpW(rest, L"two") && !vm_line_of(rest, line) && !lstrcmpW(line, L"^^two"), "update box: a line break is one");
	check(vt_lines(L"AWordThatIsMuchLongerThanOneLineOfTheBoxCanBeAndHasNoPlaceToBreakItAnywhereAtAll") == 2, "update box: an endless word is cut, not lost");
	check(vt_lines(L"") == 0 && vt_lines(L"exactly fifty-four letters stand in this one line here") == 1, "update box: a line that just fits stays one");

	/* version.txt */
	DWORD n = GetTempPathW(MAX_PATH - 60, vm_dir);
	wsprintfW(vm_dir + n, L"ronfix-vm-%lu\\", GetCurrentProcessId());
	CreateDirectoryW(vm_dir, NULL);
	wsprintfW(p, L"%sronfix", vm_dir);
	CreateDirectoryW(p, NULL);
	WCHAR name[32];
	check(vm_read_version(name) == 0 && !name[0], "version.txt: missing = no release, no button");
	check(vt_version("30 2.6\r\n", 30, L"2.6") && vt_version("98 2.6-menu\r\n", 98, L"2.6-menu") && vt_version("30", 30, L"30"), "version.txt: number and name; without a name the number is the name");
	check(vt_version("", 0, L"") && vt_version("abc 2.6", 0, L"abc") && vt_version("31 2%s\"/><X", 31, L"2"), "version.txt: nothing in it gets into the menu's page or the version line's format");
	check(vt_version("7 aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", 7, L"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"), "version.txt: an endless name is cut");
	check(vm_seen_release(0) == 0 && vm_seen_release(30) == 30 && vm_seen_release(0) == 30, "the release seen last is remembered");
	check(vm_kept(L"Told", 0) == 0 && vm_kept(L"Told", 40) == 40 && vm_kept(L"Told", 0) == 40 && vm_seen_release(0) == 30, "the version a player with updates off was told about is remembered beside it");

	/* the test copies of the game stay offline: with updates off only Steam's folder of the game, or a feed of its own, is looked for */
	char ia[MAX_PATH + 60];
	wsprintfA(ia, "%lsronfix\\look.ini", vm_dir);
	WritePrivateProfileStringA("update", "Enabled", "0", ia);
	check(vm_may_look(L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\Rise of Nations\\", ia) && vm_may_look(L"d:\\games\\SteamApps\\Common\\RoN\\", ia),
	      "updates off: IRoN looks in Steam's folder of the game");
	check(!vm_may_look(L"C:\\Users\\x\\Documents\\Projects\\dist\\rooms\\pc1\\", ia) && !vm_may_look(L"C:\\steamapps\\pc1\\", ia) && !vm_may_look(L"", ia), "updates off: a test copy elsewhere stays offline");
	WritePrivateProfileStringA("update", "Url", "http://127.0.0.1:9/", ia);
	check(vm_may_look(L"C:\\Users\\x\\dist\\rooms\\pc1\\", ia), "updates off: a copy with a feed of its own can try it");
	WritePrivateProfileStringA("update", "Menu", "0", ia);
	vm_look = vm_busy = 0;
	vm_init(ia);
	check(!vm_on && !vm_look && !vm_busy, "updates off and no button (Menu=0): nothing is asked, also in a folder where IRoN would look");
	DeleteFileA(ia);

	/* the menu's page */
	static const char page[] = "<TOPMENU>\r\n<BUTTON name=\"options_menu\" title=\"other\"/>\r\n<MAINMENU name=\"Main Menu\">\r\n"
	                           "        <BUTTON name=\"options_menu\" title=\"Tools &amp; Extras\" width=\"454\" height=\"35\"/>\r\n"
	                           "        <BUTTON name=\"quit\" title=\"Exit\"/>\r\n</MAINMENU>";
	DWORD on = 0;
	char *o = vm_xml_make(page, sizeof page - 1, L"2.6", &on);
	int at = o ? uis_find(o, on, "ronfix_version") : -1;
	check(o && at > uis_find(o, on, "Extras\" width=\"454\"") && at < uis_find(o, on, "name=\"quit\"") && at > uis_find(o, on, "<MAINMENU ") &&
	          uis_find(o, on, "title=\"IRoN 2.6\"") > 0,
	      "menu page: the button stands in the main menu, between the extras and the exit");
	check(o && !vm_xml_make(o, on, L"2.6", &on), "menu page: a page that has the button already gets no second one");
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	check(!vm_xml_make("<MAINMENU name=\"x\"><BUTTON name=\"quit\"/></MAINMENU>", 51, L"2.6", &on), "menu page: another layout than the game's is left alone");
	DWORD sp[8] = { 0, (DWORD)L"C:\\Games\\RoN\\Data\\topmenu.xml", GENERIC_READ };
	int (*next_was)(DWORD *) = vm_cf_next;
	vm_cf_next = 0, vm_xml[0] = 0;
	int none = vm_cf(sp);
	lstrcpyW(vm_xml, L"C:\\ours.xml");
	int one = vm_cf(sp);
	DWORD got = sp[1];
	sp[1] = (DWORD)L".\\Data\\setupwin.xml";
	int two = vm_cf(sp);
	sp[1] = (DWORD)L"Data\\topmenu.xml", sp[2] = GENERIC_READ | GENERIC_WRITE;
	int three = vm_cf(sp);
	check(!none && one && got == (DWORD)vm_xml && !two && !three, "menu page: the game reads our copy; other files, and writing, stay as they are");

	static const WCHAR *const left[] = { L"ronfix\\version.txt", L"ronfix\\update-state.ini", L"ronfix", L"" };
	for (int i = 0; i < 4; i++) {
		wsprintfW(p, L"%s%s", vm_dir, left[i]);
		if (!DeleteFileW(p))
			RemoveDirectoryW(p);
	}
	vm_xml[0] = vm_dir[0] = 0, vm_cf_next = next_was;
	vt_state(0, L"", 0, L"", 0, 0, 0, "", 0, 0);
}
