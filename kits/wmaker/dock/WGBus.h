// WhiteGate.app: whitegated's D-Bus interface (org.whitegate.Daemon1 on the
// system bus).  Calls are synchronous: they are short, local and rare.
#import <Foundation/Foundation.h>

@interface WGBus : NSObject
{
  struct _GDBusConnection *bus;   // GDBusConnection (gio)
}
+ (WGBus *)shared;
// GetStatus as a dictionary; nil when whitegated isn't running.
- (NSDictionary *)status;
// A method with one argument (a string, an unsigned or a boolean) or none;
// returns nil on success, the error message otherwise.
- (NSString *)call:(NSString *)method string:(NSString *)arg;
- (NSString *)call:(NSString *)method unsigned:(unsigned)arg;
- (NSString *)call:(NSString *)method boolean:(BOOL)arg;
@end
