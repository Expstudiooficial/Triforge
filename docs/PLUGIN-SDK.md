# TriForge Native Plugin SDK — v1

The goal is deep engine extensibility, not only themes. A plugin is a native
module with a stable C ABI, explicit trust, namespaced commands and versioned
services. The current SDK already supports real undoable editor operations,
cross-plugin service APIs, and **replacement of the editor's visible preview
framebuffer**. It is the foundation for future swappable runtime renderer,
physics, import, scripting, and other engine subsystems. Those runtime
replacement points are not yet shipped.

**Trust:** Native plugins are ordinary executable code running with the same
OS permissions as TriForge. A plugin may do much more than the API exposes.
Only load trusted source/binaries from trusted developers. This is not a
sandbox, signature verifier or plugin marketplace; no auto-loading or downloads.
Inspecting the manifest does not load the library; the separate Load trusted
plugin action is required, and a changed manifest/library metadata is rejected.

## 1. Build the examples

From the editor directory, on a machine with CMake and C++20:

```sh
cmake -S . -B build -DTRIFORGE_BUILD_EXAMPLE_PLUGINS=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

With the native editor build flags in README.md, open **Plugins**. Enter
the local path to `build/plugins/example/plugin.tfplugin` (multi-config
generators may place it in a Release subfolder). Click Inspect plugin, review
the module identity/path and trust warning, then Load trusted plugin. Its
command creates a real cube as one normal undoable authoring edit. Select
`triforge.example/preview-renderer` in the preview renderer section to see the
plugin's real diagnostic output, then Built-in renderer to return to the
engine. The diagnostic example is a checker pattern, **not** a new 3D GPU
renderer. The consumer example depends on the provider's grid service; load
provider then consumer. Unload the latest module first to preserve dependencies.
Existing edits remain undoable after unloading.

Linux manual build, if CMake is unavailable:

```sh
g++ -std=c++20 -shared -fPIC -DTF_BUILD_PLUGIN=1 \
    -Iinclude -Iexamples/plugins examples/plugins/example_plugin.cpp \
    -o example.so
```

Place the following manifest alongside example.so (use the actual .dll name
on Windows, never rename an incompatible binary to force it to load):

```
TFPLUGIN 1
id=triforge.example
name=TriForge example
version=1.0.0
abi=1
library=example.so
```

The library must be a regular sibling file, not a symlink, and match the
current OS/architecture. Use a unique lowercase ID, numeric semantic version,
and a human-readable name. No paths, URLs or shell commands in the manifest.

## 2. Write a plugin

Include `include/triforge/plugin_abi.h`, define TF_BUILD_PLUGIN when building
your shared library, and export `tf_plugin_get_v1`. Here is a complete minimal
C++ plugin that adds a cube:

```cpp
#include "triforge/plugin_abi.h"

static const TfPluginHostV1* host = nullptr;

static int create_cube(void*) {
    TfTransformV1 t{{0,2,0},{0,0,0},{1,1,1}};
    return host->create_primitive(host->host_context, "Custom cube",
                                  TF_PRIMITIVE_CUBE, &t) != 0;
}
static int load(const TfPluginHostV1* h) {
    if (!h || h->abi_version != TF_PLUGIN_ABI_VERSION ||
        h->struct_size < sizeof(TfPluginHostV1)) return 0;
    host = h;
    return h->register_command(h->host_context, "create", "Create cube",
                               create_cube, nullptr);
}
static void unload() { host = nullptr; }
static const TfPluginV1 plugin {TF_PLUGIN_ABI_VERSION, sizeof(TfPluginV1),
                                "my.studio.cubes", load, unload};
extern "C" TF_PLUGIN_EXPORT const TfPluginV1* tf_plugin_get_v1() {
    return &plugin;
}
```

Manifest ID must be `my.studio.cubes`. The user clicks your command under
Plugins, and a validated document operation creates the object. Plugin
operations do not bypass normal undo/validation. Each host mutation is one undo
transaction; a multi-action plugin command is not automatically atomic.

## 3. API reference and extension architecture

| Host API | Use |
| --- | --- |
| log | Report a short status message |
| register_command | Add a named editor tool/action during on_load |
| entity_count / entity_at | Read a stable-ID, transform/name/component snapshot during a command |
| create_primitive | Create a root empty/cube/plane/sphere, with validated transform and undo |
| set_transform | Modify one stable-ID transform, validated with undo |
| register_service | Advertise a plugin-defined versioned POD function table during on_load |
| query_service | Acquire previously loaded provider/own service by qualified ID, exact version and minimum size |

Declare service function tables in a shared C header, specify versions/size,
store tables in static storage while loaded, and namespace services as
`plugin.id/local_name`. A consumer must load after its provider; it can only
query itself and earlier providers. Host unloads newest first, preventing
normal consumer pointers from outliving providers. No cross-ABI allocation,
C++ references, exceptions, hidden ownership or static/global ABI assumptions.
Do not start background threads using host context. All callbacks are
synchronous on the editor thread. Initializers that fail roll back registered
commands/services. Third-party crashes are not contained.

### Custom preview rendering (actual replaceable extension point)

Register a service named `preview-renderer`, version 1, with a
`TfPreviewRendererV1` table. The user must explicitly select it. A callback
receives a read-only runtime scene JSON snapshot, dimensions, editor camera
eye/target (if enabled), PBR/shadow/sky settings and exposure. It writes the
exact requested width×height×4 bytes of top-left RGBA8 to host-owned memory.
Return 1 on success. Never retain the snapshot/buffer. Renderer calls cannot
edit the document through this API. Host measures callback time, caches output
by provider, scene, camera and options, uploads the actual framebuffer, and
switches back to built-in on user selection. Failed provider frames show an
error, not a fake image. Built-in picking and gizmos are disabled in plugin
preview because an external renderer has not supplied a picking contract.

This permits a plugin to implement its own offscreen CPU or GPU renderer and
produce a different visual pipeline in the editor. It does **not** yet replace
game-runtime RHI, physics or scene scheduling globally. Future stable service
contracts should cover asset importers, custom component serialization,
renderer/RHI, physics adapters, runtime scripting, panel UI, and export tools.
A separate trusted native SDK ABI revision and tests are needed for each;
Android packaged plugin extensions need device/platform approval.

## 4. Verification

Linux: independently compiled two actual .so modules. Tests deny untrusted
or changed manifests, missing dependency, duplicate load; verify service
query across modules, actual commands modifying scene, normal undo, shader-
independent plugin-produced RGBA frame and cache invalidation, switching
preview provider, and reverse unload. Actual ImGui pointer tests: inspect,
cancel, trust, choose renderer/back, invoke plugin command, unload, undo.
Update, language, workspace, physics preview and quality UI regression tests
pass. Native host translation unit compiles. Windows loader implementation
not yet device-tested; Android native loading intentionally not enabled.
