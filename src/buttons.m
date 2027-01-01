#import <Cocoa/Cocoa.h>
#import <stdatomic.h>
#import "buttons.h"
#import "guard.h"
#import "learn.h"

#define TIME_LIMIT 0.15      // seconds for a whole search
#define ONE_ANSWER 0.05f     // seconds any single app may take
#define SAVED      CFSTR("learned")

static dispatch_queue_t queue;
static atomic_int waiting;           // searches asked for and not finished
static atomic_uint newest;           // counts final searches; older ones give up
static AXUIElementRef everything;
static bool learning;                // this and below: on the queue only
static learned habits;

void buttons_init(void) {
    queue = dispatch_queue_create("trackball.buttons",
        dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
    everything = AXUIElementCreateSystemWide();
    AXUIElementSetMessagingTimeout(everything, ONE_ANSWER);     // on this element: applies to every request
}

static bool clickable(NSString *role) {
    static NSSet *roles;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        roles = [NSSet setWithArray:@[@"AXButton", @"AXLink", @"AXCheckBox", @"AXRadioButton", @"AXPopUpButton",
                                      @"AXMenuButton", @"AXMenuItem", @"AXMenuBarItem", @"AXDockItem",
                                      @"AXDisclosureTriangle"]];
    });
    return [roles containsObject:role];
}

static NSArray *ask(AXUIElementRef element, NSArray *names) {
    CFArrayRef copied = NULL;
    if (AXUIElementCopyMultipleAttributeValues(element, (__bridge CFArrayRef)names, 0, &copied) != kAXErrorSuccess) return nil;
    NSArray *v = CFBridgingRelease(copied);
    return v.count == names.count ? v : nil;
}

static bool frame_of(id position, id size, CGRect *out) {
    CFTypeRef p = (__bridge CFTypeRef)position, s = (__bridge CFTypeRef)size;
    return CFGetTypeID(p) == AXValueGetTypeID() && AXValueGetValue(p, kAXValueTypeCGPoint, &out->origin) &&
           CFGetTypeID(s) == AXValueGetTypeID() && AXValueGetValue(s, kAXValueTypeCGSize, &out->size);
}

static bool is_element(id x) { return CFGetTypeID((__bridge CFTypeRef)x) == AXUIElementGetTypeID(); }

// A number that stays the same for a button between visits. The identifiers are names the
// app's developer gave it, not what it says on screen. Without one, its place in the window
// counts, measured from the nearest corner so that resizing the window changes little.
static uint64_t key_of(AXUIElementRef element, NSString *role, NSArray *extra, CGRect r) {
    pid_t pid = 0;
    AXUIElementGetPid(element, &pid);
    NSString *app = [NSRunningApplication runningApplicationWithProcessIdentifier:pid].bundleIdentifier ?: @"?";
    NSMutableString *name = [NSMutableString stringWithFormat:@"%@|%@", app, role];
    bool named = false;
    for (int i = 0; i < 3; i++) {
        id x = extra[(NSUInteger)i];
        if ([x isKindOfClass:NSString.class] && [x length]) { [name appendFormat:@"|%d%@", i, x]; named = true; }
    }
    if (!named) {
        CGRect w = CGRectZero;
        NSArray *v = is_element(extra[3]) ? ask((__bridge AXUIElementRef)extra[3], @[@"AXPosition", @"AXSize"]) : nil;
        if (v) frame_of(v[0], v[1], &w);
        double left = CGRectGetMidX(r) - CGRectGetMinX(w), right = CGRectGetMaxX(w) - CGRectGetMidX(r);
        double top = CGRectGetMidY(r) - CGRectGetMinY(w), bottom = CGRectGetMaxY(w) - CGRectGetMidY(r);
        [name appendFormat:@"|%c%ld|%c%ld|%ld", left <= right ? 'l' : 'r', lround(fmin(left, right) / 6),
                                                top <= bottom ? 't' : 'b', lround(fmin(top, bottom) / 6), lround(r.size.width / 6)];
    }
    return learn_hash(name.UTF8String);
}

// Looks at an element and, because text or an icon often sits inside its button, two levels up.
static bool button_at(AXUIElementRef hit, double until, tb_button *out, uint64_t *key) {
    NSArray *names = @[@"AXRole", @"AXEnabled", @"AXPosition", @"AXSize", @"AXParent"];
    if (key) names = [names arrayByAddingObjectsFromArray:@[@"AXIdentifier", @"AXDOMIdentifier", @"AXSubrole", @"AXWindow"]];
    id element = (__bridge id)hit;
    for (int level = 0; level < 3 && element && guard_now() < until; level++) {
        NSArray *v = ask((__bridge AXUIElementRef)element, names);
        if (!v) return false;
        if ([v[0] isKindOfClass:NSString.class] && clickable(v[0])) {
            if ([v[1] isKindOfClass:NSNumber.class] && ![v[1] boolValue]) return false;
            CGRect r;
            if (!frame_of(v[2], v[3], &r)) return false;
            if (!(r.size.width >= 6 && r.size.height >= 6 && r.size.width <= 600 && r.size.height <= 200)) return false;   // not a button-sized thing
            *out = (tb_button){{r.origin.x, r.origin.y, r.origin.x + r.size.width, r.origin.y + r.size.height}, 0};
            if (key) *key = key_of((__bridge AXUIElementRef)element, v[0], [v subarrayWithRange:NSMakeRange(5, 4)], r);
            return true;
        }
        element = is_element(v[4]) ? v[4] : nil;
    }
    return false;
}

// What is at a point on screen. The glow of the menu bar process may lie on top of the button
// it belongs to; then this asks the app right below it.
static id element_at(double x, double y, NSArray **windows) {
    AXUIElementRef hit = NULL;
    if (AXUIElementCopyElementAtPosition(everything, (float)x, (float)y, &hit) != kAXErrorSuccess || !hit) return nil;
    id element = CFBridgingRelease(hit);
    pid_t owner = 0, ours = getppid();
    AXUIElementGetPid((__bridge AXUIElementRef)element, &owner);
    if (owner != ours) return element;
    if (!*windows) *windows = CFBridgingRelease(CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID));
    bool glow = false;
    for (NSDictionary *w in *windows) {                      // front to back
        CGRect r;
        if (!CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(id)kCGWindowBounds], &r) ||
            !CGRectContainsPoint(r, CGPointMake(x, y)) || [w[(id)kCGWindowAlpha] doubleValue] <= 0) continue;
        pid_t pid = [w[(id)kCGWindowOwnerPID] intValue];
        if (pid == ours && [w[(id)kCGWindowLayer] intValue] > NSPopUpMenuWindowLevel) { glow = true; continue; }
        if (!glow) return element;                          // the settings window itself
        AXUIElementRef app = AXUIElementCreateApplication(pid);
        AXUIElementSetMessagingTimeout(app, ONE_ANSWER);
        hit = NULL;
        AXError e = AXUIElementCopyElementAtPosition(app, (float)x, (float)y, &hit);
        CFRelease(app);
        return e == kAXErrorSuccess && hit ? CFBridgingRelease(hit) : nil;
    }
    return nil;
}

static int search(const tb_vec *spots, int count, unsigned mine, tb_button *found) {
    double until = guard_now() + TIME_LIMIT;
    int n = 0;
    bool favour = learning && habits.n;
    NSArray *windows = nil;                           // looked up once at most
    NSMutableSet *seen = [NSMutableSet set];          // most spots land on the same few elements
    for (int k = 0; k < count; k++) {
        if (n == BUTTONS_MAX || guard_now() >= until || atomic_load(&newest) != mine) break;
        double x = spots[k].x, y = spots[k].y;
        bool covered = false;
        for (int i = 0; i < n; i++) covered |= x >= found[i].r.x0 && x < found[i].r.x1 && y >= found[i].r.y0 && y < found[i].r.y1;
        if (covered) continue;
        id element = element_at(x, y, &windows);
        if (!element || [seen containsObject:element]) continue;
        [seen addObject:element];
        uint64_t key;
        if (!button_at((__bridge AXUIElementRef)element, until, &found[n], favour ? &key : NULL)) continue;
        if (favour) found[n].fav = learn_favour(&habits, key);
        n++;
    }
    return n;
}

void buttons_find(const tb_vec *spots, int count, bool final, dispatch_queue_t reply, void (^done)(const tb_button *, int)) {
    if (count <= 0 || (!final && atomic_load(&waiting))) return;      // still waiting for some app: skip this one
    unsigned mine = final ? atomic_fetch_add(&newest, 1) + 1 : atomic_load(&newest);
    atomic_fetch_add(&waiting, 1);
    NSData *places = [NSData dataWithBytes:spots length:(NSUInteger)count * sizeof *spots];
    dispatch_async(queue, ^{
        @autoreleasepool {
            tb_button found[BUTTONS_MAX];
            int n = search(places.bytes, count, mine, found);
            NSData *copy = [NSData dataWithBytes:found length:(NSUInteger)n * sizeof *found];
            atomic_fetch_sub(&waiting, 1);
            if (n) dispatch_async(reply, ^{ done(copy.bytes, (int)(copy.length / sizeof(tb_button))); });
        }
    });
}

// ── learned targets ──

static void save(void) {
    NSMutableDictionary *d = [NSMutableDictionary dictionary];
    for (int i = 0; i < habits.n; i++)
        d[[NSString stringWithFormat:@"%016llx", (unsigned long long)habits.key[i]]] = @(habits.score[i]);
    CFPreferencesSetAppValue(SAVED, habits.n ? (__bridge CFDictionaryRef)d : NULL, kCFPreferencesCurrentApplication);
    CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication);      // this process can be killed at any time
}

static void load(void) {
    habits.n = 0;
    id saved = CFBridgingRelease(CFPreferencesCopyAppValue(SAVED, kCFPreferencesCurrentApplication));
    if (![saved isKindOfClass:NSDictionary.class]) return;
    [saved enumerateKeysAndObjectsUsingBlock:^(id k, id v, BOOL *stop) {
        (void)stop;
        if ([k isKindOfClass:NSString.class] && [v isKindOfClass:NSNumber.class])
            learn_set(&habits, strtoull([k UTF8String], NULL, 16), [v doubleValue]);
    }];
}

void buttons_learn(bool on) {
    dispatch_async(queue, ^{
        if (on && !learning) load();
        learning = on;
    });
}

void buttons_clicked(tb_vec at) {
    dispatch_async(queue, ^{
        @autoreleasepool {
            NSArray *windows = nil;
            id element = learning ? element_at(at.x, at.y, &windows) : nil;
            if (!element) return;
            tb_button b; uint64_t key;
            if (!button_at((__bridge AXUIElementRef)element, guard_now() + TIME_LIMIT, &b, &key)) return;
            learn_click(&habits, key);
            save();
        }
    });
}

void buttons_forget(void) { dispatch_async(queue, ^{ habits.n = 0; save(); }); }
