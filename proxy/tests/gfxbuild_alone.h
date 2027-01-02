/* what gfxland.c takes from the rest of the core, for gfxbuild_alone.c only */
static void logline(const char *f, ...)
{
	va_list v;
	va_start(v, f), printf("log: "), vprintf(f, v), printf("\n"), va_end(v);
}
static int bytes_are(const void *at, const char *is) { (void)at, (void)is; return 0; }
static void ga_tick(DWORD now) { (void)now; }
static int write_code(void *at, const void *to, int n) { (void)at, (void)to, (void)n; return 0; }
#define THISCALL __attribute__((thiscall))
#define GFX_REL(p) do { if (p) { ((IUnknown *)(p))->lpVtbl->Release((IUnknown *)(p)); (p) = NULL; } } while (0)
static struct { void *only; int only_by; } gfx_g;
#include "../gfxland.c"
/* no figures here (gfxunit.c) */
static void unit_frame(void) {}
static void unit_draw(void) {}
static void unit_stop(void) {}
static void unit_config(const char *ini) { (void)ini; }
