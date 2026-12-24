// iOS only: the app's memory and the device's processor load and heat in the log, every few seconds. iOS stops an app at a fixed limit (8.2 GB on a
// 12 GB iPhone with the Increased Memory Limit entitlement), and the GPU's memory counts.
#ifdef HOST_IOS
#include "rt.h"
#include <mach/mach.h>
#include <notify.h>
#include <os/proc.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>

// how busy all cores are, other processes (the shader compiler is one) included, and the heat level (0 is cool)
static void log_load(void) {
    static host_cpu_load_info_data_t before;
    static int heat_token = -1;
    host_cpu_load_info_data_t now;
    mach_msg_type_number_t count = HOST_CPU_LOAD_INFO_COUNT;
    if (host_statistics(mach_host_self(), HOST_CPU_LOAD_INFO, (host_info_t)&now, &count) != KERN_SUCCESS)
        return;
    uint32_t ticks[CPU_STATE_MAX], total = 0;
    for (int i = 0; i < CPU_STATE_MAX; i++)
        total += ticks[i] = now.cpu_ticks[i] - before.cpu_ticks[i];
    before = now;
    if (heat_token < 0)
        notify_register_check("com.apple.system.thermalpressurelevel", &heat_token);
    uint64_t heat = 0;
    notify_get_state(heat_token, &heat);
    if (total)
        rt_log("[load] cores %u%% busy, heat level %llu\n", 100 - 100 * ticks[CPU_STATE_IDLE] / total,
               (unsigned long long)heat);
}
static void *watch_memory(void *unused) {
    (void)unused;
    size_t last = 0;
    for (;;) {
        task_vm_info_data_t info;
        mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
        if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &count) == KERN_SUCCESS) {
            size_t used = (size_t)(info.phys_footprint >> 20);
            if (used > last + 20 || used + 20 < last) {
                rt_log("[memory] %zu MB used, %zu MB left, graphics %lld MB\n", used,
                       (size_t)(os_proc_available_memory() >> 20),
                       (long long)(info.ledger_tag_graphics_footprint >> 20));
                last = used;
            }
        }
        static int rounds;
        if (rounds++ % 5 == 0)
            log_load();
        sleep(last < 3000 ? 2 : 5);
    }
    return NULL;
}
__attribute__((constructor)) static void start_watching_memory(void) {
    pthread_t thread;
    pthread_create(&thread, NULL, watch_memory, NULL);
    pthread_detach(thread);
}
#endif
