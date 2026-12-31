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
void tb_stop(tb_ball *b) { b->rolling = b->aimed = false; b->vel = (tb_vec){0, 0}; }

static double dist(tb_vec a, tb_vec b) { return hypot(a.x - b.x, a.y - b.y); }

static void remember_sent(tb_ball *b, tb_vec p) { b->sent[b->sent_n++ % TB_HIST] = p; }

static bool was_sent(const tb_ball *b, tb_vec p) {
    int n = b->sent_n < TB_HIST ? b->sent_n : TB_HIST;
    for (int i = 0; i < n; i++) if (dist(b->sent[i], p) <= TB_TOLERANCE) return true;
    return false;
}

// The speed the ball gets if the finger lifts now. False when that is not a flick.
static bool measure(const tb_ball *b, double t, tb_vec cursor, tb_vec *out) {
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
    *out = v;
    return true;
}

// Fixes where the ball is headed, before the magnet changes anything.
static void lock_end(tb_ball *b) {
    b->span = tb_landing(b, &b->end) ? dist(b->pos, b->end) : 0;
}

static bool launch(tb_ball *b, double t, tb_vec cursor) {
    if (!measure(b, t, cursor, &b->vel)) return false;
    b->pos = b->last_post = cursor;
    b->t0 = b->t_last = t;
    b->sent_n = 0;
    b->aimed = false;
    b->rolls++;
    remember_sent(b, cursor);
    b->rolling = true;
    lock_end(b);
    return true;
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

// How far the ball still goes from speed s. Scaling both frictions by f divides this by f.
static double remaining(const tb_ball *b, double s) {
    double k = b->rub / b->drag;
    return (s - k * log1p(s / k)) / b->drag;
}

bool tb_landing(const tb_ball *b, tb_vec *out) {
    double s = hypot(b->vel.x, b->vel.y);
    if (!b->rolling || !(s >= 1)) return false;
    double d = remaining(b, s) / s;
    *out = (tb_vec){b->pos.x + b->vel.x * d, b->pos.y + b->vel.y * d};
    return true;
}

// Never more than about a third of the whole roll, so a flick still goes where it was sent.
static double reach_of(double span, double pull) {
    pull = range(pull, 0, 1);
    return pull > 0 ? fmin(20 + 70 * pull, 0.35 * span) : 0;
}

double tb_reach(const tb_ball *b, double pull) { return b->rolling ? reach_of(b->span, pull) : 0; }

bool tb_foresee(const tb_ball *b, double t, tb_vec cursor, double pull, tb_vec *end, double *reach) {
    if (!b->touching || b->clicked || b->max_contacts != 1 || !isfinite(t) || !isfinite(cursor.x) || !isfinite(cursor.y)) return false;
    tb_ball lifted = *b;
    if (!measure(b, t, cursor, &lifted.vel)) return false;
    lifted.pos = cursor;
    lifted.rolling = true;
    if (!tb_landing(&lifted, end)) return false;
    *reach = reach_of(dist(cursor, *end), pull);
    return *reach > 0;
}

// Late in a roll some buttons can no longer be reached without a visible jerk.
static bool can_reach(const tb_ball *b, tb_vec at) {
    double s = hypot(b->vel.x, b->vel.y), x = at.x - b->pos.x, y = at.y - b->pos.y, away = hypot(x, y);
    if (!(s >= 1)) return false;
    if (away < 1) return true;
    double f = remaining(b, s) / away;
    return f > 0.55 && f < 2.2 && (b->vel.x * x + b->vel.y * y) / (s * away) > cos(0.6);
}

bool tb_aim(tb_ball *b, const tb_rect *r, int n, double pull) {
    double best = tb_reach(b, pull);
    tb_vec end = b->end;
    if (best <= 0) return false;
    bool found = false;
    for (int i = 0; i < n; i++) {
        double w = r[i].x1 - r[i].x0, h = r[i].y1 - r[i].y0;
        if (!(w >= 2 && h >= 2) || !isfinite(w) || !isfinite(h)) continue;
        double mx = fmin(8, w / 3), my = fmin(8, h / 3);       // a little inside the edge
        tb_vec at = {fmin(fmax(end.x, r[i].x0 + mx), r[i].x1 - mx), fmin(fmax(end.y, r[i].y0 + my), r[i].y1 - my)};
        double d = dist(at, end);
        if (d <= best && can_reach(b, at)) { best = d; b->target = at; found = true; }
    }
    if (found) b->aimed = true;
    return found;
}

void tb_found_add(tb_found *f, double t, const tb_rect *r, int n) {
    for (int i = 0; i < n; i++) {
        int at = -1, oldest = 0;
        for (int j = 0; j < f->n; j++) {
            if (!memcmp(&f->r[j], &r[i], sizeof *r)) at = j;
            if (f->t[j] < f->t[oldest]) oldest = j;
        }
        if (at < 0) at = f->n < TB_FOUND_MAX ? f->n++ : oldest;
        f->r[at] = r[i];
        f->t[at] = t;
    }
}

int tb_found_fresh(const tb_found *f, double t, tb_rect *out) {
    int n = 0;
    for (int i = 0; i < f->n; i++) if (t - f->t[i] <= TB_FOUND_AGE) out[n++] = f->r[i];
    return n;
}

// Turns the ball a little towards its target and returns the friction that stops it there.
static double steer(tb_ball *b, double dt) {
    double s = hypot(b->vel.x, b->vel.y), x = b->target.x - b->pos.x, y = b->target.y - b->pos.y, away = hypot(x, y);
    if (away < 1) { b->vel = (tb_vec){0, 0}; return 1; }
    double angle = atan2(b->vel.x * y - b->vel.y * x, b->vel.x * x + b->vel.y * y);
    if (!(fabs(angle) < 1)) { b->aimed = false; return 1; }    // gone past it: roll on as normal
    angle *= 1 - exp(-12 * dt);
    double c = cos(angle), n = sin(angle);
    b->vel = (tb_vec){b->vel.x * c - b->vel.y * n, b->vel.x * n + b->vel.y * c};
    return range(remaining(b, s) / away, 0.5, 2.5);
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
        b->end.x += cursor.x - b->pos.x;
        b->end.y += cursor.y - b->pos.y;
        b->pos = cursor;
        remember_sent(b, cursor);
    }
    b->t_last = t;

    double f = b->aimed ? steer(b, dt) : 1, drag = b->drag * f, rub = b->rub * f;

    // Exact solution of  ds/dt = -drag*s - rub  over this step.
    double s = hypot(b->vel.x, b->vel.y), k = rub / drag;
    if (!isfinite(s) || s < 1) { tb_stop(b); return false; }
    double left = log1p(s / k) / drag, tau = fmin(dt, left), e = exp(-drag * tau);
    double d = (s + k) / drag * (1 - e) - k * tau;
    double s2 = left <= dt ? 0 : (s + k) * e - k;
    tb_vec dir = {b->vel.x / s, b->vel.y / s};
    tb_vec want = {b->pos.x + dir.x * d, b->pos.y + dir.y * d}, got;
    if (!confine(b->pos, want, screens, n, &got)) { tb_stop(b); return false; }
    bool edge = got.x != want.x || got.y != want.y;
    if (edge) b->aimed = false;
    b->pos = got;
    b->vel = (tb_vec){got.x == want.x ? dir.x * s2 : 0, got.y == want.y ? dir.y * s2 : 0};
    if (hypot(b->vel.x, b->vel.y) < 5) tb_stop(b);
    else if (edge) lock_end(b);                     // it slides on in another direction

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
