// Test runs only (tools/test/run.sh inserts it): the game's window stays behind the user's, and never takes focus.
#import <AppKit/AppKit.h>
#import <objc/runtime.h>
static void replace(Class cls, SEL sel, id block) {
    Method method = class_getInstanceMethod(cls, sel);
    if (method)
        class_replaceMethod(cls, sel, imp_implementationWithBlock(block), method_getTypeEncoding(method));
}
__attribute__((constructor)) static void start(void) {
    replace(NSApplication.class, @selector(activateIgnoringOtherApps:), ^(NSApplication *app, BOOL force) {});
    replace(NSRunningApplication.class, @selector(activateWithOptions:), ^BOOL(NSRunningApplication *app, NSUInteger o) { return YES; });
    replace(NSWindow.class, @selector(makeKeyAndOrderFront:), ^(NSWindow *w, id sender) { [w orderBack:nil]; });
    replace(NSWindow.class, @selector(orderFront:), ^(NSWindow *w, id sender) { [w orderBack:nil]; });
    replace(NSWindow.class, @selector(orderFrontRegardless), ^(NSWindow *w) { [w orderBack:nil]; });
    replace(NSWindow.class, @selector(makeKeyWindow), ^(NSWindow *w) {});
    replace(NSApplication.class, @selector(setPresentationOptions:), ^(NSApplication *app, NSUInteger o) {});
}
