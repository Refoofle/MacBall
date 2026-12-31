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
#import "mover.h"
#import "settings.h"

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

typedef void *mt_device;
typedef int (*mt_callback)(mt_device, mt_touch *, int, double, int);

static dispatch_queue_t queue;            // everything below runs only here
static dispatch_source_t roller;
static CGEventSourceRef source;
static tb_ball ball;
static tb_found seen;                     // buttons found during this touch
static unsigned gesture;                  // counts touches
static double last_seek;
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

static bool allowed(double t) { return health == 'i' && t - last_ping < PING_FRESH; }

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
    effects_play((int)set.v[SET_HAPTICS], set.v[SET_VOLUME], set.v[SET_PITCH], heavy);
}

static void turned(double t, tb_vec at) {
    if (tb_tick(&ball, t, at, set.v[SET_SPACING])) play(false);
}

static void aim(void) {
    tb_rect fresh[TB_FOUND_MAX];
    tb_aim(&ball, fresh, tb_found_fresh(&seen, guard_now(), fresh), set.v[SET_MAGNET]);
}

static void seek(tb_vec near, double reach, bool final) {
    unsigned asked = gesture;
    buttons_find(near, reach, final, queue, ^(const tb_rect *found, int n) {
        if (asked != gesture) return;                       // for an earlier touch
        tb_found_add(&seen, guard_now(), found, n);
        if (ball.rolling) aim();
    });
}

// While the finger moves: looks where the ball would stop if it lifted now, so the buttons
// are usually known before the roll starts. Slow pointing foresees no roll and asks nothing.
static void seek_early(double t, tb_vec at) {
    tb_vec end; double reach;
    if (t - last_seek < EARLY_GAP || !tb_foresee(&ball, t, at, set.v[SET_MAGNET], &end, &reach) || reach < EARLY_REACH) return;
    last_seek = t;
    seek(end, reach + EARLY_MARGIN, false);
}

// At lift-off: aims at what is known already, then checks the exact spot once more.
static void seek_final(void) {
    double reach = tb_reach(&ball, set.v[SET_MAGNET]);
    if (reach < 4) return;
    aim();
    seek(ball.end, reach, true);
}

static void roll_step(void) {
    double t = guard_now();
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
    if (!ball.rolling) roller_run(false);
}

static void on_frame(double t, int contacts, bool sane) {
    if (!sane) {
        if (++bad_frames >= 20) health = 'x';   // macOS changed the format: never roll
        tb_stop(&ball);
        return;
    }
    if (contacts) bad_frames = 0;
    bool was_rolling = ball.rolling;
    if (contacts && !ball.touching) { gesture++; seen.n = 0; }
    tb_vec at = cursor();
    if (tb_touch(&ball, t, contacts, at, button_down(), allowed(t))) {
        load_screens();
        roller_run(true);
        seek_final();
    } else if (contacts) seek_early(t, at);
    if (contacts && was_rolling) play(true);        // catching the spinning ball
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

static void command(const char *line) {
    if (!strcmp(line, ".")) last_ping = guard_now();
    else if (!strcmp(line, "P")) {                          // let a settings change be heard
        double t = guard_now();
        if (t - last_preview > 0.12) { last_preview = t; play(false); }
    } else if (settings_decode(line, &set))
        tb_tune(&ball, set.v[SET_SPEED], set.v[SET_ROLL], set.v[SET_SENSITIVITY]);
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
    set = settings_defaults();
    effects_init();
    buttons_init();
    queue = dispatch_queue_create("trackball.mover",
        dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INTERACTIVE, 0));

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
        char c = ball.rolling ? 'r' : health;
        ssize_t r = write(1, &c, 1);
        (void)r;
        effects_rest();
    });
    dispatch_resume(heart);

    if (!open_trackpad()) dispatch_async(queue, ^{ health = 'n'; });
    CFRunLoopRun();
    (void)busy; (void)commands; (void)heart;
    return 0;
}
