# Windows graphical launcher

The standalone Win32 launcher has no vcpkg dependencies. With Visual Studio
2022 and CMake installed, build only the launcher with:

```powershell
cmake -S tools/windows-launcher -B build/windows-launcher-msvc `
  -G "Visual Studio 17 2022" -A x64
cmake --build build/windows-launcher-msvc --config Release `
  --target splashcomp-launcher --parallel 4
```

Run `build\windows-launcher-msvc\Release\splashcomp-launcher.exe` from Explorer.
The launcher expects the repository's Windows core build at
`build\windows-msvc`, including its CMake cache, and
`configs\color-splash.toml`. It reuses the CMake, Ninja, MSVC, and vcpkg paths
recorded by that core build. Output defaults to
`%LOCALAPPDATA%\nWiiURecomp\color-splash`, outside the source repository.

- Select a `.wua` or `.rpx` with **Elegir archivo**, or a game folder with
  **Elegir carpeta de juego**. The launcher searches folders for
  `code\main.rpx`, `code\cking.rpx`, then `main.rpx`.
- **Convertir .wua y crear .exe** extracts the main RPX from a WUA using the
  repository's `nwiiu_wua` tool, runs `nwiiu-recompile.exe`, configures the
  generated project with CMake/Ninja, and builds
  `paper-mario-color-splash-native.exe`. The work/cache, generated C++, build,
  and final executable are kept under the selected output folder:
  `work\wua-cache`, `generated`, `build`, and the output root respectively.
- WUA extraction is built into the repository; no external extractor is
  required when the core has zstd/WUA support. If that support is unavailable,
  the log reports that `nwiiu_wua` could not be built and includes the
  CMake/Ninja diagnostic.
- The **Runner nativo (opcional)** field may remain blank or point to a
  nonexistent file. A missing runner is created in the selected output folder.
  **Lanzar juego** uses an existing runner when available, otherwise generates
  and compiles one first. The runner field can also select another existing
  `*-native.exe`.
- **Verificar lanzador** checks the controls and opens the file and folder
  selectors without game files. Cancel both dialogs to finish; it also checks
  the empty optional-runner case and missing-runner initial path.
- Child stdout/stderr is streamed into the launcher log. Closing the launcher
  is disabled while a child process is running.

Runner compilation can take a long time because it compiles generated code.
The headless `nwiiu-run.exe` does not provide the generated SDL window.
