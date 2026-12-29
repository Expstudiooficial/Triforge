#include "engine/Animation.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace engine {
namespace {

float clamp01(float t) {
    if (!std::isfinite(t)) return 0.0f;
    return clampf(t, 0.0f, 1.0f);
}

// Locate the segment containing t in sorted `times` (size == count >= 2,
// t already clamped to [times.front(), times.back()]) and return its
// eased alpha; `index` receives the segment's left key.
float segmentAlpha(const std::vector<float>& times, std::size_t count, float t,
                   Interpolation interpolation, std::size_t& index) {
    // First key strictly after t; the segment starts one before it.
    auto begin = times.begin();
    auto end = begin + static_cast<std::ptrdiff_t>(count);
    auto it = std::upper_bound(begin, end, t);
    index = (it == begin) ? 0 : static_cast<std::size_t>(it - begin) - 1;
    if (index + 1 >= count) index = count - 2;
    if (interpolation == Interpolation::Step) return 0.0f;
    float span = times[index + 1] - times[index];
    float alpha = span > 0.0f ? (t - times[index]) / span : 1.0f;
    alpha = clamp01(alpha);
    return interpolation == Interpolation::SmoothStep ? smoothStep(alpha) : alpha;
}

template <typename T, typename Blend>
T sampleTrack(const std::vector<float>& times, const std::vector<T>& values,
              Interpolation interpolation, float t, T fallback, Blend blend) {
    std::size_t count = std::min(times.size(), values.size());
    if (count == 0) return fallback;
    if (count == 1 || !std::isfinite(t)) return values[0];
    if (t <= times.front()) return values.front();
    if (t >= times[count - 1]) return values[count - 1];
    std::size_t index = 0;
    float alpha = segmentAlpha(times, count, t, interpolation, index);
    return blend(values[index], values[index + 1], alpha);
}

std::size_t keyCount(std::size_t times, std::size_t values) {
    return std::min(times, values);
}

float trackDuration(const std::vector<float>& times, std::size_t count) {
    return count == 0 ? 0.0f : times[count - 1];
}

Vec3 lerpVec3(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }

float positiveMod(float value, float period) {
    float r = std::fmod(value, period);
    return r < 0.0f ? r + period : r;
}

float saneDuration(float duration) {
    return (std::isfinite(duration) && duration > 0.0f) ? duration : 1.0f;
}

} // namespace

float smoothStep(float t) {
    t = clamp01(t);
    return t * t * (3.0f - 2.0f * t);
}

Quaternion slerp(Quaternion a, Quaternion b, float t) {
    t = clamp01(t);
    a = a.normalized();
    b = b.normalized();
    float dot = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (dot < 0.0f) { // shortest path: flip the far hemisphere representative
        b = Quaternion{-b.w, -b.x, -b.y, -b.z};
        dot = -dot;
    }
    dot = clampf(dot, -1.0f, 1.0f);
    if (dot > 0.9995f) { // nearly parallel: normalized lerp is stable here
        return Quaternion{a.w + (b.w - a.w) * t, a.x + (b.x - a.x) * t,
                          a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t}
            .normalized();
    }
    float theta = std::acos(dot);
    float sinTheta = std::sin(theta);
    float wa = std::sin((1.0f - t) * theta) / sinTheta;
    float wb = std::sin(t * theta) / sinTheta;
    return Quaternion{a.w * wa + b.w * wb, a.x * wa + b.x * wb,
                      a.y * wa + b.y * wb, a.z * wa + b.z * wb}
        .normalized();
}

// ---- Tracks ---------------------------------------------------------------
bool Vec3Track::empty() const { return keyCount(times.size(), values.size()) == 0; }
float Vec3Track::duration() const {
    return trackDuration(times, keyCount(times.size(), values.size()));
}
Vec3 Vec3Track::sample(float t) const {
    return sampleTrack<Vec3>(times, values, interpolation, t, Vec3{}, lerpVec3);
}

bool QuatTrack::empty() const { return keyCount(times.size(), values.size()) == 0; }
float QuatTrack::duration() const {
    return trackDuration(times, keyCount(times.size(), values.size()));
}
Quaternion QuatTrack::sample(float t) const {
    return sampleTrack<Quaternion>(times, values, interpolation, t,
                                   Quaternion::identity(),
                                   [](Quaternion a, Quaternion b, float alpha) {
                                       return slerp(a, b, alpha);
                                   });
}

bool FloatTrack::empty() const { return keyCount(times.size(), values.size()) == 0; }
float FloatTrack::duration() const {
    return trackDuration(times, keyCount(times.size(), values.size()));
}
float FloatTrack::sample(float t) const {
    return sampleTrack<float>(times, values, interpolation, t, 0.0f,
                              [](float a, float b, float alpha) {
                                  return a + (b - a) * alpha;
                              });
}

// ---- Pose blending ----------------------------------------------------------
AnimationPose blendPoses(const AnimationPose& a, const AnimationPose& b, float weight) {
    float w = clamp01(weight);
    AnimationPose out;
    if (a.hasPosition && b.hasPosition) {
        out.hasPosition = true;
        out.position = lerpVec3(a.position, b.position, w);
    } else if (a.hasPosition) {
        out.hasPosition = true;
        out.position = a.position;
    } else if (b.hasPosition) {
        out.hasPosition = true;
        out.position = b.position;
    }
    if (a.hasScale && b.hasScale) {
        out.hasScale = true;
        out.scale = lerpVec3(a.scale, b.scale, w);
    } else if (a.hasScale) {
        out.hasScale = true;
        out.scale = a.scale;
    } else if (b.hasScale) {
        out.hasScale = true;
        out.scale = b.scale;
    }
    if (a.hasRotation && b.hasRotation) {
        out.hasRotation = true;
        out.rotation = slerp(a.rotation, b.rotation, w);
    } else if (a.hasRotation) {
        out.hasRotation = true;
        out.rotation = a.rotation;
    } else if (b.hasRotation) {
        out.hasRotation = true;
        out.rotation = b.rotation;
    }
    return out;
}

// ---- Clip -------------------------------------------------------------------
float AnimationClip::computeDuration() const {
    return std::max({position.duration(), scale.duration(), rotation.duration()});
}

float AnimationClip::effectiveDuration() const {
    return duration > 0.0f ? duration : computeDuration();
}

float AnimationClip::wrappedTime(float time, LoopMode mode) const {
    float d = effectiveDuration();
    if (!(d > 0.0f) || !std::isfinite(time)) return 0.0f;
    switch (mode) {
        case LoopMode::Once:
            return clampf(time, 0.0f, d);
        case LoopMode::Loop:
            return positiveMod(time, d);
        case LoopMode::PingPong: {
            float m = positiveMod(time, 2.0f * d);
            return m > d ? 2.0f * d - m : m;
        }
    }
    return 0.0f;
}

AnimationPose AnimationClip::sample(float time, LoopMode mode) const {
    float t = wrappedTime(time, mode);
    AnimationPose pose;
    if (!position.empty()) {
        pose.hasPosition = true;
        pose.position = position.sample(t);
    }
    if (!scale.empty()) {
        pose.hasScale = true;
        pose.scale = scale.sample(t);
    }
    if (!rotation.empty()) {
        pose.hasRotation = true;
        pose.rotation = rotation.sample(t);
    }
    return pose;
}

// ---- Crossfade ----------------------------------------------------------------
void startCrossfade(AnimationPlayer& player, int newClipId, float duration) {
    if (duration > 0.0f && std::isfinite(duration) && player.clipId >= 0 &&
        newClipId >= 0 && newClipId != player.clipId) {
        player.blendFromClipId = player.clipId;
        player.blendFromTime = player.time;
        player.blendFromLoopMode = player.loopMode;
        player.blendElapsed = 0.0f;
        player.blendDuration = duration;
    } else {
        player.blendFromClipId = -1;
        player.blendFromTime = 0.0f;
        player.blendElapsed = 0.0f;
        player.blendDuration = 0.0f;
    }
    player.clipId = newClipId;
    player.time = 0.0f;
}

// ---- System -------------------------------------------------------------------
int AnimationSystem::addClip(AnimationClip clip) {
    if (!(clip.duration > 0.0f)) clip.duration = clip.computeDuration();
    clips_.push_back(std::move(clip));
    return static_cast<int>(clips_.size()) - 1;
}

const AnimationClip* AnimationSystem::clip(int id) const {
    if (id < 0 || static_cast<std::size_t>(id) >= clips_.size()) return nullptr;
    return &clips_[static_cast<std::size_t>(id)];
}

AnimationClip* AnimationSystem::clip(int id) {
    if (id < 0 || static_cast<std::size_t>(id) >= clips_.size()) return nullptr;
    return &clips_[static_cast<std::size_t>(id)];
}

AnimationPose AnimationSystem::sampleClipAt(int clipId, float time, LoopMode mode) const {
    const AnimationClip* c = clip(clipId);
    return c ? c->sample(time, mode) : AnimationPose{};
}

bool AnimationSystem::applyPose(Scene& scene, Entity entity, const AnimationPose& pose) {
    Transform* transform = scene.registry().get<Transform>(entity);
    if (!transform) return false;
    if (pose.hasPosition) transform->position = pose.position;
    if (pose.hasRotation) transform->rotation = pose.rotation;
    if (pose.hasScale) transform->scale = pose.scale;
    return true;
}

void AnimationSystem::update(Scene& scene, float dt) {
    float advance = (std::isfinite(dt) && dt > 0.0f) ? dt : 0.0f;
    scene.registry().each<AnimationPlayer>([&](Entity entity, AnimationPlayer& player) {
        if (!player.playing) return; // paused: frozen, transform untouched
        const AnimationClip* current = clip(player.clipId);
        if (!current) return;
        float speed = std::isfinite(player.speed) ? player.speed : 0.0f;
        player.time += advance * speed;
        AnimationPose pose = current->sample(player.time, player.loopMode);

        if (player.blendFromClipId >= 0) {
            const AnimationClip* from = clip(player.blendFromClipId);
            player.blendFromTime += advance * speed;
            player.blendElapsed += advance;
            if (from && player.blendDuration > 0.0f) {
                float weight = smoothStep(player.blendElapsed / player.blendDuration);
                AnimationPose fromPose =
                    from->sample(player.blendFromTime, player.blendFromLoopMode);
                pose = blendPoses(fromPose, pose, weight);
            }
            if (!from || player.blendElapsed >= player.blendDuration) {
                player.blendFromClipId = -1;
                player.blendFromTime = 0.0f;
                player.blendElapsed = 0.0f;
                player.blendDuration = 0.0f;
            }
        }
        applyPose(scene, entity, pose);
    });
}

// ---- Demo clip helpers ----------------------------------------------------------
AnimationClip makeBounceClip(float height, float duration, std::string name) {
    duration = saneDuration(duration);
    AnimationClip clip;
    clip.name = std::move(name);
    clip.duration = duration;
    clip.position.interpolation = Interpolation::SmoothStep;
    clip.position.times = {0.0f, duration * 0.5f, duration};
    clip.position.values = {Vec3{0, 0, 0}, Vec3{0, height, 0}, Vec3{0, 0, 0}};
    clip.scale.interpolation = Interpolation::SmoothStep;
    clip.scale.times = clip.position.times;
    clip.scale.values = {Vec3{1.15f, 0.85f, 1.15f}, Vec3{0.95f, 1.05f, 0.95f},
                         Vec3{1.15f, 0.85f, 1.15f}};
    return clip;
}

AnimationClip makeSpinClip(float duration, float revolutions, Vec3 axis, std::string name) {
    duration = saneDuration(duration);
    if (!std::isfinite(revolutions)) revolutions = 1.0f;
    // Enough keys that no slerp segment spans more than ~45 degrees, so
    // shortest-path slerp never shortcuts the spin.
    int steps = static_cast<int>(std::ceil(std::fabs(revolutions) * 8.0f));
    steps = std::max(steps, 4);
    AnimationClip clip;
    clip.name = std::move(name);
    clip.duration = duration;
    clip.rotation.interpolation = Interpolation::Linear;
    for (int i = 0; i <= steps; ++i) {
        float f = static_cast<float>(i) / static_cast<float>(steps);
        clip.rotation.times.push_back(duration * f);
        clip.rotation.values.push_back(
            Quaternion::axisAngle(axis, revolutions * 2.0f * kPi * f));
    }
    return clip;
}

AnimationClip makeOrbitClip(float radius, float height, float duration, std::string name) {
    duration = saneDuration(duration);
    constexpr int kSegments = 16;
    AnimationClip clip;
    clip.name = std::move(name);
    clip.duration = duration;
    clip.position.interpolation = Interpolation::Linear;
    clip.rotation.interpolation = Interpolation::Linear;
    for (int i = 0; i <= kSegments; ++i) {
        float f = static_cast<float>(i) / static_cast<float>(kSegments);
        float angle = 2.0f * kPi * f;
        clip.position.times.push_back(duration * f);
        clip.position.values.push_back(
            Vec3{std::cos(angle) * radius, height, std::sin(angle) * radius});
        clip.rotation.times.push_back(duration * f);
        clip.rotation.values.push_back(Quaternion::axisAngle(Vec3{0, 1, 0}, -angle));
    }
    return clip;
}

} // namespace engine
