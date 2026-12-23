// Settings of one process, read from ~/.config/nvapp/layer.conf
#pragma once
#include <string>
#include <vector>

enum class LowLatency { Off, On, Ultra, Boost };
enum class VSync { App, On, Off, Fast, Adaptive };

struct Settings {
    LowLatency lowLatency = LowLatency::Off;
    VSync vsync = VSync::App;
    int fpsLimit = 0;
    int anisotropy = 0; // 0: the game decides
    int anisotropyCap = 0;
    bool sampleOptimization = false;
    bool clampNegativeLod = false;
    bool trilinearOptimization = false;
    bool preferPerformance = false;
    bool active = false; // false: this process is left alone

    bool wantsBoost() const { return active && (preferPerformance || lowLatency == LowLatency::Boost); }
};

struct ProcessId {
    std::string steamAppId;           // empty outside of Steam
    std::vector<std::string> names;   // lower case names of the executable
};

ProcessId currentProcess();
std::string configPath();
Settings parseSettings(const std::string &text, const ProcessId &process);
