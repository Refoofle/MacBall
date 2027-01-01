// Trackball physics. Pure logic: no OS calls, so it can be tested anywhere.
#ifndef BALL_H
#define BALL_H
#include <stdbool.h>

typedef struct { double x, y; } tb_vec;
typedef struct { double x0, y0, x1, y1; } tb_rect;   // x1/y1 are exclusive
typedef struct { tb_rect r; double fav; } tb_button;   // fav is 0-1: how often it gets clicked
typedef enum { TB_STANDARD, TB_BOWLING, TB_PINGPONG, TB_ICE, TB_KINDS } tb_kind;

#define TB_MAX_ROLL   4.0      // seconds; a roll never lasts longer than this
#define TB_SPIRAL     1.5      // seconds; the longest spiral, on top of that
#define TB_DRIFT      20.0     // seconds; with gravity a roll may go on this long
#define TB_HOLD       60.0     // pt/s^2; gravity weaker than this does not move a resting ball
#define TB_HOLE       140.0    // points from a corner within which the black hole pulls
#define TB_LONG_ROLL  3.6      // seconds; a slippery ball gets enough friction to stop by then
#define TB_MAX_SPEED  6000.0   // points/second
#define TB_AHEAD      240.0    // points; how far a small flick looks for the next button
#define TB_GRID       14.0     // points between places looked at
#define TB_SPOTS_MAX  256
#define TB_MIN_TRAVEL 8.0      // points; keeps taps from rolling
#define TB_WINDOW     0.060    // seconds of movement used to measure a flick
#define TB_SETTLE     0.050    // late trackpad motion is accepted this long
#define TB_TOLERANCE  1.5      // points of mismatch that mean "someone else moved it"
#define TB_TICK_GAP   0.016    // seconds; clicks never come faster than this
#define TB_HIST       32
#define TB_FOUND_MAX  64
#define TB_FOUND_AGE  0.5      // seconds; a button seen longer ago than this may have moved

typedef enum { TB_NO_HOLE, TB_TOP_LEFT, TB_TOP_RIGHT, TB_BOTTOM_LEFT, TB_BOTTOM_RIGHT, TB_CORNERS } tb_corner;

// What the ball rolls over: ice where the desktop shows, sand on windows, and the Dock, which is
// rubber. Windows are listed front to back.
#define TB_WINDOWS    48
#define TB_HARD       1500.0   // points/second; a hit this hard moves a window
typedef struct { tb_rect window[TB_WINDOWS]; int n; tb_rect dock; } tb_ground;

typedef struct { double t; tb_vec p; } tb_sample;

typedef struct {
    double drag, rub;                   // viscous (1/s) and rolling (pt/s^2) friction of this roll
    double base_drag, base_rub;         // the same as set, before any limit on this roll
    double bounce;                      // 0-1: speed kept when it hits a screen edge; 0 slides along
    double gain, min_launch;            // flick multiplier; lifting slower than this does not roll
    bool touching, clicked, rolling;
    int max_contacts;
    tb_vec gesture_start;
    tb_sample hist[TB_HIST]; int hist_n;    // ring of finger-driven positions
    tb_vec sent[TB_HIST];    int sent_n;    // ring of positions we asked for
    tb_vec pos, vel, last_post;
    double t0, t_last;
    tb_vec end; double span;            // where the flick was headed at lift-off, and how far that was
    tb_vec start, flung; double flick;  // where the finger lifted, which way, and how fast it moved
    bool aimed; tb_vec target;          // button magnet: where to come to rest
    tb_rect goal;                       // the button that belongs to
    bool stepped; double step_cost;     // heading for the next button after a small flick
    bool caught;                        // the last roll ended on its button
    // Extras, set directly by the mover.
    tb_vec pull;                        // gravity in pt/s^2; zero for none
    bool drifts;                        // gravity has worked on this roll, so it may last longer
    int hole;                           // a tb_corner that swallows the ball and spits it out opposite
    int spiral;                         // times around the target before landing on it
    const tb_ground *ground;            // where the windows are; NULL when nothing needs it
    bool surfaces;                      // ice, sand and rubber
    bool wrecks;                        // hard hits on windows count
    unsigned strikes; int struck; tb_vec struck_dir; double struck_speed;    // the last such hit
    bool holed; unsigned warps; tb_vec warp_from;    // been through the hole this roll; how often ever
    bool spinning; double spin_t, spin_r, spin_a, spin_way;
    tb_vec hit_at, hit_dir; double hit_speed;        // the last edge: where, which way is off it, how hard
    unsigned turns;                     // counts edges hit, because each one changes where it is headed
    unsigned rolls;                     // counts launches, so a late search can be told apart
    tb_vec tick_at; double tick_path, tick_t; bool tick_ready;
} tb_ball;

void tb_init(tb_ball *b);
// speed 0.5-2, roll 0-1 (short to long), sensitivity 0-1
void tb_tune(tb_ball *b, double speed, double roll, double sensitivity);
// The kind of ball changes its weight and friction; bounce is 0-1. Call after tb_tune.
void tb_shape(tb_ball *b, int kind, double bounce);
void tb_stop(tb_ball *b);

// One trackpad frame. Returns true when a lift has just set the ball rolling.
bool tb_touch(tb_ball *b, double t, int contacts, tb_vec cursor, bool button, bool allowed);

// Sets the ball going by something other than a flick: at vel, or from rest by b->pull alone.
// tb_drift is false when it would not move, because the pull is weak or an edge is in the way.
bool tb_throw(tb_ball *b, double t, tb_vec cursor, tb_vec vel);
bool tb_drift(tb_ball *b, double t, tb_vec cursor, const tb_rect *screens, int n);

// Window cage: cuts the screens down to the parts within the window. 0 if p is not in it.
int tb_cage(const tb_rect *screens, int n, tb_rect window, tb_vec p, tb_rect *out);

// One roll step. Returns true when the pointer should move to *out.
bool tb_step(tb_ball *b, double t, tb_vec cursor, bool button, bool allowed,
             const tb_rect *screens, int n, tb_vec *out);

// Button magnet. tb_landing says where the ball will stop by itself. tb_aim picks the
// button nearest to where the flick was headed and makes the ball settle on it, mostly by
// changing the friction. Buttons further off than tb_reach are left alone; that is fixed at
// lift-off, so a late answer does not shrink it. pull is 0-1; 0 does nothing.
// Of several in reach, one that is clicked often wins from one that is a little nearer.
// tb_foresee gives the ball as it would roll if the finger lifted now. False if it would not.
int tb_window_at(const tb_ground *g, tb_vec p);     // the front window there, or -1 for the desktop

bool tb_landing(const tb_ball *b, tb_vec *out);
double tb_reach(const tb_ball *b, double pull);
bool tb_aim(tb_ball *b, const tb_button *buttons, int n, double pull);
bool tb_foresee(const tb_ball *b, double t, tb_vec cursor, tb_ball *lifted);

// Flick to the next button. tb_small says whether this was a small flick; ease is 0-1, higher
// counts stronger flicks as small, 0 none. tb_next then sends the ball to the nearest button
// in the direction of the flick, wherever it would have stopped by itself.
bool tb_small(const tb_ball *b, double ease);
bool tb_next(tb_ball *b, const tb_button *buttons, int n);

// Where to look for buttons, most useful places first. out holds TB_SPOTS_MAX.
int tb_spots_around(tb_vec near, double reach, tb_vec *out);
int tb_spots_ahead(tb_vec from, tb_vec direction, tb_vec *out);

// Buttons seen during this touch and the roll after it.
typedef struct { tb_button r[TB_FOUND_MAX]; double t[TB_FOUND_MAX]; int n; } tb_found;
void tb_found_add(tb_found *f, double t, const tb_button *r, int n);
int tb_found_fresh(const tb_found *f, double t, tb_button *out);     // out holds TB_FOUND_MAX

// Call with every pointer position while the ball turns under a finger or rolls.
// Returns true each time it has turned far enough for the next click.
bool tb_tick(tb_ball *b, double t, tb_vec cursor, double spacing);
#endif
