# Build SplashComp on Windows

The Windows port is experimental. The analyzer, recompiler, headless runner and
runtime core build with MSVC 2022, Ninja and vcpkg. The graphical runner uses
SDL3 with Vulkan; install a Vulkan-capable graphics driver. A full game launch
requires your own decrypted Color Splash dump and has not been validated here.
For a point-and-click interface to convert a `.wua`, generate the native
runner, or launch it, see the [Windows graphical launcher](windows-launcher.md).

## Platform support

- The generated `*-native.exe` runner can create an SDL3 window, render through
  Vulkan, play audio through SDL3, accept keyboard/mouse input and use SDL
  gamepads. Mouse input maps to GamePad touch. The default keyboard mapping is
  listed in the [controls section](../../README.md#controls).
- F1 cycles the GamePad display layout when that display has focus. The
  macOS-only menu bar and its graphical control-remapping UI are not present;
  Windows bindings can be edited manually at
  `%APPDATA%\nWiiURecomp\splash-controls.ini`.
- Metal/MetalFX upscaling and DSU network-controller input are not implemented
  on Windows. The built-in Color Splash profile selects Vulkan and does not
  enable MetalFX settings.
- `nwiiu-run.exe` remains headless. Use the generated `*-native.exe` with
  `--window` for the SDL frontend.

## 1. Install tools and build the core

Install Visual Studio 2022 Build Tools with **Desktop development with C++**,
CMake 3.21 or newer, Ninja and vcpkg. Run the following from a VS 2022
Developer PowerShell. Point `VCPKG_ROOT` at your vcpkg checkout; the manifest
installs the project dependencies, including SDL3's Vulkan feature, during
CMake configuration. Make sure `cmake` resolves to a native Windows CMake
executable rather than an MSYS2 CMake.

```powershell
$env:VCPKG_ROOT = 'D:\vcpkg'
cmake --preset windows-msvc-ninja
cmake --build --preset windows-msvc-core --parallel 4
```

The preset builds the analyzer, both CLIs, runtime, frontend-header compile
check, profile and bindings tests, and an SDL Vulkan-window/audio smoke test.
Run the focused tests with:

```powershell
cmake --build build\windows-msvc --target hash_test memory_test --parallel 4
ctest --test-dir build\windows-msvc `
  -R '^(hash_test|memory_test|memory_test_gmem_arena|memory_test_gmem_1|env_profile_test|splash_input_bindings_test|windows_frontend_smoke_test)$' `
  --output-on-failure
```

To also exercise SDL input and real Vulkan GPU rendering:

```powershell
cmake --build build\windows-msvc `
  --target sdl_controller_test sdl_input_e2e_test sdl_present_geometry_test shader_optimizer_render_test `
  --parallel 4
$env:NWIIU_GPU_RENDER_TEST = '1'
$env:NWIIU_GPU_BACKEND = 'vulkan'
ctest --test-dir build\windows-msvc `
  -R '^(sdl_controller_test|sdl_input_e2e_test|sdl_present_geometry_test|shader_optimizer_render_test)$' `
  --output-on-failure
```

## 2. Generate and build the graphical runner

Keep the decrypted game directory outside the repository. The example assumes
the main executable is `code\main.rpx`; adjust it if your dump uses another
filename. Generated C++ is also kept outside the repository.

```powershell
$gameRoot = 'D:\Games\Paper Mario Color Splash'
$gameRpx = Join-Path $gameRoot 'code\main.rpx'
$generated = Join-Path $env:LOCALAPPDATA 'nWiiURecomp\generated\color-splash'
$toolchain = Join-Path $env:VCPKG_ROOT 'scripts\buildsystems\vcpkg.cmake'

.\build\windows-msvc\nWiiURecomp\nwiiu-recompile.exe `
  --config configs\color-splash.toml $gameRpx $generated

cmake -S . -B build\color-splash -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  "-DCMAKE_TOOLCHAIN_FILE=$toolchain" `
  -DVCPKG_TARGET_TRIPLET=x64-windows `
  -DNWIIU_BUILD_STUDIO=OFF `
  "-DNWIIU_GENERATED_PROGRAM=$generated" `
  -DNWIIU_GENERATED_PREFIX=paper-mario-color-splash

cmake --build build\color-splash `
  --target paper-mario-color-splash-native --parallel 4
```

## 3. Launch

Set the profile so the runner uses the Windows Vulkan configuration. Reuse a
save directory to continue progress.

```powershell
$env:NWIIU_PROFILE = 'color-splash'
$saveRoot = Join-Path $env:APPDATA 'nWiiURecomp\saves\color-splash'
.\build\color-splash\paper-mario-color-splash-native.exe `
  $gameRpx --window --save-root $saveRoot
```

Keep the game dump, saves, generated code and runtime caches out of Git. The
initial game build compiles thousands of generated C++ shards and can require
substantial disk space.
