#include "engine/FrameLoop.h"
#include <algorithm>
#include <cmath>

namespace engine {

FixedStepLoop::FixedStepLoop(double fixedStep, double maxFrameTime, int maxStepsPerFrame)
    : fixedStep_(fixedStep > 0 ? fixedStep : 1.0 / 60.0),
      maxFrameTime_(maxFrameTime > 0 ? maxFrameTime : 0.25),
      maxStepsPerFrame_(maxStepsPerFrame > 0 ? maxStepsPerFrame : 8) {}

int FixedStepLoop::advance(double frameDt, const std::function<void(double)>& update) {
    if (!std::isfinite(frameDt) || frameDt < 0) frameDt = 0;
    if (frameDt > maxFrameTime_) {
        droppedTime_ += frameDt - maxFrameTime_;
        frameDt = maxFrameTime_;
    }
    accumulator_ += frameDt;

    int steps = 0;
    while (accumulator_ >= fixedStep_ && steps < maxStepsPerFrame_) {
        if (update) update(fixedStep_);
        accumulator_ -= fixedStep_;
        ++steps;
        ++stats_.totalUpdates;
        stats_.simulationTime += fixedStep_;
    }
    if (accumulator_ >= fixedStep_) {
        // Still behind after the step cap: drop the backlog (counted),
        // keep only the sub-step remainder for interpolation.
        double wholeSteps = std::floor(accumulator_ / fixedStep_);
        droppedTime_ += wholeSteps * fixedStep_;
        accumulator_ -= wholeSteps * fixedStep_;
    }

    ++stats_.totalFrames;
    stats_.lastFrameMs = frameDt * 1000.0;
    if (frameDt > 0) {
        double instantFps = 1.0 / frameDt;
        stats_.fps = stats_.totalFrames == 1 ? instantFps
                                             : stats_.fps * 0.9 + instantFps * 0.1;
    }
    return steps;
}

void FixedStepLoop::recordPhaseTimes(double updateMs, double renderMs) {
    if (stats_.totalFrames <= 1) {
        stats_.updateMs = updateMs;
        stats_.renderMs = renderMs;
    } else {
        stats_.updateMs = stats_.updateMs * 0.9 + updateMs * 0.1;
        stats_.renderMs = stats_.renderMs * 0.9 + renderMs * 0.1;
    }
}

} // namespace engine
