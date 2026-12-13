/* A program's details, over whichever tab it was opened from (double-click
 * a row, or Show Details in its menu), as WhiteGate Lite for macOS shows
 * them (ProgramSheet): what it is, what an AI said about it, where it
 * connected and where it waits; and Ask an AI about it. */
#import <AppKit/AppKit.h>

@class Daemon;

/* The explanation kept for a program (notes: GetNotes), as text with
 * whose answer it is; nil when there is none. */
NSString *NoteText(NSDictionary *note);

@interface DetailPanel : NSObject
+ (void)showFor:(NSDictionary *)program records:(NSArray *)records listening:(NSArray *)listening
           note:(NSDictionary *)note daemon:(Daemon *)daemon;
@end
