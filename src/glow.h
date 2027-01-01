// The soft light around the button the ball is heading for. Lives in the menu bar process, in a
// see-through window that mouse events pass straight through.
#import <Cocoa/Cocoa.h>
#include "ball.h"

NSPanel *glass_panel(void);         // see-through, above everything, ignores the mouse

@interface Glow : NSObject
- (void)show:(tb_rect)button;      // in the same top-left coordinates the mover uses
- (void)hide;
@end
