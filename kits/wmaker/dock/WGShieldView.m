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

// The icon's drawing (macos/icon/make-icon.swift) is in a 1024 square; here
// its shield is fitted into the tile, 32 high, above the label.
static const CGFloat K = 32.0 / 732.0;

static NSPoint P(CGFloat x, CGFloat y, CGFloat inset)
{
  // inset: 1 for the shield, 0.88 for the white rim inside its edge
  x = 512 + (x - 512) * inset;
  y = 512 + (y - (inset < 1 ? 505 : 512)) * inset;
  return NSMakePoint(32 + (x - 512) * K, 20 + (y - 140) * K);
}

// A quadratic curve, as the cubic NSBezierPath draws
static void quadTo(NSBezierPath *p, NSPoint from, NSPoint c, NSPoint to)
{
  [p curveToPoint:to
    controlPoint1:NSMakePoint(from.x + (c.x - from.x) * 2 / 3, from.y + (c.y - from.y) * 2 / 3)
    controlPoint2:NSMakePoint(to.x + (c.x - to.x) * 2 / 3, to.y + (c.y - to.y) * 2 / 3)];
}

- (NSBezierPath *)shieldInset:(CGFloat)scale
{
  NSBezierPath *p = [NSBezierPath bezierPath];
  [p moveToPoint:P(512, 872, scale)];
  quadTo(p, P(512, 872, scale), P(660, 872, scale), P(790, 790, scale));
  [p lineToPoint:P(790, 560, scale)];
  [p curveToPoint:P(512, 140, scale) controlPoint1:P(790, 320, scale) controlPoint2:P(650, 200, scale)];
  [p curveToPoint:P(234, 560, scale) controlPoint1:P(374, 200, scale) controlPoint2:P(234, 320, scale)];
  [p lineToPoint:P(234, 790, scale)];
  quadTo(p, P(234, 790, scale), P(364, 872, scale), P(512, 872, scale));
  [p closePath];
  return p;
}

// W over G, as in the icon; whiter while WhiteGate protects
- (void)drawLettersIn:(NSColor *)c
{
  NSBezierPath *w = [NSBezierPath bezierPath];
  [w moveToPoint:P(398, 766, 1)];
  [w lineToPoint:P(440, 572, 1)];
  [w lineToPoint:P(512, 714, 1)];
  [w lineToPoint:P(584, 572, 1)];
  [w lineToPoint:P(626, 766, 1)];
  [w setLineWidth:66 * K];
  [w setLineCapStyle:NSButtLineCapStyle];
  [w setLineJoinStyle:NSMiterLineJoinStyle];
  [w setMiterLimit:4];
  [c set];
  [w stroke];

  NSPoint g = P(512, 416, 1);
  NSBezierPath *bowl = [NSBezierPath bezierPath];
  [bowl appendBezierPathWithArcWithCenter:g radius:96 * K startAngle:38 endAngle:360 clockwise:NO];
  [bowl setLineWidth:66 * K];
  [bowl setLineCapStyle:NSButtLineCapStyle];
  [bowl stroke];
  NSPoint bar = P(520, 410, 1);
  NSRectFill(NSMakeRect(bar.x, bar.y, (96 + 33 - 8) * K, 58 * K));
}

- (void)drawRect:(NSRect)r
{
  [tile compositeToPoint:NSMakePoint(0, 0)
                fromRect:NSMakeRect(0, 0, 64, 64)
               operation:NSCompositeSourceOver];

  // The shield in the colour of the mode, its right half a little darker
  NSBezierPath *shield = [self shieldInset:1];
  [fill set];
  [shield fill];
  [self drawLettersIn:[fill blendedColorWithFraction:(check ? 0.9 : 0.45)
                                             ofColor:[NSColor whiteColor]]];
  [NSGraphicsContext saveGraphicsState];
  [shield addClip];
  [[NSColor colorWithCalibratedWhite:0 alpha:0.16] set];
  NSRectFillUsingOperation(NSMakeRect(32, 0, 32, 64), NSCompositeSourceOver);
  [NSGraphicsContext restoreGraphicsState];

  NSBezierPath *rim = [self shieldInset:0.88];
  [rim setLineWidth:1.0];
  [[NSColor colorWithCalibratedWhite:1 alpha:0.9] set];
  [rim stroke];
  [[fill shadowWithLevel:0.5] set];
  [shield setLineWidth:1.0];
  [shield stroke];

  if ([label length] > 0) {
    NSDictionary *a = [NSDictionary dictionaryWithObjectsAndKeys:
      [NSFont systemFontOfSize:9], NSFontAttributeName,
      [NSColor blackColor], NSForegroundColorAttributeName, nil];
    NSSize size = [label sizeWithAttributes:a];
    [label drawAtPoint:NSMakePoint((64 - size.width) / 2, 6) withAttributes:a];
  }
}

@end
