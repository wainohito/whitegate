#import "ListPane.h"

@implementation ListPane {
  NSArray *columns;
  BOOL filling;
}

- (instancetype)initWithFrame:(NSRect)frame columns:(NSArray *)cols autosave:(NSString *)name
{
  if (!(self = [super init]))
    return nil;
  columns = cols;
  _rows = @[];
  _view = [[NSScrollView alloc] initWithFrame:frame];
  [_view setHasVerticalScroller:YES];
  [_view setHasHorizontalScroller:NO];
  [_view setBorderType:NSBezelBorder];
  [_view setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
  _table = [[NSTableView alloc] initWithFrame:[[_view contentView] bounds]];
  for (NSArray *c in cols) {
    NSTableColumn *col = [[NSTableColumn alloc] initWithIdentifier:c[0]];
    [[col headerCell] setStringValue:c[1]];
    [col setWidth:[c[2] floatValue]];
    [col setEditable:NO];
    if ([c[0] isEqual:@"icon"]) {
      [col setDataCell:[NSImageCell new]];
      [col setMinWidth:[c[2] floatValue]];
      [col setMaxWidth:[c[2] floatValue]];
      [col setResizingMask:NSTableColumnNoResizing];
    } else {
      [col setMinWidth:40];
      [[col dataCell] setLineBreakMode:NSLineBreakByTruncatingTail];
    }
    [_table addTableColumn:col];
  }
  [_table setRowHeight:20];
  [_table setColumnAutoresizingStyle:NSTableViewLastColumnOnlyAutoresizingStyle];
  [_table setAllowsMultipleSelection:NO];
  [_table setAllowsEmptySelection:YES];
  [_table setDataSource:self];
  [_table setDelegate:self];
  if (name) {
    [_table setAutosaveName:name];
    [_table setAutosaveTableColumns:YES];
  }
  [_view setDocumentView:_table];
  return self;
}

- (void)setRows:(NSArray *)rows
{
  id key = [self chosen][@"key"];
  _rows = [rows copy];
  filling = YES;
  [_table reloadData];
  NSUInteger at = NSNotFound;
  if (key)
    at = [_rows indexOfObjectPassingTest:^BOOL(id r, NSUInteger i, BOOL *stop) {
      return [r[@"key"] isEqual:key];
    }];
  if (at != NSNotFound)
    [_table selectRow:at byExtendingSelection:NO];
  else
    [_table deselectAll:nil];
  filling = NO;
  if (key && at == NSNotFound)
    [self tell];
}

- (NSDictionary *)chosen
{
  NSInteger r = [_table selectedRow];
  return r >= 0 && r < (NSInteger)[_rows count] ? _rows[r] : nil;
}

- (NSString *)chosenText
{
  NSDictionary *row = [self chosen];
  if (!row)
    return nil;
  NSMutableArray *parts = [NSMutableArray array];
  for (NSArray *c in columns) {
    id v = row[c[0]];
    if ([v isKindOfClass:[NSString class]] && [v length])
      [parts addObject:v];
  }
  return [parts componentsJoinedByString:@"\t"];
}

- (void)tell
{
  id t = _target;
  if (t && _action)
    [NSApp sendAction:_action to:t from:self];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView *)v
{
  return [_rows count];
}

- (id)tableView:(NSTableView *)v objectValueForTableColumn:(NSTableColumn *)col row:(NSInteger)r
{
  if (r < 0 || r >= (NSInteger)[_rows count])
    return nil;
  id o = _rows[r][[col identifier]];
  return o == [NSNull null] ? nil : o;
}

- (BOOL)tableView:(NSTableView *)v shouldEditTableColumn:(NSTableColumn *)col row:(NSInteger)r
{
  return NO;
}

- (void)tableViewSelectionDidChange:(NSNotification *)n
{
  if (!filling)
    [self tell];
}

@end
