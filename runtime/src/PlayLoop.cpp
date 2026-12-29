#include "engine/PlayLoop.h"
#include "engine/CameraController.h"
#include "engine/FrameLoop.h"
#include "engine/Input.h"
#include "engine/RendererHost.h"
#include <cmath>
#include <cstdio>

namespace engine {
namespace {

// Seed yaw/pitch from eye->target (yaw 0 = -Z, positive yaw turns left).
void yawPitchFromDirection(Vec3 dir, float& yawDegrees, float& pitchDegrees) {
    Vec3 f = dir.normalized();
    pitchDegrees = std::asin(clampf(f.y, -1.0f, 1.0f)) * 180.0f / kPi;
    yawDegrees = std::atan2(-f.x, -f.z) * 180.0f / kPi;
}

} // namespace

PlayResult runPlayLoop(IWindow& window, Scene& scene, Entity cameraEntity,
                       const PlayOptions& options) {
    PlayResult result;
    RendererHost host(window);
    InputSystem input;
    FixedStepLoop loop;

    Vec3 eye{0, 2.2f, 6.5f};
    Vec3 target{0, 0, 0};
    if (scene.registry().get<Transform>(cameraEntity))
        eye = scene.worldMatrix(cameraEntity).transformPoint(Vec3{});
    if (const Camera* cam = scene.registry().get<Camera>(cameraEntity))
        target = cam->target;
    result.cameraStart = eye;

    FlyCamera fly;
    fly.position = eye;
    yawPitchFromDirection(target - eye, fly.yawDegrees, fly.pitchDegrees);
    fly.lookRequiresOrbitButton = true;
    OrbitCamera orbit;
    orbit.target = target;
    orbit.distance = std::max(0.5f, (eye - target).length());
    yawPitchFromDirection(target - eye, orbit.yawDegrees, orbit.pitchDegrees);
    // Orbit position is target - forward*distance; pitch sign flips vs fly.
    orbit.pitchDegrees = -orbit.pitchDegrees;

    Stopwatch wall;
    Stopwatch frameTimer;
    double firstFrameDt = 1.0 / 60.0;
    for (int frame = 0;; ++frame) {
        if (options.maxFrames > 0 && frame >= options.maxFrames) break;
        double frameDt = options.fixedFrameDt > 0
                             ? options.fixedFrameDt
                             : (frame == 0 ? firstFrameDt
                                           : frameTimer.elapsedSeconds());
        frameTimer.reset();

        host.pollInput(input);
        for (const auto& [atFrame, event] : options.syntheticEvents)
            if (atFrame == frame) input.handleEvent(event);

        if (input.closeRequested() || input.keyPressed(KeyCode::Escape) ||
            !window.isOpen()) {
            result.exitedByUser = true;
            break;
        }

        int steps = loop.advance(frameDt, [&](double dt) {
            if (options.orbitCamera) {
                orbit.update(input, static_cast<float>(dt));
                orbit.applyTo(scene, cameraEntity);
            } else {
                fly.update(input, static_cast<float>(dt));
                fly.applyTo(scene, cameraEntity);
            }
        });
        result.updateSteps += steps;
        // Mouse look/orbit drag should respond even between fixed steps.
        if (steps == 0) {
            if (options.orbitCamera) {
                orbit.update(input, 0.0f);
                orbit.applyTo(scene, cameraEntity);
            } else {
                fly.update(input, 0.0f);
                fly.applyTo(scene, cameraEntity);
            }
        }

        Stopwatch renderTimer;
        GlRenderResult presented =
            host.presentScene(scene, cameraEntity, options.settings);
        double renderMs = renderTimer.elapsedMs();
        if (!presented.ok) {
            result.error = presented.error;
            result.elapsedSeconds = wall.elapsedSeconds();
            return result;
        }
        result.renderer = presented.renderer;
        if (frame == 0) result.firstFrameMs = renderMs;
        ++result.framesPresented;
        loop.recordPhaseTimes(0.0, renderMs);
        if (options.onFrame) options.onFrame(frame);
        if (options.reportEveryFrames > 0 &&
            (frame + 1) % options.reportEveryFrames == 0) {
            std::printf("play: frame %d fps %.1f frame %.2f ms render %.2f ms\n",
                        frame + 1, loop.stats().fps, loop.stats().lastFrameMs,
                        renderMs);
        }
    }

    result.elapsedSeconds = wall.elapsedSeconds();
    result.cameraEnd = options.orbitCamera ? orbit.position() : fly.position;
    result.lastFps = loop.stats().fps;
    if (result.framesPresented > 0 && result.elapsedSeconds > 0) {
        result.averageFps = result.framesPresented / result.elapsedSeconds;
        result.averageFrameMs =
            result.elapsedSeconds * 1000.0 / result.framesPresented;
        double steadySeconds =
            result.elapsedSeconds - result.firstFrameMs / 1000.0;
        if (result.framesPresented > 1 && steadySeconds > 0)
            result.steadyFps = (result.framesPresented - 1) / steadySeconds;
    }
    result.ok = result.framesPresented > 0 || result.exitedByUser;
    if (!result.ok && result.error.empty())
        result.error = "play loop presented no frames";
    return result;
}

} // namespace engine
