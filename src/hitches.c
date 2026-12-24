// Where a stutter comes from (Objective-C, see the Makefile): once a second at most, a line in the log for a frame that
// took long, with the time that making pipelines took meanwhile, and what Metal spent of it on compiling shader source
// ("libraries") and on machine code ("states"). What Metal has in its cache takes it well under a millisecond.
// On iOS always, on the Mac with DETROIT_HITCHES=1.
#import <Metal/Metal.h>
#import <objc/runtime.h>
#include "host/time.h"
#include "library_cache.h"
#include "rt.h"
#include <os/lock.h>
#include <stdlib.h>

#define LONG_FRAME_NS 70000000ull   // two frames at 30 a second, and a little
typedef struct { uint32_t count, slow; uint64_t total, worst; } Times;
enum { PIPELINES, LIBRARIES, STATES, FRAMES, KINDS };
static Times times[KINDS];
static os_unfair_lock lock = OS_UNFAIR_LOCK_INIT;
static int wanted;

static void record(int kind, uint64_t start, uint64_t slow) {
    uint64_t took = host_uptime_ns() - start;
    os_unfair_lock_lock(&lock);
    Times *t = &times[kind];
    t->count++;
    t->slow += took >= slow;
    t->total += took;
    if (took > t->worst)
        t->worst = took;
    os_unfair_lock_unlock(&lock);
}
void detroit_pipeline_took(uint64_t start) {
    if (wanted)
        record(PIPELINES, start, 5000000);
}
void detroit_frame_shown(uint64_t last) {
    static uint64_t next;
    if (!wanted || !last)
        return;
    record(FRAMES, last, LONG_FRAME_NS);
    if (host_uptime_ns() < next)
        return;
    next = host_uptime_ns() + 1000000000ull;
    Times t[KINDS];
    os_unfair_lock_lock(&lock);
    memcpy(t, times, sizeof t);
    memset(times, 0, sizeof times);
    os_unfair_lock_unlock(&lock);
    if (t[FRAMES].slow)
        rt_log("[hitch] %u of %u frames long, worst %.0f ms; %u pipelines, %u slow, %.0f ms, worst %.0f; "
               "libraries %u, %u slow, %.0f ms; states %u, %u slow, %.0f ms\n",
               t[FRAMES].slow, t[FRAMES].count, t[FRAMES].worst / 1e6,
               t[PIPELINES].count, t[PIPELINES].slow, t[PIPELINES].total / 1e6, t[PIPELINES].worst / 1e6,
               t[LIBRARIES].count, t[LIBRARIES].slow, t[LIBRARIES].total / 1e6,
               t[STATES].count, t[STATES].slow, t[STATES].total / 1e6);
}

// (methods whose names start with "new" return an object the caller owns)
#define OWNED __attribute__((ns_returns_retained))
typedef id (*NewLibrary)(id, SEL, id, NSError **) OWNED;
typedef id (*NewState)(id, SEL, id, id, NSError **) OWNED;
static NewLibrary library;
static OWNED id timed_library(id self, SEL command, id descriptor, NSError *__autoreleasing *error) {
    uint64_t start = host_uptime_ns();
    id made = detroit_library(self, descriptor, ^{ return library(self, command, descriptor, error); });
    record(LIBRARIES, start, 5000000);
    return made;
}
static NewState state[2];
#define TIMED_STATE(n) \
    static OWNED id timed_state_##n(id self, SEL command, id descriptor, id options, NSError **error) { \
        uint64_t start = host_uptime_ns(); \
        id made = state[n](self, command, descriptor, options, error); \
        record(STATES, start, 5000000); \
        return made; \
    }
TIMED_STATE(0)
TIMED_STATE(1)
static void *replace(id object, SEL command, void *with) {
    Method method = class_getInstanceMethod(object_getClass(object), command);
    return method ? (void *)method_setImplementation(method, (IMP)with) : NULL;
}
__attribute__((constructor)) static void start(void) {
    const char *setting = getenv("DETROIT_HITCHES");
#ifdef HOST_IOS
    wanted = !setting || atoi(setting);
#else
    wanted = setting && atoi(setting);
#endif
    if (!wanted && !detroit_library_cache_wanted())
        return;
    @autoreleasepool {   // the driver's compiler is of the same class
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        id compiler = [device newCompilerWithDescriptor:[MTL4CompilerDescriptor new] error:NULL];
        if (!compiler)
            return;
        library = replace(compiler, @selector(newLibraryWithDescriptor:error:), timed_library);
        state[0] = replace(compiler, @selector(newRenderPipelineStateWithDescriptor:compilerTaskOptions:error:), timed_state_0);
        state[1] = replace(compiler, @selector(newComputePipelineStateWithDescriptor:compilerTaskOptions:error:), timed_state_1);
    }
}
