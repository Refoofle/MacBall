#include "ball.h"
#include <math.h>
#include <string.h>

static double range(double x, double lo, double hi) { return x >= lo ? fmin(x, hi) : lo; }   // NaN gives lo

void tb_tune(tb_ball *b, double speed, double roll, double sensitivity) {
    roll = range(roll, 0, 1);
    b->gain = range(speed, 0.5, 2);
    b->drag = 6 * pow(0.2, roll);                       // 6 .. 1.2
    b->rub = 600 * pow(0.25, roll);                     // 600 .. 150
    b->min_launch = 600 * pow(1.0 / 6, range(sensitivity, 0, 1));   // 600 .. 100
}

void tb_init(tb_ball *b) { memset(b, 0, sizeof *b); tb_tune(b, 1, 0.5, 0.5); }
void tb_stop(tb_ball *b) { b->rolling = false; b->vel = (tb_vec){0, 0}; }

static double dist(tb_vec a, tb_vec b) { return hypot(a.x - b.x, a.y - b.y); }

static void remember_sent(tb_ball *b, tb_vec p) { b->sent[b->sent_n++ % TB_HIST] = p; }

static bool was_sent(const tb_ball *b, tb_vec p) {
    int n = b->sent_n < TB_HIST ? b->sent_n : TB_HIST;
    for (int i = 0; i < n; i++) if (dist(b->sent[i], p) <= TB_TOLERANCE) return true;
    return false;
}

static bool launch(tb_ball *b, double t, tb_vec cursor) {
    if (dist(cursor, b->gesture_start) < TB_MIN_TRAVEL) return false;
    int n = b->hist_n < TB_HIST ? b->hist_n : TB_HIST, used = 0;
    tb_sample first = {t, cursor};
    for (int i = 0; i < n; i++) {
        tb_sample s = b->hist[i];
        if (t - s.t > TB_WINDOW || s.t > t) continue;
        used++;
        if (s.t < first.t) first = s;
    }
    double dt = t - first.t;
    if (used < 3 || dt < 0.015) return false;
    tb_vec v = {(cursor.x - first.p.x) / dt, (cursor.y - first.p.y) / dt};
    double s = hypot(v.x, v.y);
    if (!isfinite(s) || s < b->min_launch) return false;
    v.x *= b->gain; v.y *= b->gain; s *= b->gain;
    if (s > TB_MAX_SPEED) { v.x *= TB_MAX_SPEED / s; v.y *= TB_MAX_SPEED / s; }
    b->vel = v;
    b->pos = b->last_post = cursor;
    b->t0 = b->t_last = t;
    b->sent_n = 0;
    remember_sent(b, cursor);
    return b->rolling = true;
}

bool tb_touch(tb_ball *b, double t, int contacts, tb_vec cursor, bool button, bool allowed) {
    if (!isfinite(t) || !isfinite(cursor.x) || !isfinite(cursor.y)) { tb_stop(b); return false; }
    if (contacts > 0) {
        tb_stop(b);                                 // a finger on the ball stops it dead
        if (!b->touching) {
            b->touching = true;
            b->clicked = false;
            b->max_contacts = b->hist_n = 0;
            b->gesture_start = cursor;
            b->tick_ready = false;                  // the pointer may have been elsewhere
        }
        if (contacts > b->max_contacts) b->max_contacts = contacts;
        if (button) b->clicked = true;
        b->hist[b->hist_n++ % TB_HIST] = (tb_sample){t, cursor};
        return false;
    }
    if (!b->touching) return false;
    b->touching = false;
    // Only a clean one-finger flick rolls: no scrolls, clicks or drags.
    if (!allowed || button || b->clicked || b->max_contacts != 1) return false;
    return launch(b, t, cursor);
}

static bool inside(tb_rect r, tb_vec p) {
    return p.x >= r.x0 && p.x <= r.x1 - 1 && p.y >= r.y0 && p.y <= r.y1 - 1;
}
static tb_vec clamp(tb_rect r, tb_vec p) {
    return (tb_vec){fmin(fmax(p.x, r.x0), r.x1 - 1), fmin(fmax(p.y, r.y0), r.y1 - 1)};
}

// Keep a move on the screens, sliding along edges and crossing between displays.
static bool confine(tb_vec from, tb_vec to, const tb_rect *s, int n, tb_vec *out) {
    double best = INFINITY;
    for (int i = 0; i < n; i++) if (inside(s[i], to)) { *out = to; return true; }
    for (int pass = 0; pass < 2 && best == INFINITY; pass++)
        for (int i = 0; i < n; i++) {
            if (pass == 0 && !inside(s[i], from) && !inside(s[i], (tb_vec){to.x, from.y}) &&
                !inside(s[i], (tb_vec){from.x, to.y})) continue;
            tb_vec c = clamp(s[i], to);
            if (dist(c, to) < best) { best = dist(c, to); *out = c; }
        }
    return best < INFINITY;
}

bool tb_step(tb_ball *b, double t, tb_vec cursor, bool button, bool allowed,
             const tb_rect *screens, int n, tb_vec *out) {
    if (!b->rolling) return false;
    double dt = t - b->t_last;
    if (!allowed || button || b->touching || !isfinite(t) || dt < 0 || dt > 0.25 ||
        t - b->t0 > TB_MAX_ROLL || !isfinite(cursor.x) || !isfinite(cursor.y)) {
        tb_stop(b);
        return false;
    }
    if (dt == 0) return false;
    if (!was_sent(b, cursor)) {
        // Not where we put it: another device moved the pointer, so give way.
        if (t - b->t0 > TB_SETTLE) { tb_stop(b); return false; }
        b->pos = cursor;
        remember_sent(b, cursor);
    }
    b->t_last = t;

    // Exact solution of  ds/dt = -drag*s - rub  over this step.
    double s = hypot(b->vel.x, b->vel.y), k = b->rub / b->drag;
    if (!isfinite(s) || s < 1) { tb_stop(b); return false; }
    double left = log1p(s / k) / b->drag, tau = fmin(dt, left), e = exp(-b->drag * tau);
    double d = (s + k) / b->drag * (1 - e) - k * tau;
    double s2 = left <= dt ? 0 : (s + k) * e - k;
    tb_vec dir = {b->vel.x / s, b->vel.y / s};
    tb_vec want = {b->pos.x + dir.x * d, b->pos.y + dir.y * d}, got;
    if (!confine(b->pos, want, screens, n, &got)) { tb_stop(b); return false; }
    b->pos = got;
    b->vel = (tb_vec){got.x == want.x ? dir.x * s2 : 0, got.y == want.y ? dir.y * s2 : 0};
    if (hypot(b->vel.x, b->vel.y) < 5) tb_stop(b);

    tb_vec p = {floor(got.x), floor(got.y)};
    if (p.x == b->last_post.x && p.y == b->last_post.y) return false;
    b->last_post = p;
    remember_sent(b, p);
    *out = p;
    return true;
}

bool tb_tick(tb_ball *b, double t, tb_vec cursor, double spacing) {
    if (!isfinite(t) || !isfinite(cursor.x) || !isfinite(cursor.y) || !(spacing >= 1)) return false;
    if (!b->tick_ready) {
        b->tick_ready = true;
        b->tick_at = cursor;
        b->tick_path = 0;
        return false;
    }
    b->tick_path += dist(cursor, b->tick_at);
    b->tick_at = cursor;
    if (b->tick_path < spacing) return false;
    b->tick_path = fmod(b->tick_path, spacing);
    if (fabs(t - b->tick_t) < TB_TICK_GAP) return false;
    b->tick_t = t;
    return true;
}
