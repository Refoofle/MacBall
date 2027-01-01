// The comet trail, impacts, rubber band and black hole ripples. Like the glow, all of it is drawn
// in the menu bar process, in see-through windows that mouse events pass straight through.
#import <Cocoa/Cocoa.h>
#include "ball.h"

@interface Show : NSObject
- (void)trail:(BOOL)on;                                     // follows the pointer while on
- (void)hitAt:(tb_vec)at away:(tb_vec)dir speed:(double)speed;
- (void)bandFrom:(tb_vec)anchor;
- (void)bandOff;
- (void)warpFrom:(tb_vec)from to:(tb_vec)to;
- (void)rippleAt:(tb_vec)at;                                // where a slap froze the ball
- (void)scatter;                                            // the pointer bursts into little balls, which come back
- (void)stop;
@end
