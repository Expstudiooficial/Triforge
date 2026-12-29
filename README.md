# TriForge Engine

**An Exp_studio project** · C++20 · Windows and Android targets

TriForge is a modular game engine and editor designed around responsive authoring, scalable rendering, and extensive tooling. This repository contains the engine source in active development, not a finished production release.

## What's implemented
- Scene authoring with hierarchy, stable entity IDs, undo/redo, transform tools, project files and runtime export.
- Physically based materials, software rasterizer, Linux OpenGL renderer, shadows, HDR emissive surfaces, bloom, FXAA and adaptive quality budgets.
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

The GitHub Actions workflow builds and tests native desktop core/editor libraries and cross-compiles Android native libraries. Windows and Android application frontends are in development; no signed production installers or automatic updater feed yet. An Android library artifact is not an APK. Hardware GPU, graphics parity, actual smartphone performance and installation upgrades require device testing.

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

Native GPU rendering on Windows and mobile, high-end Ultra visual settings, an advanced shared editor tool API, local MCP integration on Windows, optional bring-your-own-key mobile AI integration, and signed update delivery are active development goals, not features claimed complete.

## License

MIT, see [LICENSE](LICENSE). Dear ImGui uses its own [MIT license](third_party/imgui-1.91.9b/LICENSE.txt); embedded third-party notices are retained in the source files. TriForge is developed under Exp_studio with AI-assisted contributions.
