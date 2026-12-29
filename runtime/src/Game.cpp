#include "engine/Game.h"
#include "engine/Hud.h"
#include <algorithm>
#include <cmath>
#include <string>

namespace engine {
namespace {

constexpr int kOrbCount = 8;
constexpr float kArenaRadius = 15.0f;   // player XZ clamp (posts at 15.6)
constexpr float kPlayerSpeed = 7.0f;    // world units / second
constexpr float kGravity = 18.0f;       // gamey gravity, units / s^2
constexpr float kJumpSpeed = 6.8f;
constexpr float kPlayerHalfHeight = 0.75f; // center to feet
constexpr float kCollectRadius = 1.55f;
constexpr float kOrbHover = 1.15f;      // orb center above terrain

// splitmix64: tiny deterministic RNG for arena layout.
struct Rng {
    std::uint64_t state;
    explicit Rng(std::uint64_t seed) : state(seed) {}
    std::uint64_t next() {
        std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111Ebull;
        return z ^ (z >> 31);
    }
    float uniform() { // [0, 1)
        return static_cast<float>(next() >> 40) * (1.0f / 16777216.0f);
    }
    float range(float lo, float hi) { return lo + (hi - lo) * uniform(); }
};

MeshRenderer rendererFor(int meshId, Vec3 color, float roughness,
                         float metallic = 0.0f) {
    MeshRenderer mr;
    mr.meshId = meshId;
    mr.baseColor = color;
    mr.roughness = roughness;
    mr.metallic = metallic;
    return mr;
}

void setScale(Scene& scene, Entity e, Vec3 scale) {
    if (Transform* t = scene.registry().get<Transform>(e)) t->scale = scale;
}

std::string formatClock(float seconds) {
    const int total = std::max(0, static_cast<int>(seconds));
    const int minutes = total / 60;
    const int secs = total % 60;
    std::string out = std::to_string(minutes) + ":";
    if (secs < 10) out += "0";
    out += std::to_string(secs);
    return out;
}

float sanitizeAxis(float v) {
    return std::isfinite(v) ? clampf(v, -1.0f, 1.0f) : 0.0f;
}

} // namespace

OrbCollectorGame::OrbCollectorGame(std::uint64_t seed)
    : seed_(seed), particles_(seed ^ 0x51AB3C9Dull) {
    buildArena();
}

void OrbCollectorGame::reset() { buildArena(); }

void OrbCollectorGame::setTimeLimit(float seconds) {
    if (!std::isfinite(seconds)) return;
    timeLimit_ = std::max(0.1f, seconds);
    if (state_ == GameState::Start) timeLeft_ = timeLimit_;
    else timeLeft_ = std::min(timeLeft_, timeLimit_);
}

bool OrbCollectorGame::orbCollected(std::size_t index) const {
    return index < orbCollected_.size() && orbCollected_[index];
}

Vec3 OrbCollectorGame::orbPosition(std::size_t index) const {
    if (index >= orbs_.size()) return {};
    const Transform* t = scene_.registry().get<Transform>(orbs_[index]);
    return t ? t->position : Vec3{};
}

Vec3 OrbCollectorGame::playerPosition() const {
    const Transform* t = scene_.registry().get<Transform>(player_);
    return t ? t->position : Vec3{};
}

void OrbCollectorGame::buildArena() {
    scene_ = Scene{};
    orbs_.clear();
    orbSatellites_.clear();
    orbBasePositions_.clear();
    orbColors_.clear();
    orbCollected_.clear();
    particles_.clear();
    particles_.setSeed(seed_ ^ 0x51AB3C9Dull);
    audio_ = AudioEngine{};
    pickupClip_ = audio_.addClip(makeTone(987.77, 0.18)); // B5 ding
    jumpClip_ = audio_.addClip(makeTone(440.0, 0.12));
    startClip_ = audio_.addClip(makeChord({523.25, 659.25, 783.99}, 0.35));
    winClip_ = audio_.addClip(makeChord({523.25, 659.25, 783.99, 1046.5}, 0.8));
    loseClip_ = audio_.addClip(makeTone(196.0, 0.7, 44100, Waveform::Triangle));
    soundsPlayed_ = 0;
    state_ = GameState::Start;
    score_ = 0;
    elapsed_ = 0.0f;
    animTime_ = 0.0f;
    timeLeft_ = timeLimit_;
    verticalVelocity_ = 0.0f;
    grounded_ = false;
    playerYaw_ = kPi; // face -Z (into the arena from the south spawn)
    lastStats_ = RenderStats{};

    Rng rng(seed_ ^ 0xA0761D6478BD642Full);
    terrain_ = makeProceduralHeightmap(
        97, 40.0f, 1.7f,
        static_cast<std::uint32_t>(seed_ * 2654435761ull + 12345ull), 4);
    const auto groundY = [this](float x, float z) {
        return terrain_.sampleHeight(x, z);
    };

    const int terrainMesh = scene_.addMesh(makeTerrainMesh(terrain_, 2));
    const int sphereMesh = scene_.addMesh(makeSphere(0.5f, 20, 14));
    const int orbMesh = scene_.addMesh(makeSphere(0.35f, 20, 14));
    const int cubeMesh = scene_.addMesh(makeCube(1.0f));

    Entity land = scene_.createEntity({0, 0, 0});
    scene_.registry().add<MeshRenderer>(
        land, rendererFor(terrainMesh, {1, 1, 1}, 0.95f));

    Entity sun = scene_.createEntity();
    DirectionalLight sunLight;
    sunLight.direction = {-0.45f, -1.0f, -0.35f};
    sunLight.color = {1.0f, 0.96f, 0.90f};
    sunLight.intensity = 1.5f;
    scene_.registry().add<DirectionalLight>(sun, sunLight);

    // ---- Orb placement (seeded, spread out, away from spawn) -------------
    const Vec3 spawn{0.0f, 0.0f, 6.0f};
    const Vec3 palette[kOrbCount] = {
        {1.0f, 0.75f, 0.15f}, {0.25f, 0.85f, 1.0f}, {1.0f, 0.35f, 0.55f},
        {0.45f, 1.0f, 0.40f}, {0.75f, 0.45f, 1.0f}, {1.0f, 0.55f, 0.20f},
        {0.30f, 1.0f, 0.85f}, {1.0f, 0.95f, 0.45f}};
    std::vector<Vec3> orbXZ;
    for (int i = 0; i < kOrbCount; ++i) {
        Vec3 candidate{};
        for (int attempt = 0; attempt < 300; ++attempt) {
            const float angle = rng.range(0.0f, 2.0f * kPi);
            const float radius = 4.5f + 9.0f * std::sqrt(rng.uniform());
            candidate = {std::cos(angle) * radius, 0.0f,
                         std::sin(angle) * radius};
            bool ok = (candidate - spawn).length() > 4.0f;
            for (const Vec3& other : orbXZ)
                ok = ok && (candidate - other).length() > 3.2f;
            if (ok) break;
        }
        orbXZ.push_back(candidate);
        const Vec3 base{candidate.x, groundY(candidate.x, candidate.z) + kOrbHover,
                        candidate.z};
        const Vec3 color = palette[i];
        Entity orb = scene_.createEntity(base);
        scene_.registry().add<MeshRenderer>(
            orb, rendererFor(orbMesh, color, 0.25f, 0.1f));
        PointLight glow;
        glow.color = color;
        glow.intensity = 1.4f;
        glow.range = 7.0f;
        scene_.registry().add<PointLight>(orb, glow);
        Collider trigger;
        trigger.shape = ColliderShape::Sphere;
        trigger.radius = 0.35f;
        trigger.isTrigger = true;
        scene_.registry().add<Collider>(orb, trigger);
        // Small satellite cube orbiting the orb (shows the spin).
        Entity satellite = scene_.createEntity({0.58f, 0.0f, 0.0f});
        scene_.setParent(satellite, orb);
        setScale(scene_, satellite, {0.16f, 0.16f, 0.16f});
        scene_.registry().add<MeshRenderer>(
            satellite,
            rendererFor(cubeMesh, color * 0.5f + Vec3{0.5f, 0.5f, 0.5f}, 0.3f));
        orbs_.push_back(orb);
        orbSatellites_.push_back(satellite);
        orbBasePositions_.push_back(base);
        orbColors_.push_back(color);
        orbCollected_.push_back(false);
    }

    // ---- Decorative props: trees, rocks, flowers --------------------------
    std::vector<Vec3> propXZ;
    const auto placeProp = [&](float minR, float maxR) {
        Vec3 candidate{};
        for (int attempt = 0; attempt < 200; ++attempt) {
            const float angle = rng.range(0.0f, 2.0f * kPi);
            const float radius = rng.range(minR, maxR);
            candidate = {std::cos(angle) * radius, 0.0f,
                         std::sin(angle) * radius};
            bool ok = (candidate - spawn).length() > 3.0f;
            for (const Vec3& other : orbXZ)
                ok = ok && (candidate - other).length() > 2.0f;
            for (const Vec3& other : propXZ)
                ok = ok && (candidate - other).length() > 1.7f;
            if (ok) break;
        }
        propXZ.push_back(candidate);
        return candidate;
    };

    for (int i = 0; i < 14; ++i) { // trees: trunk + two canopy spheres
        const Vec3 p = placeProp(3.0f, 14.5f);
        const float gy = groundY(p.x, p.z);
        const float s = rng.range(0.85f, 1.35f);
        Entity trunk = scene_.createEntity({p.x, gy + 0.65f * s, p.z});
        setScale(scene_, trunk, {0.28f * s, 1.3f * s, 0.28f * s});
        scene_.registry().add<MeshRenderer>(
            trunk, rendererFor(cubeMesh, {0.40f, 0.26f, 0.15f}, 0.9f));
        const Vec3 green{0.16f + rng.range(0.0f, 0.12f),
                         0.45f + rng.range(0.0f, 0.20f), 0.18f};
        Entity canopy = scene_.createEntity({p.x, gy + 2.0f * s, p.z});
        setScale(scene_, canopy, {1.5f * s, 1.9f * s, 1.5f * s});
        scene_.registry().add<MeshRenderer>(
            canopy, rendererFor(sphereMesh, green, 0.85f));
        Entity top = scene_.createEntity({p.x + 0.3f * s, gy + 2.9f * s, p.z});
        setScale(scene_, top, {1.0f * s, 1.3f * s, 1.0f * s});
        scene_.registry().add<MeshRenderer>(
            top, rendererFor(sphereMesh, green * 1.15f, 0.85f));
    }
    for (int i = 0; i < 10; ++i) { // rocks: flattened gray spheres
        const Vec3 p = placeProp(2.5f, 14.5f);
        const float gy = groundY(p.x, p.z);
        const float s = rng.range(0.5f, 1.1f);
        Entity rock = scene_.createEntity({p.x, gy + 0.18f * s, p.z});
        setScale(scene_, rock, {s, s * 0.55f, s * 0.8f});
        if (Transform* t = scene_.registry().get<Transform>(rock))
            t->rotation = Quaternion::axisAngle({0, 1, 0}, rng.range(0, kPi));
        const float gray = rng.range(0.35f, 0.55f);
        scene_.registry().add<MeshRenderer>(
            rock, rendererFor(sphereMesh, {gray, gray, gray * 1.05f}, 0.95f));
    }
    for (int i = 0; i < 24; ++i) { // flowers: tiny bright spheres
        const Vec3 p = placeProp(1.5f, 14.8f);
        const float gy = groundY(p.x, p.z);
        Entity flower = scene_.createEntity({p.x, gy + 0.16f, p.z});
        setScale(scene_, flower, {0.22f, 0.22f, 0.22f});
        scene_.registry().add<MeshRenderer>(
            flower, rendererFor(sphereMesh, palette[i % kOrbCount], 0.6f));
    }

    // ---- Boundary ring of posts -------------------------------------------
    constexpr int kPosts = 28;
    for (int i = 0; i < kPosts; ++i) {
        const float angle = 2.0f * kPi * static_cast<float>(i) / kPosts;
        const float x = std::cos(angle) * (kArenaRadius + 0.6f);
        const float z = std::sin(angle) * (kArenaRadius + 0.6f);
        Entity post = scene_.createEntity({x, groundY(x, z) + 0.55f, z});
        setScale(scene_, post, {0.22f, 1.1f, 0.22f});
        const Vec3 color = (i % 2 == 0) ? Vec3{0.9f, 0.25f, 0.2f}
                                        : Vec3{0.95f, 0.95f, 0.95f};
        scene_.registry().add<MeshRenderer>(
            post, rendererFor(cubeMesh, color, 0.7f));
    }

    // ---- Player: capsule body + cap + eyes, physics components ------------
    const Vec3 playerPos{spawn.x, groundY(spawn.x, spawn.z) + kPlayerHalfHeight,
                         spawn.z};
    player_ = scene_.createEntity(playerPos);
    if (Transform* t = scene_.registry().get<Transform>(player_))
        t->rotation = Quaternion::axisAngle({0, 1, 0}, playerYaw_);
    RigidBody body;
    body.mass = 1.0f;
    body.restitution = 0.0f;
    body.friction = 0.5f;
    body.gravityScale = 0.0f; // vertical velocity is game-managed (jump/gravity)
    body.useGravity = false;
    scene_.registry().add<RigidBody>(player_, body);
    Collider capsule;
    capsule.shape = ColliderShape::Capsule;
    capsule.radius = 0.45f;
    capsule.halfHeight = 0.3f;
    scene_.registry().add<Collider>(player_, capsule);
    scene_.registry().add<AudioListener>(player_, AudioListener{});

    Entity bodyMesh = scene_.createEntity({0, 0, 0});
    scene_.setParent(bodyMesh, player_);
    setScale(scene_, bodyMesh, {0.9f, 1.5f, 0.9f}); // sphere -> capsule-ish
    scene_.registry().add<MeshRenderer>(
        bodyMesh, rendererFor(sphereMesh, {0.90f, 0.35f, 0.15f}, 0.4f));
    Entity cap = scene_.createEntity({0, 0.68f, 0});
    scene_.setParent(cap, player_);
    setScale(scene_, cap, {0.55f, 0.18f, 0.55f});
    scene_.registry().add<MeshRenderer>(
        cap, rendererFor(cubeMesh, {0.15f, 0.30f, 0.85f}, 0.6f));
    Entity brim = scene_.createEntity({0, 0.60f, 0.42f});
    scene_.setParent(brim, player_);
    setScale(scene_, brim, {0.5f, 0.08f, 0.35f});
    scene_.registry().add<MeshRenderer>(
        brim, rendererFor(cubeMesh, {0.15f, 0.30f, 0.85f}, 0.6f));
    for (float side : {-0.17f, 0.17f}) {
        Entity eye = scene_.createEntity({side, 0.28f, 0.40f});
        scene_.setParent(eye, player_);
        setScale(scene_, eye, {0.16f, 0.16f, 0.16f});
        scene_.registry().add<MeshRenderer>(
            eye, rendererFor(sphereMesh, {0.05f, 0.05f, 0.08f}, 0.3f));
    }

    // ---- Camera (start-screen orbit position; follows once playing) -------
    camera_ = scene_.createEntity({0.0f, 9.5f, 17.0f});
    Camera cam;
    cam.fovYDegrees = 58.0f;
    cam.nearPlane = 0.1f;
    cam.farPlane = 140.0f;
    cam.target = {0.0f, 1.2f, 0.0f};
    scene_.registry().add<Camera>(camera_, cam);
}

void OrbCollectorGame::playSound(int clipId, float volume) {
    AudioPlayParams params;
    params.volume = volume;
    if (audio_.play(clipId, params) >= 0) ++soundsPlayed_;
}

void OrbCollectorGame::beginRun() {
    state_ = GameState::Playing;
    elapsed_ = 0.0f;
    timeLeft_ = timeLimit_;
    playSound(startClip_, 0.8f);
}

void OrbCollectorGame::collectOrb(std::size_t index) {
    orbCollected_[index] = true;
    ++score_;
    const Vec3 pos = orbPosition(index);
    scene_.registry().remove<MeshRenderer>(orbs_[index]);
    scene_.registry().remove<PointLight>(orbs_[index]);
    scene_.registry().remove<MeshRenderer>(orbSatellites_[index]);

    ParticleEmitter burst = makeSparksEmitter();
    burst.direction = {0, 1, 0};
    burst.spreadDegrees = 70.0f;
    burst.speed = 4.0f;
    burst.lifetime = 0.8f;
    burst.gravityFactor = 0.5f;
    burst.startSize = 0.12f;
    burst.endSize = 0.02f;
    burst.startColor = orbColors_[index];
    burst.endColor = orbColors_[index] * 0.25f;
    particles_.burst(orbs_[index], pos, burst, 42);

    AudioPlayParams params;
    params.volume = 0.9f;
    params.pitch = 0.9f + 0.08f * static_cast<float>(score_); // rising ding
    if (audio_.play(pickupClip_, params) >= 0) ++soundsPlayed_;
}

void OrbCollectorGame::update(float dt, const GameInput& input) {
    if (!std::isfinite(dt) || dt <= 0.0f) return;
    dt = std::min(dt, 1.0f);
    const int steps = std::max(1, static_cast<int>(std::ceil(dt * 60.0f)));
    const float h = dt / static_cast<float>(steps);
    for (int i = 0; i < steps; ++i) stepOnce(h, input);
}

void OrbCollectorGame::stepOnce(float dt, const GameInput& input) {
    animTime_ += dt;

    if (input.start && state_ != GameState::Playing) {
        if (state_ != GameState::Start) reset(); // Won/Lost: fresh arena
        beginRun();
        // Fall through: orbs/camera animate this step, movement starts
        // next step so a held start button cannot lurch the player.
    }

    // Orb bob + spin (every state, collected orbs stay hidden).
    for (std::size_t i = 0; i < orbs_.size(); ++i) {
        Transform* t = scene_.registry().get<Transform>(orbs_[i]);
        if (!t) continue;
        const float phase = static_cast<float>(i) * 1.37f;
        t->position = orbBasePositions_[i] +
                      Vec3{0.0f, std::sin(animTime_ * 2.2f + phase) * 0.22f, 0.0f};
        t->rotation = Quaternion::axisAngle({0, 1, 0}, animTime_ * 1.8f + phase);
    }

    if (state_ == GameState::Playing) {
        elapsed_ += dt;
        timeLeft_ -= dt;

        float moveX = sanitizeAxis(input.moveX);
        float moveZ = sanitizeAxis(input.moveZ);
        const float mag = std::sqrt(moveX * moveX + moveZ * moveZ);
        if (mag > 1.0f) {
            moveX /= mag;
            moveZ /= mag;
        }
        // Fixed camera yaw: right = +X, forward = -Z (see Game.h).
        const float velX = moveX * kPlayerSpeed;
        const float velZ = -moveZ * kPlayerSpeed;

        if (input.jump && grounded_) {
            verticalVelocity_ = kJumpSpeed;
            grounded_ = false;
            playSound(jumpClip_, 0.5f);
        } else {
            verticalVelocity_ =
                std::max(verticalVelocity_ - kGravity * dt, -20.0f);
        }

        if (RigidBody* rb = scene_.registry().get<RigidBody>(player_)) {
            rb->velocity = {velX, verticalVelocity_, velZ};
            rb->sleeping = false;
            rb->sleepTimer = 0.0f;
        }
        physics_.step(scene_, dt);

        Transform* t = scene_.registry().get<Transform>(player_);
        if (t) {
            Vec3 pos = t->position;
            const float radial = std::sqrt(pos.x * pos.x + pos.z * pos.z);
            if (radial > kArenaRadius) {
                pos.x *= kArenaRadius / radial;
                pos.z *= kArenaRadius / radial;
            }
            grounded_ = resolveTerrainCollision(terrain_, pos,
                                                kPlayerHalfHeight,
                                                verticalVelocity_);
            t->position = pos;
            if (RigidBody* rb = scene_.registry().get<RigidBody>(player_))
                rb->velocity.y = verticalVelocity_;

            if (mag > 0.1f) { // turn toward movement, shortest arc
                const float targetYaw = std::atan2(velX, velZ);
                float delta = targetYaw - playerYaw_;
                while (delta > kPi) delta -= 2.0f * kPi;
                while (delta < -kPi) delta += 2.0f * kPi;
                playerYaw_ += delta * std::min(1.0f, dt * 12.0f);
                t->rotation = Quaternion::axisAngle({0, 1, 0}, playerYaw_);
            }
        }

        const Vec3 playerPos = playerPosition();
        for (std::size_t i = 0; i < orbs_.size(); ++i) {
            if (!orbCollected_[i] &&
                (orbPosition(i) - playerPos).length() < kCollectRadius)
                collectOrb(i);
        }

        if (score_ >= totalOrbs()) {
            state_ = GameState::Won;
            playSound(winClip_, 1.0f);
            ParticleEmitter celebration = makeSparksEmitter();
            celebration.direction = {0, 1, 0};
            celebration.spreadDegrees = 55.0f;
            celebration.speed = 6.0f;
            celebration.lifetime = 1.4f;
            celebration.startColor = {1.0f, 0.85f, 0.30f};
            celebration.endColor = {0.6f, 0.25f, 0.05f};
            particles_.burst(player_, playerPos + Vec3{0, 0.5f, 0},
                             celebration, 120);
        } else if (timeLeft_ <= 0.0f) {
            timeLeft_ = 0.0f;
            state_ = GameState::Lost;
            playSound(loseClip_, 0.9f);
        }
    }

    particles_.update(scene_, dt);
    // Offline mixing: advance/clean up voices, discard the samples.
    const auto frames =
        static_cast<std::size_t>(dt * static_cast<float>(audio_.sampleRate()));
    if (frames > 0) (void)audio_.render(frames);

    updateCamera(dt);
}

void OrbCollectorGame::updateCamera(float dt) {
    Transform* t = scene_.registry().get<Transform>(camera_);
    Camera* cam = scene_.registry().get<Camera>(camera_);
    if (!t || !cam) return;
    if (state_ == GameState::Start) {
        const float angle = animTime_ * 0.12f;
        t->position = {std::sin(angle) * 17.0f, 9.5f,
                       std::cos(angle) * 17.0f};
        cam->target = {0.0f, 1.2f, 0.0f};
        return;
    }
    const Vec3 playerPos = playerPosition();
    const Vec3 desired = playerPos + Vec3{0.0f, 9.0f, 11.0f};
    const float blend = 1.0f - std::exp(-4.5f * dt);
    t->position = t->position + (desired - t->position) * blend;
    cam->target = playerPos + Vec3{0.0f, 0.9f, -1.5f};
}

Image OrbCollectorGame::render(int width, int height) {
    width = std::clamp(width, 1, 8192);
    height = std::clamp(height, 1, 8192);
    RenderSettings settings;
    settings.shadows = true;
    settings.shadowMapSize = 512;
    settings.exposure = 0.9f;
    settings.particles = &particles_;
    Image image = renderer_.render(scene_, camera_, width, height,
                                   &lastStats_, settings);
    drawHudOverlay(image);
    return image;
}

void OrbCollectorGame::drawHudOverlay(Image& image) const {
    const int w = image.width;
    const int h = image.height;
    if (w <= 0 || h <= 0) return;
    const int scale = std::clamp(w / 320, 1, 4);
    const int pad = 4 * scale;
    const Vec3 white{1.0f, 1.0f, 1.0f};
    const Vec3 shadow{0.0f, 0.0f, 0.0f};
    const Vec3 panelColor{0.02f, 0.05f, 0.10f};

    const auto text = [&](int x, int y, const std::string& s, int sScale,
                          Vec3 color) {
        const int off = std::max(1, sScale / 2);
        drawHudText(image, x + off, y + off, s, sScale, shadow);
        drawHudText(image, x, y, s, sScale, color);
    };
    const auto centered = [&](int y, const std::string& s, int sScale,
                              Vec3 color) {
        text((w - hudTextWidth(s, sScale)) / 2, y, s, sScale, color);
    };

    // Score + timer, top-left.
    const std::string scoreText =
        "ORBS " + std::to_string(score_) + "/" + std::to_string(totalOrbs());
    const std::string timeText =
        "TIME " + formatClock(std::ceil(std::max(0.0f, timeLeft_)));
    const int panelW =
        std::max(hudTextWidth(scoreText, scale), hudTextWidth(timeText, scale)) +
        pad * 2;
    const int lineH = 9 * scale;
    drawHudPanel(image, pad, pad, panelW, lineH * 2 + pad, panelColor, 0.55f);
    text(pad * 2, pad * 2, scoreText, scale, {1.0f, 0.85f, 0.30f});
    const Vec3 timeColor = (state_ == GameState::Playing && timeLeft_ < 15.0f)
                               ? Vec3{1.0f, 0.35f, 0.30f}
                               : white;
    text(pad * 2, pad * 2 + lineH, timeText, scale, timeColor);

    if (state_ == GameState::Playing) return;

    // Centered state panel: title + lines.
    std::string title;
    Vec3 titleColor = white;
    std::vector<std::string> lines;
    if (state_ == GameState::Start) {
        title = "ORB COLLECTOR";
        titleColor = {1.0f, 0.85f, 0.30f};
        lines = {"COLLECT " + std::to_string(totalOrbs()) +
                     " ORBS BEFORE TIME RUNS OUT",
                 "WASD MOVE - SPACE JUMP", "PRESS ENTER TO START"};
    } else if (state_ == GameState::Won) {
        title = "YOU WIN!";
        titleColor = {0.45f, 1.0f, 0.40f};
        lines = {"ORBS " + std::to_string(score_) + "/" +
                     std::to_string(totalOrbs()) + "  TIME " +
                     formatClock(elapsed_),
                 "PRESS ENTER TO PLAY AGAIN"};
    } else {
        title = "TIME UP!";
        titleColor = {1.0f, 0.40f, 0.35f};
        lines = {"ORBS " + std::to_string(score_) + "/" +
                     std::to_string(totalOrbs()),
                 "PRESS ENTER TO TRY AGAIN"};
    }
    const int titleScale = scale * 2;
    int contentW = hudTextWidth(title, titleScale);
    for (const std::string& line : lines)
        contentW = std::max(contentW, hudTextWidth(line, scale));
    const int panelWidth = contentW + pad * 4;
    const int panelHeight =
        pad * 2 + 9 * titleScale + lineH * static_cast<int>(lines.size());
    const int panelX = (w - panelWidth) / 2;
    const int panelY = std::max(pad, (h - panelHeight) / 2 - h / 8);
    drawHudPanel(image, panelX, panelY, panelWidth, panelHeight, panelColor,
                 0.62f);
    int y = panelY + pad;
    centered(y, title, titleScale, titleColor);
    y += 9 * titleScale;
    for (const std::string& line : lines) {
        centered(y, line, scale, white);
        y += lineH;
    }
}

} // namespace engine
