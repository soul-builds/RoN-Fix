/* How the finished picture gets to the screen, and how long pictures take. Included by gfxfix.c; used while [display] Graphics is not 0.
 *
 * The game asks Windows for the old way: each finished picture is copied to the window, and Windows then puts the desktop together from the
 * windows, which at 3840 x 2160 means tens of megabytes moved twice more for every picture. With only one picture in reserve the card also waits for the
 * screen whenever a picture took a little longer than one refresh. The way Windows recommends since version 8 hands the picture itself over ("flip"): no
 * copy, for a window that covers the screen not even the desktop's composing, and with three pictures the card goes on with the next one.
 * Measured on the user's PC with a load of 17.3 ms a picture at 60 Hz: 46 pictures a second the game's way, 52 this way (reverse/graphics-engine.md, 13d).
 *
 * What the new way asks for, and the game does not do by itself:
 *  - after each Present nothing is bound as the target any more: the targets are bound again, as the game believes them to be;
 *  - the next picture starts on another surface: in a match that does not matter (the tone mapper draws every point anew), in the menus and while
 *    loading the last picture is copied into it, so whoever draws only a part finds the rest as before;
 *  - exclusive full screen (Fullscreen=1) needs the surfaces resized at each change, which the game does in another order: a window made this way
 *    therefore stays a window until the next start. A game that starts in exclusive full screen keeps the game's own way.
 * If Windows refuses, the game's own request follows at once.
 *
 * Windows lets three finished pictures wait for the screen unless a program asks for fewer, and the game does not ask: at 60 Hz the third one shows where the
 * mouse was 83 ms ago, everything the player does seems to drag, however smooth the picture is. One is enough: 50 ms, and as many pictures a second,
 * because the card still works on one while the game prepares the next (measured, reverse/graphics-engine.md, 13e).
 *
 * And one step of the game's less: at the end of every picture d3dgl makes a small copy of the scene and of its depth, 0.9 ms at 3840 x 2160, which only
 * materials with one flag ever look at. While none of them is on the screen the copy is made for every thirtieth picture only. */
#define GP_NEW 0x10019bbau       /* C_d3d11context_create_swap_chain: mov ecx,[eax]; push eax; call [ecx+28h] = IDXGIFactory::CreateSwapChain; test eax,eax */
#define GP_FULL_A 0x10019cc2u    /* ... and right after it: push eax; mov ecx,[eax]; call [ecx+28h] = IDXGISwapChain::SetFullscreenState */
#define GP_FULL_B 0x1001b3b9u    /* N_set_fullscreen_mode: push eax; push edx; call [ecx+28h] */
#define GP_FULL_C 0x1001be1bu    /* C_d3d11gl_apply_screen_resolution: push eax; push esi; call [edx+28h] */
#define GP_SHOW 0x10023290u      /* D3D11GLSys: Present */
#define GP_SHOW_SLOT 0x100e5180u /* its vtable slot */
#define GP_MAY 0x100fb36cu       /* what it asks before */
#define GP_STATE 0x1002b2f0u      /* C_apply_render_state_block: binds the small pictures where the material has the flag */
#define GP_STATE_SLOT 0x100e5310u /* its vtable slot */
#define GP_SMALL 0x1001d280u      /* makes them ... */
#define GP_SMALL_AT 0x1002141eu   /* ... called here only, at the end of the picture */
#define GP_Q 6

static int gp_want = 1;          /* [display] Flip */
static int gp_whole;             /* this picture was drawn from edge to edge (gfx_tone) */
static HWND gp_hwnd;             /* a window that has had such a chain never gets one of the old kind again: Windows does not allow that */
static IDXGISwapChain *gp_chain; /* only compared, never called through */
static int gp_said_full;
static int gp_asked; /* Windows was told, for this device, how many finished pictures may wait */
static unsigned gp_n, gp_small_n; /* pictures so far; the last one in which a material asked for the small ones */
static int gp_small_seen;

static HRESULT WINAPI gp_new(IDXGIFactory *f, IUnknown *dev, DXGI_SWAP_CHAIN_DESC *d, IDXGISwapChain **out)
{
	HRESULT hr;
	gp_flip = gp_paced = gp_asked = 0, gp_chain = 0; /* the game makes a new device with each of these */
	if (gp_want && (d->Windowed || (gp_hwnd && d->OutputWindow == gp_hwnd)) && d->SampleDesc.Count == 1 && d->BufferDesc.Format == DXGI_FORMAT_R8G8B8A8_UNORM) {
		DXGI_SWAP_CHAIN_DESC n = *d;
		n.BufferCount = 3, n.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL, n.Windowed = TRUE;
		hr = IDXGIFactory_CreateSwapChain(f, dev, &n, out);
		if (SUCCEEDED(hr)) {
			gp_flip = 1, gp_chain = *out, gp_hwnd = d->OutputWindow;
			logline("GFX pictures go straight to the screen (%u x %u)", d->BufferDesc.Width, d->BufferDesc.Height);
			return hr;
		}
		logline("GFX pictures cannot go straight to the screen (error 0x%08lX): the game's own way", (unsigned long)hr);
	}
	return IDXGIFactory_CreateSwapChain(f, dev, d, out);
}
static HRESULT WINAPI gp_full(IDXGISwapChain *s, BOOL full, IDXGIOutput *o)
{
	if (gp_flip && s == gp_chain && full) {
		if (!gp_said_full++)
			logline("GFX exclusive full screen: from the next start of the game on; until then a window");
		return S_OK;
	}
	return IDXGISwapChain_SetFullscreenState(s, full, o);
}
/* the places of the calls, with what is in registers there put on the stack */
__asm__(".text\n"
	"_gp_new_at:\n\tpopl %ecx\n\tpushl %eax\n\tpushl %ecx\n\tpushl 16(%esp)\n\tpushl 16(%esp)\n\tpushl 16(%esp)\n\tpushl 16(%esp)\n\tcall _gp_new@16\n\ttestl %eax,%eax\n\tret $16\n"
	"_gp_full_a:\n\tpopl %ecx\n\tpushl %eax\n\tpushl %ecx\n\tjmp _gp_full@12\n"
	"_gp_full_b:\n\tpopl %ecx\n\tpushl %eax\n\tpushl %edx\n\tpushl %ecx\n\tjmp _gp_full@12\n"
	"_gp_full_c:\n\tpopl %ecx\n\tpushl %eax\n\tpushl %esi\n\tpushl %ecx\n\tjmp _gp_full@12\n");
static __attribute__((used)) void *const gp_keep[] = {(void *)gp_new, (void *)gp_full};

/* ---- how long pictures take, for the log: only a match's, a line after one minute, after five, then every quarter of an hour */
static struct {
	ID3D11Device *dev;
	ID3D11Query *q[GP_Q][3];
	int used[GP_Q], i;
	double last, sum, card, late, began, in[16];
	int n, n_card, n_late, lines;
	UINT seen;
	int ms[400]; /* so many pictures took n quarters of a millisecond */
} gp_t;
static int gp_under(int part) /* so many hundredths of all pictures were done within this time, in quarters of a millisecond */
{
	int k = 0, sum = 0;
	while (k < 399 && (sum += gp_t.ms[k]) * 100 < gp_t.n * part)
		k++;
	return k + 1;
}
/* a line of its own: how much of the 4 GB (2 GB without the setup's flag) the 32-bit game still has, the largest piece of it, and what lies on the card */
static void gp_memory(const char *when)
{
	static const GUID three = {0x645967a4, 0x1392, 0x4310, {0xa7, 0x98, 0x80, 0x53, 0xce, 0x3e, 0x93, 0xfd}}, way = {0x54ec77fa, 0x1377, 0x44e6, {0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c}}; /* IDXGIAdapter3, IDXGIDevice */
	struct { UINT64 budget, used, may, holds; } v[2] = {{0, 0, 0, 0}, {0, 0, 0, 0}}; /* DXGI_QUERY_VIDEO_MEMORY_INFO: the card's own, and what it borrows */
	IDXGIDevice *d = NULL;
	IDXGIAdapter *a = NULL;
	void **three_ = NULL;
	MEMORY_BASIC_INFORMATION m;
	UINT free_ = 0, most = 0;
	int known = 0;
	for (UINT at = 0x10000; at < 0xffff0000u && VirtualQuery((void *)at, &m, sizeof m) == sizeof m && m.RegionSize;) {
		UINT n = (UINT)m.RegionSize;
		if (m.State == MEM_FREE)
			free_ += n >> 10, most = n >> 10 > most ? n >> 10 : most;
		if ((UINT)m.BaseAddress + n <= at)
			break;
		at = (UINT)m.BaseAddress + n;
	}
	if (gp_t.dev && SUCCEEDED(ID3D11Device_QueryInterface(gp_t.dev, &way, (void **)&d)) && SUCCEEDED(IDXGIDevice_GetAdapter(d, &a)) &&
	    SUCCEEDED(IDXGIAdapter_QueryInterface(a, &three, (void **)&three_))) {
		typedef HRESULT(WINAPI * ask_fn)(void *, UINT node, int segment, void *out);
		ask_fn ask = (ask_fn)(*(void ***)three_)[14]; /* QueryVideoMemoryInfo, Windows 10 */
		known = SUCCEEDED(ask(three_, 0, 0, &v[0])) && SUCCEEDED(ask(three_, 0, 1, &v[1]));
	}
	GFX_REL(three_);
	GFX_REL(a);
	GFX_REL(d);
	logline("GFX memory %s: the game has %d MB of addresses left, the largest piece %d MB; on the graphics card %d MB of %d, borrowed %d MB of %d%s", when, free_ >> 10, most >> 10,
	        (int)(v[0].used >> 20), (int)(v[0].budget >> 20), (int)(v[1].used >> 20), (int)(v[1].budget >> 20), known ? "" : " (not known)");
}
static void gp_count(double now)
{
	double dt = now - gp_t.last;
	gp_t.last = now;
	if (!gp_whole || dt <= 0 || dt > 250)
		return;
	int k = (int)(dt * 4);
	gp_t.ms[k < 399 ? k : 399]++, gp_t.n++, gp_t.sum += dt;
	if (gp_t.sum < (gp_t.lines == 0 ? 60e3 : gp_t.lines == 1 ? 240e3 : 900e3) || gp_t.lines > 20)
		return;
	int half = gp_under(50), most = gp_under(95), rate = (int)(gp_t.n * 10000. / gp_t.sum), c = gp_t.n_card ? (int)(gp_t.card / gp_t.n_card * 10) : 0;
	logline("GFX %d minutes of play: %d.%d pictures a second, half of them within %d.%02d ms, 95 of 100 within %d.%02d; the card works up to %d.%d ms on one, %d.%d of them for IRoN's landscape; from the mouse to the screen %d ms%s", (int)(gp_t.sum / 60e3 + .5), rate / 10,
	        rate % 10, half / 4, half % 4 * 25, most / 4, most % 4 * 25, c / 10, c % 10, gfx_level == GFX_LAND ? (int)land_ms : 0, gfx_level == GFX_LAND ? (int)(land_ms * 10) % 10 : 0, gp_t.n_late ? (int)(gp_t.late / gp_t.n_late) : 0, gp_flip ? "" : " (the game's own way to the screen)");
	gp_memory("now");
	for (int i = 0; i < 400; i++)
		gp_t.ms[i] = 0;
	gp_t.n = gp_t.n_card = gp_t.n_late = 0, gp_t.sum = gp_t.card = gp_t.late = 0, gp_t.lines++;
}
static void gp_card(ID3D11Device *dev, ID3D11DeviceContext *cx, int end)
{
	if (gp_t.dev != dev) {
		D3D11_QUERY_DESC d = {D3D11_QUERY_TIMESTAMP, 0}, j = {D3D11_QUERY_TIMESTAMP_DISJOINT, 0};
		int ok = 1;
		for (int i = 0; i < GP_Q; i++)
			for (int k = 0; k < 3; k++) {
				GFX_REL(gp_t.q[i][k]);
				ok = ok && SUCCEEDED(ID3D11Device_CreateQuery(dev, k ? &d : &j, &gp_t.q[i][k]));
				gp_t.used[i] = 0;
			}
		gp_t.dev = dev, gp_t.i = ok ? 0 : -1;
		end = 0;
	}
	if (gp_t.i < 0)
		return;
	ID3D11Query **q = gp_t.q[gp_t.i];
	if (end) {
		if (gp_t.used[gp_t.i] != 1)
			return;
		ID3D11DeviceContext_End(cx, (ID3D11Asynchronous *)q[2]), ID3D11DeviceContext_End(cx, (ID3D11Asynchronous *)q[0]);
		gp_t.used[gp_t.i] = gp_whole ? 2 : 3, gp_t.i = (gp_t.i + 1) % GP_Q;
		return;
	}
	if (gp_t.used[gp_t.i] >= 2) {
		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT j;
		UINT64 a, b;
		if (gp_t.used[gp_t.i] == 2 && ID3D11DeviceContext_GetData(cx, (ID3D11Asynchronous *)q[0], &j, sizeof j, 1) == S_OK && !j.Disjoint && j.Frequency &&
		    ID3D11DeviceContext_GetData(cx, (ID3D11Asynchronous *)q[1], &a, 8, 1) == S_OK && ID3D11DeviceContext_GetData(cx, (ID3D11Asynchronous *)q[2], &b, 8, 1) == S_OK && b > a)
			gp_t.card += (double)(LONGLONG)(b - a) * 1000 / (double)(LONGLONG)j.Frequency, gp_t.n_card++;
	}
	ID3D11DeviceContext_Begin(cx, (ID3D11Asynchronous *)q[0]), ID3D11DeviceContext_End(cx, (ID3D11Asynchronous *)q[1]);
	gp_t.used[gp_t.i] = 1;
}
static void gp_one_waits(ID3D11Device *dev) /* never more than one finished picture before the screen */
{
	static const GUID iid = {0x77db970f, 0x6276, 0x48ba, {0xba, 0x28, 0x07, 0x01, 0x43, 0xb4, 0x39, 0x2c}}; /* IDXGIDevice1 */
	IDXGIDevice1 *d = NULL;
	UINT was = 0, is = 0;
	if (FAILED(ID3D11Device_QueryInterface(dev, &iid, (void **)&d)))
		return;
	IDXGIDevice1_GetMaximumFrameLatency(d, &was);
	IDXGIDevice1_SetMaximumFrameLatency(d, 1);
	IDXGIDevice1_GetMaximumFrameLatency(d, &is);
	GFX_REL(d);
	logline("GFX finished pictures that may wait for the screen: %u (it was %u)", is, was);
}
static void gp_late(IDXGISwapChain *s) /* how old is what is seen? From the end of the Present before a picture, when the game goes on to read the mouse, to the screen */
{
	DXGI_FRAME_STATISTICS f;
	LARGE_INTEGER hz;
	UINT c = 0;
	if (FAILED(IDXGISwapChain_GetLastPresentCount(s, &c)))
		return;
	gp_t.in[c & 15] = gp_whole ? gp_t.began : 0;
	if (IDXGISwapChain_GetFrameStatistics(s, &f) != S_OK || !f.PresentCount || f.PresentCount == gp_t.seen || c - f.PresentCount > 14)
		return;
	gp_t.seen = f.PresentCount;
	QueryPerformanceFrequency(&hz);
	double in = gp_t.in[f.PresentCount & 15], t = (double)f.SyncQPCTime.QuadPart * (1000.0 / (double)hz.QuadPart) - in;
	if (in > 0 && t > 0 && t < 500)
		gp_t.late += t, gp_t.n_late++;
}
static void gp_as_before(IDXGISwapChain *s, ID3D11DeviceContext *cx) /* the picture just shown (now the last surface) into the next one */
{
	static const GUID iid = {0xdc8e63f3, 0xd12b, 0x4952, {0xb4, 0x7b, 0x5e, 0x45, 0x02, 0x6a, 0x86, 0x2d}}; /* ID3D11Resource */
	ID3D11Resource *to = NULL, *from = NULL;
	if (SUCCEEDED(IDXGISwapChain_GetBuffer(s, 0, &iid, (void **)&to)) && SUCCEEDED(IDXGISwapChain_GetBuffer(s, 2, &iid, (void **)&from)))
		ID3D11DeviceContext_CopyResource(cx, to, from);
	GFX_REL(to);
	GFX_REL(from);
}
static void __attribute__((fastcall)) gp_show(unsigned char *sys, int edx, int unused)
{
	(void)edx, (void)unused;
	IDXGISwapChain *s = *(IDXGISwapChain **)(sys + 0x508);
	if (!*(int *)GFX_D3(GP_MAY) || !s)
		return;
	UINT sync = *(UINT *)(sys + 0x550);
	ID3D11Device *dev = *(ID3D11Device **)(sys + 0x478);
	ID3D11DeviceContext *cx = *(ID3D11DeviceContext **)(sys + 0x47c);
	if (!dev || !cx) {
		IDXGISwapChain_Present(s, sync, 0);
		return;
	}
	if (!gp_asked)
		gp_asked = 1, gp_one_waits(dev);
#ifdef LAND_DEV
	if (gp_dev_say)
		gp_dev_say = 0, logline("LAND ways: flip %d, paced %d, picture %u, small ones asked for %d (last in %u), colours in one step %d", gp_flip, gp_paced, gp_n, gp_small_seen, gp_small_n, gfx_tone_parts);
#endif
	gp_card(dev, cx, 1);
	if (gp_flip && s == gp_chain) {
		ID3D11RenderTargetView *rt[2] = {NULL, NULL};
		ID3D11DepthStencilView *ds = NULL;
		ID3D11DeviceContext_OMGetRenderTargets(cx, 2, rt, &ds);
		gp_paced = IDXGISwapChain_Present(s, sync, 0) == S_OK && sync; /* else nobody sees the window: Windows holds nothing up */
		gp_late(s);
		if (!gp_whole)
			gp_as_before(s, cx);
		ID3D11DeviceContext_OMSetRenderTargets(cx, 2, rt, ds);
		GFX_REL(rt[0]);
		GFX_REL(rt[1]);
		GFX_REL(ds);
	} else
		IDXGISwapChain_Present(s, sync, 0);
	gp_count(land_now());
	gp_card(dev, cx, 0);
	gp_whole = 0, gp_n++;
	gp_t.began = land_now();
}

static void __attribute__((fastcall)) gp_state(void *card, int edx, unsigned char *st)
{
	if (*(UINT *)(st + 0x50) & 0x200000)
		gp_small_n = gp_n, gp_small_seen = 1;
	((void(__attribute__((fastcall)) *)(void *, int, unsigned char *))GFX_D3(GP_STATE))(card, edx, st);
}
static int gp_small_wanted(void) { return (gp_small_seen && gp_n - gp_small_n < 120) || gp_n % 30 == 0; }
static void gp_small(void)
{
#ifdef LAND_DEV
	if (gp_dev_small) {
		((void (*)(void))GFX_D3(GP_SMALL))();
		return;
	}
#endif
	if (gp_small_wanted())
		((void (*)(void))GFX_D3(GP_SMALL))();
}

static int gp_call(DWORD at, void *to, int n) /* call to; the rest of the n bytes does nothing */
{
	unsigned char b[8] = {0xe8, 0, 0, 0, 0, 0x90, 0x90, 0x90};
	*(int *)(b + 1) = (int)((unsigned char *)to - (GFX_D3(at) + 5));
	return write_code(GFX_D3(at), b, n);
}
/* as d3dgl.dll loads, before it makes its device (or when a level is first chosen in Options: the window's own way then changes with the next device) */
static void gp_hook(void)
{
	static unsigned char *done;
	if (done == gfx_d3d)
		return;
	done = gfx_d3d;
	void *slot, *fn = (void *)gp_show;
	unsigned char *f = GFX_D3(GP_SHOW);
	if (!safe_read(GFX_D3(GP_SHOW_SLOT), &slot, 4) || slot != f || !bytes_are(f, "833d") || *(unsigned char **)(f + 2) != GFX_D3(GP_MAY) || !bytes_are(f + 6, "0074188b910805000085d2740e8b026a00ffb15005000052ff5020c20400") ||
	    !bytes_are(GFX_D3(GP_NEW), "8b0850ff512885c0") || !bytes_are(GFX_D3(GP_FULL_A), "508b08ff5128") || !bytes_are(GFX_D3(GP_FULL_B), "5052ff5128") || !bytes_are(GFX_D3(GP_FULL_C), "5056ff5228")) {
		logline("GFX the way to the screen is not as expected in d3dgl.dll: left as it is");
		return;
	}
	if (gp_want && gp_call(GP_FULL_A, (void *)gp_full_a, 6) && gp_call(GP_FULL_B, (void *)gp_full_b, 5) && gp_call(GP_FULL_C, (void *)gp_full_c, 5))
		gp_call(GP_NEW, (void *)gp_new_at, 8);
	write_code(GFX_D3(GP_SHOW_SLOT), (const unsigned char *)&fn, 4);
	f = GFX_D3(GP_STATE);
	if (safe_read(GFX_D3(GP_STATE_SLOT), &slot, 4) && slot == f && bytes_are(f, "558bec83e4f883ec0ca1") && *(unsigned char **)(f + 10) == GFX_D3(GFX_COOKIE) && bytes_are(f + 14, "33c48944240853568b75") &&
	    bytes_are(f + 0x44, "f7465000002000") && bytes_are(GFX_D3(GP_SMALL), "558bec83ec14a1") && bytes_are(GFX_D3(GP_SMALL_AT), "e85dbeffff33c05e")) {
		fn = (void *)gp_state;
		if (write_code(GFX_D3(GP_STATE_SLOT), (const unsigned char *)&fn, 4))
			gp_call(GP_SMALL_AT, (void *)gp_small, 5);
	}
}
