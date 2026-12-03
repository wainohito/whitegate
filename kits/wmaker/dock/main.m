// WhiteGate.app: WhiteGate's state in the Dock (no windows of its own)
#import <AppKit/AppKit.h>
#import "WGController.h"

int main(int argc, const char *argv[])
{
  NSAutoreleasePool *pool = [NSAutoreleasePool new];
  [NSApplication sharedApplication];
  [NSApp setDelegate:[WGController new]];
  [NSApp run];
  [pool release];
  return 0;
}
