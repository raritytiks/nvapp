// Runs as root and changes the few things that need it. Started by the app
// through pkexec, and at boot to apply the saved values.
//
//   nvapp-helper apply [--dry-run] <uuid> [name=value ...]
//   nvapp-helper save <uuid> [name=value ...]   the same, and at every start
//   nvapp-helper forget                          no longer at every start
//   nvapp-helper restore                         apply what was saved
//
// Names: power (W), core (MHz), memory (MHz), temperature (°C), fan (% or auto)
#include "../src/nvml.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

constexpr const char *kDirectory = "/etc/nvapp";
constexpr const char *kFile = "/etc/nvapp/tuning.conf";
constexpr const char *kService = "nvapp-tuning.service";

using Arguments = std::vector<std::string>;

int fail(const std::string &message)
{
    fprintf(stderr, "%s\n", message.c_str());
    return 1;
}

bool parseNumber(const std::string &text, int *out)
{
    char *end = nullptr;
    errno = 0;
    const long value = strtol(text.c_str(), &end, 10);
    if (text.empty() || *end || errno || value < -100000 || value > 100000)
        return false;
    *out = int(value);
    return true;
}

int applyValues(const Arguments &arguments, bool dryRun)
{
    if (arguments.empty())
        return fail("No graphics card given.");
    Nvml nvml;
    if (!nvml.ok())
        return fail(nvml.error());
    const int gpu = nvml.find(arguments[0]);
    if (gpu < 0)
        return fail("This graphics card is not installed.");

    // Everything is checked before the first change
    struct Change { std::string name; int value; };
    std::vector<Change> changes;
    for (size_t i = 1; i < arguments.size(); ++i) {
        const auto eq = arguments[i].find('=');
        const std::string name = arguments[i].substr(0, eq);
        const std::string text = eq == std::string::npos ? "" : arguments[i].substr(eq + 1);
        int value = -1;
        if (!(name == "fan" && text == "auto") && !parseNumber(text, &value))
            return fail("Not a number: " + arguments[i]);
        if (name != "power" && name != "core" && name != "memory" && name != "temperature"
            && name != "fan")
            return fail("Unknown setting: " + name);
        if (name == "fan" && text != "auto" && value < 0)
            return fail("Fan speed can't be negative.");
        changes.push_back({name, value});
    }

    int result = 0;
    for (const auto &[name, value] : changes) {
        if (dryRun) {
            printf("%s=%d\n", name.c_str(), value);
            continue;
        }
        const std::string error = name == "power"         ? nvml.setPowerLimit(gpu, value)
                                  : name == "core"        ? nvml.setCoreOffset(gpu, value)
                                  : name == "memory"      ? nvml.setMemoryOffset(gpu, value)
                                  : name == "temperature" ? nvml.setTemperatureTarget(gpu, value)
                                                          : nvml.setFanSpeed(gpu, value);
        if (!error.empty())
            result = fail(error);
    }
    return result;
}

int service(const char *verb)
{
    // The unit only exists if the app was installed for the whole system
    const std::string command = std::string("/usr/bin/systemctl ") + verb + " " + kService;
    return system(command.c_str());
}

int save(const Arguments &arguments)
{
    if (const int result = applyValues(arguments, false))
        return result;
    if (mkdir(kDirectory, 0755) != 0 && errno != EEXIST)
        return fail(std::string(kDirectory) + ": " + strerror(errno));

    // One line for each card, the lines of other cards stay
    std::vector<std::string> lines;
    std::string line;
    std::ifstream in(kFile);
    while (std::getline(in, line)) {
        if (!line.empty() && line.rfind(arguments[0], 0) != 0)
            lines.push_back(line);
    }
    in.close();
    line.clear();
    for (const auto &argument : arguments)
        line += (line.empty() ? "" : " ") + argument;
    lines.push_back(line);

    const std::string temporary = std::string(kFile) + ".new";
    std::ofstream out(temporary, std::ios::trunc);
    for (const auto &l : lines)
        out << l << '\n';
    out.close();
    if (!out || rename(temporary.c_str(), kFile) != 0)
        return fail(std::string("The values could not be saved in ") + kFile + ".");
    if (service("enable") != 0)
        return fail("Applied, but not at every start: nvapp-tuning.service is not installed.");
    return 0;
}

int restore()
{
    std::ifstream in(kFile);
    std::string line;
    int result = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        Arguments arguments;
        for (std::string word; words >> word;)
            arguments.push_back(word);
        if (!arguments.empty() && applyValues(arguments, false) != 0)
            result = 1;
    }
    return result;
}

} // namespace

int main(int argc, char **argv)
{
    Arguments arguments(argv + 1, argv + argc);
    if (arguments.empty())
        return fail("usage: nvapp-helper apply|save|forget|restore ...");
    const std::string command = arguments.front();
    arguments.erase(arguments.begin());

    const bool dryRun = !arguments.empty() && arguments.front() == "--dry-run";
    if (dryRun)
        arguments.erase(arguments.begin());
    if (dryRun && command == "apply")
        return applyValues(arguments, true);
    if (geteuid() != 0)
        return fail("This needs root.");

    // Nothing from the environment of the caller may matter
    clearenv();
    setenv("PATH", "/usr/bin:/bin", 1);

    if (command == "apply")
        return applyValues(arguments, false);
    if (command == "save")
        return save(arguments);
    if (command == "restore")
        return restore();
    if (command == "forget") {
        unlink(kFile);
        service("disable");
        return 0;
    }
    return fail("Unknown command: " + command);
}
