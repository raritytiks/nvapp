// The few functions of NVIDIA's management library that the app needs. Loaded at
// run time, so that the app also starts without the driver. No Qt, because the
// helper that runs as root uses it too.
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct Range {
    int min = 0;
    int max = 0;
    bool valid() const { return max > min; }
};

struct GpuStatus {
    int load = 0;             // %
    int memoryLoad = 0;       // %
    int temperature = 0;      // °C
    double power = 0;         // W
    double powerLimit = 0;    // W
    uint64_t memoryUsed = 0;  // bytes
    uint64_t memoryTotal = 0;
    int coreClock = 0;        // MHz
    int memoryClock = 0;
    int fan = -1;             // %, -1 without a fan
    int performanceState = -1;
    int powerMizer = -1;
    int pcieGeneration = 0;
    int pcieWidth = 0;
    uint64_t throttleReasons = 0;
};

struct GpuInfo {
    std::string name;
    std::string uuid;
    std::string pciId;        // vendor:device
    std::string vbios;
    int architecture = 0;     // NVML_DEVICE_ARCH_*
    int maxCoreClock = 0;
    int maxMemoryClock = 0;
    int maxPcieGeneration = 0;
    int maxPcieWidth = 0;
    bool resizableBar = false;
    int fans = 0;
};

// Everything that can be tuned, with the limits the driver reports
struct GpuTuning {
    std::optional<int> powerLimit;    // W
    int powerDefault = 0;
    Range powerRange;
    std::optional<int> coreOffset;    // MHz
    Range coreRange;
    std::optional<int> memoryOffset;  // MHz
    Range memoryRange;
    std::optional<int> temperatureTarget; // °C
    Range temperatureRange;
    std::optional<int> fanSpeed;      // %, only set when the fan is controlled by hand
    Range fanRange;
};

class Nvml {
public:
    static constexpr int kArchAda = 8; // RTX 40

    Nvml();
    ~Nvml();
    Nvml(const Nvml &) = delete;

    bool ok() const { return m_ok; }
    const std::string &error() const { return m_error; }
    std::string driverVersion() const;

    int count() const { return int(m_devices.size()); }
    int find(const std::string &uuid) const; // -1 if there is none
    GpuInfo info(int index) const;
    GpuStatus status(int index) const;
    GpuTuning tuning(int index) const;

    // These need root. They return an empty string or what went wrong.
    std::string setPowerLimit(int index, int watts);
    std::string setCoreOffset(int index, int mhz);
    std::string setMemoryOffset(int index, int mhz);
    std::string setTemperatureTarget(int index, int celsius);
    std::string setFanSpeed(int index, int percent); // -1: automatic

private:
    struct Api;
    std::string message(int result) const;

    Api *m_api;
    bool m_ok = false;
    std::string m_error;
    std::vector<void *> m_devices;
};
