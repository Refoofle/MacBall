#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
#import <IOKit/hid/IOHIDManager.h>
#import "guard.h"
#import "imu.h"

#define PAGE  0xFF00
#define USAGE 3             // accelerometer
#define LONG_ENOUGH 22      // bytes in a report; three 32-bit numbers from byte 6, 65536 = 1 g

static dispatch_queue_t queue, reply_queue;
static void (^deliver)(double, double, double, double);
static IOHIDDeviceRef device;           // on `queue` only, like everything below
static CFRunLoopRef loop;
static uint8_t buffer[64];

static int number(io_service_t s, CFStringRef key) {
    int v = 0;
    CFTypeRef p = IORegistryEntryCreateCFProperty(s, key, kCFAllocatorDefault, 0);
    if (p && CFGetTypeID(p) == CFNumberGetTypeID()) CFNumberGetValue(p, kCFNumberIntType, &v);
    if (p) CFRelease(p);
    return v;
}

// The first service of this class that belongs to the accelerometer.
static io_service_t find(const char *class) {
    io_iterator_t all;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching(class), &all) != KERN_SUCCESS) return 0;
    io_service_t s;
    while ((s = IOIteratorNext(all))) {
        if (number(s, CFSTR("PrimaryUsagePage")) == PAGE && number(s, CFSTR("PrimaryUsage")) == USAGE) break;
        IOObjectRelease(s);
    }
    IOObjectRelease(all);
    return s;
}

static void power(bool on) {
    io_service_t s = find("AppleSPUHIDDriver");
    if (!s) return;
    IORegistryEntrySetCFProperty(s, CFSTR("SensorPropertyReportingState"), (__bridge CFNumberRef)@(on ? 1 : 0));
    IORegistryEntrySetCFProperty(s, CFSTR("SensorPropertyPowerState"), (__bridge CFNumberRef)@(on ? 1 : 0));
    IORegistryEntrySetCFProperty(s, CFSTR("ReportInterval"), (__bridge CFNumberRef)@(on ? 8000 : 0));
    IOObjectRelease(s);
}
void imu_rest(void) { power(false); }

static void report(void *ctx, IOReturn result, void *sender, IOHIDReportType type, uint32_t id, uint8_t *bytes, CFIndex n) {
    (void)ctx; (void)sender; (void)type; (void)id;
    if (result != kIOReturnSuccess || n != LONG_ENOUGH) return;
    int32_t v[3];
    memcpy(v, bytes + 6, sizeof v);
    double t = guard_now(), x = v[0] / 65536.0, y = v[1] / 65536.0, z = v[2] / 65536.0;
    dispatch_async(reply_queue, ^{ deliver(t, x, y, z); });
}

void imu_init(dispatch_queue_t reply, void (^reading)(double, double, double, double)) {
    queue = dispatch_queue_create("trackball.motion", DISPATCH_QUEUE_SERIAL);
    reply_queue = reply;
    deliver = [reading copy];
}

static void start(void) {
    io_service_t s = find("AppleSPUHIDDevice");
    if (!s) return;
    IOHIDDeviceRef d = IOHIDDeviceCreate(kCFAllocatorDefault, s);
    IOObjectRelease(s);
    if (!d) return;
    if (IOHIDDeviceOpen(d, kIOHIDOptionsTypeNone) != kIOReturnSuccess) { CFRelease(d); return; }
    device = d;
    power(true);
    dispatch_semaphore_t ready = dispatch_semaphore_create(0);
    NSThread *thread = [[NSThread alloc] initWithBlock:^{
        CFRunLoopRef mine = CFRunLoopGetCurrent();
        IOHIDDeviceRegisterInputReportCallback(d, buffer, sizeof buffer, report, NULL);
        IOHIDDeviceScheduleWithRunLoop(d, mine, kCFRunLoopDefaultMode);
        loop = mine;
        CFRunLoopPerformBlock(mine, kCFRunLoopDefaultMode, ^{ dispatch_semaphore_signal(ready); });
        CFRunLoopRun();
        IOHIDDeviceUnscheduleFromRunLoop(d, mine, kCFRunLoopDefaultMode);
        IOHIDDeviceClose(d, kIOHIDOptionsTypeNone);
        CFRelease(d);
    }];
    [thread start];
    dispatch_semaphore_wait(ready, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC));
}

void imu_run(bool on) {
    dispatch_async(queue, ^{
        if (on == (device != NULL)) return;
        if (on) { start(); return; }
        if (loop) CFRunLoopStop(loop);
        loop = NULL;
        device = NULL;
        power(false);
    });
}
