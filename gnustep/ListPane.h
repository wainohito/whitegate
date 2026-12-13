/* A table of rows ready to be shown: each row a dictionary from column
 * identifier to its text (or, for the "icon" column, its image), and "key",
 * which keeps the row chosen across refreshes. */
#import <AppKit/AppKit.h>

@interface ListPane : NSObject
@property (readonly) NSScrollView *view;
@property (readonly) NSTableView *table;
@property (nonatomic, copy) NSArray *rows;
/* Told (with the pane) when the chosen row changes. */
@property (weak) id target;
@property SEL action;
/* columns: @[ identifier, title, width ] each; "icon" is an image. */
- (instancetype)initWithFrame:(NSRect)frame columns:(NSArray *)columns autosave:(NSString *)name;
- (NSDictionary *)chosen;
/* The chosen row as text, columns apart by tabs. */
- (NSString *)chosenText;
@end
