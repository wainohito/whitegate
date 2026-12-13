/* WhiteGate.gsmenuextra: WhiteGate in Gershwin's menu bar (gershwin-
 * components Menu, GSMenuExtra.h): a shield in the bar's text colour,
 * dimmed while whitegated is not running. Its menu says what WhiteGate is
 * doing and how many programs are connected now, and opens WhiteGate and
 * Olaireky. */
#import <AppKit/AppKit.h>
#import "Daemon.h"

/* What is used of Menu's GSMenuExtra.h and GSMenuExtraContext.h (the
 * runtime matches protocols by name). */
@protocol WGMenuExtraContext <NSObject>
- (void)invalidatePresentation;
@end

@protocol GSMenuExtra <NSObject>
- (NSMenu *)menu;
- (NSImage *)image;
- (NSString *)title;
@end

static const NSTimeInterval EVERY = 60;

static NSString *T(NSString *en, NSString *ja)
{
  static int japanese = -1;
  if (japanese < 0) {
    NSArray *langs = [[NSUserDefaults standardUserDefaults] stringArrayForKey:@"NSLanguages"];
    NSString *first = [langs count] ? langs[0] : nil;
    NSString *env = [[[NSProcessInfo processInfo] environment] objectForKey:@"LANG"];
    japanese = [first hasPrefix:@"Japanese"] || [first hasPrefix:@"ja"] || (!first && [env hasPrefix:@"ja"]);
  }
  return japanese ? ja : en;
}

@interface WGMenuExtra : NSObject <GSMenuExtra, DaemonClient>
@end

@implementation WGMenuExtra {
  id<WGMenuExtraContext> context;
  Daemon *daemon;
  NSTimer *timer;
  NSString *state, *now;
  BOOL running;
}

- (void)setContext:(id)c
{
  context = c;
}

- (BOOL)enabledByDefault
{
  return YES;
}

- (void)menuExtraDidLoad
{
  daemon = [[Daemon alloc] initWithClient:self];
  [self ask:nil];
  timer = [NSTimer scheduledTimerWithTimeInterval:EVERY target:self selector:@selector(ask:) userInfo:nil repeats:YES];
}

- (void)menuExtraWillUnload
{
  [timer invalidate];
  timer = nil;
}

- (void)menuExtraWillOpenMenu
{
  [self ask:nil];
}

- (void)ask:(id)sender
{
  if (!daemon) /* a Menu that does not say it loaded us */
    [self menuExtraDidLoad];
  else
    [daemon ask:@[ @"GetStatus", @"GetConnections" ]];
}

- (void)daemonAnswered:(NSDictionary *)a problem:(NSString *)problem detail:(NSString *)detail
{
  BOOL was = running;
  running = problem == nil;
  if (!running) {
    state = [problem isEqual:@"missing"]
              ? T(@"WhiteGate: its service is not installed", @"WhiteGate：サービスがインストールされていません")
              : T(@"WhiteGate: its service is not running", @"WhiteGate：サービスが動いていません");
    now = T(@"Nothing is being recorded", @"記録は止まっています");
  } else {
    NSDictionary *st = a[@"GetStatus"];
    BOOL off = [st isKindOfClass:[NSDictionary class]] && [st[@"mode"] isEqual:@"off"];
    state = off ? T(@"WhiteGate: off", @"WhiteGate：オフ") : T(@"WhiteGate: recording", @"WhiteGate：記録中");
    NSMutableSet *apps = [NSMutableSet set];
    id conns = a[@"GetConnections"];
    if ([conns isKindOfClass:[NSArray class]])
      for (NSDictionary *c in conns)
        if ([c isKindOfClass:[NSDictionary class]] && c[@"app"])
          [apps addObject:c[@"app"]];
    now = [NSString stringWithFormat:T(@"Programs connected now: %lu", @"いま通信しているプログラム：%lu"),
                                     (unsigned long)[apps count]];
  }
  if (was != running)
    [context invalidatePresentation];
}

- (NSString *)title
{
  return @"";
}

/* A shield, WhiteGate's mark, drawn in the bar's text colour. */
- (NSImage *)image
{
  static NSImage *images[2];
  NSImage *image = images[running];
  if (image)
    return image;
  NSSize size = NSMakeSize(15, 16);
  image = [[NSImage alloc] initWithSize:size];
  [image lockFocus];
  NSBezierPath *p = [NSBezierPath bezierPath];
  /* GNUstep draws with y going up. */
  [p moveToPoint:NSMakePoint(7.5, 15.5)];
  [p curveToPoint:NSMakePoint(1, 13) controlPoint1:NSMakePoint(5.5, 14) controlPoint2:NSMakePoint(3, 13.3)];
  [p lineToPoint:NSMakePoint(1, 8.5)];
  [p curveToPoint:NSMakePoint(7.5, 0.5) controlPoint1:NSMakePoint(1, 4.5) controlPoint2:NSMakePoint(4, 2)];
  [p curveToPoint:NSMakePoint(14, 8.5) controlPoint1:NSMakePoint(11, 2) controlPoint2:NSMakePoint(14, 4.5)];
  [p lineToPoint:NSMakePoint(14, 13)];
  [p curveToPoint:NSMakePoint(7.5, 15.5) controlPoint1:NSMakePoint(12, 13.3) controlPoint2:NSMakePoint(9.5, 14)];
  [p closePath];
  [[[NSColor controlTextColor] colorWithAlphaComponent:running ? 0.85 : 0.35] set];
  [p fill];
  /* The gate: a white bar across. */
  [[NSColor whiteColor] set];
  NSRectFill(NSMakeRect(4, 7, 7, 2));
  [image unlockFocus];
  images[running] = image;
  return image;
}

- (NSMenuItem *)add:(NSString *)title action:(SEL)action to:(NSMenu *)menu
{
  NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:title action:action keyEquivalent:@""];
  if (action)
    [item setTarget:self];
  else
    [item setEnabled:NO];
  [menu addItem:item];
  return item;
}

/* A new menu each time: Menu puts each one it is given into its bar, and
 * a menu already in one can't be put in again. */
- (NSMenu *)menu
{
  NSMenu *menu = [[NSMenu alloc] initWithTitle:@"WhiteGate"];
  [menu setAutoenablesItems:NO];
  [self add:state ?: @"WhiteGate" action:NULL to:menu];
  [self add:now ?: T(@"Asking whitegated...", @"whitegated に問い合わせています…") action:NULL to:menu];
  [menu addItem:[NSMenuItem separatorItem]];
  [self add:T(@"Open WhiteGate...", @"WhiteGate を開く…") action:@selector(openWhiteGate:) to:menu];
  if ([self pathOf:@"Olaireky"])
    [self add:T(@"Open Olaireky...", @"Olaireky を開く…") action:@selector(openOlaireky:) to:menu];
  return menu;
}

/* Where the application is, looked for in the Applications folders (the
 * workspace's list of applications may not have it yet). */
- (NSString *)pathOf:(NSString *)name
{
  NSFileManager *fm = [NSFileManager defaultManager];
  NSString *app = [name stringByAppendingPathExtension:@"app"];
  for (NSString *dir in NSSearchPathForDirectoriesInDomains(NSApplicationDirectory, NSAllDomainsMask, YES)) {
    NSString *p = [dir stringByAppendingPathComponent:app];
    if ([fm fileExistsAtPath:p])
      return p;
  }
  return [[NSWorkspace sharedWorkspace] fullPathForApplication:name];
}

- (void)open:(NSString *)name
{
  NSString *p = [self pathOf:name];
  if (!p || ![[NSWorkspace sharedWorkspace] launchApplication:p])
    NSLog(@"WhiteGate menu extra: can't open %@", name);
}

- (void)openWhiteGate:(id)sender
{
  [self open:@"WhiteGate"];
}

- (void)openOlaireky:(id)sender
{
  [self open:@"Olaireky"];
}

@end
