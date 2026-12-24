// The game's shader preparation (F_14019f990): at its first start the Windows game makes all 99,453 pipelines of
// ShaderCache/*PipelineStates.bin, two lists of 240-byte records, to fill the graphics driver's cache. That takes a
// phone hours, so here it is optional, can be stopped at any time, and goes on where it stopped (patches.txt has the
// four places). iOS asks at the start (src/ios_loading.c); on the Mac DETROIT_PREPARE_SHADERS=1 turns it on.
// For tests: DETROIT_PREPARE_COUNT=n stops by itself after n pipelines, DETROIT_PREPARE_FROM=n starts there and leaves
// the saved position alone.
#include "game.h"
#include "host/time.h"
#include "prepare_shaders.h"
#include "rt.h"
#include <limits.h>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>
#include <unistd.h>

#define RECORD_SIZE 0xf0
#define RENDERER 0x142a17300ull        // pointer to the Vulkan renderer
#define JOBS_WAITING 0x90c0            // in the renderer: pipelines queued for the game's worker threads
#define MADE_COUNTER 0x142b1f390ull    // pipelines made, for the game's own progress text
#define MAX_JOBS 64                    // (the game queues all of them at once, each with its shaders in memory)
#define SAVE_INTERVAL_NS 2000000000ull

static const uint32_t list_size[2] = { 46576, 52877 };   // until the game has read the real ones
static uint32_t finished[2];                             // records done in each list, from the start
static _Atomic uint32_t done, started_at;
static _Atomic int running, stop;
static int list;
static uint32_t list_count, limit;
static uint64_t next_save;
static const char *from;

// The driver keeps what it made on disk by its own build, and Metal by the system's: with another one all is made anew
static void cache_key(char *key, size_t size) {
    char os[64] = "";
    size_t length = sizeof os;
    sysctlbyname("kern.osversion", os, &length, NULL, 0);
#ifdef HOST_IOS
    snprintf(key, size, "%s-libraries-", os);   // src/library_cache.c has them all since then
#else
    snprintf(key, size, "%s-", os);
#endif
    for (uint32_t i = 0; i < _dyld_image_count(); i++) {
        const char *name = _dyld_get_image_name(i);
        if (!name || !strstr(name, "libvulkan_kosmickrisp"))
            continue;
        const struct mach_header_64 *header = (const struct mach_header_64 *)_dyld_get_image_header(i);
        const struct load_command *command = (const struct load_command *)(header + 1);
        for (uint32_t n = 0; n < header->ncmds; n++) {
            if (command->cmd == LC_UUID)
                for (int b = 0; b < 16; b++) {
                    size_t used = strlen(key);
                    snprintf(key + used, size - used, "%02x", ((const struct uuid_command *)command)->uuid[b]);
                }
            command = (const struct load_command *)((const char *)command + command->cmdsize);
        }
        return;
    }
}
// next to the driver's cache: whatever empties Library/Caches takes the position with it
static int position_file(char *path, size_t size) {
    const char *home = getenv("HOME");
    return home && snprintf(path, size, "%s/Library/Caches/%s/shaders-prepared.txt", home, rt_game.data_name) < (int)size;
}
static void load_position(void) {
    char path[PATH_MAX], key[128], saved[128];
    uint32_t a, b;
    if ((from = getenv("DETROIT_PREPARE_FROM"))) {
        a = (uint32_t)strtoul(from, NULL, 10);
        finished[0] = a < list_size[0] ? a : list_size[0];
        finished[1] = a - finished[0];
        atomic_store(&done, a);
        return;
    }
    FILE *f = position_file(path, sizeof path) ? fopen(path, "r") : NULL;
    if (!f)
        return;
    cache_key(key, sizeof key);
    if (fscanf(f, "%127s %u %u", saved, &a, &b) == 3 && !strcmp(saved, key)) {
        finished[0] = a;
        finished[1] = b;
        atomic_store(&done, a + b);
    }
    fclose(f);
}
static void save_position(void) {
    char path[PATH_MAX], new_path[PATH_MAX + 8], key[128];
    if (from || !position_file(path, sizeof path))
        return;
    snprintf(new_path, sizeof new_path, "%s.new", path);
    FILE *f = fopen(new_path, "w");
    if (!f)
        return;
    cache_key(key, sizeof key);
    int good = fprintf(f, "%s %u %u\n", key, finished[0], finished[1]) > 0;
    if (!fclose(f) && good)
        rename(new_path, path);
}

DetroitPreparation detroit_preparation(void) {
    return (DetroitPreparation){ .running = atomic_load(&running), .stopping = atomic_load(&stop),
                                 .done = atomic_load(&done), .started_at = atomic_load(&started_at),
                                 .total = list_size[0] + list_size[1] };
}
void detroit_stop_preparing(void) { atomic_store(&stop, 1); }

// patches.txt 140134217 and 14085f972: before the renderer's "the saved pipeline cache is good" flag is read
void detroit_accept_pipeline_cache(uint64_t renderer) {
    static int asked, prepare;
    if (!asked) {
        asked = 1;
        load_position();
        uint32_t total = list_size[0] + list_size[1];
        const char *count = getenv("DETROIT_PREPARE_COUNT"), *wanted = getenv("DETROIT_PREPARE_SHADERS");
        limit = count ? (uint32_t)strtoul(count, NULL, 10) : 0;
        if (wanted)
            prepare = atoi(wanted) != 0;
#ifdef HOST_IOS
        else if (atomic_load(&done) < total)
            prepare = detroit_ask_to_prepare(atomic_load(&done), total);
#endif
        rt_log("[shaders] %u of %u prepared%s\n", atomic_load(&done), total, prepare ? ", going on" : "");
        atomic_store(&started_at, atomic_load(&done));
        atomic_store(&running, prepare);
    }
    wr8(renderer + 0xfe59, !prepare);
}

// patches.txt 14019ff34: before a list is walked; the first record to make, and how many there are from there
uint32_t detroit_prepare_list(int which, uint32_t count, uint64_t *record) {
    list = which & 1;
    list_count = count;
    if (count != list_size[list])
        rt_log("[shaders] list %d has %u records\n", list, count);
    uint32_t skip = finished[list] < count ? finished[list] : count;
    *record += (uint64_t)skip * RECORD_SIZE;
    wr32(MADE_COUNTER, rd32(MADE_COUNTER) + skip);
    return atomic_load(&stop) ? 0 : count - skip;
}
static void update_position(uint32_t left, uint32_t waiting) {
    uint32_t queued = list_count - left;
    uint32_t now = queued > waiting ? queued - waiting : 0;
    if (now > finished[list]) {   // (the queue can still hold the end of the list before)
        finished[list] = now;
        atomic_store(&done, finished[0] + finished[1]);
    }
}
// patches.txt 1401a0124: after a record was queued. `left` counts this one too. Returns the count to go on with.
uint32_t detroit_prepare_next(uint32_t left) {
    uint64_t waiting = rd64(RENDERER) + JOBS_WAITING;
    while (rd32(waiting) > MAX_JOBS && !atomic_load(&stop))
        usleep(1000);
    update_position(left - 1, rd32(waiting));
    static uint32_t next_log;
    if (from && atomic_load(&done) >= next_log) {
        rt_log("[shaders] at %u, %.1f s\n", atomic_load(&done), host_uptime_ns() / 1e9);
        next_log = atomic_load(&done) + 500;
    }
    if (limit && atomic_load(&done) - atomic_load(&started_at) >= limit)
        atomic_store(&stop, 1);
    if (host_uptime_ns() >= next_save) {
        save_position();
        next_save = host_uptime_ns() + SAVE_INTERVAL_NS;
    }
    return atomic_load(&stop) ? 1 : left;
}
// patches.txt 1401a018a: the queue is empty
void detroit_prepared(void) {
    if (!atomic_load(&stop)) {   // both lists were walked to their ends
        finished[0] = list_size[0];
        finished[1] = list_size[1];
        atomic_store(&done, finished[0] + finished[1]);
    }
    save_position();
    rt_log("[shaders] %u of %u prepared, %s\n", atomic_load(&done), list_size[0] + list_size[1],
           atomic_load(&stop) ? "stopped" : "all done");
    atomic_store(&running, 0);
}
