// WhiteGate.app: the Dock icon, a shield in the colour of WhiteGate's state
// with a word under it.
#import <AppKit/AppKit.h>

@interface WGShieldView : NSView
{
  NSImage *tile;
  NSColor *fill;
  NSString *label;
  BOOL check;
}
@property (nonatomic, retain) NSColor *fill;   // shield colour
@property (nonatomic, copy) NSString *label;   // word under the shield
@property (nonatomic, assign) BOOL check;      // a check mark (protecting)
@end
