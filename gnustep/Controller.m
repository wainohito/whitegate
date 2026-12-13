/* WhiteGate's window: the apps and the system's programs that used the
 * network, with where each connected; the connections now; and who waits
 * for connections from outside. The tabs are those of the macOS and Linux
 * windows. */
#import "Controller.h"
#import "ListPane.h"
#import "Words.h"

static const NSTimeInterval EVERY = 5;

static NSTextField *Label(NSRect r, NSString *text)
{
  NSTextField *t = [[NSTextField alloc] initWithFrame:r];
  [t setStringValue:text ?: @""];
  [t setEditable:NO];
  [t setSelectable:NO];
  [t setBezeled:NO];
  [t setDrawsBackground:NO];
  return t;
}

static NSString *Str(id v)
{
  return [v isKindOfClass:[NSString class]] ? v : nil;
}

static long long Num(id v)
{
  return [Words num:v];
}

/* The programs of the record, newest first: each with what it is and the
 * places it connected to. */
static NSArray *Programs(NSArray *log)
{
  NSMutableDictionary *by = [NSMutableDictionary dictionary];
  NSMutableArray *order = [NSMutableArray array];
  for (NSDictionary *e in log) {
    if (![e isKindOfClass:[NSDictionary class]] || !Str(e[@"app"]))
      continue;
    NSString *key = [NSString stringWithFormat:@"%@|%@", e[@"app"], e[@"uid"] ?: @"-"];
    NSMutableDictionary *p = by[key];
    if (!p) {
      p = [e mutableCopy];
      p[@"key"] = key;
      p[@"entries"] = [NSMutableArray array];
      p[@"last"] = @0;
      by[key] = p;
      [order addObject:p];
    }
    [p[@"entries"] addObject:e];
    if (Num(e[@"last"]) > Num(p[@"last"]))
      p[@"last"] = e[@"last"];
  }
  NSComparator newest = ^NSComparisonResult(id a, id b) {
    long long x = Num(a[@"last"]), y = Num(b[@"last"]);
    return x > y ? NSOrderedAscending : x < y ? NSOrderedDescending : NSOrderedSame;
  };
  for (NSMutableDictionary *p in order)
    p[@"entries"] = [p[@"entries"] sortedArrayUsingComparator:newest];
  return [order sortedArrayUsingComparator:newest];
}

@interface ProgramsTab : NSObject
@property (readonly) NSView *view;
@property (readonly) ListPane *list, *places;
- (instancetype)initWithFrame:(NSRect)frame system:(BOOL)system;
- (void)show:(NSArray *)programs;
@end

@implementation ProgramsTab {
  BOOL system;
  NSArray *programs;
  NSView *detail;
  NSImageView *icon;
  NSTextField *title, *exe, *runs, *heading, *none;
}

- (instancetype)initWithFrame:(NSRect)frame system:(BOOL)sys
{
  if (!(self = [super init]))
    return nil;
  system = sys;
  NSSplitView *split = [[NSSplitView alloc] initWithFrame:frame];
  [split setVertical:YES];
  [split setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
  _view = split;
  const CGFloat W = frame.size.width, H = frame.size.height, L = 330;

  _list = [[ListPane alloc] initWithFrame:NSMakeRect(0, 0, L, H)
                                  columns:@[ @[ @"icon", @"", @22 ],
                                             @[ @"name", sys ? T(@"Program", @"プログラム") : T(@"App", @"アプリ"), @190 ],
                                             @[ @"last", T(@"Last", @"最後"), @100 ] ]
                                 autosave:sys ? @"WGSystemList" : @"WGAppList"];
  [_list setTarget:self];
  [_list setAction:@selector(chose:)];
  [split addSubview:[_list view]];

  detail = [[NSView alloc] initWithFrame:NSMakeRect(L + 8, 0, W - L - 8, H)];
  [detail setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
  const CGFloat DW = W - L - 8;
  icon = [[NSImageView alloc] initWithFrame:NSMakeRect(12, H - 62, 48, 48)];
  [icon setImageScaling:NSImageScaleProportionallyUpOrDown];
  [icon setAutoresizingMask:NSViewMinYMargin];
  [detail addSubview:icon];
  title = Label(NSMakeRect(70, H - 40, DW - 80, 26), @"");
  [title setFont:[NSFont boldSystemFontOfSize:17]];
  exe = Label(NSMakeRect(70, H - 62, DW - 80, 20), @"");
  runs = Label(NSMakeRect(12, H - 92, DW - 24, 20), @"");
  heading = Label(NSMakeRect(12, H - 120, DW - 24, 20), T(@"Where it connected", @"通信先"));
  [heading setFont:[NSFont boldSystemFontOfSize:0]];
  for (NSTextField *t in @[ title, exe, runs, heading ]) {
    [t setAutoresizingMask:NSViewWidthSizable | NSViewMinYMargin];
    [detail addSubview:t];
  }
  [exe setSelectable:YES];
  _places = [[ListPane alloc] initWithFrame:NSMakeRect(12, 10, DW - 24, H - 136)
                                    columns:@[ @[ @"icon", @"", @22 ], @[ @"place", T(@"Place", @"場所"), @100 ],
                                               @[ @"other", T(@"Other end", @"相手"), @180 ],
                                               @[ @"port", T(@"Port", @"ポート"), @160 ],
                                               @[ @"count", T(@"Times", @"回数"), @44 ],
                                               @[ @"last", T(@"Last", @"最後"), @96 ] ]
                                   autosave:@"WGPlaces"];
  [detail addSubview:[_places view]];
  none = Label(NSMakeRect(20, H / 2 - 20, DW - 40, 40),
               sys ? T(@"Choose a program of the system.", @"OS のプログラムを選んでください。")
                   : T(@"Choose an app.", @"アプリを選んでください。"));
  [none setAlignment:NSCenterTextAlignment];
  [none setTextColor:[NSColor darkGrayColor]];
  [none setAutoresizingMask:NSViewWidthSizable | NSViewMinYMargin | NSViewMaxYMargin];
  [detail addSubview:none];
  [split addSubview:detail];
  [split adjustSubviews];
  [[_list view] setFrameSize:NSMakeSize(L, H)];
  [detail setFrameSize:NSMakeSize(W - L - [split dividerThickness], H)];
  [self chose:nil];
  return self;
}

- (void)show:(NSArray *)all
{
  NSMutableArray *mine = [NSMutableArray array], *rows = [NSMutableArray array];
  for (NSDictionary *p in all) {
    BOOL app = [p[@"kind"] isEqual:@"app"];
    if (app == system)
      continue;
    [mine addObject:p];
    [rows addObject:@{ @"key" : p[@"key"], @"icon" : [Words programIcon:p] ?: [NSNull null],
                       @"name" : [Words name:p], @"last" : [Words when:Num(p[@"last"])] }];
  }
  programs = mine;
  [_list setRows:rows];
  [self chose:nil];
}

- (void)chose:(id)sender
{
  NSString *key = [_list chosen][@"key"];
  NSDictionary *p = nil;
  for (NSDictionary *q in programs)
    if ([q[@"key"] isEqual:key])
      p = q;
  for (NSView *v in @[ icon, title, exe, runs, heading, [_places view] ])
    [v setHidden:p == nil];
  [none setHidden:p != nil];
  if (!p) {
    [_places setRows:@[]];
    return;
  }
  NSString *file = Str(p[@"exe"]);
  NSImage *generic = [file hasPrefix:@"/"] ? [[NSWorkspace sharedWorkspace] iconForFile:file] : nil;
  [icon setImage:[Words programIcon:p size:48] ?: generic];
  [title setStringValue:[Words name:p]];
  [exe setStringValue:Str(p[@"exe"]) ?: Str(p[@"app"]) ?: @""];
  [runs setStringValue:[NSString stringWithFormat:@"%@: %@", T(@"Runs as", @"動かしているユーザー"),
                                                  [Words runsAs:p[@"uid"]]]];
  NSMutableArray *rows = [NSMutableArray array];
  for (NSDictionary *e in p[@"entries"]) {
    NSString *place = [Words placeOf:e];
    BOOL in = [e[@"dir"] isEqual:@"in"];
    NSString *other = [(in ? @"← " : @"→ ") stringByAppendingString:[Words other:e]];
    [rows addObject:@{ @"key" : [NSString stringWithFormat:@"%@|%@|%@|%@", e[@"dir"], e[@"ip"], e[@"port"], e[@"proto"]],
                       @"icon" : [Words placeIcon:place], @"place" : [Words place:place], @"other" : other,
                       @"port" : [Words port:Num(e[@"port"]) proto:Str(e[@"proto"])],
                       @"count" : [NSString stringWithFormat:@"%lld", Num(e[@"count"])],
                       @"last" : [Words when:Num(e[@"last"])] }];
  }
  [_places setRows:rows];
}

@end

@interface Controller ()
- (NSString *)acceptOf:(NSDictionary *)l;
- (BOOL)alwaysOpen:(NSDictionary *)l;
- (void)showInbound;
- (void)listenerChosen:(id)sender;
@end

@implementation Controller {
  NSWindow *window;
  NSTabView *tabs;
  ProgramsTab *apps, *system;
  ListPane *now, *listening;
  NSTextField *status, *reachNote;
  /* Who may connect from outside (pf): GetInbound's answer, the line above
   * the list with its button, and the choice for the chosen program. */
  NSDictionary *inbound;
  NSTextField *inboundText, *acceptLabel, *said;
  NSButton *inboundButton;
  NSPopUpButton *acceptPopup;
  Daemon *daemon;
  NSTimer *timer;
}

- (void)applicationDidFinishLaunching:(NSNotification *)n
{
  daemon = [[Daemon alloc] initWithClient:self];
  [self buildMenu];
  [self buildWindow];
  [window makeKeyAndOrderFront:nil];
  [self refresh:nil];
  timer = [NSTimer scheduledTimerWithTimeInterval:EVERY target:self selector:@selector(refresh:) userInfo:nil repeats:YES];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app
{
  return YES;
}

- (void)buildMenu
{
  NSMenu *m = [[NSMenu alloc] initWithTitle:@"WhiteGate"];
  NSMenu *info = [[NSMenu alloc] initWithTitle:T(@"Info", @"情報")];
  [info addItemWithTitle:T(@"Info Panel...", @"情報パネル…") action:@selector(orderFrontStandardInfoPanel:) keyEquivalent:@""];
  [[m addItemWithTitle:T(@"Info", @"情報") action:NULL keyEquivalent:@""] setSubmenu:info];
  [[m addItemWithTitle:T(@"Refresh", @"更新") action:@selector(refresh:) keyEquivalent:@"r"] setTarget:self];
  NSMenu *edit = [[NSMenu alloc] initWithTitle:T(@"Edit", @"編集")];
  [edit addItemWithTitle:T(@"Copy", @"コピー") action:@selector(copy:) keyEquivalent:@"c"];
  [[m addItemWithTitle:T(@"Edit", @"編集") action:NULL keyEquivalent:@""] setSubmenu:edit];
  NSMenu *win = [[NSMenu alloc] initWithTitle:T(@"Windows", @"ウインドウ")];
  [win addItemWithTitle:T(@"Miniaturize Window", @"しまう") action:@selector(performMiniaturize:) keyEquivalent:@"m"];
  [win addItemWithTitle:T(@"Close Window", @"閉じる") action:@selector(performClose:) keyEquivalent:@"w"];
  [[m addItemWithTitle:T(@"Windows", @"ウインドウ") action:NULL keyEquivalent:@""] setSubmenu:win];
  [m addItemWithTitle:T(@"Hide", @"隠す") action:@selector(hide:) keyEquivalent:@"h"];
  [m addItemWithTitle:T(@"Quit", @"終了") action:@selector(terminate:) keyEquivalent:@"q"];
  [NSApp setMainMenu:m];
}

- (void)buildWindow
{
  const CGFloat W = 960, H = 600;
  window = [[NSWindow alloc] initWithContentRect:NSMakeRect(120, 140, W, H)
                                       styleMask:NSTitledWindowMask | NSClosableWindowMask |
                                                 NSMiniaturizableWindowMask | NSResizableWindowMask
                                         backing:NSBackingStoreBuffered
                                           defer:NO];
  [window setTitle:@"WhiteGate"];
  [window setMinSize:NSMakeSize(760, 420)];
  [window setFrameAutosaveName:@"WhiteGate"];
  NSView *cv = [window contentView];

  tabs = [[NSTabView alloc] initWithFrame:NSMakeRect(8, 28, W - 16, H - 34)];
  [tabs setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
  [tabs setDelegate:self];
  NSRect r = [tabs contentRect];
  r.origin = NSZeroPoint;
  r = NSInsetRect(r, 6, 6);

  apps = [[ProgramsTab alloc] initWithFrame:r system:NO];
  system = [[ProgramsTab alloc] initWithFrame:r system:YES];
  now = [[ListPane alloc] initWithFrame:r
                                columns:@[ @[ @"icon", @"", @22 ], @[ @"name", T(@"Program", @"プログラム"), @200 ],
                                           @[ @"place", T(@"Place", @"場所"), @110 ],
                                           @[ @"other", T(@"Other end", @"相手"), @260 ],
                                           @[ @"port", T(@"Port", @"ポート"), @190 ],
                                           @[ @"local", T(@"This end", @"こちら側"), @150 ] ]
                               autosave:@"WGNow"];

  NSView *lv = [[NSView alloc] initWithFrame:r];
  [lv setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
  const CGFloat lw = r.size.width, lh = r.size.height;
  inboundText = Label(NSMakeRect(0, lh - 26, lw - 180, 20), @"");
  [inboundText setAutoresizingMask:NSViewWidthSizable | NSViewMinYMargin];
  [lv addSubview:inboundText];
  inboundButton = [[NSButton alloc] initWithFrame:NSMakeRect(lw - 170, lh - 30, 170, 26)];
  [inboundButton setBezelStyle:NSRoundedBezelStyle];
  [inboundButton setTitle:T(@"Manage...", @"管理する…")];
  [inboundButton setTarget:self];
  [inboundButton setAction:@selector(toggleInbound:)];
  [inboundButton setEnabled:NO];
  [inboundButton setAutoresizingMask:NSViewMinXMargin | NSViewMinYMargin];
  [lv addSubview:inboundButton];
  listening = [[ListPane alloc] initWithFrame:NSMakeRect(0, 76, lw, lh - 112)
                                      columns:@[ @[ @"icon", @"", @22 ], @[ @"name", T(@"Program", @"プログラム"), @190 ],
                                                 @[ @"port", T(@"Port", @"ポート"), @190 ],
                                                 @[ @"local", T(@"Waiting on", @"待っているアドレス"), @140 ],
                                                 @[ @"reach", T(@"Who can reach it", @"届く範囲"), @200 ],
                                                 @[ @"accept", T(@"Accepts", @"受け付け"), @150 ] ]
                                     autosave:@"WGListening"];
  [listening setTarget:self];
  [listening setAction:@selector(listenerChosen:)];
  [lv addSubview:[listening view]];
  acceptLabel = Label(NSMakeRect(0, 48, 230, 20), T(@"The chosen program accepts:", @"選んだプログラムの受け付け："));
  [acceptLabel setAutoresizingMask:NSViewMaxYMargin];
  [lv addSubview:acceptLabel];
  acceptPopup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(235, 44, 220, 26) pullsDown:NO];
  for (NSString *t in @[ T(@"anyone", @"誰でも"), T(@"the LAN only", @"LAN 内だけ"), T(@"no one", @"受け付けない"),
                         T(@"Anyone, for an hour", @"1 時間だけ誰でも") ])
    [acceptPopup addItemWithTitle:t];
  [acceptPopup setTarget:self];
  [acceptPopup setAction:@selector(chooseAccept:)];
  [acceptPopup setEnabled:NO];
  [acceptPopup setAutoresizingMask:NSViewMaxYMargin];
  [lv addSubview:acceptPopup];
  said = Label(NSMakeRect(465, 48, lw - 465, 20), @"");
  [said setTextColor:[NSColor redColor]];
  [said setAutoresizingMask:NSViewWidthSizable | NSViewMaxYMargin];
  [lv addSubview:said];
  reachNote = Label(NSMakeRect(0, 0, lw, 40),
                    T(@"0.0.0.0 and :: mean all of this computer's addresses. While WhiteGate manages it, who may connect is as the Accepts column says; whether they can be reached from the Internet also depends on your router. Connections from inside this computer always pass.",
                      @"0.0.0.0 と :: は、このコンピュータのすべてのアドレスで待つという意味です。管理しているあいだは、誰が接続できるかを「受け付け」の欄のとおりに決めます。インターネットから届くかどうかは、ルーターの設定にもよります。このコンピュータの中からの接続は、いつも通します。"));
  [reachNote setFont:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]];
  [reachNote setAutoresizingMask:NSViewWidthSizable | NSViewMaxYMargin];
  [[reachNote cell] setWraps:YES];
  [lv addSubview:reachNote];

  NSArray *items = @[ @[ @"apps", T(@"Apps", @"アプリ"), [apps view] ],
                      @[ @"system", T(@"System", @"OS（システム）"), [system view] ],
                      @[ @"now", T(@"Now", @"いまの通信"), [now view] ],
                      @[ @"listening", T(@"Waiting for connections", @"外からの受け付け"), lv ] ];
  for (NSArray *i in items) {
    NSTabViewItem *t = [[NSTabViewItem alloc] initWithIdentifier:i[0]];
    [t setLabel:i[1]];
    NSView *holder = [[NSView alloc] initWithFrame:[tabs contentRect]];
    [holder setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
    [holder addSubview:i[2]];
    [t setView:holder];
    [tabs addTabViewItem:t];
  }
  NSString *last = [[NSUserDefaults standardUserDefaults] stringForKey:@"tab"];
  if (last && [tabs indexOfTabViewItemWithIdentifier:last] != NSNotFound)
    [tabs selectTabViewItemWithIdentifier:last];
  [cv addSubview:tabs];

  status = Label(NSMakeRect(10, 5, W - 20, 18), T(@"Asking whitegated...", @"whitegated に問い合わせています…"));
  [status setFont:[NSFont systemFontOfSize:[NSFont smallSystemFontSize]]];
  [status setAutoresizingMask:NSViewWidthSizable | NSViewMaxYMargin];
  [cv addSubview:status];
}

- (void)tabView:(NSTabView *)v didSelectTabViewItem:(NSTabViewItem *)item
{
  [[NSUserDefaults standardUserDefaults] setObject:[item identifier] forKey:@"tab"];
  [self refresh:nil];
}

- (void)refresh:(id)sender
{
  NSString *tab = [[tabs selectedTabViewItem] identifier];
  /* The connections with the listeners: one to a port waiting for
   * connections came from outside. */
  NSArray *what = [tab isEqual:@"now"] ? @[ @"GetListeners", @"GetConnections" ]
                : [tab isEqual:@"listening"] ? @[ @"GetInbound", @"GetListeners" ] : @[ @"GetLog" ];
  [daemon ask:[@[ @"GetStatus" ] arrayByAddingObjectsFromArray:what]];
}

- (void)daemonAnswered:(NSDictionary *)a problem:(NSString *)problem detail:(NSString *)detail
{
  if (problem) {
    NSString *why = [problem isEqual:@"missing"]
                      ? T(@"whitegated, WhiteGate's service, is not installed.", @"WhiteGate のサービス（whitegated）がインストールされていません。")
                    : [problem isEqual:@"stopped"]
                      ? T(@"whitegated, WhiteGate's service, is not running.", @"WhiteGate のサービス（whitegated）が動いていません。")
                      : [NSString stringWithFormat:@"%@ %@", T(@"whitegated did not answer:", @"whitegated が答えませんでした："), detail];
    [status setStringValue:why];
    return;
  }
  NSDictionary *st = a[@"GetStatus"];
  if ([st isKindOfClass:[NSDictionary class]]) {
    NSString *mode = [st[@"mode"] isEqual:@"off"] ? T(@"off", @"オフ")
                                                   : T(@"recording only (connections out are not stopped)",
                                                       @"記録のみ（外への通信は止めません）");
    [status setStringValue:[NSString stringWithFormat:@"WhiteGate Lite %@ · %@", Str(st[@"version"]) ?: @"", mode]];
  }
  id log = a[@"GetLog"];
  if ([log isKindOfClass:[NSArray class]]) {
    NSArray *ps = Programs(log);
    [apps show:ps];
    [system show:ps];
  }
  id inb = a[@"GetInbound"];
  if ([inb isKindOfClass:[NSDictionary class]]) {
    inbound = inb;
    [self showInbound];
  }
  id ls = a[@"GetListeners"];
  if ([ls isKindOfClass:[NSArray class]]) {
    [listening setRows:[self listenerRows:ls]];
    [self listenerChosen:nil];
  }
  id conns = a[@"GetConnections"];
  if ([conns isKindOfClass:[NSArray class]])
    [now setRows:[self connectionRows:conns listeners:[ls isKindOfClass:[NSArray class]] ? ls : @[]]];
}

- (NSArray *)connectionRows:(NSArray *)conns listeners:(NSArray *)ls
{
  NSMutableSet *waiting = [NSMutableSet set];
  for (NSDictionary *l in ls)
    if ([l isKindOfClass:[NSDictionary class]])
      [waiting addObject:[NSString stringWithFormat:@"%@/%lld", l[@"proto"], Num(l[@"lport"])]];
  NSMutableArray *rows = [NSMutableArray array];
  for (NSDictionary *c in conns) {
    if (![c isKindOfClass:[NSDictionary class]])
      continue;
    NSString *place = [Words placeOf:c];
    NSString *key = [NSString stringWithFormat:@"%@|%@|%@|%@|%@", c[@"proto"], c[@"local"], c[@"lport"], c[@"ip"], c[@"port"]];
    BOOL in = [c[@"dir"] isEqual:@"in"] ||
              (!c[@"dir"] && [waiting containsObject:[NSString stringWithFormat:@"%@/%lld", c[@"proto"], Num(c[@"lport"])]]);
    /* The port of the service: this end's when the other end came in. */
    long long port = in ? Num(c[@"lport"]) : Num(c[@"port"]);
    [rows addObject:@{ @"key" : key, @"icon" : [Words programIcon:c] ?: [NSNull null], @"name" : [Words name:c],
                       @"place" : [Words place:place],
                       @"other" : [(in ? @"← " : @"→ ") stringByAppendingString:[Words other:c]],
                       @"port" : [Words port:port proto:Str(c[@"proto"])],
                       @"local" : [NSString stringWithFormat:@"%@ %lld", Str(c[@"local"]) ?: @"", Num(c[@"lport"])] }];
  }
  return [rows sortedArrayUsingComparator:^NSComparisonResult(id x, id y) {
    return [x[@"name"] localizedCaseInsensitiveCompare:y[@"name"]];
  }];
}

- (NSArray *)listenerRows:(NSArray *)ls
{
  NSMutableArray *rows = [NSMutableArray array];
  NSMutableSet *seen = [NSMutableSet set];
  for (NSDictionary *l in ls) {
    if (![l isKindOfClass:[NSDictionary class]])
      continue;
    NSString *key = [NSString stringWithFormat:@"%@|%@|%@|%@", l[@"app"], l[@"proto"], l[@"local"], l[@"lport"]];
    if ([seen containsObject:key])
      continue;
    [seen addObject:key];
    NSString *local = Str(l[@"local"]) ?: @"";
    NSString *accept = [self acceptOf:l];
    [rows addObject:@{ @"key" : key, @"icon" : [Words programIcon:l] ?: [NSNull null], @"name" : [Words name:l],
                       @"port" : [Words port:Num(l[@"lport"]) proto:Str(l[@"proto"])], @"local" : local,
                       @"reach" : [Words reach:local], @"lport" : @(Num(l[@"lport"])),
                       @"accept" : accept ?: @"", @"app" : Str(l[@"app"]) ?: @"",
                       @"choosable" : @(accept && ![l[@"reach"] isEqual:@"local"] && ![self alwaysOpen:l]) }];
  }
  return [rows sortedArrayUsingComparator:^NSComparisonResult(id x, id y) {
    long long p = [x[@"lport"] longLongValue], q = [y[@"lport"] longLongValue];
    return p < q ? NSOrderedAscending : p > q ? NSOrderedDescending : [x[@"local"] compare:y[@"local"]];
  }];
}

#pragma mark Who may connect from outside

- (BOOL)inboundOn
{
  return [inbound[@"on"] boolValue];
}

- (BOOL)alwaysOpen:(NSDictionary *)l
{
  NSString *port = [NSString stringWithFormat:@"%lld/%@", Num(l[@"lport"]), Str(l[@"proto"]) ?: @""];
  id open = inbound[@"always_open"];
  return [open isKindOfClass:[NSArray class]] && [open containsObject:port];
}

/* What the Accepts column says for a listener; nil while not managed. */
- (NSString *)acceptOf:(NSDictionary *)l
{
  if (![self inboundOn])
    return nil;
  if ([l[@"reach"] isEqual:@"local"])
    return T(@"this computer only", @"このコンピュータの中だけ");
  if ([self alwaysOpen:l])
    return T(@"always (DHCP)", @"常に（DHCP）");
  id services = inbound[@"services"];
  NSDictionary *rule = [services isKindOfClass:[NSDictionary class]] ? services[Str(l[@"app"]) ?: @""] : nil;
  NSString *a = [rule isKindOfClass:[NSDictionary class]] ? Str(rule[@"accept"]) : nil;
  if ([a isEqual:@"any"]) {
    long long until = Num(rule[@"until"]);
    if (until > 0) {
      NSDateFormatter *f = [[NSDateFormatter alloc] init];
      [f setDateFormat:@"HH:mm"];
      NSString *t = [f stringFromDate:[NSDate dateWithTimeIntervalSince1970:until]];
      return [NSString stringWithFormat:T(@"anyone, until %@", @"誰でも（%@ まで）"), t];
    }
    return T(@"anyone", @"誰でも");
  }
  if ([a isEqual:@"lan"])
    return T(@"the LAN only", @"LAN 内だけ");
  return T(@"no one", @"受け付けない");
}

- (void)showInbound
{
  NSString *text = [self inboundOn]
                     ? T(@"WhiteGate decides who may connect to the programs below.", @"下のプログラムに誰が接続できるかを、WhiteGate が決めています。")
                     : T(@"WhiteGate does not decide who may connect: it only shows them.", @"外からの受け付けは管理していません（見せるだけです）。");
  NSString *problem = Str(inbound[@"problem"]);
  if (problem && [self inboundOn])
    text = [NSString stringWithFormat:@"%@ %@%@", text, T(@"The rules cannot be put in place: ", @"受け付けの規則を入れられません："), problem];
  [inboundText setStringValue:text];
  [inboundText setTextColor:problem && [self inboundOn] ? [NSColor redColor] : [NSColor controlTextColor]];
  [inboundButton setTitle:[self inboundOn] ? T(@"Stop Managing", @"管理をやめる") : T(@"Manage...", @"管理する…")];
  [inboundButton setEnabled:YES];
}

- (void)listenerChosen:(id)sender
{
  NSDictionary *row = [listening chosen];
  BOOL can = [self inboundOn] && [row[@"choosable"] boolValue];
  [acceptPopup setEnabled:can];
  [acceptLabel setTextColor:can ? [NSColor controlTextColor] : [NSColor disabledControlTextColor]];
  if (!can)
    return;
  id services = inbound[@"services"];
  NSDictionary *rule = [services isKindOfClass:[NSDictionary class]] ? services[row[@"app"]] : nil;
  NSString *a = [rule isKindOfClass:[NSDictionary class]] ? Str(rule[@"accept"]) : nil;
  NSInteger i = [a isEqual:@"any"] ? (Num(rule[@"until"]) > 0 ? 3 : 0) : [a isEqual:@"lan"] ? 1 : 2;
  [acceptPopup selectItemAtIndex:i];
}

/* After a change: what went wrong, or nothing; then the list again. */
- (void (^)(NSString *))afterChange
{
  __weak Controller *me = self;
  return ^(NSString *error) {
    Controller *c = me;
    if (!c)
      return;
    [c->said setStringValue:error ?: @""];
    [c refresh:nil];
  };
}

- (void)toggleInbound:(id)sender
{
  if ([self inboundOn]) {
    [daemon setInbound:NO done:[self afterChange]];
    return;
  }
  NSAlert *alert = [[NSAlert alloc] init];
  [alert setMessageText:T(@"Manage who may connect?", @"外からの受け付けを管理しますか？")];
  [alert setInformativeText:T(@"The programs waiting now will accept connections from the LAN only. Those that start waiting later will not accept any until you choose. Connections from inside this computer always pass.",
                              @"いま待ち受けているプログラムは、LAN 内からだけ受け付けます。これから待ち受けを始めるものは、選ぶまで受け付けません。このコンピュータの中からの接続は、いつも通します。")];
  [alert addButtonWithTitle:T(@"Manage", @"管理する")];
  [alert addButtonWithTitle:T(@"Cancel", @"キャンセル")];
  if ([alert runModal] == NSAlertFirstButtonReturn)
    [daemon setInbound:YES done:[self afterChange]];
}

- (void)chooseAccept:(id)sender
{
  NSDictionary *row = [listening chosen];
  if (![row[@"choosable"] boolValue])
    return;
  NSInteger i = [acceptPopup indexOfSelectedItem];
  NSString *accept = i == 1 ? @"lan" : i == 2 ? @"none" : @"any";
  [daemon setInboundRule:row[@"app"] accept:accept minutes:i == 3 ? 60 : 0 done:[self afterChange]];
}

- (void)copy:(id)sender
{
  NSString *tab = [[tabs selectedTabViewItem] identifier];
  NSString *text = nil;
  if ([tab isEqual:@"now"])
    text = [now chosenText];
  else if ([tab isEqual:@"listening"])
    text = [listening chosenText];
  else {
    ProgramsTab *p = [tab isEqual:@"apps"] ? apps : system;
    text = [window firstResponder] == [[p places] table] ? [[p places] chosenText] : [[p list] chosenText];
  }
  if (!text)
    return;
  NSPasteboard *pb = [NSPasteboard generalPasteboard];
  [pb declareTypes:@[ NSStringPboardType ] owner:nil];
  [pb setString:text forType:NSStringPboardType];
}

@end
