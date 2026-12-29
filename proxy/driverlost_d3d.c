/* driverlost_d3d.c: the one place where a gone graphics device is answered for (included by driverlost.c).
 *
 * d3dgl.dll is the only part of the game that uses Direct3D: one device, one immediate context, one swap chain. While the
 * device lives, the device's Create* and the context's Map pass through here and nothing else is touched. From the first
 * "device removed" on:
 *   - every Create* succeeds with a stand-in object that counts its references and knows its description;
 *   - Map answers with scratch memory, with the row pitch the resource's format has;
 *   - every other method of the context does nothing (the Get methods answer "nothing bound"), so that a stand-in never
 *     reaches Direct3D;
 *   - the swap chain's Present does nothing, ResizeBuffers says yes and GetBuffer hands out a stand-in.
 * So no call of the game's fails, its own code takes its usual path, and there is no null for it to write into.
 * The entries are changed in the objects' own tables, which leaves the objects and any later change of them alone.
 * CreateDeferredContext and OpenSharedResource cannot be answered and fail; the game calls neither. */

#define DL_SYS_CONTEXT 0x47C
#define DL_SYS_SWAPCHAIN 0x508
#define DL_DEV_SLOTS 29          /* the device's slots 3..28 are the Create* methods and OpenSharedResource */
#define DL_CTX_SLOTS 115
#define DL_CTX_MAP 14
#define DL_SCRATCH_MAX 0x4000000u

enum { DL_BUF = 1, DL_TEX1, DL_TEX2, DL_TEX3, DL_SRV, DL_UAV, DL_RTV, DL_DSV, DL_PLAIN, DL_BLEND, DL_DSS, DL_RASTER, DL_SAMPLER, DL_QUERY, DL_KINDS };
/* sizeof of each description in d3d11.h; checked by the tests */
static const unsigned dl_desc_size[DL_KINDS] = {0, 24, 32, 44, 36, 24, 20, 20, 24, 0, 264, 52, 40, 52, 8};
/* arguments of each context method, `this` counted; all are four bytes */
static const char dl_argc[] = "3112443444444363426465442442253444843413343233937433352326344444444454444444442644424434447433233444444444444411113";
typedef char dl_argc_fits[sizeof dl_argc == DL_CTX_SLOTS + 1 ? 1 : -1];

typedef struct {
	void **vtbl;
	volatile LONG refs;
	int kind;
	void *resource;
	unsigned char desc[264];
} dl_obj;

static void *dl_dev, *dl_ctx, *dl_sc; /* the three watched objects */
static void *dl_dorig[DL_DEV_SLOTS], *dl_morig, *dl_gborig, *dl_rborig, *dl_porig;
static unsigned char *dl_scratch;
static unsigned dl_scratch_size;

static int dl_lost(void);
static void *dl_dead; /* the device found gone */

typedef long(__stdcall *dl_f2)(void *, void *);
typedef long(__stdcall *dl_f3)(void *, void *, void *);
typedef long(__stdcall *dl_f4)(void *, void *, void *, void *);
typedef long(__stdcall *dl_f5)(void *, void *, void *, void *, void *);
typedef long(__stdcall *dl_f6)(void *, void *, void *, void *, void *, void *);
typedef long(__stdcall *dl_f10)(void *, void *, void *, void *, void *, void *, void *, void *, void *, void *);
typedef unsigned long(__stdcall *dl_ref_fn)(void *);

/* ---- the stand-in objects: IUnknown, ID3D11DeviceChild and, per kind, what their callers can ask */
static long __stdcall dl_o_qi(void *s, const unsigned char *iid, void **out)
{
	static const unsigned char unknown[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46};
	if (!out)
		return (long)0x80004003; /* E_POINTER */
	*out = 0;
	for (int i = 0; i < 16; i++)
		if (iid[i] != unknown[i])
			return (long)0x80004002; /* E_NOINTERFACE */
	InterlockedIncrement(&((dl_obj *)s)->refs);
	*out = s;
	return 0;
}
static unsigned long __stdcall dl_o_addref(void *s)
{
	return (unsigned long)InterlockedIncrement(&((dl_obj *)s)->refs);
}
static unsigned long __stdcall dl_o_release(void *s)
{
	dl_obj *o = s;
	LONG n = InterlockedDecrement(&o->refs);
	if (!n) {
		if (o->resource)
			((dl_ref_fn)(*(void ***)o->resource)[2])(o->resource);
		HeapFree(GetProcessHeap(), 0, o);
	}
	return (unsigned long)n;
}
static void __stdcall dl_o_device(void *s, void **out)
{
	(void)s;
	if (out) {
		if (dl_dev)
			((dl_ref_fn)(*(void ***)dl_dev)[1])(dl_dev);
		*out = dl_dev;
	}
}
static long __stdcall dl_o_getdata(void *s, void *guid, unsigned *size, void *data)
{
	(void)s, (void)guid, (void)data;
	if (size)
		*size = 0;
	return (long)0x887A0002; /* DXGI_ERROR_NOT_FOUND */
}
static long __stdcall dl_o_setdata(void *s, void *guid, unsigned size, const void *data)
{
	(void)s, (void)guid, (void)size, (void)data;
	return 0;
}
static long __stdcall dl_o_setiface(void *s, void *guid, const void *iface)
{
	(void)s, (void)guid, (void)iface;
	return 0;
}
static void __stdcall dl_o_type(void *s, int *dim)
{
	if (dim)
		*dim = ((dl_obj *)s)->kind - DL_BUF + 1; /* D3D11_RESOURCE_DIMENSION: buffer 1, textures 2..4 */
}
static void __stdcall dl_o_setprio(void *s, unsigned p)
{
	(void)s, (void)p;
}
static unsigned __stdcall dl_o_prio(void *s)
{
	(void)s;
	return 0;
}
static void __stdcall dl_o_desc(void *s, void *out)
{
	dl_obj *o = s;
	for (unsigned i = 0; out && i < dl_desc_size[o->kind]; i++)
		((volatile unsigned char *)out)[i] = o->desc[i];
}
static void __stdcall dl_o_resource(void *s, void **out)
{
	dl_obj *o = s;
	if (out) {
		if (o->resource)
			((dl_ref_fn)(*(void ***)o->resource)[1])(o->resource);
		*out = o->resource;
	}
}
static unsigned __stdcall dl_o_datasize(void *s)
{
	(void)s;
	return 0;
}
#define DL_CHILD (void *)dl_o_qi, (void *)dl_o_addref, (void *)dl_o_release, (void *)dl_o_device, (void *)dl_o_getdata, (void *)dl_o_setdata, (void *)dl_o_setiface
static void *dl_resource_vtbl[] = {DL_CHILD, (void *)dl_o_type, (void *)dl_o_setprio, (void *)dl_o_prio, (void *)dl_o_desc};
static void *dl_view_vtbl[] = {DL_CHILD, (void *)dl_o_resource, (void *)dl_o_desc};
static void *dl_state_vtbl[] = {DL_CHILD, (void *)dl_o_desc};
static void *dl_query_vtbl[] = {DL_CHILD, (void *)dl_o_datasize, (void *)dl_o_desc};

static long dl_make(int kind, const void *desc, void *resource, void **out)
{
	if (!out)
		return 1; /* S_FALSE: only asked whether it would work */
	dl_obj *o = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *o);
	*out = o;
	if (!o)
		return (long)0x8007000E; /* E_OUTOFMEMORY */
	o->vtbl = kind <= DL_TEX3 ? dl_resource_vtbl : kind <= DL_DSV ? dl_view_vtbl : kind == DL_QUERY ? dl_query_vtbl : dl_state_vtbl;
	o->refs = 1, o->kind = kind;
	for (unsigned i = 0; desc && i < dl_desc_size[kind]; i++)
		((volatile unsigned char *)o->desc)[i] = ((const unsigned char *)desc)[i];
	if (resource) {
		((dl_ref_fn)(*(void ***)resource)[1])(resource);
		o->resource = resource;
	}
	return 0;
}

/* ---- the device's Create* methods: through while the device lives; a failure that turns out to be the loss, and everything
 * after it, gets a stand-in */
#define DL_THROUGH(I, TYPE, ...)                                          \
	if (s != dl_dev)                                                      \
		return ((TYPE)dl_dorig[I])(s, __VA_ARGS__);                       \
	if (s != dl_dead) { /* a healthy call is only looked at when it fails */ \
		long hr = ((TYPE)dl_dorig[I])(s, __VA_ARGS__);                    \
		if (hr >= 0 || !dl_lost())                                        \
			return hr;                                                    \
	}
#define DL_RESOURCE(I, KIND)                                              \
	static long __stdcall dl_c##I(void *s, void *desc, void *data, void *out) \
	{                                                                     \
		DL_THROUGH(I, dl_f4, desc, data, out)                             \
		return dl_make(KIND, desc, 0, out);                               \
	}
#define DL_VIEW(I, KIND)                                                  \
	static long __stdcall dl_c##I(void *s, void *res, void *desc, void *out) \
	{                                                                     \
		DL_THROUGH(I, dl_f4, res, desc, out)                              \
		return dl_make(KIND, desc, res, out);                             \
	}
#define DL_STATE(I, KIND)                                                 \
	static long __stdcall dl_c##I(void *s, void *desc, void *out)         \
	{                                                                     \
		DL_THROUGH(I, dl_f3, desc, out)                                   \
		return dl_make(KIND, desc, 0, out);                               \
	}
#define DL_SHADER(I)                                                      \
	static long __stdcall dl_c##I(void *s, void *code, void *len, void *link, void *out) \
	{                                                                     \
		DL_THROUGH(I, dl_f5, code, len, link, out)                        \
		return dl_make(DL_PLAIN, 0, 0, out);                              \
	}
DL_RESOURCE(3, DL_BUF)
DL_RESOURCE(4, DL_TEX1)
DL_RESOURCE(5, DL_TEX2)
DL_RESOURCE(6, DL_TEX3)
DL_VIEW(7, DL_SRV)
DL_VIEW(8, DL_UAV)
DL_VIEW(9, DL_RTV)
DL_VIEW(10, DL_DSV)
static long __stdcall dl_c11(void *s, void *elems, void *n, void *code, void *len, void *out)
{
	DL_THROUGH(11, dl_f6, elems, n, code, len, out)
	return dl_make(DL_PLAIN, 0, 0, out);
}
DL_SHADER(12)
DL_SHADER(13)
static long __stdcall dl_c14(void *s, void *code, void *len, void *decl, void *n, void *strides, void *ns, void *raster, void *link, void *out)
{
	DL_THROUGH(14, dl_f10, code, len, decl, n, strides, ns, raster, link, out)
	return dl_make(DL_PLAIN, 0, 0, out);
}
DL_SHADER(15)
DL_SHADER(16)
DL_SHADER(17)
DL_SHADER(18)
static long __stdcall dl_c19(void *s, void *out)
{
	DL_THROUGH(19, dl_f2, out)
	return dl_make(DL_PLAIN, 0, 0, out);
}
DL_STATE(20, DL_BLEND)
DL_STATE(21, DL_DSS)
DL_STATE(22, DL_RASTER)
DL_STATE(23, DL_SAMPLER)
DL_STATE(24, DL_QUERY)
DL_STATE(25, DL_QUERY)
DL_STATE(26, DL_QUERY)
static void *const dl_creates[DL_DEV_SLOTS] = {
    0, 0, 0, (void *)dl_c3, (void *)dl_c4, (void *)dl_c5, (void *)dl_c6, (void *)dl_c7, (void *)dl_c8, (void *)dl_c9,
    (void *)dl_c10, (void *)dl_c11, (void *)dl_c12, (void *)dl_c13, (void *)dl_c14, (void *)dl_c15, (void *)dl_c16,
    (void *)dl_c17, (void *)dl_c18, (void *)dl_c19, (void *)dl_c20, (void *)dl_c21, (void *)dl_c22, (void *)dl_c23,
    (void *)dl_c24, (void *)dl_c25, (void *)dl_c26, 0, 0};

/* ---- Map */
static unsigned dl_bits(unsigned f)
{
	if (f >= 1 && f <= 4)
		return 128;
	if (f >= 5 && f <= 8)
		return 96;
	if (f >= 9 && f <= 22)
		return 64;
	if ((f >= 48 && f <= 59) || f == 85 || f == 86 || f == 115)
		return 16;
	if (f >= 60 && f <= 65)
		return 8;
	return 32;
}
/* 1 = the rows and slices the resource's mip level has, as a card would lay them out without padding */
static int dl_layout(void *res, unsigned sub, unsigned *row, unsigned *depth, unsigned long long *bytes)
{
	int dim = 0;
	unsigned d[66];
	void **v = *(void ***)res;
	((void(__stdcall *)(void *, int *))v[7])(res, &dim);
	if (dim < 1 || dim > 4)
		return 0;
	((void(__stdcall *)(void *, void *))v[10])(res, d);
	if (dim == 1) {
		*row = *depth = d[0], *bytes = d[0];
		return 1;
	}
	unsigned w = d[0], h = dim == 2 ? 1 : d[1], z = dim == 4 ? d[2] : 1, mips = dim == 2 ? d[1] : dim == 3 ? d[2] : d[3];
	unsigned f = dim == 2 ? d[3] : d[4], mip = mips ? sub % mips : sub;
	if (mip > 16)
		mip = 16;
	w = w >> mip ? w >> mip : 1, h = h >> mip ? h >> mip : 1, z = z >> mip ? z >> mip : 1;
	if ((f >= 70 && f <= 84) || (f >= 94 && f <= 99)) /* block compressed: 4 x 4 pixels in 8 or 16 bytes */
		*row = (w + 3) / 4 * ((f >= 70 && f <= 72) || (f >= 79 && f <= 81) ? 8 : 16), h = (h + 3) / 4;
	else
		*row = (unsigned)(((unsigned long long)w * dl_bits(f) + 7) / 8);
	*depth = *row * h;
	*bytes = (unsigned long long)*row * h * z;
	return 1;
}
typedef struct {
	void *data;
	unsigned row, depth;
} dl_mapped;
static long __stdcall dl_map(void *s, void *res, unsigned sub, unsigned type, unsigned flags, dl_mapped *m)
{
	typedef long(__stdcall *fn)(void *, void *, unsigned, unsigned, unsigned, dl_mapped *);
	if (s != dl_ctx)
		return ((fn)dl_morig)(s, res, sub, type, flags, m);
	if (dl_dev != dl_dead) {
		long hr = ((fn)dl_morig)(s, res, sub, type, flags, m);
		if (hr >= 0 || !dl_lost())
			return hr;
	}
	unsigned row = 0, depth = 0;
	unsigned long long bytes = 0;
	if (!m)
		return 0; /* with a null pointer Map only makes the resource ready */
	if (!res || !dl_scratch || !dl_layout(res, sub, &row, &depth, &bytes) || bytes > dl_scratch_size) {
		m->data = 0, m->row = m->depth = 0;
		return (long)0x8007000E;
	}
	m->data = dl_scratch, m->row = row, m->depth = depth;
	return 0;
}

/* ---- the rest of the context: nothing, and "nothing bound" */
#define DL_NOP(N, ...) static long __stdcall dl_nop##N(__VA_ARGS__) { return 0; }
DL_NOP(1, void *a)
DL_NOP(2, void *a, int b)
DL_NOP(3, void *a, int b, int c)
DL_NOP(4, void *a, int b, int c, int d)
DL_NOP(5, void *a, int b, int c, int d, int e)
DL_NOP(6, void *a, int b, int c, int d, int e, int f)
DL_NOP(7, void *a, int b, int c, int d, int e, int f, int g)
DL_NOP(8, void *a, int b, int c, int d, int e, int f, int g, int h)
DL_NOP(9, void *a, int b, int c, int d, int e, int f, int g, int h, int i)
static void *const dl_nops[10] = {0, (void *)dl_nop1, (void *)dl_nop2, (void *)dl_nop3, (void *)dl_nop4, (void *)dl_nop5,
                                  (void *)dl_nop6, (void *)dl_nop7, (void *)dl_nop8, (void *)dl_nop9};
static void dl_none(void **p, unsigned n)
{
	for (unsigned i = 0; p && i < n && i < 128; i++)
		((void *volatile *)p)[i] = 0;
}
static long __stdcall dl_getdata(void *s, void *async, unsigned char *data, unsigned size, unsigned flags)
{
	(void)s, (void)async, (void)flags;
	for (unsigned i = 0; data && i < size; i++)
		((volatile unsigned char *)data)[i] = 0;
	return 0; /* "ready": a loop waiting for the card ends */
}
static float __stdcall dl_minlod(void *s, void *res)
{
	(void)s, (void)res;
	return 0;
}
static void __stdcall dl_get_one(void *s, void **p)
{
	(void)s;
	dl_none(p, 1);
}
static void __stdcall dl_get_range(void *s, unsigned start, unsigned n, void **p)
{
	(void)s, (void)start;
	dl_none(p, n);
}
static void __stdcall dl_get_shader(void *s, void **shader, void **classes, unsigned *n)
{
	(void)s, (void)classes;
	dl_none(shader, 1);
	if (n)
		*n = 0;
}
static void __stdcall dl_get_vb(void *s, unsigned start, unsigned n, void **b, unsigned *strides, unsigned *offsets)
{
	(void)s, (void)start;
	dl_none(b, n), dl_none((void **)strides, n), dl_none((void **)offsets, n);
}
static void __stdcall dl_get_ib(void *s, void **b, unsigned *format, unsigned *offset)
{
	(void)s;
	dl_none(b, 1), dl_none((void **)format, 1), dl_none((void **)offset, 1);
}
static void __stdcall dl_get_two(void *s, void **a, void **b)
{
	(void)s;
	dl_none(a, 1), dl_none(b, 1);
}
static void __stdcall dl_get_targets(void *s, unsigned n, void **rtv, void **dsv)
{
	(void)s;
	dl_none(rtv, n), dl_none(dsv, 1);
}
static void __stdcall dl_get_targets_uav(void *s, unsigned n, void **rtv, void **dsv, unsigned start, unsigned nu, void **uav)
{
	(void)s, (void)start;
	dl_none(rtv, n), dl_none(dsv, 1), dl_none(uav, nu);
}
static void __stdcall dl_get_blend(void *s, void **state, void **factor, void **mask)
{
	(void)s;
	dl_none(state, 1), dl_none(factor, 4), dl_none(mask, 1);
}
static void __stdcall dl_get_so(void *s, unsigned n, void **p)
{
	(void)s;
	dl_none(p, n);
}
static void __stdcall dl_get_counted(void *s, unsigned *n, void *p)
{
	(void)s, (void)p;
	if (n)
		*n = 0;
}
static long __stdcall dl_finish(void *s, int restore, void **list)
{
	(void)s, (void)restore;
	dl_none(list, 1);
	return (long)0x80004005; /* E_FAIL */
}
/* what answers context method i after the loss; 0 = the slot stays as it is */
static void *dl_muted(int i)
{
	switch (i) {
	case 29: return (void *)dl_getdata;
	case 56: return (void *)dl_minlod;
	case 72: case 73: case 75: case 77: case 81: case 84: case 85: case 87: case 88: case 97: case 99: case 100: case 101:
	case 103: case 104: case 105: case 106: case 108: case 109: return (void *)dl_get_range;
	case 74: case 76: case 82: case 98: case 102: case 107: return (void *)dl_get_shader;
	case 78: case 83: case 94: return (void *)dl_get_one;
	case 79: return (void *)dl_get_vb;
	case 80: return (void *)dl_get_ib;
	case 86: case 92: return (void *)dl_get_two;
	case 89: return (void *)dl_get_targets;
	case 90: return (void *)dl_get_targets_uav;
	case 91: return (void *)dl_get_blend;
	case 93: return (void *)dl_get_so;
	case 95: case 96: return (void *)dl_get_counted;
	case 114: return (void *)dl_finish;
	case DL_CTX_MAP: return (void *)dl_map; /* again: Direct3D rewrites entries of this table while it runs */
	case 112: return 0;   /* GetType tells the truth */
	}
	return i < 7 ? 0 : dl_nops[dl_argc[i] - '0'];
}

/* ---- the swap chain, after the loss only */
static long __stdcall dl_getbuffer(void *s, unsigned buffer, void *iid, void **out)
{
	if (s != dl_sc)
		return ((dl_f4)dl_gborig)(s, (void *)(UINT_PTR)buffer, iid, out);
	unsigned d[24] = {0}, t[11] = {0};
	((long(__stdcall *)(void *, void *))(*(void ***)s)[12])(s, d); /* GetDesc: width, height, ..., format at +16 */
	t[0] = d[0], t[1] = d[1], t[2] = t[3] = 1, t[4] = d[4], t[5] = 1, t[8] = 0x20;
	return dl_make(DL_TEX2, t, 0, out);
}
static long __stdcall dl_present(void *s, void *interval, void *flags)
{
	if (s != dl_sc)
		return ((dl_f3)dl_porig)(s, interval, flags);
	return 0;
}
static long __stdcall dl_resize(void *s, void *n, void *w, void *h, void *f, void *flags)
{
	if (s != dl_sc)
		return ((dl_f6)dl_rborig)(s, n, w, h, f, flags);
	return 0;
}

/* The tables are changed by one thread at a time: the first frame and a picture's error on another thread can both be in dl_watch (2026-12-29, an outside
 * review). Two at once could take IRoN's own function for the original, which would then call itself for ever, or write while the other
 * has just made the page read-only again. Whoever holds it asks nothing that takes it again. */
static volatile LONG dl_busy;
static void dl_lock(void)
{
	while (InterlockedExchange(&dl_busy, 1))
		Sleep(0);
}
static void dl_unlock(void) { InterlockedExchange(&dl_busy, 0); }

/* one entry of an object's table; the old one is kept the first time. Read once: what is compared is what is kept */
static void dl_slot(void *obj, int i, void *fn, void **old)
{
	void **slot = *(void ***)obj + i, *was = *(void *volatile *)slot;
	if (was == fn)
		return;
	if (old)
		*old = was;
	write_code((unsigned char *)slot, (const unsigned char *)&fn, 4);
}

/* from the first frame on: the Create* methods and Map go through here */
static void dl_watch(unsigned char *sys)
{
	void *dev = *(void **)(sys + DL_SYS_DEVICE), *ctx = *(void **)(sys + DL_SYS_CONTEXT);
	if (!dev || !ctx || (dev == dl_dev && ctx == dl_ctx))
		return;
	dl_lock();
	if (dev == dl_dev && ctx == dl_ctx) { /* the other thread has done it */
		dl_unlock();
		return;
	}
	for (int i = 3; i < DL_DEV_SLOTS; i++)
		if (dl_creates[i])
			dl_slot(dev, i, dl_creates[i], &dl_dorig[i]);
	dl_dev = dev; /* after the originals: a thunk called in between passes through */
	dl_slot(ctx, DL_CTX_MAP, (void *)dl_map, &dl_morig);
	dl_ctx = ctx;
	dl_unlock();
	/* the tests make these answer as a removed device does */
	logline("graphics driver restart: watching the device (CreateBuffer=%p CreateTexture2D=%p CreateShaderResourceView=%p "
	        "CreateRenderTargetView=%p CreateDepthStencilView=%p Map=%p)",
	        dl_dorig[3], dl_dorig[5], dl_dorig[7], dl_dorig[9], dl_dorig[10], dl_morig);
}

/* the device is gone: scratch memory for Map, and nothing else of the context or swap chain does anything */
static void dl_mute(unsigned char *sys)
{
	for (unsigned size = DL_SCRATCH_MAX; !dl_scratch && size >= 0x400000u; size /= 4)
		if ((dl_scratch = VirtualAlloc(0, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) != 0)
			dl_scratch_size = size;
	for (int i = 7; dl_ctx && i < DL_CTX_SLOTS; i++) {
		void *fn = dl_muted(i);
		if (fn)
			dl_slot(dl_ctx, i, fn, 0);
	}
	void *sc = *(void **)(sys + DL_SYS_SWAPCHAIN);
	if (sc) {
		dl_slot(sc, 8, (void *)dl_present, &dl_porig);
		dl_slot(sc, 9, (void *)dl_getbuffer, &dl_gborig);
		dl_slot(sc, 13, (void *)dl_resize, &dl_rborig);
		dl_sc = sc;
	}
}
