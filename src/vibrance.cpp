#include "vibrance.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sys/ioctl.h>
#include <unistd.h>

namespace vibrance {
namespace {

namespace fs = std::filesystem;

// NVIDIA publishes the interface as part of its open kernel modules, but changes
// it between releases. This is all that differs in the parts used here. The
// module compares the size of every request with its own and rejects others.
struct Layout {
    int from, to;           // first number of the driver version
    uint32_t allocSize;     // of the request that opens a graphics card
    uint32_t status, device, display; // where its answer has these
    uint32_t setAttribute;  // number of the request, the one that reads is next
};
constexpr Layout kLayouts[] = {
    {575, 595, 1512, 624, 628, 644, 22},
    {610, 610, 1440, 624, 628, 644, 22},
    {615, 615, 1448, 624, 628, 644, 21},
    {620, 621, 1440, 624, 628, 640, 21},
};
constexpr uint32_t kAllocDevice = 0;
constexpr uint32_t kVibrance = 10; // number of the attribute
constexpr size_t kVersionLength = 32;

const Layout *layout(const std::string &version)
{
    const int major = std::atoi(version.c_str());
    for (const Layout &l : kLayouts) {
        if (major >= l.from && major <= l.to)
            return &l;
    }
    return nullptr;
}

struct Attribute {
    uint32_t device, display, output, attribute;
    int64_t value;
    uint64_t reply; // none when it is set
};
static_assert(sizeof(Attribute) == 32);
constexpr uint32_t kGetSize = 24; // the value is the answer then

class File {
public:
    explicit File(const std::string &path) : m_fd(open(path.c_str(), O_RDWR | O_CLOEXEC)) { }
    ~File() { if (m_fd >= 0) close(m_fd); }
    File(const File &) = delete;
    int fd() const { return m_fd; }

private:
    int m_fd;
};

std::string firstLine(const fs::path &path)
{
    std::ifstream file(path);
    std::string line;
    std::getline(file, line);
    return line;
}

bool request(int fd, uint32_t command, void *data, uint32_t size)
{
    struct { uint32_t command, size; uint64_t address; } params {command, size, uint64_t(uintptr_t(data))};
    return ioctl(fd, _IOWR('m', 0, params), &params) == 0;
}

// The number that the display module uses for a connector
std::optional<uint32_t> outputId(const std::string &connector)
{
    std::error_code error;
    int cards = 0;
    std::optional<uint32_t> id;
    for (const auto &card : fs::directory_iterator("/sys/class/drm", error)) {
        const std::string name = card.path().filename();
        if (name.rfind("card", 0) != 0 || name.find('-') != std::string::npos
            || firstLine(card.path() / "device/vendor") != "0x10de")
            continue;
        ++cards;
        const std::string number = firstLine(card.path() / (name + "-" + connector) / "connector_id");
        if (number.empty())
            continue;
        for (const auto &node : fs::directory_iterator(card.path() / "device/drm", error)) {
            const std::string render = node.path().filename();
            if (render.rfind("renderD", 0) != 0)
                continue;
            const File file("/dev/dri/" + render);
            struct { uint32_t connector, output; } params {uint32_t(std::atoi(number.c_str())), 0};
            constexpr int kDriverCommands = 0x40, kOutputOfConnector = 0x10;
            if (ioctl(file.fd(), _IOWR('d', kDriverCommands + kOutputOfConnector, params), &params) == 0)
                id = params.output;
        }
    }
    // With several cards it is not known which one the module means by a number
    return cards == 1 ? id : std::nullopt;
}

// Opens the card, asks for or sets the vibrance and closes it again
bool access(const std::string &connector, int64_t *value, bool write)
{
    const std::string version = firstLine("/sys/module/nvidia_modeset/version");
    const Layout *const l = layout(version);
    if (!l || version.size() >= kVersionLength)
        return false;
    const std::optional<uint32_t> output = outputId(connector);
    if (!output)
        return false;
    const File module("/dev/nvidia-modeset");
    if (module.fd() < 0)
        return false;

    // The version comes first, the card is number 0. The driver has it open for
    // the desktop already, so this changes nothing about its state.
    alignas(8) unsigned char alloc[2048] {};
    static_assert(sizeof(alloc) > 1512);
    std::memcpy(alloc, version.data(), version.size());
    if (!request(module.fd(), kAllocDevice, alloc, l->allocSize))
        return false;
    const auto field = [&](uint32_t offset) {
        uint32_t v;
        std::memcpy(&v, alloc + offset, sizeof(v));
        return v;
    };
    if (field(l->status) != 0)
        return false;
    Attribute a {field(l->device), field(l->display), *output, kVibrance, write ? *value : 0, 0};
    if (write)
        return request(module.fd(), l->setAttribute, &a, sizeof(a));
    if (!request(module.fd(), l->setAttribute + 1, &a, kGetSize))
        return false;
    *value = a.value;
    return true;
}

} // namespace

bool known(const std::string &driverVersion) { return layout(driverVersion); }

std::optional<int> get(const std::string &connector)
{
    int64_t value = 0;
    if (!access(connector, &value, false) || value < kMin || value > kMax)
        return {};
    return int(value);
}

bool set(const std::string &connector, int value)
{
    int64_t v = std::max(kMin, std::min(value, kMax));
    return access(connector, &v, true);
}

} // namespace vibrance
