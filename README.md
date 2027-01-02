<p align="center">
  <img src="packaging/linux/penumbra-overture.png" alt="Penumbra: Overture NVRHI" width="144" />
</p>

<h1 align="center">Penumbra: Overture NVRHI</h1>

<p align="center">
  <strong>64-bit port of <em>Penumbra: Overture</em> (HPL1) with a Vulkan renderer and ray tracing</strong>
</p>

<p align="center">
  <a href="../../actions/workflows/build.yml">
    <img src="../../actions/workflows/build.yml/badge.svg" alt="Build Status" />
  </a>
  <a href="../../actions/workflows/release.yml">
    <img src="../../actions/workflows/release.yml/badge.svg" alt="Release Status" />
  </a>
  <a href="COPYING.txt">
    <img src="https://img.shields.io/badge/License-GPLv3-blue.svg" alt="License: GPLv3" />
  </a>
  <img src="https://img.shields.io/badge/Platforms-Windows%20%7C%20Linux-2ea44f" alt="Platforms" />
</p>

The engine and game code of *Penumbra: Overture* for 64-bit Windows and Linux. You need your own copy of the game to play.

This is a fork of [NakedPenumbra](https://github.com/atsb/NakedPenumbra) by atsb, which serves as its base. The fork adds:

- **Vulkan 1.3 renderer**, built on [NVRHI](https://github.com/NVIDIA-RTX/NVRHI), the rendering interface from NVIDIA
- **Ray tracing** with soft shadows, indirect light, reflections and smooth edges, and a modern light with exposure, light beams, lit smoke and steam, better water, HDR bloom and shadows of fences
- **DLSS** Super Resolution with the models of DLSS 4 and 4.5, and optional Ray Reconstruction
- **AMD FSR** for all other cards: FSR 4 on a Radeon that can run it, FSR 3.1 on the rest
- **NVIDIA Reflex** for a shorter time between the mouse and the picture
- **Launcher** with a setup for the first start, all settings, key bindings and gamepad buttons. It also shows roughly how much frame rate the ray tracing effects cost
- **Display modes:** window, borderless window and exclusive full screen
- **Fixes**, for example for black surfaces and for objects that stayed on the ground under water

macOS and Android are not supported.

## State

| Renderer | State |
|---|---|
| OpenGL 2.1 | Default |
| Vulkan 1.3 | New, optional. Covers menus, materials, lights, shadows, fog, water and post effects |
| Ray tracing | Optional, needs the Vulkan renderer |

- **Tested:** all three run in the real game on Windows with a GeForce RTX 2080 Ti. At the start of the levels tested so far, Vulkan looks the same as OpenGL. With ray tracing and without its effects, only highlights on large surfaces look different, see [docs/RayTracing.md](docs/RayTracing.md#test).
- **Untested:** FSR 4 and ray tracing on a Radeon, FSR 3.1 on a real card, Reflex on a real card, DLSS with other cards than a GeForce RTX 2080 Ti, the launcher on Linux, videos, a longer playthrough, and Linux on a real GPU.

## Running the game

This repository has no textures, models, levels or sounds of the game. You need a legitimate copy (Steam, GOG or retail).

- **Windows:** unpack the whole zip of the release and start `PenumbraLauncher.exe`. The first time it shows a setup:
  1. **Original game:** the folder of your copy. The one from Steam is found automatically.
  2. **Install to:** a new folder for this version, about 1 GB. Your original game is only read, never changed. Both use the same saved games and settings.
  3. **Graphics:** `Original`, `Modern` or `Ray tracing` low, medium or high. You can change everything later in the launcher.
  4. **Upscaling** and **Ray Reconstruction:** only with ray tracing. A GeForce RTX uses [DLSS](#dlss), other cards use [FSR](#fsr). Ray Reconstruction needs a GeForce RTX.
  5. **Desktop shortcut:** opens the launcher of the new folder.

  When it is done, the setup closes. Use the shortcut or `PenumbraLauncher.exe` in the new folder from then on. You can delete the zip and the unpacked files.

  For a new version, run the setup of its zip again and choose the same folder.
- **Windows, by hand:** put the release or your build in a folder of its own. Copy `resources.cfg`, `materials.cfg` and the folders `billboards`, `config`, `core`, `fonts`, `graphics`, `lights`, `maps`, `models`, `music`, `particles`, `sounds` and `textures` of the game next to `PenumbraOverture.exe`. The game needs both `core` folders in one. If Windows asks about files with the same name, keep the ones that are already there.
- **Linux:** put the AppImage next to `resources.cfg`, or set `PENUMBRA_GAME_DATA_DIR` to the folder of the game data. The AppImage of a release needs glibc 2.39, for example Ubuntu 24.04 or newer.

## Settings

`PenumbraLauncher.exe` shows all settings and starts the game. On Linux, start the AppImage with `--launcher`. Close the game before you change settings, because it writes its own when it ends.

For level testing, open **Debug** and choose a `.dae` file from the game's `maps` folder. **Play** changes to **Spawn**. Click it to skip the menus once and enter the level at its first start point. Choose **Normal startup** to switch back to **Play**. Debug sessions use `debug/save/` next to `settings.cfg` and start without earlier inventory or story progress, so some puzzles may be impossible to finish.

The launcher and the game use the same `settings.cfg`, which you can also edit by hand:

- **Windows:** `Penumbra Overture/Episode1/` in your documents folder
- **Linux:** `~/.frictionalgames/Penumbra/Overture/`

The log `hpl.log` is in the same folder.

The most important entries:

| Setting | Section | Default | Description |
|---|---|---|---|
| `WindowMode` | `Screen` | `Exclusive` | `Windowed`, `Borderless` or `Exclusive`. `Borderless` always has the resolution of the desktop. Alt+Enter switches between a window and full screen. Without this entry `FullScreen` counts |
| `RenderBackend` | `Graphics` | `OpenGL` | `OpenGL` or `Vulkan` |
| `HdrOutput` | `Graphics` | `false` | HDR for screens that have it turned on, needs `RenderBackend="Vulkan"` |
| `HdrSystemBrightness` | `Graphics` | `true` | Takes the brightness for HDR from Windows. `false` uses the next two entries, Linux always does |
| `HdrPeak` | `Graphics` | `1000` | Brightness of the brightest light with HDR, in nits |
| `HdrPaperWhite` | `Graphics` | `200` | Brightness of menus and everything else with HDR, in nits |
| `RayTracing` | `Graphics` | `false` | Ray tracing, needs `RenderBackend="Vulkan"` |
| `SoftShadows` | `Graphics` | `true` | Soft shadows, only with ray tracing |
| `IndirectLight` | `Graphics` | `true` | Indirect light, only with ray tracing |
| `ModernLight` | `Graphics` | `true` | Brighter lamps, darker corners and exposure, only with ray tracing. `false` brings back the light of the original game |
| `FenceShadows` | `Graphics` | `true` | Shadows of fences, gratings and chains, only with Modern light. `false` gives a higher frame rate near them |
| `AmbientLight` | `Graphics` | `Off` | `Off`, `Dim` or `Original`. How much of the flat ambient light of the original game is left, only with Modern light |
| `LightBeams` | `Graphics` | `true` | Dust in the air makes the light of lamps visible, only with Modern light |
| `LitParticles` | `Graphics` | `true` | Smoke, steam, dust and snow get the light of the lamps around them, only with Modern light |
| `BetterWater` | `Graphics` | `true` | Water bends the view, gets murky with its depth and is dark without light, only with Modern light |
| `HdrBloom` | `Graphics` | `true` | Only bright things like lamps glow, in place of the original bloom. Needs Modern light, `Bloom` and `PostEffects` |
| `Reflections` | `Graphics` | `true` | Reflections on metal, wet rock, glass and water, only with ray tracing |
| `ReflectionEffects` | `Graphics` | `true` | Particles and transparent objects in reflections. `false` gives a higher frame rate |
| `AntiAliasing` | `Graphics` | `true` | Smooth edges, only with ray tracing |
| `Upscaler` | `Graphics` | `Auto` | `DLSS`, `FSR` or `Auto` for DLSS if it is possible and FSR otherwise |
| `DLSS` | `Graphics` | `Performance` | `Off`, `DLAA`, `Quality`, `Balanced`, `Performance` or `UltraPerformance`, for [DLSS](#dlss) and [FSR](#fsr) |
| `DLSSModel` | `Graphics` | `Auto` | `4`, `4.5` or `Auto` for the choice of NVIDIA |
| `RayReconstruction` | `Graphics` | `false` | Experimental DLSS Ray Reconstruction for HDR lighting and reflections. Needs DLSS, Modern light and an available RR model |
| `PostEffects` | `Graphics` | `true` | Bloom, motion blur, depth of field and the image trail |
| `Bloom` | `Graphics` | `true` | Bloom, needs `PostEffects` |
| `MotionBlur` | `Graphics` | `false` | Motion blur, needs `PostEffects`. Turns off DLSS, FSR and `AntiAliasing` |
| `Refractions` | `Graphics` | `false` | Refractions, off in the original game. DLSS and FSR then only work as `DLAA` |
| `TextureAnisotropy` | `Graphics` | `1` | `16` makes textures sharper that are seen from the side, with every renderer |
| `LimitFPS` | `Graphics` | `true` | Limits the frame rate to 60. With `false` the view follows the mouse in every frame |
| `Reflex` | `Graphics` | `On` | `Off`, `On` or `Boost`, needs `RenderBackend="Vulkan"`, see [Reflex](#reflex) |
| `ShowFPS` | `Debug` | `false` | Show the frame rate in the game |
| `ShowFrameTime` | `Debug` | `false` | Show the average and the longest frame of the last second |
| `ShowCPUGPUTime` | `Debug` | `false` | Show how long the CPU and the GPU work for a frame, the GPU only with Vulkan. With Reflex also the latency |
| `ShowDrawCalls` | `Debug` | `false` | Show the draw calls and triangles of a frame |
| `ShowVideoMemory` | `Debug` | `false` | Show the used video memory, only with Vulkan |
| `ShowRenderer` | `Debug` | `false` | Show the renderer, the graphics card, the resolution and if DLSS or FSR is used |
| `ShowPosition` | `Debug` | `false` | Show the level and the position in it |

`F3` switches in the game between the chosen lines and all of them.

`F12` saves a screenshot. `F9` saves 16 frames in a row as `burst000_00.bmp` to `burst000_15.bmp`, to see flicker and shimmer. Both go to the folder of the game, and both keys can be changed in `settings.cfg` (`Screenshot` and `BurstScreenshot` under `Keys`). A burst at 2560 x 1440 takes about 240 MB.

### Vulkan

Needs a GPU with Vulkan 1.3, otherwise the game uses OpenGL. The log shows which renderer is used.

### Reflex

Needs the Vulkan renderer and an NVIDIA card whose driver has `VK_NV_low_latency2`. No extra files are needed. The log says `Reflex: on` or why it is not possible.

Without it, the CPU prepares frames in advance, and they wait for the GPU while the mouse moves on. Reflex starts a frame later, so that it gets the newest input. This only helps when the GPU is the slowest part, for example with ray tracing. `Boost` also keeps the clock of the GPU high, which uses more power.

With `ShowCPUGPUTime` or `F3`, the game shows the latency: the time from the start of a frame, just before it reads the mouse, until the GPU is done with it. The mouse and the screen add their own time.

- With `LimitFPS="false"` the view follows the mouse in every frame. The game logic still runs 60 times per second, so walking and everything that moves does not get smoother above that.
- This is Reflex Low Latency. Frame Warp of Reflex 2 is not included, because NVIDIA has not published an SDK for it yet.

### Ray tracing

Needs a GPU with hardware ray tracing (`VK_KHR_ray_query`, `VK_KHR_acceleration_structure` and `VK_KHR_ray_tracing_pipeline`), for example a GeForce RTX. Otherwise the game uses the normal lighting. The log says `Ray tracing: on` or why it is not possible.

[docs/RayTracing.md](docs/RayTracing.md) explains the light sources, the effects and the [known limits](docs/RayTracing.md#known-limits).

### DLSS

Needs Windows, a GeForce RTX with a current driver, ray tracing, and the file `nvngx_dlss.dll` next to `PenumbraOverture.exe`. The Windows zip of a release has it, together with `nvngx_dlssd.dll` for Ray Reconstruction. Both files belong to NVIDIA and have a license of their own, `NVIDIA-DLSS-LICENSE.txt`, they are not under the GPL. For your own build, use `-DPENUMBRA_BUNDLE_DLSS=ON` or take them from the [DLSS SDK](https://github.com/NVIDIA/DLSS) under `lib/Windows_x86_64/rel`. DLSS 4.5 needs version 310.5 or newer. Without the file the game uses `AntiAliasing`.

- `Performance` draws a quarter of the pixels and `Quality` a bit less than half of them. `DLAA` draws all of them and only smooths edges.
- With `Auto`, DLSS chooses its model: 4.5 for `Performance` and `UltraPerformance`, 4 for the others. The setup always chooses 4 for a GeForce RTX 20 or 30.
- **Ray Reconstruction** is optional. Turn it on on the launcher's **Upscaling** page. `F3` shows `DLSS RR` when active. It uses its own model. If the driver doesn't supply it, put `nvngx_dlssd.dll` from the same SDK folder next to `nvngx_dlss.dll`. If unavailable, the game tries regular DLSS.
- The model of 4.5 needs a lot of time on a GeForce RTX 20 or 30. On a GeForce RTX 2080 Ti in 2560 x 1440 it changes the frame rate by about -50% with `DLAA`, 0% with `Quality`, +20% with `Balanced`, +50% with `Performance` and +135% with `UltraPerformance`, compared to `AntiAliasing` without DLSS. With `Quality`, model 4 is faster there.
- While motion blur or depth of field is active, there is neither DLSS nor `AntiAliasing`. With `Refractions="true"` there is only `DLAA`.

### FSR

FSR of AMD does the same as DLSS and works with every card that has ray tracing. It needs Windows, ray tracing, and the files `amd_fidelityfx_loader_vk.dll` and `amd_fidelityfx_upscaler_vk.dll` next to `PenumbraOverture.exe`. The Windows zip of a release has them. They belong to AMD and have a license of their own, `AMD-FSR-LICENSE.txt`, they are not under the GPL. For your own build, use `-DPENUMBRA_BUNDLE_FSR=ON` or take them from the [FSR SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) 2.4 or newer under `Kits/FidelityFX/signedbin`.

- With `Upscaler="Auto"` the game uses FSR when DLSS is not possible. `Upscaler="FSR"` also uses it on a GeForce RTX.
- The files of AMD choose the version. **FSR 4** uses a neural network and needs a Radeon RX 6000, 7000, 9000 or some Ryzen chips, and the driver AMD Software 26.10.1 or newer. All other cards, also the ones of NVIDIA, get **FSR 3.1**, which works without one.
- `F3` and the log show the version, for example `FSR 4.1.2`. The setting `DLSS` chooses the number of pixels for FSR too. `DLAA` is the same as the native anti-aliasing of FSR.
- Ray Reconstruction only works with DLSS. The counterpart of AMD, FSR Ray Regeneration, does not support Vulkan yet.

## Building

You need Git, CMake 3.25+ and a compiler:

- **Windows:** Visual Studio 2022/2026 with *Desktop development with C++*
- **Linux (Ubuntu/Debian):**
  ```bash
  sudo apt-get install -y \
    build-essential ninja-build pkg-config zip unzip tar curl gettext file patchelf \
    autoconf automake autoconf-archive libtool bison flex gperf m4 nasm \
    python3-jinja2 libltdl-dev \
    libgl1-mesa-dev libglu1-mesa-dev libegl-dev \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev \
    libxi-dev libxinerama-dev libxss-dev libxfixes-dev \
    libxrender-dev libxtst-dev \
    libwayland-dev libxkbcommon-dev \
    libudev-dev libasound2-dev libpulse-dev
  ```

**Windows (x64):**
```bat
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
```

**Linux (x64), the last line builds the optional AppImage:**
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
bash cmake/BuildLinuxAppImage.sh
```

The game is in `build/bin/Release`, the AppImage in `build/dist`.

The license texts of the libraries are in `THIRD-PARTY-LICENSES.txt` next to the game. All libraries come from `vcpkg`, see [`vcpkg.json`](vcpkg.json), except Dear ImGui for the launcher, which CMake downloads. CMake looks for it in `PENUMBRA_VCPKG_ROOT` (CMake option), `VCPKG_ROOT`, `VCPKG_INSTALLATION_ROOT`, and `C:\vcpkg` or `$HOME/vcpkg`. If there is none, it downloads one into `build/vcpkg`.

`nvrhi` is a young `vcpkg` port. If CMake can not find it, update your `vcpkg` checkout (`git pull`, then run the bootstrap script) or build with `-DPENUMBRA_WITH_VULKAN=OFF`.

### CMake options

| Option | Default | Description |
|---|---|---|
| `PENUMBRA_WITH_VULKAN` | `ON` | Build the Vulkan renderer and ray tracing |
| `PENUMBRA_BUILD_LAUNCHER` | `ON` | Build `PenumbraLauncher` |
| `PENUMBRA_BUILD_RENDER_TEST` | `OFF` | Build `PenumbraRenderTest`, see [Comparing the renderers](#comparing-the-renderers) |
| `PENUMBRA_GAME_DATA_DIR` | repo root | Folder with the game data (`resources.cfg`), copied next to the executable. The environment variable with the same name changes the default |
| `PENUMBRA_COPY_GAME_DATA` | `ON` | Copy the game data if it is there |
| `PENUMBRA_COPY_CORE_ASSETS` | `ON` | Copy `core/` next to the executable |
| `PENUMBRA_USE_SOURCE_NEWTON_PENUMBRA` | `ON` | Build the physics library `NewtonPenumbra` from source |
| `PENUMBRA_BUNDLE_DLSS` | `OFF` | Download the DLSS files of NVIDIA and put them next to the game, only for Windows |
| `PENUMBRA_BUNDLE_FSR` | `OFF` | Download the FSR files of AMD and put them next to the game, only for Windows |
| `PENUMBRA_AUTO_VCPKG` | `ON` | Download `vcpkg` if it is not found |

### Shaders

Both renderers use the GLSL shaders in `core/programs/`. For Vulkan, the build translates them to SPIR-V and puts them in the executable, so changes to them need a new build.

### Releases

Pushing a version tag like `v0.1.0` starts [`release.yml`](.github/workflows/release.yml). It builds both platforms and publishes a GitHub Release with these files:

- `PenumbraOverture-windows-x64.zip`, with the DLSS files of NVIDIA and the FSR files of AMD
- `PenumbraOverture-linux-x86_64.AppImage`
- `SHA256SUMS.txt`

A tag with a hyphen like `v0.1.0-beta.2` becomes a pre-release. Started by hand, the workflow builds and packs everything but publishes nothing.

## Diagnostics

| Environment variable | Description |
|---|---|
| `PENUMBRA_RENDER_BACKEND` | `OpenGL` or `Vulkan`, overrides `RenderBackend` |
| `PENUMBRA_RAYTRACING` | `1` or `0`, overrides `RayTracing` |
| `PENUMBRA_VULKAN_VALIDATION=1` | Use the Vulkan validation layer, if it is installed, and log its messages |
| `PENUMBRA_LIGHT_TRACE=1` | Log all light sources of a level, with every renderer |
| `PENUMBRA_LEVEL_RENDER_TRACE=1` | Log what is drawn in a level. Also turns on `PENUMBRA_STARTUP_TRACE` |
| `PENUMBRA_STARTUP_TRACE=1` | Write the times of the loading stages to `PenumbraStartup.trace.log` |
| `PENUMBRA_CABIN_PHYSICS_TRACE=1` | Log the physics of some objects in the boat cabin |
| `NEWTONPENUMBRA_TRACE=1` | Write physics timings to `NewtonPenumbra.trace.log` |
| `NEWTONPENUMBRA_TRACE_PAIRS=1` | Write details about colliding pairs to the same file |
| `PENUMBRA_CORE_DIR` | Another place for the `core/` folder. The AppImage uses it for its own copy |

### Comparing the renderers

`PenumbraRenderTest` draws the same scenes with both renderers and compares the pictures. It needs no game data.

```bash
mkdir gl vk
PenumbraRenderTest opengl core gl
PenumbraRenderTest vulkan core vk
PenumbraRenderTest world opengl core gl
PenumbraRenderTest world vulkan core vk
PenumbraRenderTest lights opengl core gl
PenumbraRenderTest lights vulkan core vk
PenumbraRenderTest compare gl vk
```

`PENUMBRA_TEST_SAMPLES` sets the multisampling for `world` and `lights`. For ray tracing, see [docs/RayTracing.md](docs/RayTracing.md#test).

## Gamepad

Gamepads work next to keyboard and mouse. You can change the buttons under **Options &rarr; Controls &rarr; Configure Gamepad**.

| Action | Default |
|---|---|
| Move | Left stick |
| Look, drag doors, drawers and valves | Right stick |
| Interact, grab, swing | `RT` (`R2`) |
| Examine, throw, secondary | `LT` (`L2`) |
| Jump, menu confirm | `A` (`Cross`) |
| Crouch, menu back | `B` (`Circle`) |
| Flashlight, inventory examine | `X` (`Square`) |
| Glowstick | `Y` (`Triangle`) |
| Sprint (click while moving) | `L3` |
| Interact mode | `R3` |
| Lean left / right | `LB` / `RB` (`L1` / `R1`) |
| Inventory | `Back` / `View` |
| Notebook / personal notes, or grab distance while holding an object | `D-Pad Up` / `D-Pad Down` |
| Holster / look mode | `D-Pad Left` / `D-Pad Right` |
| Pause, menu | `Start` / `Menu` |

## What comes from the base project

The original game was a 32-bit program with SDL 1.2, NVIDIA Cg, FLTK and a closed `Newton.dll`. The base project replaced these parts, and this fork builds on that work:

- **SDL3** for window, input, gamepad, images, fonts, threads and clipboard, without FLTK
- **GLSL 1.20** instead of Cg
- **[NewtonPenumbra](third_party/NewtonPenumbra/newton_penumbra.cpp)**, a 64-bit C++14 version of the Newton 1.53 functions that HPL1 uses. It has GJK/EPA collision, a BVH for level meshes, a sequential impulse solver, sleeping islands and swept CCD
- **Gamepad support** with hot-plug, a menu cursor and its own menu for the buttons
- **Screen resolutions** from the display instead of a fixed list
- **OpenAL Soft** for sound, **AngelScript** for level scripts, **Ogg, Vorbis and Theora** for media, all from `vcpkg`

## Credits and license

- **Frictional Games** for the original game and its source code: [HPL1Engine](https://github.com/FrictionalGames/HPL1Engine), [OALWrapper](https://github.com/FrictionalGames/OALWrapper) and [PenumbraOverture](https://github.com/FrictionalGames/PenumbraOverture)
- **atsb** for the project that this fork is based on
- **NVIDIA** for DLSS and **AMD** for FSR. This project is not sponsored or endorsed by them

The code is under the [GPLv3](COPYING.txt), like the original releases. The game assets remain the property of Frictional Games.
