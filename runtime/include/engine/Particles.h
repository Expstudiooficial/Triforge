#pragma once
#include "engine/ECS.h" // Entity, kInvalidEntity
#include "engine/Math.h"
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace engine {

class Scene; // include "engine/Scene.h" to call ParticleSystem::update(Scene&, float)

// CPU particle system.
//
// Particles are simulated on the CPU only. Renderers draw them as camera-facing
// billboards (quad size = Particle::size(), tint = color()/alpha()); this file
// has no rendering, collision, or depth-sorting logic. particles() is in spawn
// order (stable across removals) with no sorting guarantee -- a renderer that
// needs back-to-front alpha blending should sort indices by depth itself.
//
// Simulation is deterministic: a seeded xorshift64* RNG drives cone spread and
// speed/lifetime jitter, emitters found in a Scene are processed in ascending
// Entity order, and removal is a stable erase. Same seed + same sequence of
// update/burst calls (same dt values, same emitter configs) => identical
// particles, bit for bit, on the same platform/build.
//
// Stepping model (do not mix the two for the same emitter in one frame, or its
// particles would integrate twice):
//  - update(scene, dt): integrates ALL live particles once, then emits from
//    every entity carrying a ParticleEmitter component (world position from
//    Scene::worldMatrix). Particles whose emitter component was removed, and
//    burst particles, keep integrating with the last physics seen for their
//    owner entity.
//  - updateEmitter(e, pos, emitter, dt): integrates only particles owned by e,
//    then emits from that one emitter. For emitters driven manually without a
//    Scene component. Assumes one emitter per Entity id.
// In both, existing particles integrate first and newborns spawn afterwards
// with age == 0, so a fresh particle sits exactly at the emitter position with
// its start size/color/alpha. Gravity/drag are taken from the most recent
// emitter config seen for the owner entity, so changing an emitter's gravity
// also affects its already-live particles.

struct Particle {
    Vec3 position{};
    Vec3 velocity{};
    float age = 0.0f;
    float lifetime = 1.0f;
    float startSize = 0.1f;
    float endSize = 0.02f;
    Vec3 startColor{1.0f, 0.6f, 0.2f};
    Vec3 endColor{0.2f, 0.05f, 0.02f};
    float startAlpha = 1.0f;
    float endAlpha = 0.0f;
    Entity owner = kInvalidEntity; // emitter entity that spawned this particle

    // age/lifetime clamped to [0, 1]; lifetime <= 0 counts as fully lived (1).
    float lifeFraction() const;
    // Start/end values lerped by lifeFraction(); exact at both endpoints.
    float size() const;
    Vec3 color() const;
    float alpha() const;
};

// Emitter configuration; also usable directly as an ECS component:
//   scene.registry().add<ParticleEmitter>(entity, makeFountainEmitter());
struct ParticleEmitter {
    float rate = 60.0f;              // particles per second (fractional part accumulates)
    float lifetime = 1.2f;           // seconds, before jitter
    float lifetimeJitter = 0.3f;     // multiplicative: lifetime * (1 +/- jitter * rand)
    float speed = 3.0f;              // initial speed, world units/second
    float speedJitter = 0.3f;        // multiplicative: speed * (1 +/- jitter * rand)
    Vec3 direction{0, 1, 0};         // cone axis; zero vector falls back to +Y
    float spreadDegrees = 18.0f;     // cone half-angle, clamped to [0, 180]
    Vec3 gravity{0, -9.81f, 0};
    float gravityFactor = 0.35f;     // scales gravity (1 = full, 0 = floaty)
    float drag = 0.4f;               // velocity *= 1 / (1 + drag * dt); negative = 0
    float startSize = 0.09f;
    float endSize = 0.02f;
    Vec3 startColor{1.0f, 0.62f, 0.18f};
    Vec3 endColor{0.25f, 0.06f, 0.02f};
    float startAlpha = 0.95f;
    float endAlpha = 0.0f;
    std::size_t maxParticles = 2048; // cap on live particles owned by this emitter
    bool emitting = true;            // false: no new spawns, live ones still age/die
};

class ParticleSystem {
public:
    explicit ParticleSystem(std::uint64_t seed = 0x9E3779B97F4A7C15ull);

    // Reseeds the RNG only (particles/accumulators/counters are untouched).
    // Seed 0 is remapped to the default constant (xorshift state must be nonzero).
    // For a fully deterministic rerun: clear() + setSeed(sameSeed).
    void setSeed(std::uint64_t seed);

    // Integrate all particles once, then emit from every ParticleEmitter
    // component in the scene. dt <= 0 (or non-finite) is a no-op.
    void update(Scene& scene, float dt);

    // Integrate particles owned by e, then emit from this emitter at
    // worldPosition. dt <= 0 (or non-finite) is a no-op.
    void updateEmitter(Entity e, Vec3 worldPosition, const ParticleEmitter& emitter, float dt);

    // Spawn up to count particles immediately at worldPosition, respecting the
    // emitter's maxParticles cap for owner e. Ignores emitter.emitting and
    // emitter.rate (an explicit burst always fires). Newborns have age == 0
    // and first integrate on the next update/updateEmitter step.
    void burst(Entity e, Vec3 worldPosition, const ParticleEmitter& emitter, std::size_t count);

    const std::vector<Particle>& particles() const { return particles_; }
    std::size_t aliveCount() const { return particles_.size(); }
    std::size_t totalSpawned() const { return totalSpawned_; } // successful spawns since clear()

    // Removes all particles, emission accumulators, per-owner physics, and
    // resets totalSpawned() to 0. RNG state is left as-is (see setSeed).
    void clear();

private:
    struct Physics {
        Vec3 gravity{0, -9.81f, 0};
        float gravityFactor = 0.35f;
        float drag = 0.4f;
    };

    std::uint64_t nextRandomBits();   // xorshift64*
    float nextRandomFloat();          // uniform in [0, 1)
    float nextRandomSigned();         // uniform in [-1, 1)

    void rememberPhysics(Entity e, const ParticleEmitter& emitter);
    std::size_t countOwned(Entity e) const;
    // Spawns one particle; caller enforces the per-emitter cap.
    void spawnOne(Entity e, Vec3 worldPosition, const ParticleEmitter& emitter);
    // Rate-based emission with a per-entity fractional accumulator. Spawn
    // attempts beyond the cap are discarded, not banked for later.
    void emit(Entity e, Vec3 worldPosition, const ParticleEmitter& emitter, float dt);
    // Semi-implicit Euler + ageing + stable removal of age >= lifetime.
    // If filterOwner, only particles owned by owner integrate; others are
    // left completely untouched (including ageing).
    void integrate(float dt, bool filterOwner, Entity owner);

    std::vector<Particle> particles_;
    std::unordered_map<Entity, double> accumulators_;
    std::unordered_map<Entity, Physics> physics_;
    std::uint64_t rngState_;
    std::size_t totalSpawned_ = 0;
};

// Presets (plain ParticleEmitter values; tweak fields after copying).
ParticleEmitter makeFountainEmitter(); // upward blue-white water jet, full gravity
ParticleEmitter makeSparksEmitter();   // fast, short-lived orange sparks, wide cone

} // namespace engine
