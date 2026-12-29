#pragma once
#include "engine/Platform.h"
#include "engine/Renderer.h"
#include "engine/Scene.h"
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace engine {

// Real-time present loop ("play mode"): X11 window + OpenGL rendering with
// double-buffer swap each frame, fixed-step simulation, input-driven
// fly/orbit camera, resize handling, Esc/close exits.
//
// Testability: maxFrames > 0 runs exactly that many presented frames then
// exits; syntheticEvents are injected into the input system at given frame
// indices; fixedFrameDt > 0 replaces measured frame time with a constant
// (deterministic camera movement under Xvfb). Reported fps/frame times are
// measured wall time on whatever GL driver is present (llvmpipe software
// GL under Xvfb on the dev machine — reported verbatim, never as hardware).

struct PlayOptions {
    int maxFrames = 0;          // 0 = run until Esc/close
    bool orbitCamera = false;   // false = fly camera
    double fixedFrameDt = 0;    // seconds; 0 = measured wall time
    RenderSettings settings{};
    // (frameIndex, event) synthetic input, applied before that frame's update.
    std::vector<std::pair<int, Event>> syntheticEvents;
    // Optional per-frame hook (frameIndex) after present; tests/tools.
    std::function<void(int)> onFrame;
    int reportEveryFrames = 0;  // >0: print fps line to stdout periodically
};

struct PlayResult {
    bool ok = false;
    std::string error;
    std::string renderer;       // GL_RENDERER verbatim
    int framesPresented = 0;
    int updateSteps = 0;
    double elapsedSeconds = 0;  // wall time in the loop
    double averageFps = 0;
    double averageFrameMs = 0;
    double lastFps = 0;         // smoothed fps at exit
    double firstFrameMs = 0;    // context/shader setup + first present
    double steadyFps = 0;       // frames after the first / remaining time
    Vec3 cameraStart{};
    Vec3 cameraEnd{};
    bool exitedByUser = false;  // Esc/close vs maxFrames
};

// Runs the loop on an existing native window (must be X11 for GL).
// The scene camera entity is driven by the controller; its initial
// position/target seed the controller.
PlayResult runPlayLoop(IWindow& window, Scene& scene, Entity cameraEntity,
                       const PlayOptions& options = {});

} // namespace engine
