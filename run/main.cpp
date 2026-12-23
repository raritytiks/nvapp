// Starts a game with the variables of its profile:  nvapp-run <command...>
// Steam sets SteamAppId, other programs are recognized by the name of the file.
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: nvapp-run <command> [arguments]\n");
        return 2;
    }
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

    std::string line;
    while (std::getline(file, line)) {
        if (line.size() > 1 && line[0] == '-')
            unsetenv(line.c_str() + 1);
        else if (const auto eq = line.find('='); eq != std::string::npos && eq > 0)
            setenv(line.substr(0, eq).c_str(), line.c_str() + eq + 1, 1);
    }
    execvp(argv[1], argv + 1);
    fprintf(stderr, "nvapp-run: %s: %s\n", argv[1], strerror(errno));
    return 127;
}
