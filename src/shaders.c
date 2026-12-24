// Detroit makes about 100,000 pipelines at its first start (ShaderCache/*PipelineStates.bin). Settings of the Vulkan
// driver for that, and a window that keeps responding meanwhile: the game's first thread makes pipelines too.
#include "cocoa.h"
#include "game.h"
#include "host/time.h"
#include "rt.h"
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

__attribute__((constructor)) static void shader_cache_settings(void) {
    const char *home = getenv("HOME");
    if (home) {   // a cache of the game's own: the shared one drops shaders at 1 GB, counting other games' too
        char folder[PATH_MAX];
        snprintf(folder, sizeof folder, "%s/Library/Caches/%s", home, rt_game.data_name);
        setenv("MESA_SHADER_CACHE_DIR", folder, 0);
    }
    setenv("MESA_SHADER_CACHE_MAX_SIZE", "10G", 0);
    setenv("KK_LIBRARY_CACHE", "1", 0);   // pipelines with the same shader share its compiled library
    setenv("KK_LIBRARY_CACHE_LIMIT", "2000", 0);
}

#define PUMP_INTERVAL_NS 30000000
#ifdef HOST_IOS
#define LOG_INTERVAL 100   // (a phone takes much longer)
#else
#define LOG_INTERVAL 2000
#endif
static _Atomic uint32_t pipelines, destroyed;
static _Atomic uint64_t last_present;
// for src/ios_loading.c: how many pipelines were made, and how long ago the game last showed a frame (0: none yet)
uint32_t detroit_pipelines_made(void) { return atomic_load(&pipelines); }
uint64_t detroit_ns_since_present(void) {
    uint64_t at = atomic_load(&last_present);
    return at ? host_uptime_ns() - at : 0;
}
void detroit_frame_shown(uint64_t last);        // src/hitches.c
void detroit_pipeline_took(uint64_t start);
void detroit_look_for_flashes(CPU *c);          // src/flashes.c
void I_vulkan_1_dll_vkQueuePresentKHR(CPU *c);
void D_vulkan_1_dll_vkQueuePresentKHR(CPU *c) {
    detroit_look_for_flashes(c);
    I_vulkan_1_dll_vkQueuePresentKHR(c);
    detroit_frame_shown(atomic_exchange(&last_present, host_uptime_ns()));
}
static void pipeline_made(void) {
    uint32_t count = atomic_fetch_add(&pipelines, 1) + 1;
    if (count % LOG_INTERVAL == 0)
        rt_log("[game] %u pipelines made, %u destroyed\n", count, atomic_load(&destroyed));
    static uint64_t next_pump;   // only the main thread uses it
    if (pthread_main_np() && host_uptime_ns() >= next_pump) {
        cocoa_pump(0);
        next_pump = host_uptime_ns() + PUMP_INTERVAL_NS;
    }
}
// The game destroys the pipelines it prepares and keeps its VkPipelineCache, which holds every one of them complete
// (more than 60 GB). Without a cache of the game's, the driver uses its own: that one keeps only the pipelines that
// exist, and the rest on disk.
#define PIPELINES(name) \
    void I_vulkan_1_dll_##name(CPU *c); \
    void D_vulkan_1_dll_##name(CPU *c) { \
        A1 = 0; \
        uint64_t start = host_uptime_ns(); \
        I_vulkan_1_dll_##name(c); \
        detroit_pipeline_took(start); \
        pipeline_made(); \
    }
PIPELINES(vkCreateGraphicsPipelines)
PIPELINES(vkCreateComputePipelines)
void I_vulkan_1_dll_vkDestroyPipeline(CPU *c);
void D_vulkan_1_dll_vkDestroyPipeline(CPU *c) {
    if (A1)
        atomic_fetch_add(&destroyed, 1);
    I_vulkan_1_dll_vkDestroyPipeline(c);
}

// The black bars above and below the 16:9 picture: the game clears the upper one, then the lower one, then draws the
// picture. Where the bars' height is not a whole number (window height 2340: 157.5) one row between the picture and the
// lower bar is never written and shows as a bright line. The lower bar starts one row higher here; the picture is drawn
// over it.
void I_vulkan_1_dll_vkCmdClearAttachments(CPU *c);
void D_vulkan_1_dll_vkCmdClearAttachments(CPU *c) {
    static _Thread_local uint32_t upper_width, upper_height;
    uint64_t rect = rd64(C.rsp + 0x28);   // VkClearRect: x, y, width, height, layers (5th argument)
    if ((uint32_t)A1 != 1 || (uint32_t)A3 != 1 || rd32(A2) != 1 || rd32(rect) != 0) {
        upper_width = 0;
        I_vulkan_1_dll_vkCmdClearAttachments(c);
        return;
    }
    uint32_t y = rd32(rect + 4), width = rd32(rect + 8), height = rd32(rect + 12);
    int lower = y > height && upper_width == width && height + 1 >= upper_height && height <= upper_height + 1;
    if (lower) {
        wr32(rect + 4, y - 1);
        wr32(rect + 12, height + 1);
    }
    I_vulkan_1_dll_vkCmdClearAttachments(c);
    if (lower) {
        wr32(rect + 4, y);
        wr32(rect + 12, height);
    }
    upper_width = y == 0 ? width : 0;
    upper_height = height;
}
