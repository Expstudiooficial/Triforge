# TriForge for Android

Exp_studio mobile editor, built with the Android SDK and TriForge’s real C++20 authoring model, scene loader, EGL/OpenGL ES renderer and software fallback. This is native application source, not a web preview, and does not ship a proprietary SDK.

## What is implemented

- English by default; selectable Slovak and Czech interface with persistent language and quality preferences. Localized UI/status strings in each language; detailed engine diagnostics may remain in English.
- Home / Projects, Editor, Plugins, and Settings navigation; rounded native controls, responsive split viewport and scene/inspector panels. [Named projects](PROJECT-MANAGER.md) preserve previous working-scene data, and [declarative mobile plugins](MOBILE-PLUGINS.md) execute validated editor commands after explicit approval.
- Editable real scene hierarchy; tap the viewport or choose an entity by name.
- Create cube, sphere, plane, point light or empty; duplicate and delete selected subtrees; undo/redo; rename and numeric position, rotation and scale.
- Drag to orbit and pinch to zoom. GLES preview or explicit CPU fallback runs on a single native worker, never on the main UI thread. Gesture events coalesce and retain the prior frame. Picking is tied to the exact rendered frame revision.
- Draft 320×240, Balanced 640×480, High 960×720 and opt-in Ultra 800×600. Ultra calls the shared renderer extension with 2× spatial supersampling (4 shaded samples per output pixel), gamma-aware resolve, PBR, sky, shadows and bloom. The mobile target cap is 1,920,000 internal rendered pixels, not a whole-app memory limit. This is a real quality upgrade with GLES where supported and CPU fallback, not an Unreal parity claim.
- Safe app-private project autosave on edits; restore after closing/reopening. User-mediated Android document picker for project imports/exports. Export before replacing a working scene. An unreadable autosave is preserved rather than silently erased; the original is quarantined if the user chooses a new scene or imports a replacement.
- Import limit: 4 MiB and 1,024 entities. External glTF assets are deliberately not resolved by the current preview bridge. No broad storage permission; network access is for explicitly approved BYOK provider requests.

## Build

In the public project layout, keep this directory at `platform/android/` alongside the root `runtime/`, `editor/`, `extensions/ultra-rendering/`. Install JDK 17, Gradle 8.9, Android SDK Platform 35, Build Tools 35.0.0, NDK 27.2.12479018 and SDK CMake 3.22.1. Gradle Android plugin is pinned to 8.7.3. Set `ANDROID_HOME` to the installed SDK.

```sh
gradle --no-daemon -p platform/android :app:assembleDebug
```

Debug APK: `platform/android/app/build/outputs/apk/debug/app-debug.apk` (arm64-v8a and x86_64). For a different source tree layout, pass absolute `-PtriforgeRuntimeDir=...`, `-PtriforgeEditorDir=...`, and `-PtriforgeUltraDir=...` to Gradle. A real release needs a protected persistent signing key and increasing versionCode; the stable application ID is `com.expstudio.triforge`. Do not distribute unsigned/debug builds as production updates. An update signed with the same key preserves Android app-private working data. Ephemeral CI debug APKs may be signed with different debug keys across runs, so they are not a production update stream.

## Validation

The C++ mobile session regression was compiled with the existing TriForge v0.9 runtime and editor using g++ on Linux. It passed real render changes, SSAA image differences, stale picking, transform/UTF-8 edit/undo/redo, save and restore, valid/invalid import, corrupt file preservation and recovery. No Android SDK, NDK, JDK headers or emulator was available in the local test environment; Android Java/JNI compilation and APK/device smoke are pending CI/hardware.

The native entry point can also be exercised on a Linux host with a full JDK and CMake:

```sh
cmake -S platform/android/app/src/main/cpp -B build-mobile-host \
  -DTRIFORGE_RUNTIME_DIR="$PWD/runtime" \
  -DTRIFORGE_EDITOR_DIR="$PWD/editor" \
  -DTRIFORGE_ULTRA_DIR="$PWD/extensions/ultra-rendering"
cmake --build build-mobile-host --target mobile_session_tests -j2
./build-mobile-host/mobile_session_tests "$(mktemp -d)"
mkdir -p build-mobile-host/java
javac -d build-mobile-host/java \
  platform/android/app/src/main/java/com/expstudio/triforge/NativeSession.java \
  platform/android/tests/JniSmoke.java
java -Djava.library.path="$PWD/build-mobile-host" -cp build-mobile-host/java com.expstudio.triforge.JniSmoke
```

For device verification: install the debug APK on a compatible ARM64 Android device or x86_64 emulator; launch, create a cube, apply transform, select it by viewport, choose Ultra and compare frames, undo, close/reopen, export and re-import. Verify project persistence across a same-signature update. Capture frame time and thermal behavior on real hardware before any performance claim. The optional [BYOK AI panel](AGENT-PANEL.md) connects to a user-approved provider and discovers models; its one-turn text mode is distinct from the opt-in [scoped live mobile tool loop](MOBILE-AGENT-TOOLS.md). Physical-device GPU performance and the production signing/updater rollout remain to be verified.
