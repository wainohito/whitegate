#import "Daemon.h"

#include <gio/gio.h>

static NSString *const Program = @"/Local/Library/WhiteGate/whitegated";

@implementation Daemon {
  __weak id<DaemonClient> client;
  BOOL busy;
}

- (instancetype)initWithClient:(id<DaemonClient>)c
{
  if ((self = [super init]))
    client = c;
  return self;
}

- (void)ask:(NSArray *)methods
{
  if (busy)
    return;
  busy = YES;
  [NSThread detachNewThreadSelector:@selector(run:) toTarget:self withObject:[methods copy]];
}

/* One call: its answer parsed, or nil with *problem set. */
static id Call(GDBusConnection *bus, NSString *method, NSString **problem, NSString **detail)
{
  GError *err = NULL;
  GVariant *r = g_dbus_connection_call_sync(bus, "org.whitegate.Daemon1", "/org/whitegate/Daemon1",
                                            "org.whitegate.Daemon1", [method UTF8String], NULL,
                                            G_VARIANT_TYPE("(s)"), G_DBUS_CALL_FLAGS_NONE, 15000, NULL, &err);
  if (!r) {
    gchar *remote = err ? g_dbus_error_get_remote_error(err) : NULL;
    BOOL gone = !remote || strstr(remote, "ServiceUnknown") || strstr(remote, "NameHasNoOwner") ||
                strstr(remote, "NoReply");
    *problem = ![[NSFileManager defaultManager] fileExistsAtPath:Program] ? @"missing" : gone ? @"stopped" : @"error";
    *detail = err ? [NSString stringWithUTF8String:err->message] : @"";
    g_free(remote);
    g_clear_error(&err);
    return nil;
  }
  const gchar *s = NULL;
  g_variant_get(r, "(&s)", &s);
  NSData *d = [NSData dataWithBytes:s length:strlen(s)];
  id o = [NSJSONSerialization JSONObjectWithData:d options:0 error:NULL];
  g_variant_unref(r);
  return o ?: [NSNull null];
}

- (void)run:(NSArray *)methods
{
  @autoreleasepool {
    NSString *problem = nil, *detail = @"";
    NSMutableDictionary *answers = [NSMutableDictionary dictionary];
    GError *err = NULL;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &err);
    if (!bus) {
      problem = @"stopped";
      detail = err ? [NSString stringWithUTF8String:err->message] : @"";
      g_clear_error(&err);
    } else {
      for (NSString *m in methods) {
        id o = Call(bus, m, &problem, &detail);
        if (!o)
          break;
        answers[m] = o;
      }
      g_object_unref(bus);
    }
    NSDictionary *all = @{ @"answers" : answers, @"problem" : problem ?: [NSNull null], @"detail" : detail };
    [self performSelectorOnMainThread:@selector(done:) withObject:all waitUntilDone:NO];
  }
}

- (void)done:(NSDictionary *)all
{
  busy = NO;
  id problem = all[@"problem"];
  [client daemonAnswered:all[@"answers"] problem:problem == [NSNull null] ? nil : problem detail:all[@"detail"]];
}

@end
