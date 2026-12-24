// Starts a game with the variables of its profile:  nvapp-run <command...>
// Steam sets SteamAppId, other programs are recognized by the name of the file.
// If the picture is to be scaled, the game runs inside gamescope.
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

namespace fs = std::filesystem;

// Without a value the variable is removed
using Changes = std::map<std::string, std::optional<std::string>>;

struct Size { int width = 0, height = 0; };

Changes readProfile(int argc, char **argv)
{
    std::string directory;
    if (const char *config = getenv("XDG_CONFIG_HOME"); config && *config == '/')
        directory = config;
    else if (const char *home = getenv("HOME"))
        directory = std::string(home) + "/.config";
    directory += "/nvapp/env/";

    std::ifstream file;
    if (const char *app = getenv("SteamAppId"); app && *app && std::all_of(app, app + strlen(app), isdigit))
        file.open(directory + "steam-" + app + ".env");
    // The game is not always the first word: Proton and wrappers come before it
    for (int i = 1; i < argc && !file.is_open(); ++i) {
        const std::string argument = argv[i];
        const std::string name = argument.substr(argument.find_last_of("/\\") + 1);
        if (!name.empty() && name[0] != '-')
            file.open(directory + "exe-" + name + ".env");
    }
    if (!file.is_open())
        file.open(directory + "global.env");

    Changes changes;
    std::string line;
    while (std::getline(file, line)) {
        if (line.size() > 1 && line[0] == '-')
            changes[line.substr(1)] = std::nullopt;
        else if (const auto eq = line.find('='); eq != std::string::npos && eq > 0)
            changes[line.substr(0, eq)] = line.substr(eq + 1);
    }
    return changes;
}

// Options of the user for DXVK stay. They come last, so they count more than ours.
void keepDxvkOptions(Changes &changes)
{
    const auto it = changes.find("DXVK_CONFIG");
    const char *present = getenv("DXVK_CONFIG");
    if (it == changes.end() || !present)
        return;
    std::string all = it->second.value_or("");
    std::istringstream options(present);
    for (std::string option; std::getline(options, option, ';');) {
        // The session may have ours already
        if (option.empty() || option == "dxgi.maxFrameLatency=1" || option == "d3d9.maxFrameLatency=1")
            continue;
        all += (all.empty() ? "" : ";") + option;
    }
    if (all.empty())
        it->second = std::nullopt;
    else
        it->second = all;
}

std::string firstLine(const fs::path &path)
{
    std::ifstream file(path);
    std::string line;
    std::getline(file, line);
    return line;
}

std::optional<Size> parseSize(const std::string &text)
{
    Size size;
    if (sscanf(text.c_str(), "%dx%d", &size.width, &size.height) == 2 && size.width > 0 && size.height > 0)
        return size;
    return {};
}

// The native resolution: of the main display, or of the first one that is on
std::optional<Size> displaySize(const std::string &connector)
{
    if (const char *size = getenv("NVAPP_DISPLAY_SIZE"))
        return parseSize(size);
    std::error_code error;
    std::optional<Size> first;
    for (const auto &entry : fs::directory_iterator("/sys/class/drm", error)) {
        const std::string name = entry.path().filename(); // card1-DP-1
        const auto dash = name.find('-');
        if (dash == std::string::npos || firstLine(entry.path() / "enabled") != "enabled")
            continue;
        const std::optional<Size> size = parseSize(firstLine(entry.path() / "modes"));
        if (size && name.substr(dash + 1) == connector)
            return size;
        if (!first)
            first = size;
    }
    return first;
}

// The words before the command of the game, nothing if it runs without gamescope
std::vector<std::string> scaler(const Changes &changes, const Changes &own)
{
    const auto value = [&](const char *name) {
        const auto it = own.find(name);
        return it == own.end() ? std::string() : it->second.value_or("");
    };
    const double scale = atof(value("NVAPP_RENDER_SCALE").c_str());
    if (!(scale >= 0.25 && scale <= 4) || getenv("GAMESCOPE_WAYLAND_DISPLAY"))
        return {};
    const std::optional<Size> display = displaySize(value("NVAPP_DISPLAY"));
    if (!display) {
        fprintf(stderr, "nvapp-run: the size of the display is unknown, starting without scaling\n");
        return {};
    }
    const auto side = [&](int pixels) { return std::to_string(std::lround(pixels * scale / 2) * 2); };
    std::vector<std::string> words {"gamescope", "-f", "-W", std::to_string(display->width),
                                    "-H", std::to_string(display->height),
                                    "-w", side(display->width), "-h", side(display->height)};
    if (scale < 1)
        words.insert(words.end(), {"-F", "nis", "--sharpness", "10"});
    else
        words.insert(words.end(), {"-F", "linear"});
    if (const std::string fps = value("NVAPP_BACKGROUND_FPS"); !fps.empty())
        words.insert(words.end(), {"-o", fps});
    // The settings are for the game and not for gamescope, and neither is what
    // Steam loads into its games
    words.insert(words.end(), {"--", "env"});
    for (const auto &[name, text] : changes) {
        if (!text)
            words.insert(words.end(), {"-u", name});
    }
    for (const auto &[name, text] : changes) {
        if (text)
            words.push_back(name + "=" + *text);
    }
    if (const char *preload = getenv("LD_PRELOAD"))
        words.push_back(std::string("LD_PRELOAD=") + preload);
    return words;
}

} // namespace

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: nvapp-run <command> [arguments]\n");
        return 2;
    }
    Changes changes = readProfile(argc, argv), own;
    keepDxvkOptions(changes);
    for (auto it = changes.begin(); it != changes.end();) {
        const auto next = std::next(it);
        if (it->first.rfind("NVAPP_", 0) == 0)
            own.insert(changes.extract(it));
        it = next;
    }

    if (std::vector<std::string> words = scaler(changes, own); !words.empty()) {
        std::vector<char *> command;
        for (std::string &word : words)
            command.push_back(word.data());
        command.insert(command.end(), argv + 1, argv + argc + 1); // with the null at the end
        const char *preload = getenv("LD_PRELOAD");
        const std::string kept = preload ? preload : "";
        unsetenv("LD_PRELOAD");
        execvp(command[0], command.data());
        fprintf(stderr, "nvapp-run: gamescope: %s, starting without scaling\n", strerror(errno));
        if (preload)
            setenv("LD_PRELOAD", kept.c_str(), 1);
    }

    for (const auto &[name, text] : changes) {
        if (text)
            setenv(name.c_str(), text->c_str(), 1);
        else
            unsetenv(name.c_str());
    }
    execvp(argv[1], argv + 1);
    fprintf(stderr, "nvapp-run: %s: %s\n", argv[1], strerror(errno));
    return 127;
}
