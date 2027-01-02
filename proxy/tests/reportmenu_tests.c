/* Unit tests for reportmenu.c ("Report a problem" in the game's menus): its button's page and text, the question after a crash and that it comes
 * once, the match menu's line. Included by thunk_test.c. How it looks and what a click does is tested in a private copy of the game:
 * tools/menu/menutest.py. */

static int rmt_codes[4], rmt_n, rmt_made, rmt_freed;
static WCHAR rmt_texts[4][40];
static void *THISCALL rmt_ctor(void *ref, const wchar_t *text, int unused)
{
	(void)unused;
	*(const wchar_t **)ref = text;
	rmt_made++;
	return ref;
}
static void THISCALL rmt_free(void *ref) { *(const wchar_t **)ref = L"freed", rmt_freed++; }
static void THISCALL rmt_item(void *menu, int code, const void *text, const void *name)
{
	(void)menu, (void)name;
	if (rmt_n < 4)
		rmt_codes[rmt_n] = code, lstrcpynW(rmt_texts[rmt_n], *(const wchar_t *const *)text, 40);
	rmt_n++;
}
static int rmt_ended;
static void THISCALL rmt_end(void *menu) { (void)menu, rmt_ended++; }
/* local time -> what Windows' list holds */
static ULONGLONG rmt_when(int y, int mo, int d, int h, int mi)
{
	SYSTEMTIME t = { (WORD)y, (WORD)mo, 0, (WORD)d, (WORD)h, (WORD)mi, 5, 0 }, u;
	FILETIME f;
	TzSpecificLocalTimeToSystemTime(NULL, &t, &u);
	SystemTimeToFileTime(&u, &f);
	return (ULONGLONG)f.dwHighDateTime << 32 | f.dwLowDateTime;
}
static int rmt_question(int hang, ULONGLONG when, const WCHAR *want)
{
	static struct rm_crash c;
	SYSTEMTIME now = { 2026, 12, 5, 25, 21, 40, 0, 0 };
	WCHAR text[300], line[VM_LINE + 4];
	c.hang = hang, c.when = when;
	rm_question(&c, &now, text);
	vm_line_of(text, line);
	return vt_lines(text) >= 2 && !lstrcmpW(line + 2, want);
}

static void test_reportmenu(void)
{
	WCHAR p[MAX_PATH + 40];

	/* the main menu's page: after the update button's */
	static const char page[] = "<MAINMENU name=\"Main Menu\">\r\n        <BUTTON name=\"options_menu\" title=\"Tools\" width=\"454\" height=\"35\"/>\r\n"
	                           "        <BUTTON name=\"quit\" title=\"Exit\"/>\r\n</MAINMENU>";
	DWORD on = 0, rn = 0;
	char *o = vm_xml_make(page, sizeof page - 1, L"2.6", &on), *with = o ? rm_xml_make(o, on, &rn) : 0;
	int at = with ? uis_find(with, rn, "ronfix_report") : -1;
	check(with && at > uis_find(with, rn, "title=\"IRoN 2.6\"") && at < uis_find(with, rn, "name=\"quit\"") && uis_find(with, rn, "title=\"Report a problem\"") > at,
	      "report button: it stands under the update button, above the exit");
	check(with && !rm_xml_make(with, rn, &rn), "report button: a page that has it gets no second one");
	check(!rm_xml_make(page, sizeof page - 1, &rn), "report button: none without the update button's line to stand under");
	if (o)
		HeapFree(GetProcessHeap(), 0, o);
	if (with)
		HeapFree(GetProcessHeap(), 0, with);

	/* its text */
	int page_was = rm_page_on, vm_asked_was = vm_asked;
	rm_page_on = 1, rm_marked = 0;
	int quiet = !rm_label(RM_TEXT) && !rm_label(L"Single Player") && !rm_label(L"");
	const WCHAR *back = rm_label(RM_TEXT_MARKED);
	rm_marked = 1;
	const WCHAR *mark = rm_label(RM_TEXT);
	check(quiet && back && !lstrcmpW(back, RM_TEXT) && mark && !lstrcmpW(mark, RM_TEXT_MARKED) && !rm_label(RM_TEXT_MARKED) && !rm_label(L"Exit"),
	      "report button: after a mark it says so; no other button's text is touched");
	rm_page_on = 0;
	check(!rm_label(RM_TEXT) && !rm_click(RM_BUTTON) && !rm_round(1000) && !rm_waits(1000), "report button: switched off, nothing happens");
	rm_page_on = 1, rm_marked = 0;
	check(!rm_click(L"quit") && !rm_click(L"ronfix_version"), "report button: other buttons' clicks stay theirs");

	/* what is kept between two starts */
	DWORD n = GetTempPathW(MAX_PATH - 60, vm_dir);
	wsprintfW(vm_dir + n, L"ronfix-rm-%lu\\", GetCurrentProcessId());
	CreateDirectoryW(vm_dir, NULL);
	check(!rm_ask_once(500), "question: where it cannot be noted there is none");
	wsprintfW(p, L"%sronfix", vm_dir);
	CreateDirectoryW(p, NULL);
	/* the switch: without the key as this version ships it (report_on.h), and the player's own choice counts */
	char cfg[MAX_PATH + 40];
	int en_was = rm_enabled, en[3];
	wsprintfA(cfg, "%Snone.ini", vm_dir);
	rm_read(cfg), en[0] = rm_enabled;
	WritePrivateProfileStringA("report", "Enabled", "1", cfg);
	rm_read(cfg), en[1] = rm_enabled;
	WritePrivateProfileStringA("report", "Enabled", "0", cfg);
	rm_read(cfg), en[2] = rm_enabled;
	DeleteFileA(cfg), rm_enabled = en_was;
	check(en[0] == REPORT_SHIPPED && en[1] == 1 && en[2] == 0, "report button: a ronfix.ini without its key gets what this version ships, one with it what it says");
	check(rm_run(4711) == 0 && rm_run(4712) == 4711 && rm_run(4713) == 4712, "question: every start knows the one before it");
	ULONGLONG a = rmt_when(2026, 12, 25, 21, 7), b = rmt_when(2026, 12, 25, 21, 9);
	check(rm_ask_once(a) && !rm_ask_once(a) && !rm_ask_once(a - 1) && rm_ask_once(b) && !rm_ask_once(a) && !rm_ask_once(0), "question: once for each crash, never again for an old one");
	check(rm_run(1) == 4713 && rm_asked() == b, "question: the two notes do not disturb each other");

	/* when it may come, and what waits for it */
	rm_look = RM_LOOKING, rm_look_at = 5000;
	int waits = rm_waits(5000 + RM_LOOK_MS - 1), ends = !rm_waits(5000 + RM_LOOK_MS);
	rm_look = RM_NOTHING;
	int free_now = !rm_waits(5001);
	rm_look = RM_CRASHED;
	check(waits && ends && free_now && rm_waits(5001), "question: the update box waits for it, but not for ever");
	vm_asked = 1, rm_got.when = rmt_when(2026, 12, 25, 22, 0);
	check(!rm_round(6000) && rm_look == RM_NOTHING && rm_asked() == b, "question: none when the update box was there already in this start");
	rm_look = RM_CRASHED, vm_asked = 0, rm_got.when = b;
	check(!rm_round(6000) && rm_look == RM_NOTHING, "question: none about a crash that was asked about");
	rm_look = RM_NOT_YET, rm_last_run = 0;
	check(!rm_round(7000) && rm_look == RM_NOTHING, "question: nothing to look for when no start before this one is known");

	/* its words */
	check(rmt_question(0, a, L"The game crashed today at 21:07."), "question: a crash of today");
	check(rmt_question(0, rmt_when(2026, 12, 9, 7, 5), L"The game crashed on 9 December at 7:05."), "question: a crash of another day");
	check(rmt_question(1, a, L"The game froze today at 21:07."), "question: a freeze");

	/* the app is not there: no order stays behind */
	wsprintfW(p, L"%sronfix\\report.txt", vm_dir);
	check(!rm_open("menu") && GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES, "report button: without the app nothing is left lying about");

	/* the menu of a match */
	ls_ctor_fn ctor_was = ls_ctor;
	ls_free_fn free_was = ls_free;
	void *add_was = rm_add_orig, *end_was = rm_end_orig;
	const wchar_t *text = L"Return", *name = L"cancel";
	static unsigned char menu[MM_CHOSEN + 8];
	ls_ctor = rmt_ctor, ls_free = rmt_free, rm_add_orig = (void *)rmt_item, rm_end_orig = (void *)rmt_end;
	rm_add(menu, 9, &text, &name);
	check(rmt_n == 2 && rmt_codes[0] == RM_ITEM && !lstrcmpW(rmt_texts[0], RM_TEXT) && rmt_codes[1] == 9 && !lstrcmpW(rmt_texts[1], L"Return") && rmt_made == 2 && rmt_freed == 2,
	      "match menu: our line comes right above the last one, which stays as it was");
	rm_marked = 0, *(int *)(menu + MM_CHOSEN) = 9;
	rm_end(menu);
	*(int *)(menu + MM_CHOSEN) = -1;
	rm_end(menu);
	check(rmt_ended == 2 && !rm_marked, "match menu: another choice, or none, marks nothing");
	ls_ctor = ctor_was, ls_free = free_was, rm_add_orig = add_was, rm_end_orig = end_was;

	static const WCHAR *const left[] = { L"ronfix\\update-state.ini", L"ronfix", L"" };
	for (int i = 0; i < 3; i++) {
		wsprintfW(p, L"%s%s", vm_dir, left[i]);
		if (!DeleteFileW(p))
			RemoveDirectoryW(p);
	}
	vm_dir[0] = 0, rm_page_on = page_was, rm_marked = 0, vm_asked = vm_asked_was, rm_look = RM_NOT_YET;
}
