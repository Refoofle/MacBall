// Trackball physics. Pure logic: no OS calls, so it can be tested anywhere.
#ifndef BALL_H
#define BALL_H
#include <stdbool.h>

typedef struct { double x, y; } tb_vec;
typedef struct { double x0, y0, x1, y1; } tb_rect;   // x1/y1 are exclusive

#define TB_MAX_ROLL   4.0      // seconds; a roll never lasts longer than this
#define TB_MAX_SPEED  6000.0   // points/second
#define TB_MIN_TRAVEL 8.0      // points; keeps taps from rolling
#define TB_WINDOW     0.060    // seconds of movement used to measure a flick
#define TB_SETTLE     0.050    // late trackpad motion is accepted this long
#define TB_TOLERANCE  1.5      // points of mismatch that mean "someone else moved it"
#define TB_TICK_GAP   0.016    // seconds; clicks never come faster than this
#define TB_HIST       32

typedef struct { double t; tb_vec p; } tb_sample;

typedef struct {
    double drag, rub;                   // viscous (1/s) and rolling (pt/s^2) friction
    double gain, min_launch;            // flick multiplier; lifting slower than this does not roll
    bool touching, clicked, rolling;
    int max_contacts;
    tb_vec gesture_start;
    tb_sample hist[TB_HIST]; int hist_n;    // ring of finger-driven positions
    tb_vec sent[TB_HIST];    int sent_n;    // ring of positions we asked for
    tb_vec pos, vel, last_post;
    double t0, t_last;
    tb_vec tick_at; double tick_path, tick_t; bool tick_ready;
} tb_ball;

void tb_init(tb_ball *b);
// speed 0.5-2, roll 0-1 (short to long), sensitivity 0-1
void tb_tune(tb_ball *b, double speed, double roll, double sensitivity);
void tb_stop(tb_ball *b);

// One trackpad frame. Returns true when a lift has just set the ball rolling.
bool tb_touch(tb_ball *b, double t, int contacts, tb_vec cursor, bool button, bool allowed);

// One roll step. Returns true when the pointer should move to *out.
bool tb_step(tb_ball *b, double t, tb_vec cursor, bool button, bool allowed,
             const tb_rect *screens, int n, tb_vec *out);

// Call with every pointer position while the ball turns under a finger or rolls.
// Returns true each time it has turned far enough for the next click.
bool tb_tick(tb_ball *b, double t, tb_vec cursor, double spacing);
#endif
