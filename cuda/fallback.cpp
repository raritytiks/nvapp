// CUDA programs get system memory when the memory of the graphics card is full,
// instead of an error. Slower, but they keep working. Windows has this built in.
//
// Loaded with LD_AUDIT: the dynamic linker then asks this library about every
// function of the CUDA driver that a program looks up, also with dlsym(). The
// few that allocate and free memory are replaced, all others stay untouched.
//
//   NVAPP_CUDA_LIMIT=<MiB>  behave as if the card had only that much memory
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <link.h>
#include <mutex>
#include <type_traits>
#include <unordered_map>
#include <utility>

#define EXPORT extern "C" __attribute__((visibility("default")))

namespace {

using Result = int;
using Pointer = unsigned long long; // address in the memory of the card
using Stream = void *;
using Context = void *;
constexpr Result kSuccess = 0, kOutOfMemory = 2, kNoContext = 201;

// The functions of the driver
struct Driver {
    Result (*alloc)(Pointer *, size_t);
    Result (*allocPitch)(Pointer *, size_t *, size_t, size_t, unsigned);
    Result (*free)(Pointer);
    // Two variants each: they differ in what stream 0 means
    Result (*allocAsync[2])(Pointer *, size_t, Stream);
    Result (*freeAsync[2])(Pointer, Stream);
    Result (*getProc)(const char *, void **, int, unsigned long long);
    Result (*getProc2)(const char *, void **, int, unsigned long long, int *);
    // Looked up when they are needed
    Result (*hostAlloc)(void **, size_t, unsigned);
    Result (*hostFree)(void *);
    Result (*hostPointer)(Pointer *, void *, unsigned);
    Result (*wait)();
    Result (*contextOf)(Stream, Context *);
    Result (*context)(Context *);
    Result (*push)(Context);
    Result (*pop)(Context *);
} g_driver;

link_map *g_library = nullptr;
std::mutex g_mutex;
struct Block { void *host; size_t size; Context context; };
std::unordered_map<Pointer, Block> g_blocks;    // in system memory
std::unordered_map<Pointer, size_t> g_counted;  // on the card, only with a limit
size_t g_spilled = 0, g_used = 0;

size_t limit()
{
    static const size_t bytes = [] {
        const char *text = getenv("NVAPP_CUDA_LIMIT");
        return text ? size_t(strtoull(text, nullptr, 10)) << 20 : 0;
    }();
    return bytes;
}

// This memory can't be swapped out. Half of the memory at most, as on Windows,
// and enough has to stay for everything else.
bool fits(size_t size)
{
    FILE *file = fopen("/proc/meminfo", "re");
    if (!file)
        return false;
    unsigned long long total = 0, available = 0;
    for (char line[256]; fgets(line, sizeof(line), file);) {
        sscanf(line, "MemTotal: %llu", &total);
        sscanf(line, "MemAvailable: %llu", &available);
    }
    fclose(file);
    constexpr size_t kReserve = size_t(2) << 30;
    const size_t half = size_t(total) * 1024 / 2, free = size_t(available) * 1024;
    return size <= half && g_spilled <= half - size && free > kReserve && size < free - kReserve;
}

bool prepare()
{
    static const bool ready = [] {
        const auto find = [](auto &function, const char *name) {
            function = reinterpret_cast<std::remove_reference_t<decltype(function)>>(dlsym(g_library, name));
            return function != nullptr;
        };
        return find(g_driver.hostAlloc, "cuMemHostAlloc") && find(g_driver.hostFree, "cuMemFreeHost")
               && find(g_driver.hostPointer, "cuMemHostGetDevicePointer_v2")
               && find(g_driver.wait, "cuCtxSynchronize")
               && find(g_driver.contextOf, "cuStreamGetCtx")
               && find(g_driver.context, "cuCtxGetCurrent")
               && find(g_driver.push, "cuCtxPushCurrent_v2")
               && find(g_driver.pop, "cuCtxPopCurrent_v2");
    }();
    return ready;
}

// A thread may work with streams and addresses without a context of its own, the
// functions for system memory need one.
class InContext {
public:
    explicit InContext(Context context) : m_pushed(context && g_driver.push(context) == kSuccess) { }
    ~InContext()
    {
        Context old;
        if (m_pushed)
            g_driver.pop(&old);
    }
    InContext(const InContext &) = delete;

private:
    const bool m_pushed;
};

// Whether the pretended card is full. Always false without a limit.
bool full(size_t size)
{
    std::lock_guard lock(g_mutex);
    return limit() && (size > limit() || g_used > limit() - size);
}

void count(Pointer pointer, size_t size)
{
    if (!limit())
        return;
    std::lock_guard lock(g_mutex);
    g_counted[pointer] = size;
    g_used += size;
}

Result spill(Pointer *out, size_t size, Stream stream = nullptr)
{
    if (!size || !prepare())
        return kOutOfMemory;
    Context context = nullptr;
    if (!stream || g_driver.contextOf(stream, &context) != kSuccess)
        g_driver.context(&context);
    if (!context)
        return kNoContext; // CUDA's own libraries set one then and try again
    const InContext current(context);
    {
        std::lock_guard lock(g_mutex);
        if (!fits(size))
            return kOutOfMemory;
        g_spilled += size; // reserved, other threads may allocate too
    }
    constexpr unsigned kPortable = 1, kDeviceMap = 2;
    void *host = nullptr;
    Pointer pointer = 0;
    bool ok = g_driver.hostAlloc(&host, size, kPortable | kDeviceMap) == kSuccess;
    if (ok && g_driver.hostPointer(&pointer, host, 0) != kSuccess) {
        g_driver.hostFree(host);
        ok = false;
    }
    std::lock_guard lock(g_mutex);
    if (!ok) {
        g_spilled -= size;
        return kOutOfMemory;
    }
    static bool told = false;
    if (!std::exchange(told, true))
        fprintf(stderr, "nvapp: the graphics card is out of memory, using system memory\n");
    g_blocks[pointer] = {host, size, context};
    *out = pointer;
    return kSuccess;
}

// The block if the address is one of ours. It is not in the list any more then.
bool take(Pointer pointer, Block *block)
{
    std::lock_guard lock(g_mutex);
    if (const auto it = g_counted.find(pointer); it != g_counted.end()) {
        g_used -= it->second;
        g_counted.erase(it);
    }
    const auto it = g_blocks.find(pointer);
    if (it == g_blocks.end())
        return false;
    *block = it->second;
    g_blocks.erase(it);
    return true;
}

Result release(const Block &block, bool wait = false)
{
    const InContext current(block.context);
    if (wait)
        g_driver.wait(); // work that was started before may still use it
    const Result result = g_driver.hostFree(block.host);
    std::lock_guard lock(g_mutex);
    g_spilled -= block.size;
    return result;
}

// ---------------------------------------------------------------------------
// What programs call instead

Result alloc(Pointer *out, size_t size)
{
    const Result result = full(size) ? kOutOfMemory : g_driver.alloc(out, size);
    if (result == kSuccess)
        count(*out, size);
    return result == kOutOfMemory && out ? spill(out, size) : result;
}

Result allocPitch(Pointer *out, size_t *pitch, size_t width, size_t height, unsigned element)
{
    constexpr size_t kAlign = 512;
    const size_t line = (width + kAlign - 1) / kAlign * kAlign;
    size_t size;
    if (line < width || __builtin_mul_overflow(line, height, &size))
        return g_driver.allocPitch(out, pitch, width, height, element);
    const Result result = full(size) ? kOutOfMemory : g_driver.allocPitch(out, pitch, width, height, element);
    if (result == kSuccess)
        count(*out, *pitch * height);
    if (result != kOutOfMemory || !out || !pitch || spill(out, size) != kSuccess)
        return result;
    *pitch = line;
    return kSuccess;
}

template <int variant>
Result allocAsync(Pointer *out, size_t size, Stream stream)
{
    const Result result = full(size) ? kOutOfMemory : g_driver.allocAsync[variant](out, size, stream);
    if (result == kSuccess)
        count(*out, size);
    return result == kOutOfMemory && out ? spill(out, size, stream) : result;
}

Result freeMemory(Pointer pointer)
{
    Block block;
    return take(pointer, &block) ? release(block) : g_driver.free(pointer);
}

template <int variant>
Result freeAsync(Pointer pointer, Stream stream)
{
    Block block;
    if (!take(pointer, &block))
        return g_driver.freeAsync[variant](pointer, stream);
    return release(block, true);
}

// Remembers the function of the driver and returns the one to use instead
template <typename T>
void *use(T &original, T mine, void *function)
{
    if (function != reinterpret_cast<void *>(mine))
        original = reinterpret_cast<T>(function);
    return reinterpret_cast<void *>(mine);
}

void *replace(const char *name, void *function);

// Newer programs ask the driver itself for its functions, by names without a
// version. Since CUDA 3.2 they mean the second version of those used here.
void *replaceAsked(const char *name, void *function, int version, unsigned long long flags)
{
    static const struct { const char *asked, *exported[2]; } kNames[] = {
        {"cuMemAlloc", {"cuMemAlloc_v2", "cuMemAlloc_v2"}},
        {"cuMemAllocPitch", {"cuMemAllocPitch_v2", "cuMemAllocPitch_v2"}},
        {"cuMemFree", {"cuMemFree_v2", "cuMemFree_v2"}},
        {"cuMemAllocAsync", {"cuMemAllocAsync", "cuMemAllocAsync_ptsz"}},
        {"cuMemFreeAsync", {"cuMemFreeAsync", "cuMemFreeAsync_ptsz"}},
    };
    constexpr unsigned long long kPerThreadStream = 2;
    if (version >= 3020) {
        for (const auto &[asked, exported] : kNames) {
            if (strcmp(name, asked) == 0)
                return replace(exported[flags & kPerThreadStream ? 1 : 0], function);
        }
    }
    // Asked for itself, in the version that fits the program
    if (strcmp(name, "cuGetProcAddress") == 0)
        return replace(version >= 12000 ? "cuGetProcAddress_v2" : "cuGetProcAddress", function);
    return function;
}

Result getProc(const char *name, void **function, int version, unsigned long long flags)
{
    const Result result = g_driver.getProc(name, function, version, flags);
    if (result == kSuccess && name && function && *function)
        *function = replaceAsked(name, *function, version, flags);
    return result;
}

Result getProc2(const char *name, void **function, int version, unsigned long long flags, int *status)
{
    const Result result = g_driver.getProc2(name, function, version, flags, status);
    if (result == kSuccess && name && function && *function)
        *function = replaceAsked(name, *function, version, flags);
    return result;
}

void *replace(const char *name, void *function)
{
    const auto is = [&](const char *exported) { return strcmp(name, exported) == 0; };
    if (is("cuMemAlloc_v2"))
        return use(g_driver.alloc, alloc, function);
    if (is("cuMemAllocPitch_v2"))
        return use(g_driver.allocPitch, allocPitch, function);
    if (is("cuMemFree_v2"))
        return use(g_driver.free, freeMemory, function);
    if (is("cuMemAllocAsync"))
        return use(g_driver.allocAsync[0], allocAsync<0>, function);
    if (is("cuMemAllocAsync_ptsz"))
        return use(g_driver.allocAsync[1], allocAsync<1>, function);
    if (is("cuMemFreeAsync"))
        return use(g_driver.freeAsync[0], freeAsync<0>, function);
    if (is("cuMemFreeAsync_ptsz"))
        return use(g_driver.freeAsync[1], freeAsync<1>, function);
    if (is("cuGetProcAddress"))
        return use(g_driver.getProc, getProc, function);
    if (is("cuGetProcAddress_v2"))
        return use(g_driver.getProc2, getProc2, function);
    return function;
}

} // namespace

// ---------------------------------------------------------------------------
// Interface of the dynamic linker, see rtld-audit(7)

EXPORT unsigned la_version(unsigned version) { return std::min(version, unsigned(LAV_CURRENT)); }

EXPORT unsigned la_objopen(link_map *map, Lmid_t, uintptr_t *)
{
    const char *name = strrchr(map->l_name, '/');
    name = name ? name + 1 : map->l_name;
    if (strncmp(name, "libcuda.so", 10) != 0)
        return LA_FLG_BINDFROM;
    g_library = map;
    return LA_FLG_BINDTO; // its own calls are not of interest
}

EXPORT uintptr_t la_symbind64(Elf64_Sym *symbol, unsigned, uintptr_t *, uintptr_t *, unsigned *, const char *name)
{
    return reinterpret_cast<uintptr_t>(replace(name, reinterpret_cast<void *>(symbol->st_value)));
}
