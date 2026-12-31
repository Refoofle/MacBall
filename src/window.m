#import "window.h"
#import "settings.h"

typedef struct { int which; const char *section, *label, *help; } row;
static const row ROWS[] = {
    {SET_SPEED, "Ball", "Flick speed", "How fast the pointer leaves your finger"},
    {SET_ROLL, NULL, "Roll length", "How long the ball keeps rolling"},
    {SET_SENSITIVITY, NULL, "Flick sensitivity", "Higher rolls on gentler flicks; lower avoids accidental rolls"},
    {SET_HAPTICS, "Clicks", "Haptic strength", "How hard the trackpad taps your finger"},
    {SET_VOLUME, NULL, "Click volume", "Loudness of the click sound"},
    {SET_PITCH, NULL, "Click pitch", "From a dull knock to a sharp tick"},
    {SET_SPACING, NULL, "Click distance", "How far the ball turns between clicks"},
    {SET_MAGNET, "Advanced", "Button magnet", "Changes the friction a little so the ball stops on a nearby button or link"},
};
enum { ROW_COUNT = sizeof ROWS / sizeof *ROWS };

static NSString *describe(int which, double v) {
    if (which == SET_HAPTICS) return v < 1 ? @"Off" : [NSString stringWithFormat:@"%.0f of 6", v];
    if ((which == SET_VOLUME || which == SET_MAGNET) && v < 0.005) return @"Off";
    if (which == SET_SPACING) return [NSString stringWithFormat:@"%.0f pt", v];
    return [NSString stringWithFormat:@"%.0f%%", v * 100];
}

@implementation SettingsWindow {
    __weak id<SettingsWindowOwner> _owner;
    NSWindow *_window;
    NSSwitch *_power;
    NSTextField *_state;
    NSButton *_permission;
    NSSlider *_sliders[ROW_COUNT];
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

    NSStackView *body = [NSStackView stackViewWithViews:@[header, _permission]];
    body.orientation = NSUserInterfaceLayoutOrientationVertical;
    body.alignment = NSLayoutAttributeLeading;
    body.spacing = 12;
    body.edgeInsets = NSEdgeInsetsMake(20, 24, 20, 24);
    [header.widthAnchor constraintEqualToConstant:432].active = YES;

    for (int i = 0; i < ROW_COUNT; i++) {
        row r = ROWS[i];
        if (r.section) {
            NSTextField *title = [NSTextField labelWithString:@(r.section)];
            title.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
            [body setCustomSpacing:22 afterView:body.arrangedSubviews.lastObject];
            [body addArrangedSubview:title];
        }
        NSTextField *label = [NSTextField labelWithString:@(r.label)];
        NSSlider *s = [NSSlider sliderWithValue:SET_RANGE[r.which].def minValue:SET_RANGE[r.which].min
                                       maxValue:SET_RANGE[r.which].max target:self action:@selector(slide:)];
        s.tag = i;
        s.continuous = YES;
        s.toolTip = label.toolTip = @(r.help);
        s.accessibilityLabel = @(r.label);
        if (r.which == SET_HAPTICS) {
            s.numberOfTickMarks = 7;
            s.allowsTickMarkValuesOnly = YES;
        }
        NSTextField *value = [NSTextField labelWithString:@""];
        value.alignment = NSTextAlignmentRight;
        value.font = [NSFont monospacedDigitSystemFontOfSize:13 weight:NSFontWeightRegular];
        value.textColor = NSColor.secondaryLabelColor;
        [label.widthAnchor constraintEqualToConstant:124].active = YES;
        [s.widthAnchor constraintEqualToConstant:230].active = YES;
        [value.widthAnchor constraintEqualToConstant:58].active = YES;
        NSStackView *line = [NSStackView stackViewWithViews:@[label, s, value]];
        line.spacing = 10;
        [body addArrangedSubview:line];
        _sliders[i] = s;
        _values[i] = value;
    }

    NSButton *reset = [NSButton buttonWithTitle:@"Reset to Defaults" target:self action:@selector(reset:)];
    [body setCustomSpacing:22 afterView:body.arrangedSubviews.lastObject];
    [body addArrangedSubview:reset];

    _window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 480, 440)
                                          styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                            backing:NSBackingStoreBuffered defer:YES];
    _window.title = @"Trackball Settings";
    _window.releasedWhenClosed = NO;
    _window.contentView = body;
    [_window setContentSize:body.fittingSize];
    [_window center];
    [self refresh];
    return self;
}

- (void)refresh {
    for (int i = 0; i < ROW_COUNT; i++) {
        double v = [_owner setting:ROWS[i].which];
        _sliders[i].doubleValue = v;
        _values[i].stringValue = describe(ROWS[i].which, v);
    }
}

- (void)show {
    [self refresh];
    [NSApp activateIgnoringOtherApps:YES];
    [_window makeKeyAndOrderFront:nil];
}

- (void)showState:(NSString *)text on:(BOOL)on needsPermission:(BOOL)needs {
    if (![_state.stringValue isEqualToString:text]) _state.stringValue = text;
    _power.state = on ? NSControlStateValueOn : NSControlStateValueOff;
    if (_permission.hidden == needs) {
        _permission.hidden = !needs;
        [_window setContentSize:_window.contentView.fittingSize];
    }
}

- (void)slide:(NSSlider *)s {
    int which = ROWS[s.tag].which;
    [_owner change:which to:s.doubleValue];
    _values[s.tag].stringValue = describe(which, [_owner setting:which]);
}

- (void)power:(id)sender { (void)sender; [_owner toggle]; }
- (void)permission:(id)sender { (void)sender; [_owner openPermission]; }
- (void)reset:(id)sender { (void)sender; [_owner resetSettings]; [self refresh]; }
@end
