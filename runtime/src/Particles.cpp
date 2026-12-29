#include "engine/Particles.h"
#include "engine/Scene.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace engine {
namespace {

constexpr std::uint64_t kDefaultSeed = 0x9E3779B97F4A7C15ull;
constexpr float kMinLifetime = 1e-4f;

float finiteOr(float v, float fallback) { return std::isfinite(v) ? v : fallback; }

float lerpf(float a, float b, float t) { return a + (b - a) * t; }

// Orthonormal basis (tangent, bitangent) around unit axis n.
void basisAround(Vec3 n, Vec3& tangent, Vec3& bitangent) {
    const Vec3 helper = std::fabs(n.y) < 0.99f ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    tangent = helper.cross(n).normalized();
    bitangent = n.cross(tangent);
}

} // namespace

// ---- Particle -------------------------------------------------------------

float Particle::lifeFraction() const {
    if (!(lifetime > 0.0f)) return 1.0f; // also catches NaN lifetime
    return clampf(age / lifetime, 0.0f, 1.0f);
}

float Particle::size() const { return lerpf(startSize, endSize, lifeFraction()); }

Vec3 Particle::color() const {
    const float t = lifeFraction();
    return {lerpf(startColor.x, endColor.x, t),
            lerpf(startColor.y, endColor.y, t),
            lerpf(startColor.z, endColor.z, t)};
}

float Particle::alpha() const { return lerpf(startAlpha, endAlpha, lifeFraction()); }

// ---- ParticleSystem -------------------------------------------------------

ParticleSystem::ParticleSystem(std::uint64_t seed)
    : rngState_(seed != 0 ? seed : kDefaultSeed) {}

void ParticleSystem::setSeed(std::uint64_t seed) {
    rngState_ = seed != 0 ? seed : kDefaultSeed;
}

std::uint64_t ParticleSystem::nextRandomBits() {
    // xorshift64* (Marsaglia/Vigna). State is never 0 (see constructor/setSeed).
    std::uint64_t x = rngState_;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rngState_ = x;
    return x * 0x2545F4914F6CDD1Dull;
}

float ParticleSystem::nextRandomFloat() {
    // Top 24 bits -> [0, 1) with full float mantissa precision.
    return static_cast<float>(nextRandomBits() >> 40) * (1.0f / 16777216.0f);
}

float ParticleSystem::nextRandomSigned() { return nextRandomFloat() * 2.0f - 1.0f; }

void ParticleSystem::rememberPhysics(Entity e, const ParticleEmitter& emitter) {
    Physics physics;
    physics.gravity = {finiteOr(emitter.gravity.x, 0.0f), finiteOr(emitter.gravity.y, 0.0f),
                       finiteOr(emitter.gravity.z, 0.0f)};
    physics.gravityFactor = finiteOr(emitter.gravityFactor, 0.0f);
    physics.drag = std::max(0.0f, finiteOr(emitter.drag, 0.0f));
    physics_[e] = physics;
}

std::size_t ParticleSystem::countOwned(Entity e) const {
    std::size_t count = 0;
    for (const Particle& p : particles_)
        if (p.owner == e) ++count;
    return count;
}

void ParticleSystem::spawnOne(Entity e, Vec3 worldPosition, const ParticleEmitter& emitter) {
    // Fixed draw count per particle (cone cos, cone azimuth, speed jitter,
    // lifetime jitter) regardless of config, so the RNG stream depends only
    // on how many particles spawned, not on which knobs are zero.
    const float uCos = nextRandomFloat();
    const float uPhi = nextRandomFloat();
    const float speedJitterRand = nextRandomSigned();
    const float lifetimeJitterRand = nextRandomSigned();

    Vec3 axis = emitter.direction.normalized();
    if (axis.length() == 0.0f) axis = Vec3{0, 1, 0}; // zero/non-finite direction
    const float spreadDeg = clampf(finiteOr(emitter.spreadDegrees, 0.0f), 0.0f, 180.0f);
    const float cosSpread = std::cos(radians(spreadDeg));
    // Uniform over the cone's solid angle: cos(theta) uniform in [cosSpread, 1].
    const float cosTheta = 1.0f - uCos * (1.0f - cosSpread);
    const float sinTheta = std::sqrt(std::max(0.0f, 1.0f - cosTheta * cosTheta));
    const float phi = uPhi * 2.0f * kPi;
    Vec3 tangent, bitangent;
    basisAround(axis, tangent, bitangent);
    const Vec3 dir = axis * cosTheta +
                     (tangent * std::cos(phi) + bitangent * std::sin(phi)) * sinTheta;

    const float speed = std::max(0.0f, finiteOr(emitter.speed, 0.0f) *
                                           (1.0f + finiteOr(emitter.speedJitter, 0.0f) *
                                                       speedJitterRand));
    const float lifetime = std::max(kMinLifetime,
                                    finiteOr(emitter.lifetime, kMinLifetime) *
                                        (1.0f + finiteOr(emitter.lifetimeJitter, 0.0f) *
                                                    lifetimeJitterRand));

    Particle p;
    p.position = worldPosition;
    p.velocity = dir * speed;
    p.age = 0.0f;
    p.lifetime = lifetime;
    p.startSize = emitter.startSize;
    p.endSize = emitter.endSize;
    p.startColor = emitter.startColor;
    p.endColor = emitter.endColor;
    p.startAlpha = emitter.startAlpha;
    p.endAlpha = emitter.endAlpha;
    p.owner = e;
    particles_.push_back(p);
    ++totalSpawned_;
}

void ParticleSystem::emit(Entity e, Vec3 worldPosition, const ParticleEmitter& emitter,
                          float dt) {
    const float rate = finiteOr(emitter.rate, 0.0f);
    if (!(rate > 0.0f)) return;
    double& accumulator = accumulators_[e];
    accumulator += static_cast<double>(rate) * static_cast<double>(dt);
    const double whole = std::floor(accumulator);
    accumulator -= whole; // fractional remainder carries to the next step
    if (!(whole >= 1.0)) return;

    const std::size_t owned = countOwned(e);
    const std::size_t room = emitter.maxParticles > owned ? emitter.maxParticles - owned : 0;
    // Attempts beyond the cap are discarded (accumulator already debited).
    const std::size_t toSpawn =
        std::min(room, static_cast<std::size_t>(std::min(whole, 1e9)));
    for (std::size_t i = 0; i < toSpawn; ++i) spawnOne(e, worldPosition, emitter);
}

void ParticleSystem::integrate(float dt, bool filterOwner, Entity owner) {
    for (Particle& p : particles_) {
        if (filterOwner && p.owner != owner) continue;
        const auto it = physics_.find(p.owner);
        const Physics physics = it != physics_.end() ? it->second : Physics{};
        p.velocity += physics.gravity * (physics.gravityFactor * dt);
        if (physics.drag > 0.0f) p.velocity = p.velocity * (1.0f / (1.0f + physics.drag * dt));
        p.position += p.velocity * dt;
        p.age += dt;
    }
    // Stable erase: survivors keep spawn order (determinism + renderer sanity).
    std::erase_if(particles_, [filterOwner, owner](const Particle& p) {
        return (!filterOwner || p.owner == owner) && p.age >= p.lifetime;
    });
}

void ParticleSystem::update(Scene& scene, float dt) {
    if (!(dt > 0.0f) || !std::isfinite(dt)) return;
    integrate(dt, false, kInvalidEntity);

    // Collect first, then sort by Entity: Registry storage is a hash map, and
    // spawn order (hence RNG assignment) must not depend on its iteration order.
    std::vector<std::pair<Entity, ParticleEmitter>> emitters;
    scene.registry().each<ParticleEmitter>(
        [&emitters](Entity e, const ParticleEmitter& emitter) { emitters.emplace_back(e, emitter); });
    std::sort(emitters.begin(), emitters.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });

    for (const auto& [entity, emitter] : emitters) {
        rememberPhysics(entity, emitter);
        if (emitter.emitting)
            emit(entity, scene.worldMatrix(entity).transformPoint({}), emitter, dt);
    }
}

void ParticleSystem::updateEmitter(Entity e, Vec3 worldPosition,
                                   const ParticleEmitter& emitter, float dt) {
    if (!(dt > 0.0f) || !std::isfinite(dt)) return;
    rememberPhysics(e, emitter);
    integrate(dt, true, e);
    if (emitter.emitting) emit(e, worldPosition, emitter, dt);
}

void ParticleSystem::burst(Entity e, Vec3 worldPosition, const ParticleEmitter& emitter,
                           std::size_t count) {
    rememberPhysics(e, emitter);
    const std::size_t owned = countOwned(e);
    const std::size_t room = emitter.maxParticles > owned ? emitter.maxParticles - owned : 0;
    const std::size_t toSpawn = std::min(count, room);
    for (std::size_t i = 0; i < toSpawn; ++i) spawnOne(e, worldPosition, emitter);
}

void ParticleSystem::clear() {
    particles_.clear();
    accumulators_.clear();
    physics_.clear();
    totalSpawned_ = 0;
}

// ---- Presets --------------------------------------------------------------

ParticleEmitter makeFountainEmitter() {
    ParticleEmitter e;
    e.rate = 240.0f;
    e.lifetime = 1.6f;
    e.lifetimeJitter = 0.2f;
    e.speed = 6.0f;
    e.speedJitter = 0.15f;
    e.direction = Vec3{0, 1, 0};
    e.spreadDegrees = 10.0f;
    e.gravityFactor = 1.0f; // water falls for real
    e.drag = 0.05f;
    e.startSize = 0.07f;
    e.endSize = 0.03f;
    e.startColor = Vec3{0.65f, 0.85f, 1.0f}; // blue-white
    e.endColor = Vec3{0.1f, 0.25f, 0.7f};
    e.startAlpha = 0.85f;
    e.endAlpha = 0.0f;
    e.maxParticles = 4096;
    return e;
}

ParticleEmitter makeSparksEmitter() {
    ParticleEmitter e;
    e.rate = 180.0f;
    e.lifetime = 0.45f; // short-lived
    e.lifetimeJitter = 0.4f;
    e.speed = 7.0f; // fast
    e.speedJitter = 0.5f;
    e.direction = Vec3{0, 1, 0};
    e.spreadDegrees = 55.0f; // wide spray
    e.gravityFactor = 0.6f;
    e.drag = 0.8f;
    e.startSize = 0.045f;
    e.endSize = 0.01f;
    e.startColor = Vec3{1.0f, 0.75f, 0.25f}; // orange
    e.endColor = Vec3{0.6f, 0.08f, 0.01f};
    e.startAlpha = 1.0f;
    e.endAlpha = 0.0f;
    e.maxParticles = 2048;
    return e;
}

} // namespace engine
