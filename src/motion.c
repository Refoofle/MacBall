#include "motion.h"
#include <math.h>
#include <string.h>

#define LIFTED   0.06     // g; about 3 cm under one edge
#define LOWERED  0.025
#define STEADY   0.4      // seconds
#define PATIENCE 40.0     // seconds for each step of the set-up
#define PUSH     150000.0 // points/second for a push of 1 g during 1 s

static double dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static bool unit(double v[3]) {
    double n = sqrt(dot(v, v));
    if (!(n > 1e-6)) return false;
    for (int i = 0; i < 3; i++) v[i] /= n;
    return true;
}

void motion_init(motion *m) {
    memset(m, 0, sizeof *m);
    // A guess until the set-up has been done: the axes of Apple's other devices.
    m->pose = (motion_pose){{0, 0, -1}, {1, 0, 0}, {0, -1, 0}};
}

void motion_level(motion *m) {
    if (!m->started) return;
    memcpy(m->pose.level, m->smooth, sizeof m->smooth);
    m->levelled = true;
}

void motion_setup(motion *m) {
    if (!m->started) return;
    motion_level(m);
    m->step = MOTION_LIFT_RIGHT;
    m->step_t = m->steady_t = m->t;
}

static void go(motion *m, motion_step next) { m->step = next; m->step_t = m->steady_t = m->t; }

static void set_up(motion *m, const double r[3]) {
    double d[3], wobble[3];
    for (int i = 0; i < 3; i++) { d[i] = m->smooth[i] - m->pose.level[i]; wobble[i] = r[i] - m->smooth[i]; }
    double along = dot(d, m->pose.level) / dot(m->pose.level, m->pose.level);
    for (int i = 0; i < 3; i++) d[i] -= along * m->pose.level[i];              // only the sideways part
    double tipped = sqrt(dot(d, d));
    bool there = m->step == MOTION_LOWER ? tipped < LOWERED : tipped > LIFTED;
    if (!there || dot(wobble, wobble) > 0.03 * 0.03) m->steady_t = m->t;
    if (m->t - m->step_t > PATIENCE) { m->step = MOTION_READY; return; }       // given up: the old directions stay
    if (m->t - m->steady_t < STEADY) return;
    if (m->step == MOTION_LOWER) { go(m, MOTION_LIFT_BACK); return; }
    unit(d);
    if (m->step == MOTION_LIFT_RIGHT) {                                        // tipped to the left
        for (int i = 0; i < 3; i++) m->trial[i] = -d[i];
        go(m, MOTION_LOWER);
        return;
    }
    double same = dot(d, m->trial);
    if (fabs(same) > 0.7) { m->steady_t = m->t; return; }                      // the same edge again: keep waiting
    for (int i = 0; i < 3; i++) d[i] -= same * m->trial[i];
    unit(d);                                                                   // tipped towards the person
    memcpy(m->pose.right, m->trial, sizeof d);
    memcpy(m->pose.down, d, sizeof d);
    m->step = MOTION_READY;
}

static void find_nudge(motion *m, double dt, double sensitivity) {
    double a[3];
    for (int i = 0; i < 3; i++) a[i] = m->quick[i] - m->slow[i];
    tb_vec p = {dot(a, m->pose.right), dot(a, m->pose.down)};
    double flat = hypot(p.x, p.y), up = sqrt(fmax(0, dot(a, a) - flat * flat)), least = 0.25 * pow(0.2, sensitivity);
    if (!m->in_nudge) {
        if (!(sensitivity > 0) || m->t < m->rest_until || flat < least || flat < up) return;
        m->in_nudge = true;
        m->nudge_t = m->t;
        m->sum = (tb_vec){0, 0};
    }
    double so_far = hypot(m->sum.x, m->sum.y);
    double ahead = so_far > 0 ? (p.x * m->sum.x + p.y * m->sum.y) / so_far : flat;
    if (ahead > 0.3 * least && m->t - m->nudge_t < 0.25) {
        m->sum.x += p.x * dt;
        m->sum.y += p.y * dt;
        return;
    }
    // The first push is over. What follows is the laptop stopping again, so ignore that.
    m->in_nudge = false;
    m->rest_until = m->t + 0.7;
    double took = m->t - m->nudge_t;
    if (took < 0.02 || took >= 0.25) return;                                   // a knock or key press; or it was tipped, not pushed
    double s = so_far * PUSH;
    if (!(s > 0)) return;
    double keep = fmin(fmax(s, 500), 4000) / s * PUSH;
    m->nudge = (tb_vec){-m->sum.x * keep, -m->sum.y * keep};                   // pushed right reads like tipped left
    m->has_nudge = true;
}

void motion_sample(motion *m, double t, const double r[3], double sensitivity) {
    for (int i = 0; i < 3; i++) if (!isfinite(r[i]) || fabs(r[i]) > 64) return;
    double dt = t - m->t;
    if (!m->started || !(dt >= 0 && dt < 0.5)) {
        for (int i = 0; i < 3; i++) m->smooth[i] = m->slow[i] = m->quick[i] = r[i];
        m->t = t;
        m->started = true;
        m->in_nudge = false;
        m->rest_until = t + 0.5;
        return;
    }
    m->t = t;
    double ks = 1 - exp(-dt / 0.08), kl = 1 - exp(-dt / 0.4), kq = 1 - exp(-dt / 0.008);
    for (int i = 0; i < 3; i++) {
        m->smooth[i] += ks * (r[i] - m->smooth[i]);
        if (!m->in_nudge) m->slow[i] += kl * (r[i] - m->slow[i]);
        m->quick[i] += kq * (r[i] - m->quick[i]);
    }
    if (m->step != MOTION_READY) { set_up(m, r); m->rest_until = t + 1; }
    else find_nudge(m, dt, sensitivity);
}

tb_vec motion_tilt(const motion *m) {
    double d[3];
    for (int i = 0; i < 3; i++) d[i] = m->smooth[i] - m->pose.level[i];
    tb_vec tip = {dot(d, m->pose.right), dot(d, m->pose.down)};
    double s = hypot(tip.x, tip.y), dead = 0.015;                              // a degree of slack
    if (!m->started || !(s > dead)) return (tb_vec){0, 0};
    double k = (fmin(s, 1) - dead) / s;
    return (tb_vec){tip.x * k, tip.y * k};
}

bool motion_nudge(motion *m, tb_vec *speed) {
    if (!m->has_nudge) return false;
    m->has_nudge = false;
    *speed = m->nudge;
    return true;
}
