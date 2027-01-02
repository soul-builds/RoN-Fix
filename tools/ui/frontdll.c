/* ronfix-front.dll: the new menus (newfront.cpp) as a file players can have. The core loads it from ronfix\front when the game has a window (proxy/frontload.c)
 * and calls ronfix_front_start on a thread of its own. This file is only the frame around the pages: it finds the game's swap chain, draws before every picture is
 * shown, and hears the window's messages first. Nothing of the game's code is written to; one entry of the swap chain's table of functions is, and the window's own
 * procedure. The test tool has the same two (uiprobe.c) with its experiments around them.
 * Whatever is not as expected here: nothing is hooked, and the game has its own menus. */
#define COBJMACROS
#define GL_STAMP 0x667485A4u
#define GL_SIZE 0x116000u
#include <windows.h>
#include <d3d11.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

int front_present(IDXGISwapChain *), front_message(HWND, UINT, WPARAM, LPARAM), front_begin(int unless_set), front_open(int how, HWND), front_drawn(void);

static void(__cdecl *tell)(const char *);
void say(const char *f, ...) /* a line in ronfix-net.log; a fault that repeats must not fill it */
{
	static LONG lines;
	char t[600];
	va_list a;
	if (!tell || InterlockedIncrement(&lines) > 60) return;
	va_start(a, f), vsnprintf(t, sizeof t, f, a), va_end(a);
	tell(!strncmp(t, "front: ", 7) ? t + 7 : t);
}
static HRESULT(WINAPI *present_old)(IDXGISwapChain *, UINT, UINT);
static WNDPROC proc_old;
static HWND win;
static HRESULT WINAPI present_new(IDXGISwapChain *s, UINT every, UINT flags)
{
	if (!(flags & DXGI_PRESENT_TEST)) front_present(s);
	return present_old(s, every, flags);
}
static LRESULT CALLBACK proc_new(HWND h, UINT m, WPARAM w, LPARAM l) { return front_message(h, m, w, l) ? 0 : CallWindowProcW(proc_old, h, m, w, l); }
static int hook_present(void) /* d3dgl.dll's own object holds the swap chain at +0x508; only a table that lies in Windows' dxgi.dll is taken for one */
{
	unsigned char *gl = (unsigned char *)GetModuleHandleA("d3dgl.dll"), *sys;
	IDXGISwapChain *sc;
	HMODULE m = 0;
	DWORD o;
	if (!gl || !(sys = *(unsigned char **)(gl + 0xFB3A0)) || IsBadReadPtr(sys, 0x50C) || !(sc = *(IDXGISwapChain **)(sys + 0x508)) || IsBadReadPtr(sc, 4) ||
	    !GetModuleHandleExA(6, *(LPCSTR *)sc, &m) || m != GetModuleHandleA("dxgi.dll")) return 0;
	void **slot = *(void ***)sc + 8;
	if (!VirtualProtect(slot, 4, PAGE_READWRITE, &o)) return 0;
	present_old = *(void **)slot;
	*(void *volatile *)slot = (void *)present_new;
	VirtualProtect(slot, 4, o, &o);
	return 1;
}
static BOOL CALLBACK mine(HWND h, LPARAM l)
{
	DWORD p = 0;
	char c[40] = "";
	(void)l, GetWindowThreadProcessId(h, &p), GetClassNameA(h, c, sizeof c);
	return p == GetCurrentProcessId() && !strcmp(c, "BigHugeClass") ? win = h, FALSE : TRUE;
}
static int gl_is_ours(void) /* d3dgl.dll of the Steam build of 2024-06-20: the offsets above are its own */
{
	const unsigned char *b = (const unsigned char *)GetModuleHandleA("d3dgl.dll");
	if (!b) return 0;
	const IMAGE_NT_HEADERS *n = (const IMAGE_NT_HEADERS *)(b + ((const IMAGE_DOS_HEADER *)b)->e_lfanew);
	return n->FileHeader.TimeDateStamp == GL_STAMP && n->OptionalHeader.SizeOfImage == GL_SIZE;
}
__declspec(dllexport) int __cdecl ronfix_front_start(void(__cdecl *log)(const char *)) /* 1 = the pages are there from now on, or the way to them */
{
	tell = log;
	if (present_old) return 1;
	EnumWindows(mine, 0);
	if (!win || !gl_is_ours()) return say("another build of the game, or no window"), 0;
	if (!front_begin(0)) return 0; /* reads the settings; the pages wait for the first picture */
	for (int i = 0; !hook_present(); i++) if (i > 3000) return say("the game's pictures were not found"), 0; else Sleep(20);
	proc_old = (WNDPROC)GetWindowLongW(win, GWL_WNDPROC); /* known before the first message comes to us */
	SetWindowLongW(win, GWL_WNDPROC, (LONG)(UINT_PTR)proc_new); /* after the pictures: a click never meets a page that is not drawn */
	return 1;
}
__declspec(dllexport) int __cdecl ronfix_front_open(int how) { return present_old ? front_open(how, win) : 0; } /* on the game's main thread, from its main menu. 1: the page "New look" over the game's own menus, 2: the new menus from now on */
__declspec(dllexport) int __cdecl ronfix_front_drawn(void) { return front_drawn(); } /* pages drawn since the last question */
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, void *r) { (void)r; if (why == DLL_PROCESS_ATTACH) DisableThreadLibraryCalls(h); return TRUE; }
