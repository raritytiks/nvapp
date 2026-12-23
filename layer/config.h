// Settings of one process, read from ~/.config/nvapp/layer.conf
#pragma once
#include <optional>
#include <string>
#include <vector>

enum class LowLatency { Off, On, Ultra, Boost };
enum class VSync { App, On, Off, Fast, Adaptive };

struct Settings {
    LowLatency lowLatency = LowLatency::Off;
    VSync vsync = VSync::App;
    int fpsLimit = 0;
    int backgroundFps = 0;  // while another window is used
    int transparencyAA = 0; // runs of a shader per pixel, 0: application-controlled
    int anisotropy = 0; // 0: application-controlled, 1: off, 2–16: forced level
    int anisotropyCap = 0;
    int sampleCap = 0;
    std::optional<float> lodBias;
    bool clampNegativeLod = false;
    bool highQuality = false;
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
