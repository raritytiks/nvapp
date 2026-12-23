#include "nvml.h"

#include <algorithm>
#include <cstdio>
#include <dlfcn.h>

namespace {

using Device = void *;

struct PowerMizerModes { unsigned currentMode, mode, supportedPowerMizerModes; };
struct Utilization { unsigned gpu, memory; };
struct Memory { unsigned long long total, free, used; };
struct PciInfo {
    char legacyBusId[16];
    unsigned domain, bus, device;
    unsigned id, subsystem; // id: device in the upper half, vendor in the lower one
    char busId[32];
};
struct ClockOffset {
    unsigned version;
    unsigned type;
    unsigned pstate;
    int offset, min, max;
};
constexpr unsigned kClockOffsetVersion = unsigned(sizeof(ClockOffset)) | (1u << 24);

enum { kClockGraphics = 0, kClockMemory = 2 };
enum { kTemperatureGpu = 0 };
enum { kThresholdAcousticMin = 4, kThresholdAcousticCurrent = 5, kThresholdAcousticMax = 6 };
enum { kFanAutomatic = 0, kFanManual = 1 };

// More than this makes most cards crash, so it is not offered
constexpr Range kSaneCore {-500, 300};
constexpr Range kSaneMemory {-1000, 2000};

Range within(Range a, Range b) { return {std::max(a.min, b.min), std::min(a.max, b.max)}; }

} // namespace

struct Nvml::Api {
    void *library = nullptr;

#define NVML(result, name, ...) result (*name)(__VA_ARGS__) = nullptr
    NVML(int, nvmlInit_v2, );
    NVML(int, nvmlShutdown, );
    NVML(const char *, nvmlErrorString, int);
    NVML(int, nvmlSystemGetDriverVersion, char *, unsigned);
    NVML(int, nvmlDeviceGetCount_v2, unsigned *);
    NVML(int, nvmlDeviceGetHandleByIndex_v2, unsigned, Device *);
    NVML(int, nvmlDeviceGetName, Device, char *, unsigned);
    NVML(int, nvmlDeviceGetUUID, Device, char *, unsigned);
    NVML(int, nvmlDeviceGetVbiosVersion, Device, char *, unsigned);
    NVML(int, nvmlDeviceGetPciInfo_v3, Device, PciInfo *);
    NVML(int, nvmlDeviceGetArchitecture, Device, unsigned *);
    NVML(int, nvmlDeviceGetUtilizationRates, Device, Utilization *);
    NVML(int, nvmlDeviceGetMemoryInfo, Device, Memory *);
    NVML(int, nvmlDeviceGetBAR1MemoryInfo, Device, Memory *);
    NVML(int, nvmlDeviceGetTemperature, Device, int, unsigned *);
    NVML(int, nvmlDeviceGetTemperatureThreshold, Device, int, unsigned *);
    NVML(int, nvmlDeviceGetPowerUsage, Device, unsigned *);
    NVML(int, nvmlDeviceGetPowerManagementLimit, Device, unsigned *);
    NVML(int, nvmlDeviceGetEnforcedPowerLimit, Device, unsigned *);
    NVML(int, nvmlDeviceGetPowerManagementDefaultLimit, Device, unsigned *);
    NVML(int, nvmlDeviceGetPowerManagementLimitConstraints, Device, unsigned *, unsigned *);
    NVML(int, nvmlDeviceGetClockInfo, Device, int, unsigned *);
    NVML(int, nvmlDeviceGetMaxClockInfo, Device, int, unsigned *);
    NVML(int, nvmlDeviceGetFanSpeed_v2, Device, unsigned, unsigned *);
    NVML(int, nvmlDeviceGetNumFans, Device, unsigned *);
    NVML(int, nvmlDeviceGetMinMaxFanSpeed, Device, unsigned *, unsigned *);
    NVML(int, nvmlDeviceGetFanControlPolicy_v2, Device, unsigned, unsigned *);
    NVML(int, nvmlDeviceGetTargetFanSpeed, Device, unsigned, unsigned *);
    NVML(int, nvmlDeviceGetPowerMizerMode_v1, Device, PowerMizerModes *);
    NVML(int, nvmlDeviceGetPerformanceState, Device, int *);
    NVML(int, nvmlDeviceGetCurrPcieLinkGeneration, Device, unsigned *);
    NVML(int, nvmlDeviceGetCurrPcieLinkWidth, Device, unsigned *);
    NVML(int, nvmlDeviceGetMaxPcieLinkGeneration, Device, unsigned *);
    NVML(int, nvmlDeviceGetMaxPcieLinkWidth, Device, unsigned *);
    NVML(int, nvmlDeviceGetCurrentClocksEventReasons, Device, unsigned long long *);
    NVML(int, nvmlDeviceGetClockOffsets, Device, ClockOffset *);
    NVML(int, nvmlDeviceSetClockOffsets, Device, ClockOffset *);
    NVML(int, nvmlDeviceSetPowerManagementLimit, Device, unsigned);
    NVML(int, nvmlDeviceSetTemperatureThreshold, Device, int, int *);
    NVML(int, nvmlDeviceSetFanSpeed_v2, Device, unsigned, unsigned);
    NVML(int, nvmlDeviceSetDefaultFanSpeed_v2, Device, unsigned);
#undef NVML

    bool load()
    {
        library = dlopen("libnvidia-ml.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!library)
            return false;
#define LOAD(name) name = reinterpret_cast<decltype(name)>(dlsym(library, #name))
        LOAD(nvmlInit_v2);
        LOAD(nvmlShutdown);
        LOAD(nvmlErrorString);
        LOAD(nvmlSystemGetDriverVersion);
        LOAD(nvmlDeviceGetCount_v2);
        LOAD(nvmlDeviceGetHandleByIndex_v2);
        LOAD(nvmlDeviceGetName);
        LOAD(nvmlDeviceGetUUID);
        LOAD(nvmlDeviceGetVbiosVersion);
        LOAD(nvmlDeviceGetPciInfo_v3);
        LOAD(nvmlDeviceGetArchitecture);
        LOAD(nvmlDeviceGetUtilizationRates);
        LOAD(nvmlDeviceGetMemoryInfo);
        LOAD(nvmlDeviceGetBAR1MemoryInfo);
        LOAD(nvmlDeviceGetTemperature);
        LOAD(nvmlDeviceGetTemperatureThreshold);
        LOAD(nvmlDeviceGetPowerUsage);
        LOAD(nvmlDeviceGetPowerManagementLimit);
        LOAD(nvmlDeviceGetEnforcedPowerLimit);
        LOAD(nvmlDeviceGetPowerManagementDefaultLimit);
        LOAD(nvmlDeviceGetPowerManagementLimitConstraints);
        LOAD(nvmlDeviceGetClockInfo);
        LOAD(nvmlDeviceGetMaxClockInfo);
        LOAD(nvmlDeviceGetFanSpeed_v2);
        LOAD(nvmlDeviceGetNumFans);
        LOAD(nvmlDeviceGetMinMaxFanSpeed);
        LOAD(nvmlDeviceGetFanControlPolicy_v2);
        LOAD(nvmlDeviceGetTargetFanSpeed);
        LOAD(nvmlDeviceGetPowerMizerMode_v1);
        LOAD(nvmlDeviceGetPerformanceState);
        LOAD(nvmlDeviceGetCurrPcieLinkGeneration);
        LOAD(nvmlDeviceGetCurrPcieLinkWidth);
        LOAD(nvmlDeviceGetMaxPcieLinkGeneration);
        LOAD(nvmlDeviceGetMaxPcieLinkWidth);
        LOAD(nvmlDeviceGetCurrentClocksEventReasons);
        LOAD(nvmlDeviceGetClockOffsets);
        LOAD(nvmlDeviceSetClockOffsets);
        LOAD(nvmlDeviceSetPowerManagementLimit);
        LOAD(nvmlDeviceSetTemperatureThreshold);
        LOAD(nvmlDeviceSetFanSpeed_v2);
        LOAD(nvmlDeviceSetDefaultFanSpeed_v2);
#undef LOAD
        return nvmlInit_v2 && nvmlDeviceGetCount_v2 && nvmlDeviceGetHandleByIndex_v2;
    }
};

namespace {

// Calls a function that an older driver may not have, or that the card refuses
template <typename F, typename... Args>
bool call(F function, Args... args)
{
    return function && function(args...) == 0;
}

template <typename F>
std::string text(F function, Device device)
{
    char buffer[96] = {};
    return call(function, device, buffer, unsigned(sizeof(buffer))) ? buffer : std::string();
}

template <typename F, typename... Args>
int value(F function, Device device, Args... args)
{
    unsigned v = 0;
    return call(function, device, args..., &v) ? int(v) : 0;
}

} // namespace

Nvml::Nvml() : m_api(new Api)
{
    if (!m_api->load()) {
        m_error = "The NVIDIA driver is not installed (libnvidia-ml.so.1 is missing).";
        return;
    }
    if (const int result = m_api->nvmlInit_v2(); result != 0) {
        m_error = "The NVIDIA driver does not answer: " + message(result);
        return;
    }
    unsigned count = 0;
    m_api->nvmlDeviceGetCount_v2(&count);
    for (unsigned i = 0; i < count; ++i) {
        Device device = nullptr;
        if (m_api->nvmlDeviceGetHandleByIndex_v2(i, &device) == 0)
            m_devices.push_back(device);
    }
    m_ok = !m_devices.empty();
    if (!m_ok)
        m_error = "The driver is running, but it found no NVIDIA graphics card.";
}

Nvml::~Nvml()
{
    if (m_api->library && m_api->nvmlShutdown)
        m_api->nvmlShutdown();
    delete m_api;
}

std::string Nvml::message(int result) const
{
    return m_api->nvmlErrorString ? m_api->nvmlErrorString(result)
                                  : "error " + std::to_string(result);
}

std::string Nvml::driverVersion() const
{
    char buffer[96] = {};
    return call(m_api->nvmlSystemGetDriverVersion, buffer, unsigned(sizeof(buffer)))
               ? buffer
               : std::string();
}

int Nvml::find(const std::string &uuid) const
{
    for (int i = 0; i < count(); ++i) {
        if (text(m_api->nvmlDeviceGetUUID, m_devices[size_t(i)]) == uuid)
            return i;
    }
    return -1;
}

GpuInfo Nvml::info(int index) const
{
    const Device d = m_devices.at(size_t(index));
    GpuInfo info;
    info.name = text(m_api->nvmlDeviceGetName, d);
    info.uuid = text(m_api->nvmlDeviceGetUUID, d);
    info.vbios = text(m_api->nvmlDeviceGetVbiosVersion, d);
    if (PciInfo pci {}; call(m_api->nvmlDeviceGetPciInfo_v3, d, &pci)) {
        char id[16];
        snprintf(id, sizeof(id), "%04x:%04x", pci.id & 0xffff, pci.id >> 16);
        info.pciId = id;
    }
    info.architecture = value(m_api->nvmlDeviceGetArchitecture, d);
    info.maxCoreClock = value(m_api->nvmlDeviceGetMaxClockInfo, d, int(kClockGraphics));
    info.maxMemoryClock = value(m_api->nvmlDeviceGetMaxClockInfo, d, int(kClockMemory));
    info.maxPcieGeneration = value(m_api->nvmlDeviceGetMaxPcieLinkGeneration, d);
    info.maxPcieWidth = value(m_api->nvmlDeviceGetMaxPcieLinkWidth, d);
    info.fans = value(m_api->nvmlDeviceGetNumFans, d);
    Memory bar {}, memory {};
    if (call(m_api->nvmlDeviceGetBAR1MemoryInfo, d, &bar)
        && call(m_api->nvmlDeviceGetMemoryInfo, d, &memory))
        info.resizableBar = bar.total >= memory.total; // otherwise the window has 256 MB
    return info;
}

GpuStatus Nvml::status(int index) const
{
    const Device d = m_devices.at(size_t(index));
    GpuStatus s;
    Utilization load {};
    if (call(m_api->nvmlDeviceGetUtilizationRates, d, &load)) {
        s.load = int(load.gpu);
        s.memoryLoad = int(load.memory);
    }
    Memory memory {};
    if (call(m_api->nvmlDeviceGetMemoryInfo, d, &memory)) {
        s.memoryUsed = memory.used;
        s.memoryTotal = memory.total;
    }
    s.temperature = value(m_api->nvmlDeviceGetTemperature, d, int(kTemperatureGpu));
    s.power = value(m_api->nvmlDeviceGetPowerUsage, d) / 1000.0;
    s.powerLimit = value(m_api->nvmlDeviceGetEnforcedPowerLimit, d) / 1000.0;
    s.coreClock = value(m_api->nvmlDeviceGetClockInfo, d, int(kClockGraphics));
    s.memoryClock = value(m_api->nvmlDeviceGetClockInfo, d, int(kClockMemory));
    if (unsigned fan = 0; call(m_api->nvmlDeviceGetFanSpeed_v2, d, 0u, &fan))
        s.fan = int(fan);
    if (int state = 0; call(m_api->nvmlDeviceGetPerformanceState, d, &state) && state <= 15)
        s.performanceState = state;
    PowerMizerModes modes {};
    if (call(m_api->nvmlDeviceGetPowerMizerMode_v1, d, &modes) && modes.currentMode < 4)
        s.powerMizer = int(modes.currentMode);
    s.pcieGeneration = value(m_api->nvmlDeviceGetCurrPcieLinkGeneration, d);
    s.pcieWidth = value(m_api->nvmlDeviceGetCurrPcieLinkWidth, d);
    if (unsigned long long reasons = 0;
        call(m_api->nvmlDeviceGetCurrentClocksEventReasons, d, &reasons))
        s.throttleReasons = reasons;
    return s;
}

GpuTuning Nvml::tuning(int index) const
{
    const Device d = m_devices.at(size_t(index));
    GpuTuning t;
    unsigned a = 0, b = 0;
    if (call(m_api->nvmlDeviceGetPowerManagementLimitConstraints, d, &a, &b)) {
        t.powerRange = {int(a / 1000), int(b / 1000)};
        t.powerDefault = value(m_api->nvmlDeviceGetPowerManagementDefaultLimit, d) / 1000;
        if (unsigned limit = 0; call(m_api->nvmlDeviceGetPowerManagementLimit, d, &limit))
            t.powerLimit = int(limit / 1000);
    }
    const auto offset = [&](unsigned type, Range sane, std::optional<int> &out, Range &range) {
        ClockOffset o {kClockOffsetVersion, type, 0, 0, 0, 0};
        if (call(m_api->nvmlDeviceGetClockOffsets, d, &o)) {
            out = o.offset;
            range = within({o.min, o.max}, sane);
        }
    };
    offset(kClockGraphics, kSaneCore, t.coreOffset, t.coreRange);
    offset(kClockMemory, kSaneMemory, t.memoryOffset, t.memoryRange);

    unsigned current = 0;
    if (call(m_api->nvmlDeviceGetTemperatureThreshold, d, int(kThresholdAcousticCurrent), &current)
        && call(m_api->nvmlDeviceGetTemperatureThreshold, d, int(kThresholdAcousticMin), &a)
        && call(m_api->nvmlDeviceGetTemperatureThreshold, d, int(kThresholdAcousticMax), &b)) {
        t.temperatureTarget = int(current);
        t.temperatureRange = {int(a), int(b)};
    }
    if (call(m_api->nvmlDeviceGetMinMaxFanSpeed, d, &a, &b)) {
        t.fanRange = {int(a), int(b)};
        unsigned policy = kFanAutomatic;
        if (call(m_api->nvmlDeviceGetFanControlPolicy_v2, d, 0u, &policy) && policy == kFanManual)
            t.fanSpeed = value(m_api->nvmlDeviceGetTargetFanSpeed, d, 0u);
    }
    return t;
}

namespace {

std::string outside(const char *what, int value, Range range)
{
    if (range.valid() && value >= range.min && value <= range.max)
        return {};
    if (!range.valid())
        return std::string(what) + " can't be changed on this card.";
    return std::string(what) + " must be between " + std::to_string(range.min) + " and "
           + std::to_string(range.max) + ".";
}

} // namespace

std::string Nvml::setPowerLimit(int index, int watts)
{
    if (auto error = outside("Power limit", watts, tuning(index).powerRange); !error.empty())
        return error;
    if (!m_api->nvmlDeviceSetPowerManagementLimit)
        return "The driver is too old for this.";
    const int r = m_api->nvmlDeviceSetPowerManagementLimit(m_devices.at(size_t(index)),
                                                           unsigned(watts) * 1000);
    return r ? "Power limit: " + message(r) : std::string();
}

std::string Nvml::setCoreOffset(int index, int mhz)
{
    if (auto error = outside("Core clock offset", mhz, tuning(index).coreRange); !error.empty())
        return error;
    if (!m_api->nvmlDeviceSetClockOffsets)
        return "The driver is too old for this.";
    ClockOffset o {kClockOffsetVersion, kClockGraphics, 0, mhz, 0, 0};
    const int r = m_api->nvmlDeviceSetClockOffsets(m_devices.at(size_t(index)), &o);
    return r ? "Core clock offset: " + message(r) : std::string();
}

std::string Nvml::setMemoryOffset(int index, int mhz)
{
    if (auto error = outside("Memory clock offset", mhz, tuning(index).memoryRange); !error.empty())
        return error;
    if (!m_api->nvmlDeviceSetClockOffsets)
        return "The driver is too old for this.";
    ClockOffset o {kClockOffsetVersion, kClockMemory, 0, mhz, 0, 0};
    const int r = m_api->nvmlDeviceSetClockOffsets(m_devices.at(size_t(index)), &o);
    return r ? "Memory clock offset: " + message(r) : std::string();
}

std::string Nvml::setTemperatureTarget(int index, int celsius)
{
    if (auto error = outside("Temperature target", celsius, tuning(index).temperatureRange);
        !error.empty())
        return error;
    if (!m_api->nvmlDeviceSetTemperatureThreshold)
        return "The driver is too old for this.";
    const int r = m_api->nvmlDeviceSetTemperatureThreshold(m_devices.at(size_t(index)),
                                                           kThresholdAcousticCurrent, &celsius);
    return r ? "Temperature target: " + message(r) : std::string();
}

std::string Nvml::setFanSpeed(int index, int percent)
{
    const Device d = m_devices.at(size_t(index));
    if (percent >= 0) {
        if (auto error = outside("Fan speed", percent, tuning(index).fanRange); !error.empty())
            return error;
    }
    if (!m_api->nvmlDeviceSetFanSpeed_v2 || !m_api->nvmlDeviceSetDefaultFanSpeed_v2)
        return "The driver is too old for this.";
    const unsigned fans = unsigned(value(m_api->nvmlDeviceGetNumFans, d));
    for (unsigned fan = 0; fan < fans; ++fan) {
        const int r = percent < 0 ? m_api->nvmlDeviceSetDefaultFanSpeed_v2(d, fan)
                                  : m_api->nvmlDeviceSetFanSpeed_v2(d, fan, unsigned(percent));
        if (r)
            return "Fan speed: " + message(r);
    }
    return {};
}
