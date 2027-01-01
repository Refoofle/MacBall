// Feeds the motion logic a made-up laptop with its sensor mounted every which way.
#include "../src/motion.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int fails;
#define OK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static double M[3][3], sign, t;                                              // sensor axes in laptop coordinates
static motion m;
static double slaps, shakes;
// The laptop: x right, y towards the person, z up. Tipped by (tx,ty) in g, pushed by (ax,ay) in g, for some seconds.
static void lie(double seconds, double tx, double ty, double ax, double ay, double az, double sens) {
    for (double e = t + seconds; t < e;) {
        t += .008;
        double down[3] = {tx, ty, -sqrt(1 - tx * tx - ty * ty)}, f[3] = {down[0] - ax, down[1] - ay, down[2] - az}, r[3];
        for (int i = 0; i < 3; i++) { r[i] = (rand() % 100 - 50) / 6000.0; for (int k = 0; k < 3; k++) r[i] += sign * M[i][k] * f[k]; }
        motion_sample(&m, t, r, (motion_wants){sens, slaps, shakes});
    }
}
static void mount(int seed) {                                                // any rotation, mirrored or not
    srand(seed); double a[3], b[3];
    for (int i = 0; i < 3; i++) { a[i] = rand() % 200 - 99.5; b[i] = rand() % 200 - 99.5; }
    double n = sqrt(a[0]*a[0]+a[1]*a[1]+a[2]*a[2]), d = 0; for (int i = 0; i < 3; i++) a[i] /= n;
    for (int i = 0; i < 3; i++) d += a[i] * b[i]; for (int i = 0; i < 3; i++) b[i] -= d * a[i];
    n = sqrt(b[0]*b[0]+b[1]*b[1]+b[2]*b[2]); for (int i = 0; i < 3; i++) b[i] /= n;
    double w = seed % 2 ? 1 : -1, c[3] = {w*(a[1]*b[2]-a[2]*b[1]), w*(a[2]*b[0]-a[0]*b[2]), w*(a[0]*b[1]-a[1]*b[0])};
    memcpy(M[0], a, sizeof a); memcpy(M[1], b, sizeof b); memcpy(M[2], c, sizeof c); sign = seed % 4 < 2 ? 1 : -1;
}

int main(void) {
    int ways = 0;
    for (int seed = 1; seed <= 200; seed++) {
        mount(seed); motion_init(&m); t = 5;
        lie(1, .02, .03, 0, 0, 0, 0); motion_setup(&m); OK(m.step == MOTION_LIFT_RIGHT);
        lie(2, .02, .03, 0, 0, 0, 0); OK(m.step == MOTION_LIFT_RIGHT);         // waits
        lie(1.5, -.08, .03, 0, 0, 0, 0); OK(m.step == MOTION_LOWER);           // right edge up
        lie(1.5, .02, .03, 0, 0, 0, 0); OK(m.step == MOTION_LIFT_BACK);
        lie(1.5, -.08, .03, 0, 0, 0, 0); OK(m.step == MOTION_LIFT_BACK);       // the wrong edge
        lie(1.5, .02, .14, 0, 0, 0, 0); OK(m.step == MOTION_READY);            // back edge up: tipped to the person
        lie(1, .02, .03, 0, 0, 0, 0); tb_vec v = motion_tilt(&m); OK(hypot(v.x, v.y) < .02);
        lie(1, .32, .03, 0, 0, 0, 0); v = motion_tilt(&m); OK(v.x > .24 && v.x < .34 && fabs(v.y) < .04);
        lie(1, .02, -.17, 0, 0, 0, 0); v = motion_tilt(&m); OK(v.y < -.15 && fabs(v.x) < .04);
        lie(2, .02, .03, 0, 0, 0, .5); OK(!motion_nudge(&m, &v));              // lying still, and after the tilt
        for (int k = 0; k < 4; k++) {                                         // a push, then the desk stops it again
            double ax = k < 2 ? k ? -.3 : .3 : 0, ay = k >= 2 ? k == 3 ? -.3 : .3 : 0;
            lie(.08, .02, .03, ax, ay, 0, .5); lie(.08, .02, .03, -ax, -ay, 0, .5); lie(.1, .02, .03, 0, 0, 0, .5);
            OK(motion_nudge(&m, &v)); OK(hypot(v.x, v.y) >= 499 && hypot(v.x, v.y) <= 4001); ways++;
            OK((v.x * ax + v.y * ay) > .85 * hypot(v.x, v.y) * .3);
            lie(1.5, .02, .03, 0, 0, 0, .5); OK(!motion_nudge(&m, &v));
        }
        for (int i = 0; i < 20; i++) { lie(.008, .02, .03, .1, 0, .6, .5); lie(.12, .02, .03, 0, 0, 0, .5); }   // typing
        OK(!motion_nudge(&m, &v));
        lie(.08, .02, .03, .3, 0, 0, 0); lie(1, .02, .03, 0, 0, 0, 0); OK(!motion_nudge(&m, &v));               // switched off
    }
    // All of them wanted at once: each kind of movement gives only its own answer.
    int right = 0, all = 0; slaps = shakes = .5;
    for (int seed = 1; seed <= 100; seed++) {
        mount(seed); motion_init(&m);                                       // the test's directions, without the set-up
        for (int i = 0; i < 3; i++) { m.pose.right[i] = sign * M[i][0]; m.pose.down[i] = sign * M[i][1]; }
        tb_vec v; t = 5; lie(2, 0, 0, 0, 0, 0, .5);
        for (int k = 0; k < 6; k++) {
            double ring[] = {.5, -.35, .2, -.1, .05};                       // a slap, from above or the side, ringing out
            if (k < 2) for (int i = 0; i < 5; i++) lie(.008, 0, 0, k ? ring[i] : .1 * ring[i], 0, k ? 0 : ring[i], .5);
            if (k == 2 || k == 3) { double w = k == 2 ? .3 : -.3; for (int i = 0; i < 10; i++) lie(.008, 0, 0, w * sin((i + .5) * M_PI / 10), 0, 0, .5);      // a push that ends softly
                for (int i = 0; i < 10; i++) lie(.008, 0, 0, -w * sin((i + .5) * M_PI / 10), 0, 0, .5); }
            if (k >= 4) for (int i = 0; i < 100; i++) lie(.008, 0, 0, k == 4 ? .7 * sin(i * .008 * 2 * M_PI * 4) : 0, 0, k == 5 ? .7 * sin(i * .008 * 2 * M_PI * 4) : 0, .5);   // four times a second
            bool n = false, s = false, h = false;
            for (int i = 0; i < 40; i++) { lie(.016, 0, 0, 0, 0, 0, .5); n |= motion_nudge(&m, &v); s |= motion_slap(&m); h |= motion_shake(&m); }
            all++; bool ok = s == (k < 2) && n == (k == 2 || k == 3) && h == (k >= 4); right += ok;
            if (!ok && all - right < 6) printf("  mixed up: seed %d kind %d gave nudge %d slap %d shake %d\n", seed, k, n, s, h);
            lie(2.5, 0, 0, 0, 0, 0, .5);
        }
        for (int i = 0; i < 60; i++) { lie(.12, 0, 0, 0, 0, 0, 1); } OK(!motion_nudge(&m, &v) && !motion_slap(&m) && !motion_shake(&m));
    }
    printf("slap, push or shake: %d of %d told apart\n", right, all); OK(right == all); slaps = shakes = 0;
    printf("laptop pushes: %d understood, sensor mounted 200 ways\n", ways);
    mount(1); motion_init(&m); t = 1; motion_pose p = m.pose; motion_setup(&m); OK(m.step == MOTION_READY);     // no sensor yet
    lie(1, 0, 0, 0, 0, 0, 0); motion_setup(&m); double level[3]; memcpy(level, m.pose.level, sizeof level); lie(60, 0, 0, 0, 0, 0, 0);
    OK(m.step == MOTION_READY && !memcmp(m.pose.right, p.right, sizeof level));                                // given up: unchanged
    for (long i = 0; i < 1000000; i++) {                                                                     // garbage
        double r[3]; for (int k = 0; k < 3; k++) r[k] = rand() % 500 ? (rand() % 4000 - 2000) / 1000.0 : rand() % 2 ? NAN : 1e300;
        t += rand() % 1000 ? .008 : rand() % 5 - 1; motion_sample(&m, t, r, (motion_wants){rand() % 3 / 2.0, rand() % 3 / 2.0, rand() % 2}); motion_slap(&m); motion_shake(&m);
        if (rand() % 5000 == 0) motion_setup(&m); if (rand() % 5000 == 0) motion_level(&m);
        tb_vec v = motion_tilt(&m); OK(isfinite(v.x) && isfinite(v.y) && hypot(v.x, v.y) < 1.01);
        if (motion_nudge(&m, &v)) OK(hypot(v.x, v.y) < 4001);
        if (fails > 20) break;
    }
    puts(fails ? "MOTION TESTS FAILED" : "motion tests passed");
    return fails != 0;
}
