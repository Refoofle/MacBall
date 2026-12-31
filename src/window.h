#import <Cocoa/Cocoa.h>

@protocol SettingsWindowOwner <NSObject>
- (double)setting:(int)which;
- (void)change:(int)which to:(double)value;
- (void)resetSettings;
- (void)toggle;
- (void)openPermission;
@end

@interface SettingsWindow : NSObject
- (instancetype)initWithOwner:(id<SettingsWindowOwner>)owner shortcut:(NSString *)shortcut;
- (void)show;
- (void)showState:(NSString *)text on:(BOOL)on needsPermission:(BOOL)needs;
@end
