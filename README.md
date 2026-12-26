![nvapp, a native Linux settings app for NVIDIA graphics cards](docs/banner.png)

# nvapp

[![Check](https://github.com/raritytiks/nvapp/actions/workflows/check.yml/badge.svg?branch=main)](https://github.com/raritytiks/nvapp/actions/workflows/check.yml)

**[Download](https://github.com/raritytiks/nvapp/releases/latest)** for Arch Linux, Debian, Ubuntu and Fedora ·
[Installation](#installation) · [Changes](CHANGELOG.md)

A native Linux desktop app for NVIDIA graphics cards. It brings together what the control panel on Windows
offers and what is scattered over environment variables, config files and command line tools on Linux: low
latency mode, frame rate limit, V-Sync, DLSS overrides, displays, power and clocks. For all games, or for each
game on its own.

![Example game profile in Graphics with Ultra low latency, a 144 FPS limit and the Show Legacy Settings button](docs/graphics.png)

> [!IMPORTANT]
> **nvapp has only been tested on a GeForce RTX 3090**, on one computer. Other cards should work, but nobody has
> tried. See [what has been tested](#what-has-been-tested) before you rely on it.

nvapp is an independent project. It is not made, supported or approved by NVIDIA.

## What it can do

| | |
|---|---|
| **Low latency mode** | On, Ultra and Ultra + Boost. Ultra uses NVIDIA Reflex, also in games that have no Reflex support |
| **Frame rate** | 10–1000 FPS or Off, a lower limit in the background, V-Sync (on, off, fast, adaptive), G-SYNC per game |
| **Image quality** | Anisotropic filtering, mip LOD bias, trilinear filtering, transparency antialiasing, image sharpening |
| **Scaling** | DSR (render larger) and NVIDIA Image Scaling (render smaller), with [gamescope](https://github.com/ValveSoftware/gamescope) |
| **CUDA** | Uses system memory when the graphics card is full, instead of an error |
| **DLSS** | Choose the model, use newer DLSS files (with Proton-CachyOS or GE-Proton), show the DLSS indicator, Smooth Motion (RTX 40 and newer) |
| **Games** | Finds your Steam library, other programs can be added. Shows frame rate and render latency of running games |
| **Displays** | Resolution, refresh rate, variable refresh rate, HDR, digital vibrance and brightness on KDE Plasma. A bad mode goes back by itself after 15 seconds |
| **Performance** | Live charts, power limit, temperature target, clock offsets, fan speed. Can be applied at every start |
| **Driver** | Installed and available version, what is new |

![Performance showing two minutes of GPU activity and controls for power, temperature, clocks and fan speed](docs/performance.png)

## Does low latency mode work?

Measured on an RTX 3090 with V-Sync at 60 Hz, in a virtual KWin session. The time runs from the start of a frame, when
a game reads your input, until that frame is on the display. All modes kept the full 60 FPS.

| | Off | On | Ultra |
|---|---|---|---|
| vkQuake 1.37 (Vulkan) | 50 ms | 33 ms | 17 ms |
| DirectX 9, 11 and 12, small test programs with DXVK 3.2.1 and VKD3D-Proton | 50 ms | 33 ms | 33 ms |

That is one or two frames less, so in milliseconds you gain less on a faster display. DirectX games need `nvapp-run`
for it, see [Using it](#using-it).

Without V-Sync there is less to gain. With the graphics card as the limit, the DirectX 11 program went from 44 to
35 ms, and vkQuake stayed at 23 ms in every mode, because it limits its own queue. The frame rate stayed the same.

## Installation

You need a 64-bit PC and NVIDIA's own driver with its Vulkan part (not Nouveau).

Packages are on the [releases page](https://github.com/raritytiks/nvapp/releases):

| System | Install |
|---|---|
| Arch Linux and relatives | `sudo pacman -U nvapp-*.pkg.tar.zst` |
| Debian 13, Ubuntu 26.04 and newer | `sudo apt install ./nvapp_*.deb` |
| Fedora 44 and newer | `sudo dnf install ./nvapp-*.rpm` |

They are built by GitHub from this source. `gh attestation verify <file> --repo raritytiks/nvapp` checks that.

To remove nvapp again, turn off "Game settings" in the app first.

### Building it yourself

You need Qt 6.8 or newer (Quick, SVG), polkit, CMake, Ninja, a C++20 compiler and the Vulkan headers. For 32-bit games
the compiler must be able to build 32-bit programs, otherwise that part is left out.

**Arch Linux and relatives**

```sh
cd packaging
makepkg -si
```

**Other distributions**

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build
sudo cmake --install build
```

To remove it again, run `sudo xargs rm < build/install_manifest.txt`.

To try it without installing, run `build/nvapp`. Applying the tuning at every start needs the installation.

## Using it

1. Open nvapp and turn on **Game settings**. Nothing is added to your account before that.
2. Choose settings under **Graphics**, for all games or for one.
3. Start the game. The frame limit and switching between the low latency modes Off and On also reach a running game.

Frame limit, V-Sync and anisotropic filtering need nothing else, also in Steam and Proton, and neither does low latency
mode in Vulkan games. Some other settings, and low latency mode in DirectX games, only reach a game through its
environment. nvapp tells you when that is the case and gives you this launch option for Steam:

```
nvapp-run %command%
```

Low latency mode, DLSS and shader cache settings for all games also work without it after your next login.

### Games from other launchers

Besides Steam, nvapp finds the installed games of these launchers when it starts:

| Launcher | Where `nvapp-run` goes |
|---|---|
| [Heroic](https://github.com/Heroic-Games-Launcher/HeroicGamesLauncher) (Epic, GOG, Amazon, ZOOM, itch.io and added games) | wrapper command, in the settings of the game |
| [Faugus Launcher](https://github.com/Faugus/faugus-launcher) | launch arguments of the game |
| Epic Games Launcher in Wine or Proton | before the launcher itself, its games then get the values for all games |
| [Xodus Nexus](https://github.com/domsvoboda/xodus-nexus) (Xbox games with [Xodus](https://github.com/xodus-gaming/xodus)) | launch options of the game |

Steam games are recognized by their app id, these games by the name of their program. Games whose programs have the same
name share their settings. If an Unreal Engine game is started by one program and drawn by another, the settings
reach both.

The Epic Games Launcher is found in `~/.wine`, in the prefixes of Faugus, Heroic, Bottles and Steam, and in folders
directly in `~/Games`. Launchers installed as a Flatpak are not searched, they don't load the layer from your home folder.
Add anything that is missing with **Add a program**, for example Steam games installed by Heroic, or Linux games that are
started by a script.

If a game misbehaves, start it with `DISABLE_NVAPP=1 %command%` to rule nvapp out.

### Graphics profiles

Choose **Global Settings** or a game under **Graphics**. Bold values belong to the game. Choose **Global**
in a dropdown or the frame limit editor to inherit future global changes. Click a setting name for details.
**Show Legacy Settings** opens the filtering and antialiasing controls.

Steam launch options can still limit FPS or override V-Sync. The game header shows recognized options.
Some options of the Windows driver are missing because the Linux driver has nothing behind them: OpenGL GDI
compatibility, the present method, MFAA, VRSS, RTX HDR and RTX Dynamic Vibrance.

* **Power Management Mode** requests a per-game performance boost through
  [VK_NV_low_latency2](https://docs.vulkan.org/refpages/latest/refpages/source/VkLatencySleepModeInfoNV.html)
  where available. Hardware clocks and the system PowerMizer policy remain under driver control.
* **Background Application Max Frame Rate** (legacy settings) limits Vulkan and DirectX games while you use another
  window. The layer asks the X11 or Wayland connection of the game, so it works on any desktop. If it can't find out,
  it does not limit.
* **Antialiasing - Transparency** (legacy settings) smooths surfaces from which the shader cuts out holes, such as
  leaves and fences. The game's own MSAA has to be on.
* **DSR** and **Image Scaling** start the game inside gamescope. They count from the native resolution of your main
  display. Set `NVAPP_DISPLAY_SIZE=2560x1440` in front of `nvapp-run` if that is not the one you play on.
* **CUDA Memory Fallback** gives CUDA programs pinned system memory when the graphics card is full. That is many times
  slower, but the program keeps running. It takes at most half of the system memory and leaves 2 GB free. Memory that
  a program manages itself page by page (`cuMemCreate`, `cuMemAllocManaged`) is left alone. Start the program with
  `nvapp-run`, for example `nvapp-run python train.py`.
* **OpenGL and driver** lets you change how the driver yields CPU time while it waits. Under **Global Settings**,
  you can also turn off the shader disk cache or choose a size from 1 to 100 GB. Sign out and back in to apply
  the cache setting to your desktop session.
* **FXAA** can block or allow driver FXAA in native OpenGL. Allow only works when FXAA is already enabled.
  **Fixed Refresh** asks NVIDIA OpenGL to disable VRR. Steam games need the launch wrapper for these
  [OpenGL environment variables](https://download.nvidia.com/XFree86/Linux-x86_64/570.86.16/README/openglenvvariables.html).
  Wayland display policy is set under **Display**.

### Texture filtering

Open **Graphics → Show Legacy Settings → Anisotropic Filtering**. Choose **Off** to disable anisotropy
on standard Vulkan samplers, **Application-controlled** to keep the game's request, or **2x, 4x, 8x or 16x**
to request a fixed level where supported. In native OpenGL, Off disables NVIDIA's automatic filtering.

![Anisotropic Filtering menu with Off selected for an example game](docs/filtering.png)

* **Anisotropic Sample Optimization** limits application-controlled filtering to 2x, 4x or 8x.
  **Performance** limits it to 4x and **High performance** to 2x. The lower limit wins. For example,
  an 8x request with a 4x limit becomes 4x, while a 2x request stays at 2x. A fixed level overrides both limits.
* **High quality** blends adjacent mip levels. **Trilinear Optimization** takes priority and selects the nearest level.
* **Mip LOD Bias** ranges from −2 to +2 in half steps. Negative values sharpen textures and can cause shimmer.
  **Negative LOD Bias → Clamp** prevents a negative bias, including one set by the game.

These [Vulkan sampler settings](https://docs.vulkan.org/refpages/latest/refpages/source/VkSamplerCreateInfo.html)
target standard, linearly filtered mipmapped textures. Special-purpose samplers such as shadow comparisons are
left alone. Restart the game to recreate its samplers after changing filtering.

## How it works

**Vulkan layer.** `libVkLayer_nvapp.so` is loaded into Vulkan games. DirectX games are covered too, because DXVK and
VKD3D-Proton translate them to Vulkan. The layer limits frames, overrides V-Sync and filtering, and handles latency:

- *On* lets a game start its next frame only when the previous one is on the display (`VK_KHR_present_wait`), or without
  V-Sync when the graphics card has finished it.
- *Ultra* also hands the pacing to the driver (`VK_NV_low_latency2`, the interface behind Reflex) and sets the markers
  it needs. If a game brings its own Reflex support, the layer only makes sure that it is on.
- DXVK and VKD3D-Proton hold back up to three frames before they reach Vulkan, where no layer can see them. For DirectX
  games `nvapp-run` therefore sets `DXVK_CONFIG` and `VKD3D_SWAPCHAIN_LATENCY_FRAMES` as well. Your own options in
  `DXVK_CONFIG` stay.
- *Transparency antialiasing* lets shaders that throw away pixels run for several samples of each pixel.

**Digital vibrance.** Set through the display module of the driver, the way its own tools do it. The interface changes
between driver releases, nvapp knows it for 575 to 621 and leaves the setting out with any other.

**CUDA fallback.** `libnvapp-cuda.so` is loaded by the dynamic linker (`LD_AUDIT`) into programs started by `nvapp-run`.
It only replaces the functions of the CUDA driver that allocate and free memory.

**Driver profiles.** Native OpenGL games get their settings from an application profile that the driver reads.

**Helper.** Power limit, clocks and fans need root. A small separate program does only that. It checks every value
against the limits the driver reports, and polkit asks for your password.

### Files it adds

| File | Purpose |
|---|---|
| `~/.local/share/vulkan/implicit_layer.d/nvapp.*.json` | loads the layer |
| `~/.local/share/nvapp/` | the layer, the CUDA fallback and `nvapp-run` |
| `~/.nv/nvidia-application-profiles-rc.d/60-nvapp` | settings for OpenGL games |
| `~/.config/environment.d/60-nvapp.conf` | low latency, DLSS and shader cache settings for all games |
| `~/.config/nvapp/` | your choices |
| `~/.config/autostart/nvapp-vibrance.desktop` | only with digital vibrance, sets it again at login |
| `/etc/nvapp/tuning.conf` | only with "Apply at every start" |

Turning off "Game settings" removes the layer, the profile and the environment file. Your choices stay. Digital vibrance
belongs to the display and stays until you set it to 0.

## What has been tested

On one computer with a GeForce RTX 3090, driver 620.85.02 with the open kernel modules, and KDE Plasma 6.8 on Wayland:

- Low latency modes, frame limit and V-Sync override, with the test program, `vkcube`, vkQuake, and small DirectX 9, 11
  and 12 programs. The frame limit was exact in all of them. The Khronos validation layer reported no errors with the
  test program.
- The same in a 32-bit DirectX 9 program with the Wine of Proton Experimental.
- Anisotropic filtering and mip LOD bias in vkQuake. In OpenGL: V-Sync and anisotropic filtering.
- Image sharpening in vkQuake. OpenGL programs ignored it on Wayland, and the graphics API indicator too.
- The background limit, with the test program on X11 and on Wayland and with every low latency mode.
- Transparency antialiasing, with a test program that draws a fence with holes. Not in a game.
- DSR and Image Scaling with gamescope 3.17.1 and the test program.
- The CUDA fallback, with a test program and with PyTorch 2.11 and its two allocators, on a card that pretended to have
  only 512 MB. Results were the same as without it. Not with a card that is really full.
- Reading and setting digital vibrance with driver 620.85.02.
- Reading all values of the graphics card, the Steam library and the displays.
- The settings logic and all generated files, by unit tests.
- Finding the games of Heroic and Faugus Launcher, with the files of real installations. Of the Epic Games Launcher and
  Xodus Nexus, only with files made for the test.
- Installing the packages and starting the app on Debian 13, Ubuntu 26.04, Fedora 44 and 45 and Arch Linux, in containers
  without an NVIDIA card. With one, only the Arch package was started.
- On Debian 13, for every change: building the package and the unit tests.
- On Arch Linux without an NVIDIA card, for every change: building, the unit tests, every page, and the frame limit with
  Mesa's software renderer.

Not tested yet:

- **Applying power limit, clocks, temperature target and fan speed.** Only the checks of the helper have been run.
- Changing display settings from the app, except digital vibrance.
- Choosing between several graphics cards.
- Playing a game from another launcher than Steam with settings from nvapp.
- Commercial games. vkQuake is the only real game so far, and it ran on a virtual display.
- The DLSS overrides in a game.
- Any other graphics card, computers with several cards, laptops, X11, and desktops other than Plasma.
- Games with anti-cheat software. The layer is loaded into the game, and it is unknown how such software reacts.

Raising clocks or fixing the fan speed is at your own risk.

## Development

```sh
cmake -B build -G Ninja
cmake --build build
ctest --test-dir build
```

| Folder | Content |
|---|---|
| `src/`, `qml/` | the app |
| `layer/` | the Vulkan layer, without dependencies besides the Vulkan headers |
| `helper/` | the program that runs as root |
| `run/` | `nvapp-run` |
| `cuda/` | the CUDA fallback |
| `tests/` | unit tests, `layertest` (measures the layer), `cutouttest` (transparency antialiasing), `cudatest` (CUDA fallback), `uishots` (takes a picture of every page) |

Every pull request is built and tested automatically, see [CONTRIBUTING.md](CONTRIBUTING.md). Reports from other cards are
welcome, also when everything works. Please report security problems [privately](SECURITY.md).

## License and trademarks

[MIT](LICENSE). The repository contains no code, libraries, artwork or documentation from NVIDIA. nvapp talks to the
driver on your computer through its public interfaces and shows the cover pictures and release notes it finds there.

NVIDIA, GeForce, RTX, G-SYNC, DLSS and Reflex are trademarks of NVIDIA Corporation, Vulkan of the Khronos Group and
Steam of Valve Corporation. They are only used here to say what nvapp works with.
