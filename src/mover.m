// The mover: reads finger contacts, rolls the pointer after a flick, and plays clicks.
//
// It only ever ADDS pointer movement while no finger is on the trackpad. There is no
// event tap, no hidden or captured cursor and no synthetic mouse button, so trackpad
// and mouse input always reach macOS directly. Keep it that way.
#import <Cocoa/Cocoa.h>
#import <dlfcn.h>
#import <signal.h>
#import <sys/stat.h>
#import "ball.h"
#import "buttons.h"
#import "effects.h"
#import "guard.h"
#import "imu.h"
#import "motion.h"
#import "mover.h"
#import "settings.h"
#import "windows.h"

// Apple's private touch record. Only `state` and the position are used.
typedef struct {
    int32_t frame; double timestamp;
    int32_t path, state, finger, hand;
    float x, y, vx, vy;
    float rest[12];
} mt_touch;
_Static_assert(sizeof(mt_touch) == 96, "touch record size");
_Static_assert(offsetof(mt_touch, state) == 20, "touch state offset");
_Static_assert(offsetof(mt_touch, x) == 32, "touch position offset");

#define EARLY_GAP    0.04   // seconds between searches while the finger moves
#define EARLY_REACH  10.0   // points; a shorter reach is not worth asking for
#define EARLY_MARGIN 24.0   // points more, because the flick is still changing

#define GRAVITY_WAIT 0.7    // seconds after a touch or click before gravity takes over
#define GRAVITY_ENDS 60.0   // seconds without a touch after which it leaves the pointer alone
#define BAND_PULL    14.0   // points/second for each point the rubber band is pulled back
#define BAND_LEAST   12.0

typedef void *mt_device;
typedef int (*mt_callback)(mt_device, mt_touch *, int, double, int);

static dispatch_queue_t queue;            // everything below runs only here
static dispatch_source_t roller;
static CGEventSourceRef source;
static tb_ball ball;
static tb_found seen;                     // buttons found during this touch
static unsigned gesture;                  // counts touches
static double last_seek;
static unsigned seen_turns;                // edges already dealt with
static tb_rect shown;                     // the button that glows now; empty when none does
static uint32_t clicks;                   // left clicks macOS has counted
static bool learning;
static unsigned seen_warps;
static pid_t front_app;
static window_map map = {.active = -1};    // where the windows are
static bool caged;                        // this roll
static unsigned seen_strikes;
static double soft_bounce;                // as set, without a cage
static motion moves;                      // the laptop's own
static bool sensing;                      // the motion sensor is wanted
static double sensed, sense_t;            // last reading, and when it was switched on
static double last_touch;
static bool held;                         // caught by a button: gravity leaves it there
static bool banding, trailing;            // rubber band pulled back; trail being drawn
static tb_vec anchor;
static double keys_t;                     // when its keys were last down
static int told_step = -1;
static tb_rect screens[16];
static uint32_t screen_count;
static double last_ping, last_preview;
static settings set;
static line_reader commands_in;
static char health = 'i';
static int bad_frames;

static tb_vec cursor(void) {
    CGEventRef e = CGEventCreate(NULL);
    if (!e) return (tb_vec){NAN, NAN};
    CGPoint p = CGEventGetLocation(e);
    CFRelease(e);
    return (tb_vec){p.x, p.y};
}

static bool button_down(void) {
    for (int b = 0; b < 3; b++)
        if (CGEventSourceButtonState(kCGEventSourceStateCombinedSessionState, (CGMouseButton)b)) return true;
    return false;
}

static bool allowed(double t) { return health == 'i' && set.v[SET_ACTIVE] > 0 && t - last_ping < PING_FRESH; }

static void load_screens(void) {
    CGDirectDisplayID ids[16];
    screen_count = 0;
    uint32_t n = 0;
    if (CGGetActiveDisplayList(16, ids, &n) != kCGErrorSuccess) return;
    for (uint32_t i = 0; i < n; i++) {
        CGRect r = CGDisplayBounds(ids[i]);
        screens[i] = (tb_rect){CGRectGetMinX(r), CGRectGetMinY(r), CGRectGetMaxX(r), CGRectGetMaxY(r)};
    }
    screen_count = n;
}

static void roller_run(bool on) {
    dispatch_source_set_timer(roller, on ? DISPATCH_TIME_NOW : DISPATCH_TIME_FOREVER,
                              on ? 8 * NSEC_PER_MSEC : DISPATCH_TIME_FOREVER, NSEC_PER_MSEC);
}

static void play(bool heavy) {
    if (!(set.v[SET_ACTIVE] > 0)) return;
    effects_play((int)set.v[SET_HAPTICS], set.v[SET_VOLUME], set.v[SET_PITCH], heavy);
}

static void turned(double t, tb_vec at) {
    if (tb_tick(&ball, t, at, set.v[SET_SPACING])) play(false);
}

// A note for the menu bar process, which does all the drawing. Dropped if it does not keep up.
static bool say(const char *format, ...) __attribute__((format(printf, 1, 2)));
static bool say(const char *format, ...) {
    char line[48];
    va_list args;
    va_start(args, format);
    int n = vsnprintf(line, sizeof line, format, args);
    va_end(args);
    return n > 0 && n < (int)sizeof line && write(1, line, (size_t)n) == n;
}

// Tells the menu bar process which button to light up. It draws; this process never does.
static void show_goal(void) {
    tb_rect want = {0};
    if (ball.rolling && ball.aimed && set.v[SET_GLOW] > 0) want = ball.goal;
    if (!memcmp(&want, &shown, sizeof want)) return;
    if (want.x1 > want.x0 ? say("[g %ld %ld %ld %ld]", lround(want.x0), lround(want.y0), lround(want.x1), lround(want.y1))
                          : say("[g]")) shown = want;
}

static void aim(void) {
    tb_button fresh[TB_FOUND_MAX];
    int all = tb_found_fresh(&seen, guard_now(), fresh), n = 0;
    for (int i = 0; i < all; i++) {                          // only what the ball can get to
        double x = (fresh[i].r.x0 + fresh[i].r.x1) / 2, y = (fresh[i].r.y0 + fresh[i].r.y1) / 2;
        for (uint32_t k = 0; k < screen_count; k++)
            if (x >= screens[k].x0 && x < screens[k].x1 && y >= screens[k].y0 && y < screens[k].y1) { fresh[n++] = fresh[i]; break; }
    }
    if (!tb_small(&ball, set.v[SET_NEXT]) || (!tb_next(&ball, fresh, n) && !ball.stepped))
        tb_aim(&ball, fresh, n, set.v[SET_MAGNET]);
    show_goal();
}

static void seek(const tb_vec *spots, int count, bool final) {
    unsigned asked = gesture;
    buttons_find(spots, count, final, queue, ^(const tb_button *found, int n) {
        if (asked != gesture) return;                       // for an earlier touch
        tb_found_add(&seen, guard_now(), found, n);
        if (ball.rolling) aim();
    });
}

// While the finger moves: looks where the ball would stop if it lifted now, so the buttons
// are usually known before the roll starts. Slow pointing foresees no roll and asks nothing.
static void seek_early(double t, tb_vec at) {
    tb_ball lifted;
    if (t - last_seek < EARLY_GAP || !allowed(t) || !tb_foresee(&ball, t, at, &lifted)) return;
    double reach = tb_reach(&lifted, set.v[SET_MAGNET]);
    bool small = tb_small(&lifted, set.v[SET_NEXT]);
    if (!small && reach < EARLY_REACH) return;
    last_seek = t;
    tb_vec spots[TB_SPOTS_MAX];
    seek(spots, small ? tb_spots_ahead(at, lifted.flung, spots) : tb_spots_around(lifted.end, reach + EARLY_MARGIN, spots), false);
}

// At lift-off, and after hitting an edge: aims at what is known already, then checks the exact
// spot once more.
static void seek_final(void) {
    double reach = tb_reach(&ball, set.v[SET_MAGNET]);
    bool small = tb_small(&ball, set.v[SET_NEXT]);
    if (!small && reach < 4) return;
    aim();
    tb_vec spots[TB_SPOTS_MAX];
    seek(spots, small ? tb_spots_ahead(ball.start, ball.flung, spots) : tb_spots_around(ball.end, reach, spots), true);
}

static void set_pull(double t);
static void knock(int which, tb_vec dir, double speed);
static void save_pose(void);

static bool falls(void) { return hypot(ball.pull.x, ball.pull.y) >= TB_HOLD; }

static void show_trail(void) {
    bool want = ball.rolling && set.v[SET_TRAIL] > 0;
    if (want != trailing && say(want ? "[t 1]" : "[t 0]")) trailing = want;
}

static void roll_step(void) {
    double t = guard_now();
    set_pull(t);
    tb_vec from = ball.last_post, to;
    if (tb_step(&ball, t, cursor(), button_down(), allowed(t), screens, (int)screen_count, &to)) {
        CGEventRef e = CGEventCreateMouseEvent(source, kCGEventMouseMoved, CGPointMake(to.x, to.y), kCGMouseButtonLeft);
        if (e) {
            CGEventSetIntegerValueField(e, kCGMouseEventDeltaX, (int64_t)lround(to.x - from.x));
            CGEventSetIntegerValueField(e, kCGMouseEventDeltaY, (int64_t)lround(to.y - from.y));
            CGEventPost(kCGHIDEventTap, e);
            CFRelease(e);
        }
        turned(t, to);
    }
    if (ball.warps != seen_warps) {
        seen_warps = ball.warps;
        say("[w %ld %ld %ld %ld]", lround(ball.warp_from.x), lround(ball.warp_from.y), lround(ball.pos.x), lround(ball.pos.y));
        effects_play((int)set.v[SET_HAPTICS], set.v[SET_VOLUME], 1, true);
        if (ball.rolling && !falls()) seek_final();
    }
    if (ball.turns != seen_turns) {
        seen_turns = ball.turns;
        if (set.v[SET_IMPACT] > 0) {
            say("[h %ld %ld %ld %ld %ld]", lround(ball.hit_at.x), lround(ball.hit_at.y), lround(ball.hit_dir.x), lround(ball.hit_dir.y), lround(ball.hit_speed));
            effects_play((int)set.v[SET_HAPTICS], set.v[SET_VOLUME] * fmin(1, 0.4 + ball.hit_speed / 2500), 0, true);      // a thud
        } else if (ball.bounce > 0) play(true);
        if (caged && set.v[SET_WRECK] > 0 && ball.hit_speed >= TB_HARD) knock(map.active, (tb_vec){-ball.hit_dir.x, -ball.hit_dir.y}, ball.hit_speed);
        if (ball.rolling && !falls()) seek_final();
    }
    if (ball.strikes != seen_strikes) {
        seen_strikes = ball.strikes;
        if (set.v[SET_IMPACT] > 0) say("[h %ld %ld %ld %ld %ld]", lround(ball.pos.x), lround(ball.pos.y), lround(-ball.struck_dir.x), lround(-ball.struck_dir.y), lround(ball.struck_speed));
        knock(ball.struck, ball.struck_dir, ball.struck_speed);
    }
    if (!ball.rolling) {
        roller_run(false);
        if (ball.caught) effects_play((int)set.v[SET_CATCH], set.v[SET_CATCH] > 0 ? set.v[SET_VOLUME] : 0, fmin(set.v[SET_PITCH] + 0.25, 1), true);
        held |= ball.caught;
        ball.caught = false;
    }
    show_goal();
    show_trail();
}

// ── starting a roll without a flick ──

static double since(CGEventType type) { return CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateCombinedSessionState, type); }

// The ball has just been set going: where may it roll, and what is it heading for?
static void begin_roll(void) {
    roller_run(true);
    if (!falls()) seek_final();
}

static bool wants_map(void) { return set.v[SET_ACTIVE] > 0 && (set.v[SET_CAGE] > 0 || set.v[SET_SURFACES] > 0 || set.v[SET_WRECK] > 0); }

static void look_at_windows(void) {
    if (wants_map() && front_app > 0) windows_find(front_app, set.v[SET_SURFACES] > 0, queue, ^(const window_map *m) { map = *m; });
}

// Wrecking ball: slides a window the way it was hit, further for a harder hit.
static void knock(int which, tb_vec dir, double speed) {
    if (which < 0 || which >= map.ground.n || button_down()) return;
    double far = fmin(60, 12 + (speed - TB_HARD) / 50);
    windows_knock(map.owner[which], map.ground.window[which], (tb_vec){dir.x * far, dir.y * far}, queue, ^{
        say("[u 1]");
        look_at_windows();
    });
    effects_play((int)set.v[SET_HAPTICS], set.v[SET_VOLUME], 0, true);
}

// The places the ball may roll: the screens, or only the active window when it starts inside it.
static void set_bounds(tb_vec at) {
    load_screens();
    ball.bounce = soft_bounce;
    caged = false;
    if (!(set.v[SET_CAGE] > 0) || map.active < 0) return;
    tb_rect cut[16];
    int n = tb_cage(screens, (int)screen_count, map.ground.window[map.active], at, cut);
    if (!n) return;
    caged = true;
    memcpy(screens, cut, sizeof *cut * (size_t)n);
    screen_count = (uint32_t)n;
    ball.bounce = fmax(soft_bounce, 0.7);
}

// Which way is down now. Without a motion sensor that is the bottom of the screen.
static void set_pull(double t) {
    int kind = set.v[SET_ACTIVE] > 0 ? (int)set.v[SET_GRAVITY] : GRAVITY_OFF;
    double strength = set.v[SET_PULL];
    ball.pull = (tb_vec){0, 0};
    if (kind == GRAVITY_TILT && t - sensed < 1) {
        if (moves.step != MOTION_READY) return;
        tb_vec tip = motion_tilt(&moves);
        double k = 2000 + 12000 * strength;
        ball.pull = (tb_vec){tip.x * k, tip.y * k};
    } else if (kind == GRAVITY_DOWN || (kind == GRAVITY_TILT && t - sense_t > 2)) ball.pull = (tb_vec){0, 200 + 2300 * strength};
}

static void gravity(double t) {
    set_pull(t);
    if (!falls() || ball.rolling || ball.touching || held || !allowed(t) || button_down()) return;
    if (t - last_touch < GRAVITY_WAIT || t - last_touch > GRAVITY_ENDS || since(kCGEventLeftMouseDown) < GRAVITY_WAIT) return;
    tb_vec at = cursor();
    set_bounds(at);
    if (tb_drift(&ball, t, at, screens, (int)screen_count)) roller_run(true);
}

static void felt(double t, double x, double y, double z) {
    double r[3] = {x, y, z};
    sensed = t;
    if (!sensing) return;
    motion_sample(&moves, t, r, (motion_wants){set.v[SET_NUDGE], set.v[SET_SLAP], set.v[SET_SHAKE] > 0 ? 0.5 : 0});
    if (!moves.levelled && t - sense_t > 1) motion_level(&moves);      // first time ever: it lies as it lies
    if (moves.step != (motion_step)told_step) {
        if (told_step > MOTION_READY && moves.step == MOTION_READY) save_pose();
        if (say("[m %d]", moves.step)) told_step = moves.step;
    }
    bool typing = since(kCGEventKeyDown) < 0.2, lifted = t - last_touch < 0.15;     // these shake it too
    if (motion_slap(&moves) && ball.rolling && !typing && !lifted) {
        tb_stop(&ball);
        held = true;                                                   // gravity waits for the next touch
        tb_vec at = ball.last_post;
        say("[s %ld %ld]", lround(at.x), lround(at.y));
        show_goal();
        show_trail();
    }
    if (motion_shake(&moves) && !ball.touching && allowed(t) && !button_down()) {
        tb_stop(&ball);
        say("[x]");
        effects_play((int)set.v[SET_HAPTICS], set.v[SET_VOLUME], 1, true);
        show_goal();
        show_trail();
    }
    tb_vec v;
    if (!motion_nudge(&moves, &v) || !(set.v[SET_NUDGE] > 0) || ball.touching || !allowed(t) || button_down()) return;
    if (t - last_touch < 0.4 || since(kCGEventKeyDown) < 0.5) return;  // typing and touching shake it too
    tb_vec at = cursor();
    set_bounds(at);
    set_pull(t);
    if (tb_throw(&ball, t, at, (tb_vec){v.x * ball.gain, v.y * ball.gain})) {
        held = false;
        last_touch = t;
        begin_roll();
    }
}

static void sense(bool on) {
    if (on == sensing) return;
    sensing = on;
    if (on) {
        sense_t = guard_now();
        moves.started = false;
        told_step = -1;
    }
    imu_run(on);
}

// Rubber band: with Control and Option held, pull the pointer back and lift the finger.
// Returns true while it is in use, so that no ordinary flick starts.
static bool band(double t, int contacts, tb_vec at) {
    if (!(set.v[SET_BAND] > 0) && !banding) return false;
    CGEventFlags all = CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState), want = kCGEventFlagMaskControl | kCGEventFlagMaskAlternate;
    bool keys = (all & (want | kCGEventFlagMaskCommand | kCGEventFlagMaskShift)) == want;
    if (keys) keys_t = t;
    if (!banding) {
        if (!keys || contacts != 1 || button_down() || !allowed(t)) return false;
        banding = true;
        anchor = at;
        say("[b %ld %ld]", lround(at.x), lround(at.y));
        return true;
    }
    if (contacts == 1 && !button_down() && t - keys_t < 0.4) return true;
    banding = false;
    say("[b]");
    if (contacts) return true;                                         // called off
    tb_touch(&ball, t, 0, at, false, false);                           // the finger is gone, but this is no flick
    if (button_down() || t - keys_t > 0.4) return true;
    tb_vec v = {(anchor.x - at.x) * BAND_PULL, (anchor.y - at.y) * BAND_PULL};
    if (hypot(v.x, v.y) < BAND_LEAST * BAND_PULL || !allowed(t)) return true;
    set_bounds(at);
    set_pull(t);
    if (tb_throw(&ball, t, at, v)) begin_roll();
    return true;
}

// Learned targets: macOS keeps a count of clicks, so noticing one needs no event tap. Where the
// pointer is at that moment says which button it was.
static void notice_clicks(tb_vec at) {
    uint32_t now = CGEventSourceCounterForEventType(kCGEventSourceStateCombinedSessionState, kCGEventLeftMouseDown);
    bool clicked = now != clicks;
    clicks = now;
    if (clicked && learning && allowed(guard_now()) && isfinite(at.x) && isfinite(at.y)) buttons_clicked(at);
}

static void on_frame(double t, int contacts, bool sane) {
    if (!sane) {
        if (++bad_frames >= 20) health = 'x';   // macOS changed the format: never roll
        tb_stop(&ball);
        return;
    }
    if (contacts) bad_frames = 0;
    bool was_rolling = ball.rolling;
    if (contacts && !ball.touching) { gesture++; seen.n = 0; look_at_windows(); }
    if (contacts || ball.touching) { last_touch = t; held = false; }
    tb_vec at = cursor();
    bool pulling = band(t, contacts, at);
    if (contacts && pulling) tb_touch(&ball, t, contacts, at, false, false);
    else if (!pulling && tb_touch(&ball, t, contacts, at, button_down(), allowed(t))) {
        set_bounds(at);
        set_pull(t);
        begin_roll();
    } else if (contacts) seek_early(t, at);
    if (contacts && was_rolling) { play(true); show_goal(); show_trail(); }   // catching the spinning ball
    notice_clicks(at);
    if (contacts) turned(t, at);
}

static int touch_frame(mt_device d, mt_touch *touch, int n, double ts, int frame) {
    (void)d; (void)ts; (void)frame;
    int contacts = 0;
    bool sane = n >= 0 && n <= 32 && (n == 0 || touch);
    for (int i = 0; sane && i < n; i++) {
        mt_touch c = touch[i];
        if (c.state < 0 || c.state > 8 || !(c.x > -0.5f && c.x < 1.5f && c.y > -0.5f && c.y < 1.5f)) sane = false;
        else if (c.state >= 3 && c.state <= 5) contacts++;
    }
    double t = guard_now();
    dispatch_async(queue, ^{ on_frame(t, contacts, sane); });
    return 0;
}

static bool open_trackpad(void) {
    void *lib = dlopen("/System/Library/PrivateFrameworks/MultitouchSupport.framework/MultitouchSupport", RTLD_NOW);
    if (!lib) return false;
    CFArrayRef (*list)(void) = (CFArrayRef (*)(void))dlsym(lib, "MTDeviceCreateList");
    bool (*builtin)(mt_device) = (bool (*)(mt_device))dlsym(lib, "MTDeviceIsBuiltIn");
    void (*listen)(mt_device, mt_callback) = (void (*)(mt_device, mt_callback))dlsym(lib, "MTRegisterContactFrameCallback");
    int (*start)(mt_device, int) = (int (*)(mt_device, int))dlsym(lib, "MTDeviceStart");
    if (!list || !builtin || !listen || !start) return false;
    CFArrayRef devices = list();              // kept for the life of the process
    for (CFIndex i = 0; devices && i < CFArrayGetCount(devices); i++) {
        mt_device d = (mt_device)CFArrayGetValueAtIndex(devices, i);
        if (!builtin(d)) continue;
        listen(d, touch_frame);
        start(d, 0);
        effects_open(lib, d);
        return true;
    }
    return false;
}

// How the laptop lies when level and which way the sensor sits in it. Kept between runs.
static void save_pose(void) {
    if (!moves.levelled) return;
    const double *p = moves.pose.level;                     // level, right and down lie one after the other
    NSMutableArray *a = [NSMutableArray array];
    for (int i = 0; i < 9; i++) [a addObject:@(p[i])];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        CFPreferencesSetAppValue(CFSTR("pose"), (__bridge CFArrayRef)a, kCFPreferencesCurrentApplication);
        CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication);
    });
}

static void load_pose(void) {
    NSArray *a = CFBridgingRelease(CFPreferencesCopyAppValue(CFSTR("pose"), kCFPreferencesCurrentApplication));
    if (![a isKindOfClass:NSArray.class] || a.count != 9) return;
    double p[9];
    for (NSUInteger i = 0; i < 9; i++) {
        if (![a[i] isKindOfClass:NSNumber.class] || !isfinite(p[i] = [a[i] doubleValue])) return;
    }
    memcpy(&moves.pose, p, sizeof p);
    moves.levelled = true;
}
_Static_assert(sizeof(motion_pose) == 9 * sizeof(double), "pose is nine numbers");

static void command(const char *line) {
    if (!strcmp(line, ".")) last_ping = guard_now();
    else if (!strcmp(line, "P")) {                          // let a settings change be heard
        double t = guard_now();
        if (t - last_preview > 0.12) { last_preview = t; play(false); }
    } else if (!strcmp(line, "F")) buttons_forget();
    else if (!strcmp(line, "L")) { motion_level(&moves); save_pose(); }
    else if (!strcmp(line, "U")) motion_setup(&moves);
    else if (line[0] == 'W' && line[1] == ' ') { front_app = (pid_t)strtol(line + 2, NULL, 10); map.active = -1; look_at_windows(); }
    else if (!strcmp(line, "B")) windows_restore();
    else if (settings_decode(line, &set)) {
        tb_tune(&ball, set.v[SET_SPEED], set.v[SET_ROLL], set.v[SET_SENSITIVITY]);
        tb_shape(&ball, (int)set.v[SET_BALL], set.v[SET_BOUNCE]);
        soft_bounce = ball.bounce;
        ball.spiral = (int)set.v[SET_SPIRAL];
        ball.hole = (int)set.v[SET_HOLE];
        sense(set.v[SET_ACTIVE] > 0 && (set.v[SET_NUDGE] > 0 || set.v[SET_SLAP] > 0 || set.v[SET_SHAKE] > 0 || set.v[SET_GRAVITY] == GRAVITY_TILT));
        ball.surfaces = set.v[SET_SURFACES] > 0;
        ball.wrecks = set.v[SET_WRECK] > 0;
        ball.ground = &map.ground;
        learning = set.v[SET_LEARN] > 0;
        buttons_learn(learning);
    }
}

static void read_commands(void) {
    char buf[512];
    ssize_t n = read(0, buf, sizeof buf);
    if (n == 0) _exit(0);                                   // the guard is gone
    for (ssize_t i = 0; i < n; i++) if (line_feed(&commands_in, buf[i])) command(commands_in.text);
}

int mover_main(void) {
    struct stat st;
    if (fstat(0, &st) || !S_ISFIFO(st.st_mode)) return 1;    // only the guard may start this
    guard_follow_parent();
    signal(SIGPIPE, SIG_IGN);
    id busy = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                                                          reason:@"Following the trackpad"];
    tb_init(&ball);
    clicks = CGEventSourceCounterForEventType(kCGEventSourceStateCombinedSessionState, kCGEventLeftMouseDown);
    set = settings_defaults();
    effects_init();
    buttons_init();
    windows_init();
    motion_init(&moves);
    load_pose();
    queue = dispatch_queue_create("trackball.mover",
        dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));

    imu_init(queue, ^(double t, double x, double y, double z) { felt(t, x, y, z); });

    // By default macOS ignores the real mouse for 0.25 s after a synthetic move. Never do that.
    source = CGEventSourceCreate(kCGEventSourceStateCombinedSessionState);
    if (!source) return 1;
    CGEventSourceSetLocalEventsSuppressionInterval(source, 0);
    CGEventFilterMask all = kCGEventFilterMaskPermitLocalMouseEvents | kCGEventFilterMaskPermitLocalKeyboardEvents |
                            kCGEventFilterMaskPermitSystemDefinedEvents;
    CGEventSourceSetLocalEventsFilterDuringSuppressionState(source, all, kCGEventSuppressionStateSuppressionInterval);
    CGEventSourceSetLocalEventsFilterDuringSuppressionState(source, all, kCGEventSuppressionStateRemoteMouseDrag);

    roller = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, DISPATCH_TIMER_STRICT, queue);
    dispatch_source_set_event_handler(roller, ^{ roll_step(); });
    roller_run(false);
    dispatch_resume(roller);

    dispatch_source_t commands = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, 0, 0, queue);
    dispatch_source_set_event_handler(commands, ^{ read_commands(); });
    dispatch_resume(commands);

    dispatch_source_t heart = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, queue);
    dispatch_source_set_timer(heart, DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC, 20 * NSEC_PER_MSEC);
    dispatch_source_set_event_handler(heart, ^{
        double t = guard_now();
        gravity(t);
        if (sensing && told_step != -2 && t - sense_t > 2 && t - sensed > 2 && say("[m -1]")) told_step = -2;   // no answer
        if (ball.rolling || set.v[SET_GRAVITY] > 0 || set.v[SET_NUDGE] > 0) look_at_windows();
        char c = ball.rolling ? ball.drifts || falls() ? 'g' : 'r' : health;
        ssize_t r = write(1, &c, 1);
        (void)r;
        if (learning) notice_clicks(cursor());              // taps with no finger left on the trackpad
        effects_rest();
    });
    dispatch_resume(heart);

    if (!open_trackpad()) dispatch_async(queue, ^{ health = 'n'; });
    CFRunLoopRun();
    (void)busy; (void)commands; (void)heart;
    return 0;
}
