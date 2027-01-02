/* ------------------------------------------------------------------ how a vehicle or gun of ours moves, from where the game draws it
 * For the unit renderer (gfxunit.c); reads nothing by itself, writes nothing of the game's and uses no random numbers. Notes:
 * reverse/unit-motion.md.
 *
 * Most vehicles have ONE animation for standing and driving, so the clip never says which it is. The way does: between two pictures the
 * figure went so far along its own front and turned so much. From that: how far each track and wheel has rolled, and how the hull leans.
 *
 *   travel     how far a side rolled. Only its remainder is seen (one link is like the next), so it may begin anywhere: after a load,
 *              a jump in a recording or a unit out of sight for a while it goes on from what it was, and nothing shows.
 *   the lean   needs a little history (speed before). After such a break it begins at rest AT THE SPEED THE GAME GIVES, so a tank that is
 *              already rolling does not nod.
 *   the clock  is the game's drawn time, not the PC's: paused = the same time again = nothing moves, a picture drawn twice moves once.
 *   the ground is a fixed bumpiness of the place, so a halted vehicle stays as it stands and two PCs may differ without harm.
 *   the shot   is worked out from the time since it alone. */
#ifndef UNITDRIVE_H
#define UNITDRIVE_H

#define DRIVE_MAX 4096     /* vehicles remembered; a power of two */
#define DRIVE_BREAK 400    /* ms of game time without a picture of it: start anew */
#define DRIVE_LOOP 4096.0f /* the travel starts again here: a multiple of every link and tread pattern (whole model units) */

struct drive_in {
	unsigned id;      /* owner, unit and crew number, never 0 */
	int clock;        /* the game's drawn time in ms: ticks * 200 / 3 + the time since the last tick */
	float x, y, yaw;  /* where it is drawn, in the map's units, and its front in radians: it looks along (sin yaw, -cos yaw) */
	float vx, vy;     /* the game's own last step, the map's units a second: place now - place a tick ago, times 15 */
	float scale;      /* the map's units for one unit of the model */
	float gauge;      /* half the width between the tracks or wheels, model units */
	float length;     /* half the length on the ground, model units */
	float weight;     /* 1 a tank, 0.3 a jeep: how slowly and how far it leans */
	float shot;       /* seconds since it fired, less than 0: it did not */
	float gun;        /* where the gun points against the hull, radians; and how hard it kicks, 1 a tank's gun */
	float kick;
};
struct drive_out {
	float left, right; /* how far each side has rolled, model units, 0 to DRIVE_LOOP; forwards grows. Wheel: angle = way / radius */
	float speed;       /* model units a second along the front, less than 0 backwards */
	float turning;     /* radians a second */
	float pitch, roll; /* the hull against its running gear, radians: + pitch nose down, + roll its left side down */
	float heave;       /* model units */
	float recoil;      /* the barrel's way back, 0..1 */
	int moving;        /* tracks or wheels roll */
};
struct drive_was {
	unsigned id;
	int clock;
	float x, y, yaw;
	float speed, turn;             /* smoothed */
	float pitch, vpitch, roll, vroll;
	struct drive_out out;
};
struct drive {
	struct drive_was was[DRIVE_MAX];
};

static float drive_abs(float a) { return a < 0 ? -a : a; }
static float drive_clamp(float a, float m) { return a > m ? m : a < -m ? -m : a; }
static float drive_floor(float a)
{
	float f = (float)(int)a;
	return f > a ? f - 1 : f;
}
static float drive_wrap(float a) /* an angle to -pi..pi */
{
	return a - 6.2831853f * drive_floor(a / 6.2831853f + .5f);
}
static float drive_loop(float a)
{
	a -= DRIVE_LOOP * drive_floor(a / DRIVE_LOOP);
	return a >= DRIVE_LOOP ? 0 : a;
}
static float drive_sin(float a) /* good to 0.001, enough for a lean */
{
	a = drive_wrap(a);
	if (a > 1.5707963f)
		a = 3.1415927f - a;
	else if (a < -1.5707963f)
		a = -3.1415927f - a;
	float s = a * a;
	return a * (1 - s * (.16666667f - s * (.0083333f - s * .000198f)));
}
static float drive_fade(float x) /* e^-x for x >= 0 */
{
	if (x > 12)
		return 0;
	x = 1 + x / 16 * (1 + x / 32 * (1 + x / 48));
	x *= x, x *= x, x *= x, x *= x;
	return 1 / x;
}
/* the ground's small bumps, -1..1, the same at a place for ever; cells of about half a tank */
static float drive_bump(float x, float y)
{
	float c[2][2], fx = drive_floor(x), fy = drive_floor(y), u = x - fx, v = y - fy;
	for (int i = 0; i < 2; i++)
		for (int j = 0; j < 2; j++) {
			unsigned h = (unsigned)((int)fx + i) * 374761393u + (unsigned)((int)fy + j) * 668265263u;
			h = (h ^ h >> 13) * 1274126177u;
			c[i][j] = (float)((h ^ h >> 16) & 1023) / 511.5f - 1;
		}
	u = u * u * (3 - 2 * u), v = v * v * (3 - 2 * v);
	return (c[0][0] * (1 - u) + c[1][0] * u) * (1 - v) + (c[0][1] * (1 - u) + c[1][1] * u) * v;
}

/* one vehicle in one picture */
static struct drive_out drive_step(struct drive *d, const struct drive_in *in)
{
	struct drive_was *w = NULL, *old = NULL;
	float sn = drive_sin(in->yaw), cs = drive_sin(in->yaw + 1.5707963f), dt;
	float game = (in->vx * sn - in->vy * cs) / in->scale; /* the speed the game itself gives */
	unsigned at = in->id * 2654435761u >> 20;
	for (int i = 0; i < 8 && !w; i++) { /* its place, a free one, or that of the one not seen for longest */
		struct drive_was *q = &d->was[(at + (unsigned)i) & (DRIVE_MAX - 1)];
		if (q->id == in->id || !q->id)
			w = q;
		else if (!old || (unsigned)(in->clock - q->clock) > (unsigned)(in->clock - old->clock))
			old = q;
	}
	if (!w)
		w = old, w->id = 0;
	int ms = (int)((unsigned)in->clock - (unsigned)w->clock);
	float dx = in->x - w->x, dy = in->y - w->y, turned = drive_wrap(in->yaw - w->yaw);
	/* nothing in the game drives more than 120 of the map's units a tick; a larger step is another place in time, or another unit */
	float far = 120 * 15 * .001f * (float)(ms > 0 ? ms : 0) + 30;
	if (w->id != in->id || ms < 0 || ms > DRIVE_BREAK || dx * dx + dy * dy > far * far) {
		float l = w->id == in->id ? w->out.left : 0, r = w->id == in->id ? w->out.right : 0;
		*w = (struct drive_was){.id = in->id, .clock = in->clock, .x = in->x, .y = in->y, .yaw = in->yaw, .speed = game};
		w->out.left = l, w->out.right = r, w->out.speed = game, w->out.moving = drive_abs(game) > .5f;
		dt = 0;
	} else if (ms > 0) {
		dt = (float)ms * .001f;
		float half = drive_wrap(w->yaw + turned * .5f), hs = drive_sin(half), hc = drive_sin(half + 1.5707963f);
		float way = (dx * hs - dy * hc) / in->scale, side = turned * in->gauge; /* sideways slips are not rolled */
		w->out.left = drive_loop(w->out.left + way - side);
		w->out.right = drive_loop(w->out.right + way + side);
		w->x = in->x, w->y = in->y, w->yaw = in->yaw, w->clock = in->clock;
		/* the speed goes in steps from tick to tick: smoothed over a tenth of a second, its change moves the hull */
		float k = 1 - drive_fade(dt / .1f), v = way / dt, t = turned / dt, was = w->speed;
		w->speed += (v - w->speed) * k, w->turn += (t - w->turn) * k;
		float push = drive_clamp((w->speed - was) / dt, 400), aim[2] = {-push * .00022f, w->speed * w->turn * .00030f};
		float *lean[2] = {&w->pitch, &w->roll}, *go[2] = {&w->vpitch, &w->vroll};
		float hz = 6.2831853f * (2.1f - .8f * in->weight); /* a spring with a little too weak a damper: one soft swing after */
		int n = ms / 8 + 1;
		float h = dt / (float)n;
		for (int a = 0; a < 2; a++) {
			float to = drive_clamp(aim[a] * (.6f + .6f * in->weight), .07f);
			for (int i = 0; i < n; i++) {
				*go[a] += (hz * hz * (to - *lean[a]) - 2 * .42f * hz * *go[a]) * h;
				*lean[a] += *go[a] * h;
			}
		}
		w->out.speed = w->speed, w->out.turning = w->turn;
		w->out.moving = drive_abs(way) + drive_abs(side) > .02f * dt * 60;
	}
	struct drive_out o = w->out;
	/* what hangs on place and shot alone, worked out anew each time */
	float cell = 26 * in->scale, lx = sn * in->length * in->scale, ly = -cs * in->length * in->scale, gx = cs * in->gauge * in->scale,
	      gy = sn * in->gauge * in->scale;
	float fr = drive_bump((in->x + lx) / cell, (in->y + ly) / cell), bk = drive_bump((in->x - lx) / cell, (in->y - ly) / cell);
	float le = drive_bump((in->x + gx) / cell, (in->y + gy) / cell), ri = drive_bump((in->x - gx) / cell, (in->y - gy) / cell);
	o.pitch = w->pitch + (bk - fr) * .010f, o.roll = w->roll + (ri - le) * .008f;
	o.heave = (fr + bk + le + ri) * .06f;
	o.recoil = 0;
	if (in->shot >= 0 && in->shot < 4) { /* back in a twentieth of a second, forward again in about one; the hull rocks away from the gun */
		float s = in->shot, q = s < .05f ? s / .05f : drive_fade((s - .05f) / .28f);
		o.recoil = q > 1 ? 1 : q;
		float rock = .034f * in->kick * drive_fade(s / .38f) * drive_sin(6.2831853f * (1.9f - .5f * in->weight) * s);
		o.pitch -= rock * drive_sin(in->gun + 1.5707963f), o.roll -= rock * drive_sin(in->gun);
		o.heave -= .25f * in->kick * drive_fade(s / .2f) * (s < .05f ? s / .05f : 1);
	}
	return o;
}

/* Walking figures: which of a unit's gaits fits its real speed, and how much of the next one. v[]: the speeds they were made for, rising,
 * model units a second. All gaits of a unit put their feet down at the same moments, so two of them can be mixed. */
static int drive_gait(const float *v, int n, float speed, float *next)
{
	int i = 0;
	*next = 0;
	while (i < n - 2 && speed > v[i + 1])
		i++;
	if (n > 1 && speed > v[i]) {
		*next = (speed - v[i]) / (v[i + 1] - v[i]);
		if (*next > 1)
			*next = 1;
	}
	return i;
}
#endif
