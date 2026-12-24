// Finds frames that flash (DETROIT_FLASHES=<second to start at>, for tests): a small copy of every frame is compared with the frames
// before and after it. A part of the picture that differs strongly from both, while those two agree, is a flash; its
// three frames are saved as pictures in Library/Caches/<data_name>/flashes, and the log gets a line for each. Also a
// line every 2 seconds with how even the frame times are. The copy is made on the GPU and read two frames later, so
// nothing waits for it.
#include "host/time.h"
#include "rt.h"
#include "game.h"
#include <dirent.h>
#include <dlfcn.h>
#include <mach-o/dyld.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vulkan/vulkan.h>

#define WIDTH 960u
#define TILE 32u
#define SLOTS 6          // copies under way
#define HISTORY 5        // frames compared
#define MAX_SAVED 60
static int wanted(void) {
    static int on = -1;
    if (on < 0) {
        const char *setting = getenv("DETROIT_FLASHES");
        on = setting ? atoi(setting) : 0;
    }
    return on;
}
static VkInstance instance;
static VkPhysicalDevice gpu;
static VkDevice device;
static VkSwapchainKHR swapchain;
static VkExtent2D extent;
static VkFormat format;
static int ready;   // 0: not set up for this swapchain, -1: failed

void I_vulkan_1_dll_vkCreateInstance(CPU *c);
void D_vulkan_1_dll_vkCreateInstance(CPU *c) {
    uint64_t out = A2;
    I_vulkan_1_dll_vkCreateInstance(c);
    if (!(uint32_t)C.rax)
        instance = (VkInstance)rd64(out);
}
void I_vulkan_1_dll_vkCreateDevice(CPU *c);
void D_vulkan_1_dll_vkCreateDevice(CPU *c) {
    uint64_t out = A3, physical = A0;
    I_vulkan_1_dll_vkCreateDevice(c);
    if (!(uint32_t)C.rax) {
        gpu = (VkPhysicalDevice)physical;
        device = (VkDevice)rd64(out);
    }
}
void I_vulkan_1_dll_vkCreateSwapchainKHR(CPU *c);
void D_vulkan_1_dll_vkCreateSwapchainKHR(CPU *c) {
    uint64_t info = A1, out = A3;
    I_vulkan_1_dll_vkCreateSwapchainKHR(c);
    if ((uint32_t)C.rax || !wanted())
        return;
    const VkSwapchainCreateInfoKHR *create = (const VkSwapchainCreateInfoKHR *)(uintptr_t)info;
    extent = create->imageExtent;
    format = create->imageFormat;
    swapchain = (VkSwapchainKHR)rd64(out);
    ready = 0;   // (what belonged to an earlier one is left behind: tests only)
}

static PFN_vkVoidFunction proc(const char *name) {
    static PFN_vkGetInstanceProcAddr get;
    for (uint32_t i = 0; !get && i < _dyld_image_count(); i++) {
        const char *image = _dyld_get_image_name(i);
#ifdef HOST_IOS
        if (!image || !strstr(image, "libvulkan_kosmickrisp"))
            continue;
        const char *symbol = "vk_icdGetInstanceProcAddr";
#else
        if (!image || !strstr(image, "libvulkan.1"))
            continue;
        const char *symbol = "vkGetInstanceProcAddr";
#endif
        void *library = dlopen(image, RTLD_NOW | RTLD_NOLOAD);
        get = library ? (PFN_vkGetInstanceProcAddr)dlsym(library, symbol) : NULL;
    }
    return get ? get(instance, name) : NULL;
}
#define F(name) static PFN_##name name##_; if (!name##_) name##_ = (PFN_##name)proc(#name)

typedef struct {
    VkImage image;
    VkBuffer buffer, whole;
    VkCommandBuffer commands;
    VkFence fence;
    VkSemaphore done;
    uint8_t *pixels, *whole_pixels;   // (the frame at its full size: read only when something was found in it)
    uint64_t number;
    int busy;
} Slot;
static Slot slots[SLOTS];
static uint32_t height;
static VkImage images[16];
static uint8_t *history[HISTORY];
static float (*means[HISTORY])[3];
static uint64_t numbers[HISTORY];

static uint32_t memory_type(uint32_t bits, uint32_t flags) {
    F(vkGetPhysicalDeviceMemoryProperties);
    VkPhysicalDeviceMemoryProperties p;
    vkGetPhysicalDeviceMemoryProperties_(gpu, &p);
    for (uint32_t i = 0; i < p.memoryTypeCount; i++)
        if ((bits >> i & 1) && (p.memoryTypes[i].propertyFlags & flags) == flags)
            return i;
    return 0;
}
static int set_up(void) {
    F(vkGetSwapchainImagesKHR); F(vkCreateImage); F(vkGetImageMemoryRequirements); F(vkAllocateMemory);
    F(vkBindImageMemory); F(vkCreateBuffer); F(vkGetBufferMemoryRequirements); F(vkBindBufferMemory); F(vkMapMemory);
    F(vkCreateCommandPool); F(vkAllocateCommandBuffers); F(vkCreateFence); F(vkCreateSemaphore);
    if (!vkGetSwapchainImagesKHR_ || !vkCreateImage_ || !vkCreateSemaphore_)
        return -1;
    height = extent.height * WIDTH / extent.width;
    uint32_t count = 16;
    vkGetSwapchainImagesKHR_(device, swapchain, &count, images);
    VkCommandPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL,
                                          VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, 0 };
    VkCommandPool pool;
    if (vkCreateCommandPool_(device, &pool_info, NULL, &pool))
        return -1;
    for (int i = 0; i < SLOTS; i++) {
        Slot *s = &slots[i];
        memset(s, 0, sizeof *s);
        VkImageCreateInfo image = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, NULL, 0, VK_IMAGE_TYPE_2D, format,
                                    { WIDTH, height, 1 }, 1, 1, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
                                    VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                    VK_SHARING_MODE_EXCLUSIVE, 0, NULL, VK_IMAGE_LAYOUT_UNDEFINED };
        VkBufferCreateInfo buffer = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, WIDTH * height * 4,
                                      VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
        if (vkCreateImage_(device, &image, NULL, &s->image) || vkCreateBuffer_(device, &buffer, NULL, &s->buffer))
            return -1;
        VkMemoryRequirements need;
        VkDeviceMemory memory;
        vkGetImageMemoryRequirements_(device, s->image, &need);
        VkMemoryAllocateInfo allocate = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, need.size,
                                          memory_type(need.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
        if (vkAllocateMemory_(device, &allocate, NULL, &memory) || vkBindImageMemory_(device, s->image, memory, 0))
            return -1;
        vkGetBufferMemoryRequirements_(device, s->buffer, &need);
        allocate.allocationSize = need.size;
        allocate.memoryTypeIndex = memory_type(need.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                                        VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (vkAllocateMemory_(device, &allocate, NULL, &memory) || vkBindBufferMemory_(device, s->buffer, memory, 0) ||
            vkMapMemory_(device, memory, 0, VK_WHOLE_SIZE, 0, (void **)&s->pixels))
            return -1;
        buffer.size = (VkDeviceSize)extent.width * extent.height * 4;
        if (vkCreateBuffer_(device, &buffer, NULL, &s->whole))
            return -1;
        vkGetBufferMemoryRequirements_(device, s->whole, &need);
        allocate.allocationSize = need.size;
        if (vkAllocateMemory_(device, &allocate, NULL, &memory) || vkBindBufferMemory_(device, s->whole, memory, 0) ||
            vkMapMemory_(device, memory, 0, VK_WHOLE_SIZE, 0, (void **)&s->whole_pixels))
            return -1;
        VkCommandBufferAllocateInfo commands = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, pool,
                                                 VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
        VkFenceCreateInfo fence = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, 0 };
        VkSemaphoreCreateInfo semaphore = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, NULL, 0 };
        if (vkAllocateCommandBuffers_(device, &commands, &s->commands) ||
            vkCreateFence_(device, &fence, NULL, &s->fence) ||
            vkCreateSemaphore_(device, &semaphore, NULL, &s->done))
            return -1;
    }
    uint32_t tiles = (WIDTH / TILE) * (height / TILE);
    for (int i = 0; i < HISTORY; i++) {
        free(history[i]);
        free(means[i]);
        history[i] = malloc(WIDTH * height * 4);
        means[i] = calloc(tiles, sizeof *means[i]);
        numbers[i] = 0;
    }
    static int emptied;
    char old[1024];
    snprintf(old, sizeof old, "%s/Library/Caches/%s/flashes", getenv("HOME"), rt_game.data_name);
    DIR *folder = emptied++ ? NULL : opendir(old);   // (the pictures of an earlier run)
    for (struct dirent *e; folder && (e = readdir(folder));)
        if (strstr(e->d_name, ".ppm"))
            unlinkat(dirfd(folder), e->d_name, 0);
    if (folder)
        closedir(folder);
    rt_log("[flashes] looking at every frame, %ux%u of %ux%u\n", WIDTH, height, extent.width, extent.height);
    return 1;
}

static void save(const uint8_t *pixels, uint32_t across, uint32_t down, const char *part, uint64_t number) {
    char path[1024];
    snprintf(path, sizeof path, "%s/Library/Caches/%s/flashes", getenv("HOME"), rt_game.data_name);
    mkdir(path, 0755);
    size_t end = strlen(path);
    snprintf(path + end, sizeof path - end, "/%06llu-%s.ppm", (unsigned long long)number, part);
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P6\n%u %u\n255\n", across, down);
    int bgra = format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_B8G8R8A8_SRGB;
    uint8_t *row = malloc(across * 3);
    for (uint32_t y = 0; y < down; y++) {
        for (uint32_t x = 0; x < across; x++) {
            const uint8_t *p = pixels + 4 * ((size_t)y * across + x);
            row[3 * x] = p[bgra ? 2 : 0], row[3 * x + 1] = p[1], row[3 * x + 2] = p[bgra ? 0 : 2];
        }
        fwrite(row, 3, across, f);
    }
    free(row);
    fclose(f);
}
static float apart(const float *a, const float *b) {
    float most = 0;
    for (int i = 0; i < 3; i++) {
        float d = a[i] > b[i] ? a[i] - b[i] : b[i] - a[i];
        most = d > most ? d : most;
    }
    return most;
}
static int purple_by(const uint8_t *p) { return (p[0] < p[2] ? p[0] : p[2]) - p[1]; }
// history[0] is the newest
static void compare(const Slot *s) {
    uint8_t *oldest = history[HISTORY - 1];
    float(*oldest_means)[3] = means[HISTORY - 1];
    memmove(history + 1, history, (HISTORY - 1) * sizeof *history);
    memmove(means + 1, means, (HISTORY - 1) * sizeof *means);
    memmove(numbers + 1, numbers, (HISTORY - 1) * sizeof *numbers);
    history[0] = oldest;
    means[0] = oldest_means;
    numbers[0] = s->number;
    memcpy(oldest, s->pixels, WIDTH * height * 4);
    uint32_t across = WIDTH / TILE, tiles = across * (height / TILE);
    memset(oldest_means, 0, tiles * sizeof *oldest_means);
    for (uint32_t y = 0; y < height / TILE * TILE; y++)
        for (uint32_t x = 0; x < WIDTH; x++)
            for (int i = 0; i < 3; i++)
                oldest_means[y / TILE * across + x / TILE][i] += oldest[4 * (y * WIDTH + x) + i] / (float)(TILE * TILE);
    static int saved, wholes;
    static uint64_t from;
    if (!from)
        from = host_uptime_ns() + 1000000000ull * (uint64_t)wanted();
    if (host_uptime_ns() < from)
        return;
    for (int gap = 2; gap < HISTORY; gap++) {   // flashes of one to three frames
        if (!numbers[gap] || numbers[0] - numbers[gap] != (uint64_t)gap)
            break;
        uint32_t flashing = 0, purple = 0, left = WIDTH, right = 0, top = height, bottom = 0;
        for (uint32_t i = 0; i < tiles; i++) {
            float before = apart(means[1][i], means[gap][i]), after = apart(means[1][i], means[0][i]);
            float least = before < after ? before : after;
            flashing += least > 20 && apart(means[0][i], means[gap][i]) < least / 3;
        }
        for (uint32_t i = 0; i < WIDTH * height; i++) {   // pixels that are purple in this frame only
            if (purple_by(history[1] + 4 * i) < 45 || purple_by(history[0] + 4 * i) > 15 ||
                purple_by(history[gap] + 4 * i) > 15)
                continue;
            uint32_t x = i % WIDTH, y = i / WIDTH;
            purple++;
            left = x < left ? x : left, right = x > right ? x : right;
            top = y < top ? y : top, bottom = y > bottom ? y : bottom;
        }
        if (purple < 12 && flashing < tiles / 12)
            continue;
        rt_log("[flash] frame %llu: %u of %u parts, %u purple pixels in %u,%u to %u,%u, %d frame(s)%s\n",
               (unsigned long long)numbers[1], flashing, tiles, purple, left, top, right, bottom, gap - 1,
               saved < MAX_SAVED ? ", saved" : "");
        if (saved++ < MAX_SAVED) {
            save(history[gap], WIDTH, height, "a-before", numbers[1]);
            save(history[1], WIDTH, height, "b-flash", numbers[1]);
            save(history[0], WIDTH, height, "c-after", numbers[1]);
            const Slot *full = &slots[numbers[1] % SLOTS];
            if (purple >= 12 && wholes < 12 && !full->busy && full->number == numbers[1]) {
                save(full->whole_pixels, extent.width, extent.height, "d-whole", numbers[1]);
                wholes++;
            }
        }
        break;
    }
}
static void frame_times(void) {
    static uint64_t last, started;
    static uint32_t count, late, early;
    static double worst;
    uint64_t now = host_uptime_ns();
    double took = last ? (now - last) / 1e6 : 0;
    last = now;
    count++;
    late += took > 40;
    early += took > 0 && took < 26;
    worst = took > worst ? took : worst;
    if (now - started < 2000000000ull)
        return;
    if (started)
        rt_log("[pace] %u frames in %.2f s, %u over 40 ms, %u under 26 ms, worst %.0f ms\n", count,
               (now - started) / 1e9, late, early, worst);
    started = now;
    count = late = early = 0;
    worst = 0;
}

// Before the game's present: the copy waits for what the present would wait for, and the present for the copy.
void detroit_look_for_flashes(CPU *c) {
    static uint64_t number;
    number++;
    if (!wanted())
        return;
    frame_times();
    if (!ready && swapchain && device)
        ready = set_up();
    const VkPresentInfoKHR *info = (const VkPresentInfoKHR *)(uintptr_t)A1;
    if (ready < 0 || info->swapchainCount != 1 || info->pSwapchains[0] != swapchain || info->waitSemaphoreCount > 8)
        return;
    F(vkGetFenceStatus); F(vkResetFences); F(vkBeginCommandBuffer); F(vkCmdPipelineBarrier); F(vkCmdBlitImage);
    F(vkCmdCopyImageToBuffer); F(vkEndCommandBuffer); F(vkQueueSubmit);
    for (;;) {   // finished copies, oldest first
        Slot *first = NULL;
        for (int i = 0; i < SLOTS; i++)
            if (slots[i].busy && (!first || slots[i].number < first->number))
                first = &slots[i];
        if (!first || vkGetFenceStatus_(device, first->fence) != VK_SUCCESS)
            break;
        vkResetFences_(device, 1, &first->fence);
        first->busy = 0;
        compare(first);
    }
    Slot *s = &slots[number % SLOTS];
    if (s->busy)
        return;
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL,
                                       VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    vkBeginCommandBuffer_(s->commands, &begin);
    VkImage shown = images[info->pImageIndices[0]];
    VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    VkImageMemoryBarrier b[2] = {
        { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
          VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, ~0u, ~0u, shown, all },
        { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, NULL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
          VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, ~0u, ~0u, s->image, all } };
    vkCmdPipelineBarrier_(s->commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0,
                          NULL, 2, b);
    VkImageBlit blit = { { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                         { { 0, 0, 0 }, { (int32_t)extent.width, (int32_t)extent.height, 1 } },
                         { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
                         { { 0, 0, 0 }, { (int32_t)WIDTH, (int32_t)height, 1 } } };
    vkCmdBlitImage_(s->commands, shown, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s->image,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
    b[1].srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    b[1].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    b[1].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    b[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    vkCmdPipelineBarrier_(s->commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0,
                          NULL, 1, b + 1);
    VkBufferImageCopy region = { 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { WIDTH, height, 1 } };
    vkCmdCopyImageToBuffer_(s->commands, s->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s->buffer, 1, &region);
    region.imageExtent = (VkExtent3D){ extent.width, extent.height, 1 };
    vkCmdCopyImageToBuffer_(s->commands, shown, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, s->whole, 1, &region);
    VkMemoryBarrier host = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT,
                             VK_ACCESS_HOST_READ_BIT };
    vkCmdPipelineBarrier_(s->commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, NULL,
                          0, NULL);
    b[0].srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    b[0].dstAccessMask = 0;
    b[0].oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    b[0].newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    vkCmdPipelineBarrier_(s->commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0,
                          NULL, 1, b);
    vkEndCommandBuffer_(s->commands);
    VkPipelineStageFlags stages[8];
    for (int i = 0; i < 8; i++)
        stages[i] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, info->waitSemaphoreCount, info->pWaitSemaphores,
                            stages, 1, &s->commands, 1, &s->done };
    if (vkQueueSubmit_((VkQueue)A0, 1, &submit, s->fence))
        return;
    s->busy = 1;
    s->number = number;
    static VkPresentInfoKHR present;   // (read by the runtime right after this)
    present = *info;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &s->done;
    A1 = (uint64_t)(uintptr_t)&present;
}
