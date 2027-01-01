#import "show.h"
#import <QuartzCore/QuartzCore.h>
#import "glow.h"
#import "guard.h"

#define TAIL    0.35        // seconds of movement in the trail
#define POINTS  64
#define BALLS   18          // little ones
#define APART   0.9         // seconds before they are called back
#define HOME_BY 2.6         // seconds after which they are gone, home or not

// One screen, covered.
@interface Pane : NSObject {
@public
    NSPanel *panel;
    NSRect frame;
    CALayer *root;
    CAShapeLayer *tail, *band, *peg, *balls;
}
@end
@implementation Pane
@end

@implementation Show {
    NSMutableArray<Pane *> *_panes;
    NSTimer *_timer;
    tb_sample _points[POINTS];
    int _count;
    BOOL _trailing, _banding;
    tb_vec _anchor;
    struct { tb_vec p, v; BOOL home; } _balls[BALLS];
    double _burst, _last;                                   // when they burst, 0 for never; the last drawing
    double _busyUntil;                                      // sparks and ripples run until then
    NSColor *_color;
}

- (instancetype)init {
    if ((self = [super init]))
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(screensChanged) name:NSApplicationDidChangeScreenParametersNotification object:nil];
    return self;
}

- (void)screensChanged { [self stop]; _panes = nil; }

- (void)open {
    if (!_panes) {
        _panes = [NSMutableArray array];
        for (NSScreen *screen in NSScreen.screens) {
            Pane *p = [Pane new];
            p->frame = screen.frame;
            p->panel = glass_panel();
            [p->panel setFrame:screen.frame display:NO];
            p->root = p->panel.contentView.layer;
            p->tail = [CAShapeLayer layer];
            p->band = [CAShapeLayer layer];
            p->peg = [CAShapeLayer layer];
            p->balls = [CAShapeLayer layer];
            p->band.fillColor = NULL;
            p->band.lineCap = kCALineCapRound;
            for (CAShapeLayer *l in @[p->tail, p->band, p->peg, p->balls]) {
                l.contentsScale = screen.backingScaleFactor;
                l.actions = @{@"path": NSNull.null, @"opacity": NSNull.null, @"hidden": NSNull.null, @"lineWidth": NSNull.null,
                              @"fillColor": NSNull.null, @"strokeColor": NSNull.null, @"shadowColor": NSNull.null};
                [p->root addSublayer:l];
            }
            p->tail.shadowOpacity = 0.9f;
            p->tail.shadowRadius = 6;
            p->tail.shadowOffset = CGSizeZero;
            [_panes addObject:p];
        }
    }
    _color = [NSColor.controlAccentColor colorUsingColorSpace:NSColorSpace.sRGBColorSpace] ?: NSColor.systemBlueColor;
    for (Pane *p in _panes) {
        p->tail.fillColor = p->tail.shadowColor = p->band.strokeColor = p->peg.fillColor = p->balls.fillColor = _color.CGColor;
        if (!p->panel.visible) [p->panel orderFrontRegardless];
    }
    if (!_timer) {
        _timer = [NSTimer timerWithTimeInterval:1 / 90.0 target:self selector:@selector(draw) userInfo:nil repeats:YES];
        [NSRunLoop.mainRunLoop addTimer:_timer forMode:NSRunLoopCommonModes];
    }
}

- (void)stop {
    _trailing = _banding = NO;
    _count = 0;
    _busyUntil = _burst = 0;
    [_timer invalidate];
    _timer = nil;
    for (Pane *p in _panes) {
        p->tail.path = p->band.path = p->peg.path = p->balls.path = NULL;
        [p->panel orderOut:nil];
    }
}

// From the mover's coordinates, counted from the top left, to this pane's.
static CGPoint local(Pane *p, tb_vec v) {
    return CGPointMake(v.x - p->frame.origin.x, NSMaxY(NSScreen.screens.firstObject.frame) - v.y - p->frame.origin.y);
}

static tb_vec pointer(void) {
    CGEventRef e = CGEventCreate(NULL);
    if (!e) return (tb_vec){0, 0};
    CGPoint p = CGEventGetLocation(e);
    CFRelease(e);
    return (tb_vec){p.x, p.y};
}

- (void)draw {
    double t = guard_now();
    tb_vec at = pointer();
    if (_trailing) {
        if (_count && hypot(at.x - _points[_count - 1].p.x, at.y - _points[_count - 1].p.y) > 300) _count = 0;   // through the hole
        if (_count == POINTS) memmove(_points, _points + 1, sizeof *_points * (size_t)--_count);
        _points[_count++] = (tb_sample){t, at};
    }
    int old = 0;
    while (old < _count && t - _points[old].t > TAIL) old++;
    _count -= old;
    memmove(_points, _points + old, sizeof *_points * (size_t)_count);
    if (!_trailing && !_banding && !_count && !_burst && t > _busyUntil) { [self stop]; return; }

    if (_burst) [self moveBalls:t to:at];
    _last = t;
    double length = 0;
    for (int i = 1; i < _count; i++) length += hypot(_points[i].p.x - _points[i - 1].p.x, _points[i].p.y - _points[i - 1].p.y);
    double fast = fmin(1, length / TAIL / 1800);
    for (Pane *p in _panes) {
        CGMutablePathRef path = CGPathCreateMutable();
        if (length > 4) {
            // A drop shape: wide at the pointer, running out to a point.
            CGPoint left[POINTS], right[POINTS];
            for (int i = 0; i < _count; i++) {
                int a = i > 0 ? i - 1 : 0, b = i + 1 < _count ? i + 1 : i;
                double dx = _points[b].p.x - _points[a].p.x, dy = _points[b].p.y - _points[a].p.y, d = fmax(hypot(dx, dy), 1e-6);
                double w = (3 + 5 * fast) * i / (_count - 1);
                CGPoint c = local(p, _points[i].p);
                left[i] = CGPointMake(c.x + dy / d * w, c.y + dx / d * w);
                right[i] = CGPointMake(c.x - dy / d * w, c.y - dx / d * w);
            }
            CGPathMoveToPoint(path, NULL, left[0].x, left[0].y);
            for (int i = 1; i < _count; i++) CGPathAddLineToPoint(path, NULL, left[i].x, left[i].y);
            for (int i = _count - 1; i >= 0; i--) CGPathAddLineToPoint(path, NULL, right[i].x, right[i].y);
            CGPathCloseSubpath(path);
        }
        p->tail.path = path;
        p->tail.opacity = (float)(0.25 + 0.6 * fast);
        CGPathRelease(path);
        if (_banding) {
            double d = hypot(at.x - _anchor.x, at.y - _anchor.y);
            CGPoint a = local(p, _anchor), b = local(p, at);
            CGMutablePathRef line = CGPathCreateMutable();
            CGPathMoveToPoint(line, NULL, a.x, a.y);
            CGPathAddLineToPoint(line, NULL, b.x, b.y);
            p->band.lineWidth = fmax(1.5, 6 - d / 60);          // thinner as it stretches
            p->band.path = line;
            CGPathRelease(line);
            CGPathRef dot = CGPathCreateWithEllipseInRect(CGRectMake(a.x - 5, a.y - 5, 10, 10), NULL);
            p->peg.path = dot;
            CGPathRelease(dot);
        } else p->band.path = p->peg.path = NULL;
    }
}

// They fly apart and bounce off the screen edges, then are pulled back to the pointer.
- (void)moveBalls:(double)t to:(tb_vec)home {
    double dt = fmin(fmax(t - _last, 0), 0.05), age = t - _burst;
    int out = 0;
    CGRect all = CGRectNull, own = CGRectNull;
    CGDirectDisplayID id;
    uint32_t n = 0;
    if (CGGetDisplaysWithPoint(CGPointMake(home.x, home.y), 1, &id, &n) == kCGErrorSuccess && n) own = CGDisplayBounds(id);
    all = CGRectIsNull(own) ? CGDisplayBounds(CGMainDisplayID()) : own;
    for (int i = 0; i < BALLS; i++) {
        if (_balls[i].home) continue;
        tb_vec *p = &_balls[i].p, *v = &_balls[i].v;
        double x = home.x - p->x, y = home.y - p->y, d = hypot(x, y);
        if (age > APART) {
            double pull = 2500 + 9000 * (age - APART), slow = exp(-6 * dt);
            v->x = v->x * slow + (d > 0 ? x / d : 0) * pull * dt;
            v->y = v->y * slow + (d > 0 ? y / d : 0) * pull * dt;
            if (d < 14 || d < hypot(v->x, v->y) * dt) { _balls[i].home = YES; continue; }
        } else {
            double slow = exp(-1.8 * dt);
            v->x *= slow;
            v->y = v->y * slow + 500 * dt;
        }
        p->x += v->x * dt;
        p->y += v->y * dt;
        if (p->x < CGRectGetMinX(all) + 5 || p->x > CGRectGetMaxX(all) - 5) { v->x *= -0.8; p->x = fmin(fmax(p->x, CGRectGetMinX(all) + 5), CGRectGetMaxX(all) - 5); }
        if (p->y < CGRectGetMinY(all) + 5 || p->y > CGRectGetMaxY(all) - 5) { v->y *= -0.8; p->y = fmin(fmax(p->y, CGRectGetMinY(all) + 5), CGRectGetMaxY(all) - 5); }
        out++;
    }
    if (!out || age > HOME_BY) {
        _burst = 0;
        for (Pane *p in _panes) { p->balls.path = NULL; [self rippleAt:home size:26 on:p]; }
        return;
    }
    for (Pane *p in _panes) {
        CGMutablePathRef path = CGPathCreateMutable();
        for (int i = 0; i < BALLS; i++) {
            if (_balls[i].home) continue;
            CGPoint c = local(p, _balls[i].p);
            double r = 3 + i % 4;
            CGPathAddEllipseInRect(path, NULL, CGRectMake(c.x - r, c.y - r, 2 * r, 2 * r));
        }
        p->balls.path = path;
        CGPathRelease(path);
    }
}

- (void)scatter {
    [self open];
    tb_vec at = pointer();
    for (int i = 0; i < BALLS; i++) {
        double a = 2 * M_PI * (i + arc4random_uniform(1000) / 1000.0) / BALLS, s = 400 + arc4random_uniform(1100);
        _balls[i].p = at;
        _balls[i].v = (tb_vec){cos(a) * s, sin(a) * s};
        _balls[i].home = NO;
    }
    _burst = _last = guard_now();
    for (Pane *p in _panes) [self rippleAt:at size:40 on:p];
}

- (void)rippleAt:(tb_vec)at {
    [self open];
    for (Pane *p in _panes) [self rippleAt:at size:24 on:p];
}

- (void)trail:(BOOL)on {
    _trailing = on;
    if (!on) return;
    _count = 0;
    [self open];
}

- (void)bandFrom:(tb_vec)anchor { _anchor = anchor; _banding = YES; [self open]; }
- (void)bandOff { _banding = NO; }

- (void)animate:(CALayer *)l on:(Pane *)p seconds:(double)seconds with:(NSArray<CABasicAnimation *> *)parts {
    CAAnimationGroup *g = [CAAnimationGroup animation];
    g.animations = parts;
    g.duration = seconds;
    g.timingFunction = [CAMediaTimingFunction functionWithName:kCAMediaTimingFunctionEaseOut];
    l.opacity = 0;                                              // what remains once the animation is over
    [CATransaction begin];
    CATransaction.completionBlock = ^{ [l removeFromSuperlayer]; };
    [p->root addSublayer:l];
    [l addAnimation:g forKey:nil];
    [CATransaction commit];
    _busyUntil = fmax(_busyUntil, guard_now() + seconds + 0.1);
}

static CABasicAnimation *from_to(NSString *key, id from, id to) {
    CABasicAnimation *a = [CABasicAnimation animationWithKeyPath:key];
    a.fromValue = from;
    a.toValue = to;
    return a;
}

- (void)rippleAt:(tb_vec)at size:(double)size on:(Pane *)p {
    CAShapeLayer *ring = [CAShapeLayer layer];
    CGPathRef circle = CGPathCreateWithEllipseInRect(CGRectMake(-size, -size, 2 * size, 2 * size), NULL);
    ring.path = circle;
    CGPathRelease(circle);
    ring.position = local(p, at);
    ring.fillColor = NULL;
    ring.strokeColor = _color.CGColor;
    ring.lineWidth = 2.5;
    [self animate:ring on:p seconds:0.45 with:@[from_to(@"transform.scale", @0.1, @1), from_to(@"opacity", @0.9, @0)]];
}

- (void)hitAt:(tb_vec)at away:(tb_vec)dir speed:(double)speed {
    double hard = fmin(1, speed / 2500);
    if (!(hard > 0)) return;
    [self open];
    int sparks = 4 + (int)(10 * hard);
    for (Pane *p in _panes) {
        [self rippleAt:at size:14 + 34 * hard on:p];
        CGPoint c = local(p, at);
        double out = atan2(-dir.y, dir.x);                      // upwards is positive here
        for (int i = 0; i < sparks; i++) {
            double a = out + (arc4random_uniform(1000) / 1000.0 - 0.5) * 2.6, far = (20 + 70 * hard) * (0.4 + arc4random_uniform(600) / 1000.0);
            CALayer *s = [CALayer layer];
            s.bounds = CGRectMake(0, 0, 4, 4);
            s.cornerRadius = 2;
            s.backgroundColor = (i % 3 ? NSColor.systemOrangeColor : NSColor.systemYellowColor).CGColor;
            CGPoint end = CGPointMake(c.x + cos(a) * far, c.y + sin(a) * far);
            s.position = end;
            [self animate:s on:p seconds:0.3 + 0.25 * hard with:@[from_to(@"position", [NSValue valueWithPoint:c], [NSValue valueWithPoint:end]),
                                                                  from_to(@"opacity", @1, @0)]];
        }
    }
}

- (void)warpFrom:(tb_vec)from to:(tb_vec)to {
    [self open];
    _count = 0;
    for (Pane *p in _panes) {
        [self rippleAt:from size:50 on:p];
        [self rippleAt:to size:60 on:p];
    }
}
@end
