#import "WGShieldView.h"

@implementation WGShieldView

@synthesize fill, label, check;

- (id)initWithFrame:(NSRect)frame
{
  if ((self = [super initWithFrame:frame])) {
    tile = [[NSImage imageNamed:@"common_Tile"] retain];
    fill = [[NSColor grayColor] retain];
    label = @"";
  }
  return self;
}

- (void)dealloc
{
  [tile release];
  [fill release];
  [label release];
  [super dealloc];
}

- (BOOL)acceptsFirstMouse:(NSEvent *)event
{
  return YES;
}

// Double click: like other applications' icons, WhiteGate.app comes
// forward with its menu (the windows are opened from it)
- (void)mouseDown:(NSEvent *)event
{
  if ([event clickCount] == 2) {
    [NSApp activateIgnoringOtherApps:YES];
    [[NSApp mainMenu] display];
  }
}

- (NSBezierPath *)shieldIn:(NSRect)r
{
  // Flat top, straight sides, then curves to a point at the bottom
  NSBezierPath *p = [NSBezierPath bezierPath];
  CGFloat l = NSMinX(r), rt = NSMaxX(r), t = NSMaxY(r), b = NSMinY(r);
  CGFloat mid = NSMidX(r), side = b + NSHeight(r) * 0.45;
  [p moveToPoint:NSMakePoint(l, t)];
  [p lineToPoint:NSMakePoint(rt, t)];
  [p lineToPoint:NSMakePoint(rt, side)];
  [p curveToPoint:NSMakePoint(mid, b)
    controlPoint1:NSMakePoint(rt, side - NSHeight(r) * 0.25)
    controlPoint2:NSMakePoint(mid + NSWidth(r) * 0.25, b + NSHeight(r) * 0.08)];
  [p curveToPoint:NSMakePoint(l, side)
    controlPoint1:NSMakePoint(mid - NSWidth(r) * 0.25, b + NSHeight(r) * 0.08)
    controlPoint2:NSMakePoint(l, side - NSHeight(r) * 0.25)];
  [p closePath];
  return p;
}

- (void)drawRect:(NSRect)r
{
  [tile compositeToPoint:NSMakePoint(0, 0)
                fromRect:NSMakeRect(0, 0, 64, 64)
               operation:NSCompositeSourceOver];

  NSRect s = NSMakeRect(19, 20, 26, 32);
  NSBezierPath *shield = [self shieldIn:s];
  [fill set];
  [shield fill];
  [[fill shadowWithLevel:0.5] set];
  [shield setLineWidth:1.5];
  [shield stroke];

  if (check) {
    NSBezierPath *c = [NSBezierPath bezierPath];
    [c moveToPoint:NSMakePoint(25, 37)];
    [c lineToPoint:NSMakePoint(30, 31)];
    [c lineToPoint:NSMakePoint(39, 44)];
    [c setLineWidth:3.0];
    [[NSColor whiteColor] set];
    [c stroke];
  }

  if ([label length] > 0) {
    NSDictionary *a = [NSDictionary dictionaryWithObjectsAndKeys:
      [NSFont systemFontOfSize:9], NSFontAttributeName,
      [NSColor blackColor], NSForegroundColorAttributeName, nil];
    NSSize size = [label sizeWithAttributes:a];
    [label drawAtPoint:NSMakePoint((64 - size.width) / 2, 6) withAttributes:a];
  }
}

@end
