# Windows editor platform (CPU fallback)

Native Win32 window with mouse, mouse wheel, keyboard modifiers, UTF-16 input, clipboard,
unsaved-close warning, editor localization, project load/save/export, trusted native plugin
hooks, real runtime scene viewport/picking/gizmos, isolated physics preview, manual and adaptive
preview quality, and optional manifest checker. The framebuffer is actual TriForge editor
ImGui draw data composited against the actual existing CPU scene renderer, presented by
`StretchDIBits` as a top-down BGRA DIB. No WGL/Vulkan driver is required. The Windows host
does **not** yet have a hardware renderer, native MSIX installer/signing, direct GL preview,
or an embedded AI agent. The existing project writes remain in the editor's configured data
directory; no automatic installer or production feed is enabled. External asset admission,
path handling for arbitrary Unicode project paths, IME candidate positioning, and high-DPI
font/layout behavior require additional platform testing.

## Integration

From the combined root CMake project, enable editor UI and runtime bridge, then add this
directory *after* editor:

```cmake
set(TRIFORGE_BUILD_IMGUI ON CACHE BOOL "" FORCE)
set(TRIFORGE_BUILD_RUNTIME_BRIDGE ON CACHE BOOL "" FORCE)
# Set TRIFORGE_IMGUI_DIR to pinned Dear ImGui 1.91.9b.
add_subdirectory(editor)
add_subdirectory(platform/windows)
```

The same integration works for the private tree with the respective source directory names.
On Windows use Visual Studio 2022 and C++20:

```powershell
cmake -S . -B build -A x64 -DTRIFORGE_IMGUI_DIR="$pwd/third_party/imgui" -DTRIFORGE_BUILD_IMGUI=ON -DTRIFORGE_BUILD_RUNTIME_BRIDGE=ON
cmake --build build --config Release --target triforge_editor_windows triforge_cpu_ui_presenter_tests triforge_workspace_presenter_tests
ctest --test-dir build -C Release -R presenter_tests --output-on-failure
.\build\platform\windows\Release\triforge_editor_windows.exe --smoke --screenshot native-windows.ppm
```

Pass `-DTRIFORGE_TEST_WIN32_DESKTOP=ON` only if a runner actually has an interactive desktop.
The smoke launches a real window, presents 12 frames, drives editor Add Cube and Undo widgets
and requires CPU scene pixel changes followed by exact restored pixels. Exit is nonzero
on window/compositor/presentation/scene check failure. This verifies DIB presentation API
success, not monitor readback. The standalone compositor test can run on Linux without a
display and verifies pixel orientation, clipped pixels, shared-edge alpha, and invalid input.
A separate hardware Vulkan/OpenGL backend will be necessary for demanding high-end scenes.

Release caution: this platform source is pending a genuine Windows SDK/runner build and desktop
smoke. The portable CPU compositor and actual integrated editor/runtime workspace tests both passed
with g++ on Linux. The integrated test drives the actual Add Cube and Undo widgets while
compositing editor UI and runtime-rendered scene pixels; it verifies changed and exactly
restored scene pixels. A Windows SDK was not available. Do not label
it a verified Windows application until CI and the native test pass. No Microsoft font is
redistributed; the host uses installed Segoe UI or an explicit user-provided font for Slovak.

## Local AI control
Open the optional Local AI / MCP panel to enable the [live local workspace bridge](../../agent/live/README.md). Default disabled; the editor user chooses permission mode. Build artifacts include the live MCP proxy separately from the isolated CLI.

## Redesigned workspace
Home / Projects is the startup page, with real saved project scanning, new project creation, save/load, recent project reopening and thumbnail. Scene, Assets, Plugins, AI/MCP and Settings are actual controls. The optional WGL offscreen preview tries OpenGL on a real hidden Win32 drawable and reads rendered pixels into the existing native UI compositor; when driver capabilities are unavailable, it shows the CPU fallback reason. The actual driver name is displayed, never a fabricated GPU identity. The Win32 fallback remains available and Ultra CPU SSAA remains explicit.
