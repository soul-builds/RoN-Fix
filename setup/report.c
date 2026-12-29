/* ------------------------------------------------------------------ "Report a problem" (IRoN 2.6)
 * The window in which a player tells what went wrong. It opens
 *   - from this app's main window ("Report a problem..."),
 *   - from the game's main menu, and from its question after a crash: the game (proxy/reportmenu.c) writes ronfix\report.txt ("menu", "mark" or
 *     "crash") and has Windows open this app; an order older than two minutes counts for nothing,
 *   - with --report,
 *   - after "Restore original game", when the player says yes to telling us why.
 * What goes into a report, how it is kept and sent: proxy/report.h. Nothing goes out without a click on Send.
 * Included by setup.c. The setup's tests see the first part, without the window. */
static WCHAR gdir[MAX_PATH], ini[MAX_PATH]; /* for proxy/report.h: the game folder with a '\\' at its end, its ronfix.ini */
static HANDLE ulog = INVALID_HANDLE_VALUE;
#ifdef SETUP_TEST /* the tests use a part of it; all of report.h is tested with the updater */
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#endif
#include "../proxy/ronfix_util.h"
#include "../proxy/upload.h"
#include "../proxy/crashlist.c"
#include "../proxy/report.h"
#include "../proxy/report_on.h"

static struct rp_log rep_log;
static struct cl_list rep_crashes;
static char rep_pc[1600];

/* the report is about the game in dir */
static void rep_dir(const WCHAR *dir)
{
	wjoin(gdir, MAX_PATH, dir, L"\\", 0);
	wjoin(ini, MAX_PATH, gdir, L"ronfix.ini", 0);
}

/* one text value from the registry (HKLM), as UTF-8 */
static int rep_reg(const WCHAR *key, const WCHAR *name, char *o, int cap)
{
	WCHAR v[200];
	DWORD n = sizeof v - sizeof(WCHAR);
	o[0] = 0;
	if (RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, NULL, v, &n) != ERROR_SUCCESS)
		return 0;
	v[199] = 0;
	return WideCharToMultiByte(CP_UTF8, 0, v, -1, o, cap, NULL, NULL) > 1;
}
/* Windows, the graphics cards and their drivers, memory, screen: what a player would be asked first. No name of the PC or its user, no serial
 * numbers, no list of programs. */
static void rep_pc_facts(void)
{
	OSVERSIONINFOW v = { sizeof v };
	LONG(WINAPI *get)(OSVERSIONINFOW *) = (LONG(WINAPI *)(OSVERSIONINFOW *))(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
	char edition[80], shown[40], name[200], ver[80], day[40];
	int n = 0;
	const int cap = sizeof rep_pc;
	if (get)
		get(&v);
	rep_reg(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"EditionID", edition, sizeof edition);
	rep_reg(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"DisplayVersion", shown, sizeof shown);
	n += _snprintf(rep_pc + n, cap - n, "windows: %lu %s %s, build %lu\n", v.dwMajorVersion == 10 && v.dwBuildNumber >= 22000 ? 11 : v.dwMajorVersion, edition, shown, v.dwBuildNumber);
	WCHAR lit[4][128]; /* the cards a screen is connected to */
	int lits = 0;
	DISPLAY_DEVICEW dd = { sizeof dd };
	for (DWORD k = 0; k < 16 && lits < 4 && EnumDisplayDevicesW(NULL, k, &dd, 0); k++)
		if (dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
			lstrcpynW(lit[lits++], dd.DeviceString, 128);
	for (int k = 0; k < 16 && n < cap - 420; k++) {
		WCHAR key[120], w[200];
		_snwprintf(key, 120, L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}\\%04d", k);
		if (!rep_reg(key, L"DriverDesc", name, sizeof name))
			continue;
		rep_reg(key, L"DriverVersion", ver, sizeof ver);
		rep_reg(key, L"DriverDate", day, sizeof day);
		MultiByteToWideChar(CP_UTF8, 0, name, -1, w, 200);
		int on = 0;
		for (int i = 0; i < lits; i++)
			on |= !lstrcmpW(lit[i], w);
		n += _snprintf(rep_pc + n, cap - n, "graphics: %s, driver %s of %s%s\n", name, ver, day, on ? ", has a screen" : "");
	}
	MEMORYSTATUSEX m = { sizeof m };
	if (GlobalMemoryStatusEx(&m))
		n += _snprintf(rep_pc + n, cap - n, "memory: %lu MB, %lu MB free now\n", (DWORD)(m.ullTotalPhys >> 20), (DWORD)(m.ullAvailPhys >> 20));
	DEVMODEW d = { .dmSize = sizeof d };
	if (EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &d))
		n += _snprintf(rep_pc + n, cap - n, "screen: %lu x %lu, %lu Hz, %d in all\n", d.dmPelsWidth, d.dmPelsHeight, d.dmDisplayFrequency, GetSystemMetrics(SM_CMONITORS));
	rep_pc[cap - 1] = 0;
}
#ifdef SETUP_TEST
#pragma clang diagnostic pop
#endif

/* what the game's order next to this app says; 0 = none, or an old one. It is taken away. */
static int report_order(const WCHAR *self, char *word, int cap)
{
	WCHAR p[MAX_PATH];
	DWORD got = 0;
	FILETIME made, now;
	word[0] = 0;
	lstrcpynW(p, self, MAX_PATH - 16);
	WCHAR *e = wcsrchr(p, '\\');
	if (!e)
		return 0;
	lstrcpyW(e + 1, L"report.txt");
	HANDLE f = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (f == INVALID_HANDLE_VALUE)
		return 0;
	ReadFile(f, word, (DWORD)cap - 1, &got, NULL);
	word[got] = 0;
	GetFileTime(f, NULL, NULL, &made);
	CloseHandle(f);
	DeleteFileW(p);
	GetSystemTimeAsFileTime(&now);
	ULONGLONG age = ((ULONGLONG)now.dwHighDateTime << 32 | now.dwLowDateTime) - ((ULONGLONG)made.dwHighDateTime << 32 | made.dwLowDateTime);
	for (char *c = word; *c; c++)
		if (*c == '\r' || *c == '\n' || *c == ' ')
			*c = 0;
	return age < 120ull * 10000000 && (!strcmp(word, "menu") || !strcmp(word, "mark") || !strcmp(word, "crash"));
}

/* may the game's menus and Restore ask? ([report] Enabled=0: only this app's button is there) */
static int report_asked(const WCHAR *dir)
{
	WCHAR p[MAX_PATH];
	return path(p, dir, L"ronfix.ini") && GetPrivateProfileIntW(L"report", L"Enabled", REPORT_SHIPPED, p) != 0;
}
/* does this app have its button and its window? As long as reports are not out only a test version does (report_on.h) */
static __attribute__((unused)) int report_there(const WCHAR *dir) { return REPORT_SHIPPED || report_asked(dir); }

/* the clear sentence for each way it can end */
static void report_words(enum rp_sent r, int kept, WCHAR *t, int cap)
{
	const WCHAR *what = r == RP_NO_NET ? L"IRoN's server could not be reached. Is this PC online?"
	                  : r == RP_ENOUGH ? L"IRoN's server takes no more reports today."
	                  : r == RP_REFUSED ? L"IRoN's server could not read this report, so sending it again would not help."
	                                    : L"IRoN's server could not take the report right now.";
	const WCHAR *then = r == RP_REFUSED ? kept ? L"It stays on your PC, in the game's folder under ronfix\\reports." : L"Please write to us where you got IRoN from."
	                  : kept ? L"Nothing is lost: your report is kept on this PC. Open \"Report a problem\" again later, and one click sends it."
	                         : L"The report could not be saved either (is the disk full?). Your text stays in the window: please press Send again later.";
	_snwprintf(t, cap, L"%ls\n\n%ls", what, then);
	t[cap - 1] = 0;
}

#ifndef SETUP_TEST
#define REPORT_TITLE L"IRoN: report a problem"
enum { ID_RP_KIND = 60, ID_RP_WHEN, ID_RP_SAID, ID_RP_SHOW, ID_RP_SEND, ID_RP_KEPT, ID_RP_NOTE, ID_RP_TEXT };
#define WM_RP_SENT (WM_APP + 2) /* wParam: enum rp_sent, lParam: the number */

static HWND h_rp_kind, h_rp_when, h_rp_said, h_rp_send, h_rp_kept, h_rp_note, h_rp_show, h_rp_wait;
static const char *rep_from;  /* menu, app, crash, restore */
static const char *rep_order; /* what the game asked for: menu, mark, crash */
static int rep_release;
static volatile LONG rep_busy; /* a report is on its way */
static struct { char key8[33]; WCHAR key[40]; int kept, old; } rep_job; /* old: the ones that wait, not the one in the window */

static int S(int v);
static HWND ctl(HWND p, const WCHAR *cls, const WCHAR *text, DWORD style, int x, int y, int w, int h, int id, HFONT f);
static HFONT font, bold;

static DWORD WINAPI rep_thread(void *w)
{
	int number = 0;
	enum rp_sent r;
	if (rep_job.old) { /* all that wait, as long as it works */
		WCHAR key[40];
		int n;
		r = RP_SENT;
		while (r == RP_SENT && rp_waiting(key))
			if ((r = rp_send_kept(key, &n)) == RP_SENT)
				number = n;
	} else {
		r = rp_post(up_buf, up_len, &number);
		if (rep_job.kept)
			rp_done(rep_job.key, r, number);
	}
	InterlockedExchange(&rep_busy, 0);
	PostMessageW((HWND)w, WM_RP_SENT, r, number);
	return 0;
}
static int rep_go(HWND d, int old)
{
	rep_job.old = old;
	InterlockedExchange(&rep_busy, 1);
	HANDLE t = CreateThread(NULL, 0, rep_thread, d, 0, NULL);
	if (!t) {
		InterlockedExchange(&rep_busy, 0);
		return 0;
	}
	CloseHandle(t);
	SetWindowTextW(h_rp_note, old ? L"Sending the report that was kept..." : L"Sending...");
	EnableWindow(h_rp_send, FALSE);
	EnableWindow(h_rp_kept, FALSE);
	return 1;
}

/* the report as the window stands now, into up_buf. 0 = no memory */
static int rep_make(int *missing)
{
	static WCHAR said[RP_SAID + 1];
	int kind = (int)SendMessageW(h_rp_kind, CB_GETCURSEL, 0, 0), when = (int)SendMessageW(h_rp_when, CB_GETCURSEL, 0, 0);
	struct rp_ask a = { kind < 0 ? RP_OTHER : (enum rp_kind)kind, rep_from, when >= 0 && when < rep_log.ms ? &rep_log.m[rp_row(&rep_log, when)] : 0, said, rep_pc, &rep_crashes, rep_release, "" };
	GetWindowTextW(h_rp_said, said, RP_SAID + 1);
	if (!rp_new_key(a.key))
		return 0;
	copy(rep_job.key8, a.key, sizeof rep_job.key8);
	widen(a.key, rep_job.key, 40);
	return rp_build(&rep_log, &a, missing);
}

/* the exact text */
static INT_PTR CALLBACK rep_text_proc(HWND d, UINT m, WPARAM wp, LPARAM lp)
{
	static HFONT fixed;
	switch (m) {
	case WM_INITDIALOG: {
		RECT r = { 0, 0, S(760), S(520) }, o;
		SetWindowTextW(d, L"IRoN: the exact text of your report");
		AdjustWindowRectEx(&r, (DWORD)GetWindowLongW(d, GWL_STYLE), FALSE, (DWORD)GetWindowLongW(d, GWL_EXSTYLE));
		GetWindowRect(GetParent(d), &o);
		int cw = r.right - r.left, ch = r.bottom - r.top;
		SetWindowPos(d, NULL, max(0, (o.left + o.right - cw) / 2), max(0, (o.top + o.bottom - ch) / 2), cw, ch, SWP_NOZORDER);
		ctl(d, L"STATIC", L"This is what your PC sends when you press Send. The lines that begin with \"id\" are names and IDs that occur in the logs: IRoN's "
		                  L"server replaces them with codes everywhere, stores only the codes, and forgets the list.",
		    0, 16, 12, 728, 36, 0, font);
		HWND e = ctl(d, L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_AUTOHSCROLL | WS_VSCROLL | WS_HSCROLL | WS_BORDER | WS_TABSTOP, 16, 54, 728, 414, ID_RP_TEXT, font);
		ctl(d, L"BUTTON", L"Close", BS_DEFPUSHBUTTON | WS_TABSTOP, 644, 478, 100, 30, IDCANCEL, font);
		if (!fixed)
			fixed = CreateFontW(-S(12), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");
		SendMessageW(e, WM_SETFONT, (WPARAM)fixed, FALSE);
		SendMessageW(e, EM_SETLIMITTEXT, 0x7ffffffe, 0);
		/* the edit control wants "\r\n" everywhere */
		WCHAR *t = HeapAlloc(GetProcessHeap(), 0, (2 * (SIZE_T)up_len + 1) * sizeof(WCHAR)), *u = t ? t + up_len : 0;
		int n = t ? MultiByteToWideChar(CP_UTF8, 0, up_buf, (int)up_len, u, (int)up_len) : 0, k = 0;
		WCHAR *o2 = t ? HeapAlloc(GetProcessHeap(), 0, (2 * (SIZE_T)n + 1) * sizeof(WCHAR)) : 0;
		for (int i = 0; o2 && i < n; i++) {
			if (u[i] == '\n' && (!i || u[i - 1] != '\r'))
				o2[k++] = '\r';
			o2[k++] = u[i] ? u[i] : ' ';
		}
		if (o2) {
			o2[k] = 0;
			SetWindowTextW(e, o2);
			HeapFree(GetProcessHeap(), 0, o2);
		}
		if (t)
			HeapFree(GetProcessHeap(), 0, t);
		SetFocus(e);
		SendMessageW(e, EM_SETSEL, 0, 0);
		return FALSE;
	}
	case WM_COMMAND:
		if (LOWORD(wp) == IDCANCEL || LOWORD(wp) == IDOK)
			EndDialog(d, 0);
		return TRUE;
	case WM_CTLCOLORDLG:
		return (INT_PTR)GetSysColorBrush(COLOR_WINDOW);
	case WM_CTLCOLORSTATIC:
		SetBkMode((HDC)wp, TRANSPARENT);
		return (INT_PTR)GetSysColorBrush(COLOR_WINDOW);
	}
	(void)lp;
	return FALSE;
}
static INT_PTR rep_dialog(HWND owner, DLGPROC proc, DWORD ex)
{
	static struct {
		DLGTEMPLATE t;
		WORD menu, cls, title;
	} __attribute__((aligned(4))) tpl;
	tpl.t.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
	tpl.t.dwExtendedStyle = ex;
	tpl.t.cx = 300, tpl.t.cy = 200;
	return DialogBoxIndirectParamW(GetModuleHandleW(NULL), &tpl.t, owner, proc, 0);
}

/* "your report has number 42", with a button that copies it and leaves the box open */
static HRESULT CALLBACK rep_thanks_proc(HWND w, UINT m, WPARAM wp, LPARAM lp, LONG_PTR number)
{
	WCHAR t[80];
	(void)lp;
	if (m != TDN_BUTTON_CLICKED || wp != 100)
		return S_OK;
	_snwprintf(t, 80, L"IRoN report %d", (int)number);
	SIZE_T n = (lstrlenW(t) + 1) * sizeof(WCHAR);
	HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, n);
	if (g && OpenClipboard(w)) {
		memcpy(GlobalLock(g), t, n);
		GlobalUnlock(g);
		EmptyClipboard();
		if (SetClipboardData(CF_UNICODETEXT, g)) {
			g = NULL;
			SendMessageW(w, TDM_SET_ELEMENT_TEXT, TDE_FOOTER, (LPARAM)L"Copied.");
		}
		CloseClipboard();
	}
	if (g)
		GlobalFree(g);
	return S_FALSE;
}
static void rep_thanks(HWND w, int number)
{
	WCHAR head[80];
	TASKDIALOG_BUTTON b[2] = { { 100, L"Copy the number" }, { IDCANCEL, L"Close" } };
	TASKDIALOGCONFIG c = { sizeof c };
	_snwprintf(head, 80, L"Thank you. Your report has number %d.", number);
	c.hwndParent = w;
	c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION;
	c.pszWindowTitle = L"IRoN";
	c.pszMainInstruction = head;
	c.pszContent = L"If you talk to us about it, give us this number: then we know which report is yours. Without it nobody can tell.";
	c.pszFooter = L"Reports are deleted after 180 days, or sooner when you ask us to: we only need the number.";
	c.pButtons = b, c.cButtons = 2, c.nDefaultButton = IDCANCEL;
	c.pfCallback = rep_thanks_proc, c.lpCallbackData = number;
	if (FAILED(TaskDialogIndirect(&c, NULL, NULL, NULL)))
		MessageBoxW(w, head, L"IRoN", MB_OK | MB_ICONINFORMATION);
}

/* the line about reports that could not be sent before */
static void rep_waiting_line(void)
{
	WCHAR key[40], t[120];
	int n = rp_waiting(key);
	_snwprintf(t, 120, n == 1 ? L"An earlier report could not be sent yet." : L"%d earlier reports could not be sent yet.", n);
	SetWindowTextW(h_rp_wait, t);
	ShowWindow(h_rp_wait, n ? SW_SHOW : SW_HIDE);
	ShowWindow(h_rp_kept, n ? SW_SHOW : SW_HIDE);
	EnableWindow(h_rp_kept, n && !rep_busy);
}

static void rep_init(HWND d)
{
	static const WCHAR *const kinds[RP_KINDS] = { L"Lag: the game stutters, or waits for players", L"Crash: the game closed by itself", L"Freeze: the game stopped answering",
		                                          L"Out of sync: the game said so, or players saw different things", L"Something else" };
	SYSTEMTIME now;
	RECT r = { 0, 0, S(560), S(500) }, o;
	SetWindowTextW(d, REPORT_TITLE);
	AdjustWindowRectEx(&r, (DWORD)GetWindowLongW(d, GWL_STYLE), FALSE, (DWORD)GetWindowLongW(d, GWL_EXSTYLE));
	if (!GetParent(d) || !GetWindowRect(GetParent(d), &o))
		SystemParametersInfoW(SPI_GETWORKAREA, 0, &o, 0);
	int cw = r.right - r.left, ch = r.bottom - r.top;
	SetWindowPos(d, NULL, max(0, (o.left + o.right - cw) / 2), max(0, (o.top + o.bottom - ch) / 2), cw, ch, SWP_NOZORDER);
	HICON ic = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1));
	SendMessageW(d, WM_SETICON, ICON_BIG, (LPARAM)ic);
	SendMessageW(d, WM_SETICON, ICON_SMALL, (LPARAM)ic);

	int gone = !strcmp(rep_from, "restore");
	ctl(d, L"STATIC", gone ? L"Why did you take IRoN out?" : L"Report a problem", 0, 20, 14, 520, 26, 0, bold);
	ctl(d, L"STATIC", L"Nothing is sent until you press Send.", 0, 20, 42, 520, 18, 0, font);
	ctl(d, L"STATIC", L"What happened?", 0, 20, 72, 110, 18, 0, font);
	h_rp_kind = ctl(d, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 130, 68, 410, 300, ID_RP_KIND, font);
	for (int k = 0; k < RP_KINDS; k++)
		SendMessageW(h_rp_kind, CB_ADDSTRING, 0, (LPARAM)kinds[k]);
	ctl(d, L"STATIC", L"When?", 0, 20, 104, 110, 18, 0, font);
	h_rp_when = ctl(d, L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, 130, 100, 410, 300, ID_RP_WHEN, font);
	ctl(d, L"STATIC", L"What did you see? Please write no player names.", 0, 20, 136, 520, 18, 0, font);
	h_rp_said = ctl(d, L"EDIT", L"", ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL | WS_BORDER | WS_TABSTOP, 20, 156, 520, 92, ID_RP_SAID, font);
	SendMessageW(h_rp_said, EM_SETLIMITTEXT, RP_SAID, 0);
	ctl(d, L"STATIC", L"This goes with it:\r\n"
	                  L"\x2022 IRoN's own logs of that start of the game: lobbies, loading, ping and waits per player\r\n"
	                  L"\x2022 IRoN's version and settings, and the game's crashes and hangs that Windows noted\r\n"
	                  L"\x2022 your Windows version, graphics card and driver, memory and screen size\r\n"
	                  L"Player names of three letters or more and IDs become codes before anything is stored. Not sent: chat, pictures, recordings, your files, your Windows user name.",
	    0, 20, 260, 520, 96, 0, font);
	h_rp_show = ctl(d, L"BUTTON", L"Show me the exact text...", BS_PUSHBUTTON | WS_TABSTOP, 20, 362, 190, 26, ID_RP_SHOW, font);
	h_rp_note = ctl(d, L"STATIC", L"", 0, 20, 400, 520, 18, ID_RP_NOTE, font);
	h_rp_send = ctl(d, L"BUTTON", L"Send", BS_DEFPUSHBUTTON | WS_TABSTOP, 330, 424, 100, 32, ID_RP_SEND, font);
	ctl(d, L"BUTTON", L"Cancel", BS_PUSHBUTTON | WS_TABSTOP, 440, 424, 100, 32, IDCANCEL, font);
	h_rp_wait = ctl(d, L"STATIC", L"", 0, 20, 470, 400, 18, 0, font);
	h_rp_kept = ctl(d, L"BUTTON", L"Send it now", BS_PUSHBUTTON | WS_TABSTOP, 430, 466, 110, 26, ID_RP_KEPT, font);

	/* what this PC knows */
	HCURSOR was = SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_WAIT));
	ULONGLONG t = cl_now();
	cl_query(t - CL_DAYS * 86400ull * CL_SECOND, t, 0, &rep_crashes);
	rep_pc_facts();
	rp_drop(rep_log.text);
	int ok = rp_open(&rep_log, &rep_crashes);
	GetLocalTime(&now);
	for (int k = 0; k < rep_log.ms; k++) {
		WCHAR w[120];
		rp_words(&rep_log.m[rp_row(&rep_log, k)], rp_day_of(&now), w);
		SendMessageW(h_rp_when, CB_ADDSTRING, 0, (LPARAM)w);
	}
	int crash = !strcmp(rep_order, "crash"), first = rp_first(&rep_log, crash ? RP_GONE : !strcmp(rep_order, "mark") ? RP_MARK : RP_MENU);
	if (first >= 0)
		SendMessageW(h_rp_when, CB_SETCURSEL, rp_row(&rep_log, first), 0);
	else {
		SendMessageW(h_rp_when, CB_ADDSTRING, 0, (LPARAM)(!ok && rep_log.error != ERROR_FILE_NOT_FOUND ? L"IRoN's log cannot be read right now" : L"IRoN has no log of the game yet"));
		SendMessageW(h_rp_when, CB_SETCURSEL, 0, 0);
		EnableWindow(h_rp_when, FALSE);
	}
	if (crash)
		SendMessageW(h_rp_kind, CB_SETCURSEL, first >= 0 && rep_log.m[first].hang ? RP_FREEZE : RP_CRASH, 0);
	else if (gone)
		SendMessageW(h_rp_kind, CB_SETCURSEL, RP_OTHER, 0);
	SetCursor(was);
	rep_waiting_line();
	if (rep_busy) {
		SetWindowTextW(h_rp_note, L"The report before this one is still on its way...");
		EnableWindow(h_rp_send, FALSE), EnableWindow(h_rp_show, FALSE);
		SetTimer(d, 1, 500, NULL);
	}
	SetFocus(crash || gone ? h_rp_said : h_rp_kind);
	SetForegroundWindow(d);
}

static INT_PTR CALLBACK rep_proc(HWND d, UINT m, WPARAM wp, LPARAM lp)
{
	int missing = 0;
	switch (m) {
	case WM_INITDIALOG:
		rep_init(d);
		return FALSE;
	case WM_TIMER:
		if (!rep_busy) {
			KillTimer(d, 1);
			SetWindowTextW(h_rp_note, L"");
			EnableWindow(h_rp_send, TRUE), EnableWindow(h_rp_show, TRUE);
			rep_waiting_line();
		}
		return TRUE;
	case WM_COMMAND:
		switch (LOWORD(wp)) {
		case ID_RP_KIND:
			if (HIWORD(wp) == CBN_SELCHANGE && !rep_busy)
				SetWindowTextW(h_rp_note, L"");
			return TRUE;
		case ID_RP_SHOW:
			if (rep_busy)
				return TRUE;
			if (rep_make(&missing))
				rep_dialog(d, rep_text_proc, 0);
			else
				SetWindowTextW(h_rp_note, L"There is not enough memory to put the report together.");
			return TRUE;
		case ID_RP_SEND:
		case IDOK:
			if (rep_busy)
				return TRUE;
			if (SendMessageW(h_rp_kind, CB_GETCURSEL, 0, 0) < 0) {
				SetWindowTextW(h_rp_note, L"Please choose first what happened.");
				SetFocus(h_rp_kind);
				SendMessageW(h_rp_kind, CB_SHOWDROPDOWN, TRUE, 0);
				return TRUE;
			}
			if (!rep_make(&missing)) {
				SetWindowTextW(h_rp_note, L"There is not enough memory to put the report together.");
				return TRUE;
			}
			if (missing && IsWindowEnabled(h_rp_when) &&
			    MessageBoxW(d, missing & RP_NO_NAMES ? L"IRoN's logs cannot go with the report right now: the list of names in them cannot be read, so they could not be replaced with codes. "
			                                           L"Another program may be using it.\n\nSend the report without the logs?"
			                                         : L"IRoN's log cannot be read right now; another program may be using it.\n\nSend the report without it?",
			                L"IRoN", MB_YESNO | MB_ICONQUESTION) != IDYES)
				return TRUE;
			rep_job.kept = rp_keep(rep_job.key8);
			if (!rep_go(d, 0))
				SendMessageW(d, WM_RP_SENT, RP_NO_SERVER, 0);
			return TRUE;
		case ID_RP_KEPT:
			if (!rep_busy)
				rep_go(d, 1);
			return TRUE;
		case IDCANCEL: /* also while one is on its way: it is kept, or already there */
			EndDialog(d, 0);
			return TRUE;
		}
		return FALSE;
	case WM_RP_SENT: {
		WCHAR t[600];
		int old = rep_job.old;
		SetWindowTextW(h_rp_note, L"");
		EnableWindow(h_rp_send, TRUE);
		rep_waiting_line();
		if (wp == RP_SENT) {
			rep_thanks(d, (int)lp);
			if (!old)
				EndDialog(d, 1);
			return TRUE;
		}
		report_words((enum rp_sent)wp, old || rep_job.kept, t, 600);
		MessageBoxW(d, t, L"IRoN", MB_OK | MB_ICONWARNING);
		if (!old && rep_job.kept)
			EndDialog(d, 1);
		return TRUE;
	}
	case WM_CTLCOLORDLG:
		return (INT_PTR)GetSysColorBrush(COLOR_WINDOW);
	case WM_CTLCOLORSTATIC:
		SetBkMode((HDC)wp, TRANSPARENT);
		return (INT_PTR)GetSysColorBrush(COLOR_WINDOW);
	}
	return FALSE;
}

/* dir = the game's folder; from/order: see the top; release: 0 = the installed one */
static void report_window(HWND owner, const WCHAR *dir, const char *from, const char *order, int release)
{
	HWND there = FindWindowW(L"#32770", REPORT_TITLE); /* one at a time: it may be open behind the game */
	if (there) {
		if (IsIconic(there))
			ShowWindow(there, SW_RESTORE);
		SetForegroundWindow(there);
		return;
	}
	if (!rep_busy) /* one on its way still needs its folder */
		rep_dir(dir);
	ulog_open();
	rep_from = from, rep_order = order;
	rep_release = release ? release : installed_release(dir, NULL, 0);
	if (!rep_release)
		rep_release = RONFIX_RELEASE;
	rep_dialog(owner, rep_proc, owner ? 0 : WS_EX_APPWINDOW);
}
#endif /* SETUP_TEST */
