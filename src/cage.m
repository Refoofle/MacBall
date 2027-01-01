#import <Cocoa/Cocoa.h>
#import <stdatomic.h>
#import "cage.h"

static dispatch_queue_t queue;
static atomic_bool busy;

void cage_init(void) {
    queue = dispatch_queue_create("trackball.window",
        dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_USER_INITIATED, 0));
}

void cage_find(pid_t app, dispatch_queue_t reply, void (^done)(tb_rect)) {
    if (atomic_exchange(&busy, true)) return;
    dispatch_async(queue, ^{
        @autoreleasepool {
            tb_rect found = {0};
            NSArray *windows = CFBridgingRelease(CGWindowListCopyWindowInfo(
                kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
            for (NSDictionary *w in windows) {              // front to back
                CGRect r;
                if ([w[(id)kCGWindowOwnerPID] intValue] != app || [w[(id)kCGWindowLayer] intValue] != 0 ||
                    [w[(id)kCGWindowAlpha] doubleValue] <= 0 ||
                    !CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(id)kCGWindowBounds], &r) ||
                    r.size.width < 100 || r.size.height < 100) continue;
                found = (tb_rect){CGRectGetMinX(r), CGRectGetMinY(r), CGRectGetMaxX(r), CGRectGetMaxY(r)};
                break;
            }
            atomic_store(&busy, false);
            dispatch_async(reply, ^{ done(found); });
        }
    });
}
