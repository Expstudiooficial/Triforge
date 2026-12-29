#pragma once
// TriForge animation: keyframed TRS (translation / rotation / scale) clips
// played onto entity Transforms, with looping, ping-pong, and crossfades.
//
// Limitations (deliberate, v1):
//  - TRS only. No skeletal animation, skinning, morph targets, or IK.
//  - One TRS channel set per clip (a clip drives a single entity's
//    Transform). Multi-node imports (e.g. glTF) create one clip + one
//    AnimationPlayer per animated node; AnimationClip::target is an
//    informational hint for such importers and is NOT used by update() --
//    the entity owning the AnimationPlayer is the one that moves, so the
//    same clip can be shared by many entities.
//  - No animation events, additive layers, or root-motion extraction.
//  - Keyframe times must be sorted ascending and match values in length
//    (if lengths differ, the shorter length wins). Unsorted input is not
//    repaired; sampling assumes sorted keys.
#include "engine/ECS.h"
#include "engine/Math.h"
#include "engine/Scene.h"
#include <cstddef>
#include <string>
#include <vector>

namespace engine {

enum class LoopMode { Once, Loop, PingPong };
enum class Interpolation { Linear, SmoothStep, Step };

// Smoothstep easing of a 0..1 alpha: t*t*(3-2t), clamped.
float smoothStep(float t);
// Shortest-path spherical interpolation between two quaternions.
// Inputs are normalized; t is clamped to 0..1.
Quaternion slerp(Quaternion a, Quaternion b, float t);

// ---- Keyframe tracks ------------------------------------------------------
// Sampling clamps outside the keyed range (holds the first/last key).
// An empty track samples as the type's default; a single key is constant.
struct Vec3Track {
    std::vector<float> times;
    std::vector<Vec3> values;
    Interpolation interpolation = Interpolation::Linear;

    bool empty() const;
    float duration() const; // last key time, 0 when empty
    Vec3 sample(float t) const;
};
struct QuatTrack {
    std::vector<float> times;
    std::vector<Quaternion> values;
    Interpolation interpolation = Interpolation::Linear;

    bool empty() const;
    float duration() const;
    Quaternion sample(float t) const; // slerp, shortest path
};
struct FloatTrack {
    std::vector<float> times;
    std::vector<float> values;
    Interpolation interpolation = Interpolation::Linear;

    bool empty() const;
    float duration() const;
    float sample(float t) const;
};

// ---- Pose -----------------------------------------------------------------
// One sampled TRS state. Channels with has* == false are not driven by the
// clip and must be left untouched when applying / blending.
struct AnimationPose {
    bool hasPosition = false;
    bool hasRotation = false;
    bool hasScale = false;
    Vec3 position{};
    Vec3 scale{1, 1, 1};
    Quaternion rotation = Quaternion::identity();
};

// Blend a -> b by weight (clamped 0..1). A channel present in only one pose
// wins outright (missing means "not driven", not "identity"); a channel
// present in neither stays absent.
AnimationPose blendPoses(const AnimationPose& a, const AnimationPose& b, float weight);

// ---- Clip -----------------------------------------------------------------
struct AnimationClip {
    std::string name;
    float duration = 0.0f; // seconds; 0 = derive from tracks (see below)
    Vec3Track position;
    Vec3Track scale;
    QuatTrack rotation;
    Entity target = kInvalidEntity; // importer hint only; see header note

    // Longest track duration.
    float computeDuration() const;
    // duration if > 0, otherwise computeDuration().
    float effectiveDuration() const;
    // Map an arbitrary time into [0, effectiveDuration()] per loop mode.
    // Once clamps, Loop wraps (exactly duration wraps to 0), PingPong
    // reflects. Zero-duration clips always wrap to 0. Negative times wrap
    // symmetrically for Loop/PingPong.
    float wrappedTime(float time, LoopMode mode) const;
    // Sample all non-empty tracks at wrappedTime(time, mode). Tracks
    // shorter than the clip hold their last key.
    AnimationPose sample(float time, LoopMode mode) const;
};

// ---- Player component -----------------------------------------------------
// Attach to an entity (with a Transform) to play clips from an
// AnimationSystem. clipId / blendFromClipId index that system's clips.
struct AnimationPlayer {
    int clipId = -1;
    float time = 0.0f;  // seconds into clipId (unwrapped; may exceed duration)
    float speed = 1.0f; // playback rate; negative plays in reverse
    LoopMode loopMode = LoopMode::Loop;
    bool playing = true;
    // Crossfade state, managed by startCrossfade() / AnimationSystem::update.
    int blendFromClipId = -1;
    float blendFromTime = 0.0f;
    float blendElapsed = 0.0f;
    float blendDuration = 0.0f;
    LoopMode blendFromLoopMode = LoopMode::Loop;
};

// Switch player to newClipId starting at time 0, crossfading from the
// current clip over `duration` seconds (real time, smoothstep-weighted).
// duration <= 0, or no current clip, switches instantly. Starting a
// crossfade mid-crossfade fades from the incoming clip only; the older
// outgoing clip is dropped.
void startCrossfade(AnimationPlayer& player, int newClipId, float duration);

// ---- System ---------------------------------------------------------------
class AnimationSystem {
public:
    // Adds a clip (filling duration from its tracks when duration <= 0)
    // and returns its id.
    int addClip(AnimationClip clip);
    const AnimationClip* clip(int id) const; // nullptr if id is invalid
    AnimationClip* clip(int id);
    std::size_t clipCount() const { return clips_.size(); }

    // Sample a clip by id; empty pose for an invalid id. Handy for tests
    // and editor previews without a scene.
    AnimationPose sampleClipAt(int clipId, float time,
                               LoopMode mode = LoopMode::Loop) const;

    // Write the pose's present channels onto the entity's Transform.
    // Returns false when the entity has no Transform.
    static bool applyPose(Scene& scene, Entity entity, const AnimationPose& pose);

    // Advance every playing AnimationPlayer by dt seconds (dt <= 0 or
    // non-finite advances nothing but still poses at the current time),
    // progress crossfades (the outgoing clip keeps advancing too), and
    // apply the resulting pose to each player's entity. Paused players
    // (playing == false) are left completely untouched. Deterministic:
    // same scene + same dt sequence = same result.
    void update(Scene& scene, float dt);

private:
    std::vector<AnimationClip> clips_;
};

// ---- Demo clip helpers ----------------------------------------------------
// Bounce: position y 0 -> height -> 0 with a squash-and-stretch scale.
AnimationClip makeBounceClip(float height = 1.0f, float duration = 1.0f,
                             std::string name = "bounce");
// Spin: `revolutions` full turns about `axis` (negative reverses).
AnimationClip makeSpinClip(float duration = 2.0f, float revolutions = 1.0f,
                           Vec3 axis = Vec3{0, 1, 0}, std::string name = "spin");
// Orbit: circle of `radius` in the XZ plane at `height`, yaw rotating with
// the orbit (facing direction is illustrative, not tangent-locked).
AnimationClip makeOrbitClip(float radius = 2.0f, float height = 0.0f,
                            float duration = 4.0f, std::string name = "orbit");

} // namespace engine
