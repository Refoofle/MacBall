#include "ball.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static double range(double x, double lo, double hi) { return x >= lo ? fmin(x, hi) : lo; }   // NaN gives lo

void tb_tune(tb_ball *b, double speed, double roll, double sensitivity) {
    roll = range(roll, 0, 1);
    b->gain = range(speed, 0.5, 2);
    b->drag = b->base_drag = 6 * pow(0.2, roll);        // 6 .. 1.2
    b->rub = b->base_rub = 600 * pow(0.25, roll);       // 600 .. 150
    b->min_launch = 600 * pow(1.0 / 6, range(sensitivity, 0, 1));   // 600 .. 100
}

// Rolling friction keeps a heavy ball going steadily and then stops it; air slows a light one at once.
static const struct { double gain, drag, rub, bounce; } KIND[TB_KINDS] = {
    [TB_STANDARD] = {1,    1,    1,   0.8},
    [TB_BOWLING]  = {0.8,  0.35, 1.6, 0.4},
    [TB_PINGPONG] = {1.35, 2.5,  0.3, 0.95},
    [TB_ICE]      = {1,    0.4,  0.4, 0.8},
};

void tb_shape(tb_ball *b, int kind, double bounce) {
    if (kind < 0 || kind >= TB_KINDS) kind = TB_STANDARD;
    b->gain *= KIND[kind].gain;
    b->drag = b->base_drag *= KIND[kind].drag;
    b->rub = b->base_rub *= KIND[kind].rub;
    b->bounce = range(bounce, 0, 1) * KIND[kind].bounce;
}

void tb_init(tb_ball *b) { memset(b, 0, sizeof *b); tb_tune(b, 1, 0.5, 0.5); }
void tb_stop(tb_ball *b) { b->rolling = b->aimed = b->spinning = false; b->vel = (tb_vec){0, 0}; }

static double dist(tb_vec a, tb_vec b) { return hypot(a.x - b.x, a.y - b.y); }

static void remember_sent(tb_ball *b, tb_vec p) { b->sent[b->sent_n++ % TB_HIST] = p; }

static bool was_sent(const tb_ball *b, tb_vec p) {
    int n = b->sent_n < TB_HIST ? b->sent_n : TB_HIST;
    for (int i = 0; i < n; i++) if (dist(b->sent[i], p) <= TB_TOLERANCE) return true;
    return false;
}

// The speed the ball gets if the finger lifts now. False when that is not a flick.
static bool measure(const tb_ball *b, double t, tb_vec cursor, tb_vec *out, double *finger) {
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
    *finger = s;
    v.x *= b->gain; v.y *= b->gain; s *= b->gain;
    if (s > TB_MAX_SPEED) { v.x *= TB_MAX_SPEED / s; v.y *= TB_MAX_SPEED / s; }
    *out = v;
    return true;
}

// Fixes where the ball is headed, before the magnet changes anything.
static void lock_end(tb_ball *b) {
    b->span = tb_landing(b, &b->end) ? dist(b->pos, b->end) : 0;
}

static void set_off(tb_ball *b, double t, tb_vec cursor) {
    double s = hypot(b->vel.x, b->vel.y), k = b->base_rub / b->base_drag;
    double brake = fmax(1, log1p(s / k) / b->base_drag / TB_LONG_ROLL);
    b->drag = b->base_drag * brake;
    b->rub = b->base_rub * brake;
    b->flung = s > 0 ? (tb_vec){b->vel.x / s, b->vel.y / s} : (tb_vec){0, 0};
    b->start = b->pos = b->last_post = cursor;
    b->t0 = b->t_last = t;
    b->sent_n = 0;
    b->aimed = b->stepped = b->caught = b->spinning = b->holed = b->drifts = false;
    b->rolls++;
    remember_sent(b, cursor);
    b->rolling = true;
    lock_end(b);
}

static bool launch(tb_ball *b, double t, tb_vec cursor) {
    if (!measure(b, t, cursor, &b->vel, &b->flick)) return false;
    set_off(b, t, cursor);
    return true;
}

bool tb_throw(tb_ball *b, double t, tb_vec cursor, tb_vec v) {
    double s = hypot(v.x, v.y);
    if (b->touching || !isfinite(t) || !isfinite(cursor.x) || !isfinite(cursor.y) || !isfinite(s) || s < 50) return false;
    double cut = fmin(1, TB_MAX_SPEED / s);
    b->vel = (tb_vec){v.x * cut, v.y * cut};
    b->flick = 0;
    set_off(b, t, cursor);
    return true;
}

bool tb_touch(tb_ball *b, double t, int contacts, tb_vec cursor, bool button, bool allowed) {
    if (!isfinite(t) || !isfinite(cursor.x) || !isfinite(cursor.y)) { tb_stop(b); return false; }
    if (contacts > 0) {
        b->caught = false;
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

// Rolling into the Dock from outside: returns true and puts *at back at its edge.
static bool off_dock(const tb_ball *b, tb_vec from, tb_vec *at) {
    if (!b->surfaces || !b->ground) return false;
    tb_rect d = b->ground->dock;
    if (!(d.x1 > d.x0 && d.y1 > d.y0) || inside(d, from) || !inside(d, *at)) return false;
    if (b->aimed && inside(d, b->target)) return false;      // on its way to something in the Dock
    if (from.y < d.y0) at->y = d.y0 - 1;
    else if (from.x < d.x0) at->x = d.x0 - 1;
    else if (from.x > d.x1 - 1) at->x = d.x1;
    else at->y = d.y1;
    return true;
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

int tb_cage(const tb_rect *s, int n, tb_rect w, tb_vec p, tb_rect *out) {
    int k = 0;
    bool in = false;
    for (int i = 0; i < n; i++) {
        tb_rect r = {fmax(s[i].x0, w.x0), fmax(s[i].y0, w.y0), fmin(s[i].x1, w.x1), fmin(s[i].y1, w.y1)};
        if (!(r.x1 - r.x0 >= 40 && r.y1 - r.y0 >= 40)) continue;
        in |= inside(r, p);
        out[k++] = r;
    }
    return in ? k : 0;
}

bool tb_drift(tb_ball *b, double t, tb_vec at, const tb_rect *screens, int n) {
    double g = hypot(b->pull.x, b->pull.y);
    if (b->touching || b->rolling || !isfinite(t) || !isfinite(at.x) || !isfinite(at.y) || !(g >= TB_HOLD) || !isfinite(g)) return false;
    tb_vec want = {at.x + b->pull.x / g * 4, at.y + b->pull.y / g * 4}, got;
    if (!confine(at, want, screens, n, &got)) return false;
    off_dock(b, at, &got);
    if (hypot(got.x == want.x ? b->pull.x : 0, got.y == want.y ? b->pull.y : 0) < TB_HOLD) return false;
    b->vel = (tb_vec){0, 0};
    b->flick = 0;
    set_off(b, t, at);
    b->drifts = true;
    return true;
}

// How far the ball still goes from speed s. Scaling both frictions by f divides this by f.
static double remaining(const tb_ball *b, double s) {
    double k = b->rub / b->drag;
    return (s - k * log1p(s / k)) / b->drag;
}

int tb_window_at(const tb_ground *g, tb_vec p) {
    for (int i = 0; i < g->n; i++) {
        tb_rect r = g->window[i];
        if (p.x >= r.x0 && p.x < r.x1 && p.y >= r.y0 && p.y < r.y1) return i;
    }
    return -1;
}

// How much friction there is at p, compared with the ball's own. Late in a roll it grows, so
// that even ice lets the ball stop by itself.
static double grip(const tb_ball *b, tb_vec p, double age) {
    if (!b->surfaces || !b->ground) return 1;
    double m = tb_window_at(b->ground, p) < 0 ? 0.3 : 2;
    return !b->drifts && age > 2.4 ? m * exp(4 * (age - 2.4)) : m;
}

// One step of friction: takes the speed down and returns how far the ball gets.
static double slow_down(double drag, double rub, double dt, double *s) {
    // Exact solution of  ds/dt = -drag*s - rub  over this step.
    double k = rub / drag, left = log1p(*s / k) / drag, tau = fmin(dt, left), e = exp(-drag * tau);
    double d = (*s + k) / drag * (1 - e) - k * tau;
    *s = left <= dt ? 0 : (*s + k) * e - k;
    return d;
}

bool tb_landing(const tb_ball *b, tb_vec *out) {
    double s = hypot(b->vel.x, b->vel.y);
    if (!b->rolling || !(s >= 1)) return false;
    tb_vec dir = {b->vel.x / s, b->vel.y / s}, p = b->pos;
    double d = 0;
    if (b->surfaces && b->ground && !b->aimed) {
        for (double age = b->t_last - b->t0; s >= 5 && age < TB_MAX_ROLL; age += 0.016) {
            double m = grip(b, p, age), gone = slow_down(b->drag * m, b->rub * m, 0.016, &s);
            d += gone;
            p = (tb_vec){b->pos.x + dir.x * d, b->pos.y + dir.y * d};
        }
    } else d = remaining(b, s);
    *out = (tb_vec){b->pos.x + dir.x * d, b->pos.y + dir.y * d};
    return true;
}

// Never more than about a third of the whole roll, so a flick still goes where it was sent.
static double reach_of(double span, double pull) {
    pull = range(pull, 0, 1);
    return pull > 0 ? fmin(20 + 70 * pull, 0.35 * span) : 0;
}

double tb_reach(const tb_ball *b, double pull) { return b->rolling ? reach_of(b->span, pull) : 0; }

bool tb_foresee(const tb_ball *b, double t, tb_vec cursor, tb_ball *lifted) {
    if (!b->touching || b->clicked || b->max_contacts != 1 || !isfinite(t) || !isfinite(cursor.x) || !isfinite(cursor.y)) return false;
    *lifted = *b;
    return launch(lifted, t, cursor);
}

// Late in a roll some buttons can no longer be reached without a visible jerk.
static bool can_reach(const tb_ball *b, tb_vec at) {
    double s = hypot(b->vel.x, b->vel.y), x = at.x - b->pos.x, y = at.y - b->pos.y, away = hypot(x, y);
    if (!(s >= 1)) return false;
    if (away < 1) return true;
    double f = remaining(b, s) / away, least = b->surfaces ? 0.2 : 0.55, most = b->surfaces ? 4 : 2.2;
    if (b->surfaces && log1p(s * b->drag / b->rub) / b->drag / f > TB_LONG_ROLL) return false;     // would take too long
    return f > least && f < most && (b->vel.x * x + b->vel.y * y) / (s * away) > cos(0.6);
}

// The place in a button nearest to p, a little inside its edge. False for nonsense.
static bool spot_in(tb_rect r, tb_vec p, tb_vec *at) {
    double w = r.x1 - r.x0, h = r.y1 - r.y0;
    if (!(w >= 2 && h >= 2) || !isfinite(w) || !isfinite(h)) return false;
    double mx = fmin(8, w / 3), my = fmin(8, h / 3);
    *at = (tb_vec){fmin(fmax(p.x, r.x0 + mx), r.x1 - mx), fmin(fmax(p.y, r.y0 + my), r.y1 - my)};
    return true;
}

bool tb_aim(tb_ball *b, const tb_button *r, int n, double pull) {
    double reach = tb_reach(b, pull), best = INFINITY;
    if (reach <= 0 || b->stepped || b->spinning) return false;
    bool found = false;
    for (int i = 0; i < n; i++) {
        tb_vec at;
        if (!spot_in(r[i].r, b->end, &at)) continue;
        double d = dist(at, b->end), cost = d * (1 - 0.5 * range(r[i].fav, 0, 1));
        if (d <= reach && cost < best && can_reach(b, at)) { best = cost; b->target = at; b->goal = r[i].r; found = true; }
    }
    if (found) b->aimed = true;
    return found;
}

bool tb_small(const tb_ball *b, double ease) {
    ease = range(ease, 0, 1);
    return ease > 0 && b->rolling && b->flick > 0 && b->flick < b->min_launch + 900 * ease;
}

// The speed that makes the ball stop by itself after d points.
static double speed_for(const tb_ball *b, double d) {
    double lo = 0, hi = TB_MAX_SPEED;
    for (int i = 0; i < 40; i++) { double m = (lo + hi) / 2; if (remaining(b, m) < d) lo = m; else hi = m; }
    return hi;
}

bool tb_next(tb_ball *b, const tb_button *r, int n) {
    if (!b->rolling || b->spinning) return false;
    double best = b->stepped ? b->step_cost - 1 : INFINITY;     // a late answer may know a nearer one
    bool found = false;
    for (int i = 0; i < n; i++) {
        tb_vec at, s = b->start;
        if (!spot_in(r[i].r, s, &at)) continue;
        if (s.x >= r[i].r.x0 && s.x < r[i].r.x1 && s.y >= r[i].r.y0 && s.y < r[i].r.y1) continue;    // already on it
        double x = at.x - s.x, y = at.y - s.y, d = hypot(x, y);
        double c = (x * b->flung.x + y * b->flung.y) / d;       // how straight ahead it is
        if (!(d <= TB_AHEAD) || !(c > cos(0.7))) continue;
        // The ball may have rolled on since: never turn it back.
        double hx = at.x - b->pos.x, hy = at.y - b->pos.y, left = hypot(hx, hy);
        if (left < 1 || (hx * b->vel.x + hy * b->vel.y) < 0.17 * left * hypot(b->vel.x, b->vel.y)) continue;
        double cost = d / (c * c) * (1 - 0.3 * range(r[i].fav, 0, 1));
        if (cost < best) { best = cost; b->target = at; b->goal = r[i].r; found = true; }
    }
    if (!found) return false;
    double x = b->target.x - b->pos.x, y = b->target.y - b->pos.y, d = hypot(x, y), s = speed_for(b, d);
    b->vel = (tb_vec){x / d * s, y / d * s};
    b->aimed = b->stepped = true;
    b->step_cost = best;
    lock_end(b);
    return true;
}

typedef struct { tb_vec p; double d; } spot;
static int nearer(const void *a, const void *b) {
    double x = ((const spot *)a)->d, y = ((const spot *)b)->d;
    return (x > y) - (x < y);
}

// Grid places within reach of `from`, nearest first; with a direction, only those ahead.
static int spots(tb_vec from, double reach, const tb_vec *dir, tb_vec *out) {
    enum { SIDE = 20 };
    spot all[(2 * SIDE + 1) * (2 * SIDE + 1)];
    int n = 0, side = (int)ceil(range(reach, 0, SIDE * TB_GRID) / TB_GRID);
    tb_vec u = dir ? *dir : (tb_vec){1, 0}, v = {-u.y, u.x};    // the grid lies along the direction
    for (int i = dir ? 1 : -side; i <= side; i++)
        for (int j = -side; j <= side; j++) {
            double d = hypot(i, j) * TB_GRID;
            if (d > reach || (dir && abs(j) > 1 && i < d / TB_GRID * cos(0.6))) continue;
            all[n++] = (spot){{from.x + (u.x * i + v.x * j) * TB_GRID, from.y + (u.y * i + v.y * j) * TB_GRID}, d};
        }
    qsort(all, (size_t)n, sizeof *all, nearer);
    if (n > TB_SPOTS_MAX) n = TB_SPOTS_MAX;
    for (int i = 0; i < n; i++) out[i] = all[i].p;
    return n;
}
int tb_spots_around(tb_vec near, double reach, tb_vec *out) { return spots(near, reach, NULL, out); }
int tb_spots_ahead(tb_vec from, tb_vec direction, tb_vec *out) { return spots(from, TB_AHEAD, &direction, out); }

void tb_found_add(tb_found *f, double t, const tb_button *r, int n) {
    for (int i = 0; i < n; i++) {
        int at = -1, oldest = 0;
        for (int j = 0; j < f->n; j++) {
            if (!memcmp(&f->r[j].r, &r[i].r, sizeof r->r)) at = j;
            if (f->t[j] < f->t[oldest]) oldest = j;
        }
        if (at < 0) at = f->n < TB_FOUND_MAX ? f->n++ : oldest;
        f->r[at] = r[i];
        f->t[at] = t;
    }
}

int tb_found_fresh(const tb_found *f, double t, tb_button *out) {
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
    return range(remaining(b, s) / away, b->surfaces ? 0.18 : 0.5, b->surfaces ? 4.5 : 2.5);
}

static bool post(tb_ball *b, tb_vec at, tb_vec *out) {
    tb_vec p = {floor(at.x), floor(at.y)};
    if (p.x == b->last_post.x && p.y == b->last_post.y) return false;
    b->last_post = p;
    remember_sent(b, p);
    *out = p;
    return true;
}

// Close to its target the ball can circle it like a coin in a funnel.
static void start_spiral(tb_ball *b, double t) {
    double x = b->pos.x - b->target.x, y = b->pos.y - b->target.y, r = hypot(x, y);
    if (b->spiral <= 0 || r < 12 || r > fmin(70, 0.5 * b->span)) return;
    b->spinning = true;
    b->spin_t = t;
    b->spin_r = r;
    b->spin_a = atan2(y, x);
    b->spin_way = x * b->vel.y - y * b->vel.x >= 0 ? 1 : -1;
}

static bool spin(tb_ball *b, double t, const tb_rect *screens, int n, tb_vec *out) {
    double turns = range(b->spiral, 1, 4), u = (t - b->spin_t) / (0.25 + 0.3 * turns);
    tb_vec at = b->target;
    if (u < 1) {
        double r = b->spin_r * (1 - u), a = b->spin_a + b->spin_way * 2 * M_PI * turns * pow(u, 1.3);
        at.x += r * cos(a);
        at.y += r * sin(a);
    }
    if (!confine(b->pos, at, screens, n, &at)) { tb_stop(b); return false; }
    b->pos = at;
    if (u >= 1) { tb_stop(b); b->caught = true; }
    return post(b, at, out);
}

// The black hole: bends the ball towards its corner, and at the centre moves it to the opposite one.
static void fall_in(tb_ball *b, double dt, const tb_rect *screens, int n) {
    for (int i = 0; i < n; i++) {
        tb_rect r = screens[i];
        if (!inside(r, b->pos)) continue;
        bool right = b->hole == TB_TOP_RIGHT || b->hole == TB_BOTTOM_RIGHT, low = b->hole == TB_BOTTOM_LEFT || b->hole == TB_BOTTOM_RIGHT;
        if (r.x1 - r.x0 < 3 * TB_HOLE || r.y1 - r.y0 < 3 * TB_HOLE) return;       // no room for one
        double x = (right ? r.x1 : r.x0) - b->pos.x, y = (low ? r.y1 : r.y0) - b->pos.y, d = hypot(x, y);
        if (d > TB_HOLE) return;
        double s = hypot(b->vel.x, b->vel.y);
        if (d > 24) {                                   // stay clear of the very corner: macOS has shortcuts there
            double mix = 1 - exp(-20 * (1 - d / TB_HOLE) * dt), want = fmax(s, 700);
            b->vel.x += (x / d * want - b->vel.x) * mix;
            b->vel.y += (y / d * want - b->vel.y) * mix;
            return;
        }
        b->warp_from = b->pos;
        b->pos = (tb_vec){right ? r.x0 + 40 : r.x1 - 40, low ? r.y0 + 40 : r.y1 - 40};
        double cx = (r.x0 + r.x1) / 2 - b->pos.x, cy = (r.y0 + r.y1) / 2 - b->pos.y, c = hypot(cx, cy);
        s = fmax(s, 900);
        b->vel = (tb_vec){cx / c * s, cy / c * s};
        b->holed = true;
        b->stepped = false;
        b->flick = 0;
        b->warps++;
        lock_end(b);
        return;
    }
}

// Wrecking ball: has it just run into the side of a window at speed? Coming out from under one
// window onto another that lay behind it is no hit.
static void strike(tb_ball *b, tb_vec before, double s) {
    if (!b->wrecks || !b->ground || s < TB_HARD) return;
    int to = tb_window_at(b->ground, b->pos);
    if (to < 0) return;
    tb_rect r = b->ground->window[to];
    if (inside(r, before) || (b->aimed && inside(r, b->target))) return;       // do not push its own target away
    b->strikes++;
    b->struck = to;
    b->struck_speed = s;
    b->struck_dir = (tb_vec){b->vel.x / s, b->vel.y / s};
    if (b->aimed) return;
    b->vel.x *= 0.65;                               // the window takes some of the speed
    b->vel.y *= 0.65;
    lock_end(b);
}

bool tb_step(tb_ball *b, double t, tb_vec cursor, bool button, bool allowed,
             const tb_rect *screens, int n, tb_vec *out) {
    if (!b->rolling) return false;
    double g = hypot(b->pull.x, b->pull.y);
    bool falls = g > 0 && isfinite(g);
    b->drifts |= falls && g >= TB_HOLD;
    double dt = t - b->t_last;
    if (!allowed || button || b->touching || !isfinite(t) || dt < 0 || dt > 0.25 ||
        t - b->t0 > (b->drifts ? TB_DRIFT : TB_MAX_ROLL) + (b->spinning ? TB_SPIRAL : 0) || !isfinite(cursor.x) || !isfinite(cursor.y)) {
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

    if (b->aimed && !b->spinning) start_spiral(b, t);
    if (b->spinning) return spin(b, t, screens, n, out);
    if (b->hole > TB_NO_HOLE && b->hole < TB_CORNERS && !b->holed && !b->aimed) fall_in(b, dt, screens, n);
    if (falls && !b->aimed) {
        b->vel.x += b->pull.x * dt;
        b->vel.y += b->pull.y * dt;
    }

    double f = b->aimed ? steer(b, dt) : 1, drag = b->drag * f, rub = b->rub * f * (falls && !b->aimed ? 0.25 : 1);
    if (!b->aimed) { double m = grip(b, b->pos, t - b->t0); drag *= m; rub *= m; }

    double s = hypot(b->vel.x, b->vel.y);
    if (!isfinite(s) || (s < 1 && (b->aimed || g < TB_HOLD))) {
        bool there = b->aimed && dist(b->pos, b->target) < 3;
        tb_stop(b);
        b->caught = there;
        return false;
    }
    s = fmax(s, 1e-6);
    double s2 = s, d = slow_down(drag, rub, dt, &s2);
    tb_vec dir = {b->vel.x / s, b->vel.y / s};
    tb_vec want = {b->pos.x + dir.x * d, b->pos.y + dir.y * d}, got;
    if (!confine(b->pos, want, screens, n, &got)) { tb_stop(b); return false; }
    double bounce = off_dock(b, b->pos, &got) ? (falls ? 0.8 : 0.95) : b->bounce;
    tb_vec before = b->pos;
    bool edge = got.x != want.x || got.y != want.y;
    if (edge) { b->aimed = b->stepped = false; b->flick = 0; }
    bool there = b->aimed && dist(got, b->target) < 3;
    b->pos = got;
    bool ex = got.x != want.x, ey = got.y != want.y;
    double ix = ex ? fabs(dir.x * s2) : 0, iy = ey ? fabs(dir.y * s2) : 0;
    double bx = ix > 60 ? bounce : 0, by = iy > 60 ? bounce : 0;      // too slow to bounce: comes to rest there
    b->vel = (tb_vec){dir.x * s2 * (ex ? -bx : 1), dir.y * s2 * (ey ? -by : 1)};
    if (ix > 60 || iy > 60) {
        b->turns++;
        b->hit_at = got;
        b->hit_speed = hypot(ix, iy);
        b->hit_dir = (tb_vec){ix > 60 ? (dir.x > 0 ? -1 : 1) : 0, iy > 60 ? (dir.y > 0 ? -1 : 1) : 0};
    }
    if (!edge) strike(b, before, s);
    bool slides = falls && !there && hypot(ex ? 0 : b->pull.x, ey ? 0 : b->pull.y) >= TB_HOLD;
    if (hypot(b->vel.x, b->vel.y) < 5 && !(slides && !b->aimed)) { tb_stop(b); b->caught = there; }
    else if (edge) lock_end(b);                     // it goes on in another direction

    return post(b, got, out);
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
