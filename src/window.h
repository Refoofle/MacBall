#import <Cocoa/Cocoa.h>

// An app is named by its bundle identifier; nil stands for all apps.
@protocol SettingsWindowOwner <NSObject>
- (double)setting:(int)which app:(NSString *)app;
- (BOOL)isOwn:(int)which app:(NSString *)app;           // set for this app itself, not taken from all apps
- (void)change:(int)which to:(double)value app:(NSString *)app;
- (void)resetApp:(NSString *)app;
- (NSArray<NSString *> *)appsWithSettings;
- (void)addApp:(NSString *)app;
- (void)forgetButtons;
- (void)setLevel;                                       // the laptop lies level now
- (void)setUpMotion;                                    // learn which way the motion sensor sits
- (void)settingsWindowChanged;                          // another app chosen, or the window closed
- (void)toggle;
- (void)openPermission;
@end

NSString *app_name(NSString *app);

@interface SettingsWindow : NSObject <NSWindowDelegate>
@property (nonatomic, readonly) NSString *app;          // whose settings are on screen
@property (nonatomic, readonly) BOOL visible;
- (instancetype)initWithOwner:(id<SettingsWindowOwner>)owner shortcut:(NSString *)shortcut;
- (void)showApp:(NSString *)app;
- (void)showState:(NSString *)text on:(BOOL)on needsPermission:(BOOL)needs;
- (void)showMotion:(int)step;                           // a motion_step, or -1 when the sensor does not answer
@end
