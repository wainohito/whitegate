#import "Daemon.h"

#include <gio/gio.h>

/* whitegated: where the package puts it, or where gmake install does. */
static BOOL Installed(void)
{
  NSFileManager *fm = [NSFileManager defaultManager];
  return [fm fileExistsAtPath:@"/usr/local/libexec/whitegate/whitegated"] ||
         [fm fileExistsAtPath:@"/Local/Library/WhiteGate/whitegated"];
}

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
    *problem = !Installed() ? @"missing" : gone ? @"stopped" : @"error";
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

/* A call that changes something: nil, or what went wrong. On a thread. */
static NSString *Change(const char *method, GVariant *args)
{
  GError *err = NULL;
  NSString *problem = nil;
  GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, &err);
  if (bus) {
    GVariant *r = g_dbus_connection_call_sync(bus, "org.whitegate.Daemon1", "/org/whitegate/Daemon1",
                                              "org.whitegate.Daemon1", method, args, NULL,
                                              G_DBUS_CALL_FLAGS_NONE, 30000, NULL, &err);
    if (r)
      g_variant_unref(r);
    g_object_unref(bus);
  } else {
    g_variant_unref(g_variant_ref_sink(args));
  }
  if (err) {
    g_dbus_error_strip_remote_error(err);
    problem = [NSString stringWithUTF8String:err->message];
    g_clear_error(&err);
  }
  return problem;
}

- (void)change:(NSDictionary *)job
{
  @autoreleasepool {
    GVariant *args = [job[@"method"] isEqual:@"SetInbound"]
                       ? g_variant_new("(b)", (gboolean)[job[@"on"] boolValue])
                     : [job[@"method"] isEqual:@"SaveNote"]
                       ? g_variant_new("(sss)", [job[@"app"] UTF8String], [job[@"answer"] UTF8String],
                                       [job[@"source"] UTF8String])
                       : g_variant_new("(ssu)", [job[@"app"] UTF8String], [job[@"accept"] UTF8String],
                                       (guint32)[job[@"minutes"] unsignedIntValue]);
    NSString *problem = Change([job[@"method"] UTF8String], args);
    [self performSelectorOnMainThread:@selector(changed:)
                           withObject:@{ @"done" : job[@"done"], @"problem" : problem ?: [NSNull null] }
                        waitUntilDone:NO];
  }
}

- (void)changed:(NSDictionary *)r
{
  void (^done)(NSString *) = r[@"done"];
  done(r[@"problem"] == [NSNull null] ? nil : r[@"problem"]);
}

- (void)setInbound:(BOOL)on done:(void (^)(NSString *error))done
{
  [NSThread detachNewThreadSelector:@selector(change:) toTarget:self
                         withObject:@{ @"method" : @"SetInbound", @"on" : @(on), @"done" : [done copy] }];
}

- (void)setInboundRule:(NSString *)app accept:(NSString *)accept minutes:(unsigned)minutes
                  done:(void (^)(NSString *error))done
{
  [NSThread detachNewThreadSelector:@selector(change:) toTarget:self
                         withObject:@{ @"method" : @"SetInboundRule", @"app" : app, @"accept" : accept,
                                       @"minutes" : @(minutes), @"done" : [done copy] }];
}

- (void)saveNote:(NSString *)app answer:(NSString *)answer source:(NSString *)source
            done:(void (^)(NSString *error))done
{
  [NSThread detachNewThreadSelector:@selector(change:) toTarget:self
                         withObject:@{ @"method" : @"SaveNote", @"app" : app, @"answer" : answer ?: @"",
                                       @"source" : source ?: @"?", @"done" : [done copy] }];
}

- (void)done:(NSDictionary *)all
{
  busy = NO;
  id problem = all[@"problem"];
  [client daemonAnswered:all[@"answers"] problem:problem == [NSNull null] ? nil : problem detail:all[@"detail"]];
}

@end
