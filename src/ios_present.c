// iOS only (Objective-C, see the Makefile): two things about handing frames to the display.
//  - Metal 4 needs the layer's drawables in a residency set of the queue that draws into them. The Vulkan driver adds
//    the layer's set on the Mac, but the check around that code (wsi_metal_layer_make_queue_resident,
//    __MAC_OS_X_VERSION_MIN_REQUIRED) is never true on iOS. It is done here instead, where a drawable is asked for:
//    rebuilding the driver would make every prepared shader useless. DETROIT_LAYER_RESIDENT=0 leaves it out.
//  - A frame made every 33.3 ms, give or take 1 or 2, reaches the display after 25, 33 or 42 ms, which looks uneven.
//    While the game runs at its limit of 30, each frame is kept for a thirtieth of a second (DETROIT_EVEN_FRAMES=0:
//    not).
//  - Frames presented the Metal 4 way sometimes show purple blocks that aren't in the frame the game drew. The driver
//    can also draw into a texture of its own, and copy and present that with a Metal 3 command buffer (made for Steam's
//    overlay, MESA_KK_LEGACY_PRESENT); that way is used here. DETROIT_METAL4_PRESENT=1: the Metal 4 way.
// DETROIT_SHOWN=1 logs how long frames were really on the display.
#include "rt.h"
#ifdef HOST_IOS
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/runtime.h>
#include <os/lock.h>
#include <stdlib.h>

static int setting(const char *name, int otherwise) {
    const char *value = getenv(name);
    return value ? atoi(value) : otherwise;
}
static id<MTL4CommandQueue> queue;
#define OWNED __attribute__((ns_returns_retained))
typedef id (*NewQueue)(id, SEL) OWNED;
static NewQueue new_queue;
static OWNED id kept_queue(id self, SEL command) {
    id made = new_queue(self, command);
    queue = made;
    return made;
}

static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
static void shown(CFTimeInterval at) {
    static CFTimeInterval last, started;
    static unsigned frames, even, quicker, slower, dropped;
    os_unfair_lock_lock(&lock);
    if (at <= 0)
        dropped++;
    else {
        double ms = last ? (at - last) * 1000 : 0;
        if (last) {
            frames++;
            if (ms < 29)
                quicker++;
            else if (ms > 37.5)
                slower++;
            else
                even++;
        }
        last = at;
        if (at - started > 5) {
            if (started)
                rt_log("[shown] %u frames: %u for 33 ms, %u shorter, %u longer, %u never shown\n", frames, even, quicker,
                       slower, dropped);
            started = at;
            frames = even = quicker = slower = dropped = 0;
        }
    }
    os_unfair_lock_unlock(&lock);
}
typedef void (*Present)(id, SEL);
static Present present;
// what both ways of presenting do first: 1 if the frame should be kept for a thirtieth of a second
static int keep_even(id<MTLDrawable> self) {
    static int log = -1, even = -1;
    if (log < 0) {
        log = setting("DETROIT_SHOWN", 0);
        even = setting("DETROIT_EVEN_FRAMES", 1);
    }
    if (log)
        [self addPresentedHandler:^(id<MTLDrawable> drawable) { shown(drawable.presentedTime); }];
    static CFTimeInterval last;
    static double usual;   // the time between frames, averaged over about 20
    CFTimeInterval now = CACurrentMediaTime(), took = now - last;
    last = now;
    usual += ((took < 0.1 ? took : 0.1) - usual) / 20;
    return even && usual > 0.031 && usual < 0.0345;
}
static void even_present(id<MTLDrawable> self, SEL command) {
    if (keep_even(self))
        [self presentAfterMinimumDuration:1 / 30.0];
    else
        present(self, command);
}
typedef void (*PresentDrawable)(id, SEL, id);
static PresentDrawable present_drawable;
static void even_present_drawable(id<MTLCommandBuffer> self, SEL command, id<MTLDrawable> drawable) {
    if (keep_even(drawable))
        [self presentDrawable:drawable afterMinimumDuration:1 / 30.0];
    else
        present_drawable(self, command, drawable);
}
typedef id (*NextDrawable)(id, SEL);
static NextDrawable next_drawable;
static id resident_drawable(CAMetalLayer *self, SEL command) {
    static __weak CAMetalLayer *known;
    static int wanted = -1;
    if (wanted < 0)
        wanted = setting("DETROIT_LAYER_RESIDENT", 1);
    if (known != self && queue) {   // (a layer has one set, whatever its size)
        known = self;
        id<MTLResidencySet> set = wanted ? self.residencySet : nil;
        if (set) {
            [queue addResidencySet:set];
            [set requestResidency];
        }
        rt_log("[ios] the display's textures are %s\n", set ? "resident" : "not made resident");
    }
    id drawable = next_drawable(self, command);
    static dispatch_once_t once;
    if (drawable && setting("DETROIT_METAL4_PRESENT", 0))
        dispatch_once(&once, ^{
            Method method = class_getInstanceMethod(object_getClass(drawable), @selector(present));
            if (method)
                present = (Present)method_setImplementation(method, (IMP)even_present);
        });
    return drawable;
}
__attribute__((constructor)) static void start(void) {
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        Method method = class_getInstanceMethod(object_getClass(device), @selector(newMTL4CommandQueue));
        if (method)
            new_queue = (NewQueue)method_setImplementation(method, (IMP)kept_queue);
        method = class_getInstanceMethod(CAMetalLayer.class, @selector(nextDrawable));
        next_drawable = (NextDrawable)method_setImplementation(method, (IMP)resident_drawable);
        if (setting("DETROIT_METAL4_PRESENT", 0))
            return;
        setenv("MESA_KK_LEGACY_PRESENT", "1", 0);
        id<MTLCommandBuffer> commands = [[device newCommandQueue] commandBuffer];
        method = class_getInstanceMethod(object_getClass(commands), @selector(presentDrawable:));
        if (method)
            present_drawable = (PresentDrawable)method_setImplementation(method, (IMP)even_present_drawable);
    }
}
#endif
