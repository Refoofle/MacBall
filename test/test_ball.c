#include "../src/ball.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static int fails;
#define OK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static const tb_rect ONE[] = {{0, 0, 1500, 1000}};
static const tb_rect TWO[] = {{0, 0, 1500, 1000}, {1500, -200, 3400, 880}};

// Swipe at (vx,vy) pt/s for 100 ms, then lift.
static bool flick(tb_ball *b, double *t, tb_vec *c, double vx, double vy, int fingers, bool btn, bool ok) {
    for (int i = 0; i < 12; i++) {
        tb_touch(b, *t, fingers, *c, btn, true);
        *t += .008; c->x += vx * .008; c->y += vy * .008;
    }
    return tb_touch(b, *t, 0, *c, false, ok);
}
static double roll(tb_ball *b, double *t, tb_vec *c, const tb_rect *s, int n) {
    double t0 = *t; tb_vec p;
    while (b->rolling && *t - t0 < 10) { *t += .008; if (tb_step(b, *t, *c, false, true, s, n, &p)) *c = p; }
    return *t - t0;
}

int main(void) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    tb_ball b; double t; tb_vec c, p;
#define NEW(X, Y) tb_init(&b); t = 1; c = (tb_vec){X, Y}

    double prev = 0;
    for (int f = 0; f < 3; f++) {
        NEW(100, 500); tb_tune(&b, 1, f / 2.0, .5);
        OK(flick(&b, &t, &c, 1500, 0, 1, false, true));
        double x = c.x, s = roll(&b, &t, &c, ONE, 1);
        printf("roll length %d/2: a 1500 pt/s flick rolls %.0f pt in %.2f s\n", f, c.x - x, s);
        OK(c.x - x > prev); prev = c.x - x; OK(s < TB_MAX_ROLL); OK(fabs(c.y - 500) < 1);
    }
    NEW(100, 500); OK(!flick(&b, &t, &c, 1500, 0, 2, false, true));      // scroll
    NEW(100, 500); OK(!flick(&b, &t, &c, 1500, 0, 1, true, true));       // drag
    NEW(100, 500); OK(!flick(&b, &t, &c, 1500, 0, 1, false, false));     // guard absent
    NEW(100, 500); OK(!flick(&b, &t, &c, 100, 0, 1, false, true));       // careful pointing
    NEW(100, 500); flick(&b, &t, &c, 0, 0, 1, false, true); OK(!b.rolling);  // tap
    NEW(100, 500);                                                       // move, hold still, lift
    for (int i = 0; i < 12; i++) { tb_touch(&b, t, 1, c, false, true); t += .008; c.x += 12; }
    for (int i = 0; i < 12; i++) { tb_touch(&b, t, 1, c, false, true); t += .008; }
    OK(!tb_touch(&b, t, 0, c, false, true));

    // Speed and sensitivity settings.
    double fast[2];
    for (int i = 0; i < 2; i++) { NEW(100, 500); tb_tune(&b, i ? 2 : .5, .5, .5); flick(&b, &t, &c, 800, 0, 1, false, true); double x = c.x; roll(&b, &t, &c, ONE, 1); fast[i] = c.x - x; }
    OK(fast[1] > fast[0] * 3);
    NEW(100, 500); tb_tune(&b, 1, .5, 0); OK(!flick(&b, &t, &c, 400, 0, 1, false, true));
    NEW(100, 500); tb_tune(&b, 1, .5, 1); OK(flick(&b, &t, &c, 150, 0, 1, false, true));
    // Clicks: one per 40 pt, silent at rest, limited when very fast, not fooled by a jump between touches.
    { int k = 0; NEW(0, 500); for (int i = 0; i <= 400; i++) { k += tb_tick(&b, t, c, 40); t += .008; c.x += 1; } OK(k >= 9 && k <= 10);
      k = 0; for (int i = 0; i < 1000; i++) { k += tb_tick(&b, t, c, 40); t += .008; } OK(k <= 1);
      k = 0; for (int i = 0; i < 125; i++) { k += tb_tick(&b, t, c, 10); t += .008; c.x += 90; } OK(k > 30 && k <= 63);
      tb_touch(&b, t, 1, (tb_vec){900, 900}, false, true); OK(!tb_tick(&b, t + 1, (tb_vec){900, 900}, 10)); }

    // Button magnet: buttons all around the natural stopping place, searches answered late.
    int near = 0, hit = 0; double worst = 0;
    for (int late = 0; late <= 150; late += 50) for (int v = 500; v <= 2500; v += 500)
        for (int dx = -80; dx <= 80; dx += 20) for (int dy = -80; dy <= 80; dy += 20) {
            NEW(100, 500); tb_tune(&b, 1, .5, .5); flick(&b, &t, &c, v, 0, 1, false, true);
            for (double end = t + late / 1e3; t < end && b.rolling;) { t += .008; if (tb_step(&b, t, c, false, true, ONE, 1, &p)) c = p; }
            tb_vec stop; if (!tb_landing(&b, &stop)) continue;
            tb_rect r = {stop.x + dx - 15, stop.y + dy - 10, stop.x + dx + 15, stop.y + dy + 10};
            if (r.x1 > 1490) continue;
            bool close = tb_aim(&b, &r, 1, 1); double s0 = t;
            roll(&b, &t, &c, ONE, 1); worst = fmax(worst, t - s0);
            if (close) { near++; hit += c.x >= r.x0 && c.x < r.x1 && c.y >= r.y0 && c.y < r.y1; }
            else OK(hypot(c.x - stop.x, c.y - stop.y) < 5);                                // out of reach: untouched
        }
    printf("button magnet: %d of %d reachable buttons hit, longest roll %.2f s\n", hit, near, worst);
    OK(near > 200 && hit == near && worst < TB_MAX_ROLL);
    { tb_rect r[] = {{0, 0, 30, 20}, {NAN, 0, 1, 1}, {5, 5, 5, 5}}; NEW(100, 500); OK(!tb_aim(&b, r, 3, 1));      // not rolling
      flick(&b, &t, &c, 1500, 0, 1, false, true); tb_vec s; OK(tb_landing(&b, &s));
      tb_rect on = {s.x - 15, s.y - 10, s.x + 15, s.y + 10}; OK(!tb_aim(&b, &on, 1, 0) && !b.aimed); OK(!tb_aim(&b, &on, 1, NAN));   // off
      OK(tb_aim(&b, &on, 1, 1)); tb_touch(&b, t, 1, c, false, true); OK(!b.rolling && !b.aimed); }                  // finger still wins

    // The reach is fixed at lift-off, the same as foreseen just before it, and a late answer still lands.
    for (int k = 0; k < 2; k++) for (int v = 800; v <= 2400; v += 400) {
        NEW(100, 500); tb_tune(&b, 1, k / 2.0, 1); tb_vec e; double early;
        for (int i = 0; i < 12; i++) { tb_touch(&b, t, 1, c, false, true); t += .008; c.x += v * .008; }
        OK(tb_foresee(&b, t, c, 1, &e, &early)); OK(!tb_foresee(&b, t, c, 0, &e, &early));
        OK(tb_foresee(&b, t, c, 1, &e, &early)); OK(tb_touch(&b, t, 0, c, false, true));
        OK(fabs(tb_reach(&b, 1) - early) < .01 && hypot(b.end.x - e.x, b.end.y - e.y) < .01);
        for (int i = 0; i < 15; i++) { t += .008; if (tb_step(&b, t, c, false, true, ONE, 1, &p)) c = p; }
        OK(b.rolling && fabs(tb_reach(&b, 1) - early) < .01);
        tb_rect r = {e.x + early * .6 - 1, 490, e.x + early * .6 + 40, 510};
        if (tb_aim(&b, &r, 1, 1)) { roll(&b, &t, &c, ONE, 1); OK(c.x >= r.x0 && c.x < r.x1); }
        else printf("too late for a button %.0f pt past the end (roll %d, %d pt/s)\n", early * .6, k, v);
    }
    { NEW(100, 500); tb_vec e; double reach; tb_touch(&b, t, 1, c, false, true); OK(!tb_foresee(&b, t, c, 1, &e, &reach));   // still
      for (int i = 0; i < 12; i++) { tb_touch(&b, t, 2, c, false, true); t += .008; c.x += 12; } OK(!tb_foresee(&b, t, c, 1, &e, &reach)); }  // scroll
    { static tb_found f; tb_rect out[TB_FOUND_MAX], r = {0, 0, 9, 9};
      tb_found_add(&f, 1, &r, 1); tb_found_add(&f, 1.4, &r, 1); OK(f.n == 1 && tb_found_fresh(&f, 1.8, out) == 1 && tb_found_fresh(&f, 2, out) == 0);
      for (int i = 0; i < 200; i++) { r.x0 = -i - 1; tb_found_add(&f, 3 + i / 1e3, &r, 1); }
      OK(f.n == TB_FOUND_MAX && tb_found_fresh(&f, 3.2, out) == TB_FOUND_MAX); }

#define ROLLING() NEW(100, 500); flick(&b, &t, &c, 1500, 0, 1, false, true); \
    for (int i = 0; i < 12; i++) { t += .008; if (tb_step(&b, t, c, false, true, ONE, 1, &p)) c = p; } OK(b.rolling)
    ROLLING(); tb_touch(&b, t, 1, c, false, true); OK(!b.rolling);       // catch the ball
    OK(!tb_step(&b, t + .008, c, false, true, ONE, 1, &p));
    ROLLING(); OK(!tb_step(&b, t + .008, c, true, true, ONE, 1, &p) && !b.rolling);   // click
    ROLLING(); OK(!tb_step(&b, t + .008, c, false, false, ONE, 1, &p) && !b.rolling); // guard lost
    ROLLING(); OK(!tb_step(&b, t + .5, c, false, true, ONE, 1, &p) && !b.rolling);    // stall
    ROLLING(); c.y += 4; OK(!tb_step(&b, t + .008, c, false, true, ONE, 1, &p) && !b.rolling); // other mouse
    ROLLING(); OK(!tb_step(&b, t + .008, c, false, true, NULL, 0, &p) && !b.rolling); // no screens

    // Pointer position read back three steps late must not look like another mouse.
    NEW(100, 500); flick(&b, &t, &c, 1500, 0, 1, false, true);
    { tb_vec lag[4] = {c, c, c, c}; int i = 0; double x = c.x;
      while (b.rolling && i < 900) { t += .008; lag[i % 4] = c; if (tb_step(&b, t, lag[(i + 1) % 4], false, true, ONE, 1, &p)) c = p; i++; }
      OK(c.x - x > 300); }
    // The trackpad's last movement arriving just after the lift is absorbed.
    NEW(100, 500); flick(&b, &t, &c, 1500, 0, 1, false, true); c.x += 15; { double x = c.x; roll(&b, &t, &c, ONE, 1); OK(c.x - x > 300); }

    // Edges: reaches the edge, slides along it, crosses to the next display.
    NEW(1200, 500); flick(&b, &t, &c, 1500, 900, 1, false, true); { double y = c.y; roll(&b, &t, &c, ONE, 1); OK(c.x == 1499); OK(c.y > y + 100); }
    NEW(1200, 500); tb_tune(&b, 1, 1, .5); flick(&b, &t, &c, 1500, 0, 1, false, true); roll(&b, &t, &c, TWO, 2); OK(c.x > 1600);
    NEW(1200, 950); tb_tune(&b, 1, 1, .5); flick(&b, &t, &c, 1500, 0, 1, false, true); roll(&b, &t, &c, TWO, 2); OK(c.x == 1499);

    // Two million random inputs, including garbage.
    srand(1); tb_init(&b); t = 1; c = (tb_vec){700, 500}; double since = 0; long posts = 0;
    for (long i = 0; i < 2000000; i++) {
        t += rand() % 500 ? .008 : rand() % 3 - 1;
        bool btn = rand() % 200 == 0, ok = rand() % 300 != 0;
        if (rand() % 4000 == 0) tb_tune(&b, rand() % 5, rand() % 5 / 2.0 - .5, rand() % 7 == 0 ? NAN : rand() % 3 / 2.0);
        tb_vec r = c;
        if (rand() % 5000 == 0) r.x = rand() % 2 ? NAN : INFINITY;
        if (i / 14 % 6 == 0) {
            c.x = fmin(fmax(c.x + rand() % 61 - 20, 0), 1499); c.y = fmin(fmax(c.y + rand() % 41 - 20, 0), 999);
            if (isfinite(r.x)) r = c;
            tb_touch(&b, t, 1 + (rand() % 100 == 0), r, btn, ok);
            OK(!b.rolling);
        } else {
            if (b.touching) tb_touch(&b, t, 0, r, btn, ok);
            if (rand() % 20 == 0) { tb_rect r[2]; for (int k = 0; k < 2; k++) { double x = rand() % 3600 - 100, y = rand() % 1300 - 250; r[k] = (tb_rect){x, y, rand() % 50 ? x + rand() % 80 : NAN, y + rand() % 40}; } tb_aim(&b, r, 2, rand() % 4 / 2.0); }
            bool was = b.rolling;
            bool post = tb_step(&b, t, r, btn, ok, TWO, 2, &p);
            if (post) {
                posts++; OK(was && ok && !btn && !b.touching);
                OK((p.x >= 0 && p.x < 1500 && p.y >= 0 && p.y < 1000) || (p.x >= 1500 && p.x < 3400 && p.y >= -200 && p.y < 880));
                c = p;
            }
        }
        tb_tick(&b, t, r, rand() % 50);
        if (!b.rolling) since = t; OK(t - since <= TB_MAX_ROLL + .3);
        if (fails > 20) break;
    }
    printf("random inputs: %ld pointer moves checked\n", posts);
    OK(posts > 10000);
    puts(fails ? "BALL TESTS FAILED" : "ball tests passed");
    return fails != 0;
}
