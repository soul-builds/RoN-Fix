/* The way back to the game's own menus (included by newfront.cpp before draw()). Nobody may be locked out of the game by a page of ours:
 *  - the player's choice: "The original look" at the foot of the main menu (everything back, front_looks.h), Ctrl+F8 on every page (only the menus). In the game's own menus nothing of ours is drawn:
 *    the row "New look (beta)" of its main menu is the core's (proxy/newlook.c), and as long as the look is off this file is not even loaded.
 *  - by itself, for the rest of this run: a page that fails (a fault in our code is caught in trip(), the game goes on), a picture that cannot be drawn five times, a page with nothing to click for
 *    three seconds; and on any other build of the game ours never starts (known_game()).
 * The game's windows are never changed or hidden, only covered, so without our picture everything is where it was.
 * Also here: the version line, as TopMenu::on_redraw writes it (IRoN's core puts its name behind the game's number, proxy/versionmenu.c vm_line). */
static void keep(const wchar_t *what, int v)
{
#ifdef FRONT_OFFLINE
	fprintf(told_f, "keep %ls %d\n", what, v);
#endif
	wchar_t t[12];
	if (*ini) swprintf(t, 12, L"%d", v), WritePrivateProfileStringW(L"interface", what, t, ini);
}
static void give_way(const char *why) { if (!dead) dead = dirty = true, say("front: %s: the game's own menus from now on", why); }
static bool known_game() /* the Steam build of 2024-06-20, as proxy/netproxy.c knows it */
{
#ifdef FRONT_OFFLINE
	return true;
#else
	const unsigned char *b = va(0x400000);
	const IMAGE_NT_HEADERS *n = (const IMAGE_NT_HEADERS *)(b + ((const IMAGE_DOS_HEADER *)b)->e_lfanew);
	return n->FileHeader.TimeDateStamp == 0x6674863F && n->OptionalHeader.SizeOfImage == 0xBB4000;
#endif
}
/* ---- a fault in our own code: a frame in Windows' chain of handlers, as __try would make one (this compiler has none for 32 bits). Only what nobody further in has handled comes here */
struct Guard { void *next, *handler; bool only_ours; void *land[5]; };
static Guard *guard;
static __attribute__((noinline, noreturn)) void __cdecl jump_back() { __builtin_longjmp(guard->land, 1); }
static bool our_code(const void *p) { HMODULE a = 0, b = 0; return GetModuleHandleExA(6, (LPCSTR)p, &a) && GetModuleHandleExA(6, (LPCSTR)our_code, &b) && a == b; }
static EXCEPTION_DISPOSITION __cdecl trip(EXCEPTION_RECORD *e, void *at, CONTEXT *c, void *)
{
	Guard *g_ = (Guard *)at;
	if ((e->ExceptionFlags & 0x66) || e->ExceptionCode < 0xC0000000 || g_ != guard || (g_->only_ours && !our_code(e->ExceptionAddress))) return ExceptionContinueSearch; /* a fault of the game's own stays the game's */
	HMODULE m = 0;
	GetModuleHandleExA(6, (LPCSTR)e->ExceptionAddress, &m), say("front: fault %08lX at %X of the module at %X", e->ExceptionCode, (unsigned)((char *)e->ExceptionAddress - (char *)m), (unsigned)m);
	c->Eip = (DWORD)jump_back, c->Esp = ((c->Esp - 64) & ~15u) - 4;
	return ExceptionContinueExecution;
}
static void *chain(void *put, bool set) { void *was; __asm__ volatile("movl %%fs:0, %0" : "=r"(was)); if (set) __asm__ volatile("movl %0, %%fs:0" : : "r"(put) : "memory"); return was; }
template <class F> static __attribute__((noinline)) bool guarded(bool only_ours, F f) /* false: it failed, and ours gives way */
{
	Guard here_, *volatile was = guard;
	here_.handler = (void *)trip, here_.only_ours = only_ours, here_.next = chain(0, false);
	guard = &here_;
	if (__builtin_setjmp(here_.land)) { Guard *me_ = guard; chain(me_->next, true), guard = was, give_way("a page failed"); return false; }
	chain(&here_, true);
	f();
	chain(here_.next, true), guard = was;
	return true;
}
/* ---- the switch */
static void go_classic(bool on) { size_ask(-2), classic = on, visit = false, wanted_way = 0, wanted_map = -1, open_id[0] = focus[0] = back_to[0] = held[0] = hover[0] = 0, overlay = 0, dirty = true, keep(L"New", !on); }
static void blind() { static DWORD since; if (nareas || pop || !ours()) since = 0; else if (!since) since = tick_now(); else if (GetTickCount() - since > 3000) give_way("a page with nothing to click"); }
/* ---- the foot of the main menu */
static bool version_line(wchar_t *o, int max)
{
	const unsigned char *p = va(0x59CBD5);
	o[0] = 0;
	if (p[0] != 0x68 || memcmp(p - 19, "\xF2\x0F\x10\x05", 4)) return false; /* movsd xmm0,[the number] ... push the format */
	const wchar_t *f = *(const wchar_t **)(p + 1);
	if (!f || IsBadReadPtr(f, 10) || wcsncmp(f, L"%.2f", 4)) return false;
	wchar_t n[16];
	const double v = *(const double *)va(0xB695B8);
	if (!(v > 0 && v < 1000)) return false;
	swprintf(n, 16, L"%.2f", v);
	const wchar_t *more = f + 4;
	while (*more == ' ') more++;
	if (wcsncmp(more, L"IRoN", 4)) more = L""; /* "Update to ..." belongs to the button alone */
	_snwprintf(o, max - 1, *more ? L"Rise of Nations %ls,  %ls" : L"Rise of Nations %ls", n, more), o[max - 1] = 0;
	return true;
}
