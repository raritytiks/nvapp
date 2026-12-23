// Digital vibrance of a display, through NVIDIA's display module. The desktop
// has no interface for it on Wayland. No Qt, nothing needs root.
#pragma once
#include <optional>
#include <string>

namespace vibrance {

constexpr int kMin = -1024, kMax = 1023; // 0 leaves the colors alone

// Whether the layout of the interface is known for this version of the driver
bool known(const std::string &driverVersion);

// The display is a connector of the kernel, such as DP-1. Without a value the
// driver, the display or the permission is missing.
std::optional<int> get(const std::string &connector);
bool set(const std::string &connector, int value);

} // namespace vibrance
