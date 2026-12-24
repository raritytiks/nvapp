// Vulkan layer that applies the settings to a game: low latency, frame limits,
// V-Sync, texture filtering and transparency antialiasing. Also covers DirectX
// games, because DXVK and VKD3D-Proton translate them to Vulkan. Both have a queue
// of their own in front of it, which only their settings can shorten (nvapp-run).
//
// Low latency has two ways:
//  - Reflex (Ultra): the driver decides how long the game waits before it starts
//    the next frame (VK_NV_low_latency2). Works in games without Reflex support,
//    the layer sets the markers the driver needs. With V-Sync that alone does
//    not help, frames then wait at the display. So the queue is limited as well.
//  - Queue limit (On, or if the driver has no Reflex): the game waits until the
//    previous frame is on the display (VK_KHR_present_wait), or without V-Sync
//    until the GPU has finished it. So no more than one frame is on its way.

#include "config.h"
#include "focus.h"
#include "sampler.h"
#include "session.h"
#include "transparency.h"

#include <vulkan/vk_layer.h>
#include <vulkan/vulkan.h>

// The headers for windows only need the names of these types
using Display = struct _XDisplay;
using Window = unsigned long;
using VisualID = unsigned long;
struct xcb_connection_t;
using xcb_window_t = uint32_t;
using xcb_visualid_t = uint32_t;
#include <vulkan/vulkan_wayland.h>
#include <vulkan/vulkan_xcb.h>
#include <vulkan/vulkan_xlib.h>

#ifndef VK_KHR_present_wait2 // came with the headers of 1.4.317
struct VkPresentWait2InfoKHR {
    VkStructureType sType;
    const void *pNext;
    uint64_t presentId;
    uint64_t timeout;
};
using PFN_vkWaitForPresent2KHR = VkResult(VKAPI_PTR *)(VkDevice, VkSwapchainKHR, const VkPresentWait2InfoKHR *);
#endif

#include <algorithm>
#include <atomic>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>
#include <shared_mutex>
#include <sys/mman.h>
#include <sys/stat.h>
#include <ctime>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#define LAYER_EXPORT extern "C" __attribute__((visibility("default")))

namespace {

constexpr uint64_t kNsPerSec = 1'000'000'000ull;
constexpr uint64_t kWaitTimeoutNs = 200'000'000ull; // never hang a game

uint64_t nowNs()
{
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return uint64_t(ts.tv_sec) * kNsPerSec + uint64_t(ts.tv_nsec);
}

// ---------------------------------------------------------------------------
// Settings, read again when the file changes so that a running game follows

class LiveSettings {
public:
    LiveSettings() : m_process(currentProcess()), m_path(configPath()) { load(); }

    Settings get()
    {
        const uint64_t now = nowNs();
        std::lock_guard lock(m_mutex);
        if (now - m_checked > kNsPerSec / 2) {
            m_checked = now;
            load();
        }
        return m_settings;
    }

    const ProcessId &process() const { return m_process; }

private:
    void load()
    {
        struct stat st {};
        if (m_path.empty() || stat(m_path.c_str(), &st) != 0) {
            m_settings = {};
            m_mtime = {};
            return;
        }
        if (st.st_mtim.tv_sec == m_mtime.tv_sec && st.st_mtim.tv_nsec == m_mtime.tv_nsec)
            return;
        m_mtime = st.st_mtim;
        std::ifstream file(m_path);
        std::stringstream text;
        text << file.rdbuf();
        m_settings = parseSettings(text.str(), m_process);
    }

    const ProcessId m_process;
    const std::string m_path;
    std::mutex m_mutex;
    Settings m_settings;
    timespec m_mtime {};
    uint64_t m_checked = 0;
};

LiveSettings &settings()
{
    static LiveSettings instance;
    return instance;
}

// ---------------------------------------------------------------------------
// Statistics for the app

class Session {
public:
    ~Session()
    {
        if (m_data) {
            munmap(m_data, sizeof(SessionData));
            unlink(m_file.c_str());
        }
    }

    void present(SessionMode mode, int fpsLimit, VkExtent2D size)
    {
        std::lock_guard lock(m_mutex);
        if (!m_data && !open())
            return;
        const uint64_t now = nowNs();
        if (m_data->lastPresentNs) {
            m_data->frameTimeUs[m_data->frames % kSessionFrames] =
                uint32_t(std::min<uint64_t>((now - m_data->lastPresentNs) / 1000, UINT32_MAX));
        }
        m_data->mode = mode;
        m_data->fpsLimit = uint32_t(fpsLimit);
        m_data->width = size.width;
        m_data->height = size.height;
        m_data->lastPresentNs = now;
        __atomic_store_n(&m_data->frames, m_data->frames + 1, __ATOMIC_RELEASE);
    }

    void latency(uint32_t us)
    {
        std::lock_guard lock(m_mutex);
        if (m_data)
            m_data->latencyUs = us;
    }

private:
    bool open()
    {
        if (m_failed)
            return false;
        m_failed = true; // only one attempt
        const char *cache = std::getenv("XDG_CACHE_HOME");
        const char *home = std::getenv("HOME");
        std::string dir;
        if (cache && *cache == '/')
            dir = cache;
        else if (home)
            dir = std::string(home) + "/.cache";
        else
            return false;
        mkdir(dir.c_str(), 0700);
        dir += "/nvapp";
        mkdir(dir.c_str(), 0700);
        dir += "/sessions";
        mkdir(dir.c_str(), 0700);
        m_file = dir + "/" + std::to_string(getpid());

        const int fd = ::open(m_file.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        if (fd < 0)
            return false;
        void *map = MAP_FAILED;
        if (ftruncate(fd, sizeof(SessionData)) == 0)
            map = mmap(nullptr, sizeof(SessionData), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (map == MAP_FAILED) {
            unlink(m_file.c_str());
            return false;
        }
        m_data = static_cast<SessionData *>(map);
        const ProcessId &process = settings().process();
        m_data->pid = uint32_t(getpid());
        m_data->steamAppId = uint32_t(std::strtoul(process.steamAppId.c_str(), nullptr, 10));
        if (!process.names.empty())
            strncpy(m_data->process, process.names.back().c_str(), sizeof(m_data->process) - 1);
        m_data->magic = kSessionMagic;
        return true;
    }

    std::mutex m_mutex;
    std::string m_file;
    SessionData *m_data = nullptr;
    bool m_failed = false;
};

Session &session()
{
    static Session instance;
    return instance;
}

// ---------------------------------------------------------------------------
// Dispatch

// Where a game shows its picture. How to find out about the focus is decided when
// it is needed for the first time.
struct Surface {
    uint32_t window = 0;           // X11
    wl_display *display = nullptr; // Wayland
    bool tried = false;
    std::unique_ptr<Focus> focus;
};

struct Instance {
    VkInstance handle;
    uint32_t apiVersion;
    PFN_vkGetInstanceProcAddr getProcAddr;
    PFN_vkDestroyInstance destroy;
    PFN_vkGetPhysicalDeviceProperties getProperties;
    PFN_vkEnumerateDeviceExtensionProperties enumerateExtensions;
    PFN_vkGetPhysicalDeviceFeatures2 getFeatures2;
    PFN_vkGetPhysicalDeviceSurfacePresentModesKHR getPresentModes;
    PFN_vkGetPhysicalDeviceFeatures getFeatures;
    PFN_vkCreateXcbSurfaceKHR createXcbSurface;
    PFN_vkCreateXlibSurfaceKHR createXlibSurface;
    PFN_vkCreateWaylandSurfaceKHR createWaylandSurface;
    PFN_vkDestroySurfaceKHR destroySurface;

    std::mutex mutex;
    std::unordered_map<VkSurfaceKHR, Surface> surfaces;
};

struct Swapchain {
    VkExtent2D size {};
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    bool forceMode = false;
    VkPresentModeKHR mode {};  // that the frames are presented with
    std::atomic<bool> skipWait = false; // the game believes that it runs with V-Sync
    // Reflex
    bool reflex = false;       // created with latency support
    bool gameReflex = false;   // the game sets markers or sleeps by itself
    bool reflexOn = false;
    bool boost = false;
    int intervalFps = 0;
    VkSemaphore timeline = VK_NULL_HANDLE;
    uint64_t timelineValue = 0;
    uint64_t presentId = 0;
    uint32_t renderUs = 0;     // start of a frame until the GPU finished it, average
    uint64_t lastPresent = 0;
    uint64_t intervalUs = 0;   // between two frames, smoothed
    std::atomic<bool> submitPending = false; // the next submit starts the rendering of a frame
    // queue limit
    int waitPause = 0; // frames until the next try after a wait took too long
    std::vector<VkFence> fences;
    std::vector<bool> fenceUsed;
    size_t fenceIndex = 0;
    // frame limit
    int fpsLimit = 0; // the one that applies now
    int deadlineFps = 0;
    uint64_t deadline = 0;
    uint64_t frames = 0;
};

struct Device {
    VkDevice handle;
    Instance *instance;
    VkPhysicalDevice physical;
    bool reflex = false;
    bool presentWait = false;
    bool anisotropy = false;
    float maxAnisotropy = 1;
    float maxLodBias = 0;
    bool sampleShading = false; // for transparency antialiasing

    PFN_vkGetDeviceProcAddr getProcAddr;
    PFN_vkDestroyDevice destroy;
    PFN_vkCreateSwapchainKHR createSwapchain;
    PFN_vkDestroySwapchainKHR destroySwapchain;
    PFN_vkQueuePresentKHR queuePresent;
    PFN_vkQueueSubmit queueSubmit;
    PFN_vkQueueSubmit2 queueSubmit2;
    PFN_vkQueueSubmit2 queueSubmit2KHR;
    PFN_vkCreateSampler createSampler;
    PFN_vkCreateShaderModule createShaderModule;
    PFN_vkDestroyShaderModule destroyShaderModule;
    PFN_vkCreateGraphicsPipelines createGraphicsPipelines;
    PFN_vkCreateFence createFence;
    PFN_vkDestroyFence destroyFence;
    PFN_vkWaitForFences waitForFences;
    PFN_vkResetFences resetFences;
    PFN_vkCreateSemaphore createSemaphore;
    PFN_vkDestroySemaphore destroySemaphore;
    PFN_vkWaitSemaphores waitSemaphores;
    PFN_vkWaitForPresentKHR waitForPresent;
    PFN_vkWaitForPresent2KHR waitForPresent2;
    PFN_vkSetLatencySleepModeNV setSleepMode;
    PFN_vkLatencySleepNV latencySleep;
    PFN_vkSetLatencyMarkerNV setMarker;
    PFN_vkGetLatencyTimingsNV getTimings;

    std::shared_mutex mutex;
    std::unordered_map<VkSwapchainKHR, std::unique_ptr<Swapchain>> swapchains;
    std::unordered_set<VkShaderModule> discarding; // shaders that throw away pixels

    Swapchain *find(VkSwapchainKHR swapchain)
    {
        std::shared_lock lock(mutex);
        const auto it = swapchains.find(swapchain);
        return it == swapchains.end() ? nullptr : it->second.get();
    }
};

std::shared_mutex g_mutex;
std::unordered_map<void *, std::unique_ptr<Instance>> g_instances;
std::unordered_map<void *, std::unique_ptr<Device>> g_devices;

// Dispatchable handles start with a pointer that is the same for all children
void *key(const void *handle) { return *static_cast<void *const *>(handle); }

Instance *findInstance(const void *handle)
{
    std::shared_lock lock(g_mutex);
    const auto it = g_instances.find(key(handle));
    return it == g_instances.end() ? nullptr : it->second.get();
}

Device *findDevice(const void *handle)
{
    std::shared_lock lock(g_mutex);
    const auto it = g_devices.find(key(handle));
    return it == g_devices.end() ? nullptr : it->second.get();
}

template <typename T>
T *findInChain(const void *next, VkStructureType type)
{
    for (auto *s = static_cast<const VkBaseInStructure *>(next); s; s = s->pNext) {
        if (s->sType == type)
            return const_cast<T *>(reinterpret_cast<const T *>(s));
    }
    return nullptr;
}

// Changes a value in a structure of the game for the length of one call
template <typename T>
class Override {
public:
    void set(T &target, T value)
    {
        m_target = &target;
        m_old = target;
        target = value;
    }
    ~Override()
    {
        if (m_target)
            *m_target = m_old;
    }

private:
    T *m_target = nullptr;
    T m_old {};
};

// ---------------------------------------------------------------------------
// Instance

VKAPI_ATTR VkResult VKAPI_CALL CreateInstance(const VkInstanceCreateInfo *info,
                                              const VkAllocationCallbacks *allocator,
                                              VkInstance *out)
{
    auto *link = findInChain<VkLayerInstanceCreateInfo>(
        info->pNext, VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO);
    while (link && link->function != VK_LAYER_LINK_INFO)
        link = findInChain<VkLayerInstanceCreateInfo>(
            link->pNext, VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO);
    if (!link)
        return VK_ERROR_INITIALIZATION_FAILED;

    const auto gipa = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;
    const auto create =
        reinterpret_cast<PFN_vkCreateInstance>(gipa(VK_NULL_HANDLE, "vkCreateInstance"));
    const VkResult result = create(info, allocator, out);
    if (result != VK_SUCCESS)
        return result;

    auto instance = std::make_unique<Instance>();
    const auto load = [&](auto &fn, const char *name, const char *alias = nullptr) {
        fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(gipa(*out, name));
        if (!fn && alias)
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(gipa(*out, alias));
    };
    instance->handle = *out;
    instance->apiVersion = info->pApplicationInfo && info->pApplicationInfo->apiVersion
                               ? info->pApplicationInfo->apiVersion
                               : VK_API_VERSION_1_0;
    instance->getProcAddr = gipa;
    load(instance->destroy, "vkDestroyInstance");
    load(instance->getProperties, "vkGetPhysicalDeviceProperties");
    load(instance->enumerateExtensions, "vkEnumerateDeviceExtensionProperties");
    load(instance->getFeatures2, "vkGetPhysicalDeviceFeatures2",
         "vkGetPhysicalDeviceFeatures2KHR");
    load(instance->getPresentModes, "vkGetPhysicalDeviceSurfacePresentModesKHR");
    load(instance->getFeatures, "vkGetPhysicalDeviceFeatures");
    load(instance->createXcbSurface, "vkCreateXcbSurfaceKHR");
    load(instance->createXlibSurface, "vkCreateXlibSurfaceKHR");
    load(instance->createWaylandSurface, "vkCreateWaylandSurfaceKHR");
    load(instance->destroySurface, "vkDestroySurfaceKHR");

    std::unique_lock lock(g_mutex);
    g_instances[key(*out)] = std::move(instance);
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroyInstance(VkInstance handle,
                                           const VkAllocationCallbacks *allocator)
{
    if (!handle)
        return;
    std::unique_ptr<Instance> instance;
    {
        std::unique_lock lock(g_mutex);
        const auto it = g_instances.find(key(handle));
        if (it == g_instances.end())
            return;
        instance = std::move(it->second);
        g_instances.erase(it);
    }
    // The game forgot these. The connection they use may be closed by now.
    for (auto &[surface, state] : instance->surfaces)
        (void)state.focus.release();
    instance->destroy(handle, allocator);
}

// ---------------------------------------------------------------------------
// Windows: which one belongs to a surface

void remember(Instance *instance, VkSurfaceKHR handle, uint32_t window, wl_display *display)
{
    std::lock_guard lock(instance->mutex);
    Surface &surface = instance->surfaces[handle];
    surface = {};
    surface.window = window;
    surface.display = display;
}

VKAPI_ATTR VkResult VKAPI_CALL CreateXcbSurfaceKHR(VkInstance handle,
                                                   const VkXcbSurfaceCreateInfoKHR *info,
                                                   const VkAllocationCallbacks *allocator,
                                                   VkSurfaceKHR *out)
{
    Instance *instance = findInstance(handle);
    const VkResult result = instance->createXcbSurface(handle, info, allocator, out);
    if (result == VK_SUCCESS)
        remember(instance, *out, info->window, nullptr);
    return result;
}

VKAPI_ATTR VkResult VKAPI_CALL CreateXlibSurfaceKHR(VkInstance handle,
                                                    const VkXlibSurfaceCreateInfoKHR *info,
                                                    const VkAllocationCallbacks *allocator,
                                                    VkSurfaceKHR *out)
{
    Instance *instance = findInstance(handle);
    const VkResult result = instance->createXlibSurface(handle, info, allocator, out);
    if (result == VK_SUCCESS)
        remember(instance, *out, uint32_t(info->window), nullptr);
    return result;
}

VKAPI_ATTR VkResult VKAPI_CALL CreateWaylandSurfaceKHR(VkInstance handle,
                                                       const VkWaylandSurfaceCreateInfoKHR *info,
                                                       const VkAllocationCallbacks *allocator,
                                                       VkSurfaceKHR *out)
{
    Instance *instance = findInstance(handle);
    const VkResult result = instance->createWaylandSurface(handle, info, allocator, out);
    if (result == VK_SUCCESS)
        remember(instance, *out, 0, info->display);
    return result;
}

VKAPI_ATTR void VKAPI_CALL DestroySurfaceKHR(VkInstance handle, VkSurfaceKHR surface,
                                             const VkAllocationCallbacks *allocator)
{
    Instance *instance = findInstance(handle);
    {
        std::lock_guard lock(instance->mutex);
        instance->surfaces.erase(surface);
    }
    instance->destroySurface(handle, surface, allocator);
}

// The limit for the next frame
int currentLimit(Instance *instance, VkSurfaceKHR handle, const Settings &config)
{
    std::lock_guard lock(instance->mutex);
    const auto it = instance->surfaces.find(handle);
    if (it == instance->surfaces.end())
        return config.fpsLimit;
    Surface &surface = it->second;
    if (!config.backgroundFps) {
        surface.focus.reset();
        surface.tried = false;
        return config.fpsLimit;
    }
    if (!surface.tried) {
        surface.tried = true;
        surface.focus = surface.display ? Focus::wayland(surface.display) : Focus::x11(surface.window);
    }
    if (!surface.focus || surface.focus->focused())
        return config.fpsLimit;
    return config.fpsLimit ? std::min(config.fpsLimit, config.backgroundFps) : config.backgroundFps;
}

// ---------------------------------------------------------------------------
// Device

bool wantsReflex(const Settings &s)
{
    return s.active && (s.lowLatency == LowLatency::Ultra || s.lowLatency == LowLatency::Boost);
}

// What the layer adds to the device for low latency. The structures of the game
// are extended for the call and restored afterwards.
class DeviceRequest {
public:
    bool reflex = false;
    bool presentWait = false;

    // Returns false if there is nothing to add
    bool prepare(Instance *instance, VkPhysicalDevice physical, VkDeviceCreateInfo &info,
                 bool wantReflex)
    {
        // The extensions build on this one. A program without it shows no frames.
        const auto *const names = info.ppEnabledExtensionNames;
        if (!instance->getFeatures2
            || std::none_of(names, names + info.enabledExtensionCount, [](const char *name) {
                   return strcmp(name, VK_KHR_SWAPCHAIN_EXTENSION_NAME) == 0;
               }))
            return false;
        uint32_t count = 0;
        instance->enumerateExtensions(physical, nullptr, &count, nullptr);
        m_available.resize(count);
        instance->enumerateExtensions(physical, nullptr, &count, m_available.data());
        if (!has(VK_KHR_PRESENT_ID_EXTENSION_NAME))
            return false;

        VkPhysicalDeviceTimelineSemaphoreFeatures timeline {m_timeline.sType, nullptr, VK_FALSE};
        VkPhysicalDevicePresentWaitFeaturesKHR wait {m_presentWait.sType, &timeline, VK_FALSE};
        VkPhysicalDevicePresentIdFeaturesKHR id {m_presentId.sType, &wait, VK_FALSE};
        VkPhysicalDeviceFeatures2 features {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &id, {}};
        instance->getFeatures2(physical, &features);
        if (!id.presentId)
            return false;
        presentWait = has(VK_KHR_PRESENT_WAIT_EXTENSION_NAME) && wait.presentWait;
        reflex = wantReflex && has(VK_NV_LOW_LATENCY_2_EXTENSION_NAME)
                 && has(VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME) && timeline.timelineSemaphore;
        if (!presentWait && !reflex)
            return false;

        m_extensions.assign(info.ppEnabledExtensionNames,
                            info.ppEnabledExtensionNames + info.enabledExtensionCount);
        enable(VK_KHR_PRESENT_ID_EXTENSION_NAME);
        enable(info, m_presentId, m_presentId.presentId, &VkPhysicalDevicePresentIdFeaturesKHR::presentId);
        if (presentWait) {
            enable(VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
            enable(info, m_presentWait, m_presentWait.presentWait,
                   &VkPhysicalDevicePresentWaitFeaturesKHR::presentWait);
        }
        if (reflex) {
            enable(VK_NV_LOW_LATENCY_2_EXTENSION_NAME);
            enable(VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME);
            if (auto *own = findInChain<VkPhysicalDeviceVulkan12Features>(
                    info.pNext, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES))
                m_overrides[m_used++].set(own->timelineSemaphore, VK_TRUE);
            else
                enable(info, m_timeline, m_timeline.timelineSemaphore,
                       &VkPhysicalDeviceTimelineSemaphoreFeatures::timelineSemaphore);
        }
        info.enabledExtensionCount = uint32_t(m_extensions.size());
        info.ppEnabledExtensionNames = m_extensions.data();
        return true;
    }

private:
    bool has(const char *name) const
    {
        return std::any_of(m_available.begin(), m_available.end(),
                           [&](const auto &e) { return strcmp(e.extensionName, name) == 0; });
    }
    void enable(const char *name)
    {
        if (std::none_of(m_extensions.begin(), m_extensions.end(),
                         [&](const char *other) { return strcmp(other, name) == 0; }))
            m_extensions.push_back(name);
    }
    // Uses the structure of the game if it has one of this kind
    template <typename T>
    void enable(VkDeviceCreateInfo &info, T &mine, VkBool32 &value, VkBool32 T::*member)
    {
        if (auto *own = findInChain<T>(info.pNext, mine.sType)) {
            m_overrides[m_used++].set(own->*member, VK_TRUE);
        } else {
            value = VK_TRUE;
            mine.pNext = const_cast<void *>(info.pNext);
            info.pNext = &mine;
        }
    }

    std::vector<VkExtensionProperties> m_available;
    std::vector<const char *> m_extensions;
    VkPhysicalDevicePresentIdFeaturesKHR m_presentId {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR, nullptr, VK_FALSE};
    VkPhysicalDevicePresentWaitFeaturesKHR m_presentWait {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR, nullptr, VK_FALSE};
    VkPhysicalDeviceTimelineSemaphoreFeatures m_timeline {
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES, nullptr, VK_FALSE};
    Override<VkBool32> m_overrides[3];
    int m_used = 0;
};

VKAPI_ATTR VkResult VKAPI_CALL CreateDevice(VkPhysicalDevice physical,
                                            const VkDeviceCreateInfo *info,
                                            const VkAllocationCallbacks *allocator, VkDevice *out)
{
    Instance *instance = findInstance(physical);
    auto *link = findInChain<VkLayerDeviceCreateInfo>(
        info->pNext, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO);
    while (link && link->function != VK_LAYER_LINK_INFO)
        link = findInChain<VkLayerDeviceCreateInfo>(link->pNext,
                                                    VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO);
    if (!instance || !link)
        return VK_ERROR_INITIALIZATION_FAILED;

    VkLayerDeviceLink *const layerInfo = link->u.pLayerInfo;
    const auto gipa = layerInfo->pfnNextGetInstanceProcAddr;
    const auto gdpa = layerInfo->pfnNextGetDeviceProcAddr;
    const auto create =
        reinterpret_cast<PFN_vkCreateDevice>(gipa(instance->handle, "vkCreateDevice"));

    const Settings config = settings().get();
    const auto *const features2 = findInChain<VkPhysicalDeviceFeatures2>(
        info->pNext, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
    const VkPhysicalDeviceFeatures *const features = features2 ? &features2->features
                                                               : info->pEnabledFeatures;
    VkPhysicalDeviceFeatures supported {};
    instance->getFeatures(physical, &supported);
    const bool sampleShading = config.active && config.transparencyAA && supported.sampleRateShading;
    VkDeviceCreateInfo base = *info;
    VkPhysicalDeviceFeatures ownFeatures = features ? *features : VkPhysicalDeviceFeatures {};
    Override<VkBool32> sampleFeature;
    if (sampleShading && features2) {
        sampleFeature.set(const_cast<VkBool32 &>(features2->features.sampleRateShading), VK_TRUE);
    } else if (sampleShading) {
        ownFeatures.sampleRateShading = VK_TRUE;
        base.pEnabledFeatures = &ownFeatures;
    }

    bool reflex = false, presentWait = false;
    VkResult result = VK_ERROR_INITIALIZATION_FAILED;
    if (config.active && (config.lowLatency != LowLatency::Off || config.wantsBoost())) {
        VkDeviceCreateInfo extended = base;
        DeviceRequest request;
        if (request.prepare(instance, physical, extended, wantsReflex(config) || config.wantsBoost())) {
            link->u.pLayerInfo = layerInfo->pNext;
            result = create(physical, &extended, allocator, out);
            if (result == VK_SUCCESS) {
                reflex = request.reflex;
                presentWait = request.presentWait;
            }
        }
    }
    if (result != VK_SUCCESS) {
        link->u.pLayerInfo = layerInfo->pNext;
        result = create(physical, &base, allocator, out);
    }
    if (result != VK_SUCCESS)
        return result;

    auto device = std::make_unique<Device>();
    const auto load = [&](auto &fn, const char *name, const char *alias = nullptr) {
        fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(gdpa(*out, name));
        if (!fn && alias)
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(gdpa(*out, alias));
    };
    device->handle = *out;
    device->instance = instance;
    device->physical = physical;
    device->getProcAddr = gdpa;
    load(device->destroy, "vkDestroyDevice");
    load(device->createSwapchain, "vkCreateSwapchainKHR");
    load(device->destroySwapchain, "vkDestroySwapchainKHR");
    load(device->queuePresent, "vkQueuePresentKHR");
    load(device->queueSubmit, "vkQueueSubmit");
    load(device->queueSubmit2, "vkQueueSubmit2");
    load(device->queueSubmit2KHR, "vkQueueSubmit2KHR");
    load(device->createSampler, "vkCreateSampler");
    load(device->createShaderModule, "vkCreateShaderModule");
    load(device->destroyShaderModule, "vkDestroyShaderModule");
    load(device->createGraphicsPipelines, "vkCreateGraphicsPipelines");
    load(device->createFence, "vkCreateFence");
    load(device->destroyFence, "vkDestroyFence");
    load(device->waitForFences, "vkWaitForFences");
    load(device->resetFences, "vkResetFences");
    load(device->createSemaphore, "vkCreateSemaphore");
    load(device->destroySemaphore, "vkDestroySemaphore");
    load(device->waitForPresent, "vkWaitForPresentKHR");
    load(device->waitForPresent2, "vkWaitForPresent2KHR");
    if (presentWait) {
        device->presentWait = device->waitForPresent;
    }
    if (reflex) {
        load(device->waitSemaphores, "vkWaitSemaphoresKHR", "vkWaitSemaphores");
        load(device->setSleepMode, "vkSetLatencySleepModeNV");
        load(device->latencySleep, "vkLatencySleepNV");
        load(device->setMarker, "vkSetLatencyMarkerNV");
        load(device->getTimings, "vkGetLatencyTimingsNV");
        device->reflex = device->waitSemaphores && device->setSleepMode && device->latencySleep
                         && device->setMarker;
    }

    device->sampleShading = sampleShading;
    device->anisotropy = features && features->samplerAnisotropy;
    VkPhysicalDeviceProperties properties;
    instance->getProperties(physical, &properties);
    device->maxAnisotropy = properties.limits.maxSamplerAnisotropy;
    device->maxLodBias = properties.limits.maxSamplerLodBias;

    std::unique_lock lock(g_mutex);
    g_devices[key(*out)] = std::move(device);
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroyDevice(VkDevice handle, const VkAllocationCallbacks *allocator)
{
    if (!handle)
        return;
    std::unique_ptr<Device> device;
    {
        std::unique_lock lock(g_mutex);
        const auto it = g_devices.find(key(handle));
        if (it == g_devices.end())
            return;
        device = std::move(it->second);
        g_devices.erase(it);
    }
    device->destroy(handle, allocator);
}

// ---------------------------------------------------------------------------
// Swapchain: V-Sync and preparation for low latency

bool waitsForDisplay(VkPresentModeKHR mode)
{
    return mode == VK_PRESENT_MODE_FIFO_KHR || mode == VK_PRESENT_MODE_FIFO_RELAXED_KHR;
}

bool chooseMode(Device *device, VkSurfaceKHR surface, VSync vsync, VkPresentModeKHR *mode)
{
    std::vector<VkPresentModeKHR> wanted;
    switch (vsync) {
    case VSync::App: return false;
    case VSync::On: wanted = {VK_PRESENT_MODE_FIFO_KHR}; break;
    case VSync::Off: wanted = {VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR}; break;
    case VSync::Fast: wanted = {VK_PRESENT_MODE_MAILBOX_KHR}; break;
    case VSync::Adaptive:
        wanted = {VK_PRESENT_MODE_FIFO_RELAXED_KHR, VK_PRESENT_MODE_FIFO_KHR};
        break;
    }
    if (!device->instance->getPresentModes)
        return false;
    uint32_t count = 0;
    device->instance->getPresentModes(device->physical, surface, &count, nullptr);
    std::vector<VkPresentModeKHR> available(count);
    device->instance->getPresentModes(device->physical, surface, &count, available.data());
    for (const VkPresentModeKHR candidate : wanted) {
        if (std::find(available.begin(), available.end(), candidate) != available.end()) {
            *mode = candidate;
            return true;
        }
    }
    return false;
}

void releaseSwapchain(Device *device, Swapchain &swapchain)
{
    for (size_t i = 0; i < swapchain.fences.size(); ++i) {
        if (swapchain.fenceUsed[i])
            device->waitForFences(device->handle, 1, &swapchain.fences[i], VK_TRUE,
                                  kWaitTimeoutNs);
        device->destroyFence(device->handle, swapchain.fences[i], nullptr);
    }
    if (swapchain.timeline)
        device->destroySemaphore(device->handle, swapchain.timeline, nullptr);
}

VKAPI_ATTR VkResult VKAPI_CALL CreateSwapchainKHR(VkDevice handle,
                                                  const VkSwapchainCreateInfoKHR *info,
                                                  const VkAllocationCallbacks *allocator,
                                                  VkSwapchainKHR *out)
{
    Device *device = findDevice(handle);
    const Settings config = settings().get();
    auto swapchain = std::make_unique<Swapchain>();
    swapchain->size = info->imageExtent;
    swapchain->surface = info->surface;
    swapchain->mode = info->presentMode;
    swapchain->fpsLimit = config.active ? config.fpsLimit : 0;

    VkSwapchainCreateInfoKHR changed = *info;
    Override<uint32_t> modeCount;
    Override<const VkPresentModeKHR *> modeList;
    if (config.active && chooseMode(device, info->surface, config.vsync, &swapchain->mode)) {
        swapchain->forceMode = true;
        changed.presentMode = swapchain->mode;
        swapchain->skipWait = waitsForDisplay(info->presentMode) && !waitsForDisplay(swapchain->mode);
        // The game may announce several modes to switch between them later
        if (auto *modes = findInChain<VkSwapchainPresentModesCreateInfoEXT>(
                info->pNext, VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODES_CREATE_INFO_EXT)) {
            modeCount.set(modes->presentModeCount, 1);
            modeList.set(modes->pPresentModes, &swapchain->mode);
        }
    }

    VkSwapchainLatencyCreateInfoNV latency {VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV,
                                            changed.pNext, VK_TRUE};
    Override<VkBool32> latencyEnable;
    if (device->reflex) {
        if (auto *own = findInChain<VkSwapchainLatencyCreateInfoNV>(info->pNext, latency.sType))
            latencyEnable.set(own->latencyModeEnable, VK_TRUE);
        else
            changed.pNext = &latency;
    }

    const VkResult result = device->createSwapchain(handle, &changed, allocator, out);
    if (result != VK_SUCCESS)
        return result;

    if (device->reflex) {
        const VkSemaphoreTypeCreateInfo type {VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, nullptr,
                                              VK_SEMAPHORE_TYPE_TIMELINE, 0};
        const VkSemaphoreCreateInfo create {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &type, 0};
        swapchain->reflex =
            device->createSemaphore(handle, &create, nullptr, &swapchain->timeline) == VK_SUCCESS;
    }

    std::unique_lock lock(device->mutex);
    device->swapchains[*out] = std::move(swapchain);
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL DestroySwapchainKHR(VkDevice handle, VkSwapchainKHR swapchain,
                                               const VkAllocationCallbacks *allocator)
{
    Device *device = findDevice(handle);
    std::unique_ptr<Swapchain> state;
    {
        std::unique_lock lock(device->mutex);
        const auto it = device->swapchains.find(swapchain);
        if (it != device->swapchains.end()) {
            state = std::move(it->second);
            device->swapchains.erase(it);
        }
    }
    device->destroySwapchain(handle, swapchain, allocator);
    if (state)
        releaseSwapchain(device, *state);
}

// ---------------------------------------------------------------------------
// Pacing

void marker(Device *device, VkSwapchainKHR swapchain, uint64_t id, VkLatencyMarkerNV type)
{
    const VkSetLatencyMarkerInfoNV info {VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV, nullptr, id,
                                         type};
    device->setMarker(device->handle, swapchain, &info);
}

void updateSleepMode(Device *device, VkSwapchainKHR handle, Swapchain &s, bool on, bool boost,
                     int fps)
{
    if (s.reflexOn == on && s.boost == boost && s.intervalFps == fps)
        return;
    const VkLatencySleepModeInfoNV info {
        VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV, nullptr, VkBool32(on), VkBool32(boost),
        fps ? uint32_t(1'000'000 / fps) : 0};
    device->setSleepMode(device->handle, handle, &info);
    s.reflexOn = on;
    s.boost = boost;
    s.intervalFps = fps;
}

// The driver signals the semaphore when the game should start the next frame
void reflexSleep(Device *device, VkSwapchainKHR handle, Swapchain &s)
{
    const VkLatencySleepInfoNV sleep {VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV, nullptr, s.timeline,
                                      ++s.timelineValue};
    if (device->latencySleep(device->handle, handle, &sleep) != VK_SUCCESS)
        return;
    const VkSemaphoreWaitInfo wait {VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, nullptr, 0, 1,
                                    &s.timeline, &s.timelineValue};
    device->waitSemaphores(device->handle, &wait, kWaitTimeoutNs);
}

void reportLatency(Device *device, VkSwapchainKHR handle, Swapchain &s)
{
    if (!device->getTimings)
        return;
    VkLatencyTimingsFrameReportNV reports[64];
    for (auto &report : reports)
        report = {VK_STRUCTURE_TYPE_LATENCY_TIMINGS_FRAME_REPORT_NV};
    VkGetLatencyMarkerInfoNV info {VK_STRUCTURE_TYPE_GET_LATENCY_MARKER_INFO_NV, nullptr, 64,
                                   reports};
    device->getTimings(device->handle, handle, &info);
    uint64_t sum = 0, count = 0;
    for (uint32_t i = 0; i < std::min(info.timingCount, 64u); ++i) {
        const auto &r = reports[i];
        if (r.simStartTimeUs && r.gpuRenderEndTimeUs > r.simStartTimeUs) {
            sum += r.gpuRenderEndTimeUs - r.simStartTimeUs;
            ++count;
        }
    }
    s.renderUs = count ? uint32_t(sum / count) : 0;
    session().latency(s.renderUs);
}

// Waits until a frame is on the display. A hidden window may never show it, then
// the fences have to do for a while.
bool waitUntilShown(Device *device, VkSwapchainKHR handle, Swapchain &s, uint64_t id)
{
    if (!device->presentWait || !id)
        return false;
    if (s.waitPause > 0) {
        --s.waitPause;
        return false;
    }
    if (device->waitForPresent(device->handle, handle, id, kWaitTimeoutNs / 2) >= 0)
        return true;
    s.waitPause = 120;
    return false;
}

// Waits until the GPU has finished the previous frame, or the last one
void limitQueue(Device *device, VkQueue queue, Swapchain &s, bool wholeFrame)
{
    if (s.fences.empty()) {
        const VkFenceCreateInfo info {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, 0};
        for (int i = 0; i < 3; ++i) {
            VkFence fence;
            if (device->createFence(device->handle, &info, nullptr, &fence) != VK_SUCCESS)
                return;
            s.fences.push_back(fence);
            s.fenceUsed.push_back(false);
        }
    }
    const size_t current = s.fenceIndex;
    if (s.fenceUsed[current]) {
        if (device->waitForFences(device->handle, 1, &s.fences[current], VK_TRUE, kWaitTimeoutNs)
            != VK_SUCCESS)
            return;
        device->resetFences(device->handle, 1, &s.fences[current]);
        s.fenceUsed[current] = false;
    }
    if (device->queueSubmit(queue, 0, nullptr, s.fences[current]) != VK_SUCCESS)
        return;
    s.fenceUsed[current] = true;
    const size_t previous = (current + s.fences.size() - 1) % s.fences.size();
    const size_t target = wholeFrame ? current : previous;
    if (s.fenceUsed[target])
        device->waitForFences(device->handle, 1, &s.fences[target], VK_TRUE, kWaitTimeoutNs);
    s.fenceIndex = (current + 1) % s.fences.size();
}

void limitFrameRate(Swapchain &s, int fps)
{
    if (fps <= 0) {
        s.deadline = 0;
        return;
    }
    if (s.deadlineFps != fps) {
        s.deadlineFps = fps; // back from the background, don't wait for the old one
        s.deadline = 0;
    }
    constexpr uint64_t kSpinNs = 150'000; // the end of a sleep is not that exact
    const uint64_t interval = kNsPerSec / uint64_t(fps);
    uint64_t now = nowNs();
    if (!s.deadline || now > s.deadline + interval) {
        s.deadline = now + interval; // first frame, or the game was slower than the limit
        return;
    }
    if (s.deadline > now + kSpinNs) {
        const uint64_t until = s.deadline - kSpinNs;
        const timespec ts {time_t(until / kNsPerSec), long(until % kNsPerSec)};
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, nullptr) == EINTR) { }
    }
    while ((now = nowNs()) < s.deadline) { }
    s.deadline += interval;
}

VKAPI_ATTR VkResult VKAPI_CALL QueuePresentKHR(VkQueue queue, const VkPresentInfoKHR *info)
{
    Device *device = findDevice(queue);
    const Settings config = settings().get();
    const VkSwapchainKHR handle = info->swapchainCount ? info->pSwapchains[0] : VK_NULL_HANDLE;
    Swapchain *const s = handle ? device->find(handle) : nullptr;
    if (!s || !config.active)
        return device->queuePresent(queue, info);

    VkPresentInfoKHR changed = *info;

    // A game with several present modes names the wanted one with every frame
    std::vector<VkPresentModeKHR> modes;
    Override<const VkPresentModeKHR *> modeList;
    if (auto *own = findInChain<VkSwapchainPresentModeInfoEXT>(
            info->pNext, VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_MODE_INFO_EXT)) {
        modes.assign(own->pPresentModes, own->pPresentModes + own->swapchainCount);
        for (uint32_t i = 0; i < own->swapchainCount; ++i) {
            const Swapchain *other = device->find(info->pSwapchains[i]);
            if (other && other->forceMode)
                modes[i] = other->mode;
        }
        if (s->forceMode)
            s->skipWait = waitsForDisplay(own->pPresentModes[0]) && !waitsForDisplay(s->mode);
        else
            s->mode = modes[0];
        modeList.set(own->pPresentModes, modes.data());
    }

    const int fpsLimit = currentLimit(device->instance, s->surface, config);
    s->fpsLimit = fpsLimit;
    const bool reflexWanted = wantsReflex(config) && s->reflex;
    const bool boost = config.wantsBoost();
    const bool drive = reflexWanted && !s->gameReflex && info->swapchainCount == 1;
    // NV_low_latency2 permits a power hint independently of lowLatencyMode.
    if (s->reflex && (reflexWanted || s->reflexOn || boost || s->boost))
        updateSleepMode(device, handle, *s, reflexWanted, boost,
                        reflexWanted ? fpsLimit : 0);

    const bool limit = !reflexWanted && config.lowLatency != LowLatency::Off;
    const uint64_t previousId = s->presentId;
    uint64_t id = 0;
    VkPresentIdKHR presentId {VK_STRUCTURE_TYPE_PRESENT_ID_KHR, info->pNext, 1, &id};
    if (drive || (device->presentWait && info->swapchainCount == 1)) {
        if (const auto *own = findInChain<VkPresentIdKHR>(info->pNext, presentId.sType);
            own && own->pPresentIds && own->pPresentIds[0]) {
            id = own->pPresentIds[0];
        } else if (!own) {
            id = s->presentId + 1;
            changed.pNext = &presentId;
        } else {
            id = s->presentId + 1;
        }
        s->presentId = id;
    }
    if (drive) {
        marker(device, handle, id, VK_LATENCY_MARKER_RENDERSUBMIT_END_NV);
        marker(device, handle, id, VK_LATENCY_MARKER_PRESENT_START_NV);
    }

    const VkResult result = device->queuePresent(queue, &changed);

    SessionMode mode = kModeOff;
    if (drive) {
        marker(device, handle, id, VK_LATENCY_MARKER_PRESENT_END_NV);
        const uint64_t now = nowNs();
        if (s->lastPresent)
            s->intervalUs += (int64_t((now - s->lastPresent) / 1000) - int64_t(s->intervalUs)) / 16;
        s->lastPresent = now;
        if (waitsForDisplay(s->mode)) {
            // The next frame can only start after this one is shown if it is
            // ready long before the refresh after that. Otherwise every second
            // refresh would be missed.
            const bool fast = s->renderUs && s->renderUs * 2ull < s->intervalUs;
            waitUntilShown(device, handle, *s, fast ? id : previousId);
        }
        reflexSleep(device, handle, *s);
        // From here on the game reads the input for the next frame
        marker(device, handle, id + 1, VK_LATENCY_MARKER_SIMULATION_START_NV);
        s->submitPending.store(true, std::memory_order_release);
        mode = kModeReflex;
        if (++s->frames % 32 == 0)
            reportLatency(device, handle, *s);
    } else if (reflexWanted) {
        mode = kModeGame;
    } else if (limit && result >= 0) {
        const bool wholeFrame = config.lowLatency != LowLatency::On;
        // Frames only wait for the display with V-Sync. Without it, waiting until
        // one is shown would cost frame rate and make the frames uneven.
        if (!waitsForDisplay(s->mode) || !waitUntilShown(device, handle, *s, wholeFrame ? id : previousId))
            limitQueue(device, queue, *s, wholeFrame);
        mode = kModeQueue;
    }
    if (!reflexWanted)
        limitFrameRate(*s, fpsLimit);

    session().present(mode, fpsLimit, s->size);
    return result;
}

// With V-Sync, DXVK and VKD3D-Proton wait until a frame is on the display before
// they let the game go on. If the layer has switched V-Sync off they don't know,
// and would still hold the game to the refresh rate.
uint64_t waitTimeout(Device *device, VkSwapchainKHR handle, uint64_t timeout, bool *skip)
{
    const Swapchain *const s = device->find(handle);
    *skip = s && s->skipWait;
    return *skip ? 0 : timeout;
}

VKAPI_ATTR VkResult VKAPI_CALL WaitForPresentKHR(VkDevice handle, VkSwapchainKHR swapchain,
                                                 uint64_t id, uint64_t timeout)
{
    Device *device = findDevice(handle);
    bool skip = false;
    timeout = waitTimeout(device, swapchain, timeout, &skip);
    const VkResult result = device->waitForPresent(handle, swapchain, id, timeout);
    return skip && result == VK_TIMEOUT ? VK_SUCCESS : result;
}

VKAPI_ATTR VkResult VKAPI_CALL WaitForPresent2KHR(VkDevice handle, VkSwapchainKHR swapchain,
                                                  const VkPresentWait2InfoKHR *info)
{
    Device *device = findDevice(handle);
    bool skip = false;
    VkPresentWait2InfoKHR changed = *info;
    changed.timeout = waitTimeout(device, swapchain, info->timeout, &skip);
    const VkResult result = device->waitForPresent2(handle, swapchain, &changed);
    return skip && result == VK_TIMEOUT ? VK_SUCCESS : result;
}

// The first submit after the start of a frame ends the part of the CPU
void submitStarted(Device *device)
{
    if (!device->reflex)
        return;
    std::shared_lock lock(device->mutex);
    for (auto &[handle, s] : device->swapchains) {
        if (s->submitPending.load(std::memory_order_acquire)
            && s->submitPending.exchange(false, std::memory_order_acq_rel)) {
            marker(device, handle, s->presentId + 1, VK_LATENCY_MARKER_SIMULATION_END_NV);
            marker(device, handle, s->presentId + 1, VK_LATENCY_MARKER_RENDERSUBMIT_START_NV);
        }
    }
}

VKAPI_ATTR VkResult VKAPI_CALL QueueSubmit(VkQueue queue, uint32_t count,
                                           const VkSubmitInfo *submits, VkFence fence)
{
    Device *device = findDevice(queue);
    submitStarted(device);
    return device->queueSubmit(queue, count, submits, fence);
}

VKAPI_ATTR VkResult VKAPI_CALL QueueSubmit2(VkQueue queue, uint32_t count,
                                            const VkSubmitInfo2 *submits, VkFence fence)
{
    Device *device = findDevice(queue);
    submitStarted(device);
    return device->queueSubmit2(queue, count, submits, fence);
}

VKAPI_ATTR VkResult VKAPI_CALL QueueSubmit2KHR(VkQueue queue, uint32_t count,
                                               const VkSubmitInfo2 *submits, VkFence fence)
{
    Device *device = findDevice(queue);
    submitStarted(device);
    return device->queueSubmit2KHR(queue, count, submits, fence);
}

// ---------------------------------------------------------------------------
// Games with Reflex support: they set the markers, the layer only makes sure
// that the mode is on

VKAPI_ATTR VkResult VKAPI_CALL SetLatencySleepModeNV(VkDevice handle, VkSwapchainKHR swapchain,
                                                     const VkLatencySleepModeInfoNV *info)
{
    Device *device = findDevice(handle);
    const Settings config = settings().get();
    Swapchain *s = device->find(swapchain);
    if (!s || !s->reflex || !info || (!wantsReflex(config) && !config.wantsBoost()))
        return device->setSleepMode(handle, swapchain, info);

    VkLatencySleepModeInfoNV changed = *info;
    changed.lowLatencyBoost = info->lowLatencyBoost || config.wantsBoost();
    if (!wantsReflex(config)) {
        // Preserve the game's own timing when only the power hint is requested.
        s->boost = config.wantsBoost();
        return device->setSleepMode(handle, swapchain, &changed);
    }
    changed.lowLatencyMode = VK_TRUE;
    if (s->fpsLimit)
        changed.minimumIntervalUs =
            std::max(info->minimumIntervalUs, uint32_t(1'000'000 / s->fpsLimit));
    s->reflexOn = true;
    s->boost = config.wantsBoost();
    s->intervalFps = s->fpsLimit;
    return device->setSleepMode(handle, swapchain, &changed);
}

VKAPI_ATTR VkResult VKAPI_CALL LatencySleepNV(VkDevice handle, VkSwapchainKHR swapchain,
                                              const VkLatencySleepInfoNV *info)
{
    Device *device = findDevice(handle);
    if (Swapchain *s = device->find(swapchain))
        s->gameReflex = true;
    return device->latencySleep(handle, swapchain, info);
}

VKAPI_ATTR void VKAPI_CALL SetLatencyMarkerNV(VkDevice handle, VkSwapchainKHR swapchain,
                                              const VkSetLatencyMarkerInfoNV *info)
{
    Device *device = findDevice(handle);
    if (Swapchain *s = device->find(swapchain))
        s->gameReflex = true;
    device->setMarker(handle, swapchain, info);
}

// ---------------------------------------------------------------------------

VKAPI_ATTR VkResult VKAPI_CALL CreateSampler(VkDevice handle, const VkSamplerCreateInfo *info,
                                             const VkAllocationCallbacks *allocator, VkSampler *out)
{
    Device *device = findDevice(handle);
    const Settings config = settings().get();
    const auto changed = textureSampler(*info, config, device->anisotropy, device->maxAnisotropy,
                                        device->maxLodBias);
    return device->createSampler(handle, &changed, allocator, out);
}

// ---------------------------------------------------------------------------
// Transparency antialiasing

VKAPI_ATTR VkResult VKAPI_CALL CreateShaderModule(VkDevice handle,
                                                  const VkShaderModuleCreateInfo *info,
                                                  const VkAllocationCallbacks *allocator,
                                                  VkShaderModule *out)
{
    Device *device = findDevice(handle);
    const VkResult result = device->createShaderModule(handle, info, allocator, out);
    if (result == VK_SUCCESS && device->sampleShading && discardsPixels(info->pCode, info->codeSize)) {
        std::unique_lock lock(device->mutex);
        device->discarding.insert(*out);
    }
    return result;
}

VKAPI_ATTR void VKAPI_CALL DestroyShaderModule(VkDevice handle, VkShaderModule shader,
                                               const VkAllocationCallbacks *allocator)
{
    Device *device = findDevice(handle);
    if (device->sampleShading) {
        std::unique_lock lock(device->mutex);
        device->discarding.erase(shader);
    }
    device->destroyShaderModule(handle, shader, allocator);
}

bool usesDiscard(Device *device, const VkGraphicsPipelineCreateInfo &info)
{
    for (uint32_t i = 0; i < info.stageCount; ++i) {
        const VkPipelineShaderStageCreateInfo &stage = info.pStages[i];
        if (stage.stage != VK_SHADER_STAGE_FRAGMENT_BIT)
            continue;
        if (stage.module) {
            std::shared_lock lock(device->mutex);
            return device->discarding.count(stage.module);
        }
        const auto *code = findInChain<VkShaderModuleCreateInfo>(
            stage.pNext, VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        return code && discardsPixels(code->pCode, code->codeSize);
    }
    return false;
}

VKAPI_ATTR VkResult VKAPI_CALL CreateGraphicsPipelines(VkDevice handle, VkPipelineCache cache,
                                                       uint32_t count,
                                                       const VkGraphicsPipelineCreateInfo *infos,
                                                       const VkAllocationCallbacks *allocator,
                                                       VkPipeline *out)
{
    Device *device = findDevice(handle);
    const Settings config = settings().get();
    if (!device->sampleShading || !config.active || !config.transparencyAA)
        return device->createGraphicsPipelines(handle, cache, count, infos, allocator, out);

    std::vector<VkGraphicsPipelineCreateInfo> changed(infos, infos + count);
    std::vector<VkPipelineMultisampleStateCreateInfo> states(count);
    for (uint32_t i = 0; i < count; ++i) {
        if (!usesMultisampling(infos[i]) || !usesDiscard(device, infos[i]))
            continue;
        states[i] = supersampled(*infos[i].pMultisampleState, config.transparencyAA);
        changed[i].pMultisampleState = &states[i];
    }
    return device->createGraphicsPipelines(handle, cache, count, changed.data(), allocator, out);
}

// ---------------------------------------------------------------------------
// Entry points

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL GetDeviceProcAddr(VkDevice handle, const char *name);
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL GetInstanceProcAddr(VkInstance handle, const char *name);

struct Hook {
    const char *name;
    PFN_vkVoidFunction function;
};

#define HOOK(name) {"vk" #name, reinterpret_cast<PFN_vkVoidFunction>(name)}
const Hook kInstanceHooks[] = {
    HOOK(CreateInstance), HOOK(DestroyInstance), HOOK(CreateDevice), HOOK(GetInstanceProcAddr),
};
// Only there if the game uses the extension
const Hook kSurfaceHooks[] = {
    HOOK(CreateXcbSurfaceKHR), HOOK(CreateXlibSurfaceKHR), HOOK(CreateWaylandSurfaceKHR),
    HOOK(DestroySurfaceKHR),
};
const Hook kDeviceHooks[] = {
    HOOK(GetDeviceProcAddr), HOOK(DestroyDevice), HOOK(CreateSwapchainKHR),
    HOOK(DestroySwapchainKHR), HOOK(QueuePresentKHR), HOOK(QueueSubmit), HOOK(QueueSubmit2),
    HOOK(QueueSubmit2KHR), HOOK(CreateSampler), HOOK(SetLatencySleepModeNV), HOOK(LatencySleepNV),
    HOOK(SetLatencyMarkerNV), HOOK(CreateShaderModule), HOOK(DestroyShaderModule),
    HOOK(CreateGraphicsPipelines), HOOK(WaitForPresentKHR), HOOK(WaitForPresent2KHR),
};
#undef HOOK

template <size_t N>
PFN_vkVoidFunction findHook(const Hook (&hooks)[N], const char *name)
{
    for (const Hook &hook : hooks) {
        if (strcmp(hook.name, name) == 0)
            return hook.function;
    }
    return nullptr;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL GetDeviceProcAddr(VkDevice handle, const char *name)
{
    Device *device = findDevice(handle);
    if (!device)
        return nullptr;
    const PFN_vkVoidFunction next = device->getProcAddr(handle, name);
    // A function that the device doesn't have must stay missing
    if (next) {
        if (const auto hook = findHook(kDeviceHooks, name)) {
            // Without Reflex on our side these go straight to the driver
            if (!device->reflex && strstr(name, "Latency"))
                return next;
            return hook;
        }
    }
    return next;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL GetInstanceProcAddr(VkInstance handle, const char *name)
{
    if (const auto hook = findHook(kInstanceHooks, name))
        return hook;
    if (!handle)
        return nullptr;
    Instance *instance = findInstance(handle);
    if (!instance)
        return nullptr;
    const PFN_vkVoidFunction next = instance->getProcAddr(handle, name);
    if (next && !strstr(name, "Latency")) {
        if (const auto hook = findHook(kDeviceHooks, name))
            return hook;
        if (const auto hook = findHook(kSurfaceHooks, name))
            return hook;
    }
    return next;
}

} // namespace

LAYER_EXPORT VKAPI_ATTR VkResult VKAPI_CALL
vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface *version)
{
    if (!version || version->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT
        || version->loaderLayerInterfaceVersion < 2)
        return VK_ERROR_INITIALIZATION_FAILED;
    version->loaderLayerInterfaceVersion = 2;
    version->pfnGetInstanceProcAddr = GetInstanceProcAddr;
    version->pfnGetDeviceProcAddr = GetDeviceProcAddr;
    version->pfnGetPhysicalDeviceProcAddr = nullptr;
    return VK_SUCCESS;
}
