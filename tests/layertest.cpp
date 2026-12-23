// Renders in a window, or without one if built without SDL, and measures what the
// layer does: frame rate and the time from the start of a frame until the GPU
// has finished it. With "shown" as last argument it is the time until the frame
// is on the display. Without SDL it needs VK_EXT_headless_surface, which NVIDIA's
// driver does not have.
//   layertest <frames> <gpu work> [present mode 0-3] [shown]
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>
#include <vulkan/vulkan.h>
#ifdef WITH_SDL
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#endif

#define VK(call) do { VkResult r_ = (call); if (r_ < 0) { printf("%s = %d (line %d)\n", #call, r_, __LINE__); exit(1); } } while (0)
using Clock = std::chrono::steady_clock;
static double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

int main(int argc, char **argv)
{
    const int frames = argc > 1 ? atoi(argv[1]) : 300;
    const int work = argc > 2 ? atoi(argv[2]) : 20;
    const auto mode = VkPresentModeKHR(argc > 3 ? atoi(argv[3]) : 0);
    const bool shown = argc > 4 && !strcmp(argv[4], "shown");

    VkApplicationInfo app {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_1;
#ifdef WITH_SDL
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        printf("SDL: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window *window = SDL_CreateWindow("layertest", 1280, 720, SDL_WINDOW_VULKAN);
    Uint32 extensions = 0;
    const char *const *iext = SDL_Vulkan_GetInstanceExtensions(&extensions);
#else
    const uint32_t extensions = 2;
    const char *iext[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME};
#endif
    VkInstanceCreateInfo ici {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    ici.enabledExtensionCount = extensions;
    ici.ppEnabledExtensionNames = iext;
    VkInstance instance;
    VK(vkCreateInstance(&ici, nullptr, &instance));
    uint32_t n = 1;
    VkPhysicalDevice physical;
    VK(vkEnumeratePhysicalDevices(instance, &n, &physical));

    const float priority = 1;
    VkDeviceQueueCreateInfo qci {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qci.queueCount = 1;
    qci.pQueuePriorities = &priority;
    const char *dext[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME, VK_KHR_PRESENT_ID_EXTENSION_NAME,
                          VK_KHR_PRESENT_WAIT_EXTENSION_NAME};
    VkPhysicalDevicePresentWaitFeaturesKHR waitFeature {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR, nullptr, VK_TRUE};
    VkPhysicalDevicePresentIdFeaturesKHR idFeature {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR, &waitFeature, VK_TRUE};
    VkPhysicalDeviceFeatures features {};
    features.samplerAnisotropy = VK_TRUE;
    VkDeviceCreateInfo dci {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dci.queueCreateInfoCount = 1;
    dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = shown ? 3 : 1;
    dci.pNext = shown ? &idFeature : nullptr;
    dci.ppEnabledExtensionNames = dext;
    dci.pEnabledFeatures = &features;
    VkDevice device;
    VK(vkCreateDevice(physical, &dci, nullptr, &device));
    VkQueue queue;
    vkGetDeviceQueue(device, 0, 0, &queue);

    VkSurfaceKHR surface;
#ifdef WITH_SDL
    if (!SDL_Vulkan_CreateSurface(window, instance, nullptr, &surface)) {
        printf("SDL: %s\n", SDL_GetError());
        return 1;
    }
#else
    const VkHeadlessSurfaceCreateInfoEXT hci {VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};
    const auto createSurface = PFN_vkCreateHeadlessSurfaceEXT(
        vkGetInstanceProcAddr(instance, "vkCreateHeadlessSurfaceEXT"));
    VK(createSurface(instance, &hci, nullptr, &surface));
#endif
    VkBool32 supported;
    VK(vkGetPhysicalDeviceSurfaceSupportKHR(physical, 0, surface, &supported));

    VkSwapchainCreateInfoKHR sci {VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    sci.surface = surface;
    sci.minImageCount = 4;
    sci.imageFormat = VK_FORMAT_B8G8R8A8_UNORM;
    sci.imageExtent = {1280, 720};
    sci.imageArrayLayers = 1;
    sci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    sci.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    sci.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    sci.presentMode = mode;
    VkSwapchainKHR swapchain;
    VK(vkCreateSwapchainKHR(device, &sci, nullptr, &swapchain));
    uint32_t count = 0;
    vkGetSwapchainImagesKHR(device, swapchain, &count, nullptr);
    std::vector<VkImage> images(count);
    vkGetSwapchainImagesKHR(device, swapchain, &count, images.data());

    VkSamplerCreateInfo samp {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    samp.magFilter = samp.minFilter = VK_FILTER_LINEAR;
    samp.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    samp.maxLod = 10;
    VkSampler sampler;
    VK(vkCreateSampler(device, &samp, nullptr, &sampler));
    vkDestroySampler(device, sampler, nullptr);

    // Three frames in flight, as many games do
    constexpr int kFlight = 3;
    VkCommandPoolCreateInfo pci {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool;
    VK(vkCreateCommandPool(device, &pci, nullptr, &pool));
    VkCommandBuffer cmd[kFlight];
    VkCommandBufferAllocateInfo cai {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool,
                                     VK_COMMAND_BUFFER_LEVEL_PRIMARY, kFlight};
    VK(vkAllocateCommandBuffers(device, &cai, cmd));
    VkFence fence[kFlight];
    VkSemaphore acquired[kFlight], rendered[16];
    VkFenceCreateInfo fci {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, VK_FENCE_CREATE_SIGNALED_BIT};
    VkSemaphoreCreateInfo semci {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (int i = 0; i < kFlight; ++i) {
        VK(vkCreateFence(device, &fci, nullptr, &fence[i]));
        VK(vkCreateSemaphore(device, &semci, nullptr, &acquired[i]));
    }
    for (auto &s : rendered)
        VK(vkCreateSemaphore(device, &semci, nullptr, &s));

    const auto waitForPresent =
        PFN_vkWaitForPresentKHR(vkGetDeviceProcAddr(device, "vkWaitForPresentKHR"));
    // A thread of its own notes when a frame is finished
    struct Frame { int number; Clock::time_point start; };
    constexpr int kFences = 32;
    VkFence done[kFences];
    fci.flags = 0;
    for (auto &f : done)
        VK(vkCreateFence(device, &fci, nullptr, &f));
    std::deque<Frame> open;
    std::mutex mutex;
    std::condition_variable changed;
    double latency = 0;
    int measured = 0;
    std::thread watcher([&] {
        for (;;) {
            std::unique_lock lock(mutex);
            changed.wait(lock, [&] { return !open.empty(); });
            const Frame frame = open.front();
            lock.unlock();
            if (frame.number < 0)
                return;
            const VkFence f = done[frame.number % kFences];
            VK(vkWaitForFences(device, 1, &f, VK_TRUE, UINT64_MAX));
            if (shown)
                VK(waitForPresent(device, swapchain, uint64_t(frame.number) + 1, UINT64_MAX));
            if (frame.number >= frames / 4) {
                latency += ms(Clock::now() - frame.start);
                ++measured;
            }
            vkResetFences(device, 1, &f);
            lock.lock();
            open.pop_front();
            changed.notify_all();
        }
    });

    Clock::time_point begin;
    for (int f = 0; f < frames; ++f) {
        if (f == frames / 4)
            begin = Clock::now();
#ifdef WITH_SDL
        for (SDL_Event event; SDL_PollEvent(&event);) { }
#endif
        {
            // The fences of the thread are used again, it must not fall behind
            std::unique_lock lock(mutex);
            changed.wait(lock, [&] { return open.size() < kFences - 1; });
        }
        const auto start = Clock::now(); // the game would read the input here
        const int i = f % kFlight;
        VK(vkWaitForFences(device, 1, &fence[i], VK_TRUE, UINT64_MAX));
        vkResetFences(device, 1, &fence[i]);
        uint32_t index;
        VK(vkAcquireNextImageKHR(device, swapchain, UINT64_MAX, acquired[i], VK_NULL_HANDLE, &index));

        VkCommandBufferBeginInfo bbi {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VK(vkBeginCommandBuffer(cmd[i], &bbi));
        VkImageMemoryBarrier b {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b.image = images[index];
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdPipelineBarrier(cmd[i], VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             0, 0, nullptr, 0, nullptr, 1, &b);
        for (int w = 0; w < work; ++w) {
            const VkClearColorValue color {{float(w) / float(work), 0.4f, 0.2f, 1}};
            vkCmdClearColorImage(cmd[i], images[index], b.newLayout, &color, 1, &b.subresourceRange);
        }
        b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        b.dstAccessMask = 0;
        b.oldLayout = b.newLayout;
        b.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        vkCmdPipelineBarrier(cmd[i], VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        VK(vkEndCommandBuffer(cmd[i]));

        const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        const VkSubmitInfo si {VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 1, &acquired[i], &stage, 1,
                               &cmd[i], 1, &rendered[index]};
        VK(vkQueueSubmit(queue, 1, &si, fence[i]));
        VK(vkQueueSubmit(queue, 0, nullptr, done[f % kFences]));
        const uint64_t id = uint64_t(f) + 1;
        const VkPresentIdKHR pid {VK_STRUCTURE_TYPE_PRESENT_ID_KHR, nullptr, 1, &id};
        const VkPresentInfoKHR pi {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, shown ? &pid : nullptr, 1,
                                   &rendered[index], 1, &swapchain, &index, nullptr};
        {
            // The layer may wait inside of the present, the watcher must not
            std::lock_guard lock(mutex);
            open.push_back({f, start});
        }
        changed.notify_all();
        VK(vkQueuePresentKHR(queue, &pi));
    }
    const double total = ms(Clock::now() - begin);
    {
        std::lock_guard lock(mutex);
        open.push_back({-1, {}});
    }
    changed.notify_all();
    watcher.join();
    vkDeviceWaitIdle(device);
    printf("%.1f fps, %.2f ms latency\n", (frames - frames / 4) * 1000.0 / total, latency / measured);
    vkDestroySwapchainKHR(device, swapchain, nullptr);
    for (int i = 0; i < kFlight; ++i) {
        vkDestroyFence(device, fence[i], nullptr);
        vkDestroySemaphore(device, acquired[i], nullptr);
    }
    for (auto &s : rendered)
        vkDestroySemaphore(device, s, nullptr);
    for (auto &f : done)
        vkDestroyFence(device, f, nullptr);
    vkDestroyCommandPool(device, pool, nullptr);
    vkDestroyDevice(device, nullptr);
    vkDestroySurfaceKHR(instance, surface, nullptr);
    vkDestroyInstance(instance, nullptr);
}
