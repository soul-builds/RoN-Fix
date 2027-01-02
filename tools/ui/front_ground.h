/* The painting behind a page (after front_ink.h). The prototype is tools/ui/menus/ground.js, look B "Own sky"; the user, 26 December 2026: "lets get rid of the bubbles".
 * Words stand on the painting itself. It is placed so that its sky lies under the words; where words stand it is graded as a painter would lay light mist over it, and it keeps its full strength
 * everywhere else, the bright parts of it staying light longer than the dark ones: no edge, no panel.
 *   at the start of a page   ground(name)
 *   for every column of it   sheet(x0, x1, y1, y0): here will be words
 *   when it is drawn         sheets_changed() tells whether the mist lies where the words are; if not the page is drawn once more, and ground_draw() lays it anew
 *   for what may come next   soon(names): the helper (front_work.h) prepares them
 * Two pictures: the painting in the screen's size, and the mist in the page's size (at most 1080 high: it is soft anyway) with how thick it lies. Both are made once and then only copied. */
#pragma once
struct Art { const wchar_t *name; float x, y, w, y1; int calm; float hue, green, warm, depth, soft; }; /* the part of the painting that is shown: from x, w wide, down to y1, all as parts of 1; y = where that sky begins; calm, hue, depth: how much of its small shapes, colours, light and dark is left under the words; soft: how slowly the mist ends */
static const Art ART[] = {
	{L"savage", 0, 0, 1, .70f, 10, .50f, .99f, .915f, .70f, 1.5f}, {L"consummation", 0, 0, 1, .83f, 16, .30f, .99f, .915f, .42f, 1.3f}, {L"twilight", .02f, .045f, .96f, .83f, 3, .43f, .968f, .85f, 1, 1},
	/* no old world map any more (the user, 26 December 2026: "it obfuscates the text"): a painting whose own lines and letters lie under the words is no ground for a page */
	{L"desolation", .30f, .155f, .70f, .787f, 3, .62f, .99f, .915f, 1, 1}, {L"destruction", 0, 0, 1, .9f, 3, .62f, .99f, .915f, 1, 1}};
/* the user, 26 December 2026: "i love the new interface. a little less cream would be better". How light the mist is, how much more of the painting's own colours it keeps, how much less yellow it is (0 = cream, 1 = grey), how far it goes past the words, and how much of it lies there at most */
static const float LIGHT = 198, HUE = 1.5f, COOL = .85f, REACH = 110, THICK = .90f; /* THICK: over the light parts of the painting; over dark ones it lies fully, or small words are hard to read there */
/* The user on the haze, 26 December 2026: "I wish there was something we could do about the creamy haze like theme". Three ways to make words readable on a painting: */
enum { MIST = 0, DAY = 1, DUSK = 2 }; /* MIST: light mist under dark words. DAY: the painting as it is, only its dark parts lifted, dark words. DUSK: the painting deepened under light words, as on the main menu. The two without any haze */
static int LOOK = DUSK, look_next = DUSK; /* the user's choice, 26 December 2026: "Dusk" */ /* the second is asked for (by a test's thread), the first is what is drawn */
static const wchar_t *ground_name; /* the painting of the page being drawn; "back-home" = the main menu's, without mist */
static ID2D1Bitmap *painting_, *mist_;
static const wchar_t *painting_of; static int painting_w, painting_h;
/* what is worked out before the card gets it: the painting in the screen's size, the painting as mist, and how light it is there. A few are kept: of this page and of those that can be opened from it */
struct Made { const wchar_t *name; int w, h, hw, hh; float stage, scale_; Rgb *pix, *haze; unsigned char *light; volatile LONG state; DWORD used; int look; };
static Made made[5];
static const Made *now_made; /* the page's own */
static struct Sheet { float x, y, w, h; } sheets[12], sheets_last[12], sheets_were[12]; /* of the page being drawn, of the picture before, and what the mist was made for */
static int nsheets, nsheets_last = -1, nsheets_were = -1;
static double ground_ms;

static void sheet(float x0, float x1, float y1, float y0 = TOP) { if (nsheets < N_OF(sheets)) sheets[nsheets++] = {roundf(x0 - 12), roundf(y0 - 30), roundf(x1 - x0 + 24), roundf(y1 - y0 + 24)}; }
static bool sheets_changed() { return painting_ && wcscmp(painting_of, L"back-home") && (nsheets != nsheets_were || memcmp(sheets, sheets_were, nsheets * sizeof *sheets)); }
static bool scaled(IWICImagingFactory *f, IWICBitmapSource *from, int w, int h, void *to) /* 32 bits a pixel */
{
	IWICBitmapScaler *z = 0;
	const bool ok = SUCCEEDED(f->CreateBitmapScaler(&z)) && SUCCEEDED(z->Initialize(from, w, h, WICBitmapInterpolationModeFant)) && SUCCEEDED(z->CopyPixels(0, w * 4, w * h * 4, (BYTE *)to));
	return drop(z), ok;
}
static void calm_down(Rgb *p, Rgb *q, int w, int h, int times) /* 1 2 1 across and down, again and again: a soft lens of about .7 * sqrt(times) */
{
	for (int t = 0; t < times; t++) {
		for (int y = 0; y < h; y++) {
			const Rgb *a = p + y * w; Rgb *o = q + y * w;
			o[0] = a[0], o[w - 1] = a[w - 1];
			for (int x = 1; x < w - 1; x++) o[x].b = (a[x - 1].b + 2 * a[x].b + a[x + 1].b + 2) >> 2, o[x].g = (a[x - 1].g + 2 * a[x].g + a[x + 1].g + 2) >> 2, o[x].r = (a[x - 1].r + 2 * a[x].r + a[x + 1].r + 2) >> 2, o[x].a = 255;
		}
		for (int y = 0; y < h; y++) {
			const Rgb *a = q + (y ? y - 1 : 0) * w, *b = q + y * w, *c = q + (y < h - 1 ? y + 1 : y) * w; Rgb *o = p + y * w;
			for (int x = 0; x < w; x++) o[x].b = (a[x].b + 2 * b[x].b + c[x].b + 2) >> 2, o[x].g = (a[x].g + 2 * b[x].g + c[x].g + 2) >> 2, o[x].r = (a[x].r + 2 * b[x].r + c[x].r + 2) >> 2, o[x].a = 255;
		}
	}
}
static void wide_blur(float *p, float *q, int w, int h, int r) /* three times the mean of 2r + 1: as good as a bell curve; past the edge the edge goes on */
{
	const float k = 1.f / (2 * r + 1);
	auto pass = [&](const float *a, float *o, int n, int step) {
		float s = a[0] * (r + 1);
		for (int i = 1; i <= r; i++) s += a[(i < n ? i : n - 1) * step];
		for (int i = 0; i < n; i++) { o[i * step] = s * k; s += a[(i + r + 1 < n ? i + r + 1 : n - 1) * step] - a[(i - r > 0 ? i - r : 0) * step]; }
	};
	for (int t = 0; t < 3; t++) { for (int y = 0; y < h; y++) pass(p + y * w, q + y * w, w, 1); for (int x = 0; x < w; x++) pass(q + x, p + x, h, w); }
}
enum { SMALL_ = 8 }; /* what is very soft is worked out in an eighth of the size */
struct Soft { float *v; int w, h; float at(int x, int y) const /* smooth between the points */ { float fx = (x + .5f) / SMALL_ - .5f, fy = (y + .5f) / SMALL_ - .5f; if (fx < 0) fx = 0; if (fy < 0) fy = 0; int a = (int)fx, b = (int)fy; if (a > w - 2) a = w - 2; if (b > h - 2) b = h - 2; fx = fminf(fx - a, 1), fy = fminf(fy - b, 1); const float *p = v + b * w + a; return (p[0] * (1 - fx) + p[1] * fx) * (1 - fy) + (p[w] * (1 - fx) + p[w + 1] * fx) * fy; } };
static unsigned char byte_(float v) { return v <= 0 ? 0 : v >= 255 ? 255 : (unsigned char)(v + .5f); }
static float lumi(float r, float g_, float b) { return .299f * r + .587f * g_ + .114f * b; }
static void less_brown(Rgb *p, int n) /* the dark warm parts of a painting towards neutral, its light (sun, clouds, marble) as it is */
{
	for (int i = 0; i < n; i++) {
		Rgb &c = p[i];
		const int wr = c.r - c.b, wg = 2 * (c.g - c.b), w = wr < wg ? wr : wg /* brown and orange, not red: an evening sky stays red */, l = (77 * c.r + 150 * c.g + 29 * c.b) >> 8;
		if (w <= 0 || l >= 200) continue;
		const int k = w * (l < 110 ? 90 : 200 - l) * 6 / 1000; /* a little over half of the warmth in the dark */
		c.r = c.r - k * 45 / 100, c.b = c.b + k * 55 / 100;
	}
}
static bool haze_up(const Art &A, IWICImagingFactory *f, IWICBitmapSource *part, Made &M) /* the whole painting in the light range, its own shapes and colours kept */
{
	const int hw = M.hw = (int)(M.w / fmaxf(1, M.scale_) + .5f), hh = M.hh = (int)(M.h / fmaxf(1, M.scale_) + .5f);
	const int sw = (hw + SMALL_ - 1) / SMALL_ + 1, sh = (hh + SMALL_ - 1) / SMALL_ + 1, n = sw * sh;
	Rgb *tmp = (Rgb *)malloc(hw * hh * 4);
	float *s = (float *)calloc(n * 5, sizeof(float));
	Rgb *haze = M.haze = (Rgb *)malloc(hw * hh * 4);
	unsigned char *light = M.light = (unsigned char *)malloc(hw * hh);
	bool ok = tmp && s && haze && light && scaled(f, part, hw, hh, haze);
	if (ok) {
		less_brown(haze, hw * hh), calm_down(haze, tmp, hw, hh, A.calm);
		float *lum = s, *q = s + n, mean = 0;
		for (int y = 0; y < sh; y++) for (int x = 0; x < sw; x++) { /* the large light and dark of it */
			float sum = 0; int k = 0;
			for (int j = 0; j < SMALL_; j += 2) for (int i = 0; i < SMALL_; i += 2) { const int X = x * SMALL_ + i, Y = y * SMALL_ + j; const Rgb &c = haze[(Y < hh ? Y : hh - 1) * hw + (X < hw ? X : hw - 1)]; sum += lumi(c.r, c.g, c.b), k++; }
			lum[y * sw + x] = sum / k;
		}
		wide_blur(lum, q, sw, sh, 8); /* 70 of the page */
		for (int i = 0; i < n / 2; i++) mean += lum[i];
		mean /= n / 2;
		static float bend[1025]; /* tanh from -4 to 4 */
		if (!bend[1024]) for (int i = 0; i < 1025; i++) bend[i] = tanhf((i - 512) / 128.f);
		auto curve = [&](float v) { const int i = (int)(v * 128 + 512.5f); return bend[i < 0 ? 0 : i > 1024 ? 1024 : i]; };
		const Soft far_ = {lum, sw, sh};
		for (int y = 0; y < hh; y++) for (int x = 0; x < hw; x++) {
			Rgb &c = haze[y * hw + x];
			const float l = lumi(c.r, c.g, c.b), wy = far_.at(x, y);
			float Y = LIGHT + A.depth * (34 * curve((wy - mean) / 60) + .62f * 46 * curve((l - wy) / 46));
			Y = Y < LIGHT - 18 ? LIGHT - 18 : Y > LIGHT + 41 ? LIGHT + 41 : Y;
			const float low = Y < LIGHT + 4 ? LIGHT + 4 - Y : 0, hue = A.hue * HUE, warm = A.warm + (1 - A.warm) * COOL, R = Y * (1.018f - .018f * COOL) + (c.r - l) * hue + low * .10f * (1 - COOL), G = Y * A.green + (c.g - l) * hue * .9f - low * .16f * (1 - COOL), B = Y * warm + (c.b - l) * hue * (.8f + .1f * COOL) - low * .62f * (1 - COOL);
			light[y * hw + x] = byte_(l);
			if (M.look == MIST) { c.r = byte_(R), c.g = byte_(G), c.b = byte_(B); continue; }
			const float to = M.look == DUSK ? 6 + 62 * (1 - expf(-l * .01f)) : l > 166 ? l : 166 - (166 - l) * .14f, k = M.look == DUSK ? to / fmaxf(l, 1) : fminf(to / fmaxf(l, 1), .95f);
			c.r = byte_(to + (c.r - l) * k), c.g = byte_(to + (c.g - l) * k), c.b = byte_(to + (c.b - l) * k);
		}
	}
	free(tmp), free(s);
	return ok;
}
static void mist_up() /* how thick it lies: full under the words, thin 200 further */
{
	memcpy(sheets_were, sheets_last, sizeof sheets), nsheets_were = nsheets_last, drop(mist_);
	if (!now_made || !now_made->haze) return;
	const Rgb *haze = now_made->haze;
	const unsigned char *light = now_made->light;
	const int hw = now_made->hw, hh = now_made->hh, sw = (hw + SMALL_ - 1) / SMALL_ + 1, sh = (hh + SMALL_ - 1) / SMALL_ + 1;
	const float k = 1.f / fmaxf(1, scale) * scale / SMALL_, ox = OX / fmaxf(1, scale) / SMALL_, oy = OY / fmaxf(1, scale) / SMALL_; /* a place on the page -> one in the small picture */
	float *m = (float *)calloc(sw * sh * 2, sizeof(float));
	Rgb *p = (Rgb *)malloc(hw * hh * 4);
	if (m && p) {
		auto put = [&](float x, float y, float w, float h) {
			const int x0 = (int)fmaxf(0, x * k + ox), y0 = (int)fmaxf(0, y * k + oy), x1 = (int)fminf((float)sw, (x + w) * k + ox + .5f), y1 = (int)fminf((float)sh, (y + h) * k + oy + .5f);
			for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) m[j * sw + i] = 1;
		};
		float G = REACH, soft_ = 1;
		for (const Art &a : ART) if (!wcscmp(a.name, now_made->name)) soft_ = a.soft;
		G *= 1 + (soft_ - 1) * .8f; /* full under the words all the same */
		put(-300 - G, -300 - G, STAGE + 600 + 2 * G, 400 + 2 * G); /* the page's title */
		for (int i = 0; i < nsheets_last; i++) { const Sheet &s = sheets_last[i]; const float l = s.x < 200 ? 300 : 0, r = s.x + s.w > STAGE - 200 ? 300 : 0, d = s.y + s.h > 1000 ? 300 : 0; put(s.x - G - l, s.y - G, s.w + 2 * G + l + r, s.h + 2 * G + d); }
		wide_blur(m, m + sw * sh, sw, sh, (int)(96 * soft_ * k + .5f));
		const Soft s = {m, sw, sh};
		float more[256], most[256];
		for (int i = 0; i < 256; i++) { const float v = (i - 96) / 190.f; more[i] = 2.2f * (v < -.36f ? -.36f : v > .42f ? .42f : v); const float d = (i - 100) / 80.f; most[i] = now_made->look == MIST ? 1 - (1 - THICK) * (d < 0 ? 0 : d > 1 ? 1 : d) : 1; if (now_made->look == DUSK) more[i] = -more[i]; /* there the dark parts stay dark longer */ }
		const bool dusk = now_made->look == DUSK;
		for (int y = 0; y < hh; y++) for (int x = 0; x < hw; x++) {
			const int i = y * hw + x;
			const float m0 = s.at(x, y);
			float a = (m0 + m0 * (1 - m0) * more[light[i]] - .03f) / .90f;
			a = a <= 0 ? 0 : a >= 1 ? most[light[i]] : a * a * (3 - 2 * a) * most[light[i]];
			if (dusk) a = .32f + .68f * a; /* evening lies over the whole painting, deeper where words stand: else its free part shines like a lit window */
			const int q = (int)(a * 256);
			p[i].r = haze[i].r * q >> 8, p[i].g = haze[i].g * q >> 8, p[i].b = haze[i].b * q >> 8, p[i].a = q > 255 ? 255 : q;
		}
		g->CreateBitmap(D2D1::SizeU(hw, hh), p, hw * 4, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), &mist_);
	}
	free(m), free(p);
}
static void ground_away(bool all = false);
static void ground(const wchar_t *name) /* the page's painting, before anything else of the page */
{
	if (LOOK != look_next) LOOK = look_next, ground_away();
	memcpy(sheets_last, sheets, sizeof sheets), nsheets_last = painting_of && !wcscmp(painting_of, name) ? nsheets : -1; /* another painting: where its words stand is known after the first pass */
	ground_name = name, nsheets = 0, K = !wcscmp(name, L"back-home") ? &NIGHT : LOOK == DUSK ? &SLATE : &PAPER;
}
static bool make_painting(IWICImagingFactory *f, Made &M) /* on either thread; M is the caller's alone meanwhile */
{
	wchar_t t[MAX_PATH + 60];
	const Art *A = 0;
	const int W = M.w, H = M.h;
	for (const Art &a : ART) if (!wcscmp(a.name, M.name)) A = &a;
	IWICBitmapDecoder *d = 0; IWICBitmapFrameDecode *fr = 0; IWICFormatConverter *c = 0; IWICBitmapClipper *z = 0; IWICBitmap *keep_ = 0; UINT w = 0, h = 0;
	swprintf(t, MAX_PATH + 60, A ? L"%lspaint-%ls.jpg" : L"%ls%ls.jpg", folder, M.name);
	bool ok = SUCCEEDED(f->CreateDecoderFromFilename(t, 0, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &d)) && SUCCEEDED(d->GetFrame(0, &fr)) && SUCCEEDED(f->CreateFormatConverter(&c)) &&
		SUCCEEDED(c->Initialize(fr, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, 0, 0, WICBitmapPaletteTypeCustom)) && SUCCEEDED(c->GetSize(&w, &h)) && w && h && SUCCEEDED(f->CreateBitmapFromSource(c, WICBitmapCacheOnLoad, &keep_)) && SUCCEEDED(f->CreateBitmapClipper(&z));
	if (ok) {
		WICRect r; /* as wide as the screen's shape asks for, its lower edge where the painting was chosen to end */
		if (A) { r.X = (int)(A->x * w), r.Width = (int)(A->w * w), r.Height = (int)((float)r.Width * H / W); if (r.Height > (int)h) { r.Height = h; const int nw = (int)((float)h * W / H); r.X += (r.Width - nw) / 2, r.Width = nw; } r.Y = (int)(A->y1 * h) - r.Height; }
		else { const float k = fmaxf((float)W / w, (float)H / h); r.Width = (int)(W / k), r.Height = (int)(H / k), r.X = M.stage < 1720 ? (int)fmaxf(0, ((int)w - r.Width) / 2.f - .055f * r.Width) : ((int)w - r.Width) / 2, r.Y = ((int)h - r.Height) / 2; } /* the main menu's picture: the soldiers a little to the right on a 4:3 screen */
		if (r.Y < 0) r.Y = 0;
		if (r.Y + r.Height > (int)h) r.Y = h - r.Height;
		if (r.X < 0) r.X = 0;
		if (r.X + r.Width > (int)w) r.Width = w - r.X;
		M.pix = (Rgb *)malloc(W * H * 4);
		ok = M.pix && SUCCEEDED(z->Initialize(keep_, &r)) && scaled(f, z, W, H, M.pix);
		if (ok && A) less_brown(M.pix, W * H), ok = haze_up(*A, f, z, M);
	}
	drop(z), drop(keep_), drop(c), drop(fr), drop(d);
	return ok;
}
static void made_away(Made &m) { free(m.pix), free(m.haze), free(m.light), m.pix = m.haze = 0, m.light = 0, m.name = 0; if (now_made == &m) now_made = 0; InterlockedExchange(&m.state, FREE_); }
static bool fits_now(const Made &m, const wchar_t *name) { return m.state != FREE_ && m.w == W && m.h == H && m.stage == STAGE && m.look == LOOK && !wcscmp(m.name, name); }
static Made *slot_for(const wchar_t *name, const wchar_t *const *also = 0) /* an empty one, or the one not used for longest that nobody needs */
{
	Made *old = 0;
	const int most = W * H > 5000000 ? 3 : N_OF(made); /* 43 MB each at 3840 x 2160 */
	for (int i = 0; i < most; i++) {
		Made &m = made[i];
		if (m.state == MAKING || &m == now_made) continue;
		bool needed = false;
		for (int k = 0; also && also[k]; k++) needed |= fits_now(m, also[k]);
		if (m.state == FREE_ || (!needed && (!old || (old->state != FREE_ && m.used < old->used)))) old = &m;
		if (old && old->state == FREE_) break;
	}
	if (!old || InterlockedExchange(&old->state, MAKING) == MAKING) return 0; /* taken by the helper this moment */
	free(old->pix), free(old->haze), free(old->light);
	return *old = {name, W, H, 0, 0, STAGE, scale, 0, 0, 0, MAKING, GetTickCount(), LOOK}, old;
}
static bool painting_work(IWICImagingFactory *f) { for (Made &m : made) if (InterlockedCompareExchange(&m.state, MAKING, ASKED) == ASKED) return make_painting(f, m), InterlockedExchange(&m.state, THERE), true; return false; }
static void soon(const wchar_t *a, const wchar_t *b = 0, const wchar_t *c = 0, const wchar_t *d = 0) /* paintings of the pages one click away */
{
	const wchar_t *const n[] = {a, b, c, d, 0};
	bool asked_ = false;
	for (int i = 0; n[i]; i++) {
		bool is = false;
		for (const Made &m : made) is |= fits_now(m, n[i]);
		if (is) continue;
		if (Made *m = slot_for(n[i], n)) InterlockedExchange(&m->state, ASKED), asked_ = true;
	}
	if (asked_) ring();
}
static void ground_away(bool all) /* all: also what was prepared (a match begins, 100 MB are better used there) */
{
	drop(painting_), drop(mist_), painting_of = 0, nsheets_were = -1, now_made = 0;
	if (all) for (Made &m : made) { LONG s = m.state; if (s == THERE || (s == ASKED && InterlockedCompareExchange(&m.state, MAKING, ASKED) == ASKED)) made_away(m); }
}
static bool painting_up(const wchar_t *name)
{
	if (painting_ && painting_of && !wcscmp(painting_of, name) && painting_w == W && painting_h == H) return true;
	ground_away();
	Made *m = 0;
	for (Made &q : made) if (fits_now(q, name)) m = &q;
	if (m) { /* the helper has it, or is at it, or has not begun: then it is ours */
		if (InterlockedCompareExchange(&m->state, MAKING, ASKED) == ASKED) make_painting(wic, *m), InterlockedExchange(&m->state, THERE);
		for (int i = 0; m->state == MAKING && i < 3000; i++) Sleep(1);
		if (m->state != THERE) return false;
	}
	else if ((m = slot_for(name))) make_painting(wic, *m), InterlockedExchange(&m->state, THERE);
	const bool ok = m && m->pix && SUCCEEDED(g->CreateBitmap(D2D1::SizeU(W, H), m->pix, W * 4, D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96), &painting_));
	painting_of = name, painting_w = W, painting_h = H, now_made = m;
	if (m) m->used = GetTickCount();
	static bool told_;
	if (!ok && !told_) told_ = true, say("front: the painting \"%ls\" is missing", name);
	return ok;
}
static void ground_draw() /* in pixels, under everything */
{
	LARGE_INTEGER a, b, f;
	QueryPerformanceCounter(&a);
	D2D1_MATRIX_3X2_F was;
	const bool night = !wcscmp(ground_name, L"back-home");
	g->GetTransform(&was), g->SetTransform(D2D1::Matrix3x2F::Identity());
	g->Clear(D2D1::ColorF(K->bg & 0xFFFFFF));
	if (painting_up(ground_name)) {
		if (!night && nsheets_last >= 0 && (nsheets_last != nsheets_were || memcmp(sheets_last, sheets_were, nsheets_last * sizeof *sheets))) mist_up();
		const Rect all = {0, 0, (float)W, (float)H};
		g->DrawBitmap(painting_, all, 1, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
		if (mist_ && !night) g->DrawBitmap(mist_, all, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
	}
	g->SetTransform(was), QueryPerformanceCounter(&b), QueryPerformanceFrequency(&f), ground_ms = (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart;
}
