#pragma once
#include "engine/Animation.h" // AnimationSystem (SceneLoadResult::animations)
#include "engine/Audio.h"     // AudioEngine (SceneLoadResult::audio)
#include "engine/Scene.h"
#include "engine/Terrain.h"   // Heightmap (SceneLoadResult::terrains)
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace engine {

// Loads .tfscene.json per TriForge Runtime Scene Interchange Contract.
// v1 files load unchanged; v2 adds the optional "physics", "particles",
// "terrain", "audio", "animation" and "script" components plus material
// emissive fields (see CONTRACT.md). v2 validation failures are load
// errors (strict: unknown fields / out-of-range values, never clamps),
// and any v2 component in a v1 file is a load error.
//
// The result owns the systems the v2 components reference by id:
// AudioSource::clipId indexes `audio`, AnimationPlayer::clipId indexes
// `animations`, and `terrains` holds each terrain entity's Heightmap
// (for ground-height queries; the terrain mesh itself is in `scene`).
// ParticleEmitter and ScriptComponent are self-contained ECS components.
// All members are movable, so SceneLoadResult is movable.
struct SceneLoadResult {
    bool ok = false;
    Scene scene;
    std::string name;
    Entity camera = kInvalidEntity;   // first camera by file id
    bool cameraFound = false;
    std::size_t entityCount = 0;
    std::size_t lightCount = 0;
    std::size_t physicsBodyCount = 0;    // entities with a physics component (v2)
    std::size_t particleEmitterCount = 0; // entities with a particles component (v2)
    std::size_t terrainCount = 0;         // entities with a terrain component (v2)
    std::size_t audioSourceCount = 0;     // entities with an audio component (v2)
    std::size_t animationCount = 0;       // entities with an animation component (v2)
    std::size_t scriptCount = 0;          // entities with a script component (v2)
    AudioEngine audio;                    // clip library for audio components
    AnimationSystem animations;           // clip library for animation components
    std::unordered_map<Entity, Heightmap> terrains; // terrain entity -> heightmap
    std::vector<std::string> warnings;
    std::vector<std::string> errors;
    std::unordered_map<std::uint64_t, Entity> idMap; // file id -> runtime entity
    std::unordered_map<Entity, std::string> names;
};

// baseDirectory resolves relative glTF mesh paths and v2 relative asset
// paths (terrain heightmap, audio wav, script path); loadSceneFile passes
// the scene file's directory automatically. Absolute asset paths are
// rejected for all of them.
SceneLoadResult loadSceneJson(const std::string& jsonText,
                              const std::string& baseDirectory = "");
SceneLoadResult loadSceneFile(const std::string& path);

// Euler XYZ degrees, R = Rx * Ry * Rz (contract convention).
Quaternion eulerXYZDegrees(Vec3 degrees);

} // namespace engine
