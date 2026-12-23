// Tells whether the player is using the window of a game. It asks the display
// server through the connection that the game or the layer has to it, so it needs
// no help from the desktop.
#pragma once
#include <cstdint>
#include <memory>

struct wl_display;

class Focus {
public:
    virtual ~Focus() = default;
    // Called with every frame. True if in doubt: a game must never slow down
    // because the layer could not find out.
    virtual bool focused() = 0;

    static std::unique_ptr<Focus> x11(uint32_t window);
    static std::unique_ptr<Focus> wayland(wl_display *display);
};
