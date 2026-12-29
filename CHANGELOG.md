# Changes

## Unreleased

- Finds the games of Heroic, Faugus Launcher, the Epic Games Launcher in Wine, and Xodus Nexus
- Settings of an Unreal Engine game also reach the program that draws it, if another one starts it

## 0.1.0

The first release. nvapp has only been tested on a GeForce RTX 3090 with driver 620.85.02 and KDE Plasma on Wayland, see [what has been tested](README.md#what-has-been-tested).

- Low latency mode (On, Ultra, Ultra + Boost), frame limit and V-Sync for Vulkan and DirectX games, for all games or for each one
- Anisotropic filtering, mip LOD bias, transparency antialiasing, image sharpening
- DLSS overrides, and DSR and Image Scaling through gamescope
- Displays and digital vibrance on KDE Plasma
- Live charts, power limit, temperature target, clock offsets and fan speed
- System memory for CUDA programs when the graphics card is full
- Packages for Arch Linux, Debian 13, Ubuntu 26.04, and Fedora 44 and newer

Applying power, clock and fan values, the DLSS overrides, and commercial games are not tested yet. It is not known how anti-cheat software reacts to the Vulkan layer, so don't use nvapp in games that have it.
