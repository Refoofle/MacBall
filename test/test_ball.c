#include "../src/ball.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
static bool aim(tb_ball *b, const tb_rect *r, int n, double pull) {
    tb_button k[8]; for (int i = 0; i < n; i++) k[i] = (tb_button){r[i], 0};
    return tb_aim(b, k, n, pull);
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
            bool close = aim(&b, &r, 1, 1); double s0 = t;
            roll(&b, &t, &c, ONE, 1); worst = fmax(worst, t - s0);
            if (close) { near++; hit += c.x >= r.x0 && c.x < r.x1 && c.y >= r.y0 && c.y < r.y1; }
            else OK(hypot(c.x - stop.x, c.y - stop.y) < 5);                                // out of reach: untouched
        }
    printf("button magnet: %d of %d reachable buttons hit, longest roll %.2f s\n", hit, near, worst);
    OK(near > 200 && hit == near && worst < TB_MAX_ROLL);
    { tb_rect r[] = {{0, 0, 30, 20}, {NAN, 0, 1, 1}, {5, 5, 5, 5}}; NEW(100, 500); OK(!aim(&b, r, 3, 1));      // not rolling
      flick(&b, &t, &c, 1500, 0, 1, false, true); tb_vec s; OK(tb_landing(&b, &s));
      tb_rect on = {s.x - 15, s.y - 10, s.x + 15, s.y + 10}; OK(!aim(&b, &on, 1, 0) && !b.aimed); OK(!aim(&b, &on, 1, NAN));   // off
      OK(aim(&b, &on, 1, 1)); tb_touch(&b, t, 1, c, false, true); OK(!b.rolling && !b.aimed); }                  // finger still wins

    // The reach is fixed at lift-off, the same as foreseen just before it, and a late answer still lands.
    for (int k = 0; k < 2; k++) for (int v = 800; v <= 2400; v += 400) {
        NEW(100, 500); tb_tune(&b, 1, k / 2.0, 1); tb_vec e; double early;
        for (int i = 0; i < 12; i++) { tb_touch(&b, t, 1, c, false, true); t += .008; c.x += v * .008; }
        tb_ball up; OK(tb_foresee(&b, t, c, &up)); OK(tb_reach(&up, 0) == 0); e = up.end; early = tb_reach(&up, 1);
        OK(tb_touch(&b, t, 0, c, false, true));
        OK(fabs(tb_reach(&b, 1) - early) < .01 && hypot(b.end.x - e.x, b.end.y - e.y) < .01);
        for (int i = 0; i < 15; i++) { t += .008; if (tb_step(&b, t, c, false, true, ONE, 1, &p)) c = p; }
        OK(b.rolling && fabs(tb_reach(&b, 1) - early) < .01);
        tb_rect r = {e.x + early * .6 - 1, 490, e.x + early * .6 + 40, 510};
        if (aim(&b, &r, 1, 1)) { roll(&b, &t, &c, ONE, 1); OK(c.x >= r.x0 && c.x < r.x1); }
        else printf("too late for a button %.0f pt past the end (roll %d, %d pt/s)\n", early * .6, k, v);
    }
    { NEW(100, 500); tb_ball up; tb_touch(&b, t, 1, c, false, true); OK(!tb_foresee(&b, t, c, &up));   // still
      for (int i = 0; i < 12; i++) { tb_touch(&b, t, 2, c, false, true); t += .008; c.x += 12; } OK(!tb_foresee(&b, t, c, &up)); }  // scroll
    { static tb_found f; tb_button out[TB_FOUND_MAX], r = {{0, 0, 9, 9}, 0};
      tb_found_add(&f, 1, &r, 1); tb_found_add(&f, 1.4, &r, 1); OK(f.n == 1 && tb_found_fresh(&f, 1.8, out) == 1 && tb_found_fresh(&f, 2, out) == 0);
      for (int i = 0; i < 200; i++) { r.r.x0 = -i - 1; tb_found_add(&f, 3 + i / 1e3, &r, 1); }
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

    // Bounce: comes back from the edge, still ends in time, and passes to a second display as before.
    NEW(1200, 500); tb_shape(&b, TB_STANDARD, 1); flick(&b, &t, &c, 2500, 0, 1, false, true); { unsigned k = b.turns; roll(&b, &t, &c, ONE, 1); OK(b.turns == k + 1 && c.x < 1400 && fabs(c.y - 500) < 1); }
    NEW(1200, 500); tb_tune(&b, 1, 1, .5); tb_shape(&b, TB_STANDARD, 1); flick(&b, &t, &c, 1500, 0, 1, false, true); roll(&b, &t, &c, TWO, 2); OK(c.x > 1600);

    // Kinds of ball: all stop by themselves in time, at any speed and roll length, and differ.
    { const char *name[] = {"standard", "bowling", "ping pong", "ice"}; double gone[TB_KINDS];
      for (int k = 0; k < TB_KINDS; k++) {
        for (int l = 0; l <= 2; l++) for (int v = 300; v <= 6000; v += 300) {
            NEW(0, 500); tb_tune(&b, 2, l / 2.0, 1); tb_shape(&b, k, 1); flick(&b, &t, &c, v, 0, 1, false, true);
            tb_rect wide = {0, 0, 90000, 1000}; double s = roll(&b, &t, &c, &wide, 1); OK(s < TB_MAX_ROLL - .1);
        }
        NEW(0, 500); tb_shape(&b, k, 0); flick(&b, &t, &c, 1200, 0, 1, false, true); double x = c.x; tb_rect wide = {0, 0, 90000, 1000}; double s = roll(&b, &t, &c, &wide, 1);
        gone[k] = c.x - x; printf("%-9s: a 1200 pt/s flick rolls %.0f pt in %.2f s\n", name[k], gone[k], s);
      }
      OK(gone[TB_ICE] > gone[TB_STANDARD] * 1.5); OK(fabs(gone[TB_BOWLING] - gone[TB_STANDARD]) > 20 && fabs(gone[TB_PINGPONG] - gone[TB_STANDARD]) > 20); }

    // Next button: a small flick from any button in a toolbar lands on its neighbour, each way, for every ball.
    { int all = 0, right = 0;
      for (int k = 0; k < TB_KINDS; k++) for (int l = 0; l <= 2; l++) for (int late = 0; late <= 10; late += 5) for (int gap = 34; gap <= 130; gap += 32) for (int way = -1; way <= 1; way += 2) for (int v = 300; v <= 700; v += 200) {
        NEW(600, 500); tb_tune(&b, 1, l / 2.0, 1); tb_shape(&b, k, 0); flick(&b, &t, &c, way * v, v * .2, 1, false, true); OK(tb_small(&b, 1) && !tb_small(&b, 0));
        tb_button bar[7]; for (int i = 0; i < 7; i++) { double x = c.x + (i - 3) * gap; bar[i] = (tb_button){{x - 14, c.y - 14, x + 14, c.y + 14}, 0}; }
        for (int i = 0; i < late && b.rolling; i++) { t += .008; if (tb_step(&b, t, c, false, true, ONE, 1, &p)) c = p; }
        double on = bar[3 + way].r.x0; if (!b.rolling || (way > 0 ? c.x > on : c.x < on + 28)) continue;     // over before the answer came
        all++; if (!tb_next(&b, bar, 7)) continue;
        roll(&b, &t, &c, ONE, 1); right += b.caught && c.x >= on && c.x < on + 28 && fabs(c.y - (bar[0].r.y0 + 14)) <= 14;
      }
      printf("next button: %d of %d small flicks landed on the neighbour\n", right, all); OK(all > 300 && right == all); }
    NEW(600, 500); flick(&b, &t, &c, 500, 0, 1, false, true); { tb_button back = {{500, 490, 530, 510}, 0}, up = {{c.x - 10, 300, c.x + 10, 420}, 0}, far = {{c.x + 300, 490, c.x + 330, 510}, 0}, under = {{c.x - 20, 490, c.x + 20, 510}, 0};
      OK(!tb_next(&b, &back, 1) && !tb_next(&b, &up, 1) && !tb_next(&b, &far, 1) && !tb_next(&b, &under, 1) && !b.aimed); }
    NEW(600, 500); flick(&b, &t, &c, 2500, 0, 1, false, true); OK(!tb_small(&b, 1));

    // Learned targets: of two, the often clicked one wins when only a little further; out of reach stays out of reach.
    for (int fav = 0; fav < 2; fav++) { NEW(100, 500); flick(&b, &t, &c, 1500, 0, 1, false, true); double x = b.end.x;
      tb_button two[] = {{{x - 60, 490, x - 20, 510}, 0}, {{x + 28, 490, x + 60, 510}, fav * .8}}; OK(tb_aim(&b, two, 2, 1)); OK((b.goal.x0 > x) == fav);
      NEW(100, 500); flick(&b, &t, &c, 1500, 0, 1, false, true); tb_button off = {{x + 200, 490, x + 230, 510}, 1}; OK(!tb_aim(&b, &off, 1, 1)); }

    // Places to look: in order, within reach, and only ahead when asked.
    { static tb_vec s[TB_SPOTS_MAX]; tb_vec o = {50, 60}; int n = tb_spots_around(o, 114, s); double last = 0; OK(n > 150 && n <= TB_SPOTS_MAX);
      for (int i = 0; i < n; i++) { double d = hypot(s[i].x - 50, s[i].y - 60); OK(d <= 114.01 && d >= last - .01); last = d; }
      n = tb_spots_ahead(o, (tb_vec){0, -1}, s); OK(n > 50 && n <= TB_SPOTS_MAX); for (int i = 0; i < n; i++) OK(s[i].y < 60 && hypot(s[i].x - 50, s[i].y - 60) <= TB_AHEAD + .01);
      OK(tb_spots_around(o, 1e9, s) == TB_SPOTS_MAX && tb_spots_around(o, NAN, s) <= 1); }

    // Spiral: circles the button the right number of times, then lands on it, in time.
    for (int k = 1; k <= 4; k++) for (int l = 0; l <= 2; l++) { NEW(100, 500); tb_tune(&b, 1, l / 2.0, .5); b.spiral = k; flick(&b, &t, &c, 1500, 0, 1, false, true);
      tb_rect on = {b.end.x - 15, 495, b.end.x + 15, 515}; OK(aim(&b, &on, 1, 1)); double t0 = t, turn = 0, old = 0; bool was = false; tb_vec g = b.target;
      while (b.rolling && t - t0 < 10) { t += .008; if (tb_step(&b, t, c, false, true, ONE, 1, &p)) c = p; if (!b.spinning && !b.caught) continue;
          double a = atan2(b.pos.y - g.y, b.pos.x - g.x); if (was && b.spinning) turn += remainder(a - old, 2 * M_PI); old = a; was = true; }
      OK(b.caught && hypot(c.x - g.x, c.y - g.y) < 2 && t - t0 < TB_MAX_ROLL + TB_SPIRAL); OK(fabs(fabs(turn) - k) > 0 && fabs(turn) > k * 2 * M_PI * .85 && fabs(turn) < k * 2 * M_PI * 1.05); }
    NEW(100, 500); b.spiral = 3; flick(&b, &t, &c, 1500, 0, 1, false, true); { tb_rect on = {b.end.x - 15, 495, b.end.x + 15, 515}; aim(&b, &on, 1, 1);
      while (!b.spinning && b.rolling) { t += .008; if (tb_step(&b, t, c, false, true, ONE, 1, &p)) c = p; } OK(b.spinning); tb_touch(&b, t, 1, c, false, true); OK(!b.rolling && !b.spinning); }

    // Window cage: the ball never leaves, bounces hard, and no cage applies from outside the window.
    { tb_rect in[4], w = {300, 200, 900, 700}, across = {1400, 100, 1700, 500}; tb_vec mid = {600, 400}, out = {100, 100}; OK(tb_cage(TWO, 2, w, mid, in) == 1); OK(!memcmp(&in[0], &w, sizeof w));
      OK(tb_cage(TWO, 2, w, out, in) == 0); OK(tb_cage(TWO, 2, across, (tb_vec){1600, 200}, in) == 2); OK(tb_cage(ONE, 1, (tb_rect){0}, mid, in) == 0);
      for (int a = 0; a < 16; a++) { NEW(600, 450); tb_tune(&b, 2, 1, .5); b.bounce = .7; flick(&b, &t, &c, 900 * cos(a * M_PI / 8 + .1), 900 * sin(a * M_PI / 8 + .1), 1, false, true); unsigned k = b.turns;
        if (!tb_cage(ONE, 1, w, c, in)) continue; while (b.rolling) { t += .008; if (tb_step(&b, t, c, false, true, in, 1, &p)) c = p; OK(c.x >= w.x0 && c.x < w.x1 && c.y >= w.y0 && c.y < w.y1); } OK(b.turns > k); } }

    // Black hole: swallows a ball rolling by, once, and spits it out at the other end of the same screen.
    for (int h = TB_TOP_LEFT; h < TB_CORNERS; h++) { bool right = h == TB_TOP_RIGHT || h == TB_BOTTOM_RIGHT, low = h == TB_BOTTOM_LEFT || h == TB_BOTTOM_RIGHT;
      NEW(right ? 1200 : 300, low ? 700 : 300); b.hole = h; flick(&b, &t, &c, right ? 900 : -900, low ? 900 : -900, 1, false, true); unsigned k = b.warps; double near = 1e9;
      while (b.rolling) { t += .008; if (tb_step(&b, t, c, false, true, ONE, 1, &p)) { c = p; } near = fmin(near, hypot(c.x - (right ? 1500 : 0), c.y - (low ? 1000 : 0))); }
      OK(b.warps == k + 1); OK(near > 2); OK((c.x < 750) == right && (c.y < 500) == low); }
    NEW(300, 300); flick(&b, &t, &c, -900, -900, 1, false, true); { unsigned k = b.warps; roll(&b, &t, &c, ONE, 1); OK(b.warps == k); }

    // Gravity: falls to the floor and rests there; too weak a pull does nothing; a finger always stops it.
    NEW(700, 300); b.pull = (tb_vec){0, 900}; b.bounce = .5; OK(tb_drift(&b, t, c, ONE, 1)); { double s = roll(&b, &t, &c, ONE, 1); OK(c.y == 999 && fabs(c.x - 700) < 1 && s > .5 && s < 9); }
    OK(!tb_drift(&b, t, c, ONE, 1)); b.pull = (tb_vec){900, 900}; OK(tb_drift(&b, t, c, ONE, 1)); roll(&b, &t, &c, ONE, 1); OK(c.x == 1499 && c.y == 999); OK(!tb_drift(&b, t, c, ONE, 1));
    b.pull = (tb_vec){-900, 0}; OK(tb_drift(&b, t, c, ONE, 1)); tb_touch(&b, t, 1, c, false, true); OK(!b.rolling && !tb_drift(&b, t, c, ONE, 1));
    NEW(700, 300); b.pull = (tb_vec){0, 40}; OK(!tb_drift(&b, t, c, ONE, 1)); b.pull = (tb_vec){NAN, 900}; OK(!tb_drift(&b, t, c, ONE, 1));
    NEW(700, 300); tb_tune(&b, 1, 1, .5); b.pull = (tb_vec){0, 200}; OK(tb_drift(&b, t, c, ONE, 1)); roll(&b, &t, &c, ONE, 1); OK(c.y == 999);                  // even gently, on a long roll
    NEW(100, 500); b.pull = (tb_vec){0, 600}; flick(&b, &t, &c, 1500, 0, 1, false, true); { double x = c.x; roll(&b, &t, &c, ONE, 1); OK(c.x > x + 200 && c.y == 999); }   // a flick turns into an arc

    // Rubber band and laptop flick.
    NEW(700, 500); OK(tb_throw(&b, t, c, (tb_vec){1400, 0}) && !tb_small(&b, 1)); { double x = c.x; roll(&b, &t, &c, ONE, 1); OK(c.x > x + 100); }
    OK(!tb_throw(&b, t, c, (tb_vec){10, 0}) && !tb_throw(&b, t, c, (tb_vec){NAN, 900})); tb_touch(&b, t, 1, c, false, true); OK(!tb_throw(&b, t, c, (tb_vec){1400, 0}));
    NEW(700, 500); tb_throw(&b, t, c, (tb_vec){1e6, 0}); OK(hypot(b.vel.x, b.vel.y) <= TB_MAX_SPEED + 1);

    // Surfaces: far on ice, short on sand, always stops in time, and it still finds buttons where it would stop.
    { static tb_ground g; tb_rect wide = {0, 0, 90000, 1000}; double gone[3];
      for (int k = 0; k < 3; k++) { NEW(100, 500); b.ground = &g; b.surfaces = k > 0; g.n = k == 2; g.window[0] = wide; flick(&b, &t, &c, 1200, 0, 1, false, true); tb_vec e = b.end; double x = c.x; roll(&b, &t, &c, &wide, 1); gone[k] = c.x - x; OK(fabs(c.x - e.x) < 25); }
      printf("a 1200 pt/s flick: %.0f pt plain, %.0f on ice, %.0f on sand\n", gone[0], gone[1], gone[2]); OK(gone[1] > 1.8 * gone[0] && gone[2] < .7 * gone[0]);
      for (int k = 0; k < TB_KINDS; k++) for (int l = 0; l <= 2; l++) for (int v = 300; v <= 6000; v += 300) { NEW(0, 500); tb_tune(&b, 2, l / 2.0, 1); tb_shape(&b, k, 1); b.ground = &g; b.surfaces = true; g.n = 0;
        flick(&b, &t, &c, v, 0, 1, false, true); OK(roll(&b, &t, &c, &wide, 1) < TB_MAX_ROLL - .1); }
      g.n = 1; g.window[0] = (tb_rect){600, 0, 1500, 1000}; int near = 0, hit = 0;                 // from ice onto sand
      for (int l = 0; l <= 2; l++) for (int v = 600; v <= 2400; v += 300) for (int dx = -40; dx <= 40; dx += 20) { NEW(100, 500); tb_tune(&b, 1, l / 2.0, .5); b.ground = &g; b.surfaces = true; flick(&b, &t, &c, v, 0, 1, false, true);
        tb_rect r = {b.end.x + dx - 15, 490, b.end.x + dx + 15, 510}; if (r.x1 > 1490 || !aim(&b, &r, 1, 1)) continue; near++; roll(&b, &t, &c, ONE, 1); hit += b.caught; }
      printf("buttons across surfaces: %d of %d hit\n", hit, near); OK(near > 40 && hit == near);
      // The Dock: bounces off it from above, rests on it under gravity, but may be entered for a button in it or left from inside.
      g.n = 0; g.dock = (tb_rect){400, 920, 1100, 990}; NEW(700, 600); b.ground = &g; b.surfaces = true; flick(&b, &t, &c, 0, 1500, 1, false, true); { bool in = false; unsigned k = b.turns; while (b.rolling) { t += .008; if (tb_step(&b, t, c, false, true, ONE, 1, &p)) c = p; in |= c.y >= 920; } OK(!in && b.turns > k); }
      NEW(700, 600); b.ground = &g; b.surfaces = true; b.pull = (tb_vec){0, 900}; OK(tb_drift(&b, t, c, ONE, 1)); roll(&b, &t, &c, ONE, 1); OK(c.y == 919); OK(!tb_drift(&b, t, c, ONE, 1));
      NEW(700, 600); b.ground = &g; b.surfaces = true; flick(&b, &t, &c, 0, 500, 1, false, true); { tb_rect icon = {c.x - 20, 930, c.x + 20, 970}; b.end = (tb_vec){c.x, 925}; b.span = 300; if (aim(&b, &icon, 1, 1)) { roll(&b, &t, &c, ONE, 1); OK(c.y >= 930); } else OK(false); }
      NEW(700, 950); b.ground = &g; b.surfaces = true; flick(&b, &t, &c, 0, -900, 1, false, true); roll(&b, &t, &c, ONE, 1); OK(c.y < 800); g.dock = (tb_rect){0};

      // Wrecking ball: one hit on a window's side, none when slow, when off, from inside, or coming out from under another window.
      g.n = 2; g.window[0] = (tb_rect){600, 300, 1000, 700}; g.window[1] = (tb_rect){900, 100, 1400, 900};
      for (int k = 0; k < 4; k++) { NEW(k == 2 ? 620 : 200, 500); tb_tune(&b, 1, 1, .5); b.ground = &g; b.wrecks = k != 1; flick(&b, &t, &c, k == 3 ? 600 : 2500, 0, 1, false, true); double v = b.vel.x; unsigned n = b.strikes;
        while (b.rolling && c.x < 880) { t += .008; if (tb_step(&b, t, c, false, true, ONE, 1, &p)) c = p; } OK(b.strikes - n == (k == 0)); if (k == 0) OK(b.struck == 0 && b.struck_dir.x > .9 && b.struck_speed >= TB_HARD && b.vel.x < v * .7);
        while (b.rolling) { t += .008; if (tb_step(&b, t, c, false, true, ONE, 1, &p)) c = p; } OK(b.strikes - n == (k == 0)); }
      NEW(200, 500); tb_tune(&b, 1, 1, .5); b.ground = &g; b.wrecks = true; flick(&b, &t, &c, 2500, 0, 1, false, true); { unsigned n = b.strikes; b.aimed = true; b.target = (tb_vec){800, 500}; b.goal = (tb_rect){780, 490, 820, 510}; roll(&b, &t, &c, ONE, 1); OK(b.strikes == n); } }

    // Two million random inputs, including garbage.
    srand(1); tb_init(&b); t = 1; c = (tb_vec){700, 500}; double since = 0; long posts = 0;
    for (long i = 0; i < 2000000; i++) {
        t += rand() % 500 ? .008 : rand() % 3 - 1;
        bool btn = rand() % 200 == 0, ok = rand() % 300 != 0;
        if (rand() % 4000 == 0) tb_tune(&b, rand() % 5, rand() % 5 / 2.0 - .5, rand() % 7 == 0 ? NAN : rand() % 3 / 2.0), tb_shape(&b, rand() % 6 - 1, rand() % 5 ? rand() % 3 / 2.0 : NAN), b.hole = rand() % 6, b.spiral = rand() % 6, b.pull = (tb_vec){rand() % 3 * 500 - 500, rand() % 30 ? rand() % 3 * 900 - 900 : NAN};
        if (rand() % 4000 == 0) { static tb_ground g; g.n = rand() % 4; for (int k = 0; k < g.n; k++) { double x = rand() % 2000, y = rand() % 800; g.window[k] = (tb_rect){x, y, x + rand() % 900, y + rand() % 600}; } g.dock = rand() % 2 ? (tb_rect){300, 900, 1200, 980} : (tb_rect){0}; b.ground = &g; b.surfaces = rand() % 2; b.wrecks = rand() % 2; }
        tb_vec r = c;
        if (rand() % 5000 == 0) r.x = rand() % 2 ? NAN : INFINITY;
        if (i / 14 % 6 == 0) {
            c.x = fmin(fmax(c.x + rand() % 61 - 20, 0), 1499); c.y = fmin(fmax(c.y + rand() % 41 - 20, 0), 999);
            if (isfinite(r.x)) r = c;
            tb_touch(&b, t, 1 + (rand() % 100 == 0), r, btn, ok);
            OK(!b.rolling);
        } else {
            if (b.touching) tb_touch(&b, t, 0, r, btn, ok);
            if (rand() % 20 == 0) { tb_rect r[2]; for (int k = 0; k < 2; k++) { double x = rand() % 3600 - 100, y = rand() % 1300 - 250; r[k] = (tb_rect){x, y, rand() % 50 ? x + rand() % 80 : NAN, y + rand() % 40}; } aim(&b, r, 2, rand() % 4 / 2.0); if (rand() % 2) { tb_button q[2] = {{r[0], 1}, {r[1], NAN}}; tb_next(&b, q, 2); } }
            if (rand() % 400 == 0) tb_throw(&b, t, r, (tb_vec){rand() % 4000 - 2000, rand() % 4000 - 2000}); else if (rand() % 100 == 0) tb_drift(&b, t, r, TWO, 2);
            bool was = b.rolling;
            bool post = tb_step(&b, t, r, btn, ok, TWO, 2, &p);
            if (post) {
                posts++; OK(was && ok && !btn && !b.touching);
                OK((p.x >= 0 && p.x < 1500 && p.y >= 0 && p.y < 1000) || (p.x >= 1500 && p.x < 3400 && p.y >= -200 && p.y < 880));
                c = p;
            }
        }
        tb_tick(&b, t, r, rand() % 50);
        if (!b.rolling) since = t; OK(t - since <= (b.drifts ? TB_DRIFT : TB_MAX_ROLL) + TB_SPIRAL + .3);
        if (fails > 20) break;
    }
    printf("random inputs: %ld pointer moves checked\n", posts);
    OK(posts > 10000);
    puts(fails ? "BALL TESTS FAILED" : "ball tests passed");
    return fails != 0;
}
