# TriForge Engine

**An Exp_studio project** · C++20 · Windows and Android targets

TriForge is a modular game engine and editor designed around responsive authoring, scalable rendering, and extensive tooling. This repository contains the engine source in active development, not a finished production release.

## What's implemented
- Scene authoring with hierarchy, stable entity IDs, undo/redo, transform tools, project files and runtime export.
- Physically based materials, software rasterizer, Linux OpenGL renderer, shadows, HDR emissive surfaces, bloom, FXAA and adaptive quality budgets. Opt-in Ultra uses actual gamma-aware 2× spatial supersampling and budgeted depth-derived ambient contact occlusion with platform-specific memory limits; this is CPU rendering, not Unreal parity.
- Physics, particles, terrain, offline audio mixing, animation, scripting and scene loading in the runtime.
- Native plugin SDK with versioned services and a replaceable editor preview renderer.
- English and Slovak UI, optional Czech catalog, additional locale support.
- Data-preserving update-checker foundation; automatic installation is intentionally not enabled until signed packages are available.

## Build

Use CMake 3.20+, a C++20 compiler and Python 3.9+. Dear ImGui is included as a verified offline source bundle. No API key is needed to build or run the engine.

```sh
cmake -S . -B build -DTRIFORGE_ENABLE_HTTPS_UPDATES=OFF
cmake --build build --config Release --parallel 2
ctest --test-dir build -C Release --output-on-failure
```

Linux X11 editor (install the X11/OpenGL development packages first):

```sh
cmake -S . -B build -DTRIFORGE_BUILD_NATIVE_HOST=ON -DTRIFORGE_ENABLE_HTTPS_UPDATES=OFF
cmake --build build --target triforge_editor_native --parallel 2
./build/editor/triforge_editor_native
```

### Windows and Android

- Windows: redesigned rounded desktop workspace with a real Projects home, Scene/Assets/Plugins/AI/Settings controls and native Win32 editor. The optional WGL FBO viewport tries the actual available OpenGL driver, with an explicit CPU fallback. The executable is `build/platform/windows/Release/triforge_editor_windows.exe` with Visual Studio generators. See [Windows host](platform/windows/README.md).
- Android: rounded mobile-first Home/Editor/Plugins/Settings navigation, persistent project library, declarative project plugins, coalesced gestures and an EGL/OpenGL ES 3 renderer with explicit CPU fallback. Built with `gradle --no-daemon -p platform/android :app:assembleDebug`; see [Android setup and device checks](platform/android/README.md).
- [GitHub Actions](../../actions) runs Linux/Windows build and test jobs and builds a debug Android APK. Check the actual run result before using artifacts. CI builds are not production installers; Android CI debug signing does not guarantee upgrade compatibility across runners.

Hardware GPU, graphics parity, actual smartphone performance, native-window behavior and signed installation upgrades require device testing. No signed production installers or automatic updater feed yet.

### AI tools

- [Local MCP and agent tool registry](agent/tools/README.md): 154 implemented editor-scoped tools and Ask, Auto, Full Power policies. The isolated MCP CLI remains available; [Windows live editor MCP](agent/live/README.md) adds an opt-in current-user-only local bridge and trusted in-editor permission panel. Native pipe and standalone window smoke passed on GitHub’s Windows runner; interactive live panel on a user PC is a separate check.
- [Bring-your-own-key provider core](agent/providers/README.md): authenticated catalog requests for supported provider APIs, verified model-specific reasoning choices, session-only secrets and bounded HTTPS transport. No API keys committed. The [bounded editor agent loop](agent/loop/README.md) connects provider text envelopes to the real tool registry with owner-selected permissions and disclosure gates. The [Android BYOK panel](platform/android/AGENT-PANEL.md) provides actual catalog discovery and one-turn model inference from user-supplied keys. The [mobile scoped editor agent](platform/android/MOBILE-AGENT-TOOLS.md) integrates the loop into the app with up to 27 explicitly admitted operations and Ask, Auto, and scoped Full Power modes. Real device/API-account validation and vendor-native function schemas remain upcoming.

## Documentation

- [Plugin SDK](docs/PLUGIN-SDK.md)
- [Scene format](docs/SCENE-FORMAT.md)
- [Project files](docs/PROJECT-FILES.md)
- [Adaptive preview](docs/ADAPTIVE-PREVIEW.md)
- [HDR materials](docs/HDR-STUDIO.md)
- [Physics authoring](docs/PHYSICS-AUTHORING.md)
- [Localization](docs/LOCALIZATION.md)
- [Updates](docs/UPDATES.md)

## Development direction

Native GPU rendering on Windows and mobile, improved Ultra rendering performance and lighting, 300+ genuinely implemented editor/runtime tools, additional live GUI MCP capabilities, deeper built-in mobile agents, and signed update delivery are active development goals, not features claimed complete.

## License

MIT, see [LICENSE](LICENSE). Dear ImGui uses its own [MIT license](third_party/imgui-1.91.9b/LICENSE.txt); embedded third-party notices are retained in the source files. TriForge is developed under Exp_studio with AI-assisted contributions.

## UI and render revision

The mobile editor opens to Home without rendering a framebuffer. Drag/pinch work coalesces to a single outstanding native render; the selected quality is restored for the final frame. Android uses actual EGL/GLES shader rendering when the current driver supports it. A Linux Mesa software GLES test on Neon Studio (16 entities, 640×480) passed 22 mobile integration checks with median warm render/readback about 9.5 ms; it is not a physical phone GPU benchmark. Android debug software fallback uses optimized native code. Windows includes an opt-in WGL viewport path (default attempted in the regular editor; honest fallback when unavailable), pending native driver testing. Both apps keep their existing application data and project files; mobile legacy working scenes are copied into the named-project library, not deleted.
