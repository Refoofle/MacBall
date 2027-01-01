// Makes sense of the MacBook's motion sensor. Pure logic: no OS calls.
#ifndef MOTION_H
#define MOTION_H
#include <stdbool.h>
#include "ball.h"

typedef struct { double level[3], right[3], down[3]; } motion_pose;    // reading when level; how it changes when tipped that way

typedef enum { MOTION_READY, MOTION_LIFT_RIGHT, MOTION_LOWER, MOTION_LIFT_BACK } motion_step;

// What to listen for, each 0-1: how gentle it may be, 0 for not at all.
typedef struct { double nudge, slap, shake; } motion_wants;

typedef struct {
    motion_pose pose;
    bool started, levelled;
    double t, smooth[3], slow[3], quick[3];
    motion_step step; double step_t, steady_t; double trial[3];   // the guided set-up
    bool in_nudge, has_nudge; double nudge_t, nudge_due, rest_until; tb_vec sum, nudge;
    bool in_hit, slapped; double hit_t, hit_peak, calm_until;
    int swings; bool shaken; double swing[3], swing_t, strong_t, shake_rest;
} motion;

void motion_init(motion *m);
void motion_sample(motion *m, double t, const double r[3], motion_wants wants);      // one reading in g
tb_vec motion_tilt(const motion *m);                // how far it is tipped, in g: x right, y towards the person
bool motion_nudge(motion *m, tb_vec *speed);        // a push since the last call, as a speed for the ball
// A nudge pushes one way, a slap is over at once, and a shake goes back and forth.
bool motion_slap(motion *m);                        // a slap since the last call
bool motion_shake(motion *m);                       // a shake since the last call
void motion_level(motion *m);                       // the way it lies now is level
void motion_setup(motion *m);                       // learns the directions: lift the right edge, lower it, lift the back
#endif
