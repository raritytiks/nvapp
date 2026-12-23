// Shared between the Vulkan layer (writer) and the app (reader): one file per
// running game, mapped by both. Fixed layout, also used by 32-bit games.
#pragma once
#include <cstdint>

constexpr uint32_t kSessionMagic = 0x3141564e; // "NVA1"
constexpr uint32_t kSessionFrames = 256;

enum SessionMode : uint32_t {
    kModeOff = 0,       // frames are only counted
    kModeQueue = 1,     // at most one frame is queued
    kModeReflex = 2,    // the driver paces the game (VK_NV_low_latency2)
    kModeGame = 3,      // the game drives Reflex itself
};

struct SessionData {
    uint32_t magic;
    uint32_t pid;
    uint32_t steamAppId;
    uint32_t mode;           // SessionMode
    uint32_t fpsLimit;
    uint32_t latencyUs;      // start of a frame until the GPU finished it, 0 if unknown
    uint32_t width, height;
    uint64_t frames;         // written last, frames % kSessionFrames is the next slot
    uint64_t lastPresentNs;  // CLOCK_MONOTONIC
    uint32_t frameTimeUs[kSessionFrames];
    char process[64];
};
static_assert(sizeof(SessionData) == 48 + 4 * kSessionFrames + 64);
