/* The small map's ground, made as smooth as the screen can show it. Knows nothing of the game, so groundtest.py can test it alone.
 * The game draws the whole map from above into a square texture and lays that square on its corner: top = (0,0), right = (N,0), left = (0,N). One dot of the screen covers many texels, and the game takes
 * one of them: that is the grain. Here every texel becomes the mean of what one dot of the screen covers, so nothing moves and nothing is invented.
 * One dot to the right is +px texels in u and -px in v; one dot down is +py in both. So: one pass along (1,1), one along (1,-1). */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#define GROUND_TAPS 128
typedef float GV __attribute__((vector_size(16)));
static int ground_weights(float *w, double step) /* Lanczos with two lobes, step texels to a dot; how many to each side */
{
	if (step < 1) step = 1;
	int n = (int)(2 * step);
	if (n >= GROUND_TAPS) n = GROUND_TAPS - 1;
	for (int i = 0; i <= n; i++) {
		double x = i / step * 3.14159265358979323846;
		w[i] = (float)(i ? sin(x) / x * sin(x / 2) / (x / 2) : 1);
	}
	return n;
}
static void ground_pass(const unsigned char *from, int fp, unsigned char *to, int tp, int N, int dv, const float *w, int n) /* along (1, dv) */
{
	for (int v = 0; v < N; v++) {
		unsigned char *o = to + v * tp;
		for (int u = 0; u < N; u++, o += 4) {
			GV s = {0, 0, 0, 0};
			float t = 0;
			int a = u < n ? u : n, b = N - 1 - u < n ? N - 1 - u : n; /* how far back and on it stays in the picture */
			int before = dv > 0 ? v : N - 1 - v, after = dv > 0 ? N - 1 - v : v;
			if (a > before) a = before;
			if (b > after) b = after;
			const unsigned char *q = from + (v - a * dv) * fp + (u - a) * 4;
			for (int i = -a; i <= b; i++, q += dv * fp + 4) {
				float k = w[i < 0 ? -i : i];
				GV c = {q[0], q[1], q[2], q[3]};
				s += c * k, t += k;
			}
			for (int c = 0; c < 4; c++) {
				float f = s[c] / t + .5f;
				o[c] = f < 0 ? 0 : f > 255 ? 255 : (unsigned char)f;
			}
		}
	}
}
/* The land's own small pattern (sand, waves, grass) is still as fine as the dots: grain to the eye. So each place moves towards its neighbours up to three dots away, but only towards those of nearly its own
 * colour: a coast, a river or a wood keeps its edge and its place. Along both sides of the diamond, one after the other. */
#define GROUND_NEAR 3
typedef int GI __attribute__((vector_size(16)));
typedef GI GU __attribute__((aligned(4)));
static void ground_calm(const unsigned char *from, int fp, unsigned char *to, int tp, int N, int dv, double step, double apart) /* four dots at a time: in a match nobody may notice it */
{
	const float cut = (float)(1 / (apart * apart * 5)); /* 1 for the same colour, 0 from 2.2 times apart on */
	for (int v = 0; v < N; v++) {
		const unsigned char *q = from + v * fp;
		unsigned char *o = to + v * tp;
		int rows[GROUND_NEAR * 2 + 1], cols[GROUND_NEAR * 2 + 1], n = 0;
		float g[GROUND_NEAR * 2 + 1];
		for (int i = -GROUND_NEAR; i <= GROUND_NEAR; i++) {
			int at = (int)floor(i * step + .5);
			if ((unsigned)(v + at * dv) < (unsigned)N) rows[n] = v + at * dv, cols[n] = at, g[n++] = (float)exp(-i * i / 4.5);
		}
		for (int u = 0; u < N; u += 4) {
			GI p = *(const GU *)(q + u * 4);
			GV p0 = __builtin_convertvector(p & 255, GV), p1 = __builtin_convertvector(p >> 8 & 255, GV), p2 = __builtin_convertvector(p >> 16 & 255, GV), r0 = {0}, r1 = {0}, r2 = {0}, t = {0};
			for (int i = 0; i < n; i++) {
				int x = u + cols[i];
				if (x <= -4 || x >= N) continue;
				GI c, in = {-1, -1, -1, -1};
				if (x >= 0 && x + 4 <= N) c = *(const GU *)(from + rows[i] * fp + x * 4);
				else for (int k = 0; k < 4; k++) in[k] = -((unsigned)(x + k) < (unsigned)N), c[k] = in[k] ? *(const int *)(from + rows[i] * fp + (x + k) * 4) : 0;
				GV c0 = __builtin_convertvector(c & 255, GV), c1 = __builtin_convertvector(c >> 8 & 255, GV), c2 = __builtin_convertvector(c >> 16 & 255, GV);
				const GI plus = {0x7FFFFFFF, 0x7FFFFFFF, 0x7FFFFFFF, 0x7FFFFFFF};
				GV d = (GV)((GI)(c0 - p0) & plus) + (GV)((GI)(c1 - p1) & plus) + (GV)((GI)(c2 - p2) & plus), k = 1 - d * d * cut;
				k = (GV)((GI)k & (k > 0) & in), k = k * k * g[i];
				r0 += c0 * k, r1 += c1 * k, r2 += c2 * k, t += k;
			}
			*(GU *)(o + u * 4) = __builtin_convertvector(r0 / t + .5f, GI) | __builtin_convertvector(r1 / t + .5f, GI) << 8 | __builtin_convertvector(r2 / t + .5f, GI) << 16 | (p & (int)0xFF000000);
		}
	}
}
#ifndef GROUND_FAR
#define GROUND_FAR 28 /* 24 to 30: tried on the real ground of a match; from 40 on hills lose their edge */
#endif
/* raw -> out, both N x N with four bytes a texel; half = half the diamond's width and height on the screen, in dots of the screen; tmp = N * N * 4 bytes */
static void ground_smooth(const unsigned char *raw, int rp, unsigned char *out, int op, unsigned char *tmp, int N, double half_w, double half_h)
{
	float w[GROUND_TAPS];
	int n = ground_weights(w, N / (2 * half_h));
	ground_pass(raw, rp, tmp, N * 4, N, 1, w, n);
	n = ground_weights(w, N / (2 * half_w));
	ground_pass(tmp, N * 4, out, op, N, -1, w, n);
	for (int k = 0; GROUND_FAR && k < 2; k++) ground_calm(out, op, tmp, N * 4, N, 1, N / (2 * half_h), GROUND_FAR), ground_calm(tmp, N * 4, out, op, N, -1, N / (2 * half_w), GROUND_FAR);
}
static void ground_plain(const unsigned char *raw, int rp, unsigned char *out, int op, int N, int fine) /* as the game's own of N / fine texels a side: for the game's own look */
{
	for (int v = 0; v < N; v++) for (int u = 0; u < N; u++) memcpy(out + v * op + u * 4, raw + (v / fine * fine + fine / 2) * rp + (u / fine * fine + fine / 2) * 4, 4);
}
