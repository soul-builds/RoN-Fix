/* what gfxland.c's art needs to know of the mountains (gfxhill.c) */
#define LAND_HILLS 400  /* mountains on a map */
#define LAND_FORMS 16
#define HILL_TOP 1800.f /* hills.py: TOP */
#define HILL_CELL 32    /* points of the picture along a square's side */
struct land_hill { int x, y, nx, ny; float u0, v0, px; int points; float hi[3], sum; unsigned char cell[512]; }; /* on the sheet (points), its squares; its left and top edge, units per point; to know the form by; which squares have something in them */
struct hill_v { float at[3], uv[2], t; }; /* the place on flat land it is seen over; how much nearer than that the game's own surface is */
static struct land_hill land_hill[LAND_FORMS];
static struct {
	const void *of; /* the game's list this was made from */
	int n, ok, not_ours, type[LAND_HILLS], first[LAND_HILLS], sum[LAND_HILLS];
	float at[LAND_HILLS][3];
	int idx[LAND_FORMS], n_idx[LAND_FORMS]; /* the squares of each form */
	int shown, order[LAND_HILLS];
} HL;
static struct { float *h; int nx, ny; float x0, y0; } hill_form[LAND_FORMS]; /* the game's own points, on their grid */
static int land_hills_here; /* 1: this picture has IRoN's mountains, the game's stay away; 0 again after the landscape */
