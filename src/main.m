// Trackball: flick the trackpad and the pointer keeps rolling, like a real ball.
//
// One program, two processes:
//   Trackball            menu bar, settings, shortcut and guard. Never touches the pointer.
//   Trackball --mover    see mover.m
#import <Cocoa/Cocoa.h>
#import <Carbon/Carbon.h>
#import <mach-o/dyld.h>
#import "glow.h"
#import "guard.h"
#import "imu.h"
#import "mover.h"
#import "settings.h"
#import "show.h"
#import "window.h"

static NSString *const kShortcut = @"⌃⌥⌘T";

@interface App : NSObject <NSApplicationDelegate, NSMenuDelegate, SettingsWindowOwner>
- (void)toggle;
@end

static OSStatus shortcut_pressed(EventHandlerCallRef next, EventRef event, void *app) {
    (void)next; (void)event;
    [(__bridge App *)app toggle];
    return noErr;
}

@implementation App {
    NSStatusItem *_item;
    guard _guard;
    BOOL _wanted, _shortcutReady, _paused, _unsent;
    settings _settings;                        // for all apps
    NSMutableDictionary<NSString *, NSDictionary<NSString *, NSNumber *> *> *_apps;    // what single apps change
    NSString *_front;                          // the app in front, other than this one
    BOOL _selfInFront;
    BOOL _knocked;                             // the wrecking ball has moved windows
    int _motion;                               // what the mover last said about the motion sensor
    Glow *_glow;
    Show *_show;
    pid_t _frontPid;
    dispatch_source_t _ear;                    // hears the mover at once instead of at the next tick
    SettingsWindow *_window;
    double _lastToggle, _lastTrustCheck;
    EventHotKeyRef _hotKey;
    id _busy;
    char _path[4096];
}

- (void)applicationDidFinishLaunching:(NSNotification *)note {
    (void)note;
    guard_init(&_guard);
    for (NSRunningApplication *a in [NSRunningApplication runningApplicationsWithBundleIdentifier:NSBundle.mainBundle.bundleIdentifier ?: @""])
        if (a.processIdentifier != getpid()) { [NSApp terminate:nil]; return; }
    uint32_t size = sizeof _path;
    if (_NSGetExecutablePath(_path, &size)) { [NSApp terminate:nil]; return; }
    _settings = settings_defaults();
    for (int i = 0; i < SET_COUNT; i++) {
        id saved = [NSUserDefaults.standardUserDefaults objectForKey:@(SET_RANGE[i].key)];
        if ([saved isKindOfClass:NSNumber.class]) _settings.v[i] = settings_clamp(i, [saved doubleValue]);
    }
    _apps = [NSMutableDictionary dictionary];
    NSDictionary *savedApps = [NSUserDefaults.standardUserDefaults dictionaryForKey:@"apps"];
    for (NSString *app in savedApps)
        if ([savedApps[app] isKindOfClass:NSDictionary.class]) _apps[app] = savedApps[app];
    _glow = [Glow new];
    _show = [Show new];
    _busy = [NSProcessInfo.processInfo beginActivityWithOptions:NSActivityUserInitiatedAllowingIdleSystemSleep
                                                        reason:@"Watching over the trackball"];

    _item = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
    NSMenu *menu = [NSMenu new];
    menu.delegate = self;
    menu.autoenablesItems = NO;
    _item.menu = menu;

    EventTypeSpec spec = {kEventClassKeyboard, kEventHotKeyPressed};
    EventHotKeyID hotID = {'TBAL', 1};
    _shortcutReady =
        InstallEventHandler(GetApplicationEventTarget(), shortcut_pressed, 1, &spec, (__bridge void *)self, NULL) == noErr &&
        RegisterEventHotKey(kVK_ANSI_T, controlKey | optionKey | cmdKey, hotID, GetApplicationEventTarget(), 0, &_hotKey) == noErr;

    NSNotificationCenter *ws = NSWorkspace.sharedWorkspace.notificationCenter;
    [ws addObserver:self selector:@selector(pause) name:NSWorkspaceWillSleepNotification object:nil];
    [ws addObserver:self selector:@selector(pause) name:NSWorkspaceSessionDidResignActiveNotification object:nil];
    [ws addObserver:self selector:@selector(resume) name:NSWorkspaceDidWakeNotification object:nil];
    [ws addObserver:self selector:@selector(resume) name:NSWorkspaceSessionDidBecomeActiveNotification object:nil];

    [ws addObserver:self selector:@selector(appInFront:) name:NSWorkspaceDidActivateApplicationNotification object:nil];
    [self inFront:NSWorkspace.sharedWorkspace.frontmostApplication];

    // Runs on the main thread on purpose: if this process ever hangs, the pings stop
    // and the mover stops rolling by itself.
    NSTimer *timer = [NSTimer timerWithTimeInterval:0.2 target:self selector:@selector(tick) userInfo:nil repeats:YES];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
    [self turnOn];
    if (!AXIsProcessTrusted() || ![NSUserDefaults.standardUserDefaults boolForKey:@"welcomed"]) {
        [NSUserDefaults.standardUserDefaults setBool:YES forKey:@"welcomed"];
        [self openSettings];
    }
}

// Opening the app again while it runs shows the settings.
- (BOOL)applicationShouldHandleReopen:(NSApplication *)app hasVisibleWindows:(BOOL)visible {
    (void)app; (void)visible;
    [self openSettings];
    return NO;
}

- (void)applicationWillTerminate:(NSNotification *)note { (void)note; guard_kill(&_guard); [self restSensor]; }

// The mover is killed without warning, so it cannot do this itself.
- (void)restSensor { if ([self usesSensor]) imu_rest(); }

- (BOOL)usesSensor {
    if (_settings.v[SET_GRAVITY] == GRAVITY_TILT || _settings.v[SET_NUDGE] > 0 || _settings.v[SET_SLAP] > 0 || _settings.v[SET_SHAKE] > 0) return YES;
    for (NSString *app in _apps)
        if ([self setting:SET_GRAVITY app:app] == GRAVITY_TILT || [self setting:SET_NUDGE app:app] > 0 ||
            [self setting:SET_SLAP app:app] > 0 || [self setting:SET_SHAKE app:app] > 0) return YES;
    return NO;
}

- (void)toggle {
    double now = guard_now();
    if (now - _lastToggle < 0.3) return;
    _lastToggle = now;
    if (_wanted) [self turnOff]; else [self turnOn];
}

- (void)turnOff {
    guard_kill(&_guard);                       // first, before anything that could fail
    _wanted = NO;
    [self clearScreen];
    [self restSensor];
    [self showState];
}

- (void)turnOn {
    if (!_shortcutReady) {                     // no off-switch, no trackball
        [self notice:[NSString stringWithFormat:@"Another app already uses %@, so the emergency shortcut would not work. Trackball stays off until that shortcut is free.", kShortcut]];
        [self showState];
        return;
    }
    _wanted = YES;
    if (!AXIsProcessTrusted())
        AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)@{(__bridge NSString *)kAXTrustedCheckOptionPrompt: @YES});
    [self startMover];
}

- (void)startMover {
    if (_wanted && !_paused && _guard.pid <= 0 && AXIsProcessTrusted() && guard_start(&_guard, _path, "--mover")) {
        _knocked = NO;
        guard_send(&_guard, ".\n");
        [self sendSettings];
        [self sendFront];
        [self listen];
    }
    [self showState];
}

// Its own copy of the pipe, so the guard can close its end at any time.
- (void)listen {
    if (_ear) dispatch_source_cancel(_ear);
    int fd = fcntl(_guard.from, F_DUPFD_CLOEXEC, 0);
    if (fd < 0) return;                        // the glow then only follows the ticks
    pid_t pid = _guard.pid;
    dispatch_source_t ear = dispatch_source_create(DISPATCH_SOURCE_TYPE_READ, (uintptr_t)fd, 0, dispatch_get_main_queue());
    dispatch_source_set_event_handler(ear, ^{
        if (self->_guard.pid == pid) [self watch];
        if (self->_guard.pid != pid) dispatch_source_cancel(ear);
    });
    dispatch_source_set_cancel_handler(ear, ^{ close(fd); });
    _ear = ear;
    dispatch_resume(ear);
}

- (void)pause { _paused = YES; guard_kill(&_guard); }

- (void)resume {
    // The trackpad needs a moment after waking; a fresh mover then reconnects to it.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        self->_paused = NO;
        [self startMover];
    });
}

- (void)tick {
    guard_send(&_guard, ".\n");
    if (_unsent) [self sendSettings];
    [self watch];
    double now = guard_now();
    if (_wanted && !_paused && now - _lastTrustCheck > 1) {
        _lastTrustCheck = now;
        if (!AXIsProcessTrusted()) guard_kill(&_guard);
        else if (_guard.pid <= 0) [self startMover];
    }
    if (_guard.pid <= 0) [self clearScreen];
    [self showState];
}

- (void)clearScreen { [_glow hide]; [_show stop]; }

- (void)watch {
    switch (guard_poll(&_guard)) {
        case GUARD_FROZEN:  [self stoppedBecause:@"it stopped responding"]; break;
        case GUARD_RUNAWAY: [self stoppedBecause:@"the ball would not stop rolling"]; break;
        case GUARD_EXITED:  [self stoppedBecause:@"it quit unexpectedly"]; break;
        case GUARD_OK: case GUARD_IDLE: break;
    }
    char note[48];
    while (guard_note(&_guard, note)) [self draw:note];
}

- (void)draw:(const char *)note {
    long v[5] = {0};
    int n = sscanf(note + 1, "%ld %ld %ld %ld %ld", &v[0], &v[1], &v[2], &v[3], &v[4]);
    tb_vec a = {v[0], v[1]}, b = {v[2], v[3]};
    switch (note[0]) {
        case 'g': if (n == 4) [_glow show:(tb_rect){v[0], v[1], v[2], v[3]}]; else [_glow hide]; break;
        case 't': [_show trail:n == 1 && v[0]]; break;
        case 'h': if (n == 5) [_show hitAt:a away:b speed:v[4]]; break;
        case 'b': if (n == 2) [_show bandFrom:a]; else [_show bandOff]; break;
        case 'w': if (n == 4) [_show warpFrom:a to:b]; break;
        case 's': if (n == 2) [_show rippleAt:a]; break;
        case 'x': [_show scatter]; break;
        case 'u': _knocked = YES; break;
        case 'm': if (n == 1) [_window showMotion:(int)v[0]]; _motion = n == 1 ? (int)v[0] : 0; break;
    }
}

- (void)stoppedBecause:(NSString *)why {
    _wanted = NO;                              // never restarts by itself after a fault
    NSLog(@"mover stopped: %@", why);
    [self notice:[NSString stringWithFormat:@"The rolling part was shut down because %@. Your trackpad works as normal. Press %@ to turn Trackball back on.", why, kShortcut]];
}

- (void)notice:(NSString *)text {
    CFUserNotificationDisplayNotice(0, kCFUserNotificationNoteAlertLevel, NULL, NULL, NULL,
                                    CFSTR("Trackball is off"), (__bridge CFStringRef)text, NULL);
}

- (NSString *)stateText {
    if (!_wanted) return @"Trackball is off";
    if (_guard.pid <= 0) return AXIsProcessTrusted() ? @"Starting…" : @"Waiting for Accessibility permission";
    switch (_guard.state) {
        case 'n': return @"No built-in trackpad found";
        case 'x': return @"This macOS version reports touches differently";
        case 0:   return @"Starting…";
        default:  return @"Trackball is on";
    }
}

- (void)showState {
    BOOL on = _wanted && _guard.pid > 0 && (_guard.state == 'i' || _guard.state == 'r');
    NSString *title = on ? @"◉" : _wanted ? @"◌" : @"○";
    if (![_item.button.title isEqualToString:title]) _item.button.title = title;
    _item.button.toolTip = [self stateText];
    [_window showState:[self stateText] on:_wanted needsPermission:_wanted && !AXIsProcessTrusted()];
}

- (void)sendSettings {
    char line[256];
    settings now;
    for (int i = 0; i < SET_COUNT; i++) now.v[i] = [self setting:i app:[self current]];
    if (_guard.pid > 0) _unsent = !(settings_encode(&now, line, sizeof line) && guard_send(&_guard, line));
}

// ── settings of single apps ──

- (void)appInFront:(NSNotification *)note { [self inFront:note.userInfo[NSWorkspaceApplicationKey]]; }

- (void)inFront:(NSRunningApplication *)app {
    _selfInFront = app.processIdentifier == getpid();
    if (!_selfInFront) _front = app.bundleIdentifier;
    _frontPid = app.processIdentifier;
    [self sendSettings];
    [self sendFront];
}

- (void)sendFront {
    char line[24];
    snprintf(line, sizeof line, "W %d\n", _frontPid);
    guard_send(&_guard, line);
}

// Whose settings count now. In the settings window that is the app being set up, to try it out.
- (NSString *)current { return !_selfInFront ? _front : _window.visible ? _window.app : nil; }

- (BOOL)isOwn:(int)which app:(NSString *)app {
    return app && [_apps[app][@(SET_RANGE[which].key)] isKindOfClass:NSNumber.class];
}

- (double)setting:(int)which app:(NSString *)app {
    return [self isOwn:which app:app] ? settings_clamp(which, _apps[app][@(SET_RANGE[which].key)].doubleValue) : _settings.v[which];
}

- (void)change:(int)which to:(double)value app:(NSString *)app {
    value = settings_clamp(which, value);
    NSString *key = @(SET_RANGE[which].key);
    if (app) {
        NSMutableDictionary *own = [_apps[app] mutableCopy] ?: [NSMutableDictionary dictionary];
        own[key] = @(value);
        _apps[app] = own;
        [self saveApps];
    } else {
        _settings.v[which] = value;
        [NSUserDefaults.standardUserDefaults setDouble:value forKey:key];
    }
    [self sendSettings];
    if (which == SET_HAPTICS || which == SET_VOLUME || which == SET_PITCH) guard_send(&_guard, "P\n");
}

- (void)saveApps { [NSUserDefaults.standardUserDefaults setObject:_apps forKey:@"apps"]; }

- (NSArray<NSString *> *)appsWithSettings {
    return [_apps.allKeys sortedArrayUsingComparator:^(NSString *a, NSString *b) {
        return [app_name(a) localizedCaseInsensitiveCompare:app_name(b)];
    }];
}

- (void)addApp:(NSString *)app {
    if (_apps[app]) return;
    _apps[app] = @{};
    [self saveApps];
}

- (void)resetApp:(NSString *)app {
    if (app) {
        [_apps removeObjectForKey:app];
        [self saveApps];
        [self sendSettings];
        return;
    }
    settings d = settings_defaults();
    for (int i = 0; i < SET_COUNT; i++) [self change:i to:d.v[i] app:nil];
}

- (void)settingsWindowChanged { [self sendSettings]; }

// The mover remembers the old places, so this only works while the same one runs.
- (void)putWindowsBack { if (guard_send(&_guard, "B\n")) _knocked = NO; }
- (void)setLevel { guard_send(&_guard, "L\n"); }
- (void)setUpMotion { guard_send(&_guard, "U\n"); }

- (void)forgetButtons {
    if (_guard.pid <= 0 || !guard_send(&_guard, "F\n")) [NSUserDefaults.standardUserDefaults removeObjectForKey:@"learned"];
}

- (void)openPermission {
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"]];
}

- (void)openSettings { [self openSettingsFor:nil]; }
- (void)openFrontSettings { [self openSettingsFor:_front]; }

- (void)openSettingsFor:(NSString *)app {
    if (!_window) _window = [[SettingsWindow alloc] initWithOwner:self shortcut:kShortcut];
    [_window showMotion:_motion];
    [self showState];
    [_window showApp:app];
}

- (NSMenuItem *)add:(NSString *)title action:(SEL)action to:(NSMenu *)menu {
    NSMenuItem *i = [menu addItemWithTitle:title action:action keyEquivalent:@""];
    i.target = self;
    i.enabled = action != NULL;
    return i;
}

- (void)menuNeedsUpdate:(NSMenu *)menu {
    [menu removeAllItems];
    [self add:[self stateText] action:NULL to:menu];
    [self add:[NSString stringWithFormat:@"%@    %@", _wanted ? @"Turn Off" : @"Turn On", kShortcut] action:@selector(toggle) to:menu];
    if (_knocked && _guard.pid > 0) [self add:@"Put Windows Back" action:@selector(putWindowsBack) to:menu];
    [menu addItem:NSMenuItem.separatorItem];
    [self add:@"Settings…" action:@selector(openSettings) to:menu];
    if (_front) [self add:[NSString stringWithFormat:@"Settings for %@…", app_name(_front)] action:@selector(openFrontSettings) to:menu];
    [self add:@"Quit Trackball" action:@selector(quit) to:menu];
}

- (void)quit { guard_kill(&_guard); [NSApp terminate:nil]; }
@end

int main(int argc, char **argv) {
    @autoreleasepool {
        if (argc > 1 && !strcmp(argv[1], "--mover")) return mover_main();
        static App *app;
        app = [App new];
        NSApplication *a = NSApplication.sharedApplication;
        [a setActivationPolicy:NSApplicationActivationPolicyAccessory];
        a.delegate = app;
        [a run];
    }
    return 0;
}
