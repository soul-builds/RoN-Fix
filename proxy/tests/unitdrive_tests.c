/* How a vehicle of ours moves (unitdrive.h), without the game: i686-w64-mingw32-clang -O2 -Wall -Wextra tests/unitdrive_tests.c
 * A made-up game: 15 ticks a second, pictures in between, places drawn on the straight line between two ticks. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../unitdrive.h"

static int bad, checks;
#define CHECK(c, ...) (checks++, (c) ? 0 : (bad++, printf("  FAILED line %d: ", __LINE__), printf(__VA_ARGS__), puts("")))

static struct drive D;
static struct drive_in at(int clock, double x, double y, double yaw, double vx, double vy)
{
	struct drive_in in = {77, clock, (float)x, (float)y, (float)yaw, (float)vx, (float)vy, 5.f, 9.f, 16.f, 1.f, -1.f, 0.f, 1.f};
	return in;
}
/* the shortest way from a to b on the loop */
static double way(double a, double b)
{
	double d = fmod(b - a + 1.5 * DRIVE_LOOP, DRIVE_LOOP) - .5 * DRIVE_LOOP;
	return d;
}

/* drives along yaw at v map units a second from clock a to b, a picture every ms */
static struct drive_out run(int a, int b, int ms, double yaw, double v, double x0, double *left)
{
	struct drive_out o = {0}, p = {0};
	*left = 0;
	for (int t = a; t <= b; t += ms) {
		double s = v * (t - a) / 1000.;
		struct drive_in in = at(t, x0 + s * sin(yaw), 5000 - s * cos(yaw), yaw, v * sin(yaw), -v * cos(yaw));
		p = o, o = drive_step(&D, &in);
		if (t > a)
			*left += way(p.left, o.left);
	}
	return o;
}

int main(void)
{
	double l;
	struct drive_in in;
	struct drive_out o, p;

	puts("the way rolled is the way gone, at every number of pictures a second, in every direction");
	for (int ms = 4; ms <= 100; ms += 16)
		for (double yaw = -3; yaw < 3.2; yaw += .7) {
			memset(&D, 0, sizeof D);
			o = run(1000, 5000, ms, yaw, 540, 9000, &l);
			double want = 540. / 5 * (4000 / ms * ms) / 1000.;
			CHECK(fabs(l - want) < .4, "ms %d yaw %.1f: rolled %.2f, gone %.2f", ms, yaw, l, want);
			CHECK(o.moving && fabs(o.speed - 108) < 2, "speed %.1f", o.speed);
			CHECK(fabs(o.pitch) < .02, "an even way: no lean, %.3f", o.pitch);
		}
	puts("backwards rolls backwards");
	memset(&D, 0, sizeof D);
	run(0, 2000, 16, 1, -300, 9000, &l);
	CHECK(l < -115, "%.1f", l);

	puts("standing: one clip for standing and driving, nothing rolls and nothing leans for ever");
	memset(&D, 0, sizeof D);
	in = at(0, 700, 700, .3, 0, 0), p = drive_step(&D, &in);
	for (int t = 16; t < 60000; t += 16) {
		in.clock = t, o = drive_step(&D, &in);
		CHECK(o.left == p.left && o.right == p.right && !o.moving && o.pitch == p.pitch && o.roll == p.roll && o.heave == p.heave, "moved at %d", t);
	}

	puts("turning on the spot: the tracks run against each other");
	memset(&D, 0, sizeof D);
	in = at(0, 700, 700, 3.0, 0, 0), p = drive_step(&D, &in);
	double sl = 0, sr = 0;
	for (int t = 20; t <= 2000; t += 20) { /* through the seam at pi */
		in.clock = t, in.yaw = (float)(3.0 + t * .0005), in.yaw = in.yaw > 3.14159f ? in.yaw - 6.2831853f : in.yaw;
		o = drive_step(&D, &in), sl += way(p.left, o.left), sr += way(p.right, o.right), p = o;
	}
	CHECK(fabs(sr - 9) < .1 && fabs(sl + 9) < .1 && o.moving, "left %.2f right %.2f, 9 wanted", sl, sr);

	puts("pause: the same time again changes nothing, also while rolling; a picture drawn twice counts once");
	memset(&D, 0, sizeof D);
	run(0, 1504, 16, 0, 540, 100, &l);
	in = at(1520, 100, 5000 - 540 * 1.52, 0, 0, -540), p = drive_step(&D, &in);
	for (int i = 0; i < 500; i++)
		o = drive_step(&D, &in), CHECK(!memcmp(&o, &p, sizeof o), "paused picture %d differs", i);
	in = at(1536, 100, 5000 - 540 * 1.536, 0, 0, -540), o = drive_step(&D, &in);
	CHECK(fabs(way(p.left, o.left) - 540 * .016 / 5) < .05 && fabs(o.pitch - p.pitch) < .01, "goes on after the pause: %.3f", way(p.left, o.left));

	puts("a jump in a recording, forwards, backwards, and the same clock elsewhere: no wild roll, no nod, right speed at once");
	const int to[3] = {1536 + 90000, 200, 1700};
	for (int i = 0; i < 3; i++) {
		memset(&D, 0, sizeof D);
		run(0, 1536, 16, 0, 540, 100, &l);
		in = at(1536, 100, 5000 - 540 * 1.536, 0, 0, -540), p = drive_step(&D, &in);
		in = at(to[i], 20000, 9000, 2, 540 * sin(2), -540 * cos(2)), o = drive_step(&D, &in);
		CHECK(way(p.left, o.left) == 0, "rolled %.2f over the jump", way(p.left, o.left));
		CHECK(fabs(o.speed - 108) < 1 && o.moving, "speed after the jump %.1f", o.speed);
		for (int t = 16; t <= 800; t += 16) {
			in = at(to[i] + t, 20000 + .54 * t * sin(2), 9000 - .54 * t * cos(2), 2, 540 * sin(2), -540 * cos(2)), o = drive_step(&D, &in);
			CHECK(fabs(o.pitch) < .022, "nods %.3f %d ms after the jump", o.pitch, t);
		}
	}
	puts("after a load: another vehicle under the same number");
	memset(&D, 0, sizeof D);
	run(0, 1536, 16, 0, 540, 100, &l);
	in = at(1552, 30000, 30000, 1, 0, 0), o = drive_step(&D, &in);
	CHECK(!o.moving && o.speed == 0, "a standing one after a rolling one: %.1f", o.speed);
	p = o, in.clock += 16, o = drive_step(&D, &in);
	CHECK(o.left == p.left && !o.moving, "stands");

	puts("starting and halting: it leans, once and little, and comes to rest");
	memset(&D, 0, sizeof D);
	double s = 0, v = 0, most = 0, least = 0, x = 0, px = 0;
	for (int t = 0; t < 9000; t += 16) { /* ticks of 66.7 ms; the place between two ticks */
		int k = t * 3 / 200;
		static int was = -1;
		if (k != was)
			was = k, px = x, v = k >= 15 && k < 75 ? 36 : 0, x += v;
		s = px + (x - px) * (t * 3 % 200) / 200.;
		in = at(t, 50000, 90000 - s, 0, 0, -v * 15), o = drive_step(&D, &in);
		if (o.pitch > most) most = o.pitch;
		if (o.pitch < least) least = o.pitch;
	}
	CHECK(most > .02 && most < .1 && least < -.02 && least > -.1, "nose down %.3f, up %.3f", most, least);
	CHECK(fabs(o.speed) < .01 && !o.moving, "halted");
	in = at(9008, 50000, 90000 - s, 0, 0, 0), p = drive_step(&D, &in);
	CHECK(fabs(p.pitch - o.pitch) < 1e-4, "at rest");

	puts("the lean does not depend on the number of pictures a second");
	double lean[2];
	for (int q = 0; q < 2; q++) {
		int ms = q ? 48 : 8;
		memset(&D, 0, sizeof D);
		for (int t = 0; t <= 960; t += ms) {
			double g = t < 480 ? 0 : (t - 480) * .54;
			in = at(t, 0, 90000 - g, 0, 0, 0), o = drive_step(&D, &in);
		}
		lean[q] = o.speed;
	}
	CHECK(fabs(lean[0] - lean[1]) < 3, "%.2f and %.2f", lean[0], lean[1]);

	puts("the shot: back at once, forward slowly, from the time alone");
	memset(&D, 0, sizeof D);
	in = at(0, 700, 700, 0, 0, 0), p = drive_step(&D, &in);
	in.shot = .05f, o = drive_step(&D, &in);
	CHECK(o.recoil > .99f, "%.2f", o.recoil);
	in.shot = .15f, o = drive_step(&D, &in);
	CHECK(o.pitch < p.pitch - .005 && fabs(o.roll - p.roll) < .001, "gun ahead: nose up, %.3f", o.pitch - p.pitch);
	in.gun = 1.5707963f, o = drive_step(&D, &in);
	CHECK(fabs(o.pitch - p.pitch) < .001 && fabs(o.roll - p.roll) > .005, "gun to the side: it rolls, %.3f", o.roll - p.roll);
	in.shot = 3.5f, o = drive_step(&D, &in);
	CHECK(o.recoil < .001f && fabs(o.pitch - p.pitch) < .001, "over");

	puts("a full table, broken numbers, a clock past its end");
	memset(&D, 0, sizeof D);
	for (unsigned i = 1; i < 3 * DRIVE_MAX; i++)
		in = at((int)i, i * 7., 0, 0, 0, 0), in.id = i * 65537u, o = drive_step(&D, &in), CHECK(o.left == 0 && o.right == 0, "%u", i);
	memset(&D, 0, sizeof D);
	in = at(0x7ffffff0, 0, 0, 0, 0, 0), drive_step(&D, &in);
	in = at((int)0x80000000u, 0, -8.64, 0, 0, -540), o = drive_step(&D, &in);
	CHECK(fabs(o.left - 1.73) < .02, "over the clock's end: %.2f", o.left);

	puts("walking gaits: which one, and how much of the next");
	static const float vs[3] = {34, 68, 90};
	float f;
	CHECK(drive_gait(vs, 3, 20, &f) == 0 && f == 0, "slow");
	CHECK(drive_gait(vs, 3, 51, &f) == 0 && fabsf(f - .5f) < .01f, "between");
	CHECK(drive_gait(vs, 3, 79, &f) == 1 && fabsf(f - .5f) < .01f, "between");
	CHECK(drive_gait(vs, 3, 200, &f) == 1 && f == 1, "faster than any");
	CHECK(drive_gait(vs, 1, 50, &f) == 0 && f == 0, "only one");

	printf("%d checks, %d failed\n", checks, bad);
	return bad != 0;
}
