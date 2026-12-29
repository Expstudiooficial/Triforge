# Ultra Rendering — TriForge v0.9 extension

Opt-in, measurable anti-aliasing and detail improvements on the **existing** TriForge renderer. This is one rendering milestone, **not Unreal Engine parity**. There is no claim of ray tracing, virtualized geometry, global illumination, temporal upscaling or verified Windows/Android graphics hardware.

## What runs now

- Integer spatial supersampling: 2× each dimension (four samples/output pixel) by default. Offline callers can request 3× or 4× (nine or sixteen samples).
- Resolve integrates every covered internal pixel, approximately decoding the renderer's display gamma 2.2 before averaging and encoding after. It avoids dark stair-step silhouettes from directly averaging gamma-encoded samples.
- Ultra settings turn on PBR, procedural sky, shadows and HDR bloom and hold higher-detail LODs to at least twice the authored switch distance. Authored exposure, saturation, contrast, vignette and bloom threshold/intensity are retained.
- Preflight caps internal dimensions and pixel count, automatically reduces spatial samples before allocating, and chooses native resolution + FXAA at 1×. Output size remains the requested size or is explicitly rejected if even native resolution exceeds the budget. The limit covers render pixels, not whole-process memory; the software target has RGB floats, depth and post resources in addition to the output frame. Callers must budget for scene memory and platform allocation limits too.
- Actual renderer and whole render+resolve timings are returned separately. A downgraded scale is explicit in the plan; allocation failure is reported rather than silently presenting a bogus frame.

## Integration

Requires the released v0.9 `engine_core` target. Add this extension as a subdirectory **after** the runtime, then link `triforge_ultra_rendering`. It is header-only with a real renderer dependency; no other packages are needed.

```cpp
#include "triforge/ultra_rendering.hpp"
using namespace triforge::runtime;

// Desktop or bound more tightly after capability detection:
auto caps = UltraLimits::desktop();
// For a mobile target use UltraLimits::mobile() and actual device limits.
const auto result = renderUltraSoftware(scene, cameraEntity, width, height,
                                         authoredRenderSettings, caps);
if (result.ok) {
    // Upload result.image to the existing CPU viewport/presenter.
    // Expose result.plan.scale, result.plan.reduced() and
    // result.totalMilliseconds alongside the existing render stats.
} else {
    // Display result.error. Let the user opt for another resolution/quality.
}
```

Desktop defaults: max dimension 4096, max internal pixels 8,388,608, request 2×; 1920×1080 produces 3840×2160 internally. Mobile defaults: max dimension 3072, max internal pixels 4,194,304; 1280×720 produces 2560×1440 internally, whereas 1920×1080 uses native output + FXAA. Increase mobile caps only after device capability/thermal/memory testing. These are policy ceilings, not assumptions that any particular device meets them. The current software renderer hard-caps shadow targets at 1024; the generic preset requests 2048 on desktop for a future capable native backend.

The generic `planUltra(...)` + `ultraSettings(...)` + `resolveUltra(...)` functions can be reused with a compatible PBR framebuffer. Native integration should resolve the internal target on the GPU with the same transfer/area math (and keep picking/UI coordinates at output size). A CPU readback is not a suitable default real-time GPU implementation. Do not silently label ordinary bilinear FBO scaling as the gamma-aware resolve. Existing editor/direct GL is not modified in this extension. Android and Windows hardware backend/packaging still require implementation and tests. The wrapper is CPU-only and currently verified on Linux.

Remaining limits: v0.9 bloom uses an internal-pixel blur radius; physically equivalent bloom footprints across render scales require a renderer-level radius adjustment. This spatial filter does not provide temporal stability, motion-vector history, ray tracing or global illumination. SSAA costs more shading and target memory than native, so use a conservative capability budget and keep Auto distinct from manually selected Ultra.

## Verification

The standalone test target (`ultra_rendering_tests`) can be run via CTest after adding this project to the runtime build. On the existing Linux source snapshot it was compiled directly with C++20/g++ and linked to the actual v0.9 runtime renderer objects, because CMake was unavailable. No substitute renderer was used.

27 checks passed. Test scene: procedural sky, real shadow pass, four rotated PBR meshes, a smooth metallic sphere and floor. 160×106 output; comparisons use identical lighting/geometry/settings (bloom disabled in the comparison to isolate sampling); 4× internally rendered and independently resolved as a 16-sample reference.

| Actual CPU render | Mean absolute display RGB error vs 4× reference |
| --- | ---: |
| 1×, no FXAA | 0.00246122 |
| 2×, 4 samples | 0.000792764 |
| Change | 67.8% lower error on this scene |

The full wrapper also rendered the same scene with real HDR bloom and shadows, preserved source entities, produced deterministic repeated output, and correctly switched to a real native FXAA render when budget constrained. One local run was 15.32 ms rendering + 1.39 ms resolve = 16.71 ms total at this very small output size; 1× FXAA fallback was 6.17 ms. These are one Linux CPU observation at 160×106, not a game frame-rate promise. Passing an output directory to the test executable writes the actual baseline, SSAA, reference and full Ultra PPM files for visual inspection.

Future renderer work: native Vulkan/GL GPU resolves, real device capability reporting, calibrated shadow quality, physically based image-based lighting, ambient occlusion, temporal reconstruction, and dynamic lighting. Evaluate each against real device results and reference scenes before making visual parity claims.

## Contact occlusion in integrated engine
The public Ultra software wrapper turns on depth-derived ambient occlusion when its separate internal-pixel budget permits it: 16 samples on desktop-style budgets, 8 on mobile-style limits. It subtracts approximate ambient radiance only, preserving direct lights, emission and sky. The renderer reports whether AO actually ran; at excessive resolution the feature is skipped. See [runtime AO tests](../../runtime/tests/ambient_occlusion_tests.cpp). This is not global illumination or native GPU ray tracing.
