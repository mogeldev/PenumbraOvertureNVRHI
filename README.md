<p align="center">
  <img src="packaging/linux/penumbra-overture.png" alt="NakedPenumbra" width="144" />
</p>

<h1 align="center">NakedPenumbra</h1>

<p align="center">
  <strong>A modern, 64-bit, cross-platform engine resurrection of <em>Penumbra: Overture</em> (HPL1)</strong><br />
  Powered by SDL3 &bull; OpenGL &amp; Vulkan &bull; OpenAL Soft &bull; AngelScript &bull; NewtonPenumbra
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

---

In 2007, *Penumbra: Overture* shipped as a 32-bit title locked to SDL 1.2, NVIDIA's discontinued Cg shader toolkit, FLTK dialog boxes, and a closed-source 32-bit `Newton.dll` (Newton Game Dynamics 1.53). Keeping that stack alive on modern 64-bit hardware was practically impossible.

**NakedPenumbra** strips away every obsolete binary dependency and modernizes the entire HPL1 stack from the ground up — running natively on **Windows** and **Linux (AppImage)**.

This is a fork of [atsb/NakedPenumbra](https://github.com/atsb/NakedPenumbra) that adds a **Vulkan renderer** and a base for **ray tracing**. It no longer supports macOS and Android, use the original project for them.

| Part | State |
|---|---|
| **OpenGL 2.1** | Default |
| **Vulkan 1.3** ([NVRHI](https://github.com/NVIDIA-RTX/NVRHI)) | New and optional. Covers menus, materials, lights, shadows, fog, water and post effects |
| **Ray tracing** | Optional. Soft shadows, indirect light and a modern look with exposure on solid objects, and smooth edges |

Both run in the real game on Windows with a GeForce RTX 2080 Ti. At the start of the levels tested so far, Vulkan looks the same as OpenGL. With ray tracing and without its effects, only highlights on large surfaces look different, see [docs/RayTracing.md](docs/RayTracing.md#test). Videos and a longer playthrough are still untested, and so is Linux on a real GPU.

---

## Architecture

```mermaid
flowchart TB
    Game["Penumbra: Overture Gameplay Layer<br/>(Entities, AI, Physics Interactions, Menus, Scripts)"]
    HPL["HPL1 Engine Core<br/>(Scene Graph, Materials, Stencil Shadows, Post-Effects, Resources)"]

    subgraph Backends["Modern Cross-Platform Backends"]
        direction LR
        SDL["SDL3 / SDL3_image / SDL3_ttf<br/>Windowing, Input, Gamepad, Surfaces"]
        GL["OpenGL 2.1<br/>GLSL 1.20"]
        VK["NVRHI / Vulkan 1.3<br/>(new, optional)"]
        AL["OALWrapper + OpenAL Soft<br/>3D Spatial Audio (WASAPI / PulseAudio / ALSA)"]
        NP["NewtonPenumbra (64-bit C++14)<br/>GJK/EPA, BVH, Sequential-Impulse Solver, CCD"]
        AS["AngelScript 2.39 + Ogg/Vorbis/Theora<br/>Level Scripting &amp; Media"]
    end

    Game --> HPL
    HPL --> SDL
    HPL --> GL
    HPL --> VK
    HPL --> AL
    HPL --> NP
    HPL --> AS
```

### Key Engineering Changes

- **First SDL3 Port of HPL1:** Migrated window management, OpenGL context creation, keyboard/mouse/gamepad input, `SDL3_image`, `SDL3_ttf`, threading, clipboard, and URL launching to SDL3. Legacy FLTK and OS-specific glue are gone.
- **Zero NVIDIA Cg — Pure GLSL:** `cGLSLProgram` compiles and links standard GLSL 1.20 shaders (`core/programs/`).
- **64-bit Newton 1.53 Reimplementation (`NewtonPenumbra`):** [`third_party/NewtonPenumbra/newton_penumbra.cpp`](third_party/NewtonPenumbra/newton_penumbra.cpp) implements the Newton 1.53 C API surface used by HPL1 directly in portable C++14 — GJK/EPA convex collision, BVH-accelerated static level meshes, sequential-impulse contact/joint solving, split positional stabilization, island sleeping, and swept CCD.
- **Full SDL3 Gamepad Support:** Play start-to-finish on Xbox, PlayStation, Switch Pro, or Steam Deck controllers with hot-plug support, analog movement/camera/physics dragging, virtual menu cursor, and a dedicated **Configure Gamepad** rebinding menu alongside mouse and keyboard.
- **Device-Native Resolutions:** The graphics menu dynamically queries the active display's native aspect ratio and supported modes rather than exposing a hardcoded 4:3 desktop table.
- **Zero Vendored SDK Binaries:** Every third-party library (`SDL3`, `SDL3_image`, `SDL3_ttf`, `openal-soft`, `angelscript`, `libogg`, `libvorbis`, `libtheora`, `zlib`) is resolved cleanly through `vcpkg` via [`vcpkg.json`](vcpkg.json).

---

## Platform Matrix

| Platform | Architecture | Graphics Backend | Packaging | CI Artifact |
|---|---|---|---|---|
| **Windows** | `x64` | OpenGL 2.1, Vulkan 1.3 | Portable folder + DLLs | `PenumbraOverture-windows-x64.zip` |
| **Linux** | `x86_64` | OpenGL 2.1, Vulkan 1.3 | Portable `.AppImage` | `PenumbraOverture-linux-x86_64.AppImage` |

---

## Vulkan Backend

A second render backend based on [NVRHI](https://github.com/NVIDIA-RTX/NVRHI) is built next to the OpenGL one. It is new and OpenGL stays the default. It needs a GPU with Vulkan 1.3, otherwise the game falls back to OpenGL.

- **Turn it on:** set `RenderBackend="Vulkan"` in the `Graphics` section of `settings.cfg`, or start the game with the environment variable `PENUMBRA_RENDER_BACKEND=Vulkan`. The log shows which backend is used.
- **Build it:** `nvrhi` is a young `vcpkg` port. If the configure step can not find it, update your `vcpkg` checkout (`git pull`, then run the bootstrap script) or configure with `-DPENUMBRA_WITH_VULKAN=OFF`.
- **Find errors:** `PENUMBRA_VULKAN_VALIDATION=1` turns on the Vulkan validation layer, if it is installed. Its messages are written to the log.
- **Shaders:** both backends use the stages in `core/programs/`. The build translates them to SPIR-V and puts them in the executable, so changes to them need a new build.
- **Compare the backends:** configure with `-DPENUMBRA_BUILD_RENDER_TEST=ON`. `PenumbraRenderTest` draws the same scenes with both backends, no game data is needed:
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

---

## Ray Tracing

Needs the Vulkan backend and a GPU with `VK_KHR_ray_query`, for example a GeForce RTX. Without one, the game uses the normal lighting.

- **Turn it on:** set `RayTracing="true"` next to `RenderBackend="Vulkan"` in `settings.cfg`, or set the environment variable `PENUMBRA_RAYTRACING=1`. The log says `Ray tracing: on` or why it is not possible.
- **Effects:** soft shadows and indirect light are on by default. `SoftShadows="false"` and `IndirectLight="false"` in the same section turn them off.
- **Modern light:** a look of its own with brighter lamps, darker corners and an exposure that follows the brightness. It is on by default, `ModernLight="false"` brings back the light of the original game.
- **Smooth edges:** `AntiAliasing="false"` turns them off. `TextureAnisotropy="16"` makes textures sharper that are seen from the side, with every backend.
- **Light sources:** [docs/RayTracing.md](docs/RayTracing.md) defines what a light in the game is, with the formula and all rules. `PENUMBRA_LIGHT_TRACE=1` writes all lights of a level to the log, with every backend.

---

## Building From Source

The root [`CMakeLists.txt`](CMakeLists.txt) automatically discovers an existing `vcpkg` installation (`VCPKG_ROOT`, `C:\vcpkg`, or `$HOME/vcpkg`) or clones and bootstraps a local copy into `build/vcpkg`.

### Prerequisites

- **CMake 3.25+** and **Git**
- **Windows:** Visual Studio 2022/2026 with *Desktop development with C++*
- **Linux (Ubuntu/Debian):**
  ```bash
  sudo apt-get install -y \
    build-essential ninja-build pkg-config zip unzip tar curl gettext \
    autoconf automake autoconf-archive libtool bison flex gperf m4 nasm \
    python3-jinja2 libltdl-dev \
    libgl1-mesa-dev libglu1-mesa-dev libegl-dev \
    libx11-dev libxext-dev libxrandr-dev libxcursor-dev \
    libxi-dev libxinerama-dev libxss-dev libxfixes-dev \
    libxrender-dev libxtst-dev \
    libwayland-dev libxkbcommon-dev \
    libudev-dev libasound2-dev libpulse-dev
  ```

### Build Commands

**Windows (x64):**
```bat
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
```

**Linux (x64 + optional AppImage):**
```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
bash cmake/BuildLinuxAppImage.sh
```

---

## Running With Game Data

This repository contains **source code and translated GLSL shaders only** — none of the commercial *Penumbra: Overture* textures, models, levels, or audio files are included. You need a legitimate copy of the game (Steam, GOG, or retail).

- **Build-time staging:** pass `-DPENUMBRA_GAME_DATA_DIR="/path/to/Penumbra Overture/redist"` to CMake.
- **Windows:** place `resources.cfg`, `materials.cfg`, `config/`, and asset folders next to `PenumbraOverture.exe` (keeping the built `core/` directory intact).
- **Linux (AppImage):** drop `PenumbraOverture-linux-x86_64.AppImage` next to `resources.cfg` (or set `PENUMBRA_GAME_DATA_DIR`).

---

## Gamepad Defaults

Controller bindings work alongside keyboard and mouse without overwriting them, and every binding can be customized under **Options &rarr; Controls &rarr; Configure Gamepad**:

| Action | Default Gamepad Input |
|---|---|
| Move | Left Stick |
| Look / Drag Doors, Drawers &amp; Valves | Right Stick |
| Interact / Grab / Swing | `RT` (`R2`) |
| Examine / Throw / Secondary | `LT` (`L2`) |
| Jump / Menu Confirm | `A` (`Cross`) |
| Crouch / Menu Back | `B` (`Circle`) |
| Flashlight / Inventory Examine | `X` (`Square`) |
| Glowstick | `Y` (`Triangle`) |
| Sprint (click-latch while moving) | `L3` |
| Interact Mode | `R3` |
| Lean Left / Lean Right | `LB` / `RB` (`L1` / `R1`) |
| Inventory | `Back` / `View` |
| Notebook / Personal Notes *(Grab distance when holding an object)* | `D-Pad Up` / `D-Pad Down` |
| Holster / Look Mode | `D-Pad Left` / `D-Pad Right` |
| Pause / Menu | `Start` / `Menu` |

---

## CMake Options &amp; Diagnostics

| Option / Env Var | Default | Description |
|---|---|---|
| `PENUMBRA_GAME_DATA_DIR` | repo root | Path to an existing *Penumbra: Overture* data directory to stage at build time |
| `PENUMBRA_COPY_GAME_DATA` | `ON` | Stage commercial game data from `PENUMBRA_GAME_DATA_DIR` when present |
| `PENUMBRA_COPY_CORE_ASSETS` | `ON` | Copy translated GLSL `core/` shaders beside the binary |
| `PENUMBRA_USE_SOURCE_NEWTON_PENUMBRA` | `ON` | Build and link the native 64-bit `NewtonPenumbra` static library |
| `PENUMBRA_WITH_VULKAN` | `ON` | Build the Vulkan render backend (needs `nvrhi`, `vulkan-headers` and `glslang`, all from `vcpkg`) |
| `PENUMBRA_BUILD_RENDER_TEST` | `OFF` | Build `PenumbraRenderTest`, which compares the pictures of both backends |
| `PENUMBRA_AUTO_VCPKG` | `ON` | Automatically clone and bootstrap `vcpkg` if no installation is found |
| `NEWTONPENUMBRA_TRACE=1` | unset | Write per-stage physics timings to `NewtonPenumbra.trace.log` |
| `PENUMBRA_RENDER_BACKEND` | unset | `OpenGL` or `Vulkan`, overrides the setting |
| `PENUMBRA_RAYTRACING` | unset | `1` or `0`, overrides the `RayTracing` setting |
| `PENUMBRA_LIGHT_TRACE=1` | unset | Write all light sources of a level to the log |
| `ShowFPS="true"` in `settings.cfg`, section `Debug` | `false` | Show the frame rate in the game. `LimitFPS="false"` in the section `Graphics` turns off the limit |
| `PENUMBRA_VULKAN_VALIDATION=1` | unset | Use the Vulkan validation layer and log its messages |
| `PENUMBRA_STARTUP_TRACE=1` | unset | Write loading-stage timestamps to `PenumbraStartup.trace.log` |

---

## Releases

Pushing a version tag (e.g. `git tag v1.0.0 && git push origin v1.0.0`) automatically triggers [`.github/workflows/release.yml`](.github/workflows/release.yml), builds both platforms, generates `SHA256SUMS.txt`, and publishes every artifact to the corresponding GitHub Release.

---

## Credits &amp; License

Original open-source releases by **Frictional Games** (GPLv3):
- [HPL1Engine](https://github.com/FrictionalGames/HPL1Engine)
- [OALWrapper](https://github.com/FrictionalGames/OALWrapper)
- [PenumbraOverture](https://github.com/FrictionalGames/PenumbraOverture)

NakedPenumbra preserves the **GPLv3** license of the upstream HPL1 and *Penumbra: Overture* codebases. Commercial game assets remain the property of Frictional Games.
