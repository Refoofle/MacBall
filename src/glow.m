#import "glow.h"
#import <QuartzCore/QuartzCore.h>

#define ROOM 14.0       // points around the button for the light to fade out in

NSPanel *glass_panel(void) {
    NSPanel *p = [[NSPanel alloc] initWithContentRect:NSMakeRect(0, 0, 10, 10)
                                        styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                          backing:NSBackingStoreBuffered defer:NO];
    p.opaque = NO;
    p.backgroundColor = NSColor.clearColor;
    p.hasShadow = NO;
    p.ignoresMouseEvents = YES;
    p.hidesOnDeactivate = NO;
    p.releasedWhenClosed = NO;
    p.level = NSPopUpMenuWindowLevel + 1;
    p.animationBehavior = NSWindowAnimationBehaviorNone;
    p.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces | NSWindowCollectionBehaviorStationary |
                                NSWindowCollectionBehaviorIgnoresCycle | NSWindowCollectionBehaviorFullScreenAuxiliary;
    p.accessibilityElement = NO;
    NSView *view = [NSView new];
    view.wantsLayer = YES;
    p.contentView = view;
    return p;
}

@implementation Glow {
    NSPanel *_panel;
    CALayer *_ring;
    unsigned _turn;     // a new light cancels the fading of the old one
}

- (void)build {
    _panel = glass_panel();
    _ring = [CALayer layer];
    _ring.borderWidth = 2;
    _ring.shadowOpacity = 1;
    _ring.shadowRadius = 6;
    _ring.shadowOffset = CGSizeZero;
    [_panel.contentView.layer addSublayer:_ring];
}

- (void)show:(tb_rect)b {
    double w = b.x1 - b.x0, h = b.y1 - b.y0;
    if (!NSScreen.screens.count || !(w > 0 && h > 0 && w < 2000 && h < 2000)) return;
    if (!_panel) [self build];
    _turn++;
    double top = NSMaxY(NSScreen.screens[0].frame);            // Cocoa counts from the bottom of the main screen
    [_panel setFrame:NSMakeRect(b.x0 - ROOM, top - b.y1 - ROOM, w + 2 * ROOM, h + 2 * ROOM) display:NO];
    NSColor *color = [NSColor.controlAccentColor colorUsingColorSpace:NSColorSpace.sRGBColorSpace] ?: NSColor.systemBlueColor;
    [CATransaction begin];
    CATransaction.disableActions = YES;
    _ring.contentsScale = _panel.backingScaleFactor;
    _ring.frame = CGRectMake(ROOM - 2, ROOM - 2, w + 4, h + 4);
    _ring.cornerRadius = fmin(8, (h + 4) / 2);
    _ring.borderColor = [color colorWithAlphaComponent:0.85].CGColor;
    _ring.backgroundColor = [color colorWithAlphaComponent:0.16].CGColor;
    _ring.shadowColor = color.CGColor;
    [CATransaction commit];
    [_panel.contentView.layer removeAllAnimations];
    _panel.alphaValue = 1;
    [_panel orderFrontRegardless];
}

- (void)hide {
    if (!_panel.visible) return;
    unsigned mine = ++_turn;
    [NSAnimationContext runAnimationGroup:^(NSAnimationContext *c) {
        c.duration = 0.3;
        self->_panel.animator.alphaValue = 0;
    } completionHandler:^{
        if (mine == self->_turn) [self->_panel orderOut:nil];
    }];
}
@end
