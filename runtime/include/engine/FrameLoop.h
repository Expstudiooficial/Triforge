#pragma once
#include <chrono>
#include <cstdint>
#include <functional>

namespace engine {

// Frame timing: fixed-step simulation with an accumulator (the classic
// "fix your timestep" loop) plus frame statistics.
//
// Deterministic by design: advance() takes the frame duration as a value,
// so tests drive it with a synthetic clock and get exact step counts.
// Real apps measure frame duration with Stopwatch / steady_clock and pass
// it in. Simulation always advances in fixedStep-sized increments;
// leftover time carries over, and interpolationAlpha() tells the renderer
// how far between the last two simulation states the frame sits.

struct FrameStats {
    std::uint64_t totalFrames = 0;
    std::uint64_t totalUpdates = 0;
    double lastFrameMs = 0;   // wall time of last frame (as fed to advance)
    double fps = 0;           // smoothed (EMA) frames per second
    double updateMs = 0;      // smoothed time spent in update, if recorded
    double renderMs = 0;      // smoothed time spent in render, if recorded
    double simulationTime = 0; // total simulated seconds (updates * step)
};

class FixedStepLoop {
public:
    // fixedStep: simulation dt in seconds (default 1/60).
    // maxFrameTime: clamp for one frame's dt; longer hitches are dropped
    //   instead of spiralling (default 0.25 s).
    // maxStepsPerFrame: hard cap on updates per frame (default 8);
    //   excess accumulated time is discarded and counted as dropped.
    explicit FixedStepLoop(double fixedStep = 1.0 / 60.0,
                           double maxFrameTime = 0.25,
                           int maxStepsPerFrame = 8);

    // Advance by frameDt seconds, calling update(fixedStep) per step.
    // Returns the number of update steps run this frame.
    int advance(double frameDt, const std::function<void(double)>& update);

    // Record measured update/render split for stats (milliseconds).
    // Callers time their own phases (e.g. with Stopwatch) and report here.
    void recordPhaseTimes(double updateMs, double renderMs);

    double fixedStep() const { return fixedStep_; }
    double accumulator() const { return accumulator_; }
    double interpolationAlpha() const { return accumulator_ / fixedStep_; }
    double droppedTime() const { return droppedTime_; } // seconds discarded
    const FrameStats& stats() const { return stats_; }

private:
    double fixedStep_;
    double maxFrameTime_;
    int maxStepsPerFrame_;
    double accumulator_ = 0;
    double droppedTime_ = 0;
    FrameStats stats_{};
};

// Monotonic stopwatch for real frame/phase timing.
class Stopwatch {
public:
    Stopwatch() : start_(std::chrono::steady_clock::now()) {}
    void reset() { start_ = std::chrono::steady_clock::now(); }
    double elapsedSeconds() const {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start_).count();
    }
    double elapsedMs() const { return elapsedSeconds() * 1000.0; }

private:
    std::chrono::steady_clock::time_point start_;
};

} // namespace engine
