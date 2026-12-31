#import <Cocoa/Cocoa.h>
#import <stdatomic.h>
#import "buttons.h"
#import "guard.h"

#define TIME_LIMIT 0.15      // seconds for a whole search
#define ONE_ANSWER 0.05f     // seconds any single app may take
#define GRID       14.0      // points between places looked at

static dispatch_queue_t queue;
static atomic_int waiting;           // searches asked for and not finished
static atomic_uint newest;           // counts final searches; older ones give up
static AXUIElementRef everything;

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

// Looks at an element and, because text or an icon often sits inside its button, two levels up.
static bool button_at(AXUIElementRef hit, double until, tb_rect *out) {
    NSArray *names = @[@"AXRole", @"AXEnabled", @"AXPosition", @"AXSize", @"AXParent"];
    id element = (__bridge id)hit;
    for (int level = 0; level < 3 && element && guard_now() < until; level++) {
        CFArrayRef copied = NULL;
        if (AXUIElementCopyMultipleAttributeValues((__bridge AXUIElementRef)element, (__bridge CFArrayRef)names, 0, &copied) != kAXErrorSuccess) return false;
        NSArray *v = CFBridgingRelease(copied);
        if (v.count != names.count) return false;
        if ([v[0] isKindOfClass:NSString.class] && clickable(v[0])) {
            if ([v[1] isKindOfClass:NSNumber.class] && ![v[1] boolValue]) return false;
            CGPoint p; CGSize s;
            CFTypeRef pos = (__bridge CFTypeRef)v[2], size = (__bridge CFTypeRef)v[3];
            if (CFGetTypeID(pos) != AXValueGetTypeID() || !AXValueGetValue(pos, kAXValueTypeCGPoint, &p) ||
                CFGetTypeID(size) != AXValueGetTypeID() || !AXValueGetValue(size, kAXValueTypeCGSize, &s)) return false;
            if (!(s.width >= 6 && s.height >= 6 && s.width <= 600 && s.height <= 200)) return false;   // not a button-sized thing
            *out = (tb_rect){p.x, p.y, p.x + s.width, p.y + s.height};
            return true;
        }
        element = CFGetTypeID((__bridge CFTypeRef)v[4]) == AXUIElementGetTypeID() ? v[4] : nil;
    }
    return false;
}

static int search(tb_vec near, double reach, unsigned mine, tb_rect *found) {
    double until = guard_now() + TIME_LIMIT;
    int n = 0, side = (int)ceil(reach / GRID);
    NSMutableArray<NSValue *> *spots = [NSMutableArray array];
    for (int y = -side; y <= side; y++)
        for (int x = -side; x <= side; x++)
            if (hypot(x, y) * GRID <= reach) [spots addObject:[NSValue valueWithPoint:NSMakePoint(x * GRID, y * GRID)]];
    [spots sortUsingComparator:^(NSValue *a, NSValue *b) {
        return [@(hypot(a.pointValue.x, a.pointValue.y)) compare:@(hypot(b.pointValue.x, b.pointValue.y))];
    }];
    NSMutableSet *seen = [NSMutableSet set];          // most spots land on the same few elements
    for (NSValue *spot in spots) {
        if (n == BUTTONS_MAX || guard_now() >= until || atomic_load(&newest) != mine) break;
        double x = near.x + spot.pointValue.x, y = near.y + spot.pointValue.y;
        bool covered = false;
        for (int i = 0; i < n; i++) covered |= x >= found[i].x0 && x < found[i].x1 && y >= found[i].y0 && y < found[i].y1;
        if (covered) continue;
        AXUIElementRef hit = NULL;
        if (AXUIElementCopyElementAtPosition(everything, (float)x, (float)y, &hit) != kAXErrorSuccess || !hit) continue;
        id element = CFBridgingRelease(hit);
        if ([seen containsObject:element]) continue;
        [seen addObject:element];
        if (button_at((__bridge AXUIElementRef)element, until, &found[n])) n++;
    }
    return n;
}

void buttons_find(tb_vec near, double reach, bool final, dispatch_queue_t reply, void (^done)(const tb_rect *, int)) {
    if (!final && atomic_load(&waiting)) return;      // still waiting for some app: skip this one
    unsigned mine = final ? atomic_fetch_add(&newest, 1) + 1 : atomic_load(&newest);
    atomic_fetch_add(&waiting, 1);
    dispatch_async(queue, ^{
        @autoreleasepool {
            tb_rect found[BUTTONS_MAX];
            int n = search(near, reach, mine, found);
            NSData *copy = [NSData dataWithBytes:found length:(NSUInteger)n * sizeof *found];
            atomic_fetch_sub(&waiting, 1);
            if (n) dispatch_async(reply, ^{ done(copy.bytes, (int)(copy.length / sizeof(tb_rect))); });
        }
    });
}
