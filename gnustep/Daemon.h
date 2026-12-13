/* whitegated, WhiteGate's service (D-Bus, org.whitegate.Daemon1 on the
 * system bus, through GIO). Asked on a thread of its own: the window never
 * stops while it answers. */
#import <Foundation/Foundation.h>

@protocol DaemonClient
/* On the main thread. answers: method name -> its JSON, parsed. problem:
 * nil, @"missing" (not installed), @"stopped" or @"error"; detail says
 * more. */
- (void)daemonAnswered:(NSDictionary *)answers problem:(NSString *)problem detail:(NSString *)detail;
@end

@interface Daemon : NSObject
- (instancetype)initWithClient:(id<DaemonClient>)client;
/* Asks each of methods (that take nothing and answer a string), unless
 * the last asking has not finished. */
- (void)ask:(NSArray *)methods;
@end
