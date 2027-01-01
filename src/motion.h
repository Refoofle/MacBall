// Makes sense of the MacBook's motion sensor. Pure logic: no OS calls.
#ifndef MOTION_H
#define MOTION_H
#include <stdbool.h>
#include "ball.h"

typedef struct { double level[3], right[3], down[3]; } motion_pose;    // reading when level; how it changes when tipped that way

typedef enum { MOTION_READY, MOTION_LIFT_RIGHT, MOTION_LOWER, MOTION_LIFT_BACK } motion_step;

typedef struct {
    motion_pose pose;
    bool started, levelled;
    double t, smooth[3], slow[3], quick[3];
    motion_step step; double step_t, steady_t; double trial[3];   // the guided set-up
    bool in_nudge, has_nudge; double nudge_t, rest_until; tb_vec sum, nudge;
} motion;

void motion_init(motion *m);
// One reading in g. sensitivity is 0-1: how gentle a push counts as a nudge; 0 for none.
void motion_sample(motion *m, double t, const double r[3], double sensitivity);
tb_vec motion_tilt(const motion *m);                // how far it is tipped, in g: x right, y towards the person
bool motion_nudge(motion *m, tb_vec *speed);        // a push since the last call, as a speed for the ball
void motion_level(motion *m);                       // the way it lies now is level
void motion_setup(motion *m);                       // learns the directions: lift the right edge, lower it, lift the back
#endif
