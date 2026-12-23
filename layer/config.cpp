#include "config.h"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>
#include <unistd.h>

namespace {

// The global settings are meant for games. These use Vulkan or may do so, and a
// frame limit or V-Sync override would only harm them. A program with settings
// of its own is never skipped.
const char *const kNotGames[] = {
    "kwin_wayland", "plasmashell", "xwayland", "gnome-shell", "mutter", "gamescope",
    "sway", "hyprland", "nvapp", "steam", "steamwebhelper", "chromium", "chrome",
    "brave", "firefox", "electron", "code", "codium", "discord", "obs", "vlc", "mpv",
    "vulkaninfo", "nvidia-settings",
};

std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return s;
}

std::string trim(const std::string &s)
{
    const auto first = s.find_first_not_of(" \t\r");
    if (first == std::string::npos)
        return {};
    return s.substr(first, s.find_last_not_of(" \t\r") - first + 1);
}

// Windows games have a path such as S:\common\Game\Game.exe
std::string baseName(const std::string &path)
{
    const auto pos = path.find_last_of("/\\");
    return pos == std::string::npos ? path : path.substr(pos + 1);
}

int number(const std::string &s, int min, int max)
{
    const long value = std::strtol(s.c_str(), nullptr, 10);
    return int(std::clamp<long>(value, min, max));
}

void assign(Settings &s, const std::string &key, const std::string &value)
{
    if (key == "low_latency") {
        s.lowLatency = value == "on"      ? LowLatency::On
                       : value == "ultra" ? LowLatency::Ultra
                       : value == "boost" ? LowLatency::Boost
                                          : LowLatency::Off;
    } else if (key == "vsync") {
        s.vsync = value == "on"         ? VSync::On
                  : value == "off"      ? VSync::Off
                  : value == "fast"     ? VSync::Fast
                  : value == "adaptive" ? VSync::Adaptive
                                        : VSync::App;
    } else if (key == "fps_limit" || key == "background_fps") {
        const int limit = number(value, 0, 1000);
        (key == "fps_limit" ? s.fpsLimit : s.backgroundFps) = limit < 10 ? 0 : limit;
    } else if (key == "transparency_aa") {
        s.transparencyAA = number(value, 0, 8);
    } else if (key == "anisotropy") {
        s.anisotropy = number(value, 0, 16);
    } else if (key == "power") {
        s.preferPerformance = value == "max";
    } else if (key == "texture_quality") {
        s.highQuality = value == "highQuality";
        s.anisotropyCap = value == "highPerformance" ? 2 : value == "performance" ? 4 : 0;
    } else if (key == "lod_bias") {
        s.lodBias.reset();
        float bias;
        const auto end = value.data() + value.size();
        const auto result = std::from_chars(value.data(), end, bias);
        if (result.ec == std::errc{} && result.ptr == end && bias >= -2 && bias <= 2)
            s.lodBias = bias;
    } else if (key == "negative_lod") {
        s.clampNegativeLod = value == "clamp";
    } else if (key == "sample_optimization") {
        // Existing profiles use "on" for the original 4x limit.
        s.sampleCap = value == "on" ? 4 : value == "2x" ? 2 : value == "8x" ? 8 : 0;
    } else if (key == "trilinear_optimization") {
        s.trilinearOptimization = value == "on";
    }
}

} // namespace

ProcessId currentProcess()
{
    ProcessId id;
    const char *app = std::getenv("SteamAppId");
    if (app && *app && std::string(app) != "0")
        id.steamAppId = app;

    char exe[4096];
    const ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe));
    if (n > 0)
        id.names.push_back(lower(baseName(std::string(exe, size_t(n)))));

    std::ifstream cmdline("/proc/self/cmdline", std::ios::binary);
    std::string arg0;
    if (std::getline(cmdline, arg0, '\0') && !arg0.empty())
        id.names.push_back(lower(baseName(arg0)));
    return id;
}

std::string configPath()
{
    if (const char *path = std::getenv("NVAPP_LAYER_CONFIG"))
        return path;
    const char *config = std::getenv("XDG_CONFIG_HOME");
    if (config && *config == '/')
        return std::string(config) + "/nvapp/layer.conf";
    const char *home = std::getenv("HOME");
    return home ? std::string(home) + "/.config/nvapp/layer.conf" : std::string();
}

Settings parseSettings(const std::string &text, const ProcessId &process)
{
    const auto isProcess = [&](const std::string &section) {
        if (section.rfind("steam:", 0) == 0)
            return !process.steamAppId.empty() && section.substr(6) == process.steamAppId;
        if (section.rfind("exe:", 0) == 0) {
            const std::string name = lower(section.substr(4));
            return std::find(process.names.begin(), process.names.end(), name)
                   != process.names.end();
        }
        return false;
    };

    Settings global, own;
    std::vector<std::pair<std::string, std::string>> ownValues;
    bool found = false;
    enum { None, Global, Own } section = None;

    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#')
            continue;
        if (line.front() == '[' && line.back() == ']') {
            const std::string name = line.substr(1, line.size() - 2);
            section = name == "global" ? Global : isProcess(name) ? Own : None;
            found = found || section == Own;
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string::npos || section == None)
            continue;
        const std::string key = trim(line.substr(0, eq));
        const std::string value = trim(line.substr(eq + 1));
        if (section == Global)
            assign(global, key, value);
        else
            ownValues.emplace_back(key, value);
    }

    const bool notGame = std::any_of(process.names.begin(), process.names.end(), [](auto &name) {
        return std::find(std::begin(kNotGames), std::end(kNotGames), name) != std::end(kNotGames);
    });
    if (notGame && !found)
        return {};

    own = global;
    for (const auto &[key, value] : ownValues)
        assign(own, key, value);
    own.active = true;
    return own;
}
