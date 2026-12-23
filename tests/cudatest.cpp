// Allocates more memory than NVAPP_CUDA_LIMIT allows and computes with it:
//   NVAPP_CUDA_LIMIT=64 LD_AUDIT=build/libnvapp-cuda.so cudatest [direct]
// Without the library it only shows that the test itself works. "direct" looks
// up the functions as old programs do.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <vector>

using Pointer = unsigned long long;

static void *library;
static int (*ask)(const char *, void **, int, unsigned long long, int *);

template <typename... A>
static int call(const char *name, const char *exported, A... arguments)
{
    void *function = nullptr;
    int status;
    if (ask)
        ask(name, &function, 12000, 0, &status);
    else
        function = dlsym(library, exported);
    if (!function) {
        printf("%s is missing\n", name);
        exit(1);
    }
    return reinterpret_cast<int (*)(A...)>(function)(arguments...);
}
#define CUDA(name, ...) call("cu" #name, "cu" #name __VA_OPT__(,) __VA_ARGS__)
#define CUDA2(name, ...) call("cu" #name, "cu" #name "_v2", __VA_ARGS__)
#define CHECK(condition) do { if (!(condition)) { printf("failed: %s (line %d)\n", #condition, __LINE__); exit(1); } } while (0)

// c[i] = a[i] * 3 + b[i]
static const char kKernel[] = R"(
.version 6.0
.target sm_50
.address_size 64
.visible .entry combine(.param .u64 a, .param .u64 b, .param .u64 c)
{
    .reg .u32 %r<8>;
    .reg .u64 %d<12>;
    ld.param.u64 %d1, [a];
    ld.param.u64 %d2, [b];
    ld.param.u64 %d3, [c];
    mov.u32 %r1, %ctaid.x;
    mov.u32 %r2, %ntid.x;
    mov.u32 %r3, %tid.x;
    mad.lo.u32 %r4, %r1, %r2, %r3;
    mul.wide.u32 %d4, %r4, 4;
    add.u64 %d5, %d1, %d4;
    add.u64 %d6, %d2, %d4;
    add.u64 %d7, %d3, %d4;
    ld.global.u32 %r5, [%d5];
    ld.global.u32 %r6, [%d6];
    mad.lo.u32 %r7, %r5, 3, %r6;
    st.global.u32 [%d7], %r7;
    ret;
}
)";

int main(int argc, char **)
{
    library = dlopen("libcuda.so.1", RTLD_NOW);
    CHECK(library);
    if (argc < 2)
        ask = reinterpret_cast<decltype(ask)>(dlsym(library, "cuGetProcAddress_v2"));
    int device;
    void *context, *module, *kernel;
    CHECK(CUDA(Init, 0u) == 0);
    CHECK(CUDA(DeviceGet, &device, 0) == 0);
    // Other versions of this one have other arguments
    const auto create = reinterpret_cast<int (*)(void **, unsigned, int)>(dlsym(library, "cuCtxCreate_v2"));
    CHECK(create && create(&context, 0, device) == 0);
    CHECK(CUDA(ModuleLoadData, &module, static_cast<const void *>(kKernel)) == 0);
    CHECK(CUDA(ModuleGetFunction, &kernel, module, "combine") == 0);

    constexpr size_t kSize = 32 << 20, kCount = kSize / 4;
    std::vector<uint32_t> data(kCount), result(kCount);
    for (size_t i = 0; i < kCount; ++i)
        data[i] = uint32_t(i * 2654435761u);
    int host = 0;
    for (int round = 0; round < 6; ++round) {
        Pointer p[5];
        for (Pointer &pointer : p)
            CHECK(CUDA2(MemAlloc, &pointer, kSize) == 0);
        host = 0;
        for (Pointer pointer : p) {
            unsigned type = 0;
            CHECK(CUDA(PointerGetAttribute, static_cast<void *>(&type), 2, pointer) == 0);
            host += type == 1;
        }
        // On the card and in system memory, in all roles
        CHECK(CUDA2(MemcpyHtoD, p[0], static_cast<const void *>(data.data()), kSize) == 0);
        CHECK(CUDA2(MemsetD32, p[4], 7u, kCount) == 0);
        CHECK(CUDA2(MemcpyDtoD, p[3], p[0], kSize) == 0);
        for (int target = 1; target < 3; ++target) {
            void *arguments[] = {&p[3], &p[4], &p[target]};
            CHECK(CUDA(LaunchKernel, kernel, unsigned(kCount / 256), 1u, 1u, 256u, 1u, 1u, 0u,
                       static_cast<void *>(nullptr), static_cast<void **>(arguments), static_cast<void **>(nullptr)) == 0);
            CHECK(CUDA2(MemcpyDtoH, static_cast<void *>(result.data()), p[target], kSize) == 0);
            for (size_t i = 0; i < kCount; ++i)
                CHECK(result[i] == data[i] * 3 + 7);
        }
        Pointer pitched, async;
        size_t pitch = 0;
        CHECK(CUDA2(MemAllocPitch, &pitched, &pitch, size_t(1001), size_t(20000), 4u) == 0 && pitch >= 1001);
        CHECK(CUDA2(MemsetD2D8, pitched, pitch, static_cast<unsigned char>(1), size_t(1001), size_t(20000)) == 0);
        CHECK(CUDA(MemAllocAsync, &async, kSize, static_cast<void *>(nullptr)) == 0);
        CHECK(CUDA2(MemsetD32, async, 9u, kCount) == 0);
        CHECK(CUDA(MemFreeAsync, async, static_cast<void *>(nullptr)) == 0);
        CHECK(CUDA2(MemFree, pitched) == 0);
        for (Pointer pointer : p)
            CHECK(CUDA2(MemFree, pointer) == 0);
        CHECK(CUDA2(MemFree, p[4]) != 0); // it is gone
    }
    CHECK(CUDA(CtxSynchronize) == 0);
    Pointer huge;
    CHECK(CUDA2(MemAlloc, &huge, size_t(1) << 46) == 2); // neither has that much
    CHECK(CUDA2(CtxDestroy, context) == 0);
    printf("passed, %d of 5 blocks in system memory\n", host);
}
