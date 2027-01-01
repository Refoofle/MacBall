#import <Cocoa/Cocoa.h>
#import <stdatomic.h>
#import "guard.h"
#import "windows.h"

#define ONE_ANSWER 0.1f     // seconds an app may take for one question
#define SLIDE      0.22     // seconds a knock takes
#define STEPS      9
#define KEPT       50       // windows whose old place is remembered

@interface Knocked : NSObject { @public id window; CGPoint home, left; }
@end
@implementation Knocked
@end

static dispatch_queue_t look_queue, move_queue;
static atomic_bool busy, moving;
static NSMutableArray<Knocked *> *knocked;      // on move_queue only

void windows_init(void) {
    dispatch_queue_attr_t fast = dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0);
    look_queue = dispatch_queue_create("trackball.windows", fast);
    move_queue = dispatch_queue_create("trackball.knocks", fast);
    knocked = [NSMutableArray array];
}

static id copy_value(id element, NSString *name) {
    CFTypeRef v = NULL;
    AXUIElementCopyAttributeValue((__bridge AXUIElementRef)element, (__bridge CFStringRef)name, &v);
    return CFBridgingRelease(v);
}

static bool frame_of(id element, CGRect *out) {
    id p = copy_value(element, @"AXPosition"), s = copy_value(element, @"AXSize");
    return p && s && CFGetTypeID((__bridge CFTypeRef)p) == AXValueGetTypeID() && CFGetTypeID((__bridge CFTypeRef)s) == AXValueGetTypeID() &&
           AXValueGetValue((__bridge AXValueRef)p, kAXValueTypeCGPoint, &out->origin) &&
           AXValueGetValue((__bridge AXValueRef)s, kAXValueTypeCGSize, &out->size);
}

static id app_element(pid_t pid) {
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    AXUIElementSetMessagingTimeout(app, ONE_ANSWER);
    return CFBridgingRelease(app);
}

static tb_rect to_rect(CGRect r) { return (tb_rect){CGRectGetMinX(r), CGRectGetMinY(r), CGRectGetMaxX(r), CGRectGetMaxY(r)}; }

// The strip with the icons. Empty when the Dock is hidden.
static tb_rect find_dock(void) {
    static pid_t pid;
    if (!pid || kill(pid, 0)) pid = [NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.apple.dock"].firstObject.processIdentifier;
    if (!pid) return (tb_rect){0};
    NSArray *parts = copy_value(app_element(pid), @"AXChildren");
    CGRect r;
    if (![parts isKindOfClass:NSArray.class] || !parts.count || !frame_of(parts[0], &r)) return (tb_rect){0};
    CGDirectDisplayID on;
    uint32_t n = 0;
    CGPoint middle = {CGRectGetMidX(r), CGRectGetMidY(r)};
    if (CGGetDisplaysWithPoint(middle, 1, &on, &n) != kCGErrorSuccess || !n || r.size.width < 20 || r.size.height < 20) return (tb_rect){0};
    return to_rect(r);
}

void windows_find(pid_t app, bool dock, dispatch_queue_t reply, void (^done)(const window_map *)) {
    if (atomic_exchange(&busy, true)) return;
    dispatch_async(look_queue, ^{
        @autoreleasepool {
            NSMutableData *data = [NSMutableData dataWithLength:sizeof(window_map)];
            window_map *map = data.mutableBytes;
            map->active = -1;
            NSArray *windows = CFBridgingRelease(CGWindowListCopyWindowInfo(
                kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
            for (NSDictionary *w in windows) {              // front to back
                CGRect r;
                int n = map->ground.n;
                if (n == TB_WINDOWS) break;
                if ([w[(id)kCGWindowLayer] intValue] != 0 || [w[(id)kCGWindowAlpha] doubleValue] <= 0 ||
                    !CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(id)kCGWindowBounds], &r) ||
                    r.size.width < 40 || r.size.height < 40) continue;
                map->ground.window[n] = to_rect(r);
                map->owner[n] = [w[(id)kCGWindowOwnerPID] intValue];
                if (map->active < 0 && map->owner[n] == app && r.size.width >= 100 && r.size.height >= 100) map->active = n;
                map->ground.n++;
            }
            if (dock) map->ground.dock = find_dock();
            atomic_store(&busy, false);
            dispatch_async(reply, ^{ done(data.bytes); });
        }
    });
}

// ── knocks ──

static bool near(double a, double b) { return fabs(a - b) <= 2; }

static bool put(id window, CGPoint p) {
    AXValueRef v = AXValueCreate(kAXValueTypeCGPoint, &p);
    AXError e = AXUIElementSetAttributeValue((__bridge AXUIElementRef)window, kAXPositionAttribute, v);
    CFRelease(v);
    return e == kAXErrorSuccess;
}

static id find_window(pid_t owner, tb_rect was, CGRect *frame) {
    NSArray *all = copy_value(app_element(owner), @"AXWindows");
    if (![all isKindOfClass:NSArray.class]) return nil;
    for (id w in all) {
        AXUIElementSetMessagingTimeout((__bridge AXUIElementRef)w, ONE_ANSWER);
        if (frame_of(w, frame) && near(frame->origin.x, was.x0) && near(frame->origin.y, was.y0) &&
            near(frame->size.width, was.x1 - was.x0) && near(frame->size.height, was.y1 - was.y0)) return w;
    }
    return nil;
}

// How far a window at lo..hi may go by d and still be as much on the screen at from..to as before.
static double room(double lo, double hi, double from, double to, double d) {
    return d > 0 ? fmin(d, fmax(0, to - hi)) : fmax(d, fmin(0, from - lo));
}

void windows_knock(pid_t owner, tb_rect was, tb_vec by, dispatch_queue_t reply, void (^done)(void)) {
    if (!isfinite(by.x) || !isfinite(by.y) || atomic_exchange(&moving, true)) return;
    dispatch_async(move_queue, ^{
        @autoreleasepool {
            CGRect r = CGRectZero;
            id window = find_window(owner, was, &r);
            Boolean can = false;
            CGDirectDisplayID on;
            uint32_t n = 0;
            if (!window || AXUIElementIsAttributeSettable((__bridge AXUIElementRef)window, kAXPositionAttribute, &can) != kAXErrorSuccess || !can ||
                [copy_value(window, @"AXFullScreen") isEqual:@YES] ||
                CGGetDisplaysWithPoint(CGPointMake(CGRectGetMidX(r), CGRectGetMidY(r)), 1, &on, &n) != kCGErrorSuccess || !n) {
                atomic_store(&moving, false);
                return;
            }
            CGRect s = CGDisplayBounds(on);
            double bar = 40;                                // stay below the menu bar
            CGPoint home = r.origin;
            double dx = room(CGRectGetMinX(r), CGRectGetMaxX(r), CGRectGetMinX(s), CGRectGetMaxX(s), by.x);
            double dy = room(CGRectGetMinY(r), CGRectGetMaxY(r), CGRectGetMinY(s) + bar, CGRectGetMaxY(s), by.y);
            CGPoint at = home;
            bool moved = false;
            for (int i = 1; i <= STEPS && hypot(dx, dy) >= 2; i++) {
                if (CGEventSourceButtonState(kCGEventSourceStateCombinedSessionState, kCGMouseButtonLeft)) break;     // the person has hold of something
                double u = 1 - pow(1 - (double)i / STEPS, 3);
                CGPoint to = {round(home.x + dx * u), round(home.y + dy * u)};
                double t = guard_now();
                if (!put(window, to)) break;
                at = to;
                moved = true;
                double left = SLIDE / STEPS - (guard_now() - t);
                if (left > 0) usleep((useconds_t)(left * 1e6));
            }
            if (moved) {
                CGRect now;
                if (frame_of(window, &now)) at = now.origin;                // some apps have their own ideas
                Knocked *k = nil;
                for (Knocked *old in knocked) if ([old->window isEqual:window]) k = old;
                if (k && !(near(k->left.x, home.x) && near(k->left.y, home.y))) { [knocked removeObject:k]; k = nil; }   // moved by hand since
                if (!k) {
                    k = [Knocked new];
                    k->window = window;
                    k->home = home;
                    if (knocked.count == KEPT) [knocked removeObjectAtIndex:0];
                    [knocked addObject:k];
                }
                k->left = at;
                dispatch_async(reply, done);
            }
            atomic_store(&moving, false);
        }
    });
}

void windows_restore(void) {
    dispatch_async(move_queue, ^{
        @autoreleasepool {
            for (Knocked *k in knocked) {
                CGRect r;
                if (frame_of(k->window, &r) && near(r.origin.x, k->left.x) && near(r.origin.y, k->left.y)) put(k->window, k->home);
            }
            [knocked removeAllObjects];
        }
    });
}
