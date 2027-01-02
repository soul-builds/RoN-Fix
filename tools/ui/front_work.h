/* The helper (after front_ink.h's head, before its pictures): one thread that reads and scales pictures while the page is already up, so that nothing the player clicks waits for the disk.
 * It never touches the game, the card or anything of the page: it gets a name and a size and hands back pixels; the drawing thread makes the card's picture of them.
 *   small pictures   work_picture()   the maps in the lists; the page is drawn without them and once more when they are there
 *   paintings        front_ground.h   prepared for the pages that can be opened from this one */
#pragma once
struct Rgb { unsigned char b, g, r, a; };
enum { FREE_, ASKED, MAKING, THERE };
struct Job { wchar_t name[40]; int pw, ph, w, h; Rgb *pix; volatile LONG state; };
static Job jobs[72];
static HANDLE work_bell;
static volatile LONG arrived; /* something is there: the page wants to be drawn again */
static bool painting_work(IWICImagingFactory *f); /* front_ground.h: one painting, false = none is wanted */
/* the file as pixels, fitted into pw x ph; e = 0 the small one (400 wide), 1 the large one, 2 a photograph */
static Rgb *read_picture(IWICImagingFactory *f, const wchar_t *name, int pw, int ph, int *w_, int *h_)
{
	static const wchar_t *const EXT[] = {L"-s.png", L".png", L".jpg"};
	Rgb *p = 0;
	for (int e = pw > 400; e < 3 && !p; e++) {
		wchar_t t[MAX_PATH + 60];
		IWICBitmapDecoder *d = 0; IWICBitmapFrameDecode *fr = 0; IWICFormatConverter *c = 0; IWICBitmapScaler *z = 0; UINT w = 0, h = 0;
		swprintf(t, MAX_PATH + 60, L"%ls%ls%ls", folder, name, EXT[e]);
		if (SUCCEEDED(f->CreateDecoderFromFilename(t, 0, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &d)) && SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&c)) &&
		    SUCCEEDED(c->Initialize(fr, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, 0, 0, WICBitmapPaletteTypeCustom)) && SUCCEEDED(c->GetSize(&w, &h)) && w && h && SUCCEEDED(f->CreateBitmapScaler(&z))) {
			const float k = fminf((float)pw / w, (float)ph / h);
			const UINT a = (UINT)(w * k + .5f), b = (UINT)(h * k + .5f);
			if (a && b && SUCCEEDED(z->Initialize(c, a, b, WICBitmapInterpolationModeFant)) && (p = (Rgb *)malloc(a * b * 4))) { if (SUCCEEDED(z->CopyPixels(0, a * 4, a * b * 4, (BYTE *)p))) *w_ = a, *h_ = b; else free(p), p = 0; }
		}
		drop(z), drop(c), drop(fr), drop(d);
	}
	return p;
}
static DWORD WINAPI worker(void *)
{
	IWICImagingFactory *f = 0;
	const HRESULT co = CoInitializeEx(0, COINIT_MULTITHREADED);
	SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
	if (FAILED(co) || FAILED(CoCreateInstance(CLSID_WICImagingFactory, 0, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) f = 0;
	for (;;) {
		WaitForSingleObject(work_bell, INFINITE);
		for (bool more = true; more; ) {
			more = false;
			for (Job &j : jobs) if (InterlockedCompareExchange(&j.state, MAKING, ASKED) == ASKED) j.pix = f ? read_picture(f, j.name, j.pw, j.ph, &j.w, &j.h) : 0, InterlockedExchange(&j.state, THERE), InterlockedExchange(&arrived, 1), more = true;
			if (!more && f) more = painting_work(f); /* the small ones first */
		}
	}
}
static void ring() { if (!work_bell) { work_bell = CreateEventW(0, 0, 0, 0); HANDLE t = CreateThread(0, 0, worker, 0, 0, 0); if (t) CloseHandle(t); else CloseHandle(work_bell), work_bell = 0; } if (work_bell) SetEvent(work_bell); }
static int work_picture(const wchar_t *name, int pw, int ph, Rgb **pix, int *w, int *h) /* 1 = here it is (free it), 0 = it is being made, -1 = no room: read it yourself */
{
	Job *empty = 0;
	for (Job &j : jobs) {
		const LONG s = j.state;
		if (s == FREE_) { if (!empty) empty = &j; continue; }
		if (j.pw != pw || j.ph != ph || wcscmp(j.name, name)) continue;
		if (s != THERE) return 0;
		return *pix = j.pix, *w = j.w, *h = j.h, j.pix = 0, InterlockedExchange(&j.state, FREE_), 1;
	}
	if (!empty) for (Job &j : jobs) if (j.state == THERE) { free(j.pix), j.pix = 0, empty = &j; break; } /* made for a size nobody asks for any more */
	if (!empty || wcslen(name) >= N_OF(empty->name)) return -1;
	return wcscpy(empty->name, name), empty->pw = pw, empty->ph = ph, InterlockedExchange(&empty->state, ASKED), ring(), work_bell ? 0 : (InterlockedExchange(&empty->state, FREE_), -1);
}
