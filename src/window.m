#import "window.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import "motion.h"
#import "settings.h"

#define WIDTH 432.0

typedef enum { SLIDER, SWITCH, CHOICE } control;
typedef struct { int which; int tab; control kind; const char *label, *help; const char *const *choices; } row;
static const char *const TABS[] = {"Ball", "Clicks", "Buttons", "Fun", "Motion"};
static const char *const BALLS[] = {"Standard", "Bowling ball", "Ping pong ball", "Ice puck", NULL};    // in tb_kind order
static const char *const CORNERS[] = {"Off", "Top left", "Top right", "Bottom left", "Bottom right", NULL};
static const char *const GRAVITIES[] = {"Off", "Down the screen", "Follows the laptop\u2019s tilt", NULL};
enum { BUTTONS_TAB = 2, MOTION_TAB = 4 };
enum { TAB_COUNT = sizeof TABS / sizeof *TABS };
static const row ROWS[] = {
    {SET_BALL, 0, CHOICE, "Ball type", "Each has its own weight and friction. The sliders below still count", BALLS},
    {SET_SPEED, 0, SLIDER, "Flick speed", "How fast the pointer leaves your finger"},
    {SET_ROLL, 0, SLIDER, "Roll length", "How long the ball keeps rolling"},
    {SET_SENSITIVITY, 0, SLIDER, "Flick sensitivity", "Higher rolls on gentler flicks; lower avoids accidental rolls"},
    {SET_BOUNCE, 0, SLIDER, "Edge bounce", "How hard the ball bounces off the edge of the screen. Off: it slides along"},
    {SET_HAPTICS, 1, SLIDER, "Haptic strength", "How hard the trackpad taps your finger"},
    {SET_VOLUME, 1, SLIDER, "Click volume", "Loudness of the click sound"},
    {SET_PITCH, 1, SLIDER, "Click pitch", "From a dull knock to a sharp tick"},
    {SET_SPACING, 1, SLIDER, "Click distance", "How far the ball turns between clicks"},
    {SET_CATCH, 1, SLIDER, "Catch click", "An extra tap when the ball stops on a button"},
    {SET_MAGNET, 2, SLIDER, "Button magnet", "Changes the friction a little so the ball stops on a nearby button or link"},
    {SET_NEXT, 2, SLIDER, "Next button", "A small flick goes to the next button in that direction. Higher counts stronger flicks as small"},
    {SET_GLOW, 2, SWITCH, "Target glow", "Lights up the button the ball is heading for"},
    {SET_LEARN, 2, SWITCH, "Learn favorites", "The magnet slowly favors the buttons you click most"},
    {SET_CAGE, 3, SWITCH, "Window cage", "A roll bounces around inside the active window. Drag with your finger to get out"},
    {SET_SPIRAL, 3, SLIDER, "Spiral landing", "How often the ball circles its button before landing. Needs the button magnet or next button"},
    {SET_HOLE, 3, CHOICE, "Black hole corner", "Swallows the ball and spits it out of the opposite corner", CORNERS},
    {SET_BAND, 3, SWITCH, "Rubber band", "Hold Control and Option, pull back and lift your finger to launch the ball"},
    {SET_TRAIL, 3, SWITCH, "Comet trail", "The ball leaves a glowing tail, longer and brighter with speed"},
    {SET_IMPACT, 3, SWITCH, "Impact effects", "Sparks, a ripple and a thud when the ball hits an edge"},
    {SET_SURFACES, 3, SWITCH, "Surfaces", "The desktop is ice, windows are sand, and the ball bounces off the Dock like rubber"},
    {SET_WRECK, 3, SWITCH, "Wrecking ball", "A hard hit on the edge of a window pushes it a little. The menu bar menu can put windows back"},
    {SET_GRAVITY, 4, CHOICE, "Gravity", "Pulls the ball whenever no finger is on the trackpad", GRAVITIES},
    {SET_PULL, 4, SLIDER, "Gravity strength", "How hard gravity pulls"},
    {SET_NUDGE, 4, SLIDER, "Laptop flick", "Give the laptop a short push sideways to launch the ball that way. Higher needs less force"},
    {SET_SLAP, 4, SLIDER, "Slap to stop", "Tap the body of the laptop to freeze the rolling ball. Higher needs a softer tap"},
    {SET_SHAKE, 4, SWITCH, "Shake to scatter", "Shake the laptop and the pointer bursts into little balls that come back together"},
};
enum { ROW_COUNT = sizeof ROWS / sizeof *ROWS };

static NSString *describe(int which, double v) {
    if (which == SET_HAPTICS || which == SET_CATCH) return v < 1 ? @"Off" : [NSString stringWithFormat:@"%.0f of 6", v];
    if ((which == SET_VOLUME || which == SET_MAGNET || which == SET_BOUNCE || which == SET_NEXT || which == SET_NUDGE || which == SET_SLAP) && v < 0.005) return @"Off";
    if (which == SET_SPIRAL) return v < 1 ? @"Off" : [NSString stringWithFormat:@"%.0f×", v];
    if (which == SET_SPACING) return [NSString stringWithFormat:@"%.0f pt", v];
    return [NSString stringWithFormat:@"%.0f%%", v * 100];
}

NSString *app_name(NSString *app) {
    NSURL *url = [NSWorkspace.sharedWorkspace URLForApplicationWithBundleIdentifier:app];
    NSString *name = url ? [NSFileManager.defaultManager displayNameAtPath:url.path] : app;
    return [name.pathExtension isEqualToString:@"app"] ? name.stringByDeletingPathExtension : name;
}

static NSStackView *column(void) {
    NSStackView *s = [NSStackView new];
    s.orientation = NSUserInterfaceLayoutOrientationVertical;
    s.alignment = NSLayoutAttributeLeading;
    s.spacing = 12;
    return s;
}

@implementation SettingsWindow {
    __weak id<SettingsWindowOwner> _owner;
    NSWindow *_window;
    NSSwitch *_power;
    NSTextField *_state;
    NSButton *_permission, *_active, *_reset, *_forget, *_level, *_setup;
    NSTextField *_motion;
    NSPopUpButton *_apps;
    NSSegmentedControl *_tabs;
    NSStackView *_pages[TAB_COUNT];
    NSControl *_controls[ROW_COUNT];
    NSTextField *_values[ROW_COUNT];
}

- (instancetype)initWithOwner:(id<SettingsWindowOwner>)owner shortcut:(NSString *)shortcut {
    if (!(self = [super init])) return nil;
    _owner = owner;

    _state = [NSTextField labelWithString:@""];
    _state.font = [NSFont systemFontOfSize:15 weight:NSFontWeightSemibold];
    NSTextField *hint = [NSTextField labelWithString:[NSString stringWithFormat:@"%@ turns it off from anywhere", shortcut]];
    hint.textColor = NSColor.secondaryLabelColor;
    NSStackView *words = [NSStackView stackViewWithViews:@[_state, hint]];
    words.orientation = NSUserInterfaceLayoutOrientationVertical;
    words.alignment = NSLayoutAttributeLeading;
    words.spacing = 3;
    _power = [NSSwitch new];
    _power.target = self;
    _power.action = @selector(power:);
    _power.accessibilityLabel = @"Trackball";
    NSStackView *header = [NSStackView stackViewWithViews:@[words, [NSView new], _power]];
    [words setContentHuggingPriority:NSLayoutPriorityDefaultHigh forOrientation:NSLayoutConstraintOrientationHorizontal];

    _permission = [NSButton buttonWithTitle:@"Allow Accessibility Access…" target:self action:@selector(permission:)];
    _permission.hidden = YES;

    _apps = [NSPopUpButton new];
    _apps.accessibilityLabel = @"Settings for";
    _apps.toolTip = @"An app can have its own settings. They apply while it is the app in front";
    NSTextField *appsLabel = [NSTextField labelWithString:@"Settings for"];
    [appsLabel.widthAnchor constraintEqualToConstant:124].active = YES;
    [_apps.widthAnchor constraintEqualToConstant:230].active = YES;
    NSStackView *appsLine = [NSStackView stackViewWithViews:@[appsLabel, _apps]];
    appsLine.spacing = 10;
    _active = [NSButton checkboxWithTitle:@"Use Trackball in this app" target:self action:@selector(active:)];

    _tabs = [NSSegmentedControl segmentedControlWithLabels:@[@(TABS[0]), @(TABS[1]), @(TABS[2]), @(TABS[3]), @(TABS[4])]
                                              trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(tab:)];
    _tabs.selectedSegment = 0;
    _tabs.segmentDistribution = NSSegmentDistributionFillEqually;
    [_tabs.widthAnchor constraintEqualToConstant:WIDTH].active = YES;

    NSStackView *body = column();
    for (NSView *v in @[header, _permission, appsLine, _active, _tabs]) [body addArrangedSubview:v];
    body.edgeInsets = NSEdgeInsetsMake(20, 24, 20, 24);
    [body setCustomSpacing:20 afterView:header];
    [body setCustomSpacing:18 afterView:_tabs];
    [header.widthAnchor constraintEqualToConstant:WIDTH].active = YES;
    [body.widthAnchor constraintEqualToConstant:WIDTH + 48].active = YES;

    for (int i = 0; i < TAB_COUNT; i++) {
        _pages[i] = column();
        _pages[i].hidden = i != 0;
        [body addArrangedSubview:_pages[i]];
    }
    for (int i = 0; i < ROW_COUNT; i++) [_pages[ROWS[i].tab] addArrangedSubview:[self line:i]];
    _forget = [NSButton buttonWithTitle:@"Forget Learned Buttons" target:self action:@selector(forget:)];
    [_pages[BUTTONS_TAB] addArrangedSubview:_forget];
    _level = [NSButton buttonWithTitle:@"This Is Level" target:self action:@selector(level:)];
    _level.toolTip = @"Takes the way the laptop lies now as level, so the ball rests";
    _setup = [NSButton buttonWithTitle:@"Set Up Directions…" target:self action:@selector(setUp:)];
    _setup.toolTip = @"Do this once, if the ball rolls the wrong way";
    NSStackView *buttons = [NSStackView stackViewWithViews:@[_level, _setup]];
    [_pages[MOTION_TAB] addArrangedSubview:buttons];
    _motion = [NSTextField wrappingLabelWithString:@""];
    _motion.textColor = NSColor.secondaryLabelColor;
    [_motion.widthAnchor constraintEqualToConstant:WIDTH].active = YES;
    [_pages[MOTION_TAB] addArrangedSubview:_motion];
    [self showMotion:0];

    _reset = [NSButton buttonWithTitle:@"" target:self action:@selector(reset:)];
    for (int i = 0; i < TAB_COUNT; i++) [body setCustomSpacing:22 afterView:_pages[i]];
    [body addArrangedSubview:_reset];

    _window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 480, 440)
                                          styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                            backing:NSBackingStoreBuffered defer:YES];
    _window.title = @"Trackball Settings";
    _window.releasedWhenClosed = NO;
    _window.delegate = self;
    _window.contentView = body;
    [self refresh];
    [_window center];
    return self;
}

- (NSView *)line:(int)i {
    row r = ROWS[i];
    set_range range = SET_RANGE[r.which];
    NSTextField *label = [NSTextField labelWithString:@(r.label)];
    [label.widthAnchor constraintEqualToConstant:124].active = YES;
    NSMutableArray *views = [NSMutableArray arrayWithObject:label];
    if (r.kind == SLIDER) {
        NSSlider *s = [NSSlider sliderWithValue:range.def minValue:range.min maxValue:range.max target:self action:@selector(changed:)];
        s.continuous = YES;
        if (settings_whole(r.which)) {
            s.numberOfTickMarks = (NSInteger)(range.max - range.min) + 1;
            s.allowsTickMarkValuesOnly = YES;
        }
        [s.widthAnchor constraintEqualToConstant:230].active = YES;
        NSTextField *value = [NSTextField labelWithString:@""];
        value.alignment = NSTextAlignmentRight;
        value.font = [NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightRegular];
        value.textColor = NSColor.secondaryLabelColor;
        [value.widthAnchor constraintEqualToConstant:58].active = YES;
        _values[i] = value;
        _controls[i] = s;
    } else if (r.kind == SWITCH) {
        NSSwitch *s = [NSSwitch new];
        s.controlSize = NSControlSizeSmall;
        _controls[i] = s;
    } else {
        NSPopUpButton *p = [NSPopUpButton new];
        for (int k = 0; r.choices[k]; k++) [p addItemWithTitle:@(r.choices[k])];
        [p.widthAnchor constraintEqualToConstant:230].active = YES;
        _controls[i] = p;
    }
    _controls[i].target = self;
    _controls[i].action = @selector(changed:);
    _controls[i].tag = i;
    _controls[i].toolTip = label.toolTip = @(r.help);
    _controls[i].accessibilityLabel = @(r.label);
    [views addObject:_controls[i]];
    if (_values[i]) [views addObject:_values[i]];
    NSStackView *line = [NSStackView stackViewWithViews:views];
    line.spacing = 10;
    return line;
}

- (BOOL)visible { return _window.visible; }

- (void)fit {
    NSSize size = _window.contentView.fittingSize;
    NSRect old = _window.frame, new = [_window frameRectForContentRect:NSMakeRect(0, 0, size.width, size.height)];
    new.origin = NSMakePoint(old.origin.x, NSMaxY(old) - new.size.height);      // the title bar stays where it is
    [_window setFrame:new display:YES];
}

- (void)refreshRow:(int)i {
    int which = ROWS[i].which;
    double v = [_owner setting:which app:_app];
    if (ROWS[i].kind == SWITCH) ((NSSwitch *)_controls[i]).state = v > 0 ? NSControlStateValueOn : NSControlStateValueOff;
    else if (ROWS[i].kind == CHOICE) [(NSPopUpButton *)_controls[i] selectItemAtIndex:(NSInteger)v];
    else _controls[i].doubleValue = v;
    _values[i].stringValue = describe(which, v);
    // In an app's own settings, whatever still follows All Apps is dimmed.
    ((NSStackView *)_controls[i].superview).alphaValue = _app && ![_owner isOwn:which app:_app] ? 0.55 : 1;
}

- (NSMenuItem *)choice:(NSString *)title app:(NSString *)app {
    NSMenuItem *m = [[NSMenuItem alloc] initWithTitle:title action:@selector(choose:) keyEquivalent:@""];
    m.target = self;
    m.representedObject = app;
    return m;
}

- (void)refresh {
    NSMenu *menu = [NSMenu new];
    [menu addItem:[self choice:@"All Apps" app:nil]];
    NSMenuItem *current = menu.itemArray[0];
    NSArray *apps = [_owner appsWithSettings];
    if (apps.count) [menu addItem:NSMenuItem.separatorItem];
    for (NSString *app in apps) {
        NSMenuItem *m = [self choice:app_name(app) app:app];
        [menu addItem:m];
        if ([app isEqualToString:_app]) current = m;
    }
    [menu addItem:NSMenuItem.separatorItem];
    NSMenuItem *add = [[NSMenuItem alloc] initWithTitle:@"Add App…" action:@selector(add:) keyEquivalent:@""];
    add.target = self;
    [menu addItem:add];
    _apps.menu = menu;
    [_apps selectItem:current];

    for (int i = 0; i < ROW_COUNT; i++) [self refreshRow:i];
    [self refreshMotion];
    _active.hidden = !_app;
    _active.state = [_owner setting:SET_ACTIVE app:_app] > 0 ? NSControlStateValueOn : NSControlStateValueOff;
    _reset.title = _app ? @"Remove Settings for This App" : @"Reset to Defaults";
    [self fit];
}

- (void)showApp:(NSString *)app {
    if (app) [_owner addApp:app];
    _app = [app copy];
    [self refresh];
    [NSApp activateIgnoringOtherApps:YES];
    [_window makeKeyAndOrderFront:nil];
    [_owner settingsWindowChanged];
}

- (void)showState:(NSString *)text on:(BOOL)on needsPermission:(BOOL)needs {
    if (![_state.stringValue isEqualToString:text]) _state.stringValue = text;
    _power.state = on ? NSControlStateValueOn : NSControlStateValueOff;
    if (_permission.hidden == needs) {
        _permission.hidden = !needs;
        [self fit];
    }
}

- (void)changed:(NSControl *)c {
    int i = (int)c.tag;
    double v = ROWS[i].kind == CHOICE ? (double)((NSPopUpButton *)c).indexOfSelectedItem : c.doubleValue;
    if (ROWS[i].kind == SWITCH) v = ((NSSwitch *)c).state == NSControlStateValueOn;
    [_owner change:ROWS[i].which to:v app:_app];
    [self refreshRow:i];
    [self refreshMotion];
}

- (void)refreshMotion {
    _level.enabled = _setup.enabled = [_owner setting:SET_GRAVITY app:_app] == GRAVITY_TILT || [_owner setting:SET_NUDGE app:_app] > 0 ||
                                      [_owner setting:SET_SLAP app:_app] > 0 || [_owner setting:SET_SHAKE app:_app] > 0;
}

- (void)tab:(id)sender {
    (void)sender;
    for (int i = 0; i < TAB_COUNT; i++) _pages[i].hidden = i != _tabs.selectedSegment;
    [self fit];
}

- (void)choose:(NSMenuItem *)m {
    _app = [m.representedObject copy];
    [self refresh];
    [_owner settingsWindowChanged];
}

- (void)add:(id)sender {
    (void)sender;
    [self refresh];                                         // back to the current one if this is cancelled
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.directoryURL = [NSURL fileURLWithPath:@"/Applications"];
    panel.allowedContentTypes = @[UTTypeApplicationBundle];
    panel.prompt = @"Add";
    [panel beginSheetModalForWindow:_window completionHandler:^(NSModalResponse answer) {
        NSString *app = answer == NSModalResponseOK ? [NSBundle bundleWithURL:panel.URL].bundleIdentifier : nil;
        if (app) [self showApp:app];
    }];
}

- (void)windowWillClose:(NSNotification *)note {
    (void)note;
    dispatch_async(dispatch_get_main_queue(), ^{ [self->_owner settingsWindowChanged]; });
}

- (void)active:(NSButton *)b { [_owner change:SET_ACTIVE to:b.state == NSControlStateValueOn app:_app]; }
- (void)power:(id)sender { (void)sender; [_owner toggle]; }
- (void)permission:(id)sender { (void)sender; [_owner openPermission]; }
- (void)showMotion:(int)step {
    static NSString *const SAY[] = {
        [MOTION_READY] = @"All but gravity down the screen use the MacBook’s motion sensor. If the ball rolls the wrong way, set up the directions once.",
        [MOTION_LIFT_RIGHT] = @"Step 1 of 3: lift the right edge about 3 cm and hold it there.",
        [MOTION_LOWER] = @"Step 2 of 3: put it down flat again.",
        [MOTION_LIFT_BACK] = @"Step 3 of 3: lift the back edge, by the hinge, and hold it there.",
    };
    _motion.stringValue = step < 0 ? @"The motion sensor does not answer. Tilt gravity pulls down the screen instead, and flick, slap and shake do nothing."
                                   : SAY[step <= MOTION_LIFT_BACK ? step : 0];
    _motion.textColor = step > 0 ? NSColor.labelColor : NSColor.secondaryLabelColor;
    if (_window) [self fit];
}

- (void)level:(id)sender { (void)sender; [_owner setLevel]; }
- (void)setUp:(id)sender { (void)sender; [_owner setUpMotion]; }
- (void)forget:(id)sender { (void)sender; [_owner forgetButtons]; }
- (void)reset:(id)sender {
    (void)sender;
    [_owner resetApp:_app];
    _app = nil;
    [self refresh];
    [_owner settingsWindowChanged];
}
@end
