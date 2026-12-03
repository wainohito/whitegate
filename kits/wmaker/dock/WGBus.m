#import "WGBus.h"
#include <gio/gio.h>
#include <string.h>

#define WG_NAME "org.whitegate.Daemon1"
#define WG_PATH "/org/whitegate/Daemon1"

@implementation WGBus

+ (WGBus *)shared
{
  static WGBus *bus = nil;
  if (bus == nil) {
    bus = [WGBus new];
  }
  return bus;
}

- (GDBusConnection *)connection
{
  if (bus == NULL || g_dbus_connection_is_closed(bus)) {
    if (bus) {
      g_object_unref(bus);
    }
    bus = g_bus_get_sync(G_BUS_TYPE_SYSTEM, NULL, NULL);
  }
  return bus;
}

- (GVariant *)callSync:(const char *)method params:(GVariant *)params
                  type:(const GVariantType *)type error:(NSString **)message
{
  GError *err = NULL;
  GDBusConnection *c = [self connection];
  if (c == NULL) {
    if (params) {
      g_variant_unref(g_variant_ref_sink(params));
    }
    if (message) {
      *message = @"No system bus";
    }
    return NULL;
  }
  // Reading the state is quick; a change (turning protection on rebuilds
  // the firewall) can take longer on a slow computer.
  int timeout = strcmp(method, "GetStatus") == 0 ? 3000 : 30000;
  GVariant *r = g_dbus_connection_call_sync(c, WG_NAME, WG_PATH, WG_NAME, method, params, type,
                                            G_DBUS_CALL_FLAGS_NO_AUTO_START, timeout, NULL, &err);
  if (r == NULL && message) {
    gchar *remote = err ? g_dbus_error_get_remote_error(err) : NULL;
    if (err) {
      g_dbus_error_strip_remote_error(err);
    }
    *message = [NSString stringWithUTF8String:err ? err->message : "error"];
    g_free(remote);
  }
  if (err) {
    g_error_free(err);
  }
  return r;
}

- (NSDictionary *)status
{
  GVariant *r = [self callSync:"GetStatus" params:NULL type:G_VARIANT_TYPE("(s)") error:NULL];
  if (r == NULL) {
    return nil;
  }
  const char *json = NULL;
  g_variant_get(r, "(&s)", &json);
  NSData *d = [NSData dataWithBytes:json length:strlen(json)];
  id obj = [NSJSONSerialization JSONObjectWithData:d options:0 error:NULL];
  g_variant_unref(r);
  return [obj isKindOfClass:[NSDictionary class]] ? obj : nil;
}

- (NSString *)callMethod:(const char *)method params:(GVariant *)params
{
  NSString *message = nil;
  GVariant *r = [self callSync:method params:params type:NULL error:&message];
  if (r) {
    g_variant_unref(r);
    return nil;
  }
  return message ? message : @"error";
}

- (NSString *)call:(NSString *)method string:(NSString *)arg
{
  return [self callMethod:[method UTF8String]
                   params:arg ? g_variant_new("(s)", [arg UTF8String]) : NULL];
}

- (NSString *)call:(NSString *)method unsigned:(unsigned)arg
{
  return [self callMethod:[method UTF8String] params:g_variant_new("(u)", arg)];
}

- (NSString *)call:(NSString *)method boolean:(BOOL)arg
{
  return [self callMethod:[method UTF8String] params:g_variant_new("(b)", arg ? TRUE : FALSE)];
}

@end
