// Trackball: flick the trackpad and the pointer keeps rolling, like a real ball.
//
// One program, two processes:
//   Trackball            menu bar, settings, shortcut and guard. Never touches the pointer.
//   Trackball --mover    see mover.m
#import <Cocoa/Cocoa.h>
#import <Carbon/Carbon.h>
#import <mach-o/dyld.h>
#import "guard.h"
#import "mover.h"
#import "settings.h"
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
    settings _settings;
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

- (void)applicationWillTerminate:(NSNotification *)note { (void)note; guard_kill(&_guard); }

- (void)toggle {
    double now = guard_now();
    if (now - _lastToggle < 0.3) return;
    _lastToggle = now;
    if (_wanted) [self turnOff]; else [self turnOn];
}

- (void)turnOff {
    guard_kill(&_guard);                       // first, before anything that could fail
    _wanted = NO;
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
        guard_send(&_guard, ".\n");
        [self sendSettings];
    }
    [self showState];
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
    switch (guard_poll(&_guard)) {
        case GUARD_FROZEN:  [self stoppedBecause:@"it stopped responding"]; break;
        case GUARD_RUNAWAY: [self stoppedBecause:@"the ball would not stop rolling"]; break;
        case GUARD_EXITED:  [self stoppedBecause:@"it quit unexpectedly"]; break;
        case GUARD_OK: case GUARD_IDLE: break;
    }
    double now = guard_now();
    if (_wanted && !_paused && now - _lastTrustCheck > 1) {
        _lastTrustCheck = now;
        if (!AXIsProcessTrusted()) guard_kill(&_guard);
        else if (_guard.pid <= 0) [self startMover];
    }
    [self showState];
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
    char line[128];
    if (_guard.pid > 0) _unsent = !(settings_encode(&_settings, line, sizeof line) && guard_send(&_guard, line));
}

- (double)setting:(int)which { return _settings.v[which]; }

- (void)change:(int)which to:(double)value {
    _settings.v[which] = settings_clamp(which, value);
    [NSUserDefaults.standardUserDefaults setDouble:_settings.v[which] forKey:@(SET_RANGE[which].key)];
    [self sendSettings];
    if (which == SET_HAPTICS || which == SET_VOLUME || which == SET_PITCH) guard_send(&_guard, "P\n");
}

- (void)resetSettings {
    settings d = settings_defaults();
    for (int i = 0; i < SET_COUNT; i++) [self change:i to:d.v[i]];
}

- (void)openPermission {
    [NSWorkspace.sharedWorkspace openURL:[NSURL URLWithString:@"x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"]];
}

- (void)openSettings {
    if (!_window) _window = [[SettingsWindow alloc] initWithOwner:self shortcut:kShortcut];
    [self showState];
    [_window show];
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
    [menu addItem:NSMenuItem.separatorItem];
    [self add:@"Settings…" action:@selector(openSettings) to:menu];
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
