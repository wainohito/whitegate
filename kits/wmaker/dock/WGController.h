// WhiteGate.app: shows WhiteGate's state in the Dock and offers its modes
// and windows in the application menu.  whitegated (root) does the work;
// the windows are WhiteGate's own (whitegate --show PAGE).
#import <AppKit/AppKit.h>

@class WGShieldView;

@interface WGController : NSObject
{
  WGShieldView *shield;
  NSDictionary *status;   // last GetStatus, nil: whitegated not running
  NSTimer *timer;
}
- (void)refresh:(NSTimer *)t;
- (void)showApps:(id)sender;
@end
